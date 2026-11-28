from __future__ import annotations

from typing import Any


def build_fx_replication_plan(fingerprint: dict[str, Any]) -> dict[str, Any]:
    """Translate acoustic FxFingerprintAnalyzer metrics into native Toxic Creationz Studio plugin parameters."""
    chain: list[dict[str, Any]] = []

    sat = float(fingerprint.get("saturation_index", 0.0))
    crest = float(fingerprint.get("crest_factor_db", 12.0))
    width = float(fingerprint.get("stereo_width", 0.0))
    delay_ms = float(fingerprint.get("detected_delay_ms", 0.0))
    delay_conf = float(fingerprint.get("delay_confidence", 0.0))
    rt60 = float(fingerprint.get("estimated_rt60_sec", 0.2))
    high_ratio = float(fingerprint.get("high_energy_ratio", 0.2))

    if sat > 0.25:
        chain.append({
            "plugin_type": "tcs_pedal_overdrive",
            "params": {
                "drive": round(min(18.0, 2.0 + sat * 14.0), 2),
                "tone": round(1800.0 + high_ratio * 4500.0, 1),
                "level": 0.72,
            },
        })
    elif sat > 0.10:
        chain.append({
            "plugin_type": "tcs_analog_tape",
            "params": {"drive": round(1.5 + sat * 8.0, 2), "mix": 0.85},
        })

    if crest < 9.0:
        chain.append({
            "plugin_type": "tcs_sidechain_comp",
            "params": {
                "thresholdDb": round(max(-36.0, -12.0 - (9.0 - crest) * 2.5), 1),
                "ratio": round(min(12.0, 3.0 + (9.0 - crest) * 0.8), 1),
                "mix": 1.0,
            },
        })

    if width > 0.22:
        chain.append({
            "plugin_type": "tcs_pedal_chorus",
            "params": {"rate": 1.1, "depth": round(min(0.85, width * 1.4), 2), "mix": 0.45},
        })

    if delay_ms >= 80.0 and delay_conf > 0.35:
        chain.append({
            "plugin_type": "tcs_pedal_delay",
            "params": {
                "timeMs": round(min(950.0, delay_ms), 1),
                "feedback": round(min(0.7, delay_conf * 0.65), 2),
                "mix": 0.32,
            },
        })

    if rt60 > 0.45:
        chain.append({
            "plugin_type": "tcs_pedal_reverb",
            "params": {
                "roomSize": round(min(0.92, 0.25 + rt60 * 0.25), 2),
                "damping": 0.45,
                "mix": round(min(0.65, 0.15 + rt60 * 0.12), 2),
            },
        })

    if not chain:
        chain.append({"plugin_type": "tcs_analog_tape", "params": {"drive": 2.0, "mix": 0.5}})

    return {"chain": chain, "plugin_count": len(chain)}


def plan_riff_remix(
    key: str = "C",
    scale: str = "natural_minor",
    bpm: float = 124.0,
    target_genre: str = "synthwave_80s",
    bars: int = 16,
    seed: int = 77,
) -> dict[str, Any]:
    """Build a structured remix plan feeding a snatched riff's key/BPM into WO-024B MusicTheoryEngine."""
    return {
        "rpc_method": "midi.generate_song_arrangement",
        "params": {
            "genre": target_genre,
            "key": key,
            "scale": scale,
            "bpm": max(55.0, min(200.0, float(bpm))),
            "bars": max(8, min(64, int(bars))),
            "seed": int(seed),
            "complexity": "standard",
            "include_counter_melody": True,
        },
    }
