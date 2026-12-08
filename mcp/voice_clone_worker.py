"""Strictly local-only voice print enrollment and synthesis.

Voice prints are stored on-device under ~/Documents/Toxic Creationz Studio/VoicePrints
(or an isolated directory supplied by tests). No cloud service is contacted.
"""

from __future__ import annotations

import array
import datetime as _dt
import hashlib
import json
import os
import re
import shutil
import wave
from pathlib import Path
from typing import Any

from ai_audio_worker import _write_bytes_atomic
from tcs_audio_caps import check_audio_input_cap


_SAFE_VOICE_ID_RE = re.compile(r"^[A-Za-z0-9_-]{1,64}$")


def validate_voice_id(voice_id: str) -> str:
    cleaned = voice_id.strip()
    if not _SAFE_VOICE_ID_RE.fullmatch(cleaned):
        raise VoiceCloneError("voice_id must be 1-64 chars of [A-Za-z0-9_-]")
    return cleaned


_validate_voice_id = validate_voice_id  # back-compat alias


def resolve_inside(root: Path, *parts: str) -> Path:
    """Resolve ``root / parts`` and require the result to stay inside ``root``.

    Shared path jail (P-03): resolves symlinks and ``..`` first, then checks
    containment with ``is_relative_to`` — the same model as
    ``_resolve_voice_dir`` below. An absolute part discards the root on join,
    so it is caught by the same check. Raises ValueError on escape.
    """
    root_resolved = root.resolve()
    target = (root_resolved.joinpath(*parts)).resolve()
    if target != root_resolved and not target.is_relative_to(root_resolved):
        raise ValueError(f"Path escapes {root_resolved}: {target}")
    return target


def require_inside(roots: list[Path], target: str | Path) -> Path:
    """Resolve ``target`` and require it to sit inside one of ``roots``.

    Same resolve + ``is_relative_to`` model as ``resolve_inside``, for an
    already-complete path (e.g. a caller-supplied config path) rather than
    parts joined onto a root. Raises ValueError when no root contains it.
    """
    resolved = Path(target).resolve()
    for root in roots:
        root_resolved = root.resolve()
        if resolved == root_resolved or resolved.is_relative_to(root_resolved):
            return resolved
    raise ValueError(
        f"Path escapes its allowed roots ({', '.join(str(r) for r in roots)}): {resolved}"
    )


def _resolve_voice_dir(root: Path, voice_id: str) -> Path:
    safe_id = validate_voice_id(voice_id)
    root_resolved = root.resolve()
    target = (root_resolved / safe_id).resolve()
    if not target.is_relative_to(root_resolved) or target == root_resolved:
        raise VoiceCloneError("Invalid voice_id path")
    return target


class VoiceCloneError(ValueError):
    """Validation or local-backend error (never a silent fallback)."""

    code = -32602


def voice_prints_root(voice_prints_dir: str | Path | None = None) -> Path:
    if voice_prints_dir is not None:
        return Path(voice_prints_dir)
    return Path.home() / "Documents" / "Toxic Creationz Studio" / "VoicePrints"


def _read_duration(path: Path) -> tuple[float, int, float]:
    if not path.exists():
        raise VoiceCloneError(f"Reference WAV not found: {path}")
    try:
        with wave.open(str(path), "rb") as wav:
            nframes = wav.getnframes()
            frames = wav.readframes(min(nframes, 60 * max(1, wav.getframerate())))
            rate = wav.getframerate()
            sampwidth = wav.getsampwidth()
            duration = nframes / max(1, rate)
    except Exception as exc:  # pragma: no cover - corrupt fixture path
        raise VoiceCloneError(f"Invalid reference WAV: {exc}") from exc
    # F-10: cap check on the header values (no second open, no frame read).
    # A ValueError here is a validation failure, not a corrupt file, so it
    # is translated to VoiceCloneError rather than wrapped as "Invalid
    # reference WAV". The readframes above is capped at the 60 s enrollment
    # window: enrollment rejects anything over 60 s below, so a longer file
    # used to be read in full and *then* rejected.
    try:
        check_audio_input_cap(path, nframes=nframes, rate=rate)
    except ValueError as exc:
        raise VoiceCloneError(str(exc)) from exc
    peak = 0.0
    if frames:
        if sampwidth == 1:
            peak = max((abs(b - 128) for b in frames), default=0) / 128.0
        elif sampwidth == 2:
            pcm = array.array("h")
            pcm.frombytes(frames)
            peak = max((abs(v) for v in pcm), default=0) / 32768.0
        elif sampwidth == 3:
            vals = (
                abs(int.from_bytes(frames[i : i + 3], "little", signed=True))
                for i in range(0, len(frames) - 2, 3)
            )
            peak = max(vals, default=0) / 8388608.0
        elif sampwidth == 4:
            vals = (
                abs(int.from_bytes(frames[i : i + 4], "little", signed=True))
                for i in range(0, len(frames) - 3, 4)
            )
            peak = max(vals, default=0) / 2147483648.0
    return duration, rate, peak


