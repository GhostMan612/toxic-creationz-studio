"""Magenta classic-model sidecar worker (generation-only, offline).

Wires the verbatim Magenta copies in ``mcp/magenta_models/`` (melody_rnn,
music_vae, drums_rnn, performance_rnn — magenta/magenta @ c15687eb,
Apache-2.0, see ``mcp/magenta_models/ATTRIBUTION.md``) plus the vendored
support package in ``mcp/magenta/`` (``magenta.pipelines``,
``magenta.models.shared``, ``magenta.contrib``, ``magenta.common`` — same
commit, same licence, verbatim; see ``mcp/magenta/ATTRIBUTION.md``) as
MCP tools beside the UVR5 precedent in ``ai_audio_worker.py``.

Lazy-import contract (the reason this module exists): importing this file
must NEVER import TensorFlow or note-seq. The MCP server must start on a
machine with neither installed. All heavy imports happen inside
:func:`_ensure_magenta`, which is called only when a generation is actually
requested; a missing dependency fails there with a clear
:class:`MagentaDependencyError` naming the missing package and the
requirements file, never at server start.

Import-path mechanism (recorded deliberately — this is the subtle part):
the copied model files import ``magenta.*`` as a top-level package while
living at ``mcp/magenta_models/<family>/``. The vendored support package
lives at ``mcp/magenta/``. Two details matter:

1. ``magenta/__init__.py`` is intentionally NOT vendored. Upstream's
   ``__init__`` eagerly imports the whole pipelines/common surface (and
   through it TensorFlow and note-seq), and ``unittest discover -s mcp``
   imports every package directory under ``mcp/`` — with that file
   present the suite fails at collection time on a machine without TF.
   Without it, ``mcp/magenta/`` is a namespace package (PEP 420): plain
   ``import magenta`` is cheap, and every submodule import still works
   (all other ``__init__.py`` files ARE vendored — they carry the
   re-exports the code relies on, e.g. ``magenta/common/__init__``
   re-exports ``merge_hparams`` / ``Nade`` and
   ``magenta/models/music_vae/__init__`` re-exports ``TrainedModel``).
   The loader does two things, both in wrapper code — no copied file is
   edited:

1. It puts this directory (``mcp/``) first on ``sys.path`` so ``import
   magenta`` resolves to the vendored ``mcp/magenta/`` package, never to a
   pip-installed ``magenta`` (if one is already imported from elsewhere,
   the loader refuses with a clear error instead of silently mixing
   two Magentas).
2. It appends ``mcp/magenta_models/`` to ``magenta.models.__path__`` so
   ``magenta.models.<family>`` resolves to the vendored families while
   ``magenta.models.shared`` still resolves to the vendored support
   package. The two trees do not overlap (``mcp/magenta/models/`` holds
   only ``shared/``), so the extension cannot shadow anything.

``note_seq`` is a SEPARATE package (magenta/note-seq repo) and cannot be
vendored under this mechanism; it must come from pip, pinned in
``mcp/requirements-magenta.txt``.

Generation is in-process (no subprocess, no ``tf.app`` flag parsing):
each tool builds the upstream sequence generator (or ``TrainedModel`` for
MusicVAE) exactly the way the copied ``*_generate.py`` ``main()`` does,
then runs the same generate loop the copied ``run_with_flags()`` runs —
but with ``ValueError`` in place of the upstream ``tf.logging.fatal``
calls, so a bad primer or a too-long primer fails the tool call instead
of exiting the server process. The copied ``*_generate.py`` files
themselves are CLI entry points and are never imported.
"""

from __future__ import annotations

import importlib
import importlib.util
import os
from pathlib import Path
import sys
import time
from types import ModuleType
from typing import Any

_MCP_DIR = Path(__file__).resolve().parent
_MAGENTA_PKG_DIR = _MCP_DIR / "magenta"
_MAGENTA_MODELS_DIR = _MCP_DIR / "magenta_models"

# Re-pinned dependency floor, resolved 9 Dec 2026 for Python 3.12 (see
# mcp/requirements-magenta.txt). The upstream pins (TF 2.9.1 / numpy 1.21.6
# / note-seq 0.0.3) have no cp312 wheels, so these are the newest versions
# whose wheels resolve on this Python; the import test in the wiring PR
# record is the verdict on whether the 2022-era code runs under them.
MAGENTA_REQUIREMENTS = "mcp/requirements-magenta.txt"

