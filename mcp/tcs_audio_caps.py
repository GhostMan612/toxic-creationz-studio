"""Shared input size/duration caps for the Python audio readers (F-10 / P-05).

One cap, one module: every reader entry point checks here — from the WAV
header, before any frame is read — so a long file is refused in milliseconds
instead of OOMing the MCP server (or burning minutes in per-sample Python
loops) first. The offline splitter builds ten full-length float lists per
input, so the cap is a memory budget, not just a duration limit.

PROVISIONAL CAPS — FLAGGED, NOT DECIDED: 10 minutes / 500 MB is the
starting point P-05 suggested (python-api audit §3) and the value F-10's
plan used as its example. Glenn's call whether these are the final caps;
until he picks, do not hard-code a second, different cap anywhere — the
``ai_audio_worker.py`` half (spec W2-15n) must read these same constants
once it is built, and any cap change lands here, in one place.

Deliberate non-change: ``identify_clip``'s per-sample fingerprint loop is
NOT truncated to a bounded prefix. The fingerprint is a matching key
(compared against enrolled voice prints); truncating it would change every
fingerprint the function produces. The duration/byte cap below bounds that
loop instead (10 minutes maximum), and the F-09 wait_for budgets bound the
wall time.
"""

from __future__ import annotations

import wave
from pathlib import Path

# Provisional — see the module docstring. Glenn's call.
MAX_INPUT_SECONDS = 600.0
MAX_INPUT_BYTES = 500 * 1024 * 1024


def check_audio_input_cap(
    path: str | Path, *, nframes: int | None = None, rate: int | None = None
) -> None:
    """Reject an audio input over the caps, before any frame is read.

    Checks the file size from the directory entry and the duration from the
    WAV header. When ``nframes``/``rate`` are given (the caller already read
    the header), the header is not re-opened. Raises ``ValueError`` naming
    the cap and the file's actual size/duration; returns ``None`` when the
    input is within both caps. Callers that raise their own error type
    (e.g. ``VoiceCloneError``) should translate the ``ValueError``.
    """
    p = Path(path)
    size = p.stat().st_size
    if size > MAX_INPUT_BYTES:
        raise ValueError(
            f"Audio input is {size} bytes, over the {MAX_INPUT_BYTES}-byte "
            f"input cap: {p}"
        )
    if nframes is None or rate is None:
        with wave.open(str(p), "rb") as wav:
            nframes = wav.getnframes()
            rate = wav.getframerate()
    duration = nframes / max(1, rate)
    if duration > MAX_INPUT_SECONDS:
        raise ValueError(
            f"Audio input is {duration:.1f}s, over the {MAX_INPUT_SECONDS:.0f}s "
            f"input cap: {p}"
        )
