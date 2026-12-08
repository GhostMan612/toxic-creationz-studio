"""Hand-mutant kill tests (B-05): one test per audit mutant M-1..M-6.

Each test is written so the named mutant fails it. The mutants were
applied by hand in a throwaway worktree and verified to fail (see the
PR body for the per-mutant result); the worktree was discarded and
this file ships the unmutated code + the kill tests only.

M-1  llm_router HEAVY_HINTS: delete one hint -> the prompt that
     only that hint makes heavy resolves fast instead.
M-2  llm_router load_config/save_config: drop a key in save_config,
     or ignore keys in load_config -> the round-trip breaks.
M-3  ai_audio_worker._synthesize_fallback_wav: move the duration /
     bpm clamps -> a boundary input synthesises the wrong length or
     reports the wrong bpm.
M-4  ai_audio_worker.parse_root_midi: only 4 example cases existed
     (Am, Cm, F#m, Bb) -> the full chromatic table pins every root.
M-5  ai_audio_worker.separate_stems: remove .lower() from
     norm_backend -> a mixed-case backend raises ValueError instead
     of separating.
M-6  ai_audio_worker.resolve_rpg_encounter_cue: reorder "critical"
     before "boss" -> an event with both keywords resolves to the
     wrong cue.

These tests import the production functions directly. They READ
ai_audio_worker.py but never edit it (UVR5 Phase A owns that file).
"""

from __future__ import annotations

import json
import os
import sys
import tempfile
import unittest
import urllib.error
import wave
from pathlib import Path
from unittest.mock import patch

_MCP_DIR = Path(__file__).resolve().parent
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

import llm_router  # noqa: E402
from ai_audio_worker import (  # noqa: E402
    _synthesize_fallback_wav,
    _write_stereo_wav,
    parse_root_midi,
    resolve_rpg_encounter_cue,
    separate_stems,
)


class _FakeResponse:
    def __init__(self, text: str = "answered"):
        self._text = json.dumps(
            {"choices": [{"message": {"content": text}}]}).encode("utf-8")

    def __enter__(self):
        return self

    def __exit__(self, *args):
        return False

    def read(self, n=-1):
        if n is None or n < 0:
            out, self._text = self._text, b""
            return out
        out, self._text = self._text[:n], self._text[n:]
        return out


def _fake_opener(request, timeout):
    return _FakeResponse("answered")


def _write_small_wav(path: Path) -> None:
    _write_stereo_wav(path, [0.2] * 512, [0.2] * 512, 44100)


class RouterHintKillTests(unittest.TestCase):
    """M-1: every HEAVY_HINT resolves heavy on its own."""

    # (prompt containing ONLY that hint, hint)
    _HINT_PROMPTS = [
        ("the arrangement is ready", "arrangement"),
        ("build an fx-chain for the vocal", "fx-chain"),
        ("build an fx chain for the vocal", "fx chain"),
        ("write a script", "script"),
        ("remix this", "remix"),
        ("coach me", "coach"),
        ("plan my day", "plan"),
        ("critique my take", "critique"),
        ("what is the song form", "song form"),
        ("help with lyrics", "lyrics"),
        ("storyboard the video", "storyboard"),
    ]

    def test_each_heavy_hint_resolves_heavy(self) -> None:
        for prompt, hint in self._HINT_PROMPTS:
            with self.subTest(hint=hint):
                self.assertEqual(
                    llm_router._task_tier(prompt, "auto"), "heavy")

    def test_non_hint_prompts_stay_fast(self) -> None:
        for prompt in ("hello", "arrange the stems",
                       "how do I mix this", "play a pad sound"):
            with self.subTest(prompt=prompt):
                self.assertEqual(
                    llm_router._task_tier(prompt, "auto"), "fast")

    def test_hint_routes_to_cloud_at_route_level(self) -> None:
        """The tier kill also holds through route_chat (provider_used)."""
        with tempfile.TemporaryDirectory() as tmp:
            config_file = str(Path(tmp) / "nope.json")
            settings = {"routing_mode": "hybrid",
                        "provider": "openrouter"}
            with patch.dict(os.environ,
                            {"OPENROUTER_API_KEY": "test-key-never-real"}):
                heavy = llm_router.route_chat(
                    "help with lyrics", "auto", settings, config_file,
                    _fake_opener)
                self.assertEqual(heavy["provider_used"], "openrouter")
                fast = llm_router.route_chat(
                    "hello", "auto", settings, config_file, _fake_opener)
                self.assertEqual(fast["provider_used"], "ollama")