# Static family table: config ids copied from the vendored modules'
# ``default_configs`` / ``CONFIG_MAP`` (melody_rnn_model.py:134,
# drums_rnn_model.py:63, performance_model.py:186, music_vae/configs.py).
# Kept static so list_magenta_models() works with no heavy import.
MAGENTA_FAMILIES: dict[str, dict[str, Any]] = {
    "melody_rnn": {
        "description": "Melody RNN — monophonic melody continuation.",
        "configs": ["basic_rnn", "mono_rnn", "lookback_rnn", "attention_rnn"],
        "default_config": "basic_rnn",
        "default_num_steps": 128,
    },
    "drums_rnn": {
        "description": "Drums RNN — drum-track continuation.",
        "configs": ["one_drum", "drum_kit"],
        "default_config": "one_drum",
        "default_num_steps": 128,
    },
    "performance_rnn": {
        "description": "Performance RNN — expressive polyphonic performance.",
        "configs": [
            "performance",
            "performance_with_dynamics",
            "performance_with_dynamics_compact",
            "performance_with_dynamics_and_modulo_encoding",
            "performance_with_dynamics_and_note_encoding",
            "density_conditioned_performance_with_dynamics",
            "pitch_conditioned_performance_with_dynamics",
            "multiconditioned_performance_with_dynamics",
            "optional_multiconditioned_performance_with_dynamics",
        ],
        "default_config": "performance",
        # Steps are 10 ms each upstream; 3000 = 30 s.
        "default_num_steps": 3000,
    },
    "music_vae": {
        "description": "MusicVAE — latent-space sampling / interpolation.",
        "configs": [
            "cat-mel_2bar_small", "cat-mel_2bar_big",
            "cat-mel_2bar_med_chords", "cat-drums_2bar_small",
            "cat-drums_2bar_big", "nade-drums_2bar_reduced",
            "nade-drums_2bar_full", "flat-trio_16bar",
            "hierdec-trio_16bar", "hier-trio_16bar", "flat-mel_16bar",
            "hierdec-mel_16bar", "hier-mel_16bar",
            "hier-multiperf_vel_1bar_med", "hier-multiperf_vel_1bar_big",
            "hier-multiperf_vel_1bar_med_chords",
            "hier-multiperf_vel_1bar_big_chords", "groovae_4bar",
            "groovae_2bar_humanize", "groovae_2bar_tap_fixed_velocity",
            "groovae_2bar_tap_fixed_velocity_note_dropout",
            "groovae_2bar_add_closed_hh", "groovae_2bar_hits_control_tfds",
        ],
        "default_config": "cat-mel_2bar_small",
        "default_num_steps": 0,  # MusicVAE has no num_steps; length comes from the config.
    },
}

# Packages the generate path needs at import time (AST-verified closure
# over the vendored copies + support package). Checked with
# importlib.util.find_spec so the probe never executes the module.
MAGENTA_RUNTIME_DEPS = (
    "tensorflow",
    "note_seq",
    "numpy",
    "six",
    "tf_slim",
    "tensorflow_probability",
    "tensorflow_datasets",
)

# MCP-tool call bounds. Upstream CLI defaults are num_outputs=10 (5 for
# MusicVAE); a tool call defaults to 1 take and caps at 10 so one call
# cannot queue an unbounded sampling run. num_steps caps: 1024 melody/drum
# steps = 64 bars; 12000 performance steps = 120 s.
MAX_NUM_OUTPUTS = 10
MAX_MELODY_DRUM_STEPS = 1024
MAX_PERFORMANCE_STEPS = 12000
MAX_MUSIC_VAE_LENGTH = 1024


class MagentaDependencyError(RuntimeError):
    """TensorFlow / note-seq (or a Magenta support dep) is not installed.

    Raised only when generation is requested, never at server start.
    """


class MagentaConfigError(ValueError):
    """Bad family / config / primer / checkpoint argument (fails fast,
    before any model is loaded)."""


def _dependency_status() -> dict[str, bool]:
    """Presence probe for the generate-path deps (find_spec: no import)."""
    return {
        name: importlib.util.find_spec(name) is not None
        for name in MAGENTA_RUNTIME_DEPS
    }


def list_magenta_models() -> dict[str, Any]:
    """List the wired Magenta families, their configs, and dep status.

    Pure: no TensorFlow / note-seq import, so the list tool works on a
    machine with neither installed.
    """
    return {
        "families": {
            name: {
                "description": info["description"],
                "configs": list(info["configs"]),
                "default_config": info["default_config"],
            }
            for name, info in MAGENTA_FAMILIES.items()
        },
        "dependencies": _dependency_status(),
        "requirements": MAGENTA_REQUIREMENTS,
        "vendored": {
            "models_dir": _MAGENTA_MODELS_DIR.is_dir(),
            "support_dir": _MAGENTA_PKG_DIR.is_dir(),
        },
    }


def _require_magenta_package() -> ModuleType:
    """Import the vendored ``magenta`` package, refusing a foreign one.

    ``mcp/`` goes first on ``sys.path`` so the vendored package wins over
    any pip-installed ``magenta``; if ``magenta`` is already imported from
    anywhere else, refuse loudly instead of mixing two Magentas.
    """
    mcp_dir = str(_MCP_DIR)
    if mcp_dir not in sys.path:
        sys.path.insert(0, mcp_dir)
    elif sys.path[0] != mcp_dir:
        sys.path.remove(mcp_dir)
        sys.path.insert(0, mcp_dir)
    already = sys.modules.get("magenta")
    if already is not None:
        # Namespace packages (mcp/magenta/ has no __init__.py by design)
        # have no __file__; locate via __path__ instead.
        locations: list[str] = []
        top_file = getattr(already, "__file__", None)
        if top_file:
            locations.append(str(top_file))
        for entry in getattr(already, "__path__", []) or []:
            locations.append(str(entry))
        if not any(loc.startswith(str(_MAGENTA_PKG_DIR))
                   for loc in locations):
            raise MagentaDependencyError(
                "A non-vendored 'magenta' package is already imported from "
                f"{locations!r}; it shadows the vendored sidecar at "
                f"{str(_MAGENTA_PKG_DIR)!r}. Uninstall the pip 'magenta' "
                "package (or start a fresh server process) and retry."
            )
        return already
    try:
        return importlib.import_module("magenta")
    except ImportError as exc:
        raise MagentaDependencyError(
            "Vendored Magenta support package not found at "
            f"{str(_MAGENTA_PKG_DIR)!r}: {exc}. The sidecar copy is "
            "incomplete; re-place mcp/magenta/ from magenta/magenta @ "
            "c15687eb."
        ) from exc


