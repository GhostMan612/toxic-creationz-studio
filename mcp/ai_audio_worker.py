"""Out-of-process hybrid AI audio stem generator & separator for Toxic Creationz Studio.

Tries optional local/cloud integrations (Arioso, Suno, ElevenLabs, Demucs) when
installed/configured and seamlessly falls back to deterministic zero-dependency
stereo 44.1 kHz 16-bit PCM synthesis and spectral stem separation so offline
workflows and headless CI stay reliable.
"""

from __future__ import annotations

import argparse
from array import array
import hashlib
import importlib
import importlib.util
import inspect
import json
import math
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import tempfile
import threading
import time
import wave
from typing import Any, Callable

from tcs_audio_caps import check_audio_input_cap

#==============================================================================
# Atomic worker outputs + export-path choke point (recon6 batch B-EXPORT:
# Q-02 + F-02 + Q-03, Python mirror of src/ExportPathGuard.h).
#
# Core invariant, same as the C++ side: a failed write must leave the
# previous good file byte-identical. Every worker output below is written
# to a `.tmp` sibling and moved into place with os.replace (atomic on one
# filesystem); on any failure only the `.tmp` is removed, never the
# destination. `resolve_safe_export_path` is the one choke point for
# caller-chosen output paths: only .wav targets, never the protected file
# (the open project), and — when the caller supplies an allowed root —
# never outside that root (resolve() + is_relative_to(), the same pattern
# voice_clone_worker._resolve_voice_dir uses).
#==============================================================================

_AUDIO_EXPORT_EXTENSIONS = frozenset({".wav"})


def _tmp_sibling(path: Path) -> Path:
    return path.with_name(path.name + ".tmp")


def _write_bytes_atomic(path: Path, data: bytes) -> None:
    """Write bytes to `path` via a `.tmp` sibling + os.replace.

    On any failure the previous file at `path` is left untouched and the
    `.tmp` is removed.
    """
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = _tmp_sibling(path)
    try:
        tmp.write_bytes(data)
        os.replace(tmp, path)
    except BaseException:
        try:
            tmp.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def _write_wav_atomic(path: Path, write_fn: Callable[[Path], None]) -> None:
    """Write a WAV to `path` via a `.tmp` sibling + os.replace.

    `write_fn(tmp_path)` does the actual wave writing against the temp
    path. On any failure the previous file at `path` is left untouched
    and the `.tmp` is removed.
    """
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = _tmp_sibling(path)
    try:
        write_fn(tmp)
    except BaseException:
        try:
            tmp.unlink(missing_ok=True)
        except OSError:
            pass
        raise
    try:
        os.replace(tmp, path)
    except BaseException:
        try:
            tmp.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def _is_safe_export_file_name(name: str) -> bool:
    """Python mirror of tcs::isSafeExportFileName: a single plain file name.

    Rejects empty names, `.` / `..`, separators, NUL, drive/ADS colons and
    absolute paths, so a caller-chosen stem/layer name can never escape its
    output directory via getChildFile-style joins.
    """
    if not name or name in (".", ".."):
        return False
    if "/" in name or "\\" in name or "\x00" in name or ":" in name:
        return False
    return not Path(name).is_absolute()


def resolve_safe_export_path(
    output_path: str | Path,
    *,
    allowed_root: str | Path | None = None,
    protected_path: str | Path | None = None,
) -> Path:
    """Choke point for a caller-chosen worker output path.

    Refuses: an empty path; a non-.wav target (a worker output must never
    overwrite a project file, a script, or anything else); the protected
    file itself (the open project, when the caller knows it); and — when
    `allowed_root` is given — any path that resolves outside that root
    (`..` traversal included). Returns the resolved absolute path.
    """
    raw = str(output_path).strip()
    if not raw:
        raise ValueError("output_path is required")
    out = Path(raw)
    if out.suffix.lower() not in _AUDIO_EXPORT_EXTENSIONS:
        raise ValueError(f"Only .wav exports are allowed (got {out.suffix!r})")
    resolved = out.resolve()
    if protected_path is not None:
        protected = Path(protected_path).resolve()
        if resolved == protected:
            raise ValueError(f"Refusing to overwrite the protected file: {resolved}")
    if allowed_root is not None:
        root = Path(allowed_root).resolve()
        if not resolved.is_relative_to(root):
            raise ValueError(f"Export path is outside the allowed root: {resolved}")
    return resolved


from mcp_guards import WorkerCancelledError, current_stop_event

_NOTE_OFFSETS: dict[str, int] = {
    "c": 0,
    "c#": 1,
    "db": 1,
    "d": 2,
    "d#": 3,
    "eb": 3,
    "e": 4,
    "f": 5,
    "f#": 6,
    "gb": 6,
    "g": 7,
    "g#": 8,
    "ab": 8,
    "a": 9,
    "a#": 10,
    "bb": 10,
    "b": 11,
}


_SAFE_STEM_RE = re.compile(r"^[A-Za-z0-9_-]{1,64}$")


def _validate_stem_name(stem: str) -> str:
    """Reject stem names that could escape the output dir (P-03).

    Same 1-64 chars of [A-Za-z0-9_-] rule as voice ids: ``../escape``,
    absolute paths, and separators never reach the ``root / f"{stem}.wav"``
    join below.
    """
    cleaned = stem.strip()
    if not _SAFE_STEM_RE.fullmatch(cleaned):
        raise ValueError(f"stem name must be 1-64 chars of [A-Za-z0-9_-]: {stem!r}")
    return cleaned


def parse_root_midi(key: str) -> tuple[int, bool]:
    """Parse a musical key string (e.g. 'Am', 'F#m', 'Bb') into (midi_root, is_minor)."""
    cleaned = key.strip().lower()
    if not cleaned:
        return (45, True)

    match = re.match(r"^([a-g][#b]?)(.*)$", cleaned)
    if match is None:
        return (45, True)

    note_token, suffix = match.group(1), match.group(2).strip()
    pitch_class = _NOTE_OFFSETS.get(note_token, 9)
    is_minor = "maj" not in suffix and ("m" in suffix or "min" in suffix)
    return (36 + pitch_class, is_minor)


def _midi_to_hz(midi_note: int) -> float:
    return 440.0 * (2.0 ** ((midi_note - 69) / 12.0))


# W2-15h (P-07): cloud-adapter pins. Each optional adapter is resolved
# against an expected PyPI distribution + minimum version via
# importlib.metadata BEFORE it is called. A module that imports but has no
# recorded distribution/version (e.g. a stray file on sys.path shadowing
# the real package) is refused, never called — the prompt, output path, and
# ambient environment (which carries the API keys) are handed only to a
# package whose provenance is on record. Refusal falls back to the
# deterministic synth, exactly like a missing adapter.
#
# Pins are also recorded in mcp/requirements-optional.txt (commented out:
# the adapters are opt-in, installed only when that backend is used).
# - elevenlabs: verified live 2026-12-09 — PyPI latest 2.82.0; the adapter
#   probes module-level callables, so re-verify against 2.x before
#   relying on it (the 1.x line is the shape this adapter was written
#   against; the floor below is a minimum, not a tested version).
# - arioso / suno: no official PyPI distribution was verified for these
#   bare names at build time — the floor is recorded so "which suno?"
#   has an answer, and the distribution name MUST be verified at install
#   time before uncommenting the pin.
# Adapters read their keys from the environment only (SUNO_API_KEY,
# ELEVENLABS_API_KEY); no key is ever passed as an argument to an adapter.
_ADAPTER_MIN_VERSIONS: dict[str, str] = {
    "arioso": "0.1.0",
    "suno": "0.1.0",
    "elevenlabs": "1.0.0",
}


def _parse_version(version: str) -> tuple[int, ...]:
    """Parse a dotted version into comparable ints (no new dependency)."""
    parts: list[int] = []
    for piece in str(version).strip().split("."):
        digits = "".join(ch for ch in piece if ch.isdigit())
        parts.append(int(digits) if digits else 0)
    return tuple(parts) or (0,)


def _check_adapter(dist_name: str) -> tuple[bool, str]:
    """Resolve an adapter distribution against its pin (W2-15h).

    Returns (ok, detail): ok is True only when the distribution is
    installed, reports a version, and meets the minimum in
    _ADAPTER_MIN_VERSIONS. A missing distribution is (False, "not
    installed"); an installed-but-unversioned one is refused with a clear
    reason so the caller can fall back instead of calling unknown code.
    """
    minimum = _ADAPTER_MIN_VERSIONS.get(dist_name, "0")
    try:
        import importlib.metadata

        version = importlib.metadata.version(dist_name)
    except Exception:
        return (False, f"{dist_name} adapter refused: no distribution metadata "
                       f"recorded for {dist_name!r} (minimum {minimum}); "
                       "refusing to call an unpinned package")
    if not version:
        return (False, f"{dist_name} adapter refused: installed package "
                       f"reports no version (minimum {minimum}); refusing "
                       "to call an unpinned package")
    if _parse_version(version) < _parse_version(minimum):
        return (False, f"{dist_name} adapter refused: installed version "
                       f"{version} is below the pinned minimum {minimum}")
    return (True, version)