def enroll_voice(
    voice_id: str,
    name: str,
    reference_wav: str | Path,
    consent: bool = False,
    overwrite: bool = False,
    voice_prints_dir: str | Path | None = None,
) -> dict[str, Any]:
    if consent is not True:
        raise VoiceCloneError("Explicit consent=True is required to enroll a voice")
    voice_id = validate_voice_id(voice_id)
    if not name.strip():
        raise VoiceCloneError("voice_id and name are required")

    duration, rate, peak = _read_duration(Path(reference_wav))
    if duration < 10.0 or duration > 60.0:
        raise VoiceCloneError("Reference WAV must be 10-60 seconds")
    if rate < 7000:
        raise VoiceCloneError("Reference WAV sample rate is too low")
    if peak <= 0.001:
        raise VoiceCloneError("Reference WAV is silent")

    root = voice_prints_root(voice_prints_dir)
    root.mkdir(parents=True, exist_ok=True)
    target_dir = _resolve_voice_dir(root, voice_id)
    if target_dir.exists() and not overwrite:
        raise VoiceCloneError(f"Voice {voice_id} is already enrolled")

    # Atomic enrollment (recon6 F-11): the voice is built in a `.tmp`
    # sibling directory and renamed into place only once every file is
    # complete, so a failed or interrupted enrollment can never leave a
    # half-enrolled voice behind — and an overwrite never deletes the
    # previous good enrollment until the new one is ready. A stale `.tmp`
    # dir is ours to remove; list_voices ignores `.tmp` dirs either way.
    tmp_dir = root / (voice_id + ".tmp")
    if not tmp_dir.resolve().is_relative_to(root.resolve()):
        raise VoiceCloneError("Invalid voice_id path")
    if tmp_dir.exists():
        shutil.rmtree(tmp_dir)
    tmp_dir.mkdir(parents=True)

    try:
        reference = tmp_dir / "reference.wav"
        shutil.copy2(reference_wav, reference)
        digest = hashlib.sha256(reference.read_bytes()).hexdigest()
        _write_bytes_atomic(tmp_dir / "embedding.bin", bytes.fromhex(digest[:32]))

        metadata = {
            "voice_id": voice_id,
            "name": name.strip(),
            "enrolled": _dt.datetime.now(_dt.timezone.utc).isoformat(),
            "backend": "local-only",
            "consent_note": "Operator supplied explicit consent; print stays on this device.",
            "fingerprint": digest[:16],
            "duration_sec": duration,
            "sample_rate": rate,
        }
        _write_bytes_atomic(tmp_dir / "voice.json", json.dumps(metadata, indent=2).encode("utf-8"))
    except BaseException:
        shutil.rmtree(tmp_dir, ignore_errors=True)
        raise

    if target_dir.exists():
        # Overwrite: park the previous good enrollment in a `.tmp` backup
        # first, so a failed swap can restore it instead of losing it.
        backup_dir = root / (voice_id + ".bak.tmp")
        if backup_dir.exists():
            shutil.rmtree(backup_dir)
        os.replace(target_dir, backup_dir)
        try:
            os.replace(tmp_dir, target_dir)
        except BaseException:
            os.replace(backup_dir, target_dir)
            raise
        shutil.rmtree(backup_dir, ignore_errors=True)
    else:
        os.replace(tmp_dir, target_dir)
    return metadata


def list_voices(voice_prints_dir: str | Path | None = None) -> list[dict[str, Any]]:
    root = voice_prints_root(voice_prints_dir)
    if not root.exists():
        return []
    voices: list[dict[str, Any]] = []
    for child in sorted(root.iterdir()):
        # A stray `.tmp` dir is an incomplete enrollment (or a parked
        # overwrite backup) from a crashed run — never list it as a voice.
        if child.name.endswith(".tmp"):
            continue
        meta = child / "voice.json"
        if child.is_dir() and meta.exists():
            voices.append(json.loads(meta.read_text(encoding="utf-8")))
    return voices


def forget_voice(
    voice_id: str | None = None,
    delete_all: bool = False,
    voice_prints_dir: str | Path | None = None,
) -> int:
    root = voice_prints_root(voice_prints_dir)
    if not root.exists():
        return 0
    if delete_all:
        removed = 0
        for child in root.iterdir():
            if child.is_dir():
                shutil.rmtree(child)
                removed += 1
        return removed
    if not voice_id:
        raise VoiceCloneError("voice_id or delete_all is required")
    target = _resolve_voice_dir(root, voice_id)
    if not target.exists():
        raise VoiceCloneError(f"Unknown voice_id: {voice_id}")
    shutil.rmtree(target)
    return 1


def generate_voice_line(
    voice_id: str,
    text: str,
    output_wav: str | Path,
    emotion: str = "neutral",
    voice_prints_dir: str | Path | None = None,
) -> dict[str, Any]:
    """Synthesize with a local zero-shot model only; never substitute a voice."""
    root = voice_prints_root(voice_prints_dir)
    safe_id = validate_voice_id(voice_id)
    target = _resolve_voice_dir(root, safe_id)
    if not (target / "voice.json").exists():
        raise VoiceCloneError(f"Unknown voice_id: {safe_id}")
    if not text.strip():
        raise VoiceCloneError("Text is required")

    try:  # pragma: no cover - optional local backend
        from TTS.api import TTS  # type: ignore

        # P-03: callers now pass a fixed path under the GeneratedStems dir;
        # make sure its parent exists before the backend writes to it.
        Path(output_wav).parent.mkdir(parents=True, exist_ok=True)
        model = TTS(model_name="xtts_v2")
        model.tts_to_file(text=text, speaker_wav=str(target / "reference.wav"),
                          language="en", file_path=str(output_wav), emotion=emotion)
    except Exception:
        return {
            "status": "unavailable",
            "voice_id": voice_id,
            "error": "Local zero-shot cloning backend is not installed; no voice was substituted.",
        }

    return {"status": "ok", "voice_id": voice_id, "output_wav": str(output_wav)}