# Set once per process, inside the loader (never at module import).
_V2_BEHAVIOR_DISABLED = False


def _ensure_magenta() -> dict[str, Any]:
    """Lazy-load TensorFlow, note-seq and the vendored Magenta modules.

    Returns the imported modules the generate functions need. Raises
    :class:`MagentaDependencyError` with the missing package named when
    anything in the generate-path closure is absent.
    """
    global _V2_BEHAVIOR_DISABLED
    missing = [n for n, ok in _dependency_status().items() if not ok]
    if missing:
        raise MagentaDependencyError(
            "Magenta generation needs missing package(s): "
            + ", ".join(sorted(missing))
            + f". Install them from {MAGENTA_REQUIREMENTS} "
            "(pip install -r mcp/requirements-magenta.txt). The MCP server "
            "itself runs fine without them; only generation is unavailable."
        )
    # TF 2.16+ ships Keras 3, under which tf.compat.v1.nn.rnn_cell (the
    # legacy RNNCell base the vendored magenta/contrib/rnn.py subclasses)
    # raises "RNNCell is not available with Keras 3" — verified live on
    # TF 2.22.0. TF's supported legacy path is TF_USE_LEGACY_KERAS=1
    # (read at tensorflow import time; needs the tf-keras package, pinned
    # in requirements-magenta.txt). Set it here if the operator did not;
    # an explicit operator value is respected, and the rnn_cell check
    # below then fails with the exact remedy instead of a bare
    # AttributeError from inside the vendored code.
    os.environ.setdefault("TF_USE_LEGACY_KERAS", "1")
    try:
        import tensorflow.compat.v1 as tf
    except ImportError as exc:  # pragma: no cover - find_spec already checked
        raise MagentaDependencyError(
            f"tensorflow import failed: {exc}. Install from "
            f"{MAGENTA_REQUIREMENTS}."
        ) from exc
    try:
        tf.nn.rnn_cell.RNNCell
    except (AttributeError, ImportError) as exc:
        raise MagentaDependencyError(
            "TensorFlow's legacy RNN cells are unavailable in this "
            "process (tf.compat.v1.nn.rnn_cell.RNNCell raised "
            f"{type(exc).__name__}). The vendored Magenta models subclass "
            "them, so generation cannot run. Fix: install tf-keras and "
            "start the MCP server with TF_USE_LEGACY_KERAS=1 in its "
            "environment (set before the server process starts — "
            "TensorFlow reads it at import time)."
        ) from exc
    if not _V2_BEHAVIOR_DISABLED:
        # The copied models are TF1 graph/session code; disable TF2 eager
        # behaviour exactly as their console_entry_point() does.
        tf.disable_v2_behavior()
        _V2_BEHAVIOR_DISABLED = True
    magenta = _require_magenta_package()
    models_pkg = importlib.import_module("magenta.models")
    # The 4 families live at mcp/magenta_models/, not under the vendored
    # package's models/ (which holds only shared/). Extend the package
    # path so magenta.models.<family> resolves to the vendored copies.
    models_dir = str(_MAGENTA_MODELS_DIR)
    if models_dir not in list(models_pkg.__path__):
        models_pkg.__path__.append(models_dir)  # type: ignore[attr-defined]
    try:
        import note_seq
        from note_seq.protobuf import generator_pb2, music_pb2
    except ImportError as exc:  # pragma: no cover - find_spec already checked
        raise MagentaDependencyError(
            f"note_seq import failed: {exc}. Install from "
            f"{MAGENTA_REQUIREMENTS}."
        ) from exc
    return {
        "tf": tf,
        "magenta": magenta,
        "note_seq": note_seq,
        "generator_pb2": generator_pb2,
        "music_pb2": music_pb2,
    }


def _validate_checkpoint_or_bundle(
    checkpoint_file: str | None, bundle_file: str | None
) -> tuple[str | None, str | None]:
    """Exactly one of checkpoint / bundle, and the path must exist.

    Validation runs before any model load. Weights are never bundled and
    never downloaded: the caller supplies a local checkpoint or .mag
    bundle file (Magenta's published checkpoints are CC-BY-4.0).
    """
    checkpoint = (checkpoint_file or "").strip() or None
    bundle = (bundle_file or "").strip() or None
    if (checkpoint is None) == (bundle is None):
        raise MagentaConfigError(
            "Exactly one of checkpoint_file / bundle_file is required."
        )
    if checkpoint is not None:
        path = Path(os.path.expanduser(checkpoint))
        # A checkpoint may be a directory (latest checkpoint wins, as
        # upstream does), a single file, or a V2 checkpoint prefix whose
        # only on-disk artefacts are <prefix>.index / .data-* — mirror
        # the vendored sequence_generator._checkpoint_file_exists check.
        exists = (
            path.exists()
            or Path(str(path) + ".index").exists()
        )
        if not exists:
            raise MagentaConfigError(
                f"checkpoint_file does not exist: {checkpoint!r}"
            )
        return str(path), None
    path = Path(os.path.expanduser(bundle))
    if not path.exists():
        raise MagentaConfigError(f"bundle_file does not exist: {bundle!r}")
    if not path.is_file():
        raise MagentaConfigError(
            f"bundle_file must be a file: {bundle!r}"
        )
    return None, str(path)


def _validate_midi_file(path: str | None, name: str) -> str | None:
    if path is None:
        return None
    cleaned = str(path).strip()
    if not cleaned:
        return None
    expanded = Path(os.path.expanduser(cleaned))
    if not expanded.is_file():
        raise MagentaConfigError(f"{name} does not exist: {path!r}")
    return str(expanded)