def _try_arioso_generate(
    prompt: str, duration_sec: float, output_path: Path
) -> tuple[dict[str, Any] | None, str]:
    """Best-effort optional Arioso integration; returns (result_or_None, reason).

    The API key (when one exists) is read by the adapter from the
    environment; no key is passed as an argument. W2-15h: the adapter is
    resolved against its pin before it is called; an unpinned adapter is
    refused and the caller falls back to the synth.
    """
    try:
        import importlib

        arioso = importlib.import_module("arioso")
    except Exception:
        return (None, "arioso package not installed")
    ok, detail = _check_adapter("arioso")
    if not ok:
        return (None, detail)

    output_path.parent.mkdir(parents=True, exist_ok=True)
    clamped_dur = max(0.5, min(60.0, float(duration_sec)))

    for fn_name in ("generate_wav", "generate_audio", "generate"):
        fn = getattr(arioso, fn_name, None)
        if callable(fn):
            try:
                fn(prompt=prompt, duration=clamped_dur, output_path=str(output_path))
                if output_path.is_file() and output_path.stat().st_size > 44:
                    return (
                        {
                            "backend": "arioso",
                            "backend_used": "arioso",
                            "fallback_reason": "",
                            "output_path": str(output_path.resolve()),
                            "sample_rate": 44100,
                            "channels": 2,
                            "duration_sec": clamped_dur,
                            "prompt": prompt,
                        },
                        "",
                    )
            except Exception as exc:
                return (None, f"arioso invocation failed: {exc}")

    return (None, "arioso entry point unavailable")


def _try_suno_generate(
    prompt: str, duration_sec: float, output_path: Path
) -> tuple[dict[str, Any] | None, str]:
    """Optional lazy Suno adapter requiring SUNO_API_KEY + suno package.

    The key is read from the environment; no key is passed as an argument.
    W2-15h: resolved against its pin before it is called; an unpinned
    adapter is refused and the caller falls back to the synth.
    """
    if not os.environ.get("SUNO_API_KEY", "").strip():
        return (None, "SUNO_API_KEY not set")
    try:
        import importlib

        suno_mod = importlib.import_module("suno")
    except Exception:
        return (None, "suno package not installed")
    ok, detail = _check_adapter("suno")
    if not ok:
        return (None, detail)

    output_path.parent.mkdir(parents=True, exist_ok=True)
    clamped_dur = max(0.5, min(60.0, float(duration_sec)))
    for fn_name in ("generate_wav", "generate"):
        fn = getattr(suno_mod, fn_name, None)
        if callable(fn):
            try:
                fn(prompt=prompt, duration=clamped_dur, output_path=str(output_path))
                if output_path.is_file() and output_path.stat().st_size > 44:
                    return (
                        {
                            "backend": "suno",
                            "backend_used": "suno",
                            "fallback_reason": "",
                            "output_path": str(output_path.resolve()),
                            "sample_rate": 44100,
                            "channels": 2,
                            "duration_sec": clamped_dur,
                            "prompt": prompt,
                        },
                        "",
                    )
            except Exception as exc:
                return (None, f"suno invocation failed: {exc}")
    return (None, "suno entry point unavailable")


def _try_elevenlabs_generate(
    prompt: str, duration_sec: float, output_path: Path
) -> tuple[dict[str, Any] | None, str]:
    """Optional lazy ElevenLabs adapter requiring ELEVENLABS_API_KEY + elevenlabs package.

    The key is read from the environment; no key is passed as an argument.
    W2-15h: resolved against its pin before it is called; an unpinned
    adapter is refused and the caller falls back to the synth.
    """
    if not os.environ.get("ELEVENLABS_API_KEY", "").strip():
        return (None, "ELEVENLABS_API_KEY not set")
    try:
        import importlib

        el_mod = importlib.import_module("elevenlabs")
    except Exception:
        return (None, "elevenlabs package not installed")
    ok, detail = _check_adapter("elevenlabs")
    if not ok:
        return (None, detail)

    output_path.parent.mkdir(parents=True, exist_ok=True)
    clamped_dur = max(0.5, min(60.0, float(duration_sec)))
    for fn_name in ("generate_sound_effect", "generate"):
        fn = getattr(el_mod, fn_name, None)
        if callable(fn):
            try:
                audio_bytes = fn(text=prompt, duration_seconds=clamped_dur)
                if isinstance(audio_bytes, (bytes, bytearray)) and len(audio_bytes) > 44:
                    _write_bytes_atomic(output_path, bytes(audio_bytes))
                    return (
                        {
                            "backend": "elevenlabs",
                            "backend_used": "elevenlabs",
                            "fallback_reason": "",
                            "output_path": str(output_path.resolve()),
                            "sample_rate": 44100,
                            "channels": 2,
                            "duration_sec": clamped_dur,
                            "prompt": prompt,
                        },
                        "",
                    )
            except Exception as exc:
                return (None, f"elevenlabs invocation failed: {exc}")
    return (None, "elevenlabs entry point unavailable")