class ConfigRoundTripKillTests(unittest.TestCase):
    """M-2: save -> load round-trips every key; invalid values raise."""

    def test_full_config_round_trip(self) -> None:
        cfg = dict(llm_router.DEFAULT_CONFIG)
        cfg.update({"routing_mode": "cloud_primary", "provider": "opencode",
                    "base_url": "https://opencode.ai/zen/v1",
                    "model": "opencode/free",
                    "uvr5_models_dir": "/storage/emulated/0/Documents/models",
                    "uvr5_default_model": "UVR-MDX-NET-Inst_HQ_2",
                    "uvr5_ensembles": {"vocals": ["model-a", "model-b"]}})
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp) / "ai_brain_config.json")
            self.assertEqual(llm_router.save_config(cfg, path), cfg)
            self.assertEqual(llm_router.load_config(path), cfg)

    def test_every_routing_mode_and_provider_round_trips(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp) / "ai_brain_config.json")
            for mode in ("local_only", "cloud_primary", "hybrid"):
                for provider, base in (
                        ("ollama", ""),
                        ("openrouter", "https://openrouter.ai/api/v1"),
                        ("opencode", "https://opencode.ai/zen/v1"),
                        ("custom", "")):
                    cfg = dict(llm_router.DEFAULT_CONFIG)
                    cfg.update({"routing_mode": mode, "provider": provider,
                                "base_url": base, "model": "m",
                                "uvr5_models_dir": ""})
                    with self.subTest(mode=mode, provider=provider):
                        llm_router.save_config(cfg, path)
                        self.assertEqual(llm_router.load_config(path), cfg)

    def test_extra_key_in_file_is_ignored(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "ai_brain_config.json"
            path.write_text(json.dumps({
                "routing_mode": "hybrid", "provider": "ollama",
                "base_url": "", "model": "", "uvr5_models_dir": "",
                "api_key": "must-never-load"}), encoding="utf-8")
            loaded = llm_router.load_config(str(path))
            self.assertNotIn("api_key", loaded)

    def test_invalid_routing_mode_and_provider_raise(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = str(Path(tmp) / "ai_brain_config.json")
            with self.assertRaises(ValueError):
                llm_router.save_config({"routing_mode": "sometimes"}, path)
            with self.assertRaises(ValueError):
                llm_router.save_config({"provider": "skynet"}, path)


class FallbackWavClampKillTests(unittest.TestCase):
    """M-3: duration / bpm clamp boundaries."""

    def _synth(self, duration, bpm, tmp):
        out = Path(tmp) / "out.wav"
        meta = _synthesize_fallback_wav(
            "soft pad", duration, out, key="Am", bpm=bpm)
        with wave.open(str(out), "rb") as wf:
            return meta, wf.getnframes()

    def test_duration_floor_0_5s(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            meta, nframes = self._synth(0.1, 124.0, tmp)
            self.assertEqual(meta["duration_sec"], 0.5)
            self.assertEqual(nframes, round(0.5 * 44100))

    def test_duration_ceiling_60s(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            meta, nframes = self._synth(61.0, 124.0, tmp)
            self.assertEqual(meta["duration_sec"], 60.0)
            self.assertEqual(nframes, round(60.0 * 44100))

    def test_bpm_floor_and_ceiling(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            meta, _ = self._synth(0.25, 39.0, tmp)
            self.assertEqual(meta["bpm"], 40.0)
            meta, _ = self._synth(0.25, 241.0, tmp)
            self.assertEqual(meta["bpm"], 240.0)


class ParseRootMidiKillTests(unittest.TestCase):
    """M-4: the full chromatic table, not just 4 examples."""

    _CASES = [
        ("", (45, True)),
        ("X", (45, True)),
        ("C", (36, False)),
        ("Cmaj", (36, False)),
        ("Cmin", (36, True)),
        ("Cm", (36, True)),
        ("C#", (37, False)),
        ("Db", (37, False)),
        ("D", (38, False)),
        ("D#", (39, False)),
        ("Eb", (39, False)),
        ("E", (40, False)),
        ("F", (41, False)),
        ("F#", (42, False)),
        ("F#m", (42, True)),
        ("Gb", (42, False)),
        ("G", (43, False)),
        ("G#", (44, False)),
        ("Ab", (44, False)),
        ("A", (45, False)),
        ("Am", (45, True)),
        ("A#", (46, False)),
        ("Bb", (46, False)),
        ("Bbm", (46, True)),
        ("B", (47, False)),
        ("  am  ", (45, True)),
        ("Am7", (45, True)),
        ("A7", (45, False)),
        ("Amaj7", (45, False)),
    ]

    def test_parse_root_midi_table(self) -> None:
        for key, expected in self._CASES:
            with self.subTest(key=key):
                self.assertEqual(parse_root_midi(key), expected)


class SeparateStemsCaseKillTests(unittest.TestCase):
    """M-5: mixed-case backends separate instead of raising."""

    def test_mixed_case_backends(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            for backend in ("Offline", "DEMucs", "oFfLiNe"):
                with self.subTest(backend=backend):
                    inp = tmp_path / "in.wav"
                    _write_small_wav(inp)
                    res = separate_stems(
                        inp, tmp_path / f"out_{backend}",
                        backend=backend)
                    self.assertEqual(res["backend_used"],
                                     "offline_spectral_splitter")
                    self.assertEqual(sorted(res["stems"]),
                                     ["bass", "drums", "other", "vocals"])


class EncounterCueOrderKillTests(unittest.TestCase):
    """M-6: branch order — boss beats critical when both match."""

    def test_boss_beats_critical(self) -> None:
        self.assertEqual(
            resolve_rpg_encounter_cue("boss takes critical damage")
            ["event"], "boss_reveal")
        self.assertEqual(
            resolve_rpg_encounter_cue("critical hit on the boss")
            ["event"], "boss_reveal")

    def test_critical_only_is_critical_hit(self) -> None:
        self.assertEqual(
            resolve_rpg_encounter_cue("the rogue scores a critical hit")
            ["event"], "critical_hit")

    def test_other_branches_and_default_setting(self) -> None:
        self.assertEqual(
            resolve_rpg_encounter_cue("cast a fireball spell")
            ["event"], "spell_cast")
        self.assertEqual(
            resolve_rpg_encounter_cue("rest at the tavern")
            ["event"], "tavern_rest")
        # Default setting is "cosmic_horror", which itself contains
        # "cosmic" — a keywordless event resolves to cosmic_dread,
        # NOT exploration. Pinned, not fixed: changing the default
        # setting changes this.
        self.assertEqual(
            resolve_rpg_encounter_cue("a quiet evening")
            ["event"], "cosmic_dread")
        self.assertEqual(
            resolve_rpg_encounter_cue("a quiet evening", "")
            ["event"], "exploration")


if __name__ == "__main__":
    unittest.main()