def _validate_temperature(temperature: float) -> float:
    value = float(temperature)
    if not 0.0 < value <= 5.0:
        raise MagentaConfigError(
            f"temperature must be in (0, 5]: got {temperature!r}"
        )
    return value


def _validate_num_outputs(num_outputs: int) -> int:
    value = int(num_outputs)
    if not 1 <= value <= MAX_NUM_OUTPUTS:
        raise MagentaConfigError(
            f"num_outputs must be in 1..{MAX_NUM_OUTPUTS}: got {num_outputs!r}"
        )
    return value


def _validate_beam_params(
    beam_size: int, branch_factor: int, steps_per_iteration: int
) -> tuple[int, int, int]:
    beam = int(beam_size)
    branch = int(branch_factor)
    steps = int(steps_per_iteration)
    if not 1 <= beam <= 8:
        raise MagentaConfigError(f"beam_size must be in 1..8: got {beam_size!r}")
    if not 1 <= branch <= 8:
        raise MagentaConfigError(
            f"branch_factor must be in 1..8: got {branch_factor!r}"
        )
    if not 1 <= steps <= 16:
        raise MagentaConfigError(
            f"steps_per_iteration must be in 1..16: got {steps_per_iteration!r}"
        )
    return beam, branch, steps


def _validate_family_config(family: str, config: str | None) -> str:
    info = MAGENTA_FAMILIES[family]
    chosen = (config or "").strip() or info["default_config"]
    if chosen not in info["configs"]:
        raise MagentaConfigError(
            f"Unknown {family} config {chosen!r}; expected one of: "
            + ", ".join(info["configs"])
        )
    return chosen


def _write_midi_files(
    note_seq_mod: Any, sequences: list[Any], output_dir: str | Path,
    prefix: str,
) -> list[str]:
    """Write generated NoteSequences as timestamped MIDI files."""
    out = Path(output_dir)
    out.mkdir(parents=True, exist_ok=True)
    date_and_time = time.strftime("%Y-%m-%d_%H%M%S")
    digits = len(str(len(sequences)))
    paths: list[str] = []
    for i, sequence in enumerate(sequences):
        name = f"{prefix}_{date_and_time}_{str(i + 1).zfill(digits)}.mid"
        midi_path = out / name
        note_seq_mod.sequence_proto_to_midi_file(sequence, str(midi_path))
        paths.append(str(midi_path))
    return paths


def _load_bundle(mods: dict[str, Any], bundle_file: str | None) -> Any:
    """Read a .mag bundle file, or None (checkpoint path instead)."""
    if bundle_file is None:
        return None
    bundle_mod = importlib.import_module(
        "magenta.models.shared.sequence_generator_bundle"
    )
    return bundle_mod.read_bundle_file(bundle_file)


def _rnn_generate_options(
    mods: dict[str, Any],
    *,
    temperature: float,
    beam_size: int,
    branch_factor: int,
    steps_per_iteration: int,
) -> Any:
    options = mods["generator_pb2"].GeneratorOptions()
    options.args["temperature"].float_value = temperature
    options.args["beam_size"].int_value = beam_size
    options.args["branch_factor"].int_value = branch_factor
    options.args["steps_per_iteration"].int_value = steps_per_iteration
    return options


def _rnn_generate(
    *,
    family: str,
    config: str | None,
    checkpoint_file: str | None,
    bundle_file: str | None,
    primer_sequence: Any,
    num_steps: int,
    num_outputs: int,
    temperature: float,
    beam_size: int,
    branch_factor: int,
    steps_per_iteration: int,
    output_dir: str | Path,
    qpm: float | None,
    build_generator: Any,
    total_seconds: float,
    generate_section_start: float,
) -> dict[str, Any]:
    """Shared generate loop for the three RNN families.

    Mirrors the copied ``*_generate.py`` ``run_with_flags()``: one
    generate section from the end of the primer to ``total_seconds``,
    ``num_outputs`` takes written as MIDI. The upstream
    ``tf.logging.fatal`` on a too-long primer is a ``ValueError`` here.
    """
    config_id = _validate_family_config(family, config)
    checkpoint, bundle_path = _validate_checkpoint_or_bundle(
        checkpoint_file, bundle_file
    )
    num_outputs = _validate_num_outputs(num_outputs)
    temperature = _validate_temperature(temperature)
    beam_size, branch_factor, steps_per_iteration = _validate_beam_params(
        beam_size, branch_factor, steps_per_iteration
    )
    if num_steps < 1:
        raise MagentaConfigError(f"num_steps must be >= 1: got {num_steps!r}")
    if generate_section_start >= total_seconds:
        raise MagentaConfigError(
            "Priming sequence is longer than the total number of steps "
            f"requested (primer ends at {generate_section_start:.2f}s, "
            f"total is {total_seconds:.2f}s); shorten the primer or raise "
            "num_steps."
        )
    mods = _ensure_magenta()
    bundle = _load_bundle(mods, bundle_path)
    generator = build_generator(mods, config_id, checkpoint, bundle)
    options = _rnn_generate_options(
        mods,
        temperature=temperature,
        beam_size=beam_size,
        branch_factor=branch_factor,
        steps_per_iteration=steps_per_iteration,
    )
    section = options.generate_sections.add(
        start_time=generate_section_start, end_time=total_seconds
    )
    sequences: list[Any] = []
    with generator:
        for _ in range(num_outputs):
            sequences.append(generator.generate(primer_sequence, options))
    midi_paths = _write_midi_files(
        mods["note_seq"], sequences, output_dir, family
    )
    return {
        "family": family,
        "config": config_id,
        "num_outputs": num_outputs,
        "temperature": temperature,
        "qpm": qpm,
        "midi_files": midi_paths,
        "output_dir": str(Path(output_dir)),
    }


