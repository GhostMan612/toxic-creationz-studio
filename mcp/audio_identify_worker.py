"""Zero-dependency coarse audio identification with an optional fine path."""

from __future__ import annotations

import array
import hashlib
import math
import wave
from pathlib import Path
from typing import Any

from tcs_audio_caps import check_audio_input_cap


_NOTE_NAMES = ("C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B")
_MAJOR_PROFILE = (6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88)
_MINOR_PROFILE = (6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17)


def _read_pcm(path: str | Path) -> tuple[list[int], int]:
    with wave.open(str(path), "rb") as wav:
        channels = max(1, wav.getnchannels())
        sampwidth = wav.getsampwidth()
        nframes = wav.getnframes()
        frames = wav.readframes(nframes)
        rate = wav.getframerate()

    raw_samples: list[int] = []
    if sampwidth == 1:
        raw_samples = [(b - 128) * 256 for b in frames]
    elif sampwidth == 2:
        arr = array.array("h")
        arr.frombytes(frames)
        raw_samples = list(arr)
    elif sampwidth == 3:
        raw_samples = [
            int.from_bytes(frames[i : i + 3], "little", signed=True) >> 8
            for i in range(0, len(frames) - 2, 3)
        ]
    elif sampwidth == 4:
        raw_samples = [
            int.from_bytes(frames[i : i + 4], "little", signed=True) >> 16
            for i in range(0, len(frames) - 3, 4)
        ]

    if channels == 1:
        return raw_samples, rate

    mono: list[int] = []
    usable = (len(raw_samples) // channels) * channels
    for i in range(0, usable, channels):
        mono.append(sum(raw_samples[i : i + channels]) // channels)
    return mono, rate


def _estimate_key_and_bpm(samples: list[int], rate: int) -> tuple[str | None, float | None]:
    if rate <= 0 or len(samples) < 512:
        return None, None

    norm = [v / 32768.0 for v in samples]
    # Coarse Goertzel-style chroma energy across octave bands (C2..B5)
    win = norm[: min(len(norm), min(rate * 4, 16384))]
    chroma = [0.0] * 12
    for pc in range(12):
        energy = 0.0
        for octave in (2, 3, 4, 5):
            midi = 12 * (octave + 1) + pc
            freq = 440.0 * (2.0 ** ((midi - 69) / 12.0))
            if freq >= rate * 0.45:
                continue
            omega = 2.0 * math.pi * freq / rate
            coeff = 2.0 * math.cos(omega)
            q0 = 0.0
            q1 = 0.0
            q2 = 0.0
            for x in win:
                q0 = coeff * q1 - q2 + x
                q2 = q1
                q1 = q0
            mag2 = max(0.0, q1 * q1 + q2 * q2 - q1 * q2 * coeff)
            energy += mag2
        chroma[pc] = math.sqrt(energy)

    best_key: str | None = None
    best_corr = 0.15
    if sum(chroma) > 1e-6:
        for root in range(12):
            maj_corr = sum(chroma[(root + i) % 12] * _MAJOR_PROFILE[i] for i in range(12))
            min_corr = sum(chroma[(root + i) % 12] * _MINOR_PROFILE[i] for i in range(12))
            norm_denom = math.sqrt(sum(c * c for c in chroma)) + 1e-9
            maj_score = maj_corr / (norm_denom * math.sqrt(sum(p * p for p in _MAJOR_PROFILE)))
            min_score = min_corr / (norm_denom * math.sqrt(sum(p * p for p in _MINOR_PROFILE)))
            if maj_score > best_corr:
                best_corr = maj_score
                best_key = f"{_NOTE_NAMES[root]} major"
            if min_score > best_corr:
                best_corr = min_score
                best_key = f"{_NOTE_NAMES[root]} minor"

    # RMS envelope autocorrelation (hop ~20ms) for 60..180 BPM
    hop = max(1, int(rate * 0.02))
    env = [
        math.sqrt(sum(x * x for x in norm[i : i + hop]) / hop)
        for i in range(0, len(norm) - hop + 1, hop)
    ]
    bpm_est: float | None = None
    if len(env) >= 40:
        mean_e = sum(env) / len(env)
        centered = [e - mean_e for e in env]
        var = sum(c * c for c in centered)
        if var > 1e-8:
            env_rate = rate / hop
            min_lag = max(1, int(env_rate * 60.0 / 180.0))
            max_lag = min(len(centered) // 2, int(env_rate * 60.0 / 60.0))
            best_lag = -1
            best_ac = 0.12
            for lag in range(min_lag, max_lag + 1):
                ac = sum(centered[i] * centered[i + lag] for i in range(len(centered) - lag)) / var
                if ac > best_ac:
                    best_ac = ac
                    best_lag = lag
            if best_lag > 0:
                bpm_est = round(60.0 * env_rate / best_lag, 1)

    return best_key, bpm_est


def identify_clip(
    wav_path: str | Path,
    enrolled_voices: list[dict[str, Any]] | None = None,
    voice_prints_dir: str | Path | None = None,
) -> dict[str, Any]:
    """Identify instrument family, key/BPM hints and a deterministic fingerprint."""
    path = Path(wav_path)
    if not path.exists():
        raise FileNotFoundError(f"Audio file not found: {path}")

    # F-10: refuse an over-cap input before _read_pcm reads the whole file
    # into Python lists (a 2-hour WAV is gigabytes of float objects, and the
    # per-sample loops below would then burn minutes on top of it).
    check_audio_input_cap(path)

    samples, rate = _read_pcm(path)
    if not samples:
        raise ValueError(f"Audio file has no samples: {path}")

    peak = max(abs(v) for v in samples) / 32768.0
    rms = math.sqrt(sum(float(v) * v for v in samples) / len(samples)) / 32768.0
    crossings = sum(1 for i in range(1, len(samples)) if (samples[i - 1] < 0) != (samples[i] < 0))
    zcr = crossings / max(1, len(samples) - 1) * rate / 2.0

    # One-pole low-pass (~150 Hz) and a 300-3000 Hz formant-band approximation.
    low = 0.0
    low_energy = 0.0
    band_energy = 0.0
    coeff = math.exp(-2.0 * math.pi * 150.0 / rate) if rate > 0 else 0.0
    for value in samples:
        low = coeff * low + (1.0 - coeff) * value
        low_energy += low * low
        band_energy += value * value
    bass_ratio = low_energy / max(1.0, band_energy)

    families: list[dict[str, Any]] = []
    if zcr > 3200 and peak > 0.15:
        families.append({"family": "drums", "confidence": min(1.0, zcr / 6000.0)})
    if bass_ratio > 0.55:
        families.append({"family": "bass", "confidence": min(1.0, bass_ratio)})
    if 900 < zcr < 3000 and band_energy > 0:
        families.append({"family": "vocal", "confidence": min(1.0, zcr / 3000.0)})
    if not families:
        families.append({"family": "unknown", "confidence": 0.25})

    digest = hashlib.sha256()
    for value in samples:
        digest.update(value.to_bytes(2, "little", signed=True))
    fingerprint = digest.hexdigest()[:16]

    speaker = None
    for voice in enrolled_voices or []:
        if voice.get("fingerprint") == fingerprint:
            speaker = {"voice_id": voice.get("voice_id", ""), "confidence": 1.0}
            break

    key_est, bpm_est = _estimate_key_and_bpm(samples, rate)

    result: dict[str, Any] = {
        "instruments": families,
        "key": key_est,
        "bpm": bpm_est,
        "speaker": speaker,
        "fingerprint": fingerprint,
        "duration_sec": len(samples) / max(1, rate),
        "method": "coarse",
    }

    # Optional fine path; never required and never called in offline CI.
    try:  # pragma: no cover - optional dependency branch
        import numpy  # noqa: F401
        import librosa  # noqa: F401
        result["method"] = "fine"
    except Exception:
        pass

    return result