def _synthesize_fallback_wav(
    prompt: str,
    duration_sec: float,
    output_path: Path,
    key: str = "Am",
    bpm: float = 124.0,
    fallback_reason: str = "",
) -> dict[str, Any]:
    """Synthesize a stereo 44.1 kHz 16-bit PCM chord + tempo-synced arp WAV."""
    sample_rate = 44100
    clamped_dur = max(0.5, min(60.0, float(duration_sec)))
    clamped_bpm = max(40.0, min(240.0, float(bpm)))
    total_frames = int(round(clamped_dur * sample_rate))

    root_midi, is_minor = parse_root_midi(key)
    third_offset = 3 if is_minor else 4
    scale_notes = (
        root_midi,
        root_midi + third_offset,
        root_midi + 7,
        root_midi + 12,
        root_midi + 12 + third_offset,
        root_midi + 19,
    )

    f_bass = _midi_to_hz(root_midi)
    f_third = _midi_to_hz(root_midi + third_offset)
    f_fifth = _midi_to_hz(root_midi + 7)
    arp_freqs = [_midi_to_hz(n + 12) for n in scale_notes]

    digest = hashlib.sha256(prompt.encode("utf-8")).digest()
    detune_ratio = 1.0 + ((digest[0] % 9) - 4) * 0.0008
    arp_step_offset = digest[1] % len(arp_freqs)

    samples_per_eighth = max(1.0, (60.0 / clamped_bpm) * 0.5 * sample_rate)
    fade_samples = min(total_frames // 2, int(0.020 * sample_rate))

    two_pi_over_sr = (2.0 * math.pi) / sample_rate
    w_bass = f_bass * two_pi_over_sr
    w_third_l = f_third * two_pi_over_sr
    w_third_r = (f_third * detune_ratio) * two_pi_over_sr
    w_fifth = f_fifth * two_pi_over_sr

    pcm = array("h", [0]) * (total_frames * 2)
    arp_phase = 0.0

    # P-09: poll the stop event so a cancelled/timed-out stem-gen call stops
    # the synthesis loop instead of running to completion unobserved.
    stop = current_stop_event.get()
    for i in range(total_frames):
        if stop is not None and stop.is_set() and (i & 0x1FFF) == 0:
            raise WorkerCancelledError("stem synthesis cancelled")
        step_pos = i / samples_per_eighth
        step_idx = int(step_pos)
        step_frac = step_pos - step_idx
        arp_freq = arp_freqs[(step_idx + arp_step_offset) % len(arp_freqs)]
        arp_phase += arp_freq * two_pi_over_sr
        arp_env = math.exp(-5.0 * step_frac)

        amp_env = 1.0
        if fade_samples > 0:
            if i < fade_samples:
                amp_env = i / fade_samples
            elif i >= total_frames - fade_samples:
                amp_env = (total_frames - 1 - i) / fade_samples

        bass_val = 0.30 * math.sin(w_bass * i) + 0.08 * math.sin(2.0 * w_bass * i)
        pad_l = 0.18 * math.sin(w_third_l * i) + 0.14 * math.sin(w_fifth * i)
        pad_r = 0.18 * math.sin(w_third_r * i) + 0.14 * math.sin(w_fifth * i)

        pan = 0.5 + 0.35 * math.sin(0.8 * step_idx)
        arp_val = 0.22 * arp_env * math.sin(arp_phase)

        left = max(-0.85, min(0.85, amp_env * (bass_val + pad_l + arp_val * (1.0 - pan))))
        right = max(-0.85, min(0.85, amp_env * (bass_val + pad_r + arp_val * pan)))

        idx2 = i * 2
        pcm[idx2] = int(left * 32767.0)
        pcm[idx2 + 1] = int(right * 32767.0)

    def _write_fallback_wav(tmp_path: Path) -> None:
        with wave.open(str(tmp_path), "wb") as wf:
            wf.setnchannels(2)
            wf.setsampwidth(2)
            wf.setframerate(sample_rate)
            wf.writeframes(pcm.tobytes())

    # Atomic (recon6 F-11): a failed synthesis leaves any previous file
    # at output_path byte-identical instead of truncating it in place.
    _write_wav_atomic(output_path, _write_fallback_wav)

    return {
        "backend": "fallback_synth",
        "backend_used": "fallback_synth",
        "fallback_reason": fallback_reason,
        "output_path": str(output_path.resolve()),
        "sample_rate": sample_rate,
        "channels": 2,
        "duration_sec": clamped_dur,
        "key": key,
        "bpm": clamped_bpm,
        "prompt": prompt,
    }


def generate_stem(
    prompt: str,
    duration_sec: float,
    output_path: str | Path,
    backend: str = "auto",
    key: str = "Am",
    bpm: float = 124.0,
    reference_wav: str | Path | None = None,
    protected_path: str | Path | None = None,
) -> dict[str, Any]:
    """Generate a stereo AI stem WAV file via optional cloud/local backends or deterministic synth fallback."""
    # Recon6 Q-02/Q-03: caller-chosen output goes through the choke point —
    # only .wav, never the protected file (the open project, when known).
    out_path = resolve_safe_export_path(output_path, protected_path=protected_path)
    norm_backend = backend.lower().strip()
    reasons: list[str] = []

    if reference_wav is not None:
        from audio_identify_worker import identify_clip

        info = identify_clip(reference_wav)
        if info.get("bpm"):
            bpm = float(info["bpm"])
        if info.get("key"):
            key = str(info["key"])
        family = (info.get("instruments") or [{}])[0].get("family", "unknown")
        prompt = f"{prompt} (conditioned by {family})"
        reasons.append(f"reference_wav={family}")

    if norm_backend in ("auto", "arioso"):
        res, reason = _try_arioso_generate(prompt, duration_sec, out_path)
        if res is not None:
            return res
        if reason:
            reasons.append(reason)
        if norm_backend == "auto":
            for adapter in (_try_suno_generate, _try_elevenlabs_generate):
                res, reason = adapter(prompt, duration_sec, out_path)
                if res is not None:
                    return res
                if reason:
                    reasons.append(reason)
    elif norm_backend == "suno":
        res, reason = _try_suno_generate(prompt, duration_sec, out_path)
        if res is not None:
            return res
        reasons.append(reason)
    elif norm_backend == "elevenlabs":
        res, reason = _try_elevenlabs_generate(prompt, duration_sec, out_path)
        if res is not None:
            return res
        reasons.append(reason)
    elif norm_backend in ("fallback", "offline"):
        reasons.append(f"explicit {norm_backend} backend selected")
    else:
        raise ValueError(f"Unsupported backend: {backend!r}")

    return _synthesize_fallback_wav(
        prompt=prompt,
        duration_sec=duration_sec,
        output_path=out_path,
        key=key,
        bpm=bpm,
        fallback_reason="; ".join(reasons),
    )


def generate_arrangement(
    prompt: str,
    output_dir: str | Path,
    key: str = "Am",
    bpm: float = 124.0,
    style: str = "trap",
    stems: tuple[str, ...] = ("drums", "bass", "lead", "pad"),
    reference_wav: str | Path | None = None,
) -> dict[str, Any]:
    """Generate one deterministic offline WAV per requested stem."""
    root = Path(output_dir)
    root.mkdir(parents=True, exist_ok=True)
    for stem in stems:
        # Recon6 Q-03: stem names are filename fragments — refuse `..` /
        # separators before they are joined onto the output dir.
        if not _is_safe_export_file_name(stem):
            raise ValueError(f"Invalid stem name: {stem!r}")
    generated: list[dict[str, Any]] = []
    for stem in stems:
        safe_stem = _validate_stem_name(stem)
        # P-09: stop between stems when the call was cancelled/timed out.
        stop = current_stop_event.get()
        if stop is not None and stop.is_set():
            raise WorkerCancelledError("arrangement generation cancelled")
        out = root / f"{safe_stem}.wav"
        result = generate_stem(
            prompt=f"{style} {stem}: {prompt}",
            duration_sec=4.0,
            output_path=out,
            backend="fallback",
            key=key,
            bpm=bpm,
            reference_wav=reference_wav,
        )
        generated.append({"stem": stem, "file_path": str(out), "result": result})
    return {"output_dir": str(root), "stems": generated}


def _read_stereo_wav(wav_path: Path) -> tuple[list[float], list[float], int]:
    """Read a PCM WAV file and return (left, right, sample_rate) in [-1, 1].

    Accepts 8/16/24/32-bit PCM (F-07, W2-15l): the DAW's own stems bounce
    at 24-bit, and the sibling readers (``audio_identify_worker._read_pcm``,
    ``voice_clone_worker._read_duration``) already accept every width —
    only this splitter was 16-bit-only. Width branches mirror
    ``_read_pcm``'s, scaled to float in [-1, 1]. The 16-bit path is
    unchanged (same ``array("h")`` decode and 1/32768 scale as before),
    so 16-bit behaviour is byte-identical. The 16-bit write path
    (``_write_stereo_wav``) is unchanged: stems are always written 16-bit.
    """
    with wave.open(str(wav_path), "rb") as wf:
        n_channels = wf.getnchannels()
        sampwidth = wf.getsampwidth()
        sample_rate = wf.getframerate()
        n_frames = wf.getnframes()
        raw = wf.readframes(n_frames)

    if sampwidth == 2:
        samples = array("h")
        samples.frombytes(raw)
        inv_scale = 1.0 / 32768.0
        flat = [s * inv_scale for s in samples]
    elif sampwidth == 1:
        flat = [(b - 128) / 128.0 for b in raw]
    elif sampwidth == 3:
        flat = [
            int.from_bytes(raw[i : i + 3], "little", signed=True) / 8388608.0
            for i in range(0, len(raw) - 2, 3)
        ]
    elif sampwidth == 4:
        flat = [
            int.from_bytes(raw[i : i + 4], "little", signed=True) / 2147483648.0
            for i in range(0, len(raw) - 3, 4)
        ]
    else:
        raise ValueError(
            f"Only 8/16/24/32-bit PCM WAV input is supported by stdlib splitter (got {sampwidth * 8}-bit)."
        )

    left: list[float] = []
    right: list[float] = []

    if n_channels == 1:
        left = list(flat)
        right = list(flat)
    else:
        for i in range(0, len(flat), n_channels):
            left.append(flat[i])
            right.append(flat[i + 1])

    return (left, right, sample_rate)


def _write_stereo_wav(wav_path: Path, left: list[float], right: list[float], sample_rate: int = 44100) -> None:
    pcm = array("h", [0]) * (len(left) * 2)
    for i, (lv, rv) in enumerate(zip(left, right)):
        l_clamped = max(-0.98, min(0.98, lv))
        r_clamped = max(-0.98, min(0.98, rv))
        pcm[i * 2] = int(l_clamped * 32767.0)
        pcm[i * 2 + 1] = int(r_clamped * 32767.0)

    def _write(tmp_path: Path) -> None:
        with wave.open(str(tmp_path), "wb") as wf:
            wf.setnchannels(2)
            wf.setsampwidth(2)
            wf.setframerate(sample_rate)
            wf.writeframes(pcm.tobytes())

    # Atomic (recon6 F-11): a failed write leaves any previous file at
    # wav_path byte-identical instead of truncating it in place.
    _write_wav_atomic(wav_path, _write)


# P-09 / M-B3: env passed to the Demucs child. Minimal allowlist only:
# PATH (to find the demucs entry point / torch), temp dirs, home (torch
# cache), locale. No API keys or other secrets are inherited by the child.
_DEMUCS_ENV_ALLOWLIST = (
    "PATH",
    "SystemRoot",
    "SYSTEMROOT",
    "TEMP",
    "TMP",
    "HOME",
    "USERPROFILE",
    "LANG",
    "LC_ALL",
)


def _scrubbed_env() -> dict[str, str]:
    """Minimal scrubbed environment for a spawned audio child process."""
    return {k: v for k, v in os.environ.items() if k in _DEMUCS_ENV_ALLOWLIST}


def _kill_process_group(proc: subprocess.Popen) -> None:
    """Reap a spawned child and its whole process group (M-B3).

    The child is started with ``start_new_session=True``, so on POSIX it is
    a process-group leader and ``killpg`` takes the group (Demucs spawns
    torch workers) with it. On Windows there is no ``killpg``; the child
    itself is killed and the group reaping is best-effort only.
    """
    try:
        if os.name == "posix":
            os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
        else:
            proc.kill()
    except Exception:
        try:
            proc.kill()
        except Exception:
            pass
    try:
        proc.wait(timeout=10)
    except Exception:
        pass


def _try_demucs_separate(
    input_path: Path,
    output_dir: Path,
    stop_event: threading.Event | None = None,
) -> tuple[dict[str, str] | None, str]:
    """Optional lazy Demucs CLI/module separation.

    Runs Demucs as a ``Popen`` child in its own session so a cancelled call
    can kill the whole process group (M-B3), polling the stop event while
    the child runs (P-09). A plain ``subprocess.run(..., timeout=180)``
    could only abandon the wait, never stop the work (DELTA-P-01).
    """
    demucs_exe = shutil.which("demucs")
    if demucs_exe is None:
        return (None, "demucs executable/package not installed")

    stop = stop_event if stop_event is not None else current_stop_event.get()
    try:
        output_dir.mkdir(parents=True, exist_ok=True)
        proc = subprocess.Popen(
            [demucs_exe, "-o", str(output_dir), str(input_path)],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            start_new_session=True,
            env=_scrubbed_env(),
        )
        deadline = time.monotonic() + 180
        while True:
            if stop is not None and stop.is_set():
                _kill_process_group(proc)
                return (None, "demucs separation cancelled")
            rc = proc.poll()
            if rc is not None:
                break
            if time.monotonic() >= deadline:
                _kill_process_group(proc)
                return (None, "demucs separation timed out after 180 s")
            time.sleep(0.05)
        _out, err = proc.communicate()
        if rc != 0:
            detail = err.decode("utf-8", errors="replace").strip()[-500:]
            return (None, f"demucs separation failed: exit {rc}: {detail}")
        stem_map: dict[str, str] = {}
        for stem in ("drums", "bass", "vocals", "other"):
            found = list(output_dir.rglob(f"{stem}.wav"))
            if found:
                stem_map[stem] = str(found[0].resolve())
        if len(stem_map) == 4:
            return (stem_map, "")
        return (None, "demucs completed without all 4 stem WAVs")
    except Exception as exc:
        return (None, f"demucs separation failed: {exc}")


_MODEL_SUFFIXES = (".onnx", ".pth", ".ckpt", ".th", ".yaml")


# UVR5 Phase A: arch taxonomy for locally installed models. The names are
# the ones audio-separator documents in its model list (the UVR v5 model
# zoo): VR Architecture (.pth HP-* models), MDX-Net (.onnx), MDX23C,
# BS-RoFormer and MelBand RoFormer (.ckpt, MDXC arch in audio-separator),
# Demucs v3/v4 (.yaml configs + .pth weights; htdemucs_6s is the 6-stem
# variant with guitar + piano). Classification is filename-heuristic: a
# model file carries no reliable arch tag of its own, so an unknown name
# stays "UVR5" with no stem claims rather than a guessed arch.
_UVR5_STEMS_2 = ("vocals", "instrumental")
_UVR5_STEMS_4 = ("vocals", "drums", "bass", "other")
_UVR5_STEMS_6 = ("vocals", "drums", "bass", "guitar", "piano", "other")


def _classify_uvr5_model(name: str) -> tuple[str, tuple[str, ...]]:
    """Arch + separable stems for a UVR5 model file stem.

    Returns ("UVR5", ()) for an unrecognised name: no arch claim, no stem
    claim. Callers must not invent parameters for an unclassified model.
    """
    lowered = name.lower()
    if "demucs" in lowered or "htdemucs" in lowered or "hdemucs" in lowered:
        if "6s" in lowered:
            return ("Demucs v4", _UVR5_STEMS_6)
        if "htdemucs" in lowered or "hdemucs" in lowered:
            return ("Demucs v4", _UVR5_STEMS_4)
        return ("Demucs v3", _UVR5_STEMS_4)
    if "mdx23c" in lowered:
        return ("MDX23C", _UVR5_STEMS_2)
    if "roformer" in lowered:
        if "mel_band" in lowered or "melband" in lowered:
            return ("MelBand RoFormer", _UVR5_STEMS_2)
        return ("BS-RoFormer", _UVR5_STEMS_2)
    if "mdx" in lowered:
        return ("MDX-Net", _UVR5_STEMS_2)
    if "vr" in lowered or ("hp" in lowered and "uvr" in lowered):
        return ("VR Architecture", _UVR5_STEMS_2)
    return ("UVR5", ())


def parse_uvr5_stem_name(output_path: str | Path) -> str:
    """Canonical stem name from an audio-separator output filename.

    Outputs are named like ``song_(Vocals)_model_x.wav``; the parenthesised
    token is the stem. The LAST token wins: when the input filename itself
    carries a stem token (secondary pass — the input IS a stem file), the
    output's own stem must not be relabelled by the input's token.
    Falls back to the file stem, lower-cased.
    """
    stem = Path(output_path).stem
    matches = re.findall(
        r"\((vocals|instrumental|drums|bass|guitar|piano|other)\)",
        stem,
        re.IGNORECASE,
    )
    if matches:
        return matches[-1].lower()
    return stem.lower()


def _default_uvr5_dirs() -> list[Path]:
    roots = [
        Path.home() / "UVR5",
        Path.home() / "Documents" / "UVR5",
        Path(os.environ.get("UVR5_MODELS_DIR", "")) if os.environ.get("UVR5_MODELS_DIR") else None,
    ]
    return [p for p in roots if p is not None]


def discover_uvr5_models(uvr5_models_dir: str | Path | None = None) -> dict[str, Any]:
    """Catalog locally installed UVR5 / audio-separator models without downloading.

    Each model carries its filename (needed by audio-separator's
    ``load_model(model_filename=...)``), its arch taxonomy and the stems it
    can separate. A ``.yaml`` file is only a model when it is a Demucs
    config (htdemucs/hdemucs/demucs); any other yaml is skipped.
    """
    roots = [Path(uvr5_models_dir)] if uvr5_models_dir else _default_uvr5_dirs()
    models: list[dict[str, Any]] = []
    seen: set[str] = set()
    for root in roots:
        if not root.is_dir():
            continue
        for candidate in sorted(root.rglob("*")):
            if candidate.suffix.lower() not in _MODEL_SUFFIXES or not candidate.is_file():
                continue
            if candidate.suffix.lower() == ".yaml":
                lowered = candidate.stem.lower()
                if "demucs" not in lowered and "htdemucs" not in lowered and "hdemucs" not in lowered:
                    continue
            arch, stems = _classify_uvr5_model(candidate.stem)
            key = str(candidate.resolve())
            if key in seen:
                continue
            seen.add(key)
            models.append({
                "name": candidate.stem,
                "filename": candidate.name,
                "arch": arch,
                "stems": list(stems),
                "stem_count": len(stems),
                "path": str(candidate.resolve()),
            })
    return {"models_dir": str(roots[0].resolve()) if roots else "", "models": models}


# --- UVR5 Phase A: per-model parameters -------------------------------
# Generic parameter names TCS accepts, mapped onto the audio-separator
# per-arch dicts documented for 0.44.0 (PyPI). Only keys the caller
# supplies are forwarded; the library applies its own defaults for the
# rest, so TCS never hard-codes a library default a later release may
# change. Ranges are the ones the library documents; out-of-range values
# raise ValueError instead of being silently clamped.
#
# NOT exposed, deliberately:
# - use_autocast: the library says "Do not use for CPU inference" and
#   TCS runs CPU-only here.
# - chunk_duration: a CLI-only option, not a Separator parameter in 0.44.
# - ensemble_preset: the library's named presets (vocal_balanced,
#   karaoke, ...) pick their own models, which the library would
#   DOWNLOAD when absent. TCS ensembles only ever run models already
#   installed locally, so presets stay unwired until their model lists
#   can be checked against the local catalog first.
_MDX_PARAM_KEYS = frozenset({"hop_length", "segment_size", "overlap", "batch_size", "enable_denoise"})
_VR_PARAM_KEYS = frozenset({"batch_size", "window_size", "aggression", "enable_tta", "enable_post_process", "post_process_threshold", "high_end_process"})
_DEMUCS_PARAM_KEYS = frozenset({"segment_size", "shifts", "overlap", "segments_enabled"})
_MDXC_PARAM_KEYS = frozenset({"segment_size", "override_model_segment_size", "batch_size", "overlap", "pitch_shift"})
_COMMON_PARAM_KEYS = frozenset({"normalization_threshold", "amplification_threshold", "sample_rate", "output_single_stem", "invert_using_spec", "use_soundfile"})
_UVR5_CANONICAL_STEMS = frozenset({"vocals", "instrumental", "drums", "bass", "guitar", "piano", "other"})


def _slug(text: str) -> str:
    return re.sub(r"[^A-Za-z0-9_-]+", "_", str(text)).strip("_")[:64] or "model"


def _copy_file_atomic(src: Path, dest: Path) -> None:
    """Copy a file into place via a `.tmp` sibling + os.replace."""
    dest.parent.mkdir(parents=True, exist_ok=True)
    tmp = _tmp_sibling(dest)
    try:
        shutil.copyfile(src, tmp)
        os.replace(tmp, dest)
    except BaseException:
        try:
            tmp.unlink(missing_ok=True)
        except OSError:
            pass
        raise


def _check_uvr5_stop(stop: threading.Event | None) -> None:
    if stop is not None and stop.is_set():
        raise WorkerCancelledError("stem separation cancelled")


def _check_model_param(name: str, value: Any, arch: str) -> Any:
    """Type + range check one generic model parameter. Returns the value (normalised)."""
    if name == "segment_size":
        if arch in ("Demucs v3", "Demucs v4") and value == "Default":
            return value
        if not isinstance(value, int) or isinstance(value, bool) or value <= 0:
            raise ValueError(f"segment_size must be a positive int, got {value!r}")
        if arch in ("Demucs v3", "Demucs v4") and value > 100:
            raise ValueError(f"segment_size for Demucs must be 1-100 or 'Default', got {value!r}")
        return value
    if name == "overlap":
        if arch in ("BS-RoFormer", "MelBand RoFormer"):
            if not isinstance(value, (int, float)) or isinstance(value, bool) or not 2 <= value <= 50:
                raise ValueError(f"overlap for MDXC models must be 2-50, got {value!r}")
        elif not isinstance(value, (int, float)) or isinstance(value, bool) or not 0.001 <= value <= 0.999:
            raise ValueError(f"overlap must be 0.001-0.999, got {value!r}")
        return value
    if name in ("batch_size", "window_size", "hop_length", "shifts"):
        floor = 0 if name == "shifts" else 1
        if not isinstance(value, int) or isinstance(value, bool) or value < floor:
            raise ValueError(f"{name} must be an int >= {floor}, got {value!r}")
        return value
    if name == "aggression":
        if not isinstance(value, (int, float)) or isinstance(value, bool) or not -100 <= value <= 100:
            raise ValueError(f"aggression must be -100..100, got {value!r}")
        return value
    if name == "post_process_threshold":
        if not isinstance(value, (int, float)) or isinstance(value, bool) or not 0.1 <= value <= 0.3:
            raise ValueError(f"post_process_threshold must be 0.1-0.3, got {value!r}")
        return value
    if name == "pitch_shift":
        if not isinstance(value, (int, float)) or isinstance(value, bool) or not -12 <= value <= 12:
            raise ValueError(f"pitch_shift must be -12..12 semitones, got {value!r}")
        return value
    if name in ("normalization_threshold", "amplification_threshold"):
        if not isinstance(value, (int, float)) or isinstance(value, bool) or not 0.0 <= value <= 1.0:
            raise ValueError(f"{name} must be 0.0-1.0, got {value!r}")
        return value
    if name == "sample_rate":
        if not isinstance(value, int) or isinstance(value, bool) or not 8000 <= value <= 192000:
            raise ValueError(f"sample_rate must be an int 8000-192000, got {value!r}")
        return value
    if name == "output_single_stem":
        if not isinstance(value, str) or value.strip().lower() not in _UVR5_CANONICAL_STEMS:
            raise ValueError(f"output_single_stem must be one of {sorted(_UVR5_CANONICAL_STEMS)}, got {value!r}")
        return value.strip().lower().capitalize()
    if name in ("enable_denoise", "enable_tta", "enable_post_process", "high_end_process",
                "segments_enabled", "override_model_segment_size", "invert_using_spec", "use_soundfile"):
        if not isinstance(value, bool):
            raise ValueError(f"{name} must be a bool, got {value!r}")
        return value
    raise ValueError(f"unhandled model param {name!r}")


def _validate_model_params(arch: str, model_params: dict[str, Any] | None) -> tuple[dict[str, Any], dict[str, Any]]:
    """Map generic TCS model params onto audio-separator constructor kwargs.

    Returns (arch_kwargs, common_kwargs). An unclassified arch ("UVR5")
    cannot be mapped, so any supplied param raises instead of being
    silently dropped. MDX23C routes through mdx_params (same MDX
    inference path as MDX-Net in UVR) — assumed, flag for a live install
    to confirm.
    """
    if not model_params:
        return ({}, {})
    if not isinstance(model_params, dict):
        raise ValueError("model_params must be a dict")
    if arch in ("MDX-Net", "MDX23C"):
        allowed, key = _MDX_PARAM_KEYS, "mdx_params"
    elif arch == "VR Architecture":
        allowed, key = _VR_PARAM_KEYS, "vr_params"
    elif arch in ("Demucs v3", "Demucs v4"):
        allowed, key = _DEMUCS_PARAM_KEYS, "demucs_params"
    elif arch in ("BS-RoFormer", "MelBand RoFormer"):
        allowed, key = _MDXC_PARAM_KEYS, "mdxc_params"
    else:
        raise ValueError(
            f"cannot map model_params for unclassified arch {arch!r}: "
            "run discovery first and pick a classified model"
        )
    unknown = sorted(set(model_params) - allowed - _COMMON_PARAM_KEYS)
    if unknown:
        raise ValueError(f"unknown model_params for {arch}: {unknown}")
    arch_params: dict[str, Any] = {}
    common: dict[str, Any] = {}
    for name, value in model_params.items():
        if name in allowed:
            arch_params[name] = _check_model_param(name, value, arch)
        else:
            common[name] = _check_model_param(name, value, arch)
    kwargs: dict[str, Any] = {}
    if arch_params:
        kwargs[key] = arch_params
    return (kwargs, common)


def _separator_kwargs(separator_cls: Any, wanted: dict[str, Any]) -> dict[str, Any]:
    """Keep only the constructor kwargs this audio-separator version accepts.

    The Separator API grew across releases (per-arch *_params dicts and
    ensemble_* arrived after 0.30); filtering by signature keeps TCS
    working against old and new installs instead of TypeErroring on an
    unknown kwarg. A **kwargs constructor accepts everything.
    """
    try:
        params = inspect.signature(separator_cls).parameters
    except (TypeError, ValueError):
        return {}
    if any(p.kind == inspect.Parameter.VAR_KEYWORD for p in params.values()):
        return dict(wanted)
    return {k: v for k, v in wanted.items() if k in params}


def _run_uvr5_single(
    src_path: Path,
    out_root: Path,
    model: dict[str, Any],
    model_params: dict[str, Any] | None = None,
    stop: threading.Event | None = None,
    progress: Callable[[dict[str, Any]], None] | None = None,
) -> tuple[dict[str, str], dict[str, Any]]:
    """Run one local UVR5 model through audio-separator.

    Returns (stem_map, detail) with stems as {name: path}. The chosen
    model is actually selected: ``load_model(model_filename=...)`` is the
    0.30+ API and WO-032 never called it, so it ran the library default
    (downloading it when absent) instead of the user's chosen file.
    Older installs without load_model get the filename through the
    constructor when it accepts it; with neither, the library default
    runs and the detail says so.

    Cancellation is honoured at the boundaries (before load, after
    separate): the in-process inference itself cannot be killed, unlike
    the Demucs child process (M-B3). A stop raised mid-run therefore
    means "do not start the next model / do not use this result".
    """
    _check_uvr5_stop(stop)
    module = importlib.import_module("audio_separator")
    separator_cls = getattr(module, "Separator", None)
    if separator_cls is None:
        raise RuntimeError("audio-separator Separator class unavailable")
    arch_kwargs, common_kwargs = _validate_model_params(model["arch"], model_params)
    wanted: dict[str, Any] = {
        "model_file_dir": str(Path(model["path"]).parent),
        "output_dir": str(out_root),
        **arch_kwargs,
        **common_kwargs,
    }
    kwargs = _separator_kwargs(separator_cls, wanted)
    separator = separator_cls(**kwargs)
    selected = False
    load_model = getattr(separator, "load_model", None)
    if callable(load_model):
        load_model(model_filename=model["filename"])
        selected = True
    else:
        try:
            params = inspect.signature(separator_cls).parameters
        except (TypeError, ValueError):
            params = {}
        if "model_filename" in params:
            separator = separator_cls(**_separator_kwargs(
                separator_cls, {**wanted, "model_filename": model["filename"]}))
            selected = True
        elif "model_name" in params:
            separator = separator_cls(**_separator_kwargs(
                separator_cls, {**wanted, "model_name": model["name"]}))
            selected = True
    if progress is not None:
        progress({"stage": "uvr5", "model": model["name"], "arch": model["arch"]})
    results = separator.separate(str(src_path))
    _check_uvr5_stop(stop)
    if isinstance(results, (list, tuple)):
        items = [str(item) for item in results]
    elif isinstance(results, str):
        items = [results]
    else:
        items = []
    stem_map: dict[str, str] = {}
    for item in items:
        path = Path(item)
        if path.is_file():
            stem_map[parse_uvr5_stem_name(path)] = str(path.resolve())
    detail = {
        "model": model["name"],
        "filename": model["filename"],
        "arch": model["arch"],
        "model_selected": selected,
        "model_params_applied": bool(arch_kwargs or common_kwargs),
    }
    if progress is not None:
        progress({"stage": "uvr5-done", "model": model["name"], "stems": sorted(stem_map)})
    return (stem_map, detail)


def _resample_stereo_linear(
    left: list[float], right: list[float], src_sr: int, target_sr: int
) -> tuple[list[float], list[float]]:
    """Linear resample of a stereo pair (same interpolation as the offline splitter)."""
    if src_sr == target_sr or len(left) <= 1:
        return (list(left), list(right))
    new_len = max(1, int(round(len(left) * target_sr / float(src_sr))))
    ratio = (len(left) - 1) / float(max(1, new_len - 1))
    out_l: list[float] = []
    out_r: list[float] = []
    for i in range(new_len):
        pos = i * ratio
        idx = min(len(left) - 2, int(pos))
        frac = pos - idx
        out_l.append(left[idx] * (1.0 - frac) + left[idx + 1] * frac)
        out_r.append(right[idx] * (1.0 - frac) + right[idx + 1] * frac)
    return (out_l, out_r)


def _average_stem_wavs(
    stem_paths: list[Path], out_path: Path, weights: list[float] | None = None
) -> None:
    """Average N same-stem WAVs sample-wise into out_path (atomic write).

    All inputs are resampled to 44.1 kHz first; the average is truncated
    to the shortest input. Weights default to equal.
    """
    if not stem_paths:
        raise ValueError("cannot average zero stem WAVs")
    if weights is None:
        weights = [1.0] * len(stem_paths)
    if len(weights) != len(stem_paths):
        raise ValueError("ensemble weights must match the stem count")
    total = sum(weights)
    if total <= 0:
        raise ValueError("ensemble weights must sum to more than zero")
    norm = [w / total for w in weights]
    buffers: list[tuple[list[float], list[float]]] = []
    shortest: int | None = None
    for path in stem_paths:
        left, right, sr = _read_stereo_wav(path)
        left, right = _resample_stereo_linear(left, right, sr, 44100)
        buffers.append((left, right))
        shortest = len(left) if shortest is None else min(shortest, len(left))
    avg_l = [0.0] * shortest
    avg_r = [0.0] * shortest
    for (left, right), weight in zip(buffers, norm):
        for i in range(shortest):
            avg_l[i] += left[i] * weight
            avg_r[i] += right[i] * weight
    _write_stereo_wav(out_path, avg_l, avg_r, 44100)


def _default_ensemble_cache_dir() -> Path:
    return Path(tempfile.gettempdir()) / "tcs-uvr5-ensemble-cache"


def _ensemble_cache_key(
    input_path: Path, model: dict[str, Any], model_params: dict[str, Any] | None
) -> str:
    """Cache key for one model's run over one input file.

    Covers the input bytes identity (path + size + mtime), the model file
    identity (path + size + mtime, so a re-downloaded weight with the same
    name does not reuse stale outputs) and the params (a different
    segment_size is a different run).
    """
    in_stat = input_path.stat()
    model_stat = Path(model["path"]).stat()
    params_key = hashlib.sha1(
        json.dumps(model_params or {}, sort_keys=True, default=str).encode("utf-8")
    ).hexdigest()[:12]
    raw = (
        f"{input_path.resolve()}|{in_stat.st_size}|{in_stat.st_mtime_ns}"
        f"|{model['path']}|{model_stat.st_size}|{model_stat.st_mtime_ns}"
        f"|{params_key}"
    )
    return hashlib.sha1(raw.encode("utf-8")).hexdigest()


def _resolve_ensemble_models(
    ensemble: Any,
    discovered: dict[str, Any],
    saved_ensembles: dict[str, Any] | None,
) -> dict[str, Any]:
    """Resolve an ensemble spec to a run plan.

    Returns {"models": [names]} for a flat ensemble or {"stems": {stem:
    [names]}} for a per-stem ensemble. A string names a saved ensemble
    from config. Library ensemble_preset names are NOT resolved here:
    presets pick their own models, which the library would download when
    absent, and TCS ensembles only ever run models already installed
    locally.
    """
    by_name = {m["name"]: m for m in discovered["models"]}
    if isinstance(ensemble, str):
        saved = (saved_ensembles or {}).get(ensemble)
        if saved is None:
            raise ValueError(f"unknown ensemble {ensemble!r}: no saved ensemble with that name")
        return _resolve_ensemble_models(saved, discovered, saved_ensembles)
    if isinstance(ensemble, (list, tuple)):
        names = [str(item) for item in ensemble]
        if not names:
            raise ValueError("ensemble must name at least one model")
        missing = [n for n in names if n not in by_name]
        if missing:
            raise ValueError(f"ensemble names unknown models: {missing}")
        return {"models": names}
    if isinstance(ensemble, dict):
        if "models" in ensemble:
            return _resolve_ensemble_models(ensemble["models"], discovered, saved_ensembles)
        plan: dict[str, list[str]] = {}
        for stem, names in ensemble.items():
            stem_key = str(stem).strip().lower()
            if stem_key not in _UVR5_CANONICAL_STEMS:
                raise ValueError(f"ensemble stem {stem!r} is not a known stem")
            if not isinstance(names, (list, tuple)) or not names:
                raise ValueError(f"ensemble stem {stem!r} must name at least one model")
            missing = [n for n in names if n not in by_name]
            if missing:
                raise ValueError(f"ensemble stem {stem!r} names unknown models: {missing}")
            plan[stem_key] = [str(n) for n in names]
        if not plan:
            raise ValueError("ensemble must name at least one stem")
        return {"stems": plan}
    raise ValueError(
        f"ensemble must be a model list, per-stem dict, or saved name, "
        f"got {type(ensemble).__name__}"
    )


def _run_uvr5_ensemble(
    src_path: Path,
    out_root: Path,
    plan: dict[str, Any],
    discovered: dict[str, Any],
    model_params: dict[str, Any] | None = None,
    stop: threading.Event | None = None,
    progress: Callable[[dict[str, Any]], None] | None = None,
    cache_dir: str | Path | None = None,
    ensemble_weights: dict[str, float] | None = None,
) -> tuple[dict[str, str], dict[str, Any]]:
    """Run a TCS-side averaging ensemble over locally installed models.

    Each model runs once into its own cache subdir (reused on a later
    identical call); each stem is the weighted mean of the models that
    produced it. Per-stem plans average each stem over its own model
    list. Returns (stem_map, detail).
    """
    cache_root = Path(cache_dir) if cache_dir else _default_ensemble_cache_dir()
    by_name = {m["name"]: m for m in discovered["models"]}
    if "models" in plan:
        model_names: list[str] = plan["models"]
        stem_plan: dict[str, list[str]] | None = None
    else:
        stem_plan = plan["stems"]
        model_names = sorted({n for names in stem_plan.values() for n in names})
    per_model: dict[str, Any] = {}
    produced: dict[str, list[tuple[str, Path]]] = {}
    for name in model_names:
        _check_uvr5_stop(stop)
        model = by_name[name]
        key = _ensemble_cache_key(src_path, model, model_params)
        model_cache = cache_root / key / _slug(model["name"])
        cached_stems: dict[str, str] = {}
        if model_cache.is_dir():
            for wav in sorted(model_cache.glob("*.wav")):
                if wav.is_file() and wav.stat().st_size > 44:
                    cached_stems[parse_uvr5_stem_name(wav)] = str(wav.resolve())
        if cached_stems:
            stems = cached_stems
            per_model[name] = {"stems": sorted(stems), "cached": True}
        else:
            model_cache.mkdir(parents=True, exist_ok=True)
            stems, detail = _run_uvr5_single(
                src_path, model_cache, model, model_params, stop, progress
            )
            per_model[name] = {"stems": sorted(stems), "cached": False}
        for stem, path in stems.items():
            produced.setdefault(stem, []).append((name, Path(path)))
        if progress is not None:
            progress({"stage": "uvr5-ensemble-model", "model": name,
                      "cached": per_model[name]["cached"]})
    weights_by_model = dict(ensemble_weights or {})
    stem_map: dict[str, str] = {}
    wanted_stems = sorted(produced) if stem_plan is None else sorted(stem_plan)
    for stem in wanted_stems:
        if stem_plan is not None:
            contributors = [(n, p) for (n, p) in produced.get(stem, []) if n in stem_plan[stem]]
        else:
            contributors = produced.get(stem, [])
        if not contributors:
            continue
        dest = out_root / f"{stem}.wav"
        if len(contributors) == 1:
            # Single contributor: link its output through unchanged.
            _copy_file_atomic(contributors[0][1], dest)
            stem_map[stem] = str(dest.resolve())
            continue
        weights = [float(weights_by_model.get(n, 1.0)) for n, _ in contributors]
        _average_stem_wavs([p for _, p in contributors], dest, weights)
        stem_map[stem] = str(dest.resolve())
    return (stem_map, {"models": model_names, "per_model": per_model, "ensemble": True})


def _run_uvr5_secondary(
    out_root: Path,
    primary_stems: dict[str, str],
    secondary_model_name: str,
    discovered: dict[str, Any],
    secondary_target: str = "vocals",
    stop: threading.Event | None = None,
    progress: Callable[[dict[str, Any]], None] | None = None,
) -> tuple[dict[str, str], dict[str, Any]]:
    """Refine one primary stem with a second model (residual cleanup).

    Runs the secondary model on the primary <target> stem file and
    replaces that stem with the secondary run's same-named stem. Returns
    (stem_map, detail); when the target is absent or the secondary run
    produces no such stem, the primary output is kept and the detail says
    why the pass was skipped.
    """
    target = (secondary_target or "vocals").strip().lower()
    detail: dict[str, Any] = {"secondary_model": secondary_model_name, "secondary_target": target}
    target_path = primary_stems.get(target)
    if target_path is None:
        detail["skipped"] = f"primary output has no {target!r} stem"
        return (dict(primary_stems), detail)
    by_name = {m["name"]: m for m in discovered["models"]}
    model = by_name.get(secondary_model_name)
    if model is None:
        raise ValueError(f"unknown secondary model {secondary_model_name!r}")
    scratch = out_root / "_secondary"
    scratch.mkdir(parents=True, exist_ok=True)
    stems, run_detail = _run_uvr5_single(Path(target_path), scratch, model, None, stop, progress)
    refined = stems.get(target)
    if refined is None:
        detail["skipped"] = f"secondary model produced no {target!r} stem"
        return (dict(primary_stems), detail)
    _copy_file_atomic(Path(refined), Path(target_path))
    detail.update(run_detail)
    detail["refined_stem"] = target
    return (dict(primary_stems), detail)


def separate_stems(
    input_wav: str | Path,
    output_dir: str | Path,
    backend: str = "auto",
    model_name: str | None = None,
    uvr5_models_dir: str | Path | None = None,
    stop_event: threading.Event | None = None,
    *,
    model_params: dict[str, Any] | None = None,
    ensemble: Any = None,
    secondary_model: str | None = None,
    secondary_target: str = "vocals",
    default_model: str | None = None,
    saved_ensembles: dict[str, Any] | None = None,
    ensemble_cache_dir: str | Path | None = None,
    ensemble_weights: dict[str, float] | None = None,
    progress_callback: Callable[[dict[str, Any]], None] | None = None,
) -> dict[str, Any]:
    """Separate a stereo WAV into stems (2, 4 or 6, depending on backend/model).

    Backends: ``uvr5`` / ``auto`` (local UVR5 models via audio-separator,
    then Demucs, then the offline splitter), ``demucs``, ``offline`` /
    ``fallback`` (deterministic 4-band splitter: drums, bass, vocals,
    other). A 2-stem model returns vocals + instrumental; a Demucs 4-stem
    model returns drums, bass, vocals, other; htdemucs_6s adds guitar and
    piano. Stems are always returned as a ``{name: absolute_path}`` dict —
    ``dict[str, str]`` — on every backend, including UVR5 (full resolved
    paths, never bare stem names); see W2-15a.

    ``model_name`` picks one local model; ``default_model`` is the
    configured fallback when no model is named (an explicit name always
    wins); with neither, the first discovered model is used. ``ensemble``
    runs several models and averages each stem (a list of model names, a
    per-stem ``{stem: [models]}`` dict, or a saved-ensemble name from
    ``saved_ensembles``). ``secondary_model`` refines one primary stem
    (``secondary_target``, default ``"vocals"``) with a second model.
    ``model_params`` forwards per-arch settings (segment_size, overlap,
    window_size, aggression, ...) to audio-separator — see
    ``_validate_model_params`` for the keys each arch accepts.

    ``stop_event`` (P-09) is checked before every model run and between
    batch files, and by the offline splitter loops and the Demucs child;
    the in-process audio-separator inference itself cannot be killed
    mid-run. When unset, the event from ``mcp_guards.current_stop_event``
    (set per call by ``run_worker``) is used instead.
    """
    src_path = Path(input_wav)
    if not src_path.is_file():
        raise FileNotFoundError(f"Input WAV not found: {src_path}")

    # F-10 (W2-15n): reject over-cap inputs from the shared caps module
    # (tcs_audio_caps — the one cap for all readers) BEFORE any backend
    # runs or _read_stereo_wav is called. The check reads only the file
    # size + WAV header, so a 2-hour file is refused in milliseconds. The
    # offline splitter builds ten full-length float lists per input, so
    # the cap is the memory budget, not just a duration limit — refusal
    # here is the budget enforcement (no chunking pass). Cap values are
    # provisional (10 min / 500 MB, P-05's starting point, Glenn's call);
    # change them in tcs_audio_caps.py only, never here.
    check_audio_input_cap(src_path)

    out_root = Path(output_dir)
    out_root.mkdir(parents=True, exist_ok=True)
    norm_backend = backend.lower().strip()
    if norm_backend not in ("auto", "demucs", "offline", "fallback", "uvr5"):
        raise ValueError(f"Unsupported stem separation backend: {backend!r}")

    fallback_reason = ""
    if norm_backend in ("auto", "uvr5"):
        discovered = discover_uvr5_models(uvr5_models_dir)
        wanted_name = model_name or default_model
        chosen = next((m for m in discovered["models"]
                       if wanted_name and m["name"] == wanted_name), None)
        if chosen is None and wanted_name and discovered["models"]:
            # A named model that is not installed is never silently
            # replaced by a different one; fall through to Demucs/offline
            # below (auto) with the reason recorded.
            fallback_reason = f"configured UVR5 model {wanted_name!r} not found locally"
        if chosen is None and discovered["models"] and not wanted_name:
            chosen = discovered["models"][0]
        if chosen is not None and importlib.util.find_spec("audio_separator") is not None:
            # Caller errors fail fast: an unknown ensemble, unknown model
            # params, or an unknown secondary model must not silently fall
            # through to Demucs/offline and ignore an explicit request.
            if ensemble is not None:
                plan = _resolve_ensemble_models(ensemble, discovered, saved_ensembles)
                member_names = (
                    plan["models"] if "models" in plan
                    else sorted({n for names in plan["stems"].values() for n in names})
                )
                for member in member_names:
                    _validate_model_params(
                        next(m["arch"] for m in discovered["models"] if m["name"] == member),
                        model_params,
                    )
            else:
                plan = None
                _validate_model_params(chosen["arch"], model_params)
            if secondary_model is not None and secondary_model not in {m["name"] for m in discovered["models"]}:
                raise ValueError(f"unknown secondary model {secondary_model!r}")
            try:
                stop = stop_event if stop_event is not None else current_stop_event.get()
                if plan is not None:
                    stems, detail = _run_uvr5_ensemble(
                        src_path, out_root, plan, discovered,
                        model_params, stop, progress_callback,
                        ensemble_cache_dir, ensemble_weights,
                    )
                    result: dict[str, Any] = {
                        "backend": "uvr5-ensemble", "backend_used": "uvr5-ensemble",
                        "fallback_reason": "", "output_dir": str(out_root.resolve()),
                        "sample_rate": 44100, "stems": stems,
                        "models": detail["models"], "per_model": detail["per_model"],
                    }
                else:
                    stems, detail = _run_uvr5_single(
                        src_path, out_root, chosen, model_params, stop, progress_callback,
                    )
                    result = {
                        "backend": "uvr5", "backend_used": "uvr5", "fallback_reason": "",
                        "output_dir": str(out_root.resolve()), "sample_rate": 44100,
                        "model": chosen["name"], "arch": detail["arch"], "stems": stems,
                        "model_selected": detail["model_selected"],
                    }
                if secondary_model is not None:
                    stems, sec_detail = _run_uvr5_secondary(
                        out_root, result["stems"], secondary_model,
                        discovered, secondary_target, stop, progress_callback,
                    )
                    result["stems"] = stems
                    result["secondary_model"] = secondary_model
                    result["secondary_detail"] = sec_detail
                if result["stems"]:
                    return result
                fallback_reason = "uvr5 separation produced no stems"
            except WorkerCancelledError:
                raise
            except Exception as exc:  # pragma: no cover - optional dependency
                fallback_reason = f"uvr5 separation failed: {type(exc).__name__}"
        elif chosen is not None:
            fallback_reason = "audio-separator not installed"
        elif norm_backend == "uvr5":
            fallback_reason = fallback_reason or "no local UVR5 models found"
    if norm_backend in ("auto", "demucs", "uvr5"):
        demucs_stems, reason = _try_demucs_separate(src_path, out_root, stop_event)
        if demucs_stems is not None:
            return {
                "backend": "demucs",
                "backend_used": "demucs",
                "fallback_reason": "",
                "output_dir": str(out_root.resolve()),
                "sample_rate": 44100,
                "stems": demucs_stems,
            }
        fallback_reason = reason
    else:
        fallback_reason = f"explicit {norm_backend} backend selected"

    left, right, src_sr = _read_stereo_wav(src_path)
    target_sr = 44100
    # P-09: resolve the stop event once for the offline splitter loops.
    stop = stop_event if stop_event is not None else current_stop_event.get()
    if src_sr != target_sr and len(left) > 1:
        new_len = max(1, int(round(len(left) * target_sr / float(src_sr))))
        resampled_l: list[float] = []
        resampled_r: list[float] = []
        ratio = (len(left) - 1) / float(max(1, new_len - 1))
        for i in range(new_len):
            if stop is not None and stop.is_set() and (i & 0x1FFF) == 0:
                raise WorkerCancelledError("stem separation cancelled")
            pos = i * ratio
            idx = min(len(left) - 2, int(pos))
            frac = pos - idx
            resampled_l.append(left[idx] * (1.0 - frac) + left[idx + 1] * frac)
            resampled_r.append(right[idx] * (1.0 - frac) + right[idx + 1] * frac)
        left, right = resampled_l, resampled_r

    n_frames = len(left)
    lp_bass_a = 1.0 - math.exp((-2.0 * math.pi * 240.0) / target_sr)
    lp_vox_a = 1.0 - math.exp((-2.0 * math.pi * 3200.0) / target_sr)
    lp_env_fast = 1.0 - math.exp((-2.0 * math.pi * 120.0) / target_sr)
    lp_env_slow = 1.0 - math.exp((-2.0 * math.pi * 12.0) / target_sr)

    bass_l = [0.0] * n_frames
    bass_r = [0.0] * n_frames
    vox_l = [0.0] * n_frames
    vox_r = [0.0] * n_frames
    drums_l = [0.0] * n_frames
    drums_r = [0.0] * n_frames
    other_l = [0.0] * n_frames
    other_r = [0.0] * n_frames

    s_bass_l = s_bass_r = 0.0
    s_vox_l = s_vox_r = 0.0
    env_f = env_s = 0.0

    for i in range(n_frames):
        if stop is not None and stop.is_set() and (i & 0x1FFF) == 0:
            raise WorkerCancelledError("stem separation cancelled")
        in_l = left[i]
        in_r = right[i]
        mid = 0.5 * (in_l + in_r)
        side = 0.5 * (in_l - in_r)

        s_bass_l += lp_bass_a * (in_l - s_bass_l)
        s_bass_r += lp_bass_a * (in_r - s_bass_r)

        s_vox_l += lp_vox_a * (in_l - s_vox_l)
        s_vox_r += lp_vox_a * (in_r - s_vox_r)
        mid_band_l = s_vox_l - s_bass_l
        mid_band_r = s_vox_r - s_bass_r

        amp = abs(mid)
        env_f += lp_env_fast * (amp - env_f)
        env_s += lp_env_slow * (amp - env_s)
        transient = max(0.0, min(1.0, (env_f - env_s) * 4.0 + 0.18))

        high_l = in_l - s_vox_l
        high_r = in_r - s_vox_r

        bass_l[i] = s_bass_l * 1.15
        bass_r[i] = s_bass_r * 1.15

        vox_l[i] = 0.72 * mid_band_l + 0.15 * mid
        vox_r[i] = 0.72 * mid_band_r + 0.15 * mid

        drums_l[i] = transient * (0.55 * s_bass_l + high_l + 0.25 * mid_band_l)
        drums_r[i] = transient * (0.55 * s_bass_r + high_r + 0.25 * mid_band_r)

        other_l[i] = (1.0 - 0.5 * transient) * (high_l + side * 0.85) + 0.20 * mid_band_l
        other_r[i] = (1.0 - 0.5 * transient) * (high_r - side * 0.85) + 0.20 * mid_band_r

    stem_buffers = {
        "drums": (drums_l, drums_r),
        "bass": (bass_l, bass_r),
        "vocals": (vox_l, vox_r),
        "other": (other_l, other_r),
    }

    stem_paths: dict[str, str] = {}
    for stem_name, (sl, sr_buf) in stem_buffers.items():
        # Recon6 Q-03: each stem destination must resolve under the declared
        # output dir (resolve() + is_relative_to(), as in _resolve_voice_dir).
        dest = resolve_safe_export_path(out_root / f"{stem_name}.wav", allowed_root=out_root)
        _write_stereo_wav(dest, sl, sr_buf, target_sr)
        stem_paths[stem_name] = str(dest.resolve())

    return {
        "backend": "offline_spectral_splitter",
        "backend_used": "offline_spectral_splitter",
        "fallback_reason": fallback_reason,
        "output_dir": str(out_root.resolve()),
        "sample_rate": target_sr,
        "stems": stem_paths,
    }


def separate_stems_batch(
    input_wavs: list[str | Path],
    output_dir: str | Path,
    backend: str = "auto",
    model_name: str | None = None,
    uvr5_models_dir: str | Path | None = None,
    stop_event: threading.Event | None = None,
    *,
    model_params: dict[str, Any] | None = None,
    ensemble: Any = None,
    secondary_model: str | None = None,
    secondary_target: str = "vocals",
    default_model: str | None = None,
    saved_ensembles: dict[str, Any] | None = None,
    ensemble_cache_dir: str | Path | None = None,
    ensemble_weights: dict[str, float] | None = None,
    progress_callback: Callable[[dict[str, Any]], None] | None = None,
) -> dict[str, Any]:
    """Separate several WAVs in one call, one subdir per input file.

    Each file goes to ``<output_dir>/<slug>/``. A missing/unreadable file
    is recorded per file and the batch continues; a set stop event raises
    WorkerCancelledError and ends the batch. All Phase A options
    (model_params, ensemble, secondary_model, default_model) apply to
    every file in the batch.
    """
    out_root = Path(output_dir)
    out_root.mkdir(parents=True, exist_ok=True)
    files = list(input_wavs)
    results: list[dict[str, Any]] = []
    for index, wav in enumerate(files):
        stop = stop_event if stop_event is not None else current_stop_event.get()
        _check_uvr5_stop(stop)
        slug = _slug(Path(wav).stem)
        try:
            res = separate_stems(
                wav, out_root / slug, backend, model_name, uvr5_models_dir,
                stop_event,
                model_params=model_params, ensemble=ensemble,
                secondary_model=secondary_model, secondary_target=secondary_target,
                default_model=default_model, saved_ensembles=saved_ensembles,
                ensemble_cache_dir=ensemble_cache_dir,
                ensemble_weights=ensemble_weights,
                progress_callback=progress_callback,
            )
            results.append({"input": str(wav), "ok": True, "result": res})
        except WorkerCancelledError:
            raise
        except Exception as exc:
            results.append({"input": str(wav), "ok": False, "error": f"{type(exc).__name__}: {exc}"})
        if progress_callback is not None:
            progress_callback({"stage": "batch", "index": index + 1, "total": len(files), "input": str(wav)})
    succeeded = sum(1 for r in results if r["ok"])
    return {
        "results": results,
        "files": len(files),
        "succeeded": succeeded,
        "failed": len(files) - succeeded,
        "output_dir": str(out_root.resolve()),
    }


def transcribe_polyphonic_basic_pitch(
    input_wav: str | Path,
    output_midi: str | Path | None = None,
) -> dict[str, Any]:
    """Optional Spotify basic_pitch polyphonic transcription with an offline fallback.

    Zero extra dependencies are required: when basic_pitch is absent the call
    returns a structured ``cpp_polyphonic_fallback`` payload so headless CI and
    DAWs without Python ML packages stay green.
    """
    src = Path(input_wav)
    if not src.exists():
        raise FileNotFoundError(f"input_wav does not exist: {src}")

    midi_path = Path(output_midi) if output_midi else src.with_suffix(".mid")
    fallback: dict[str, Any] = {
        "status": "unavailable",
        "backend_used": "cpp_polyphonic_fallback",
        "fallback_reason": "",
        "input_wav": str(src),
        "output_midi": "",
        "notes": [],
        "note_count": 0,
    }

    try:
        basic_pitch = importlib.import_module("basic_pitch")
        inference = basic_pitch.inference
        model, model_output = inference.predict(str(src))

        note_events: list[dict[str, Any]] = []
        try:
            raw_notes = model_output[1]
            for event in raw_notes:
                note_events.append(
                    {
                        "start_beat": float(event[0]),
                        "end_beat": float(event[1]),
                        "pitch": int(event[2]),
                        "amplitude": float(event[3]),
                    }
                )
        except Exception:
            note_events = []

        written = ""
        try:
            inference.save(model_output, str(midi_path))
            if midi_path.exists():
                written = str(midi_path)
        except Exception:
            written = ""

        return {
            "status": "ok",
            "backend_used": "basic_pitch",
            "fallback_reason": "",
            "input_wav": str(src),
            "output_midi": written,
            "notes": note_events,
            "note_count": len(note_events),
        }
    except Exception as exc:
        fallback["fallback_reason"] = f"basic_pitch unavailable: {exc}"
        return fallback


def generate_vo_practice_script(
    genre: str = "anime",
    emotion: str = "determined",
    duration_sec: float = 15.0,
) -> dict[str, Any]:
    """Deterministic, copyright-free audition copy with 5-P direction cues.

    Zero external dependencies so booth CI and headless runs stay reproducible.
    The returned payload can be pushed directly into the DAW teleprompter with
    ``vo.set_script`` via the FastMCP ``generate_vo_practice_script`` tool.
    """
    selected = (genre or "anime").strip().lower()
    if selected not in {"anime", "cartoon", "commercial", "villain", "game_barks", "audiobook"}:
        selected = "anime"

    feeling = (emotion or "determined").strip().lower() or "determined"
    duration = min(120.0, max(5.0, float(duration_sec)))

    scripts: dict[str, tuple[str, str, list[str]]] = {
        "anime": (
            "Dawn at the Gate",
            "determined",
            [
                "The sky is still dark, but I can hear the city waking up.",
                "If tomorrow needs a hero, then tonight I start training.",
                "I am not running because I am afraid. I am running because I believe.",
                "When the bell rings, answer it. That is all a hero has to do.",
            ],
        ),
        "cartoon": (
            "The Last Pancake",
            "playful",
            [
                "Ladies and gentlemen, gather round for the greatest pancake in the universe.",
                "One side is golden, the other side is a mystery. That is called balance.",
                "Nobody flip it! I repeat, nobody flip it!",
                "Fine. I will flip it. But only because the syrup asked me to.",
            ],
        ),
        "commercial": (
            "Morning, Made Simple",
            "warm",
            [
                "There is a better way to start the day.",
                "One small ritual. One clear moment. Before the noise begins.",
                "Quiet coffee. Clean light. A plan you can actually keep.",
                "Morning, made simple. Starting tomorrow, starting now.",
            ],
        ),
        "villain": (
            "The Quiet Throne",
            "menacing",
            [
                "You expected a throne of fire. I built one of silence.",
                "Every door you opened, I had already closed from the inside.",
                "Do not mistake patience for mercy. I have simply been waiting.",
                "When the last light goes out, you will remember my name.",
            ],
        ),
        "game_barks": (
            "Training Ground Barks",
            "sharp",
            [
                "Move! We have no time to waste.",
                "Flank left, I will take the center.",
                "Shield up! Something is coming through the trees.",
                "Hold the line. Now!",
            ],
        ),
        "audiobook": (
            "The Lighthouse Keeper",
            "steady",
            [
                "Every evening, the keeper lit the lamp before the tide turned.",
                "He said the light was not for ships. It was for the people waiting on shore.",
                "The storm arrived without warning, and the glass began to shake.",
                "Still, he counted the seconds between each wave, and he read on.",
            ],
        ),
    }

    title, default_feeling, lines = scripts[selected]
    direction = {
        "pitch": "chest-forward, bright top notes" if selected in {"anime", "commercial"} else "low, grounded placement",
        "pace": "forward and energized" if selected in {"anime", "game_barks"} else "measured, deliberate",
        "placement": "mask resonance, close mic" if selected != "villain" else "low resonance, backed off the mic",
        "posture": "standing, ribs open, jaw loose",
        "personality": feeling,
    }

    cue_count = max(2, min(6, round(duration / 5.0)))
    span = duration / cue_count
    adr_windows = [
        {
            "index": i + 1,
            "start_sec": round(i * span, 2),
            "end_sec": round(min(duration, (i + 1) * span), 2),
            "cue": lines[i % len(lines)],
        }
        for i in range(cue_count)
    ]

    wpm = 140 if selected in {"anime", "cartoon", "game_barks"} else 125
    text = "\n".join(lines)
    return {
        "genre": selected,
        "emotion": feeling,
        "duration_sec": duration,
        "title": title,
        "text": text,
        "wpm": wpm,
        "adr_enabled": True,
        "adr_line_sec": round(span, 2),
        "direction": direction,
        "five_p": direction,
        "adr_windows": adr_windows,
        "default_emotion": default_feeling,
    }


def resolve_rpg_encounter_cue(event: str, setting: str = "cosmic_horror") -> dict[str, Any]:
    """Turn a natural tabletop event into a deterministic soundboard directive."""
    text = " ".join([event, setting]).strip().lower()
    if "boss" in text or "initiative" in text or "dragon" in text:
        return {
            "event": "boss_reveal",
            "biome": "boss_altar",
            "mood_intensity": 1.0,
            "sfx_name": "dragon_roar",
            "gm_voice": "heroic_narrator",
        }
    if "critical" in text or "hit" in text or "damage" in text:
        return {
            "event": "critical_hit",
            "biome": "haunted_crypt",
            "mood_intensity": 0.85,
            "sfx_name": "critical_hit",
            "gm_voice": "normal_gm",
        }
    if "spell" in text or "fireball" in text or "cast" in text:
        return {
            "event": "spell_cast",
            "biome": "ancient_forest",
            "mood_intensity": 0.6,
            "sfx_name": "fireball_cast",
            "gm_voice": "normal_gm",
        }
    if "tavern" in text or "rest" in text or "heal" in text:
        return {
            "event": "tavern_rest",
            "biome": "rainy_tavern",
            "mood_intensity": 0.15,
            "sfx_name": "healing_chime",
            "gm_voice": "normal_gm",
        }
    if "drowned" in text or "vault" in text or "cosmic" in text or "eldritch" in text:
        return {
            "event": "cosmic_dread",
            "biome": "drowned_stars",
            "mood_intensity": 0.55,
            "sfx_name": "eldritch_whisper",
            "gm_voice": "eldritch_monster",
        }
    return {
        "event": "exploration",
        "biome": "ancient_forest",
        "mood_intensity": 0.2,
        "sfx_name": "",
        "gm_voice": "normal_gm",
    }


def _main() -> int:
    parser = argparse.ArgumentParser(description="Toxic Creationz Studio AI audio stem worker")
    parser.add_argument("--action", default="generate", choices=["generate", "separate"])
    parser.add_argument("--prompt", default="", help="Text prompt describing the musical stem")
    parser.add_argument("--duration", type=float, default=4.0, help="Duration in seconds (0.5-60)")
    parser.add_argument("--output", default="", help="Destination WAV file or output directory path")
    parser.add_argument("--input", default="", help="Source WAV file path for stem separation")
    parser.add_argument(
        "--backend",
        default="auto",
        choices=["auto", "arioso", "suno", "elevenlabs", "demucs", "offline", "fallback"],
    )
    parser.add_argument("--key", default="Am", help="Musical key (e.g. Am, Cm, F#m)")
    parser.add_argument("--bpm", type=float, default=124.0, help="Tempo in BPM (40-240)")

    args = parser.parse_args()
    if args.action == "separate":
        if not args.input or not args.output:
            raise SystemExit("--input and --output are required for --action separate")
        sep_res = separate_stems(args.input, args.output, backend=args.backend)
        print(sep_res["output_dir"])
        return 0

    if not args.prompt or not args.output:
        raise SystemExit("--prompt and --output are required for --action generate")
    result = generate_stem(
        prompt=args.prompt,
        duration_sec=args.duration,
        output_path=args.output,
        backend=args.backend,
        key=args.key,
        bpm=args.bpm,
    )
    print(result["output_path"])
    return 0


if __name__ == "__main__":
    raise SystemExit(_main())