def _primer_melody_sequence(
    mods: dict[str, Any],
    primer_melody: list[int] | None,
    primer_midi: str | None,
    qpm: float,
) -> tuple[Any, float]:
    """Melody primer: event list, MIDI file, or default middle C."""
    note_seq_mod = mods["note_seq"]
    if primer_melody is not None:
        events = [int(v) for v in primer_melody]
        for value in events:
            if not -2 <= value <= 127:
                raise MagentaConfigError(
                    "primer_melody values must be Melody events in -2..127 "
                    f"(pitch, -1 hold, -2 note-off); got {value!r}"
                )
        if not events:
            raise MagentaConfigError("primer_melody must not be empty")
        return note_seq_mod.Melody(events).to_sequence(qpm=qpm), qpm
    if primer_midi is not None:
        sequence = note_seq_mod.midi_file_to_sequence_proto(primer_midi)
        if sequence.tempos and sequence.tempos[0].qpm:
            qpm = sequence.tempos[0].qpm
        return sequence, qpm
    return note_seq_mod.Melody([60]).to_sequence(qpm=qpm), qpm


def generate_magenta_melody(
    *,
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    primer_melody: list[int] | None = None,
    primer_midi: str | None = None,
    num_steps: int = 128,
    num_outputs: int = 1,
    temperature: float = 1.0,
    beam_size: int = 1,
    branch_factor: int = 1,
    steps_per_iteration: int = 1,
    qpm: float | None = None,
    output_dir: str | Path,
) -> dict[str, Any]:
    """Generate monophonic melodies with Melody RNN (offline, local files).

    Exactly one of ``checkpoint_file`` / ``bundle_file`` is required; both
    are local paths (a checkpoint file or directory, or a .mag bundle) —
    nothing is downloaded. ``primer_melody`` is a list of Melody event
    values (MIDI pitch 0-127, -1 hold, -2 note-off); ``primer_midi`` is a
    MIDI file to prime from. Without a primer, generation starts from a
    single middle C, as upstream does.
    """
    if (primer_melody is not None) and (primer_midi is not None):
        raise MagentaConfigError(
            "Pass at most one of primer_melody / primer_midi."
        )
    if num_steps is None or int(num_steps) < 1 or int(num_steps) > MAX_MELODY_DRUM_STEPS:
        raise MagentaConfigError(
            f"num_steps must be in 1..{MAX_MELODY_DRUM_STEPS}: got {num_steps!r}"
        )
    qpm_value = 120.0 if qpm is None else float(qpm)
    if not 20.0 <= qpm_value <= 300.0:
        raise MagentaConfigError(f"qpm must be in 20..300: got {qpm!r}")
    primer_midi = _validate_midi_file(primer_midi, "primer_midi")
    # Fail fast on config errors BEFORE the lazy heavy import below.
    _validate_family_config("melody_rnn", config)
    _validate_checkpoint_or_bundle(checkpoint_file, bundle_file)
    _validate_num_outputs(num_outputs)
    _validate_temperature(temperature)
    _validate_beam_params(beam_size, branch_factor, steps_per_iteration)

    def _build_primer(mods: dict[str, Any]) -> tuple[Any, float]:
        return _primer_melody_sequence(
            mods, primer_melody, primer_midi, qpm_value
        )

    def _build_generator(
        mods: dict[str, Any], config_id: str, checkpoint: str | None,
        bundle: Any,
    ) -> Any:
        model_mod = importlib.import_module(
            "magenta.models.melody_rnn.melody_rnn_model"
        )
        gen_mod = importlib.import_module(
            "magenta.models.melody_rnn.melody_rnn_sequence_generator"
        )
        config_obj = model_mod.default_configs[config_id]
        return gen_mod.MelodyRnnSequenceGenerator(
            model=model_mod.MelodyRnnModel(config_obj),
            details=config_obj.details,
            steps_per_quarter=config_obj.steps_per_quarter,
            checkpoint=checkpoint,
            bundle=bundle,
        )

    mods = _ensure_magenta()
    primer_sequence, used_qpm = _build_primer(mods)
    steps_per_quarter = 4
    seconds_per_step = 60.0 / used_qpm / steps_per_quarter
    total_seconds = float(num_steps) * seconds_per_step
    if primer_sequence.notes:
        last_end = max(n.end_time for n in primer_sequence.notes)
    else:
        last_end = 0.0
    return _rnn_generate(
        family="melody_rnn",
        config=config,
        checkpoint_file=checkpoint_file,
        bundle_file=bundle_file,
        primer_sequence=primer_sequence,
        num_steps=int(num_steps),
        num_outputs=num_outputs,
        temperature=temperature,
        beam_size=beam_size,
        branch_factor=branch_factor,
        steps_per_iteration=steps_per_iteration,
        output_dir=output_dir,
        qpm=used_qpm,
        build_generator=_build_generator,
        total_seconds=total_seconds,
        generate_section_start=last_end + seconds_per_step,
    )


def generate_magenta_drums(
    *,
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    primer_drums: list[list[int]] | None = None,
    primer_midi: str | None = None,
    num_steps: int = 128,
    num_outputs: int = 1,
    temperature: float = 1.0,
    beam_size: int = 1,
    branch_factor: int = 1,
    steps_per_iteration: int = 1,
    qpm: float | None = None,
    output_dir: str | Path,
) -> dict[str, Any]:
    """Generate drum tracks with Drums RNN (offline, local files).

    ``primer_drums`` is a list of per-step pitch sets, e.g.
    ``[[36, 42], [], [42]]`` (MIDI drum pitches 0-127); ``primer_midi``
    is a MIDI file to prime from. Without a primer, generation starts
    from a single bass-drum hit, as upstream does.
    """
    if (primer_drums is not None) and (primer_midi is not None):
        raise MagentaConfigError(
            "Pass at most one of primer_drums / primer_midi."
        )
    if int(num_steps) < 1 or int(num_steps) > MAX_MELODY_DRUM_STEPS:
        raise MagentaConfigError(
            f"num_steps must be in 1..{MAX_MELODY_DRUM_STEPS}: got {num_steps!r}"
        )
    qpm_value = 120.0 if qpm is None else float(qpm)
    if not 20.0 <= qpm_value <= 300.0:
        raise MagentaConfigError(f"qpm must be in 20..300: got {qpm!r}")
    primer_midi = _validate_midi_file(primer_midi, "primer_midi")
    if primer_drums is not None:
        for step in primer_drums:
            for pitch in step:
                if not 0 <= int(pitch) <= 127:
                    raise MagentaConfigError(
                        "primer_drums pitches must be MIDI notes 0..127; "
                        f"got {pitch!r}"
                    )
        if not primer_drums:
            raise MagentaConfigError("primer_drums must not be empty")
    # Fail fast on config errors BEFORE the lazy heavy import below.
    _validate_family_config("drums_rnn", config)
    _validate_checkpoint_or_bundle(checkpoint_file, bundle_file)
    _validate_num_outputs(num_outputs)
    _validate_temperature(temperature)
    _validate_beam_params(beam_size, branch_factor, steps_per_iteration)

    def _build_primer(mods: dict[str, Any]) -> tuple[Any, float]:
        note_seq_mod = mods["note_seq"]
        if primer_drums is not None:
            primer = note_seq_mod.DrumTrack(
                [frozenset(int(p) for p in step) for step in primer_drums]
            )
            return primer.to_sequence(qpm=qpm_value), qpm_value
        if primer_midi is not None:
            primer_sequence = note_seq_mod.midi_file_to_sequence_proto(
                primer_midi
            )
            used_qpm = qpm_value
            if primer_sequence.tempos and primer_sequence.tempos[0].qpm:
                used_qpm = primer_sequence.tempos[0].qpm
            return primer_sequence, used_qpm
        primer_sequence = note_seq_mod.DrumTrack(
            [frozenset([36])]
        ).to_sequence(qpm=qpm_value)
        return primer_sequence, qpm_value

    def _build_generator(
        mods: dict[str, Any], config_id: str, checkpoint: str | None,
        bundle: Any,
    ) -> Any:
        model_mod = importlib.import_module(
            "magenta.models.drums_rnn.drums_rnn_model"
        )
        gen_mod = importlib.import_module(
            "magenta.models.drums_rnn.drums_rnn_sequence_generator"
        )
        config_obj = model_mod.default_configs[config_id]
        return gen_mod.DrumsRnnSequenceGenerator(
            model=model_mod.DrumsRnnModel(config_obj),
            details=config_obj.details,
            steps_per_quarter=config_obj.steps_per_quarter,
            checkpoint=checkpoint,
            bundle=bundle,
        )

    mods = _ensure_magenta()
    primer_sequence, used_qpm = _build_primer(mods)
    steps_per_quarter = 4
    seconds_per_step = 60.0 / used_qpm / steps_per_quarter
    total_seconds = float(num_steps) * seconds_per_step
    if primer_sequence.notes:
        last_end = max(n.end_time for n in primer_sequence.notes)
    else:
        last_end = 0.0
    return _rnn_generate(
        family="drums_rnn",
        config=config,
        checkpoint_file=checkpoint_file,
        bundle_file=bundle_file,
        primer_sequence=primer_sequence,
        num_steps=int(num_steps),
        num_outputs=num_outputs,
        temperature=temperature,
        beam_size=beam_size,
        branch_factor=branch_factor,
        steps_per_iteration=steps_per_iteration,
        output_dir=output_dir,
        qpm=used_qpm,
        build_generator=_build_generator,
        total_seconds=total_seconds,
        generate_section_start=last_end + seconds_per_step,
    )


def generate_magenta_performance(
    *,
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    primer_pitches: list[int] | None = None,
    primer_melody: list[int] | None = None,
    primer_midi: str | None = None,
    num_steps: int = 3000,
    num_outputs: int = 1,
    temperature: float = 1.0,
    beam_size: int = 1,
    branch_factor: int = 1,
    steps_per_iteration: int = 1,
    controls: dict[str, str] | None = None,
    disable_conditioning: str | None = None,
    output_dir: str | Path,
) -> dict[str, Any]:
    """Generate expressive performances with Performance RNN (offline).

    ``primer_pitches`` is a starting chord (e.g. ``[60, 64, 67]``);
    ``primer_melody`` is a Melody event list; ``primer_midi`` is a MIDI
    file. At most one primer. ``num_steps`` counts 10 ms steps upstream
    (3000 = 30 s). ``controls`` maps a control-signal name the chosen
    config conditions on (e.g. ``density``) to its value; unknown names
    fail fast. ``disable_conditioning`` mirrors the upstream flag.
    """
    primers = [
        p for p in (primer_pitches, primer_melody, primer_midi)
        if p is not None
    ]
    if len(primers) > 1:
        raise MagentaConfigError(
            "Pass at most one of primer_pitches / primer_melody / primer_midi."
        )
    if int(num_steps) < 1 or int(num_steps) > MAX_PERFORMANCE_STEPS:
        raise MagentaConfigError(
            f"num_steps must be in 1..{MAX_PERFORMANCE_STEPS}: got {num_steps!r}"
        )
    if primer_pitches is not None:
        for pitch in primer_pitches:
            if not 0 <= int(pitch) <= 127:
                raise MagentaConfigError(
                    "primer_pitches must be MIDI notes 0..127; "
                    f"got {pitch!r}"
                )
        if not primer_pitches:
            raise MagentaConfigError("primer_pitches must not be empty")
    if primer_melody is not None:
        for value in primer_melody:
            if not -2 <= int(value) <= 127:
                raise MagentaConfigError(
                    "primer_melody values must be Melody events in -2..127; "
                    f"got {value!r}"
                )
        if not primer_melody:
            raise MagentaConfigError("primer_melody must not be empty")
    primer_midi = _validate_midi_file(primer_midi, "primer_midi")

    config_id = _validate_family_config("performance_rnn", config)
    checkpoint, bundle_path = _validate_checkpoint_or_bundle(
        checkpoint_file, bundle_file
    )
    num_outputs = _validate_num_outputs(num_outputs)
    temperature = _validate_temperature(temperature)
    beam_size, branch_factor, steps_per_iteration = _validate_beam_params(
        beam_size, branch_factor, steps_per_iteration
    )
    mods = _ensure_magenta()
    bundle = _load_bundle(mods, bundle_path)
    note_seq_mod = mods["note_seq"]
    music_pb2 = mods["music_pb2"]
    if primer_pitches is not None:
        primer_sequence = music_pb2.NoteSequence()
        primer_sequence.ticks_per_quarter = note_seq_mod.STANDARD_PPQ
        for pitch in primer_pitches:
            note = primer_sequence.notes.add()
            note.start_time = 0
            note.end_time = 60.0 / note_seq_mod.DEFAULT_QUARTERS_PER_MINUTE
            note.pitch = int(pitch)
            note.velocity = 100
            primer_sequence.total_time = note.end_time
    elif primer_melody is not None:
        primer_sequence = note_seq_mod.Melody(
            [int(v) for v in primer_melody]
        ).to_sequence()
    elif primer_midi is not None:
        primer_sequence = note_seq_mod.midi_file_to_sequence_proto(primer_midi)
    else:
        primer_sequence = music_pb2.NoteSequence()
        primer_sequence.ticks_per_quarter = note_seq_mod.STANDARD_PPQ

    model_mod = importlib.import_module(
        "magenta.models.performance_rnn.performance_model"
    )
    gen_mod = importlib.import_module(
        "magenta.models.performance_rnn.performance_sequence_generator"
    )
    config_obj = model_mod.default_configs[config_id]
    generator = gen_mod.PerformanceRnnSequenceGenerator(
        model=model_mod.PerformanceRnnModel(config_obj),
        details=config_obj.details,
        steps_per_second=config_obj.steps_per_second,
        num_velocity_bins=config_obj.num_velocity_bins,
        control_signals=config_obj.control_signals,
        optional_conditioning=config_obj.optional_conditioning,
        checkpoint=checkpoint,
        bundle=bundle,
        note_performance=config_obj.note_performance,
    )
    # Total seconds: steps are 1/steps_per_second each (10 ms upstream).
    total_seconds = float(num_steps) / generator.steps_per_second
    generate_section_start = primer_sequence.total_time
    if generate_section_start >= total_seconds:
        raise MagentaConfigError(
            "Priming sequence is longer than the total number of steps "
            f"requested (primer ends at {generate_section_start:.2f}s, "
            f"total is {total_seconds:.2f}s); shorten the primer or raise "
            "num_steps."
        )
    options = _rnn_generate_options(
        mods,
        temperature=temperature,
        beam_size=beam_size,
        branch_factor=branch_factor,
        steps_per_iteration=steps_per_iteration,
    )
    options.generate_sections.add(
        start_time=generate_section_start, end_time=total_seconds
    )
    if generator.control_signals:
        known = {c.name for c in generator.control_signals}
        for name, value in (controls or {}).items():
            if name not in known:
                raise MagentaConfigError(
                    f"Unknown control signal {name!r} for config "
                    f"{config_id!r}; expected one of: "
                    + ", ".join(sorted(known))
                )
            options.args[name].string_value = str(value)
    elif controls:
        raise MagentaConfigError(
            f"Config {config_id!r} conditions on no control signals; "
            "controls must be empty."
        )
    if disable_conditioning is not None:
        options.args["disable_conditioning"].string_value = str(
            disable_conditioning
        )
    sequences: list[Any] = []
    with generator:
        for _ in range(num_outputs):
            sequences.append(generator.generate(primer_sequence, options))
    midi_paths = _write_midi_files(
        note_seq_mod, sequences, output_dir, "performance_rnn"
    )
    return {
        "family": "performance_rnn",
        "config": config_id,
        "num_outputs": num_outputs,
        "temperature": temperature,
        "qpm": None,
        "midi_files": midi_paths,
        "output_dir": str(Path(output_dir)),
    }


def generate_magenta_music_vae(
    *,
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    mode: str = "sample",
    input_midi_1: str | None = None,
    input_midi_2: str | None = None,
    num_outputs: int = 1,
    temperature: float = 0.5,
    length: int | None = None,
    output_dir: str | Path,
) -> dict[str, Any]:
    """Sample / interpolate with MusicVAE (offline, local files).

    ``mode`` is ``sample`` (fresh latent samples) or ``interpolate``
    (spherical interpolation between two input MIDIs, which are then
    both required). ``bundle_file`` is accepted for symmetry with the
    RNN tools but MusicVAE has no bundle format upstream — passing one
    fails fast with a clear error. ``length`` is the output sequence
    length in steps (default: the config's ``max_seq_len``).
    """
    if bundle_file is not None:
        raise MagentaConfigError(
            "MusicVAE has no generator-bundle format upstream; pass "
            "checkpoint_file (a checkpoint file or directory) instead of "
            "bundle_file."
        )
    config_id = _validate_family_config("music_vae", config)
    mode_clean = (mode or "").strip().lower()
    if mode_clean not in ("sample", "interpolate"):
        raise MagentaConfigError(
            f"mode must be 'sample' or 'interpolate': got {mode!r}"
        )
    checkpoint, _ = _validate_checkpoint_or_bundle(checkpoint_file, None)
    num_outputs = _validate_num_outputs(num_outputs)
    temperature = _validate_temperature(temperature)
    if length is not None and not 16 <= int(length) <= MAX_MUSIC_VAE_LENGTH:
        raise MagentaConfigError(
            f"length must be in 16..{MAX_MUSIC_VAE_LENGTH}: got {length!r}"
        )
    input_1 = _validate_midi_file(input_midi_1, "input_midi_1")
    input_2 = _validate_midi_file(input_midi_2, "input_midi_2")
    if mode_clean == "interpolate" and (input_1 is None or input_2 is None):
        raise MagentaConfigError(
            "mode 'interpolate' requires both input_midi_1 and input_midi_2."
        )
    mods = _ensure_magenta()
    note_seq_mod = mods["note_seq"]
    configs_mod = importlib.import_module("magenta.models.music_vae.configs")
    trained_mod = importlib.import_module(
        "magenta.models.music_vae.trained_model"
    )
    if config_id not in configs_mod.CONFIG_MAP:
        raise MagentaConfigError(
            f"Unknown music_vae config {config_id!r}."
        )
    config_obj = configs_mod.CONFIG_MAP[config_id]
    config_obj.data_converter.max_tensors_per_item = None
    model = trained_mod.TrainedModel(
        config_obj,
        batch_size=min(8, num_outputs),
        checkpoint_dir_or_path=checkpoint,
    )
    try:
        if mode_clean == "interpolate":
            input_ns_1 = note_seq_mod.midi_file_to_note_sequence(input_1)
            input_ns_2 = note_seq_mod.midi_file_to_note_sequence(input_2)
            # Mirror the upstream _check_extract_examples gate: each input
            # must extract exactly one example under this config's
            # converter (e.g. one 2-bar window for cat-mel_2bar_small).
            # Without it, encode() raises a bare
            # MultipleExtractedExamplesError from inside the model.
            for label, path, ns in (
                ("input_midi_1", input_1, input_ns_1),
                ("input_midi_2", input_2, input_ns_2),
            ):
                extracted = config_obj.data_converter.to_tensors(ns)
                count = len(extracted.inputs)
                if count == 0:
                    raise MagentaConfigError(
                        f"No examples extracted from {label} ({path}) "
                        f"under config {config_id!r}: the MIDI does not "
                        "contain a valid input window for this config. "
                        "Try another MIDI file."
                    )
                if count > 1:
                    raise MagentaConfigError(
                        f"{count} examples extracted from {label} ({path}) "
                        f"under config {config_id!r}; interpolation needs "
                        "exactly one input window per MIDI. Trim the MIDI "
                        "to a single window (e.g. one 2-bar phrase for a "
                        "2bar config) and retry."
                    )
            _, mu, _ = model.encode([input_ns_1, input_ns_2])
            import numpy as _np

            def _slerp(p0: Any, p1: Any, t: float) -> Any:
                omega = _np.arccos(
                    _np.clip(
                        _np.dot(p0 / _np.linalg.norm(p0),
                                p1 / _np.linalg.norm(p1)),
                        -1, 1,
                    )
                )
                so = _np.sin(omega)
                if so == 0:
                    return (1.0 - t) * p0 + t * p1
                return (
                    _np.sin((1.0 - t) * omega) / so * p0
                    + _np.sin(t * omega) / so * p1
                )

            z = _np.array([
                _slerp(mu[0], mu[1], t)
                for t in _np.linspace(0, 1, num_outputs)
            ])
            results = model.decode(
                length=(length if length is not None
                        else config_obj.hparams.max_seq_len),
                z=z,
                temperature=temperature,
            )
        else:
            results = model.sample(
                n=num_outputs,
                length=(length if length is not None
                        else config_obj.hparams.max_seq_len),
                temperature=temperature,
            )
    finally:
        # TrainedModel has no close() upstream; close its TF session
        # directly so a long-lived server process does not leak one
        # session per MusicVAE call.
        sess = getattr(model, "_sess", None)
        if sess is not None:
            try:
                sess.close()
            except Exception:
                pass
    midi_paths = _write_midi_files(
        note_seq_mod, list(results), output_dir, "music_vae"
    )
    return {
        "family": "music_vae",
        "config": config_id,
        "mode": mode_clean,
        "num_outputs": num_outputs,
        "temperature": temperature,
        "qpm": None,
        "midi_files": midi_paths,
        "output_dir": str(Path(output_dir)),
    }
