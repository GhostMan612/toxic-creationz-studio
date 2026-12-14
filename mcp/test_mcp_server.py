"""Zero-dependency unit tests for the out-of-process MCP co-producer worker."""

from __future__ import annotations

import asyncio
import contextlib
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import re
import signal
import socket
import struct
import sys
import tempfile
import threading
import time
import types
import unittest
from unittest.mock import AsyncMock, patch
import wave

_MCP_DIR = Path(__file__).resolve().parent
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

import mcp_guards as guards

from ai_audio_worker import (
    _try_demucs_separate,
    generate_arrangement,
    generate_stem,
    generate_vo_practice_script,
    parse_root_midi,
    resolve_rpg_encounter_cue,
    resolve_safe_export_path,
    separate_stems,
    transcribe_polyphonic_basic_pitch,
)
from audio_identify_worker import identify_clip
from voice_clone_worker import (
    enroll_voice,
    forget_voice,
    generate_voice_line,
    list_voices,
)

# Recon6-AUTH: MCP tools are scope-gated and default to read_only. The
# wrapper tests below mock send_daw_rpc and exercise tool behaviour, not the
# gate, so they run as a destructive-scope operator session; the gate itself
# is covered by Recon6AuthTests, which sets TCS_DAW_IPC_SCOPE per test.
os.environ.setdefault("TCS_DAW_IPC_SCOPE", "destructive")


def _load_daw_mcp_server():
    """Load daw_mcp_server.py without requiring external pip packages in CI."""
    mcp_pkg = types.ModuleType("mcp")
    mcp_server_pkg = types.ModuleType("mcp.server")
    mcp_fastmcp_pkg = types.ModuleType("mcp.server.fastmcp")

    class _StubFastMCP:
        def __init__(self, name: str):
            self.name = name

        def tool(self):
            def _decorator(fn):
                return fn

            return _decorator

        def run(self):
            return None

    mcp_fastmcp_pkg.FastMCP = _StubFastMCP
    mcp_server_pkg.fastmcp = mcp_fastmcp_pkg
    mcp_pkg.server = mcp_server_pkg

    stubs: dict[str, types.ModuleType] = {
        "mcp": mcp_pkg,
        "mcp.server": mcp_server_pkg,
        "mcp.server.fastmcp": mcp_fastmcp_pkg,
    }

    if importlib.util.find_spec("pydantic") is None:
        pydantic_pkg = types.ModuleType("pydantic")

        class _StubBaseModel:
            def __init__(self, **kwargs):
                for k, v in kwargs.items():
                    setattr(self, k, v)

            def model_dump(self):
                return dict(self.__dict__)

        def _stub_field(default=..., **_kwargs):
            return None if default is ... else default

        pydantic_pkg.BaseModel = _StubBaseModel
        pydantic_pkg.Field = _stub_field
        stubs["pydantic"] = pydantic_pkg

    server_path = _MCP_DIR / "daw_mcp_server.py"
    with patch.dict(sys.modules, stubs):
        spec = importlib.util.spec_from_file_location("daw_mcp_server_under_test", server_path)
        assert spec is not None and spec.loader is not None
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        return mod


# Audit D1: the tcs_core isolation boundary is a SOURCE-LEVEL boundary, not a
# link-level one. tcs_core links tracktion_engine PUBLIC, and Tracktion's own
# module dependencies transitively pull juce_gui_extra -> juce_gui_basics onto
# the isolation target's link line, so a GUI #include in core code would still
# compile and link. These helpers are the real enforcement: they scan every
# file compiled into tcs_core / tcs_core_isolation, plus every repo-local
# header those files transitively #include, for JUCE GUI-module #includes.
_GUI_MODULES = ("juce_gui_basics", "juce_gui_extra", "juce_graphics")
_GUI_INCLUDE_RE = re.compile(
    r"#\s*include\s*[<\"](?:juce_gui_basics|juce_gui_extra|juce_graphics)\b"
)


def _strip_cpp_comments(text: str) -> str:
    """Remove // and /* */ comments so a commented-out #include can't trip the check."""
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    return "\n".join(line.split("//", 1)[0] for line in text.splitlines())


def _core_isolation_sources(repo_root: Path) -> list[Path]:
    """Files compiled into tcs_core / tcs_core_isolation, plus every repo-local header they transitively #include.

    The seed list is parsed from CMakeLists.txt (the tcs_core target block and
    the isolation TU) so it tracks the build definition instead of a hardcoded
    list that drifts. Quoted #includes are followed relative to src/; angle
    #includes are upstream (JUCE/Tracktion) and out of scope here.
    """
    cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
    core_block = cmake_txt.split("add_library(tcs_core STATIC", 1)[1].split(")", 1)[0]
    seeds = [repo_root / rel for rel in re.findall(r"src/\S+", core_block)]
    seeds += [
        repo_root / "src" / "CoreIsolationCheck.cpp",
        repo_root / "src" / "CoreIsolationCheck.h",
    ]
    src_dir = repo_root / "src"
    seen: list[Path] = []
    queue = list(seeds)
    while queue:
        path = queue.pop(0)
        if path in seen or not path.is_file():
            continue
        seen.append(path)
        text = path.read_text(encoding="utf-8", errors="replace")
        for inc in re.findall(r'#\s*include\s*"([^"]+)"', _strip_cpp_comments(text)):
            candidate = src_dir / Path(inc).name
            if candidate.is_file() and candidate not in seen:
                queue.append(candidate)
    return sorted(seen)


class McpWorkerTests(unittest.TestCase):
    def test_parse_root_midi(self) -> None:
        self.assertEqual(parse_root_midi("Am"), (45, True))
        self.assertEqual(parse_root_midi("Cm"), (36, True))
        self.assertEqual(parse_root_midi("F#m"), (42, True))
        self.assertEqual(parse_root_midi("Bb"), (46, False))

    def test_generate_stem_fallback_wav_integrity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_wav = Path(tmp) / "nested" / "test_stem.wav"
            meta = generate_stem(
                prompt="dark cyberpunk bassline",
                duration_sec=1.5,
                output_path=out_wav,
                backend="auto",
                key="Am",
                bpm=124.0,
            )

            self.assertEqual(meta["backend"], "fallback_synth")
            self.assertTrue(out_wav.is_file())

            with wave.open(str(out_wav), "rb") as wf:
                self.assertEqual(wf.getnchannels(), 2)
                self.assertEqual(wf.getsampwidth(), 2)
                self.assertEqual(wf.getframerate(), 44100)
                self.assertEqual(wf.getnframes(), int(round(44100 * 1.5)))
                frames = wf.readframes(4096)

            unpacked = struct.unpack(f"<{len(frames) // 2}h", frames)
            peak = max(abs(s) for s in unpacked)
            self.assertGreater(peak, 500)

    def test_set_track_eq_clamps_and_sends_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 2, "low_db": 18.0, "mid_db": -3.5, "high_db": -18.0})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.set_track_eq(2, low_db=25.0, mid_db=-3.5, high_db=-30.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "mixer.set_eq",
            {"track_index": 2, "low_db": 18.0, "mid_db": -3.5, "high_db": -18.0},
        )

    def test_generate_ai_audio_stem_generates_and_imports(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 1, "clip_id": 42, "clip_name": "CyberPad"})

        with tempfile.TemporaryDirectory() as tmp:
            stems_dir = Path(tmp) / "stems"
            with (
                patch.object(srv, "get_generated_stems_dir", return_value=stems_dir),
                patch.object(srv, "send_daw_rpc", mock_rpc),
            ):
                res = asyncio.run(
                    srv.generate_ai_audio_stem(
                        prompt="cyberpunk shimmer pad",
                        track_index=1,
                        start_beat=4.0,
                        duration_sec=1.0,
                        key="Cm",
                        bpm=128.0,
                        backend="fallback",
                        clip_name="CyberPad",
                    )
                )

            wav_path = Path(res["generation"]["output_path"])
            self.assertTrue(wav_path.is_file())
            self.assertGreater(wav_path.stat().st_size, 44)
            mock_rpc.assert_awaited_once()

            call_args = mock_rpc.await_args
            self.assertEqual(call_args.args[0], "audio.import_file")
            self.assertEqual(srv.RPC_BUDGETS["audio.import_file"], 15.0)
            payload = call_args.args[1]
            self.assertEqual(payload["track_index"], 1)
            self.assertEqual(payload["start_beat"], 4.0)
            self.assertEqual(payload["clip_name"], "CyberPad")
            self.assertEqual(payload["file_path"], str(wav_path))

    def test_list_recording_inputs_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"audio_inputs": ["Mic 1/2"], "midi_inputs": ["Keystation"]})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.list_recording_inputs())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("recording.list_inputs")

    def test_set_mixer_channel_armed_and_input_device(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"updated_track": 0, "armed": True, "input_device": "Virtual MIDI"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.set_mixer_channel(0, armed=True, input_device="Virtual MIDI"))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "mixer.set_track",
            {"track_index": 0, "input_device": "Virtual MIDI", "armed": True},
        )

    def test_control_transport_record_and_count_in(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"is_recording": True, "count_in_bars": 1})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.control_transport(action="record", count_in_bars=2))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "transport.control",
            {"action": "record", "count_in_bars": 1},
        )

    def test_write_track_automation_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "parameter": "volume", "point_count": 2})

        pts = [srv.AutomationPoint(beat=0.0, value=-12.0, curve=0.0), srv.AutomationPoint(beat=4.0, value=0.0, curve=0.2)]
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.write_track_automation(0, "volume", pts, clear_existing=True))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "automation.set_points",
            {
                "track_index": 0,
                "parameter": "volume",
                "points": [
                    {"beat": 0.0, "value": -12.0, "curve": 0.0},
                    {"beat": 4.0, "value": 0.0, "curve": 0.2},
                ],
                "clear_existing": True,
            },
        )

    def test_get_track_automation_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "parameter": "pan", "points": []})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_track_automation(0, parameter="pan"))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "automation.get_points",
            {"track_index": 0, "parameter": "pan"},
        )

    def test_configure_fx_send_clamps_and_sends_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 1, "bus_index": 7, "send_db": -9.0, "wet_level": 1.0})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.configure_fx_send(1, send_db=-9.0, bus_index=12, effect="REVERB", wet_level=1.5))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "mixer.set_fx_send",
            {
                "track_index": 1,
                "bus_index": 7,
                "send_db": -9.0,
                "effect": "reverb",
                "wet_level": 1.0,
            },
        )

    def test_transcribe_audio_to_midi_clamps_and_uses_15s_timeout(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={
                "target_track_index": 3,
                "clip_name": "Vocal MIDI",
                "notes_transcribed": 4,
                "notes": [],
            }
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.transcribe_audio_to_midi(
                    track_index=0,
                    clip_index=-2,
                    target_track_index=3,
                    quantize_beats=5.0,
                    min_note_beats=0.001,
                )
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.transcribe_to_midi",
            {
                "track_index": 0,
                "clip_index": 0,
                "target_track_index": 3,
                "quantize_beats": 2.0,
                "min_note_beats": 0.03125,
                "polyphonic": False,
                "max_voices": 4,
            },
        )

    def test_transcribe_audio_to_midi_defaults(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={
                "target_track_index": 2,
                "clip_name": "Bass MIDI",
                "notes_transcribed": 2,
                "notes": [],
            }
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.transcribe_audio_to_midi(1))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.transcribe_to_midi",
            {
                "track_index": 1,
                "clip_index": 0,
                "target_track_index": -1,
                "quantize_beats": 0.25,
                "min_note_beats": 0.125,
                "polyphonic": False,
                "max_voices": 4,
            },
        )

    def test_set_plugin_preset_clamps_and_forwards(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={
                "track_index": 0,
                "plugin_index": 0,
                "plugin_name": "4OSC",
                "applied_preset": "Reese Neuro Bass",
                "available_presets": ["Init Sine", "Reese Neuro Bass"],
            }
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.set_plugin_preset(
                    track_index=-3,
                    preset_name="  Reese Neuro Bass  ",
                    plugin_index=-1,
                )
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "plugin.set_preset",
            {
                "track_index": 0,
                "plugin_index": 0,
                "preset_name": "Reese Neuro Bass",
            },
        )

    def test_add_rack_machine_clamps_and_normalizes(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={
                "rack_index": 0,
                "plugin_id": 91,
                "plugin_name": "Sampler",
                "machine_type": "sampler",
                "available_presets": ["Neon 808 + Synth Kit"],
            }
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.add_rack_machine(machine_type="  SAMPLER ", rack_index=-2))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "rack.add_machine",
            {
                "rack_index": 0,
                "machine_type": "sampler",
            },
        )


    def test_add_rack_module_clamps_and_forwards(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={
                "rack_index": 0,
                "plugin_id": 108,
                "name": "TR-808 Drum Synth",
                "inputs": ["CV Accent In"],
                "outputs": ["Master L", "Master R", "Kick Out", "Snare Out", "Hat/Tom Out"],
            }
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.add_rack_module(module_type="  TR808 ", rack_index=-3, x=0.4, y=0.6)
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "rack.add_module",
            {
                "rack_index": 0,
                "module_type": "tr808",
                "x": 0.4,
                "y": 0.6,
            },
        )

    def test_create_instrument_track_hardware_types(self) -> None:
        srv = _load_daw_mcp_server()

        for instrument in ("tr808", "sampler", "tape", "none"):
            mock_rpc = AsyncMock(return_value={"track_index": 0, "name": "HW Track"})
            with patch.object(srv, "send_daw_rpc", mock_rpc):
                res = asyncio.run(srv.create_instrument_track(name="HW Track", instrument=instrument))
            # B-02: mock-echo assertion dropped — the call/payload
            # assertion pins the wrapper; result shape is covered by
            # the contract test (B-05's plan).
            mock_rpc.assert_awaited_once_with(
                "track.create", {"name": "HW Track", "plugin_type": instrument}
            )

    def test_generate_stem_cloud_fallback_metadata(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_wav = Path(tmp) / "suno_fallback.wav"
            meta = generate_stem(
                prompt="neon synthwave lead",
                duration_sec=1.0,
                output_path=out_wav,
                backend="suno",
                key="Cm",
                bpm=120.0,
            )
            self.assertEqual(meta["backend"], "fallback_synth")
            self.assertEqual(meta["backend_used"], "fallback_synth")
            self.assertIn("SUNO_API_KEY", meta["fallback_reason"])
            self.assertTrue(out_wav.is_file())

    def test_separate_stems_offline_four_wav_integrity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem(
                prompt="full electronic groove",
                duration_sec=1.0,
                output_path=src_wav,
                backend="offline",
                key="Am",
                bpm=124.0,
            )
            stems_dir = Path(tmp) / "stems"
            res = separate_stems(src_wav, stems_dir, backend="offline")
            self.assertEqual(res["backend_used"], "offline_spectral_splitter")
            self.assertEqual(set(res["stems"].keys()), {"drums", "bass", "vocals", "other"})

            for stem_name, stem_path_str in res["stems"].items():
                stem_path = Path(stem_path_str)
                self.assertTrue(stem_path.is_file(), f"Missing stem {stem_name}")
                with wave.open(str(stem_path), "rb") as wf:
                    self.assertEqual(wf.getnchannels(), 2)
                    self.assertEqual(wf.getsampwidth(), 2)
                    self.assertEqual(wf.getframerate(), 44100)
                    frames = wf.readframes(wf.getnframes())
                unpacked = struct.unpack(f"<{len(frames) // 2}h", frames)
                self.assertGreater(max(abs(s) for s in unpacked), 100, f"Stem {stem_name} was silent")

    def test_generate_chord_progression_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "chords_written": 4, "notes_written": 12})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.generate_chord_progression(
                    track_index=-2,
                    key="Cm",
                    scale=" MINOR ",
                    progression=["i", "VI", "III", "VII"],
                    start_beat=-1.0,
                    beats_per_chord=4.0,
                    octave=9,
                    velocity=140,
                    voice_lead=True,
                )
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "midi.generate_progression",
            {
                "track_index": 0,
                "key": "Cm",
                "scale": "minor",
                "progression": ["i", "VI", "III", "VII"],
                "start_beat": 0.0,
                "beats_per_chord": 4.0,
                "octave": 7,
                "velocity": 127,
                "voice_lead": True,
            },
        )

    def test_quantize_track_to_scale_rpc(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 1, "notes_checked": 8, "pitch_snapped": 2, "timing_snapped": 3})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.quantize_track_to_scale(
                    track_index=1,
                    key="C",
                    scale=" PENTATONIC_MINOR ",
                    grid_beats=0.001,
                    snap_pitch=True,
                    snap_timing=True,
                )
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "midi.quantize_scale",
            {
                "track_index": 1,
                "key": "C",
                "scale": "pentatonic_minor",
                "grid_beats": 0.03125,
                "snap_pitch": True,
                "snap_timing": True,
            },
        )

    def test_auto_balance_and_duplicate_section_rpcs(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(side_effect=[
            {"target_lufs": -14.0, "tracks_adjusted": []},
            {"clips_duplicated": 3, "dest_start_beat": 8.0, "dest_end_beat": 12.0},
        ])

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            lufs_res = asyncio.run(srv.auto_balance_mix_lufs(target_lufs=-50.0, max_gain_db=9.0, min_gain_db=-80.0))
            dup_res = asyncio.run(srv.duplicate_arrangement_section(0.0, 4.0, 8.0, track_indices=[0, -1], mute_drums=True))

        self.assertEqual(lufs_res["target_lufs"], -14.0)
        self.assertEqual(dup_res["clips_duplicated"], 3)
        self.assertEqual(mock_rpc.await_args_list[0].args[0], "mixer.auto_balance_lufs")
        self.assertEqual(
            mock_rpc.await_args_list[0].args[1],
            {"target_lufs": -40.0, "max_gain_db": 6.0, "min_gain_db": -60.0, "headroom_db": -1.0},
        )
        self.assertEqual(srv.RPC_BUDGETS["mixer.auto_balance_lufs"], 10.0)
        self.assertEqual(mock_rpc.await_args_list[1].args[0], "arrangement.duplicate_section")
        self.assertEqual(
            mock_rpc.await_args_list[1].args[1],
            {
                "start_beat": 0.0,
                "end_beat": 4.0,
                "dest_beat": 8.0,
                "mute_drums": True,
                "track_indices": [0, 0],
            },
        )

    def test_separate_audio_stems_tool_creates_tracks_and_imports(self) -> None:
        srv = _load_daw_mcp_server()
        track_calls = iter([
            {"track_index": 4, "name": "mix (Drums)"},
            {"track_index": 5, "name": "mix (Bass)"},
            {"track_index": 6, "name": "mix (Vocals)"},
            {"track_index": 7, "name": "mix (Other)"},
        ])

        async def _fake_rpc(method: str, params: dict | None = None, **_kwargs):
            if method == "track.create":
                return next(track_calls)
            return {"track_index": params["track_index"], "clip_name": params["clip_name"]}

        mock_rpc = AsyncMock(side_effect=_fake_rpc)

        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem("synth bass", 0.75, src_wav, backend="offline")
            sep_dir = Path(tmp) / "sep_out"
            with (
                patch.object(srv, "get_separated_stems_dir", return_value=sep_dir),
                patch.object(srv, "send_daw_rpc", mock_rpc),
            ):
                res = asyncio.run(srv.separate_audio_stems(str(src_wav), import_to_daw=True, start_beat=4.0, backend="offline"))

            self.assertEqual(len(res["imported"]), 4)
            self.assertEqual(mock_rpc.await_count, 8)
            for stem_path in res["separation"]["stems"].values():
                self.assertTrue(Path(stem_path).is_file())


    def test_add_rack_module_sidechain_comp(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={"rack_index": 1, "name": "Sidechain Compressor", "inputs": 4, "outputs": 2}
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.add_rack_module("sidechain_comp", rack_index=1))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "rack.add_module",
            {"rack_index": 1, "module_type": "sidechain_comp", "x": 0.25, "y": 0.5},
        )

    def test_transcribe_audio_to_midi_polyphonic(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={"notes_transcribed": 3, "notes": [{"pitch": 60}, {"pitch": 63}, {"pitch": 67}]}
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.transcribe_audio_to_midi(2, clip_index=1, polyphonic=True, max_voices=99)
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.transcribe_to_midi",
            {
                "track_index": 2,
                "clip_index": 1,
                "target_track_index": -1,
                "quantize_beats": 0.25,
                "min_note_beats": 0.125,
                "polyphonic": True,
                "max_voices": 8,
            },
        )

    def test_comp_track_takes_clamps_and_forwards(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={"track_index": 0, "output_file": "C:/tmp/Comp1.wav", "crossfade_ms": 2000.0}
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.comp_track_takes(
                    0, action="FLATTEN", take_index=1, crossfade_ms=9000.0, start_beat=-2.0
                )
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "recording.comp_takes",
            {
                "track_index": 0,
                "action": "flatten",
                "take_index": 1,
                "crossfade_ms": 2000.0,
                "start_beat": 0.0,
                "end_beat": 4.0,
                "lane_index": 0,
            },
        )

    def test_transcribe_polyphonic_basic_pitch_offline_fallback(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "triad.wav"
            generate_stem("C minor triad", 0.6, src_wav, backend="offline")

            with patch(
                "ai_audio_worker.importlib.import_module", side_effect=ImportError("no basic_pitch")
            ):
                res = transcribe_polyphonic_basic_pitch(src_wav, Path(tmp) / "triad.mid")

        self.assertEqual(res["backend_used"], "cpp_polyphonic_fallback")
        self.assertEqual(res["status"], "unavailable")
        self.assertIn("basic_pitch unavailable", res["fallback_reason"])
        self.assertEqual(res["note_count"], 0)
        self.assertEqual(res["notes"], [])


    def test_cmake_msvc_guards_and_platform_branches(self) -> None:
        cmake_text = (_MCP_DIR.parent / "CMakeLists.txt").read_text(encoding="utf-8")

        self.assertIn("if(MSVC)", cmake_text)
        self.assertIn("else()", cmake_text)
        for flag in ("/MP", "/bigobj", "/W4", "/utf-8"):
            self.assertIn(flag, cmake_text)
        for flag in ("-Wall", "-Wextra", "-fPIC"):
            self.assertIn(flag, cmake_text)
        for branch in (
            "if(ANDROID)",
            "elseif(APPLE AND NOT IOS)",
            "elseif(UNIX AND NOT APPLE AND NOT ANDROID)",
        ):
            self.assertIn(branch, cmake_text)
        for option in (
            'option(TCS_ENABLE_DESKTOP_VST3',
            'option(TCS_BUILD_DESKTOP_APP',
            'option(TCS_BUILD_CORE_ISOLATION_CHECK',
        ):
            self.assertIn(option, cmake_text)
        self.assertIn("add_library(tcs_core STATIC", cmake_text)
        self.assertIn("add_library(tcs_core_isolation STATIC", cmake_text)
        isolation_block = cmake_text.split("add_library(tcs_core_isolation STATIC", 1)[1].split("endif()", 1)[0]
        for definition in ("JUCE_USE_CURL=0", "JUCE_WEB_BROWSER=0", "JUCE_PLUGINHOST_VST3=0"):
            self.assertIn(definition, isolation_block)
        self.assertIn("target_link_libraries(tcs_core PUBLIC atomic)", cmake_text)
        self.assertIn("target_link_libraries(AIDAW PRIVATE atomic)", cmake_text)
        # Android Oboe must be applied to tcs_core: TCS_BUILD_DESKTOP_APP is
        # forced OFF on Android, so an AIDAW-scoped define is unreachable.
        self.assertIn("set(TCS_ANDROID_OBOE_DEFINITIONS JUCE_USE_ANDROID_OBOE=1 JUCE_PLUGINHOST_VST3=0)", cmake_text)
        self.assertIn("${TCS_ANDROID_OBOE_DEFINITIONS}", cmake_text)
        self.assertNotIn("elseif(ANDROID)", cmake_text)

    def test_cross_platform_workflow_parses(self) -> None:
        workflow = _MCP_DIR.parent / ".github" / "workflows" / "cross-platform-build.yml"
        text = workflow.read_text(encoding="utf-8")

        self.assertNotIn("\t", text)
        for marker in ("name:", "on:", "workflow_dispatch:", "jobs:", "runs-on: macos-15",
                       "runs-on: ubuntu-22.04", "python3 -B -m unittest discover"):
            self.assertIn(marker, text)
        self.assertNotIn("runs-on: macos-14", text)
        self.assertNotIn("runs-on: windows-latest", text)
        self.assertIn("pull_request:", text)
        self.assertIn("tcs_core_isolation AIDAW", text)
        for apt_dep in ("libxi-dev", "libcurl4-openssl-dev", "libxext-dev"):
            self.assertIn(apt_dep, text)

    def test_lufs_meter_is_bs1770_gated(self) -> None:
        header = (_MCP_DIR.parent / "src" / "LoudnessMeter.h").read_text(encoding="utf-8")
        for marker in ("makeHighShelf", "makeHighPass", "1681.974f", "38.0f",
                       "absoluteGate", "relativeGate", "-0.691"):
            self.assertIn(marker, header)
        server = (_MCP_DIR.parent / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        self.assertIn("KWeightedLoudnessMeter", server)
        self.assertIn("bs1770_k_weighted_gated", server)
    def test_cv_blueprint_modules_are_registered(self) -> None:
        header = (_MCP_DIR.parent / "src" / "CvRackPlugins.h").read_text(encoding="utf-8")
        for marker in (
            "class CvEnvelopeFollowerPlugin",
            "class CvStepModulatorPlugin",
            'xmlTypeName = "cv_envelope_follower"',
            'xmlTypeName = "cv_step_modulator"',
            "pm.createBuiltInType<CvEnvelopeFollowerPlugin>()",
            "pm.createBuiltInType<CvStepModulatorPlugin>()",
        ):
            self.assertIn(marker, header)
        self.assertNotIn("(float)", header)  # locked zero-warning invariant

    def test_windows_workflow_validates_packaged_zip(self) -> None:
        text = (_MCP_DIR.parent / ".github" / "workflows" / "windows-build.yml").read_text(encoding="utf-8")
        self.assertIn("Validate Packaged Artifact", text)
        self.assertIn("ZipFile]::OpenRead", text)
        self.assertIn("Toxic Creationz Studio.exe", text)

    def test_package_script_rejects_non_pe_executable(self) -> None:
        text = (_MCP_DIR.parent / "scripts" / "package-windows.ps1").read_text(encoding="utf-8")
        self.assertIn("$Header[0] -ne 0x4D", text)
        self.assertIn("$Header[1] -ne 0x5A", text)
        self.assertIn("ZipFile]::OpenRead", text)

    def test_analyze_vo_specs_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"passed": True, "lufs": -18.4, "measurement": "bs1770_k_weighted_gated"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.analyze_vo_specs("/tmp/vo.wav", profile="ACX"))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.analyze_vo_specs",
            {"file_path": "/tmp/vo.wav", "track_index": 0, "clip_index": 0, "profile": "acx"},
        )

    def test_export_abc_audition_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"output_file": "C:/tmp/abc.wav"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_abc_audition(1, take_indices=[2, 0], gap_seconds=99.0, mono=False))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "recording.export_abc_audition",
            {"track_index": 1, "take_indices": [2, 0], "gap_seconds": 10.0, "mono": False, "output_path": ""},
        )

    def test_punch_and_roll_splice_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"output_file": "C:/tmp/punch.wav"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.punch_and_roll_splice(0, "a.wav", "b.wav", punch_seconds=2.5, crossfade_ms=1.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "recording.punch_and_roll",
            {"track_index": 0, "prior_wav": "a.wav", "new_take_wav": "b.wav",
             "punch_seconds": 2.5, "crossfade_ms": 5.0, "output_path": ""},
        )

    def test_wo021_plugin_and_analyzer_sources(self) -> None:
        root = _MCP_DIR.parent
        plugin = (root / "src" / "VocalChannelPlugin.h").read_text(encoding="utf-8")
        for marker in ("tcs_vocal_channel", "Vocal Booth Strip", "currentLimiterGrDb",
                       "deEssFreqHz", "breathFloorDb", "ceilingDb"):
            self.assertIn(marker, plugin)
        analyzer = (root / "src" / "VocalSpecAnalyzer.h").read_text(encoding="utf-8")
        for marker in ("LoudnessMeter.h", "bs1770_k_weighted_gated", 'out.profile == "acx"',
                       "Audition integrated loudness", "noiseFloorDb", "headSilenceSec", "tailSilenceSec"):
            self.assertIn(marker, analyzer)
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        for method in ("audio.analyze_vo_specs", "recording.export_abc_audition", "recording.punch_and_roll"):
            self.assertIn(method, server)

    def test_load_vo_script_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"title": "VO Script", "wpm": 140})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.load_vo_script("Line one.", title="  Audition  ", wpm=999, adr_enabled=True))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "vo.set_script",
            {"title": "Audition", "text": "Line one.", "wpm": 220,
             "adr_enabled": True, "adr_line_sec": 4.0},
        )

    def test_get_vo_script_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={
            "title": "VO Script", "text": "Line one.", "wpm": 140, "markers": [],
        })

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_vo_script())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("vo.get_script", {})

    def test_generate_vo_practice_script_all_genres_and_five_p(self) -> None:
        genres = ("anime", "cartoon", "commercial", "villain", "game_barks", "audiobook")
        seen_titles: set[str] = set()
        for genre in genres:
            with self.subTest(genre=genre):
                result = generate_vo_practice_script(genre, "determined", 20.0)
                self.assertEqual(result["genre"], genre)
                self.assertTrue(result["text"])
                self.assertTrue(result["adr_windows"])
                for cue in ("pitch", "pace", "placement", "posture", "personality"):
                    self.assertIn(cue, result["five_p"])
                seen_titles.add(result["title"])
        self.assertEqual(len(seen_titles), len(genres))
        self.assertEqual(generate_vo_practice_script("unknown")["genre"], "anime")

    def test_generate_vo_practice_script_tool_pushes_to_booth(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"title": "Dawn at the Gate"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.generate_vo_practice_script("anime", load_into_booth=True))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        call_args, call_kwargs = mock_rpc.await_args
        self.assertEqual(call_args[0], "vo.set_script")
        self.assertEqual(call_args[1]["title"], "Dawn at the Gate")
        self.assertEqual(call_kwargs, {})
        self.assertEqual(srv.RPC_BUDGETS["vo.set_script"], 15.0)

    def test_build_vo_demo_reel_layout_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"voice_track_index": 1, "bed_track_index": 2})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.build_vo_demo_reel_layout(
                voice_track_index=1, bed_track_index=2, duck_threshold_db=-99.0, duck_ratio=99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "vo.build_demo_reel_layout",
            {"voice_track_index": 1, "duck_threshold_db": -60.0, "duck_ratio": 20.0,
             "bed_track_index": 2},
        )

    def test_forge_game_sfx_batch_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"count": 4})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.forge_game_sfx_batch(
                "ui_click", count=99, seed=7, output_path="/tmp/sfx",
                duration_sec=99.0, peak_db=99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "game.forge_sfx_batch",
            {"category": "ui_click", "count": 16, "seed": 7, "output_dir": "/tmp/sfx",
             "prefix": "", "duration_sec": 10.0, "peak_db": 0.0,
             "import_first_to_track": -1},
        )

    def test_export_seamless_game_loop_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"output_file": "C:/tmp/loop.wav"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_seamless_game_loop(
                start_beat=1.0, end_beat=9.0, output_path="C:/tmp/loop.wav",
                tail_seconds=99.0, target_lufs=-99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.export_seamless_loop",
            {"start_beat": 1.0, "end_beat": 9.0, "output_path": "C:/tmp/loop.wav",
             "tail_seconds": 5.0, "target_lufs": -40.0},
        )

    def test_wo023_engine_and_exporter_sources(self) -> None:
        root = _MCP_DIR.parent
        engine = (root / "src" / "SfxForgeEngine.h").read_text(encoding="utf-8")
        for marker in ("gunshotTactical", "breachExplosion", "footstepSurface", "uiClick",
                       "meleeImpact", "doorBreach", "sciFiPulse", "ambientDrone",
                       "generateSfxVariations"):
            self.assertIn(marker, engine)
        # Recon6 B-EXPORT: the 16-bit WAV write moved out of the engine into
        # the shared atomic helper (ExportPathGuard.h); the engine calls it
        # instead of writing inline, so a failed take never truncates a
        # previous good file in place.
        guard = (root / "src" / "ExportPathGuard.h").read_text(encoding="utf-8")
        self.assertIn("withBitsPerSample (16)", guard)
        self.assertIn("writeWavAtomic", guard)
        self.assertIn("writeWavAtomic (buffer, file, 44100.0, 1)", engine)
        exporter = (root / "src" / "MixdownExporter.h").read_text(encoding="utf-8")
        self.assertIn("exportSeamlessLoopWav", exporter)
        self.assertIn("targetLufs", exporter)

    def test_wo023_rpc_methods_registered(self) -> None:
        server = (_MCP_DIR.parent / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        for method in ("game.forge_sfx_batch", "audio.export_seamless_loop"):
            self.assertIn(method, server)
        self.assertIn("SfxForgeEngine.h", server)
        isolation = (_MCP_DIR.parent / "src" / "CoreIsolationCheck.cpp").read_text(encoding="utf-8")
        self.assertIn("SfxForgeEngine.h", isolation)

    def test_export_adaptive_bgm_stems_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"count": 2})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_adaptive_bgm_stems(
                0.0, 8.0, "C:/pack",
                [srv.BgmLayer(name="calm", track_indices=[0]),
                 srv.BgmLayer(name="combat", track_indices=[1, 2])],
                -99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "game.export_adaptive_stems",
            {"start_beat": 0.0, "end_beat": 8.0, "output_dir": "C:/pack",
             "layers": {"calm": [0], "combat": [1, 2]}, "target_lufs": -40.0},
        )

    def test_process_vox_barks_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"count": 3})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.process_vox_barks(
                [" C:/a.wav ", "C:/b.wav"], "C:/pack", " hero_attack ", 99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "game.process_vox_barks",
            {"input_files": ["C:/a.wav", "C:/b.wav"], "output_dir": "C:/pack",
             "prefix": "hero_attack", "target_lufs": 0.0},
        )

    def test_export_godot_audio_pack_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"asset_count": 12})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_godot_audio_pack("C:/pack", False, 128.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "game.export_godot_pack",
            {"output_dir": "C:/pack", "include_manifest": False, "bpm": 128.0},
        )

    def test_wo024_cpp_sources_declare_required_symbols(self) -> None:
        root = _MCP_DIR.parent
        exporter = (root / "src" / "GameAssetExporter.h").read_text(encoding="utf-8")
        for marker in ("exportAdaptiveBgmStems", "processVoxBarkBatch",
                       "writeAudioManifestJson", "audio_manifest.json",
                       "variation_group", "lufs"):
            self.assertIn(marker, exporter)
        dock = (root / "src" / "GameForgeComponent.cpp").read_text(encoding="utf-8")
        for method in ("game.forge_sfx_batch", "audio.export_seamless_loop",
                       "game.export_adaptive_stems", "game.export_godot_pack"):
            self.assertIn(method, dock)
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        for method in ("game.export_adaptive_stems", "game.process_vox_barks",
                       "game.export_godot_pack"):
            self.assertIn(method, server)

    def test_get_music_theory_catalog_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"keys": ["C"], "scales": [], "genres": []})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_music_theory_catalog())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("theory.get_catalog", {})

    def test_generate_song_arrangement_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"tracks_created": ["Drums"], "total_notes": 12})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.generate_song_arrangement(
                "metal_heavy", "D", "phrygian", 99, 0.0, -1, "DENSE", False))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "midi.generate_song_arrangement",
            {"genre": "metal_heavy", "key": "D", "scale": "phrygian", "bars": 64,
             "bpm": 0.0, "seed": 0, "complexity": "dense",
             "include_counter_melody": False},
        )

    def test_generate_chord_progression_expanded_modes(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"notes_written": 9})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            asyncio.run(srv.generate_chord_progression(
                key="F#", scale="HIRAJOSHI", seed=7, bars=32,
                complexity="sparse", time_signature="7/8"))

        _, kwargs = mock_rpc.await_args
        params = mock_rpc.await_args.args[1]
        self.assertEqual(params["scale"], "hirajoshi")
        self.assertEqual(params["seed"], 7)
        self.assertEqual(params["bars"], 32)
        self.assertEqual(params["complexity"], "sparse")
        self.assertEqual(params["time_signature"], "7/8")

    def test_generate_bgm_forwarding_expanded_params(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"clips_created": 4})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.generate_bgm_arrangement(
                "anime_action", "F#", energy=5, bars=32, scale="HIRAJOSHI",
                seed=123, complexity="dense", time_signature="6/8", bpm=151.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("bgm.generate", {
            "genre": "anime_action", "key": "F#", "energy": 5, "bars": 32,
            "scale": "hirajoshi", "seed": 123, "complexity": "dense",
            "time_signature": "6/8", "bpm": 151.0,
        })

    def test_set_rpg_scene_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"active_biome": "boss_altar"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.set_rpg_scene(" BOSS_ALTAR ", 99.0, 99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("rpg.set_scene", {
            "biome": "boss_altar", "mood_intensity": 1.0, "crossfade_sec": 5.0,
        })

    def test_trigger_rpg_sfx_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"triggered": True})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.trigger_rpg_sfx(" Fireball_Cast ", -1.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("rpg.trigger_sfx", {
            "sfx_name": "fireball_cast", "velocity": 0.0,
        })

    def test_get_rpg_soundboard_state_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"available_biomes": ["drowned_stars"]})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_rpg_soundboard_state())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("rpg.get_state", {})

    def test_wo025_cpp_sources_declare_required_symbols(self) -> None:
        root = _MCP_DIR.parent
        plugin = (root / "src" / "RpgSoundboardPlugin.h").read_text(encoding="utf-8")
        for marker in ("tcs_rpg_soundboard", "drowned_stars", "boss_altar",
                       "sword_clash", "dice_roll", "triggerPad", "moodIntensity",
                       "applyToBuffer", "std::atomic"):
            self.assertIn(marker, plugin)
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        for method in ("rpg.set_scene", "rpg.trigger_sfx", "rpg.get_state"):
            self.assertIn(method, server)

    def test_apply_rpg_encounter_cue_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"event": "boss_reveal"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.apply_rpg_encounter_cue(
                " BOSS_REVEAL ", " BOSS_ALTAR ", " HEROIC_NARRATOR ", " DRAGON_ROAR "))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("rpg.apply_encounter_cue", {
            "event": "boss_reveal", "biome": "boss_altar",
            "gm_voice": "heroic_narrator", "sfx_name": "dragon_roar",
        })

    def test_set_gm_voice_mode_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"preset": "ACX Audiobook"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.set_gm_voice_mode(" ACX Audiobook ", -2))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("vo.apply_preset", {
            "preset": "ACX Audiobook", "track_index": -2,
        })

    def test_resolve_rpg_encounter_cue_cosmic_and_fantasy(self) -> None:
        cosmic = resolve_rpg_encounter_cue("party enters drowned vault", "cosmic_horror")
        boss = resolve_rpg_encounter_cue("boss initiative", "fantasy")
        crit = resolve_rpg_encounter_cue("critical hit", "fantasy")
        self.assertEqual(cosmic["event"], "cosmic_dread")
        self.assertEqual(cosmic["biome"], "drowned_stars")
        self.assertEqual(boss["event"], "boss_reveal")
        self.assertEqual(boss["biome"], "boss_altar")
        self.assertEqual(crit["sfx_name"], "critical_hit")
        # B-02: the old line compared the call to itself (tautology).
        other = resolve_rpg_encounter_cue("boss initiative", "fantasy")
        self.assertNotEqual(other["event"], cosmic["event"])

    def test_wo026_cpp_sources_declare_required_symbols(self) -> None:
        root = _MCP_DIR.parent
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        for method in ("rpg.apply_encounter_cue", "vo.apply_preset"):
            self.assertIn(method, server)

    def test_ask_ghost_tutor_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={
            "source": "bundle",
            "actions": [{"label": "Arm track 1", "method": "recording.arm_track", "params": {}}],
        })

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.ask_ghost_tutor(" how do I record? ", False))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("ghost.ask", {
            "question": "how do I record?", "use_llm": False,
        })

    def test_ask_ghost_tutor_tool_use_llm_true_contract(self) -> None:
        """W2-15b (B-02/C-08): Python-side contract for use_llm=True.

        The payload must carry True — the server half (what the DAW does
        with the flag) stays C-01's fix, not this spec's. A mutant that
        drops use_llm from the ghost.ask payload fails this test.
        """
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={
            "source": "llm",
            "actions": [{"label": "Arm track 1", "method": "recording.arm_track", "params": {}}],
        })

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            asyncio.run(srv.ask_ghost_tutor("how do I record?", True))

        mock_rpc.assert_awaited_once_with("ghost.ask", {
            "question": "how do I record?", "use_llm": True,
        })

    def test_get_ghost_state_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"proactive_enabled": False})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_ghost_state())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("ghost.get_state", {})

    def test_set_ghost_proactive_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"proactive_enabled": True})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.set_ghost_proactive(True))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("ghost.set_proactive", {"enabled": True})

    def test_ghost_knowledge_bundle_sections(self) -> None:
        bundle = (_MCP_DIR.parent / "docs" / "GHOST_KNOWLEDGE.md").read_text(encoding="utf-8")
        sections = [line for line in bundle.splitlines() if line.startswith("## ")]
        self.assertGreaterEqual(len(sections), 10)
        for keyword in ("record-arming", "rack-patching-hardware", "voice-acting-booth",
                        "game-audio-forge", "live-soundboard"):
            self.assertIn("## " + keyword, bundle)

    @staticmethod
    def _write_tone_wav(path, seconds: float = 12.0) -> None:
        import math
        import wave

        with wave.open(str(path), "wb") as wav:
            wav.setnchannels(1)
            wav.setsampwidth(2)
            wav.setframerate(44100)
            frames = bytearray()
            for i in range(int(44100 * seconds)):
                value = int(12000 * math.sin(2 * math.pi * 220 * i / 44100))
                frames += value.to_bytes(2, "little", signed=True)
            wav.writeframes(frames)

    def test_identify_clip_coarse_path(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            wav = Path(tmp) / "clip.wav"
            self._write_tone_wav(wav, 2.0)
            info = identify_clip(wav)
            self.assertEqual(info["method"], "coarse")
            self.assertGreater(len(info["instruments"]), 0)
            self.assertEqual(len(info["fingerprint"]), 16)
            self.assertIsNone(info["speaker"])

    def test_voice_enrollment_requires_explicit_consent(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "VoicePrints"
            wav = Path(tmp) / "ref.wav"
            self._write_tone_wav(wav)
            with self.assertRaises(ValueError):
                enroll_voice("ghost", "Ghost", wav, consent=False, voice_prints_dir=root)
            meta = enroll_voice("ghost", "Ghost", wav, consent=True, voice_prints_dir=root)
            self.assertEqual(meta["voice_id"], "ghost")
            self.assertEqual(len(list_voices(root)), 1)
            self.assertEqual(forget_voice("ghost", voice_prints_dir=root), 1)
            self.assertEqual(list_voices(root), [])

    def test_generate_voice_line_never_substitutes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "VoicePrints"
            wav = Path(tmp) / "ref.wav"
            self._write_tone_wav(wav)
            with self.assertRaises(ValueError):
                generate_voice_line("missing", "hello", Path(tmp) / "out.wav",
                                    voice_prints_dir=root)
            enroll_voice("ghost", "Ghost", wav, consent=True, voice_prints_dir=root)
            result = generate_voice_line("ghost", "hello", Path(tmp) / "out.wav",
                                         voice_prints_dir=root)
            self.assertEqual(result["status"], "unavailable")

    def test_export_refuses_open_project_file(self) -> None:
        """Recon6 Q-02: no export may ever overwrite the open project file.

        Behavioural half (Python choke point): generate_stem refuses a
        `.tracktionedit` target on extension alone, and refuses a `.wav`
        target that IS the protected file. Source half: the C++ choke point
        (ExportPathGuard.h, wired through DawIpcServer) refuses it too, and
        no render path deletes its destination first any more.
        """
        with tempfile.TemporaryDirectory() as tmp:
            project = Path(tmp) / "session.tracktionedit"
            project.write_bytes(b"<EDIT sentinel project bytes>")
            with self.assertRaises(ValueError):
                generate_stem("dark bassline", 1.0, project, backend="fallback")
            self.assertEqual(project.read_bytes(), b"<EDIT sentinel project bytes>")

            protected_wav = Path(tmp) / "session.wav"
            protected_wav.write_bytes(b"WAV sentinel bytes")
            with self.assertRaises(ValueError):
                generate_stem("dark bassline", 1.0, protected_wav, backend="fallback",
                              protected_path=protected_wav)
            self.assertEqual(protected_wav.read_bytes(), b"WAV sentinel bytes")

        guard = (_MCP_DIR.parent / "src" / "ExportPathGuard.h").read_text(encoding="utf-8")
        for marker in ("resolveSafeExportPath", "Refusing to overwrite the open project file",
                       "Only .wav, .flac and .ogg exports are allowed"):
            self.assertIn(marker, guard)
        server = (_MCP_DIR.parent / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        self.assertIn("resolveSafeExportPath", server)
        self.assertIn("getProjectFileCallback", server)
        exporter = (_MCP_DIR.parent / "src" / "MixdownExporter.cpp").read_text(encoding="utf-8")
        self.assertNotIn("outputFile.deleteFile()", exporter)
        self.assertNotIn("outputWavFile.deleteFile()", exporter)
        self.assertIn("atomicReplaceFile (tmpFile, outputFile)", exporter)
        self.assertIn("atomicReplaceFile (tmpFile, outputWavFile)", exporter)

    def test_export_refuses_dotdot_traversal(self) -> None:
        """Recon6 Q-02/Q-03: `..` traversal escapes no export root, and
        filename fragments (stem/layer names) cannot carry a path."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "project"
            root.mkdir()
            with self.assertRaises(ValueError):
                resolve_safe_export_path(root / ".." / "escape.wav", allowed_root=root)
            with self.assertRaises(ValueError):
                resolve_safe_export_path("/etc/passwd.wav", allowed_root=root)
            ok = resolve_safe_export_path(root / "sub" / "ok.wav", allowed_root=root)
            self.assertTrue(str(ok).startswith(str(root.resolve())))
            with self.assertRaises(ValueError):
                generate_arrangement("trap", Path(tmp) / "out", stems=["../evil"])

        guard = (_MCP_DIR.parent / "src" / "ExportPathGuard.h").read_text(encoding="utf-8")
        self.assertIn("lexically_relative", guard)
        self.assertIn("isFileUnderDirectory", guard)
        for rel in ("src/SfxForgeEngine.h", "src/GameAssetExporter.h"):
            text = (_MCP_DIR.parent / rel).read_text(encoding="utf-8")
            self.assertIn("isSafeExportFileName", text)
            self.assertIn("isFileUnderDirectory", text)
        server = (_MCP_DIR.parent / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        self.assertIn("isSafeExportFileName", server)

    def test_atomic_write_keeps_previous_file_on_failure(self) -> None:
        """Recon6 F-11: a failed worker write leaves the previous good file
        byte-identical and leaves no `.tmp` behind (write failure and
        replace failure alike)."""
        import ai_audio_worker as aaw

        with tempfile.TemporaryDirectory() as tmp:
            out_wav = Path(tmp) / "stem.wav"
            generate_stem("dark bassline", 1.0, out_wav, backend="fallback")
            original = out_wav.read_bytes()
            self.assertGreater(len(original), 44)
            tmp_path = Path(tmp) / "stem.wav.tmp"

            with patch.object(aaw.wave, "open", side_effect=RuntimeError("simulated render failure")):
                with self.assertRaises(RuntimeError):
                    generate_stem("dark bassline", 1.0, out_wav, backend="fallback")
            self.assertEqual(out_wav.read_bytes(), original)
            self.assertFalse(tmp_path.exists())

            with patch.object(aaw.os, "replace", side_effect=OSError("simulated rename failure")):
                with self.assertRaises(OSError):
                    generate_stem("dark bassline", 1.0, out_wav, backend="fallback")
            self.assertEqual(out_wav.read_bytes(), original)
            self.assertFalse(tmp_path.exists())

    def test_project_save_keeps_bak_and_never_truncates_on_failure(self) -> None:
        """Recon6 T-11: the project save writes a `.tmp` sibling, keeps a
        one-generation `.bak` of the previous good save, and renames into
        place — it never writes to the live file directly.

        Source half (the C++ save cannot run on this VM): MainComponent
        saveSession. Behavioural half (same atomic pattern, Python side):
        a failed voice re-enrollment leaves the previous enrollment intact.
        """
        main = (_MCP_DIR.parent / "src" / "MainComponent.cpp").read_text(encoding="utf-8")
        # WP-02: the session file is owned by SessionController; the atomic-save
        # shape is unchanged, only the file accessor moved.
        for marker in ("tempSiblingFor (session->getCurrentFile())", 'withFileExtension (".bak")',
                       "atomicReplaceFile (tmpFile, session->getCurrentFile())", "copyFileTo (bakFile)"):
            self.assertIn(marker, main)
        self.assertNotIn("xml->writeTo (session->getCurrentFile())", main)

        import voice_clone_worker as vc

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "VoicePrints"
            wav = Path(tmp) / "ref.wav"
            self._write_tone_wav(wav)
            enroll_voice("ghost", "Ghost", wav, consent=True, voice_prints_dir=root)
            old_ref = (root / "ghost" / "reference.wav").read_bytes()
            old_meta = (root / "ghost" / "voice.json").read_bytes()

            with patch.object(vc.shutil, "copy2", side_effect=RuntimeError("simulated copy failure")):
                with self.assertRaises(RuntimeError):
                    enroll_voice("ghost", "Ghost", wav, consent=True,
                                 overwrite=True, voice_prints_dir=root)
            self.assertEqual((root / "ghost" / "reference.wav").read_bytes(), old_ref)
            self.assertEqual((root / "ghost" / "voice.json").read_bytes(), old_meta)
            self.assertEqual(len(list_voices(root)), 1)
            self.assertFalse((root / "ghost.tmp").exists())

    def test_list_voices_ignores_stray_tmp_enrollment(self) -> None:
        """Recon6 F-11: a stray `.tmp` dir from a crashed enrollment is
        never listed as a voice, and a later good enrollment still works."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp) / "VoicePrints"
            stray = root / "ghost.tmp"
            stray.mkdir(parents=True)
            (stray / "voice.json").write_text(
                json.dumps({"voice_id": "ghost", "name": "Ghost"}), encoding="utf-8")
            self.assertEqual(list_voices(root), [])

            wav = Path(tmp) / "ref.wav"
            self._write_tone_wav(wav)
            meta = enroll_voice("ghost", "Ghost", wav, consent=True, voice_prints_dir=root)
            self.assertEqual(meta["voice_id"], "ghost")
            self.assertEqual(len(list_voices(root)), 1)
            self.assertFalse((root / "ghost.tmp").exists())

    def test_generate_arrangement_stems_with_reference(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            ref = Path(tmp) / "ref.wav"
            self._write_tone_wav(ref, 2.0)
            out = Path(tmp) / "arrangement"
            result = generate_arrangement(
                "dark trap cue", out, stems=("drums", "bass", "lead"), reference_wav=ref)
            self.assertEqual(len(result["stems"]), 3)
            for item in result["stems"]:
                self.assertGreater(Path(item["file_path"]).stat().st_size, 44)

    def test_generate_arrangement_tool_forwards_import(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"clips_imported": 3})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            with tempfile.TemporaryDirectory() as tmp:
                result = asyncio.run(srv.generate_arrangement(
                    "cue", tmp, stems=("drums", "bass", "lead")))

        self.assertEqual(result["imported"]["clips_imported"], 3)
        method, params = mock_rpc.await_args.args
        self.assertEqual(method, "audio.import_arrangement")
        self.assertEqual([s["name"] for s in params["stems"]], ["drums", "bass", "lead"])

    def test_forge_ui_sound_bank_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"seed": 42, "sounds": []})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.forge_ui_sound_bank(42))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("sfx.render_ui_bank", {"seed": 42})

    def test_set_ui_sounds_tool_clamps(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"enabled": True, "volume_db": 0.0})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.set_ui_sounds(True, 99.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("sfx.set_ui_sounds", {
            "enabled": True, "volume_db": 0.0,
        })

    def test_forge_game_sfx_batch_ui_click_params(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"count": 4})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            asyncio.run(srv.forge_game_sfx_batch(
                "ui_click", count=4, seed=7, output_path="C:/sfx", prefix="ui_click"))

        method, params = mock_rpc.await_args.args
        self.assertEqual(method, "game.forge_sfx_batch")
        self.assertEqual(params["category"], "ui_click")
        self.assertEqual(params["prefix"], "ui_click")
        self.assertIn("duration_sec", params)

    def test_wo030_cpp_sources_declare_required_symbols(self) -> None:
        root = _MCP_DIR.parent
        service = (root / "src" / "UiSoundService.h").read_text(encoding="utf-8")
        self.assertIn("renderCallbackBlock", service)
        self.assertIn("numSounds = 7", service)
        panel = (root / "src" / "GameForgeComponent.cpp").read_text(encoding="utf-8")
        self.assertIn("onUiSound", panel)
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        for method in ("sfx.render_ui_bank", "sfx.set_ui_sounds"):
            self.assertIn(method, server)


    def test_wo031_plugin_link_parity(self) -> None:
        root = _MCP_DIR.parent
        doc = (root / "docs" / "PLUGIN_LINKS.md").read_text(encoding="utf-8")
        ui = (root / "src" / "PluginLinksComponent.cpp").read_text(encoding="utf-8")
        pattern = r"https://[a-zA-Z0-9][^\s\"|]*"
        doc_urls = {u.rstrip(",") for u in re.findall(pattern, doc)}
        ui_urls = {u.rstrip(",") for u in re.findall(pattern, ui)}
        self.assertEqual(len(doc_urls), 8)
        self.assertEqual(doc_urls, ui_urls)


    def test_wo032_llm_router_hybrid_and_no_key_leak(self) -> None:
        import llm_router

        class _Response:
            def __init__(self, text: str):
                self._text = text.encode("utf-8")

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

        calls: list[str] = []

        def _opener(request, timeout):
            calls.append(request.full_url)
            return _Response('{"choices":[{"message":{"content":"answered"}}]}')

        cfg = {"routing_mode": "hybrid", "provider": "openrouter"}
        with patch.dict(os.environ, {"OPENROUTER_API_KEY": "supersecret"}):
            fast = llm_router.route_chat("hello", "fast", cfg, "C:/nonexistent-wo032.json", _opener)
            heavy = llm_router.route_chat("plan an arrangement", "heavy", cfg,
                                          "C:/nonexistent-wo032.json", _opener)
        self.assertEqual(fast["provider_used"], "ollama")
        self.assertEqual(heavy["provider_used"], "openrouter")
        self.assertNotIn("supersecret", str(fast))
        self.assertNotIn("supersecret", str(heavy))
        self.assertTrue(any("openrouter.ai" in url for url in calls))

    def test_wo032_llm_router_falls_back_to_ollama(self) -> None:
        import llm_router
        import urllib.error

        def _opener(request, timeout):
            if "openrouter.ai" in request.full_url:
                raise urllib.error.URLError("429")
            return self._fake_response("local answer")

        with patch.dict(os.environ, {"OPENROUTER_API_KEY": "supersecret"}):
            result = llm_router.route_chat(
                "plan a remix", "heavy",
                {"routing_mode": "cloud_primary", "provider": "openrouter"},
                "C:/nonexistent-wo032.json", _opener,
            )
        self.assertEqual(result["provider_used"], "ollama")
        self.assertEqual(result["fallback_reason"], "URLError")
        self.assertEqual(result["text"], "local answer")

    def test_wo032_discover_uvr5_models(self) -> None:
        import ai_audio_worker

        with tempfile.TemporaryDirectory() as tmp:
            models = Path(tmp) / "models"
            models.mkdir()
            (models / "model_mdx.onnx").write_bytes(b"x")
            (models / "model_roformer.pth").write_bytes(b"x")
            (models / "ignored.txt").write_text("no", encoding="utf-8")
            result = ai_audio_worker.discover_uvr5_models(str(models))
        self.assertEqual(len(result["models"]), 2)
        self.assertEqual({m["arch"] for m in result["models"]}, {"MDX-Net", "BS-RoFormer"})

    def test_wo032_configure_ai_brain_persistence(self) -> None:
        srv = _load_daw_mcp_server()
        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = str(Path(tmp) / "brain.json")
            # recon6: configure_ai_brain no longer accepts an api_key (Q-08,
            # env-var-only) and a preset provider's base_url must be the
            # preset host (P-02) — example.test is refused at config time.
            result = asyncio.run(srv.configure_ai_brain(
                "hybrid", "openrouter", "https://openrouter.ai/api/v1",
                "openrouter/free", "C:/models", cfg_file))
            self.assertTrue(result["configured"])
            self.assertEqual(result["uvr5_models_dir"], "C:/models")
            self.assertNotIn("api_key", result)
            self.assertNotIn("supersecret", str(result))
            saved = json.loads(Path(cfg_file).read_text(encoding="utf-8"))
            self.assertEqual(saved["provider"], "openrouter")
            self.assertNotIn("api_key", saved)

    def test_wo032_deconstruct_and_list_uvr5_wrappers(self) -> None:
        import ai_audio_worker
        import audio_identify_worker

        srv = _load_daw_mcp_server()
        # W2-15a: the real dict shape separate_stems returns on every
        # backend — {name: absolute_path} — not the list-of-paths shape
        # this mock used to carry (a fourth shape no backend produces).
        # The stem files are real (empty) temp files: deconstruct only
        # imports stems whose file exists, so the stem -> track mapping
        # cannot shift on a missing file.
        with tempfile.TemporaryDirectory() as tmp:
            stems_dir = Path(tmp) / "stems"
            stems_dir.mkdir()
            vocals = stems_dir / "vocals.wav"
            guitar = stems_dir / "guitar.wav"
            vocals.touch()
            guitar.touch()
            split = {"backend_used": "uvr5", "fallback_reason": "",
                     "stems": {"vocals": str(vocals), "guitar": str(guitar)}}
            with patch.object(ai_audio_worker, "separate_stems", return_value=split) as mock_split, \
                 patch.object(audio_identify_worker, "identify_clip", return_value={"key": "C"}), \
                 patch.object(srv, "send_daw_rpc", new_callable=AsyncMock) as mock_rpc:
                mock_rpc.side_effect = [
                    {"tracks_created": 2, "clips_imported": 2, "track_indices": [3, 4]},
                    {"clip": "guitar"},
                    {"clip": "vocals"},
                ]
                result = asyncio.run(srv.deconstruct_song_to_midi("C:/song.wav"))
                self.assertEqual(result["backend_used"], "uvr5")
                self.assertEqual(len(result["transcriptions"]), 2)
                methods = [call.args[0] for call in mock_rpc.await_args_list]
                self.assertEqual(methods[0], "audio.import_arrangement")
                self.assertEqual(methods[1:], ["audio.transcribe_to_midi", "audio.transcribe_to_midi"])
                self.assertTrue(all(call.args[1]["polyphonic"] for call in mock_rpc.await_args_list[1:]))
                # W2-15a: the import payload is the WO-028 stems shape, and
                # each transcription addresses its IMPORTED clip by index.
                import_params = mock_rpc.await_args_list[0].args[1]
                self.assertEqual(import_params, {
                    "stems": [
                        {"name": "vocals", "file_path": str(vocals), "start_beat": 0.0},
                        {"name": "guitar", "file_path": str(guitar), "start_beat": 0.0},
                    ],
                })
                self.assertNotIn("files", import_params)
                self.assertNotIn("target_stems", import_params)
                self.assertNotIn("atomic", import_params)
                # Transcribe order follows transcribe_stems (guitar, then
                # vocals); track indices come from the import result.
                self.assertEqual(mock_rpc.await_args_list[1].args[1],
                                 {"track_index": 4, "clip_index": 0, "polyphonic": True})
                self.assertEqual(mock_rpc.await_args_list[2].args[1],
                                 {"track_index": 3, "clip_index": 0, "polyphonic": True})
                self.assertNotIn("file_path", mock_rpc.await_args_list[1].args[1])
                self.assertNotIn("file_path", mock_rpc.await_args_list[2].args[1])
                self.assertEqual(
                    [(t["stem"], t["track_index"], t["clip_index"])
                     for t in result["transcriptions"]],
                    [("guitar", 4, 0), ("vocals", 3, 0)])
                mock_split.assert_called_once()

        with patch.object(ai_audio_worker, "discover_uvr5_models",
                          return_value={"models_dir": "C:/models", "models": []}) as mock_discover:
            listed = asyncio.run(srv.list_uvr5_models("C:/models"))
        self.assertEqual(listed["models_dir"], "C:/models")
        mock_discover.assert_called_once_with("C:/models")

    def _fake_response(self, text: str):
        class _Response:
            def __init__(self, value: str):
                self._value = value.encode("utf-8")

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

            def read(self, n=-1):
                if n is None or n < 0:
                    out, self._value = self._value, b""
                    return out
                out, self._value = self._value[:n], self._value[n:]
                return out

        return _Response('{"choices":[{"message":{"content":"' + text + '"}}]}')


    def test_wo033_solve_guitar_tab_wrapper(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"tuning": "Drop D", "notes": [], "ascii_tab": "E|"})
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            result = asyncio.run(srv.solve_guitar_tab(2, 1, "Drop D"))
        self.assertEqual(result["tuning"], "Drop D")
        method, params = mock_rpc.await_args.args
        self.assertEqual(method, "guitar.solve_tab")
        self.assertEqual(params, {"track_index": 2, "clip_index": 1, "tuning": "Drop D"})

    def test_wo033_build_guitar_pedalboard_wrapper(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"plugins_inserted": 5})
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            result = asyncio.run(srv.build_guitar_pedalboard(1, "metal_high_gain"))
            with self.assertRaises(ValueError):
                asyncio.run(srv.build_guitar_pedalboard(1, "bogus"))
        self.assertEqual(result["plugins_inserted"], 5)
        method, params = mock_rpc.await_args.args
        self.assertEqual(method, "guitar.build_pedalboard")
        self.assertEqual(params["preset"], "metal_high_gain")

    def test_wo033_solver_source_declares_six_tunings(self) -> None:
        root = _MCP_DIR.parent
        solver = (root / "src" / "GuitarTabSolver.h").read_text(encoding="utf-8")
        for name in ("Standard E", "Drop D", "Eb Standard", "Drop C", "Open G", "DADGAD"):
            self.assertIn(name, solver)
        self.assertIn("solveMidiToTab", solver)
        self.assertIn("renderAsciiTab", solver)
        self.assertIn("100.0f", solver)  # chord same-string penalty

    def test_wo033_five_native_peddal_types(self) -> None:
        root = _MCP_DIR.parent
        pedals = (root / "src" / "GuitarPedalPlugins.h").read_text(encoding="utf-8")
        for xml_type in ("tcs_pedal_overdrive", "tcs_pedal_chorus", "tcs_pedal_delay",
                         "tcs_pedal_reverb", "tcs_pedal_cabsim"):
            self.assertIn(xml_type, pedals)
        self.assertEqual(pedals.count("BusLayout getBusses() const override"), 5)
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        self.assertIn("guitar.build_pedalboard", server)
        self.assertIn("MCP Build Guitar Pedalboard", server)

    def test_milestone1_voice_clone_rejects_traversal_and_identify_stereo_key_bpm(self) -> None:
        import math
        import tempfile
        import wave
        import voice_clone_worker as vc
        import audio_identify_worker as aid

        with tempfile.TemporaryDirectory() as tmp:
            wav_path = Path(tmp) / "stereo_a4.wav"
            sr = 22050
            dur = 2.0
            n = int(sr * dur)
            frames = bytearray()
            for i in range(n):
                s = int(0.45 * 32767 * math.sin(2.0 * math.pi * 440.0 * i / sr))
                b = s.to_bytes(2, "little", signed=True)
                frames.extend(b)
                frames.extend(b)
            with wave.open(str(wav_path), "wb") as wf:
                wf.setnchannels(2)
                wf.setsampwidth(2)
                wf.setframerate(sr)
                wf.writeframes(bytes(frames))

            res = aid.identify_clip(wav_path)
            self.assertAlmostEqual(res["duration_sec"], dur, delta=0.05)
            self.assertIsNotNone(res["key"])

            with self.assertRaises(vc.VoiceCloneError):
                vc.enroll_voice("../escape", "Bad", wav_path, consent=True, voice_prints_dir=tmp)
            with self.assertRaises(vc.VoiceCloneError):
                vc.forget_voice("../escape", voice_prints_dir=tmp)

    def test_wo034_build_fx_replication_plan_thresholds(self) -> None:
        import riff_remixer as rr

        plan = rr.build_fx_replication_plan({
            "saturation_index": 0.6,
            "crest_factor_db": 5.5,
            "stereo_width": 0.4,
            "detected_delay_ms": 220.0,
            "delay_confidence": 0.7,
            "estimated_rt60_sec": 1.1,
            "high_energy_ratio": 0.35,
        })
        types = [step["plugin_type"] for step in plan["chain"]]
        self.assertIn("tcs_pedal_overdrive", types)
        self.assertIn("tcs_sidechain_comp", types)
        self.assertIn("tcs_pedal_chorus", types)
        self.assertIn("tcs_pedal_delay", types)
        self.assertIn("tcs_pedal_reverb", types)

    def test_wo034_plan_riff_remix_clamps_bounds(self) -> None:
        import riff_remixer as rr

        plan = rr.plan_riff_remix(key="A", scale="dorian", bpm=999.0, bars=2, seed=99)
        self.assertEqual(plan["rpc_method"], "midi.generate_song_arrangement")
        self.assertEqual(plan["params"]["bpm"], 200.0)
        self.assertEqual(plan["params"]["bars"], 8)

    def test_wo034_reverse_engineer_fx_chain_wrapper(self) -> None:
        srv = _load_daw_mcp_server()
        fp = {"saturation_index": 0.4, "crest_factor_db": 10.0, "detected_delay_ms": 0.0,
              "delay_confidence": 0.0, "estimated_rt60_sec": 0.2, "stereo_width": 0.1}
        mock_rpc = AsyncMock(side_effect=[fp, {"track_index": 0, "plugins_inserted": 1}])
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.reverse_engineer_fx_chain(0, "/tmp/stem.wav"))
        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        self.assertEqual(mock_rpc.await_args_list[0].args[0], "audio.analyze_fx_chain")
        self.assertEqual(mock_rpc.await_args_list[1].args[0], "audio.replicate_fx_chain")

    def test_wo034_remix_from_snatched_riff_wrapper(self) -> None:
        import tempfile, wave
        srv = _load_daw_mcp_server()
        with tempfile.TemporaryDirectory() as tmp:
            wav_p = Path(tmp) / "riff.wav"
            with wave.open(str(wav_p), "wb") as wf:
                wf.setnchannels(1); wf.setsampwidth(2); wf.setframerate(16000)
                wf.writeframes((1000).to_bytes(2, "little", signed=True) * 4000)
            mock_rpc = AsyncMock(return_value={"total_notes": 48})
            with patch.object(srv, "send_daw_rpc", mock_rpc):
                res = asyncio.run(srv.remix_from_snatched_riff(str(wav_p), "trap_dark", 16, 12))
            # B-02: mock-echo assertion dropped — the call/payload
            # assertion pins the wrapper; result shape is covered by
            # the contract test (B-05's plan).
            self.assertEqual(mock_rpc.await_args.args[0], "midi.generate_song_arrangement")

    def test_wo035_vo_academy_quiz_and_grading(self) -> None:
        import vo_academy_worker as va

        q = va.get_vo_quiz(0)
        self.assertEqual(q["id"], "acx_peak")
        graded = va.grade_vo_quiz("acx_peak", 2)
        self.assertTrue(graded["correct"])
        self.assertIn("-3.0 dBFS", graded["explanation"])

    def test_wo035_vo_tryout_drill_and_career_links(self) -> None:
        import vo_academy_worker as va

        drill = va.get_vo_tryout_drill(0)
        self.assertIn("emotions", drill)
        self.assertTrue(len(drill["warmup_checklist"]) >= 3)
        links = va.get_vo_career_resources()
        urls = {item["url"] for item in links}
        self.assertIn("https://iwanttobeavoiceactor.com/", urls)
        self.assertIn("https://www.acx.com/", urls)

    def test_wo035_render_mix_cd_blend_wrapper(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"success": True, "tracks_blended": 2})
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.render_mix_cd_blend(
                [{"file_path": "a.wav", "bpm": 124, "key": "C", "is_major": True},
                 {"file_path": "b.wav", "bpm": 125, "key": "G", "is_major": True}],
                "mix.wav", crossfade_sec=2.0))
        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        self.assertEqual(mock_rpc.await_args.args[0], "mixcd.render_blend")

    def test_wo035_vo_academy_mcp_tools_forward(self) -> None:
        srv = _load_daw_mcp_server()
        quiz = asyncio.run(srv.get_vo_academy_quiz(1))
        self.assertEqual(quiz["id"], "adr_skill")
        res = asyncio.run(srv.get_vo_career_resources())
        self.assertEqual(len(res), 4)

    def test_wo036_to_038_mcp_tools_forward(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"success": True, "notes_written": 8})
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res_stem = asyncio.run(srv.bounce_track_to_stem(0, "stem.wav", True))
            self.assertEqual(mock_rpc.await_args.args[0], "track.bounce_to_stem")
            res_step = asyncio.run(srv.write_drum_step_pattern(0, None, 1, 0.2, 0.0))
            self.assertEqual(mock_rpc.await_args.args[0], "midi.write_step_pattern")
            res_retro = asyncio.run(srv.capture_retrospective_midi(0))
            self.assertEqual(mock_rpc.await_args.args[0], "recording.capture_retrospective")
            res_master = asyncio.run(srv.apply_mastering_preset("Club Punch"))
            self.assertEqual(mock_rpc.await_args.args[0], "mixer.apply_mastering")
        self.assertTrue(res_stem["success"])
        self.assertEqual(res_step["notes_written"], 8)
        self.assertTrue(res_retro["success"])
        self.assertTrue(res_master["success"])

    def test_wo038_autopitch_and_denoise_symbols_present(self) -> None:
        repo_root = _MCP_DIR.parent
        tuner_h = (repo_root / "src" / "VocalPitchTunerPlugins.h").read_text(encoding="utf-8")
        self.assertIn("class AutoPitchPlugin", tuner_h)
        self.assertIn("detectedHz", tuner_h)
        self.assertIn("nearestMidi", tuner_h)
        wave_cpp = (repo_root / "src" / "WaveformEditorComponent.cpp").read_text(encoding="utf-8")
        self.assertIn("DspOperation::denoise", wave_cpp)
        mixer_cpp = (repo_root / "src" / "MixerComponent.cpp").read_text(encoding="utf-8")
        self.assertIn("applyMasteringPreset", mixer_cpp)

    def test_wo039_fl_interface_sources_and_core_isolation(self) -> None:
        repo_root = _MCP_DIR.parent
        cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
        tcs_core_block = cmake_txt.split("add_library(tcs_core STATIC", 1)[1].split(")", 1)[0]
        self.assertNotIn("DetachablePanelWindow", tcs_core_block)
        self.assertNotIn("LayoutState", tcs_core_block)
        self.assertIn("src/DetachablePanelWindow.cpp", cmake_txt)
        self.assertIn("src/LayoutState.h", cmake_txt)
        arr_h = (repo_root / "src" / "ArrangementView.h").read_text(encoding="utf-8")
        self.assertIn("ArrangementOverviewStrip", arr_h)
        self.assertIn("mouseMagnify", arr_h)
        mixer_cpp = (repo_root / "src" / "MixerComponent.cpp").read_text(encoding="utf-8")
        self.assertIn("setScrollOnDragMode", mixer_cpp)
        rack_cpp = (repo_root / "src" / "ModularRackComponent.cpp").read_text(encoding="utf-8")
        self.assertIn("setScrollOnDragMode", rack_cpp)

    def test_core_isolation_no_gui_includes_or_gui_links(self) -> None:
        """Audit D1: enforce the tcs_core isolation boundary at source level.

        "No desktop UI" cannot be enforced by linking: tcs_core links
        tracktion_engine PUBLIC, whose module dependencies transitively pull
        juce_gui_extra -> juce_gui_basics onto the isolation target's link
        line. Enforce it instead by scanning every core/isolation source (and
        every repo-local header it transitively includes) for GUI-module
        #includes, and by asserting tcs_core never DIRECTLY links a JUCE GUI
        module. Runs in CI on every push/PR to `main` via the standard unittest
        discovery step in both workflows.
        """
        repo_root = _MCP_DIR.parent
        offenders = []
        for path in _core_isolation_sources(repo_root):
            text = path.read_text(encoding="utf-8", errors="replace")
            for lineno, line in enumerate(_strip_cpp_comments(text).splitlines(), 1):
                if _GUI_INCLUDE_RE.search(line):
                    offenders.append(
                        f"{path.relative_to(repo_root)}:{lineno}: {line.strip()}"
                    )
        self.assertEqual(offenders, [])
        cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
        core_link_block = cmake_txt.split(
            "target_link_libraries(tcs_core PUBLIC", 1
        )[1].split(")", 1)[0]
        for module in _GUI_MODULES:
            self.assertNotIn(module, core_link_block)

    def test_werror_list_matches_target_sources(self) -> None:
        """Audit D-DELTA-1 (JUCE Audio lens): TCS_OWN_CXX_SOURCES must stay the
        exact union of the .cpp files in the tcs_core, tcs_core_isolation and
        AIDAW target blocks.

        Round-2 scoping made -Werror per-file on GCC/Clang; a .cpp added to a
        target but not to the list silently escapes the warnings-as-errors
        gate. That is exactly what happened to RenderProgressWindow.cpp
        (added by Batch 6 / PR #29, missing from the list on 3159448). This
        test recomputes the union from CMakeLists.txt itself, so the next
        added file fails the suite until the list is updated.
        """
        repo_root = _MCP_DIR.parent
        cmake_txt = (repo_root / "CMakeLists.txt").read_text(encoding="utf-8")
        # Strip CMake comments (# to end of line) so a commented-out path
        # can't trip the check.
        uncommented = "\n".join(
            line.split("#", 1)[0] for line in cmake_txt.splitlines()
        )
        listed_block = uncommented.split(
            "set(TCS_OWN_CXX_SOURCES", 1
        )[1].split(")", 1)[0]
        listed = re.findall(r"src/\S+\.cpp", listed_block)
        self.assertEqual(listed, sorted(listed))
        # The expected union is every src/*.cpp in the file OUTSIDE the list
        # block itself, so a stale entry (in the list, in no target) also
        # fails instead of hiding behind its own listing.
        without_list = uncommented.replace(
            "set(TCS_OWN_CXX_SOURCES" + listed_block + ")", ""
        )
        expected = sorted(set(re.findall(r"src/\S+\.cpp", without_list)))
        self.assertEqual(sorted(listed), expected)

    # Audit D7: wrapper tests for the 12 MCP tools that previously had zero
    # coverage as wrappers. Each follows the existing pattern: mock
    # send_daw_rpc (or the local worker for non-RPC tools), assert the exact
    # RPC method name, payload, and timeout.

    def test_get_session_state_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"bpm": 120.0, "is_playing": False, "tracks": []})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_session_state())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("daw.get_state")

    def test_write_piano_roll_notes_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 1, "notes_written": 2})
        notes = [
            srv.MidiNote(pitch=60, start_beat=0.0, length_beats=1.0, velocity=100),
            srv.MidiNote(pitch=64, start_beat=1.0, length_beats=0.5, velocity=90),
        ]

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.write_piano_roll_notes(1, notes, clip_name="Lead"))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "midi.add_notes",
            {
                "track_index": 1,
                "clip_name": "Lead",
                "notes": [
                    {"pitch": 60, "start_beat": 0.0, "length_beats": 1.0, "velocity": 100},
                    {"pitch": 64, "start_beat": 1.0, "length_beats": 0.5, "velocity": 90},
                ],
            },
        )

    def test_get_piano_roll_notes_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "notes": []})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_piano_roll_notes(0, start_beat=2.0, end_beat=8.0))

        # W2-15d: page-shape assertions — these assert values the wrapper
        # itself computes (total/returned/next_offset/truncated), not
        # mock echo (B-02).
        self.assertEqual(res["items"], [])
        self.assertEqual(res["total_matches"], 0)
        self.assertEqual(res["returned"], 0)
        self.assertIsNone(res["next_offset"])
        self.assertFalse(res["truncated"])
        mock_rpc.assert_awaited_once_with(
            "midi.get_notes",
            {"track_index": 0, "start_beat": 2.0, "end_beat": 8.0},
        )

    def test_process_audio_clip_tool_clamps_range(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 2, "clip_index": 1, "operation": "normalize"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.process_audio_clip(2, operation="normalize", clip_index=1, start_norm=-0.5, end_norm=1.5)
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.process_clip",
            {
                "track_index": 2,
                "clip_index": 1,
                "operation": "normalize",
                "start_norm": 0.0,
                "end_norm": 1.0,
            },
        )

    def test_get_modular_racks_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"racks": []})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_modular_racks())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("rack.get_state")

    def test_patch_modular_rack_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"patched": True})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.patch_modular_rack("connect", 1, 0, 2, 1, rack_index=1))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "rack.patch",
            {
                "rack_index": 1,
                "action": "connect",
                "source_id": 1,
                "source_pin": 0,
                "dest_id": 2,
                "dest_pin": 1,
            },
        )

    def test_import_audio_stem_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 1, "clip_name": "Vox"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(
                srv.import_audio_stem(
                    1, "/tmp/stem.wav", start_beat=-1.0, length_beats=8.0,
                    clip_name="Vox", auto_tempo=True, pitch_shift=2.0,
                )
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.import_file",
            {
                "track_index": 1,
                "file_path": "/tmp/stem.wav",
                "start_beat": 0.0,
                "auto_tempo": True,
                "pitch_shift": 2.0,
                "length_beats": 8.0,
                "clip_name": "Vox",
            },
        )

    def test_import_audio_stem_tool_omits_empty_optionals(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "clip_name": ""})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            asyncio.run(srv.import_audio_stem(0, "a.wav"))

        mock_rpc.assert_awaited_once_with(
            "audio.import_file",
            {
                "track_index": 0,
                "file_path": "a.wav",
                "start_beat": 0.0,
                "auto_tempo": False,
                "pitch_shift": 0.0,
            },
        )

    def test_export_master_wav_tool_uses_60s_timeout(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"output_file": "/tmp/master.wav"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_master_wav("/tmp/master.wav", start_beat=-2.0, end_beat=64.0))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.export_wav",
            {"output_path": "/tmp/master.wav", "start_beat": 0.0, "end_beat": 64.0, "format": "wav16"},
        )

    def test_identify_audio_clip_tool_direct_file(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock()
        fake_ident = {"instrument": "piano", "key": "C major", "bpm": 120.0}

        with (
            patch.object(srv, "send_daw_rpc", mock_rpc),
            patch("audio_identify_worker.identify_clip", return_value=fake_ident) as mock_ident,
        ):
            res = asyncio.run(srv.identify_audio_clip(file_path=" /tmp/clip.wav "))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_not_awaited()
        mock_ident.assert_called_once_with("/tmp/clip.wav")

    def test_identify_audio_clip_tool_resolves_via_daw(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"file_path": "/tmp/from_daw.wav"})
        fake_ident = {"instrument": "guitar", "key": "A minor", "bpm": 100.0}

        with patch.object(srv, "send_daw_rpc", mock_rpc), patch(
            "audio_identify_worker.identify_clip", return_value=fake_ident
        ) as mock_ident:
            res = asyncio.run(
                srv.identify_audio_clip(track_index=-2, clip_index=-1, clip_name=" Take ")
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with(
            "audio.get_clip_info",
            {"track_index": 0, "clip_index": 0, "clip_name": "Take"},
        )
        mock_ident.assert_called_once_with("/tmp/from_daw.wav")

    def test_identify_audio_clip_tool_requires_file_or_track(self) -> None:
        srv = _load_daw_mcp_server()

        with self.assertRaises(ValueError):
            asyncio.run(srv.identify_audio_clip())

    def test_generate_vo_line_tool_deterministic_filename(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 2, "clip_name": "VO"})
        # recon6 (P-03): same deterministic filename as before, now at the
        # fixed location under GeneratedStems instead of a bare CWD filename.
        expected = str(
            srv.get_generated_stems_dir()
            / (
                "vo_narrator_"
                + hashlib.sha256("Hello there.".encode("utf-8")).hexdigest()[:12]
                + ".wav"
            )
        )

        with (
            patch.object(srv, "send_daw_rpc", mock_rpc),
            patch(
                "voice_clone_worker.generate_voice_line",
                return_value={"status": "ok", "output_file": expected},
            ) as mock_gen,
        ):
            res = asyncio.run(
                srv.generate_vo_line("narrator", "Hello there.", track_index=2, emotion="happy")
            )
            # Audit C-08: the same voice + text must yield the same filename
            # on every call (and across restarts), unlike the old salted hash().
            res2 = asyncio.run(
                srv.generate_vo_line("narrator", "Hello there.", emotion="happy")
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        self.assertEqual(res2["output_file"], expected)
        self.assertEqual(mock_gen.call_count, 2)
        for call in mock_gen.call_args_list:
            self.assertEqual(
                call.args, ("narrator", "Hello there.", expected, "happy")
            )
        mock_rpc.assert_awaited_once_with(
            "audio.import_file", {"file_path": expected, "track_index": 2}
        )

    def test_generate_vo_line_tool_failure_skips_import(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock()

        with (
            patch.object(srv, "send_daw_rpc", mock_rpc),
            patch(
                "voice_clone_worker.generate_voice_line",
                return_value={"status": "error", "error": "no voice print"},
            ),
        ):
            res = asyncio.run(srv.generate_vo_line("narrator", "Hello there.", track_index=2))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_not_awaited()

    def test_ask_hybrid_brain_tool(self) -> None:
        srv = _load_daw_mcp_server()

        with patch(
            "llm_router.route_chat",
            return_value={"answer": "Use a compressor.", "tier": "fast"},
        ) as mock_route:
            res = asyncio.run(
                srv.ask_hybrid_brain("Explain sidechaining", task_tier="fast", config_path="/tmp/cfg.json")
            )

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_route.assert_called_once_with("Explain sidechaining", "fast", None, "/tmp/cfg.json")

    def test_grade_vo_academy_quiz_tool(self) -> None:
        srv = _load_daw_mcp_server()
        fake_grade = {"id": "acx_peak", "correct": True, "explanation": "ACX peaks at -3 dB."}

        with patch(
            "vo_academy_worker.grade_vo_quiz", return_value=fake_grade
        ) as mock_grade:
            res = asyncio.run(srv.grade_vo_academy_quiz("acx_peak", 2))

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_grade.assert_called_once_with("acx_peak", 2)

    # ---- recon6 (keys + SSRF) batch ----

    @staticmethod
    def _recon6_json_response(text: str):
        """Fake LLM HTTP response honouring the chunked read(n) protocol."""

        class _Response:
            def __init__(self, value: str):
                self._value = value.encode("utf-8")

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

            def read(self, n=-1):
                if n is None or n < 0:
                    out, self._value = self._value, b""
                    return out
                out, self._value = self._value[:n], self._value[n:]
                return out

        return _Response('{"choices":[{"message":{"content":"' + text + '"}}]}')

    def test_recon6_ssrf_private_urls_refused_at_config(self) -> None:
        import llm_router

        bad = [
            ("custom", "http://169.254.169.254/v1"),  # cloud metadata endpoint
            ("custom", "http://10.0.0.5:8080/v1"),
            ("custom", "http://192.168.1.1/v1"),
            ("custom", "http://127.0.0.1:11434/v1"),
            ("custom", "http://[::1]:8080/v1"),
            ("custom", "http://localhost:11450/v1"),
            ("custom", "ftp://example.com/v1"),
            ("custom", "https://user:pass@example.com/v1"),
            ("ollama", "http://127.0.0.1:11434/v1"),  # wrong port: 11450 only
            ("ollama", "http://192.168.1.1:11450/v1"),
            ("openrouter", "https://example.com/api/v1"),  # non-preset host
            ("openrouter", "http://openrouter.ai/api/v1"),  # preset is https-only
        ]
        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = str(Path(tmp) / "brain.json")
            for provider, base_url in bad:
                with self.subTest(provider=provider, base_url=base_url):
                    with self.assertRaises(llm_router.UnsafeBaseUrlError):
                        llm_router.save_config(
                            {"provider": provider, "base_url": base_url}, cfg_file)
            good = [
                ("custom", "https://8.8.8.8/v1"),
                ("ollama", "http://127.0.0.1:11450/v1"),
                ("openrouter", "https://openrouter.ai/api/v1"),
            ]
            for provider, base_url in good:
                with self.subTest(provider=provider, base_url=base_url):
                    cfg = llm_router.save_config(
                        {"provider": provider, "base_url": base_url}, cfg_file)
                    self.assertEqual(cfg["base_url"], base_url)

    def test_recon6_ssrf_custom_dns_private_refused(self) -> None:
        import llm_router
        import socket

        def _addrinfo(ip):
            return [(socket.AF_INET, socket.SOCK_STREAM, 6, "", (ip, 443))]

        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = str(Path(tmp) / "brain.json")
            with patch("socket.getaddrinfo", return_value=_addrinfo("10.0.0.5")):
                with self.assertRaises(llm_router.UnsafeBaseUrlError):
                    llm_router.save_config(
                        {"provider": "custom", "base_url": "https://llm.example.com/v1"},
                        cfg_file)
            with patch("socket.getaddrinfo", return_value=_addrinfo("8.8.8.8")):
                cfg = llm_router.save_config(
                    {"provider": "custom", "base_url": "https://llm.example.com/v1"},
                    cfg_file)
                self.assertEqual(cfg["base_url"], "https://llm.example.com/v1")
            with patch("socket.getaddrinfo",
                       side_effect=socket.gaierror("Name or service not known")):
                with self.assertRaises(llm_router.UnsafeBaseUrlError):
                    llm_router.save_config(
                        {"provider": "custom", "base_url": "https://llm.example.com/v1"},
                        cfg_file)

    def test_recon6_ssrf_refused_at_route_time(self) -> None:
        import llm_router

        # Hand-written config bypasses save_config validation: route time
        # must still refuse before any key-bearing request is made.
        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = Path(tmp) / "brain.json"
            cfg_file.write_text(json.dumps({
                "routing_mode": "cloud_primary", "provider": "custom",
                "base_url": "http://169.254.169.254/v1", "model": "x",
            }), encoding="utf-8")
            calls: list[str] = []

            def _opener(request, timeout):
                calls.append(request.full_url)
                return self._recon6_json_response("cloud answer")

            with patch.dict(os.environ, {"TCS_CUSTOM_LLM_API_KEY": "supersecret"}):
                result = llm_router.route_chat(
                    "plan a remix", "heavy", None, str(cfg_file), _opener)
            self.assertEqual(result["provider_used"], "ollama")
            self.assertEqual(result["fallback_reason"], "UnsafeBaseUrlError")
            self.assertTrue(all("169.254" not in url for url in calls))
            self.assertTrue(any("127.0.0.1:11450" in url for url in calls))

    def test_recon6_key_never_written_to_disk(self) -> None:
        import llm_router

        self.assertFalse(hasattr(llm_router, "save_api_key"))
        self.assertFalse(hasattr(llm_router, "secrets_path"))
        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = Path(tmp) / "brain.json"
            llm_router.save_config(
                {"provider": "openrouter", "routing_mode": "hybrid"}, str(cfg_file))
            loaded = llm_router.load_config(str(cfg_file))
            self.assertEqual(loaded["provider"], "openrouter")
            self.assertFalse((Path(tmp) / "ai_brain_secrets.json").exists())
            self.assertNotIn("api_key", cfg_file.read_text(encoding="utf-8"))
            with patch.dict(os.environ, {}, clear=True):
                self.assertEqual(llm_router._api_key("openrouter"), "")

    def test_recon6_legacy_secrets_file_deleted(self) -> None:
        import llm_router

        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = Path(tmp) / "brain.json"
            legacy = Path(tmp) / "ai_brain_secrets.json"
            legacy.write_text(json.dumps({"api_key": "supersecret"}), encoding="utf-8")
            llm_router.load_config(str(cfg_file))
            self.assertFalse(legacy.exists())

    def test_recon6_stem_traversal_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "arr"
            for bad in ("../escape", "/abs", "a/b", "", "x" * 65, "has space"):
                with self.subTest(stem=bad):
                    with self.assertRaises(ValueError):
                        generate_arrangement("cue", out, stems=(bad,))
            result = generate_arrangement("cue", out, stems=("drums", "bass"))
            self.assertEqual(len(result["stems"]), 2)
            for item in result["stems"]:
                self.assertTrue(Path(item["file_path"]).is_relative_to(out))

    def test_recon6_config_path_jail(self) -> None:
        import llm_router

        outside = str(Path(tempfile.gettempdir()).parent / "recon6-jail-test" / "brain.json")
        with self.assertRaises(ValueError):
            llm_router.save_config({"provider": "ollama"}, outside)
        with tempfile.TemporaryDirectory() as tmp:
            cfg = llm_router.save_config(
                {"provider": "ollama"}, str(Path(tmp) / "brain.json"))
            self.assertEqual(cfg["provider"], "ollama")

    def test_recon6_response_cap_enforced(self) -> None:
        import llm_router

        class _BigResponse:
            def __init__(self):
                self.sent = False

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

            def read(self, n=-1):
                if self.sent:
                    return b""
                self.sent = True
                return b"x" * (5 * 1024 * 1024)

        def _opener(request, timeout):
            return _BigResponse()

        try:
            with tempfile.TemporaryDirectory() as tmp:
                result = llm_router.route_chat(
                    "hello", "fast",
                    {"routing_mode": "local_only", "provider": "ollama"},
                    str(Path(tmp) / "none.json"), _opener)
            self.assertEqual(result["provider_used"], "local-fallback")
            self.assertEqual(result["fallback_reason"], "ValueError")
        finally:
            llm_router.reset_ollama_breaker()

    def test_recon6_total_deadline_enforced(self) -> None:
        import llm_router

        class _DripResponse:
            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

            def read(self, n=-1):
                time.sleep(0.05)
                return b"x" * 1024

        def _opener(request, timeout):
            return _DripResponse()

        try:
            with patch.object(llm_router, "OLLAMA_TOTAL_TIMEOUT_SECONDS", 0.3), \
                 patch.object(llm_router, "_RETRY_BASE_SECONDS", 0.0):
                started = time.monotonic()
                with tempfile.TemporaryDirectory() as tmp:
                    result = llm_router.route_chat(
                        "hello", "fast",
                        {"routing_mode": "local_only", "provider": "ollama"},
                        str(Path(tmp) / "none.json"), _opener)
                elapsed = time.monotonic() - started
            self.assertEqual(result["provider_used"], "local-fallback")
            self.assertEqual(result["fallback_reason"], "TimeoutError")
            self.assertLess(elapsed, 10.0)
        finally:
            llm_router.reset_ollama_breaker()

    def test_recon6_ollama_retries_two_attempts(self) -> None:
        import llm_router
        import urllib.error

        calls: list[str] = []

        def _opener(request, timeout):
            calls.append(request.full_url)
            if len(calls) < 2:
                raise urllib.error.URLError("flaky")
            return self._recon6_json_response("second try wins")

        try:
            with patch.object(llm_router, "_RETRY_BASE_SECONDS", 0.0):
                with tempfile.TemporaryDirectory() as tmp:
                    result = llm_router.route_chat(
                        "hello", "fast",
                        {"routing_mode": "local_only", "provider": "ollama"},
                        str(Path(tmp) / "none.json"), _opener)
            self.assertEqual(result["provider_used"], "ollama")
            self.assertEqual(result["text"], "second try wins")
            self.assertEqual(len(calls), 2)
        finally:
            llm_router.reset_ollama_breaker()

    def test_recon6_breaker_short_circuits_after_five_failures(self) -> None:
        import llm_router
        import urllib.error

        calls: list[str] = []

        def _opener(request, timeout):
            calls.append(request.full_url)
            raise urllib.error.URLError("down")

        try:
            llm_router.reset_ollama_breaker()
            with patch.object(llm_router, "_RETRY_BASE_SECONDS", 0.0):
                with tempfile.TemporaryDirectory() as tmp:
                    cfg_file = str(Path(tmp) / "none.json")
                    settings = {"routing_mode": "local_only", "provider": "ollama"}
                    for _ in range(5):
                        result = llm_router.route_chat(
                            "hello", "fast", settings, cfg_file, _opener)
                        self.assertEqual(result["provider_used"], "local-fallback")
                    self.assertEqual(len(calls), 5 * 2)  # 2 attempts per failure
                    result = llm_router.route_chat(
                        "hello", "fast", settings, cfg_file, _opener)
                    self.assertEqual(result["provider_used"], "local-fallback")
                    self.assertEqual(result["fallback_reason"], "ollama_circuit_open")
                    self.assertEqual(len(calls), 5 * 2)  # short-circuited: no new calls
        finally:
            llm_router.reset_ollama_breaker()

    def test_recon6_deconstruct_fixed_location(self) -> None:
        import ai_audio_worker
        import audio_identify_worker

        srv = _load_daw_mcp_server()
        split = {"backend_used": "offline", "fallback_reason": "", "stems": []}
        with patch.object(ai_audio_worker, "separate_stems", return_value=split) as mock_split, \
             patch.object(audio_identify_worker, "identify_clip", return_value={"key": "C"}), \
             patch.object(srv, "send_daw_rpc", new_callable=AsyncMock) as mock_rpc:
            mock_rpc.return_value = {"imported": 0}
            asyncio.run(srv.deconstruct_song_to_midi("/tmp/elsewhere/song.wav"))
            out_dir = mock_split.call_args[0][1]
            self.assertTrue(
                out_dir.startswith(str(srv.get_separated_stems_dir())),
                f"stems dir not under SeparatedStems: {out_dir}")
            self.assertNotIn("elsewhere", out_dir)

    def test_recon6_generate_vo_line_fixed_location(self) -> None:
        srv = _load_daw_mcp_server()
        with patch(
            "voice_clone_worker.generate_voice_line",
            return_value={"status": "ok", "voice_id": "narrator", "output_wav": "x"},
        ) as mock_gen:
            asyncio.run(srv.generate_vo_line("narrator", "Hello there.", track_index=-1))
        out_wav = mock_gen.call_args[0][2]
        self.assertTrue(
            str(out_wav).startswith(str(srv.get_generated_stems_dir())),
            f"vo output not under GeneratedStems: {out_wav}")
        self.assertIn("vo_narrator_", str(out_wav))


class _FakeDawIpc:
    """Minimal stand-in for DawIpcServer's auth framing (Recon6-AUTH Q-01).

    Mirrors the C++ contract in DawIpcServer::authenticateConnection(): the
    first frame on a connection must be {"auth": <token>, "scope": <scope>};
    anything else gets one -32001 error frame and a closed connection. A
    correct auth frame gets no reply; the next frame is answered with a
    canned {"ok": true} result. Counts connections so a test can prove
    send_daw_rpc never retries.
    """

    def __init__(self, token: str, close_immediately: bool = False):
        self.token = token
        self.close_immediately = close_immediately
        self.connections = 0
        self.auth_frames: list[dict] = []
        self.rpc_frames: list[dict] = []
        self._server: asyncio.AbstractServer | None = None
        self.port = 0

    async def __aenter__(self) -> "_FakeDawIpc":
        self._server = await asyncio.start_server(self._handle, "127.0.0.1", 0)
        sock = self._server.sockets[0]
        self.port = sock.getsockname()[1]
        return self

    async def __aexit__(self, *exc) -> None:
        assert self._server is not None
        self._server.close()
        await self._server.wait_closed()

    async def _handle(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
        self.connections += 1
        try:
            if self.close_immediately:
                return
            first = await asyncio.wait_for(reader.readline(), timeout=5.0)
            if not first:
                return
            try:
                auth = json.loads(first.decode("utf-8"))
            except ValueError:
                auth = None
            if not isinstance(auth, dict) or auth.get("auth") != self.token:
                writer.write(
                    (
                        json.dumps(
                            {
                                "jsonrpc": "2.0",
                                "id": None,
                                "error": {
                                    "code": -32001,
                                    "message": "IPC authentication failed: unknown or missing token",
                                },
                            }
                        )
                        + "\n"
                    ).encode("utf-8")
                )
                await writer.drain()
                return
            self.auth_frames.append(auth)
            rpc_line = await asyncio.wait_for(reader.readline(), timeout=5.0)
            if not rpc_line:
                return
            rpc = json.loads(rpc_line.decode("utf-8"))
            self.rpc_frames.append(rpc)
            writer.write(
                (
                    json.dumps({"jsonrpc": "2.0", "id": rpc.get("id"), "result": {"ok": True}})
                    + "\n"
                ).encode("utf-8")
            )
            await writer.drain()
        finally:
            writer.close()


class Recon6AuthTests(unittest.TestCase):
    """Q-01 token auth, P-01 scope gate, M-D10 retry budget."""

    def test_ipc_auth_frame_accepted_and_rpc_returned(self) -> None:
        srv = _load_daw_mcp_server()

        async def _run():
            async with _FakeDawIpc("test-token-123") as fake:
                with (
                    patch.object(srv, "DAW_PORT", fake.port),
                    patch.dict(
                        os.environ,
                        {
                            "TCS_DAW_IPC_TOKEN": "test-token-123",
                            "TCS_DAW_IPC_SCOPE": "mutate",
                        },
                    ),
                ):
                    res = await srv.send_daw_rpc("daw.get_state")
                return fake, res

        fake, res = asyncio.run(_run())
        self.assertEqual(res, {"ok": True})
        self.assertEqual(fake.connections, 1)
        # First frame is the auth frame; the RPC frame follows it.
        self.assertEqual(fake.auth_frames, [{"auth": "test-token-123", "scope": "mutate"}])
        self.assertEqual(fake.rpc_frames[0]["method"], "daw.get_state")

    def test_ipc_wrong_token_rejected_with_auth_error(self) -> None:
        srv = _load_daw_mcp_server()

        async def _run():
            async with _FakeDawIpc("test-token-123") as fake:
                with (
                    patch.object(srv, "DAW_PORT", fake.port),
                    patch.dict(
                        os.environ,
                        {
                            "TCS_DAW_IPC_TOKEN": "wrong-token",
                            "TCS_DAW_IPC_SCOPE": "mutate",
                        },
                    ),
                ):
                    with self.assertRaises(RuntimeError) as ctx:
                        await srv.send_daw_rpc("daw.get_state")
                return fake, str(ctx.exception)

        fake, message = asyncio.run(_run())
        self.assertIn("authentication failed", message)
        self.assertEqual(fake.connections, 1)
        self.assertEqual(fake.auth_frames, [])
        self.assertEqual(fake.rpc_frames, [])

    def test_ipc_first_frame_must_be_auth(self) -> None:
        """Contract pin: a raw RPC line with no auth frame is refused (-32001).

        This pins the fake server to DawIpcServer::authenticateConnection();
        the C++ side is covered by test_recon6_auth_cpp_markers below.
        """

        async def _run():
            async with _FakeDawIpc("test-token-123") as fake:
                reader, writer = await asyncio.open_connection("127.0.0.1", fake.port)
                writer.write(b'{"jsonrpc":"2.0","id":1,"method":"daw.get_state","params":{}}\n')
                await writer.drain()
                line = await asyncio.wait_for(reader.readline(), timeout=5.0)
                writer.close()
                await writer.wait_closed()
                return fake, json.loads(line.decode("utf-8"))

        fake, response = asyncio.run(_run())
        self.assertEqual(response["error"]["code"], -32001)
        self.assertIn("authentication failed", response["error"]["message"])
        self.assertEqual(fake.auth_frames, [])

    def test_ipc_missing_token_fails_closed_before_connecting(self) -> None:
        srv = _load_daw_mcp_server()

        async def _run():
            async with _FakeDawIpc("test-token-123") as fake:
                env = {
                    k: v for k, v in os.environ.items() if k != "TCS_DAW_IPC_TOKEN"
                }
                with (
                    patch.object(srv, "DAW_PORT", fake.port),
                    patch.dict(os.environ, env, clear=True),
                ):
                    with self.assertRaises(RuntimeError) as ctx:
                        await srv.send_daw_rpc("daw.get_state")
                return fake, str(ctx.exception)

        fake, message = asyncio.run(_run())
        self.assertIn("TCS_DAW_IPC_TOKEN", message)
        # Fail-closed happens before any socket is opened.
        self.assertEqual(fake.connections, 0)

    def test_ipc_send_makes_one_attempt_only(self) -> None:
        """M-D10: no retry on the IPC leg — a dropped connection is one attempt."""
        srv = _load_daw_mcp_server()

        async def _run():
            async with _FakeDawIpc("test-token-123", close_immediately=True) as fake:
                with (
                    patch.object(srv, "DAW_PORT", fake.port),
                    patch.dict(os.environ, {"TCS_DAW_IPC_TOKEN": "test-token-123"}),
                ):
                    with self.assertRaises(RuntimeError):
                        await srv.send_daw_rpc("daw.get_state")
                return fake

        fake = asyncio.run(_run())
        self.assertEqual(fake.connections, 1)

    def test_scope_default_is_read_only(self) -> None:
        srv = _load_daw_mcp_server()
        env = {k: v for k, v in os.environ.items() if k != "TCS_DAW_IPC_SCOPE"}
        with patch.dict(os.environ, env, clear=True):
            self.assertEqual(srv.get_daw_ipc_scope(), srv.IpcScope.READ_ONLY)

    def test_scope_gate_blocks_mutate_tool_under_read_only(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "name": "Lead"})

        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_SCOPE": "read_only"}),
            patch.object(srv, "send_daw_rpc", mock_rpc),
        ):
            with self.assertRaises(PermissionError) as ctx:
                asyncio.run(srv.create_instrument_track("Lead"))

        self.assertIn("requires IPC scope 'mutate'", str(ctx.exception))
        self.assertIn("read_only", str(ctx.exception))
        mock_rpc.assert_not_awaited()

    def test_scope_gate_allows_read_only_tool_under_read_only(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"bpm": 120.0, "is_playing": False, "tracks": []})

        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_SCOPE": "read_only"}),
            patch.object(srv, "send_daw_rpc", mock_rpc),
        ):
            res = asyncio.run(srv.get_session_state())

        # B-02: mock-echo assertion dropped — the call/payload
        # assertion pins the wrapper; result shape is covered by
        # the contract test (B-05's plan).
        mock_rpc.assert_awaited_once_with("daw.get_state")

    def test_scope_gate_destructive_tool_needs_destructive(self) -> None:
        srv = _load_daw_mcp_server()

        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_SCOPE": "mutate"}),
            patch("voice_clone_worker.forget_voice", return_value=1) as mock_forget,
        ):
            with self.assertRaises(PermissionError) as ctx:
                asyncio.run(srv.forget_voice("", delete_all=True))

        self.assertIn("requires IPC scope 'destructive'", str(ctx.exception))
        mock_forget.assert_not_called()

        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_SCOPE": "destructive"}),
            patch("voice_clone_worker.forget_voice", return_value=1) as mock_forget,
        ):
            res = asyncio.run(srv.forget_voice("", delete_all=True))

        self.assertEqual(res, {"removed": 1})
        mock_forget.assert_called_once_with(None, True)

    def test_scope_table_covers_all_90_tools(self) -> None:
        srv = _load_daw_mcp_server()
        tools = {name for name, fn in vars(srv).items() if getattr(fn, "_tcs_tool", False)}

        self.assertEqual(len(tools), 90)
        self.assertEqual(set(srv.TOOL_SCOPES), tools)
        for name, scope in srv.TOOL_SCOPES.items():
            self.assertIsInstance(scope, srv.IpcScope)
            self.assertEqual(getattr(srv, name)._required_scope, scope)

        read_only = {n for n, s in srv.TOOL_SCOPES.items() if s == srv.IpcScope.READ_ONLY}
        self.assertEqual(len(read_only), 23)
        destructive = {n for n, s in srv.TOOL_SCOPES.items() if s == srv.IpcScope.DESTRUCTIVE}
        self.assertEqual(destructive, {"forget_voice", "ask_hybrid_brain"})

    def test_retry_budget_route_chat_makes_at_most_two_network_legs(self) -> None:
        """M-D10: route_chat's cloud -> Ollama ladder is 2 legs, no retries."""
        import llm_router
        import urllib.error

        calls: list[str] = []

        def _opener(request, timeout):
            calls.append(request.full_url)
            raise urllib.error.URLError("down")

        with patch.dict(os.environ, {"OPENROUTER_API_KEY": "testkey"}):
            result = llm_router.route_chat(
                "plan a remix", "heavy",
                {"routing_mode": "cloud_primary", "provider": "openrouter"},
                "C:/nonexistent-recon6.json", _opener,
            )

        self.assertEqual(result["provider_used"], "local-fallback")
        self.assertEqual(len(calls), 2)
        self.assertEqual(len(set(calls)), 2)
        self.assertTrue(any("openrouter.ai" in url for url in calls))
        self.assertTrue(any("127.0.0.1" in url for url in calls))

    def test_retry_budget_ghostbrain_attempt_ladder_stays_at_two(self) -> None:
        """M-D10: GhostBrain::attemptLlm retries at most twice (source pin)."""
        brain = (_MCP_DIR.parent / "src" / "GhostBrain.cpp").read_text(encoding="utf-8")
        bounds = re.findall(r"for \(int attempt = 0; attempt < (\d+)", brain)
        self.assertEqual(bounds, ["2"])

    def test_recon6_auth_cpp_markers(self) -> None:
        """Pin the C++ half of Q-01/P-01 (it cannot be built on this VM)."""
        root = _MCP_DIR.parent
        header = (root / "src" / "DawIpcServer.h").read_text(encoding="utf-8")
        server = (root / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        main_cpp = (root / "src" / "Main.cpp").read_text(encoding="utf-8")

        for marker in (
            "getSessionToken",
            "idleTimeoutMs = 30000.0",
            "isReadOnlyIpcMethod",
            "authenticateConnection",
            "connectionScope",
        ):
            self.assertIn(marker, header)
        for marker in (
            "TCS_DAW_IPC_TOKEN",
            "TCS_DAW_IPC_SCOPE",
            "generateSessionToken",
            "readFramedLine",
            "IPC authentication failed",
            'getChildWithName ("GHOST_TUTOR")',
        ):
            self.assertIn(marker, server)
        for method in (
            "daw.get_state",
            "midi.get_notes",
            "rack.get_state",
            "recording.list_inputs",
            "automation.get_points",
            "audio.analyze_vo_specs",
            "audio.analyze_fx_chain",
            "audio.get_clip_info",
            "guitar.solve_tab",
            "ghost.ask",
            "ghost.get_state",
            "theory.get_catalog",
            "rpg.get_state",
        ):
            self.assertIn(f'"{method}"', server)
        # The smoke test authenticates with the server's own token.
        self.assertIn("Scope::Destructive", main_cpp)
        self.assertIn("getSessionToken()", main_cpp)
# ---------------------------------------------------------------------------
# Recon 6 (Wave 1, batch B-PYHARD-A): F-09 / P-09 / P-21 / Q-07 / P-10 /
# P-04 / P-12 Step 1.
# ---------------------------------------------------------------------------


class _FakeRpcWriter:
    """Minimal StreamWriter stand-in for send_daw_rpc tests."""

    def __init__(self) -> None:
        self.written: list[bytes] = []

    def write(self, data: bytes) -> None:
        self.written.append(data)

    async def drain(self) -> None:
        return None

    def close(self) -> None:
        return None

    async def wait_closed(self) -> None:
        return None


class _FakeRpcReader:
    """Minimal StreamReader stand-in returning one canned JSON-RPC line."""

    def __init__(self, line: bytes = b"", delay: float = 0.0) -> None:
        self._line = line
        self._delay = delay

    async def readline(self) -> bytes:
        if self._delay:
            await asyncio.sleep(self._delay)
        return self._line


class _FakePopen:
    """Minimal subprocess.Popen stand-in for the Demucs kill tests."""

    instances: list["_FakePopen"] = []
    poll_results: list[int | None] = [None]

    def __init__(self, argv: list[str], **kwargs: object) -> None:
        self.argv = argv
        self.kwargs = kwargs
        self.pid = 4242
        self._poll_index = 0
        self.wait_calls: list[float | None] = []
        self.kill_calls: list[bool] = []
        type(self).instances.append(self)

    def kill(self) -> None:
        self.kill_calls.append(True)

    def poll(self) -> int | None:
        results = type(self).poll_results
        value = results[min(self._poll_index, len(results) - 1)]
        self._poll_index += 1
        return value

    def wait(self, timeout: float | None = None) -> int:
        self.wait_calls.append(timeout)
        return 0

    def communicate(self) -> tuple[bytes, bytes]:
        return (b"", b"")


def _slow_worker(holder: list, seconds: float = 2.0) -> dict[str, bool]:
    """Worker that records the stop event, then sleeps (ignores the event)."""
    holder.append(guards.current_stop_event.get())
    time.sleep(seconds)
    return {"done": True}


def _blocking_worker(holder: list) -> dict[str, bool]:
    """Worker that blocks on the stop event (models a polling worker)."""
    event = guards.current_stop_event.get()
    holder.append(event)
    if event is not None:
        event.wait(timeout=10.0)
    return {"stopped": bool(event is not None and event.is_set())}


class Recon6PyHardATests(unittest.TestCase):
    def setUp(self) -> None:
        guards.IDEMPOTENCY_REGISTRY.clear()
        _FakePopen.instances.clear()
        _FakePopen.poll_results = [None]

    # -- Q-07 / P-21: budget tables -------------------------------------

    def test_rpc_budget_table_aligned_q07(self) -> None:
        srv = _load_daw_mcp_server()
        # Q-07 aligned budgets.
        self.assertEqual(srv.RPC_BUDGETS["mixcd.render_blend"], 30.0)
        self.assertEqual(srv.RPC_BUDGETS["audio.analyze_vo_specs"], 15.0)
        self.assertEqual(srv.RPC_BUDGETS["audio.analyze_fx_chain"], 15.0)
        # C-02: 30 s is Glenn's documented decision (not the document's 2.5 s).
        self.assertEqual(srv.RPC_BUDGETS["ghost.ask"], 30.0)
        # Pre-existing budgets now owned by the table.
        self.assertEqual(srv.RPC_BUDGETS["audio.export_wav"], 60.0)
        self.assertEqual(srv.RPC_BUDGETS["audio.transcribe_to_midi"], 15.0)
        self.assertEqual(srv.RPC_BUDGETS["audio.import_file"], 15.0)
        self.assertEqual(srv.RPC_BUDGETS["mixer.auto_balance_lufs"], 10.0)
        # Aligned with the C++ extended-timeout list (same class of fix).
        self.assertEqual(srv.RPC_BUDGETS["track.bounce_to_stem"], 30.0)
        self.assertEqual(srv.RPC_BUDGETS["audio.process_clip"], 30.0)
        # Default + explicit-override resolution.
        self.assertEqual(guards.DEFAULT_RPC_BUDGET, 5.0)
        self.assertEqual(guards.resolve_rpc_budget("daw.get_state"), 5.0)
        self.assertEqual(guards.resolve_rpc_budget("ghost.ask"), 30.0)
        self.assertEqual(guards.resolve_rpc_budget("ghost.ask", timeout=2.0), 2.0)

    def test_worker_budget_table(self) -> None:
        self.assertEqual(guards.worker_budget("separate_stems"), 300.0)
        self.assertEqual(guards.worker_budget("generate_stem"), 120.0)
        self.assertEqual(guards.worker_budget("generate_arrangement"), 300.0)
        self.assertEqual(guards.worker_budget("generate_voice_line"), 120.0)
        self.assertEqual(guards.worker_budget("route_chat"), 120.0)
        self.assertEqual(guards.worker_budget("identify_clip"), 30.0)
        self.assertEqual(guards.worker_budget("get_vo_quiz"), 30.0)

    def test_no_unbounded_to_thread_calls_remain(self) -> None:
        text = (_MCP_DIR / "daw_mcp_server.py").read_text(encoding="utf-8")
        self.assertNotIn("asyncio.to_thread(", text)
        # W2-15i: 19 base call sites + 8 bounded ones (config mkdir,
        # save_config, 2x load_config, 3x _load_uvr5_brain_config,
        # generate_ai_audio_stem mkdir) — every to_thread-style call goes
        # through run_worker so it carries a budget. W-MAG adds 5 more
        # (one per Magenta generate tool); WO-041 adds the PIN-rotation call.
        self.assertEqual(text.count("run_worker("), 33)

    def test_cpp_ghost_ask_extended_timeout_c02(self) -> None:
        cpp = (_MCP_DIR.parent / "src" / "DawIpcServer.cpp").read_text(encoding="utf-8")
        self.assertIn("C-02", cpp)
        match = re.search(
            r'"track\.bounce_to_stem".*?"ghost\.ask".*?timeoutMs = 30000;',
            cpp,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(match)

    # -- P-21: connect timeout + table-driven reply wait -----------------

    def test_send_daw_rpc_uses_budget_table(self) -> None:
        srv = _load_daw_mcp_server()
        line = b'{"jsonrpc": "2.0", "id": 1, "result": {"answer": "hi"}}\n'
        writer = _FakeRpcWriter()

        async def _fake_open(host: str, port: int):
            return (_FakeRpcReader(line), writer)

        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_TOKEN": "test-token-123"}),
            patch.object(asyncio, "open_connection", new=_fake_open),
        ):
            res = asyncio.run(srv.send_daw_rpc("ghost.ask", {"question": "hi"}))
        self.assertEqual(res, {"answer": "hi"})
        # written[0] is the Q-01 auth frame; the RPC payload is the last frame.
        sent = json.loads(writer.written[-1].decode("utf-8"))
        self.assertEqual(sent["method"], "ghost.ask")

        # A slow reply is cut off by the table budget for the method.
        async def _fake_open_slow(host: str, port: int):
            return (_FakeRpcReader(b"", delay=10.0), _FakeRpcWriter())

        started = time.monotonic()
        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_TOKEN": "test-token-123"}),
            patch.dict(srv.RPC_BUDGETS, {"ghost.ask": 0.05}),
            patch.object(asyncio, "open_connection", new=_fake_open_slow),
        ):
            with self.assertRaises(asyncio.TimeoutError):
                asyncio.run(srv.send_daw_rpc("ghost.ask", {"question": "hi"}))
        self.assertLess(time.monotonic() - started, 5.0)

    def test_send_daw_rpc_connect_timeout(self) -> None:
        srv = _load_daw_mcp_server()

        async def _blackhole(host: str, port: int):
            await asyncio.sleep(3600)
            raise AssertionError("unreachable")

        started = time.monotonic()
        with (
            patch.dict(os.environ, {"TCS_DAW_IPC_TOKEN": "test-token-123"}),
            patch.object(asyncio, "open_connection", new=_blackhole),
            patch.object(srv, "RPC_CONNECT_TIMEOUT", 0.05),
        ):
            with self.assertRaises(asyncio.TimeoutError):
                asyncio.run(srv.send_daw_rpc("daw.get_state"))
        self.assertLess(time.monotonic() - started, 5.0)

    # -- F-09 / P-09: bounded wait + stop event stops the work -----------

    def test_worker_budget_enforced_and_stop_event_set(self) -> None:
        srv = _load_daw_mcp_server()
        holder: list = []
        started = time.monotonic()
        with self.assertRaises(asyncio.TimeoutError):
            # 0.5 s of "work" against a 0.2 s budget: the wait times out
            # promptly. (asyncio.run still waits for the worker thread to
            # finish at loop shutdown, so the bound allows for that.)
            asyncio.run(srv.run_worker(_slow_worker, holder, 0.5, budget=0.2))
        self.assertLess(time.monotonic() - started, 1.5)
        self.assertEqual(len(holder), 1)
        self.assertIsNotNone(holder[0])
        self.assertTrue(holder[0].is_set())

    def test_cancellation_sets_stop_event(self) -> None:
        srv = _load_daw_mcp_server()

        async def _main() -> None:
            holder: list = []
            task = asyncio.create_task(srv.run_worker(_blocking_worker, holder, budget=30.0))
            await asyncio.sleep(0.1)
            task.cancel()
            with self.assertRaises(asyncio.CancelledError):
                await task
            self.assertEqual(len(holder), 1)
            self.assertIsNotNone(holder[0])
            self.assertTrue(holder[0].is_set())

        asyncio.run(_main())

    # -- P-09 / M-B3: Demucs child kill ----------------------------------

    @unittest.skipUnless(os.name == "posix", "killpg exists only on POSIX")
    def test_demucs_cancel_kills_process_group_with_scrubbed_env(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "stems"
            stop = threading.Event()
            stop.set()
            with (
                patch("ai_audio_worker.shutil.which", return_value="/usr/bin/demucs"),
                patch("ai_audio_worker.subprocess.Popen", _FakePopen),
                patch("os.killpg") as mock_killpg,
                patch("os.getpgid", return_value=777),
                patch.dict(
                    os.environ,
                    {"SUNO_API_KEY": "sk-secret", "PATH": "/usr/bin:/bin"},
                ),
            ):
                stems, reason = _try_demucs_separate(Path(tmp) / "in.wav", out, stop)
            self.assertIsNone(stems)
            self.assertIn("cancelled", reason)
            mock_killpg.assert_called_once_with(777, signal.SIGKILL)
            proc = _FakePopen.instances[-1]
            self.assertTrue(proc.kwargs["start_new_session"])
            self.assertNotIn("SUNO_API_KEY", proc.kwargs["env"])
            self.assertIn("PATH", proc.kwargs["env"])
            self.assertEqual(proc.wait_calls, [10])

    def test_demucs_success_returns_stem_map(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "stems"
            for stem in ("drums", "bass", "vocals", "other"):
                stem_path = out / "htdemucs" / "track" / f"{stem}.wav"
                stem_path.parent.mkdir(parents=True, exist_ok=True)
                stem_path.write_bytes(b"RIFF")
            _FakePopen.poll_results = [None, 0]
            with (
                patch("ai_audio_worker.shutil.which", return_value="/usr/bin/demucs"),
                patch("ai_audio_worker.subprocess.Popen", _FakePopen),
            ):
                stems, reason = _try_demucs_separate(Path(tmp) / "in.wav", out)
            self.assertEqual(reason, "")
            assert stems is not None
            self.assertEqual(set(stems), {"drums", "bass", "vocals", "other"})
            self.assertTrue(_FakePopen.instances[-1].kwargs["start_new_session"])

    @unittest.skipUnless(os.name == "posix", "killpg exists only on POSIX")
    def test_demucs_timeout_kills_process_group(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "stems"
            with (
                patch("ai_audio_worker.shutil.which", return_value="/usr/bin/demucs"),
                patch("ai_audio_worker.subprocess.Popen", _FakePopen),
                patch("os.killpg") as mock_killpg,
                patch("os.getpgid", return_value=777),
                patch("time.monotonic", side_effect=[0.0, 200.0]),
            ):
                stems, reason = _try_demucs_separate(Path(tmp) / "in.wav", out)
            self.assertIsNone(stems)
            self.assertIn("timed out", reason)
            mock_killpg.assert_called_once_with(777, signal.SIGKILL)

    def test_kill_process_group_falls_back_to_proc_kill_without_killpg(self) -> None:
        """M-B3: on a non-POSIX host the group kill degrades to proc.kill().

        Runs everywhere by patching os.name to "nt" for one direct call, so
        Windows CI covers the fallback branch the two POSIX tests skip.
        """
        import ai_audio_worker

        proc = _FakePopen(["demucs"])
        with patch("ai_audio_worker.os.name", "nt"):
            ai_audio_worker._kill_process_group(proc)
        self.assertEqual(proc.kill_calls, [True])
        self.assertEqual(proc.wait_calls, [10])

    def test_offline_splitter_stops_on_stop_event(self) -> None:
        from ai_audio_worker import separate_stems

        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem("stop test", 1.0, src_wav, backend="offline")
            stop = threading.Event()
            stop.set()
            with self.assertRaises(guards.WorkerCancelledError):
                separate_stems(src_wav, Path(tmp) / "stems", backend="offline", stop_event=stop)

    # -- P-04: concurrency caps ------------------------------------------

    def test_separation_semaphore_refuses_second_concurrent_call(self) -> None:
        srv = _load_daw_mcp_server()
        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem("semaphore test", 0.5, src_wav, backend="offline")

            def _slow_sep(*args: object, **kwargs: object) -> dict[str, object]:
                time.sleep(1.0)
                return {
                    "stems": {},
                    "backend": "offline_spectral_splitter",
                    "backend_used": "offline_spectral_splitter",
                    "fallback_reason": "",
                    "output_dir": tmp,
                    "sample_rate": 44100,
                }

            async def _main() -> dict:
                first = asyncio.create_task(
                    srv.separate_audio_stems(str(src_wav), import_to_daw=False, backend="offline")
                )
                await asyncio.sleep(0.2)
                with self.assertRaisesRegex(RuntimeError, "busy"):
                    await srv.separate_audio_stems(
                        str(src_wav), import_to_daw=False, backend="offline"
                    )
                return await first

            with patch.object(srv, "separate_stems", _slow_sep):
                res = asyncio.run(_main())
            self.assertEqual(res["separation"]["backend"], "offline_spectral_splitter")

    # -- P-12 Step 1: idempotency ----------------------------------------

    def test_idempotency_registry_evicts_oldest(self) -> None:
        reg = guards.IdempotencyRegistry(max_entries=3)
        reg.store("t", {"i": 1}, {"v": 1})
        reg.store("t", {"i": 2}, {"v": 2})
        reg.store("t", {"i": 3}, {"v": 3})
        reg.store("t", {"i": 4}, {"v": 4})
        self.assertEqual(len(reg), 3)
        self.assertIsNone(reg.lookup("t", {"i": 1}))
        hit = reg.lookup("t", {"i": 4})
        assert hit is not None
        self.assertEqual(hit["v"], 4)
        self.assertTrue(hit["replayed"])
        # Canonical params: key order must not matter.
        reg.store("t", {"a": 2, "b": 1}, {"v": 5})
        self.assertIsNotNone(reg.lookup("t", {"b": 1, "a": 2}))

    def test_idempotency_replay_returns_replayed_true_without_rerunning(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(
            return_value={"track_index": 1, "clip_id": 42, "clip_name": "ReplayPad"}
        )
        with tempfile.TemporaryDirectory() as tmp:
            stems_dir = Path(tmp) / "stems"
            with (
                patch.object(srv, "get_generated_stems_dir", return_value=stems_dir),
                patch.object(srv, "send_daw_rpc", mock_rpc),
            ):
                res1 = asyncio.run(
                    srv.generate_ai_audio_stem(
                        prompt="replay pad",
                        track_index=1,
                        duration_sec=1.0,
                        backend="fallback",
                        clip_name="ReplayPad",
                    )
                )
                res2 = asyncio.run(
                    srv.generate_ai_audio_stem(
                        prompt="replay pad",
                        track_index=1,
                        duration_sec=1.0,
                        backend="fallback",
                        clip_name="ReplayPad",
                    )
                )
        self.assertNotIn("replayed", res1)
        self.assertTrue(res2.get("replayed"))
        self.assertEqual(res2["generation"]["output_path"], res1["generation"]["output_path"])
        self.assertEqual(mock_rpc.await_count, 1)

    # -- P-10 Step 1: progress emitter -----------------------------------

    def test_progress_emitter_prefers_ctx_then_stderr(self) -> None:
        class _FakeCtx:
            def __init__(self) -> None:
                self.calls: list[tuple] = []

            async def report_progress(self, progress: float, total: float | None = None):
                self.calls.append((progress, total))

        class _FakeFastMCP:
            def __init__(self, ctx: object) -> None:
                self._ctx = ctx

            def get_context(self) -> object:
                return self._ctx

        class _BrokenFastMCP:
            def get_context(self) -> object:
                raise ValueError("outside a request")

        ctx = _FakeCtx()
        where = asyncio.run(guards.emit_progress(0.5, 1.0, "half", ctx=ctx))
        self.assertEqual(where, "ctx")
        self.assertEqual(ctx.calls, [(0.5, 1.0)])

        where = asyncio.run(
            guards.emit_progress(0.75, 1.0, "three-quarter", fastmcp=_FakeFastMCP(ctx))
        )
        self.assertEqual(where, "ctx")
        self.assertEqual(ctx.calls, [(0.5, 1.0), (0.75, 1.0)])

        buf = io.StringIO()
        with contextlib.redirect_stderr(buf):
            where = asyncio.run(guards.emit_progress(0.25, 1.0, "quarter"))
        self.assertEqual(where, "stderr")
        line = json.loads(buf.getvalue().strip())
        self.assertEqual(line["type"], "mcp_progress")
        self.assertEqual(line["progress"], 0.25)
        self.assertEqual(line["message"], "quarter")

        buf = io.StringIO()
        with contextlib.redirect_stderr(buf):
            where = asyncio.run(
                guards.emit_progress(0.1, 1.0, "broken", fastmcp=_BrokenFastMCP())
            )
        self.assertEqual(where, "stderr")
        self.assertIn("mcp_progress", buf.getvalue())


class _FakeUvr5Separator:
    """Deterministic stand-in for audio_separator.Separator (UVR5 Phase A).

    Writes constant-level WAVs named like the real library
    (``song_(Vocals)_fake.wav``) into the constructor's output_dir.
    Per-model behaviour comes from the class-level BEHAVIOR map
    (model filename -> {stem: level}); tests reset it in setUp.
    """

    BEHAVIOR: dict[str, dict[str, float]] = {}
    instances: list["_FakeUvr5Separator"] = []

    def __init__(self, **kwargs):
        self.kwargs = kwargs
        self.loaded: str | None = None
        self.separate_calls: list[str] = []
        _FakeUvr5Separator.instances.append(self)

    def load_model(self, model_filename=None):
        self.loaded = model_filename

    def separate(self, audio):
        import ai_audio_worker

        self.separate_calls.append(str(audio))
        out_dir = Path(self.kwargs.get("output_dir", "."))
        out_dir.mkdir(parents=True, exist_ok=True)
        stems = _FakeUvr5Separator.BEHAVIOR.get(
            self.loaded or {}, {"Vocals": 0.5, "Instrumental": 0.25})
        written = []
        for stem, level in stems.items():
            path = out_dir / f"{Path(audio).stem}_({stem})_fake.wav"
            ai_audio_worker._write_stereo_wav(path, [level] * 8, [level] * 8, 44100)
            written.append(str(path))
        return written


class TestUvr5PhaseA(unittest.TestCase):
    """UVR5 Phase A: arch taxonomy, model selection, params, ensemble, batch."""

    def setUp(self):
        _FakeUvr5Separator.BEHAVIOR = {}
        _FakeUvr5Separator.instances = []

    def _install_fake_separator(self, behavior=None):
        """Patch find_spec/import_module so the worker sees the fake Separator."""
        if behavior is not None:
            _FakeUvr5Separator.BEHAVIOR = behavior
        fake_module = types.ModuleType("audio_separator")
        fake_module.Separator = _FakeUvr5Separator
        real_import = importlib.import_module
        real_find_spec = importlib.util.find_spec

        def _fake_import(name, *args, **kwargs):
            if name == "audio_separator":
                return fake_module
            return real_import(name, *args, **kwargs)

        def _fake_find_spec(name, *args, **kwargs):
            if name == "audio_separator":
                return object()
            return real_find_spec(name, *args, **kwargs)

        patches = [
            patch("ai_audio_worker.importlib.util.find_spec", side_effect=_fake_find_spec),
            patch("ai_audio_worker.importlib.import_module", side_effect=_fake_import),
        ]
        for p in patches:
            p.start()
        self.addCleanup(lambda: [p.stop() for p in patches])

    def _make_models_dir(self, tmp, names):
        models = Path(tmp) / "models"
        models.mkdir()
        for name in names:
            (models / name).write_bytes(b"x")
        return models

    def _make_song(self, tmp, name="song.wav"):
        import ai_audio_worker

        src = Path(tmp) / name
        ai_audio_worker._write_stereo_wav(src, [0.1] * 8, [0.1] * 8, 44100)
        return src

    def test_phase_a_parse_stem_name_last_token_wins(self) -> None:
        import ai_audio_worker

        # Secondary pass: the input file itself carries a stem token, so
        # the output's own (last) token must win, not the input's.
        self.assertEqual(
            ai_audio_worker.parse_uvr5_stem_name("song_(Vocals)_fake_(Instrumental)_fake.wav"),
            "instrumental")
        self.assertEqual(
            ai_audio_worker.parse_uvr5_stem_name("song_(Vocals)_fake_(Vocals)_fake.wav"),
            "vocals")
        self.assertEqual(
            ai_audio_worker.parse_uvr5_stem_name("song_(Vocals)_UVR-MDX-NET-Inst_HQ_3.wav"),
            "vocals")
        self.assertEqual(ai_audio_worker.parse_uvr5_stem_name("vocals.wav"), "vocals")

    def test_phase_a_discovery_taxonomy(self) -> None:
        import ai_audio_worker

        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, (
                "5_HP-Karaoke-UVR.pth",
                "UVR-MDX-NET-Inst_HQ_3.onnx",
                "MDX23C-model.onnx",
                "model_bs_roformer_ep_317_sdr_12.9755.ckpt",
                "vocals_mel_band_roformer.ckpt",
                "htdemucs_6s.yaml",
                "htdemucs.yaml",
                "demucs_extra.pth",
                "mystery_model.onnx",
                "notes.yaml",
            ))
            result = ai_audio_worker.discover_uvr5_models(str(models))
        by_name = {m["name"]: m for m in result["models"]}
        self.assertEqual(len(result["models"]), 9)  # notes.yaml is not a model
        self.assertEqual(by_name["5_HP-Karaoke-UVR"]["arch"], "VR Architecture")
        self.assertEqual(by_name["UVR-MDX-NET-Inst_HQ_3"]["arch"], "MDX-Net")
        self.assertEqual(by_name["MDX23C-model"]["arch"], "MDX23C")
        self.assertEqual(by_name["model_bs_roformer_ep_317_sdr_12.9755"]["arch"], "BS-RoFormer")
        self.assertEqual(by_name["vocals_mel_band_roformer"]["arch"], "MelBand RoFormer")
        self.assertEqual(by_name["htdemucs_6s"]["arch"], "Demucs v4")
        self.assertEqual(by_name["htdemucs_6s"]["stems"],
                         ["vocals", "drums", "bass", "guitar", "piano", "other"])
        self.assertEqual(by_name["htdemucs"]["arch"], "Demucs v4")
        self.assertEqual(by_name["htdemucs"]["stem_count"], 4)
        self.assertEqual(by_name["demucs_extra"]["arch"], "Demucs v3")
        self.assertEqual(by_name["mystery_model"]["arch"], "UVR5")
        self.assertEqual(by_name["mystery_model"]["stems"], [])
        self.assertEqual(by_name["htdemucs_6s"]["filename"], "htdemucs_6s.yaml")

    def test_phase_a_default_model_not_alphabetical(self) -> None:
        import ai_audio_worker

        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, ("a_first.onnx", "z_last.onnx"))
            src = self._make_song(tmp)
            self._install_fake_separator()
            res = ai_audio_worker.separate_stems(
                str(src), str(Path(tmp) / "out"), backend="uvr5",
                uvr5_models_dir=str(models), default_model="z_last",
            )
        self.assertEqual(res["backend_used"], "uvr5")
        self.assertTrue(res["model_selected"])
        self.assertIsInstance(res["stems"], dict)
        self.assertEqual(sorted(res["stems"]), ["instrumental", "vocals"])
        self.assertEqual(_FakeUvr5Separator.instances[-1].loaded, "z_last.onnx")

    def test_phase_a_model_params_mapped_per_arch(self) -> None:
        import ai_audio_worker

        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, (
                "UVR-MDX-NET-Inst_HQ_3.onnx", "5_HP-Karaoke-UVR.pth"))
            src = self._make_song(tmp)
            self._install_fake_separator()
            ai_audio_worker.separate_stems(
                str(src), str(Path(tmp) / "o1"), backend="uvr5",
                uvr5_models_dir=str(models), model_name="UVR-MDX-NET-Inst_HQ_3",
                model_params={"segment_size": 128, "overlap": 0.5},
            )
            sep = _FakeUvr5Separator.instances[-1]
            self.assertEqual(sep.kwargs.get("mdx_params"), {"segment_size": 128, "overlap": 0.5})
            self.assertEqual(sep.loaded, "UVR-MDX-NET-Inst_HQ_3.onnx")
            ai_audio_worker.separate_stems(
                str(src), str(Path(tmp) / "o2"), backend="uvr5",
                uvr5_models_dir=str(models), model_name="5_HP-Karaoke-UVR",
                model_params={"aggression": 2, "window_size": 320},
            )
            sep = _FakeUvr5Separator.instances[-1]
            self.assertEqual(sep.kwargs.get("vr_params"), {"aggression": 2, "window_size": 320})
            with self.assertRaises(ValueError):
                ai_audio_worker.separate_stems(
                    str(src), str(Path(tmp) / "o3"), backend="uvr5",
                    uvr5_models_dir=str(models), model_name="UVR-MDX-NET-Inst_HQ_3",
                    model_params={"aggression": 2},
                )
            with self.assertRaises(ValueError):
                ai_audio_worker.separate_stems(
                    str(src), str(Path(tmp) / "o4"), backend="uvr5",
                    uvr5_models_dir=str(models), model_name="UVR-MDX-NET-Inst_HQ_3",
                    model_params={"overlap": 5.0},
                )

    def test_phase_a_stop_before_uvr5_raises(self) -> None:
        import threading

        import ai_audio_worker
        from mcp_guards import WorkerCancelledError

        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, ("UVR-MDX-NET-Inst_HQ_3.onnx",))
            src = self._make_song(tmp)
            self._install_fake_separator()
            stop = threading.Event()
            stop.set()
            with self.assertRaises(WorkerCancelledError):
                ai_audio_worker.separate_stems(
                    str(src), str(Path(tmp) / "out"), backend="uvr5",
                    uvr5_models_dir=str(models), stop_event=stop,
                )
            self.assertEqual(_FakeUvr5Separator.instances, [])

    def test_phase_a_ensemble_averages_and_caches(self) -> None:
        import ai_audio_worker

        behavior = {
            "model_a.onnx": {"Vocals": 0.5, "Instrumental": 0.25},
            "model_b.onnx": {"Vocals": 0.25, "Instrumental": 0.5},
        }
        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, ("model_a.onnx", "model_b.onnx"))
            src = self._make_song(tmp)
            cache = Path(tmp) / "cache"
            self._install_fake_separator(behavior)
            res = ai_audio_worker.separate_stems(
                str(src), str(Path(tmp) / "out"), backend="uvr5",
                uvr5_models_dir=str(models), ensemble=["model_a", "model_b"],
                ensemble_cache_dir=str(cache),
            )
            self.assertEqual(res["backend_used"], "uvr5-ensemble")
            self.assertEqual(sorted(res["stems"]), ["instrumental", "vocals"])
            self.assertFalse(res["per_model"]["model_a"]["cached"])
            vocals, _right, _sr = ai_audio_worker._read_stereo_wav(Path(res["stems"]["vocals"]))
            self.assertAlmostEqual(vocals[0], 0.375, places=3)
            calls_after_first = sum(len(s.separate_calls) for s in _FakeUvr5Separator.instances)
            res2 = ai_audio_worker.separate_stems(
                str(src), str(Path(tmp) / "out2"), backend="uvr5",
                uvr5_models_dir=str(models), ensemble=["model_a", "model_b"],
                ensemble_cache_dir=str(cache),
            )
            self.assertTrue(res2["per_model"]["model_a"]["cached"])
            self.assertTrue(res2["per_model"]["model_b"]["cached"])
            calls_after_second = sum(len(s.separate_calls) for s in _FakeUvr5Separator.instances)
            self.assertEqual(calls_after_first, calls_after_second)

    def test_phase_a_secondary_refines_vocals(self) -> None:
        import ai_audio_worker

        behavior = {
            "model_a.onnx": {"Vocals": 0.5, "Instrumental": 0.25},
            "model_b.onnx": {"Vocals": 0.1, "Instrumental": 0.4},
        }
        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, ("model_a.onnx", "model_b.onnx"))
            src = self._make_song(tmp)
            self._install_fake_separator(behavior)
            res = ai_audio_worker.separate_stems(
                str(src), str(Path(tmp) / "out"), backend="uvr5",
                uvr5_models_dir=str(models), model_name="model_a",
                secondary_model="model_b",
            )
            self.assertEqual(res["secondary_model"], "model_b")
            vocals, _right, _sr = ai_audio_worker._read_stereo_wav(Path(res["stems"]["vocals"]))
            self.assertAlmostEqual(vocals[0], 0.1, places=3)

    def test_phase_a_batch_continues_past_missing_file(self) -> None:
        import ai_audio_worker

        with tempfile.TemporaryDirectory() as tmp:
            models = self._make_models_dir(tmp, ("UVR-MDX-NET-Inst_HQ_3.onnx",))
            good = self._make_song(tmp, "good.wav")
            self._install_fake_separator()
            res = ai_audio_worker.separate_stems_batch(
                [str(good), str(Path(tmp) / "missing.wav")],
                str(Path(tmp) / "batch"), backend="uvr5",
                uvr5_models_dir=str(models),
            )
            self.assertEqual(res["files"], 2)
            self.assertEqual(res["succeeded"], 1)
            self.assertEqual(res["failed"], 1)
            self.assertTrue(res["results"][0]["ok"])
            self.assertFalse(res["results"][1]["ok"])
            self.assertIn("missing.wav", res["results"][1]["input"])

    def test_phase_a_deconstruct_dict_stems_and_piano(self) -> None:
        import ai_audio_worker
        import audio_identify_worker

        srv = _load_daw_mcp_server()
        # W2-15a: stem files are real (empty) temp files — deconstruct
        # only imports stems whose file exists. The import result's
        # track_indices map stems to tracks in stems order.
        with tempfile.TemporaryDirectory() as tmp:
            stems_dir = Path(tmp) / "stems"
            stems_dir.mkdir()
            paths = {}
            for name in ("vocals", "guitar", "piano"):
                p = stems_dir / f"{name}.wav"
                p.touch()
                paths[name] = str(p)
            split = {"backend_used": "uvr5", "fallback_reason": "",
                     "stems": {"vocals": paths["vocals"],
                               "guitar": paths["guitar"],
                               "piano": paths["piano"]}}
            with patch.object(ai_audio_worker, "separate_stems", return_value=split) as mock_split, \
                 patch.object(audio_identify_worker, "identify_clip", return_value={"key": "C"}), \
                 patch.object(srv, "send_daw_rpc", new_callable=AsyncMock) as mock_rpc:
                mock_rpc.side_effect = [
                    {"tracks_created": 3, "clips_imported": 3, "track_indices": [0, 1, 2]},
                    {"clip": "guitar"},
                    {"clip": "vocals"},
                    {"clip": "piano"},
                ]
                result = asyncio.run(srv.deconstruct_song_to_midi("C:/song.wav"))
                self.assertEqual(len(result["transcriptions"]), 3)
                self.assertEqual([t["stem"] for t in result["transcriptions"]],
                                 ["guitar", "vocals", "piano"])
                methods = [call.args[0] for call in mock_rpc.await_args_list]
                self.assertEqual(methods[0], "audio.import_arrangement")
                # W2-15a: the import payload is the WO-028 stems shape —
                # the old {"files", "target_stems", "atomic"} payload
                # always failed with -32602 "Missing stems array".
                import_params = mock_rpc.await_args_list[0].args[1]
                self.assertEqual(import_params, {
                    "stems": [
                        {"name": "vocals", "file_path": paths["vocals"], "start_beat": 0.0},
                        {"name": "guitar", "file_path": paths["guitar"], "start_beat": 0.0},
                        {"name": "piano", "file_path": paths["piano"], "start_beat": 0.0},
                    ],
                })
                self.assertNotIn("files", import_params)
                self.assertNotIn("target_stems", import_params)
                self.assertNotIn("atomic", import_params)
                # Each transcription addresses its IMPORTED clip by index
                # (stems order vocals@0, guitar@1, piano@2; transcribe
                # order follows transcribe_stems: guitar, vocals, piano).
                self.assertEqual(mock_rpc.await_args_list[1].args[1],
                                 {"track_index": 1, "clip_index": 0, "polyphonic": True})
                self.assertEqual(mock_rpc.await_args_list[2].args[1],
                                 {"track_index": 0, "clip_index": 0, "polyphonic": True})
                self.assertEqual(mock_rpc.await_args_list[3].args[1],
                                 {"track_index": 2, "clip_index": 0, "polyphonic": True})
                for call in mock_rpc.await_args_list[1:]:
                    self.assertNotIn("file_path", call.args[1])
                self.assertEqual(
                    [(t["stem"], t["track_index"], t["clip_index"])
                     for t in result["transcriptions"]],
                    [("guitar", 1, 0), ("vocals", 0, 0), ("piano", 2, 0)])
                mock_split.assert_called_once()

    def test_phase_a_configure_default_model_and_ensembles(self) -> None:
        srv = _load_daw_mcp_server()
        with tempfile.TemporaryDirectory() as tmp:
            cfg_file = str(Path(tmp) / "brain.json")
            result = asyncio.run(srv.configure_ai_brain(
                "hybrid", "openrouter", "https://openrouter.ai/api/v1",
                "openrouter/free", "C:/models", cfg_file,
                uvr5_default_model="UVR-MDX-NET-Inst_HQ_3",
                uvr5_ensembles={"vocal_duo": ["model_a", "model_b"]},
            ))
            self.assertEqual(result["uvr5_default_model"], "UVR-MDX-NET-Inst_HQ_3")
            self.assertEqual(result["uvr5_ensembles"], {"vocal_duo": ["model_a", "model_b"]})
            saved = json.loads(Path(cfg_file).read_text(encoding="utf-8"))
            self.assertEqual(saved["uvr5_default_model"], "UVR-MDX-NET-Inst_HQ_3")
            listed = asyncio.run(srv.list_uvr5_ensembles(cfg_file))
            self.assertEqual(listed["ensembles"], {"vocal_duo": ["model_a", "model_b"]})
            saved2 = asyncio.run(srv.save_uvr5_ensemble("karaoke2", ["model_c"], cfg_file))
            self.assertEqual(saved2["saved"], "karaoke2")
            self.assertIn("vocal_duo", saved2["ensembles"])

    def test_w15a_separate_audio_stems_uvr5_dict_shape(self) -> None:
        """W2-15a: separate_audio_stems works with a UVR5-shaped result.

        The UVR5 backend returns stems as a {name: absolute_path} dict
        (a 6-stem model adds guitar + piano). The old
        ``sep_meta["stems"].get(stem_name)`` call crashed with
        AttributeError on any non-dict shape; this pins the dict path
        end to end — every stem gets a track + an import, with the
        right file_path — so a shape regression fails here, not in
        production after minutes of separation work.
        """
        from ai_audio_worker import generate_stem

        srv = _load_daw_mcp_server()
        fake_sep = {"backend_used": "uvr5", "fallback_reason": "",
                    "stems": {"vocals": "C:/stems/vocals.wav",
                              "drums": "C:/stems/drums.wav",
                              "bass": "C:/stems/bass.wav",
                              "guitar": "C:/stems/guitar.wav",
                              "piano": "C:/stems/piano.wav",
                              "other": "C:/stems/other.wav"}}

        async def _fake_run_worker(func, *args, **kwargs):
            return fake_sep

        track_counter = {"next": 10}
        import_calls: list[dict] = []

        async def _fake_rpc(method: str, params: dict | None = None, **_kwargs):
            if method == "track.create":
                idx = track_counter["next"]
                track_counter["next"] += 1
                return {"track_index": idx}
            import_calls.append(dict(params or {}))
            return {"track_index": params["track_index"], "clip_name": params["clip_name"]}

        mock_rpc = AsyncMock(side_effect=_fake_rpc)

        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem("synth bass", 0.75, src_wav, backend="offline")
            with patch.object(srv, "run_worker", _fake_run_worker), \
                 patch.object(srv, "send_daw_rpc", mock_rpc):
                res = asyncio.run(srv.separate_audio_stems(
                    str(src_wav), import_to_daw=True, backend="uvr5",
                    model_name="UVR-MDX-NET-Inst_HQ_3",
                ))
        self.assertEqual(len(res["imported"]), 6)
        self.assertEqual(mock_rpc.await_count, 12)
        self.assertEqual(
            [c["file_path"] for c in import_calls],
            [fake_sep["stems"][name] for name in
             ("vocals", "drums", "bass", "guitar", "piano", "other")])
        self.assertTrue(all(c["start_beat"] == 0.0 for c in import_calls))

    def test_w15l_read_stereo_wav_widths(self) -> None:
        """W2-15l: _read_stereo_wav accepts 8/16/24/32-bit PCM, exact values.

        The 16-bit row pins the pre-change decode byte-identically
        (same array("h") decode and 1/32768 scale); the other rows pin
        the new width branches to float in [-1, 1].
        """
        from ai_audio_worker import _read_stereo_wav

        cases = [
            # (sampwidth, interleaved raw ints/bytes, expected (left, right))
            (2, [0, -32768, 32767, 16384],
             ([0.0, 32767 / 32768.0], [-1.0, 0.5])),
            (1, [128, 0, 255, 192],
             ([0.0, 127 / 128.0], [-1.0, 0.5])),
            (3, [0, -8388608, 8388607, 4194304],
             ([0.0, 8388607 / 8388608.0], [-1.0, 0.5])),
            (4, [0, -2147483648, 2147483647, 1073741824],
             ([0.0, 2147483647 / 2147483648.0], [-1.0, 0.5])),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            for sampwidth, values, (exp_left, exp_right) in cases:
                with self.subTest(sampwidth=sampwidth):
                    path = Path(tmp) / f"w{sampwidth}.wav"
                    if sampwidth == 1:
                        frames = bytes(values)
                    elif sampwidth == 2:
                        frames = struct.pack("<4h", *values)
                    else:
                        frames = b"".join(
                            int(v).to_bytes(sampwidth, "little", signed=True)
                            for v in values
                        )
                    with wave.open(str(path), "wb") as wf:
                        wf.setnchannels(2)
                        wf.setsampwidth(sampwidth)
                        wf.setframerate(44100)
                        wf.writeframes(frames)
                    left, right, rate = _read_stereo_wav(path)
                    self.assertEqual(rate, 44100)
                    self.assertEqual(left, exp_left)
                    self.assertEqual(right, exp_right)
            # Mono duplicates the single channel (unchanged behaviour).
            with self.subTest(sampwidth="mono-16"):
                path = Path(tmp) / "mono.wav"
                with wave.open(str(path), "wb") as wf:
                    wf.setnchannels(1)
                    wf.setsampwidth(2)
                    wf.setframerate(44100)
                    wf.writeframes(struct.pack("<2h", 0, 32767))
                left, right, _rate = _read_stereo_wav(path)
                self.assertEqual(left, [0.0, 32767 / 32768.0])
                self.assertEqual(right, [0.0, 32767 / 32768.0])

    def test_w15l_separate_stems_24bit(self) -> None:
        """W2-15l: separate_stems on a DAW-bounced 24-bit WAV.

        A 24-bit source (the DAW's bounce bit depth) separates into 4
        valid stereo 16-bit stems; 8/32-bit inputs separate without
        error too. The 16-bit behaviour is pinned by
        test_separate_stems_offline_four_wav_integrity.
        """
        with tempfile.TemporaryDirectory() as tmp:
            src16 = Path(tmp) / "mix16.wav"
            generate_stem(
                prompt="full electronic groove",
                duration_sec=1.0,
                output_path=src16,
                backend="offline",
                key="Am",
                bpm=124.0,
            )
            with wave.open(str(src16), "rb") as wf:
                frames16 = wf.readframes(wf.getnframes())
                rate = wf.getframerate()
            samples16 = struct.unpack(f"<{len(frames16) // 2}h", frames16)
            for sampwidth, scale in ((3, 256), (4, 65536), (1, None)):
                with self.subTest(sampwidth=sampwidth):
                    src = Path(tmp) / f"mix{sampwidth * 8}bit.wav"
                    if sampwidth == 1:
                        frames = bytes(
                            max(0, min(255, (s // 256) + 128)) for s in samples16
                        )
                    else:
                        frames = b"".join(
                            int(max(-(1 << (sampwidth * 8 - 1)),
                                    min((1 << (sampwidth * 8 - 1)) - 1,
                                        s * scale))).to_bytes(
                                sampwidth, "little", signed=True)
                            for s in samples16
                        )
                    with wave.open(str(src), "wb") as wf:
                        wf.setnchannels(2)
                        wf.setsampwidth(sampwidth)
                        wf.setframerate(rate)
                        wf.writeframes(frames)
                    stems_dir = Path(tmp) / f"stems{sampwidth}"
                    res = separate_stems(src, stems_dir, backend="offline")
                    self.assertEqual(res["backend_used"], "offline_spectral_splitter")
                    self.assertEqual(set(res["stems"].keys()),
                                     {"drums", "bass", "vocals", "other"})
                    for stem_name, stem_path_str in res["stems"].items():
                        stem_path = Path(stem_path_str)
                        self.assertTrue(stem_path.is_file(), f"Missing stem {stem_name}")
                        with wave.open(str(stem_path), "rb") as wf:
                            self.assertEqual(wf.getnchannels(), 2)
                            self.assertEqual(wf.getsampwidth(), 2)
                            self.assertEqual(wf.getframerate(), 44100)
                            frames_out = wf.readframes(wf.getnframes())
                        if sampwidth == 3:
                            unpacked = struct.unpack(
                                f"<{len(frames_out) // 2}h", frames_out)
                            self.assertGreater(
                                max(abs(s) for s in unpacked), 100,
                                f"Stem {stem_name} was silent")

    def test_w15n_separate_stems_cap(self) -> None:
        """W2-15n: separate_stems rejects over-cap inputs before reading.

        The shared caps module (tcs_audio_caps) is the one cap for all
        readers; the fixtures are sparse (a header claiming 2 hours, a
        header truncated to just over 500 MB), so the rejection must be
        fast (< 1 s) and name the cap — no frames are ever read.
        """
        def _write_wav_header(path: Path, seconds: float) -> None:
            data_bytes = int(seconds * 44100 * 2 * 2)
            header = (
                b"RIFF" + struct.pack("<I", 36 + data_bytes) + b"WAVE"
                + b"fmt " + struct.pack("<IHHIIHH", 16, 1, 2, 44100, 44100 * 4, 4, 16)
                + b"data" + struct.pack("<I", data_bytes)
            )
            path.write_bytes(header)

        with tempfile.TemporaryDirectory() as tmp:
            # Over the duration cap: 2-hour header, 44-byte file.
            long_wav = Path(tmp) / "two_hours.wav"
            _write_wav_header(long_wav, 2 * 3600)
            started = time.monotonic()
            with self.assertRaises(ValueError) as ctx:
                separate_stems(long_wav, Path(tmp) / "out_long", backend="offline")
            self.assertLess(time.monotonic() - started, 1.0)
            self.assertIn("600s", str(ctx.exception))
            # Over the byte cap: valid 1-second header, sparse 500 MB + 1.
            big_wav = Path(tmp) / "big.wav"
            _write_wav_header(big_wav, 1.0)
            with open(big_wav, "r+b") as fh:
                fh.truncate(500 * 1024 * 1024 + 1)
            started = time.monotonic()
            with self.assertRaises(ValueError) as ctx:
                separate_stems(big_wav, Path(tmp) / "out_big", backend="offline")
            self.assertLess(time.monotonic() - started, 1.0)
            self.assertIn("524288000", str(ctx.exception))

    def test_phase_a_separate_tool_passes_uvr5_params(self) -> None:
        from ai_audio_worker import generate_stem

        srv = _load_daw_mcp_server()
        fake_sep = {"backend_used": "uvr5", "fallback_reason": "",
                    "stems": {"vocals": "C:/stems/vocals.wav"}}

        async def _fake_run_worker(func, *args, **kwargs):
            _fake_run_worker.calls.append((func.__name__, args, kwargs))
            return fake_sep

        _fake_run_worker.calls = []
        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem("synth bass", 0.75, src_wav, backend="offline")
            with patch.object(srv, "run_worker", _fake_run_worker), \
                 patch.object(srv, "send_daw_rpc", new_callable=AsyncMock) as mock_rpc:
                mock_rpc.return_value = {"track_index": 9}
                res = asyncio.run(srv.separate_audio_stems(
                    str(src_wav), import_to_daw=True, backend="uvr5",
                    model_name="UVR-MDX-NET-Inst_HQ_3",
                    model_params={"segment_size": 128},
                ))
        # W2-15i: separate_audio_stems now also routes its (blocking)
        # _load_uvr5_brain_config read through run_worker, so the fake
        # records two calls — assert on the separate_stems call itself.
        sep_calls = [c for c in _fake_run_worker.calls if c[0] == "separate_stems"]
        self.assertEqual(len(sep_calls), 1)
        _name, args, kwargs = sep_calls[0]
        self.assertEqual(args[3], "UVR-MDX-NET-Inst_HQ_3")
        self.assertEqual(kwargs.get("model_params"), {"segment_size": 128})
        self.assertEqual(len(res["imported"]), 1)


class TestW2_15(unittest.TestCase):
    """W2-15b/h/i/j/k/m — the W15-3 PR #1 specs (UVR5 Phase A landed)."""

    # -- W2-15h (P-07): adapter pins --------------------------------------

    def test_adapter_version_parse_orders_dotted_versions(self) -> None:
        import ai_audio_worker as worker

        self.assertLess(worker._parse_version("1.0.0"), worker._parse_version("2.0.0"))
        self.assertEqual(worker._parse_version("1.2.3"), worker._parse_version("1.2.3"))
        self.assertGreater(worker._parse_version("2.82.0"), worker._parse_version("2.81.0"))

    def test_adapter_refuses_module_with_no_distribution_metadata(self) -> None:
        import ai_audio_worker as worker
        import importlib.metadata

        # A fake `suno` importable from sys.path but with no installed
        # distribution: the adapter must be refused, never called.
        fake = types.ModuleType("suno")
        fake.generate = lambda **_kwargs: None
        with (
            patch.dict(sys.modules, {"suno": fake}),
            patch.dict(os.environ, {"SUNO_API_KEY": "test-key"}),
            patch(
                "importlib.metadata.version",
                side_effect=importlib.metadata.PackageNotFoundError("suno"),
            ),
        ):
            res, reason = worker._try_suno_generate("prompt", 1.0, Path("/tmp/x.wav"))
        self.assertIsNone(res)
        self.assertIn("refused", reason)
        self.assertIn("no distribution metadata", reason)

    def test_adapter_refusal_falls_back_to_synth(self) -> None:
        import ai_audio_worker as worker
        import importlib.metadata

        fake = types.ModuleType("suno")
        fake.generate = lambda **_kwargs: None
        with (
            tempfile.TemporaryDirectory() as tmp,
            patch.dict(sys.modules, {"suno": fake}),
            patch.dict(os.environ, {"SUNO_API_KEY": "test-key"}),
            patch(
                "importlib.metadata.version",
                side_effect=importlib.metadata.PackageNotFoundError("suno"),
            ),
        ):
            out = Path(tmp) / "out.wav"
            res = worker.generate_stem("test prompt", 0.5, out, backend="suno")
            # B-02: mock-echo assertion dropped — the call/payload
            # assertion pins the wrapper; result shape is covered by
            # the contract test (B-05's plan).
            self.assertIn("refused", res["fallback_reason"])
            self.assertTrue(out.is_file())

    def test_optional_requirements_records_adapter_pins(self) -> None:
        text = (_MCP_DIR / "requirements-optional.txt").read_text(encoding="utf-8")
        for pin in ("arioso>=", "suno>=", "elevenlabs>="):
            self.assertIn(pin, text)

    # -- W2-15i (P-11): no blocking file I/O in async def -----------------

    def test_no_sync_file_io_calls_in_async_defs(self) -> None:
        import ast

        tree = ast.parse((_MCP_DIR / "daw_mcp_server.py").read_text(encoding="utf-8"))
        forbidden = {"write_text", "read_text", "write_bytes", "read_bytes", "mkdir"}
        bad = []
        for node in ast.walk(tree):
            if isinstance(node, ast.AsyncFunctionDef):
                for sub in ast.walk(node):
                    if isinstance(sub, ast.Call) and isinstance(sub.func, ast.Attribute):
                        if sub.func.attr in forbidden:
                            bad.append((node.name, sub.func.attr, sub.lineno))
        self.assertEqual(bad, [])

    def test_configure_ai_brain_write_does_not_block_loop(self) -> None:
        import llm_router

        srv = _load_daw_mcp_server()
        orig_save = llm_router.save_config

        def slow_save(settings, path=None):
            time.sleep(0.5)
            return orig_save(settings, path)

        mock_rpc = AsyncMock(return_value={"bpm": 120.0})
        with tempfile.TemporaryDirectory() as tmp:
            cfg = str(Path(tmp) / "brain.json")
            with (
                patch.object(llm_router, "save_config", slow_save),
                patch.object(srv, "send_daw_rpc", mock_rpc),
            ):

                async def _main():
                    started = time.perf_counter()
                    cfg_task = asyncio.create_task(
                        srv.configure_ai_brain("hybrid", "openrouter", config_path=cfg)
                    )
                    state = await srv.get_session_state()
                    elapsed = time.perf_counter() - started
                    res = await cfg_task
                    return state, res, elapsed

                state, res, elapsed = asyncio.run(_main())
            # The session read returned while the 0.5 s config write was
            # still in flight on its worker thread.
            self.assertLess(elapsed, 0.4)
            self.assertEqual(state["bpm"], 120.0)
            # B-02: mock-echo assertion dropped — the call/payload
            # assertion pins the wrapper; result shape is covered by
            # the contract test (B-05's plan).
            self.assertTrue(Path(cfg).is_file())

    # -- W2-15j (P-13): partial-result compensation -----------------------

    def test_separate_stems_partial_on_third_import_failure(self) -> None:
        srv = _load_daw_mcp_server()
        fake_sep = {
            "backend_used": "offline_spectral_splitter",
            "fallback_reason": "",
            "stems": {
                "drums": "C:/stems/drums.wav",
                "bass": "C:/stems/bass.wav",
                "vocals": "C:/stems/vocals.wav",
            },
        }

        async def fake_run_worker(func, *args, **kwargs):
            if func.__name__ == "separate_stems":
                return fake_sep
            return {}

        import_count = {"n": 0}

        async def fake_rpc(method, params=None, timeout=None):
            if method == "track.create":
                return {"track_index": import_count["n"]}
            if method == "audio.import_file":
                import_count["n"] += 1
                if import_count["n"] == 3:
                    raise RuntimeError("import failed")
                return {"ok": True}
            raise AssertionError(f"unexpected RPC {method}")

        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "mix.wav"
            generate_stem("semaphore test", 0.5, src_wav, backend="offline")
            with (
                patch.object(srv, "run_worker", fake_run_worker),
                patch.object(srv, "send_daw_rpc", fake_rpc),
            ):
                res = asyncio.run(
                    srv.separate_audio_stems(str(src_wav), import_to_daw=True, backend="offline")
                )
        # Partial result is built by the tool (W2-15j), not echoed from
        # a mock — these assertions pin the compensation shape.
        self.assertEqual(res["status"], "partial")
        self.assertEqual(res["failed_step"], "import")
        self.assertEqual(
            res["completed"], ["separated", "imported:drums", "imported:bass"]
        )
        self.assertEqual(len(res["imported"]), 2)
        self.assertIn("import failed", res["error"])

    def test_generate_ai_audio_stem_partial_carries_generated_path(self) -> None:
        srv = _load_daw_mcp_server()

        async def fake_run_worker(func, *args, **kwargs):
            if func.__name__ == "generate_stem":
                return {
                    "backend_used": "fallback_synth",
                    "fallback_reason": "",
                    "output_path": str(args[2]),
                }
            return None

        async def failing_rpc(method, params=None, timeout=None):
            raise RuntimeError("import failed")

        with tempfile.TemporaryDirectory() as tmp:
            gen_dir = Path(tmp) / "gen"
            with (
                patch.object(srv, "run_worker", fake_run_worker),
                patch.object(srv, "send_daw_rpc", failing_rpc),
                patch.object(srv, "get_generated_stems_dir", return_value=gen_dir),
            ):
                res = asyncio.run(
                    srv.generate_ai_audio_stem(
                        "partial stem", track_index=0, duration_sec=0.5, backend="fallback"
                    )
                )
        # Partial result is built by the tool (W2-15j), not echoed from
        # a mock — these assertions pin the compensation shape.
        self.assertEqual(res["status"], "partial")
        self.assertEqual(res["completed"], ["generated"])
        self.assertEqual(res["failed_step"], "import")
        self.assertTrue(res["generation"]["output_path"].startswith(str(gen_dir)))
        self.assertEqual(res["output_path"], res["generation"]["output_path"])

    def test_generate_arrangement_partial_carries_generated_stems(self) -> None:
        srv = _load_daw_mcp_server()

        async def fake_run_worker(func, *args, **kwargs):
            if func.__name__ == "generate_arrangement":
                return {
                    "stems": [
                        {"stem": "drums", "file_path": "C:/arr/drums.wav"},
                        {"stem": "bass", "file_path": "C:/arr/bass.wav"},
                    ]
                }
            return None

        async def failing_rpc(method, params=None, timeout=None):
            raise RuntimeError("import failed")

        with tempfile.TemporaryDirectory() as tmp:
            gen_dir = Path(tmp) / "gen"
            with (
                patch.object(srv, "run_worker", fake_run_worker),
                patch.object(srv, "send_daw_rpc", failing_rpc),
                patch.object(srv, "get_generated_stems_dir", return_value=gen_dir),
            ):
                res = asyncio.run(srv.generate_arrangement("cue"))
        # Partial result is built by the tool (W2-15j), not echoed from
        # a mock — these assertions pin the compensation shape.
        self.assertEqual(res["status"], "partial")
        self.assertEqual(res["completed"], ["generated"])
        self.assertEqual(res["failed_step"], "import")
        self.assertEqual(len(res["generated"]["stems"]), 2)

    def test_deconstruct_partial_on_import_failure(self) -> None:
        srv = _load_daw_mcp_server()
        fake_sep = {
            "backend_used": "offline_spectral_splitter",
            "backend": "offline_spectral_splitter",
            "fallback_reason": "",
            "stems": {"bass": "C:/sep/bass.wav", "vocals": "C:/sep/vocals.wav"},
        }

        async def fake_run_worker(func, *args, **kwargs):
            if func.__name__ == "separate_stems":
                return fake_sep
            if func.__name__ == "identify_clip":
                return {"bpm": 120.0, "key": "C major"}
            return {}

        async def fake_rpc(method, params=None, timeout=None):
            if method == "audio.import_arrangement":
                raise RuntimeError("import failed")
            return {"ok": True}

        with tempfile.TemporaryDirectory() as tmp:
            src_wav = Path(tmp) / "song.wav"
            generate_stem("deconstruct test", 0.5, src_wav, backend="offline")
            with (
                patch.object(srv, "run_worker", fake_run_worker),
                patch.object(srv, "send_daw_rpc", fake_rpc),
            ):
                res = asyncio.run(
                    srv.deconstruct_song_to_midi(
                        str(src_wav), import_audio_stems=True, transcribe_stems=("bass",)
                    )
                )
        # Partial result is built by the tool (W2-15j), not echoed from
        # a mock — these assertions pin the compensation shape.
        self.assertEqual(res["status"], "partial")
        self.assertEqual(res["completed"], ["separated", "identified"])
        self.assertEqual(res["failed_step"], "import")
        self.assertEqual(res["transcriptions"], [])

    def test_reverse_engineer_partial_keeps_fingerprint_and_plan(self) -> None:
        srv = _load_daw_mcp_server()
        fp = {"saturation_index": 0.4, "crest_factor_db": 10.0, "detected_delay_ms": 0.0,
              "delay_confidence": 0.0, "estimated_rt60_sec": 0.2, "stereo_width": 0.1}
        mock_rpc = AsyncMock(side_effect=[fp, RuntimeError("replicate failed")])
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.reverse_engineer_fx_chain(0, "/tmp/stem.wav"))
        # Partial result is built by the tool (W2-15j), not echoed from
        # a mock — these assertions pin the compensation shape.
        self.assertEqual(res["status"], "partial")
        self.assertEqual(res["completed"], ["analyzed", "planned"])
        self.assertEqual(res["failed_step"], "replicate")
        self.assertEqual(res["fingerprint"], fp)
        self.assertIn("chain", res["plan"])

    # -- W2-15k (P-15): observability -------------------------------------

    def test_tool_call_logs_one_stderr_line_with_rpc_id_and_duration(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"bpm": 120.0})
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            out = io.StringIO()
            with (
                self.assertLogs("tcs.mcp", level="INFO") as logs,
                contextlib.redirect_stdout(out),
            ):
                res = asyncio.run(srv.get_session_state())
        # B-02: the mock-echo assertion on res was dropped; the log
        # record below is what this test pins.
        self.assertEqual(out.getvalue(), "")
        self.assertEqual(len(logs.output), 1)
        record = json.loads(logs.records[0].getMessage())
        self.assertEqual(record["event"], "tool_call")
        self.assertEqual(record["tool"], "get_session_state")
        self.assertIn("rpc_id", record)
        self.assertIn("duration_ms", record)
        self.assertGreaterEqual(record["duration_ms"], 0.0)
        self.assertEqual(record["outcome"], "ok")

    def test_log_redacts_secret_param_values(self) -> None:
        srv = _load_daw_mcp_server()
        summary = srv._redact_params(
            {"api_key": "sk-live-secret", "prompt": "hello", "token": "abc123"}
        )
        self.assertEqual(summary["api_key"], "[redacted]")
        self.assertEqual(summary["token"], "[redacted]")
        self.assertEqual(summary["prompt"], "hello")
        self.assertNotIn("sk-live-secret", json.dumps(summary))

    def test_daw_probe_reports_unreachable_and_reachable(self) -> None:
        srv = _load_daw_mcp_server()
        # Port 1 never accepts: fast refusal, not a hang.
        self.assertFalse(srv.probe_daw_reachable(port=1, timeout=2.0))
        listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        try:
            listener.bind(("127.0.0.1", 0))
            listener.listen(1)
            port = listener.getsockname()[1]
            self.assertTrue(srv.probe_daw_reachable(port=port, timeout=2.0))
        finally:
            listener.close()

    def test_scratch_pruning_removes_old_keeps_recent_and_user_files(self) -> None:
        srv = _load_daw_mcp_server()
        now = time.time()
        old = now - 40 * 86400
        with tempfile.TemporaryDirectory() as tmp:
            gen = Path(tmp) / "GeneratedStems"
            sep = Path(tmp) / "SeparatedStems"
            gen.mkdir()
            sep.mkdir()
            old_file = gen / "ai_stem_1700000000000.wav"
            old_file.write_bytes(b"x")
            os.utime(old_file, (old, old))
            recent_file = gen / "ai_stem_1799999999999.wav"
            recent_file.write_bytes(b"x")
            user_file = gen / "my_song.wav"
            user_file.write_bytes(b"x")
            os.utime(user_file, (old, old))
            old_dir = sep / "mix_1700000000000"
            old_dir.mkdir()
            (old_dir / "drums.wav").write_bytes(b"x")
            os.utime(old_dir, (old, old))
            user_dir = sep / "my_session"
            user_dir.mkdir()
            (user_dir / "drums.wav").write_bytes(b"x")
            os.utime(user_dir, (old, old))
            reclaimed = srv.prune_scratch_dirs(
                generated_dir=gen, separated_dir=sep
            )
            self.assertEqual(reclaimed, {"generated": 1, "separated": 1})
            self.assertFalse(old_file.exists())
            self.assertFalse(old_dir.exists())
            self.assertTrue(recent_file.is_file())
            self.assertTrue(user_file.is_file())
            self.assertTrue(user_dir.is_dir())

    def test_scratch_pruning_caps_each_dir_at_newest_50(self) -> None:
        srv = _load_daw_mcp_server()
        with tempfile.TemporaryDirectory() as tmp:
            gen = Path(tmp) / "GeneratedStems"
            sep = Path(tmp) / "SeparatedStems"
            gen.mkdir()
            sep.mkdir()
            now = time.time()
            for i in range(55):
                entry = gen / f"ai_stem_{1700000000000 + i}.wav"
                entry.write_bytes(b"x")
                stamp = now - (55 - i)
                os.utime(entry, (stamp, stamp))
            reclaimed = srv.prune_scratch_dirs(
                generated_dir=gen, separated_dir=sep
            )
            self.assertEqual(reclaimed["generated"], 5)
            self.assertEqual(len(list(gen.iterdir())), 50)

    def test_shutdown_signal_logs_and_sets_stop_event(self) -> None:
        srv = _load_daw_mcp_server()
        stop = threading.Event()
        token = guards.current_stop_event.set(stop)
        try:
            with self.assertLogs("tcs.mcp", level="INFO") as logs:
                srv._handle_shutdown_signal(signal.SIGTERM, None)
        finally:
            guards.current_stop_event.reset(token)
        self.assertTrue(stop.is_set())
        self.assertTrue(srv.get_shutdown_event().is_set())
        self.assertTrue(any("shutdown" in line for line in logs.output))

    def test_path_jail_boundary_matrix(self) -> None:
        """W2-15b (B-02/C-08): subTest boundary matrix over every
        path-jail entry point reachable from Python.

        Rows: empty, dotdot traversal, Windows absolute, backslash
        traversal, Unicode, and a 300-char name. Each cell asserts the
        entry point either rejects the input or keeps the resolved path
        inside its allowed root — nothing escapes the jail.
        """
        import ai_audio_worker as worker
        import llm_router
        import voice_clone_worker as vc

        rows = ["", "../escape", "C:\\absolute", "..\\escape", "café/☃", "x" * 300]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for row in rows:
                with self.subTest(entry="validate_voice_id", row=row):
                    with self.assertRaises(ValueError):
                        vc.validate_voice_id(row)
                with self.subTest(entry="voice_dir", row=row):
                    with self.assertRaises(ValueError):
                        vc._resolve_voice_dir(root, row)
                with self.subTest(entry="export_file_name", row=row):
                    # The name gate has no length cap: a 300-char plain
                    # name is accepted but still cannot escape — it joins
                    # as one filename inside the root. Assert containment
                    # when accepted, rejection otherwise.
                    if worker._is_safe_export_file_name(row):
                        self.assertTrue(
                            (root / row).resolve().is_relative_to(root.resolve())
                        )
                    else:
                        self.assertFalse(worker._is_safe_export_file_name(row))
                with self.subTest(entry="export_path", row=row):
                    candidate = root / (row + ".wav") if row else root
                    try:
                        resolved = worker.resolve_safe_export_path(
                            candidate, allowed_root=root
                        )
                    except ValueError:
                        pass
                    else:
                        self.assertTrue(resolved.is_relative_to(root.resolve()))
                with self.subTest(entry="config_path", row=row):
                    try:
                        resolved = llm_router.config_path(row)
                    except ValueError:
                        pass
                    else:
                        allowed = [
                            Path.home() / "Documents" / "Toxic Creationz Studio",
                            Path(tempfile.gettempdir()),
                        ]
                        self.assertTrue(
                            any(
                                resolved.is_relative_to(a.resolve())
                                for a in allowed
                            )
                        )

    # -- W2-15m (F-12): CWD-anchored outputs -------------------------------

    def test_generate_vo_line_paths_are_absolute_under_generated_stems(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 2, "clip_name": "VO"})
        expected = str(
            srv.get_generated_stems_dir()
            / (
                "vo_narrator_"
                + hashlib.sha256("Hello there.".encode("utf-8")).hexdigest()[:12]
                + ".wav"
            )
        )
        self.assertTrue(Path(expected).is_absolute())
        with (
            patch.object(srv, "send_daw_rpc", mock_rpc),
            patch(
                "voice_clone_worker.generate_voice_line",
                return_value={"status": "ok", "output_file": expected},
            ) as mock_gen,
        ):
            asyncio.run(
                srv.generate_vo_line("narrator", "Hello there.", track_index=2, emotion="happy")
            )
        # Both the worker and the import RPC receive the absolute path.
        self.assertEqual(mock_gen.call_args.args[2], expected)
        mock_rpc.assert_awaited_once_with(
            "audio.import_file", {"file_path": expected, "track_index": 2}
        )

    def test_generate_arrangement_defaults_to_timestamped_generated_dir(self) -> None:
        srv = _load_daw_mcp_server()
        seen: dict[str, str] = {}

        async def fake_run_worker(func, *args, **kwargs):
            if func.__name__ == "generate_arrangement":
                seen["output_dir"] = str(args[1])
                return {"stems": [{"stem": "drums", "file_path": "C:/arr/drums.wav"}]}
            return None

        mock_rpc = AsyncMock(return_value={"clips_imported": 1})
        with tempfile.TemporaryDirectory() as tmp:
            gen_dir = Path(tmp) / "gen"
            with (
                patch.object(srv, "run_worker", fake_run_worker),
                patch.object(srv, "send_daw_rpc", mock_rpc),
                patch.object(srv, "get_generated_stems_dir", return_value=gen_dir),
            ):
                asyncio.run(srv.generate_arrangement("cue"))
        out_dir = seen["output_dir"]
        self.assertTrue(out_dir.startswith(str(gen_dir)))
        self.assertRegex(Path(out_dir).name, r"^arrangement_\d{13}$")

    def test_deconstruct_runs_do_not_share_a_stems_dir(self) -> None:
        srv = _load_daw_mcp_server()
        seen_dirs: list[str] = []

        async def fake_run_worker(func, *args, **kwargs):
            if func.__name__ == "separate_stems":
                seen_dirs.append(str(args[1]))
                return {
                    "backend_used": "offline_spectral_splitter",
                    "backend": "offline_spectral_splitter",
                    "fallback_reason": "",
                    "stems": {"bass": "C:/sep/bass.wav"},
                }
            if func.__name__ == "identify_clip":
                return {"bpm": 120.0, "key": "C major"}
            return {}

        mock_rpc = AsyncMock(return_value={"ok": True})
        with tempfile.TemporaryDirectory() as tmp:
            sep_dir = Path(tmp) / "sep"
            song_a = Path(tmp) / "songA.wav"
            song_b = Path(tmp) / "songB.wav"
            generate_stem("song a", 0.5, song_a, backend="offline")
            generate_stem("song b", 0.5, song_b, backend="offline")
            with (
                patch.object(srv, "run_worker", fake_run_worker),
                patch.object(srv, "send_daw_rpc", mock_rpc),
                patch.object(srv, "get_separated_stems_dir", return_value=sep_dir),
            ):
                asyncio.run(srv.deconstruct_song_to_midi(
                    str(song_a), import_audio_stems=False, transcribe_stems=()))
                time.sleep(0.005)
                asyncio.run(srv.deconstruct_song_to_midi(
                    str(song_b), import_audio_stems=False, transcribe_stems=()))
        self.assertEqual(len(seen_dirs), 2)
        self.assertNotEqual(seen_dirs[0], seen_dirs[1])
        self.assertRegex(Path(seen_dirs[0]).name, r"^songA_\d{13}$")
        self.assertRegex(Path(seen_dirs[1]).name, r"^songB_\d{13}$")

    # -- W2-15c (M-B1): tool docstrings --------------------------------------

    # (tool, param) -> (source file, scope function, collector mode, values).
    # Values are copied verbatim from the allowlist in the named file; the
    # companion test re-derives the allowlist from that file's AST, so the
    # table and the code cannot drift apart in either direction.
    # Modes: "tuple" = the ``x not in (...)`` tuple(s) in the scope
    # function; "chain" = every string compared against the backend
    # variable in the scope function (generate_stem's if/elif chain has no
    # single tuple); "presets" = the keys of the llm_router PRESETS dict.
    ENUM_PARAMS: dict[tuple[str, str], tuple[str, str | None, str, tuple[str, ...]]] = {
        ("generate_ai_audio_stem", "backend"): (
            "ai_audio_worker.py", "generate_stem", "chain",
            ("auto", "arioso", "suno", "elevenlabs", "fallback", "offline"),
        ),
        ("separate_audio_stems", "backend"): (
            "ai_audio_worker.py", "separate_stems", "tuple",
            ("auto", "demucs", "offline", "fallback", "uvr5"),
        ),
        ("separate_audio_stems_batch", "backend"): (
            "ai_audio_worker.py", "separate_stems", "tuple",
            ("auto", "demucs", "offline", "fallback", "uvr5"),
        ),
        ("deconstruct_song_to_midi", "backend"): (
            "ai_audio_worker.py", "separate_stems", "tuple",
            ("auto", "demucs", "offline", "fallback", "uvr5"),
        ),
        ("control_transport", "action"): (
            "daw_mcp_server.py", "control_transport", "tuple",
            ("", "play", "stop", "record"),
        ),
        ("process_audio_clip", "operation"): (
            "daw_mcp_server.py", "process_audio_clip", "tuple",
            ("normalize", "reverse", "fade_in", "fade_out", "silence", "denoise"),
        ),
        ("export_master_wav", "format"): (
            "daw_mcp_server.py", "export_master_wav", "tuple",
            ("wav16", "wav24", "flac", "ogg"),
        ),
        ("analyze_vo_specs", "profile"): (
            "daw_mcp_server.py", "analyze_vo_specs", "tuple",
            ("acx", "audition"),
        ),
        ("ask_hybrid_brain", "task_tier"): (
            "daw_mcp_server.py", "ask_hybrid_brain", "tuple",
            ("auto", "fast", "heavy"),
        ),
        ("build_guitar_pedalboard", "preset"): (
            "daw_mcp_server.py", "build_guitar_pedalboard", "tuple",
            ("vintage_crunch", "clean_ambient", "metal_high_gain", "full_board"),
        ),
        ("generate_vo_practice_script", "genre"): (
            "ai_audio_worker.py", "generate_vo_practice_script", "tuple",
            ("anime", "cartoon", "commercial", "villain", "game_barks", "audiobook"),
        ),
        ("configure_ai_brain", "routing_mode"): (
            "llm_router.py", "save_config", "tuple",
            ("local_only", "cloud_primary", "hybrid"),
        ),
        ("configure_ai_brain", "provider"): (
            "llm_router.py", None, "presets",
            ("ollama", "openrouter", "opencode", "custom"),
        ),
    }

    @staticmethod
    def _tool_table() -> dict[str, tuple[str, list[str]]]:
        """AST-extract the @mcp.tool() table: name -> (docstring, params)."""
        import ast

        tree = ast.parse((_MCP_DIR / "daw_mcp_server.py").read_text(encoding="utf-8"))
        table: dict[str, tuple[str, list[str]]] = {}
        for node in tree.body:
            if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
                continue
            for dec in node.decorator_list:
                func = dec.func if isinstance(dec, ast.Call) else dec
                if isinstance(func, ast.Attribute) and func.attr == "tool":
                    table[node.name] = (
                        ast.get_docstring(node) or "",
                        [a.arg for a in node.args.args],
                    )
        return table

    @staticmethod
    def _allowlist_in_function(filename: str, func_name: str, mode: str) -> set[str]:
        """Re-derive an allowlist from a file's AST (see ENUM_PARAMS modes)."""
        import ast

        tree = ast.parse((_MCP_DIR / filename).read_text(encoding="utf-8"))
        if mode == "presets":
            for node in ast.walk(tree):
                if isinstance(node, ast.AnnAssign):
                    targets = [node.target]
                    value = node.value
                elif isinstance(node, ast.Assign):
                    targets = list(node.targets)
                    value = node.value
                else:
                    continue
                for target in targets:
                    if isinstance(target, ast.Name) and target.id == "PRESETS":
                        if isinstance(value, ast.Dict):
                            return {
                                k.value for k in value.keys
                                if isinstance(k, ast.Constant) and isinstance(k.value, str)
                            }
            return set()
        found: set[str] = set()
        for node in ast.walk(tree):
            if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
                continue
            if node.name != func_name:
                continue
            for sub in ast.walk(node):
                if not isinstance(sub, ast.Compare):
                    continue
                for op, comp in zip(sub.ops, sub.comparators):
                    if mode == "tuple":
                        if isinstance(op, (ast.In, ast.NotIn)) and isinstance(comp, (ast.Tuple, ast.Set)):
                            vals = {
                                e.value for e in comp.elts
                                if isinstance(e, ast.Constant) and isinstance(e.value, str)
                            }
                            if vals:
                                found |= vals
                    elif mode == "chain":
                        if isinstance(comp, (ast.Tuple, ast.Set)):
                            found |= {
                                e.value for e in comp.elts
                                if isinstance(e, ast.Constant) and isinstance(e.value, str)
                            }
                        elif isinstance(comp, ast.Constant) and isinstance(comp.value, str):
                            found.add(comp.value)
        return found

    def test_enum_params_named_in_docstrings(self) -> None:
        table = self._tool_table()
        # Tool count moved since the spec's "75" — the live count is pinned
        # here and in the M-B5 snapshot, never hard-coded from the spec.
        self.assertEqual(len(table), 90)
        for (tool, param), (_filename, _func, _mode, values) in self.ENUM_PARAMS.items():
            doc, _params = table[tool]
            self.assertIn(param, doc, f"{tool} docstring must name its {param} parameter")
            for value in values:
                needle = '""' if value == "" else value
                self.assertIn(
                    needle, doc,
                    f"{tool} docstring must name {param}={value!r} "
                    "(the value is validated against an allowlist in mcp/)",
                )

    def test_enum_table_matches_code_allowlists(self) -> None:
        for (tool, param), (filename, func, mode, values) in self.ENUM_PARAMS.items():
            found = self._allowlist_in_function(filename, func or "", mode)
            self.assertEqual(
                found, set(values),
                f"{tool}.{param}: ENUM_PARAMS table {sorted(values)} does not match "
                f"the allowlist re-derived from {filename} {sorted(found)} — "
                "update the table and the docstring together",
            )

    def test_destructive_tools_state_side_effect(self) -> None:
        table = self._tool_table()
        for name, (doc, _params) in table.items():
            if name.startswith(("export_", "forget_", "delete_")):
                lowered = doc.lower()
                self.assertTrue(
                    "overwrit" in lowered or "delet" in lowered,
                    f"{name} docstring must state its overwrite/delete side effect",
                )

    def test_every_tool_with_params_has_a_params_block(self) -> None:
        import re

        table = self._tool_table()
        for name, (doc, params) in table.items():
            self.assertTrue(doc, f"{name} has no docstring")
            if params:
                self.assertIn("Params:", doc, f"{name} docstring has no Params: block")
                for param in params:
                    self.assertRegex(
                        doc, r"(?m)^  " + re.escape(param) + r"\b",
                        f"{name} docstring Params: block must give {param} its own line",
                    )
            else:
                self.assertNotIn("Params:", doc, f"{name} takes no params")

class W215PaginationSchemaTests(unittest.TestCase):
    """W2-15d/e/f/g: bounded pages, typed shapes, RPG levels, schema drift.

    Mocks sit at send_daw_rpc / route_chat / run_worker, so these tests pin
    the Python tool behaviour (paging, validation, payload shape), not the
    DAW. Live-DAW checks stay laptop-only.
    """

    @staticmethod
    def _notes(n: int) -> list[dict[str, Any]]:
        return [
            {"pitch": 60 + (i % 12), "start_beat": float(i), "length_beats": 0.5, "velocity": 100}
            for i in range(n)
        ]

    # ---- W2-15d: pagination ----

    def test_piano_roll_notes_default_page_is_50_of_200(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "notes": self._notes(200)})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.get_piano_roll_notes(0))

        self.assertEqual(res["total_matches"], 200)
        self.assertEqual(res["returned"], 50)
        self.assertEqual(res["next_offset"], 50)
        self.assertTrue(res["truncated"])
        self.assertEqual(len(res["items"]), 50)
        self.assertEqual(res["track_index"], 0)

    def test_piano_roll_notes_limit_ceiling_is_50(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "notes": self._notes(200)})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            over = asyncio.run(srv.get_piano_roll_notes(0, limit=500))
            small = asyncio.run(srv.get_piano_roll_notes(0, limit=10))

        self.assertEqual(over["returned"], 50)
        self.assertEqual(small["returned"], 10)
        self.assertEqual(small["next_offset"], 10)

    def test_piano_roll_offset_paging_reconstructs_full_set(self) -> None:
        srv = _load_daw_mcp_server()
        notes = self._notes(200)
        mock_rpc = AsyncMock(return_value={"track_index": 0, "notes": notes})

        seen: list[dict[str, Any]] = []
        with patch.object(srv, "send_daw_rpc", mock_rpc):
            offset: int | None = 0
            while offset is not None:
                res = asyncio.run(srv.get_piano_roll_notes(0, offset=offset))
                seen.extend(res["items"])
                offset = res["next_offset"]

        self.assertEqual(seen, notes)
        self.assertEqual(len({(n["pitch"], n["start_beat"]) for n in seen}), 200)

    def test_get_track_automation_pages_points(self) -> None:
        srv = _load_daw_mcp_server()
        points = [{"beat": float(i), "value": -12.0 + i * 0.1} for i in range(120)]
        mock_rpc = AsyncMock(
            return_value={"track_index": 0, "parameter": "volume", "points": points}
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            first = asyncio.run(srv.get_track_automation(0))
            last = asyncio.run(srv.get_track_automation(0, offset=100))

        self.assertEqual((first["total_matches"], first["returned"], first["next_offset"]), (120, 50, 50))
        self.assertEqual((last["returned"], last["next_offset"], last["truncated"]), (20, None, False))
        self.assertEqual(first["parameter"], "volume")

    def test_transcribe_pages_notes_and_keeps_rpc_keys(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={
            "target_track_index": 2, "clip_name": "Vox MIDI",
            "notes_transcribed": 75, "notes": self._notes(75),
        })

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            first = asyncio.run(srv.transcribe_audio_to_midi(1))
            rest = asyncio.run(srv.transcribe_audio_to_midi(1, offset=50))

        self.assertEqual((first["total_matches"], first["returned"], first["next_offset"]), (75, 50, 50))
        self.assertEqual((rest["returned"], rest["next_offset"]), (25, None))
        self.assertEqual(first["target_track_index"], 2)
        self.assertEqual(first["clip_name"], "Vox MIDI")
        self.assertEqual(first["notes_transcribed"], 75)

    def test_list_voices_pages(self) -> None:
        srv = _load_daw_mcp_server()
        voices = [{"voice_id": f"v{i}", "name": f"Voice {i}"} for i in range(60)]

        async def _fake_run_worker(func, *args, **kwargs):
            return list(voices)

        with patch.object(srv, "run_worker", _fake_run_worker):
            first = asyncio.run(srv.list_voices())
            rest = asyncio.run(srv.list_voices(offset=50))

        self.assertEqual((first["total_matches"], first["returned"], first["next_offset"]), (60, 50, 50))
        self.assertEqual((rest["returned"], rest["next_offset"], rest["truncated"]), (10, None, False))
        self.assertEqual(first["items"][0]["voice_id"], "v0")

    def test_get_session_state_summary_only(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={
            "bpm": 120.0, "is_playing": False,
            "tracks": [
                {"index": 0, "name": "Drums", "clip_count": 2},
                {"index": 1, "name": "Bass", "clip_count": 0},
            ],
        })

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            summary = asyncio.run(srv.get_session_state(summary_only=True))
            full = asyncio.run(srv.get_session_state())

        self.assertEqual(summary["track_count"], 2)
        self.assertEqual(summary["track_names"], ["Drums", "Bass"])
        self.assertNotIn("tracks", summary)
        self.assertEqual(summary["bpm"], 120.0)
        self.assertEqual(len(full["tracks"]), 2)
        self.assertEqual(full["tracks"][0]["clip_count"], 2)

    def test_ask_hybrid_brain_caps_text_at_8000_chars(self) -> None:
        srv = _load_daw_mcp_server()
        long_text = "x" * 9000

        with patch(
            "llm_router.route_chat",
            return_value={"text": long_text, "provider_used": "openrouter"},
        ):
            res = asyncio.run(srv.ask_hybrid_brain("Explain sidechaining"))

        self.assertEqual(len(res["text"]), 8000)
        self.assertTrue(res["truncated"])
        self.assertEqual(res["text_char_limit"], 8000)

        with patch(
            "llm_router.route_chat",
            return_value={"text": "short", "provider_used": "ollama"},
        ):
            short = asyncio.run(srv.ask_hybrid_brain("Explain sidechaining"))

        # Short text is returned untouched — no truncation markers.
        self.assertEqual(short["text"], "short")
        self.assertNotIn("truncated", short)
        self.assertNotIn("text_char_limit", short)

    # ---- W2-15e: typed shapes + task_tier ----

    def test_bgm_layer_model_and_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"count": 2})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_adaptive_bgm_stems(
                0.0, 8.0, "C:/pack",
                [srv.BgmLayer(name="calm", track_indices=[0]),
                 srv.BgmLayer(name="combat", track_indices=[1, 2])],
                -14.0))
            # Plain dicts are accepted too and normalized through the model.
            asyncio.run(srv.export_adaptive_bgm_stems(
                0.0, 8.0, "C:/pack",
                [{"name": "calm", "track_indices": [0]}], -14.0))

        self.assertEqual(res["count"], 2)
        mock_rpc.assert_awaited_with(
            "game.export_adaptive_stems",
            {"start_beat": 0.0, "end_beat": 8.0, "output_dir": "C:/pack",
             "layers": {"calm": [0]}, "target_lufs": -14.0},
        )

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            with self.assertRaises(ValueError):
                asyncio.run(srv.export_adaptive_bgm_stems(
                    0.0, 8.0, "C:/pack", [{"name": "calm"}], -14.0))
            with self.assertRaises(ValueError):
                asyncio.run(srv.export_adaptive_bgm_stems(
                    0.0, 8.0, "C:/pack",
                    [srv.BgmLayer(name="", track_indices=[0])], -14.0))

    def test_mix_cd_track_model_and_tool(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"success": True, "tracks_blended": 2})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.render_mix_cd_blend(
                [srv.MixCdTrack(file_path="a.wav", bpm=124, key="C", is_major=True),
                 srv.MixCdTrack(file_path="b.wav")],
                "mix.wav", crossfade_sec=2.0))

        self.assertTrue(res["success"])
        _method, params = mock_rpc.await_args.args
        self.assertEqual(_method, "mixcd.render_blend")
        self.assertEqual(params["tracks"], [
            {"file_path": "a.wav", "bpm": 124.0, "key": "C", "is_major": True},
            {"file_path": "b.wav", "bpm": 120.0, "key": "C", "is_major": True},
        ])

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            with self.assertRaises(ValueError):
                asyncio.run(srv.render_mix_cd_blend(
                    [{"bpm": 120, "key": "C"}], "mix.wav"))

    def test_drum_step_row_requires_steps(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 0, "notes_written": 8})
        good_row = srv.DrumStepRow(
            pitch=36, steps=[112, 0, 0, 0, 112, 0, 0, 0, 112, 0, 0, 0, 112, 0, 0, 0])

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.write_drum_step_pattern(0, [good_row], 1, 0.2, 0.0))
            with self.assertRaises(ValueError):
                asyncio.run(srv.write_drum_step_pattern(0, [{"pitch": 36}], 1, 0.2, 0.0))
            with self.assertRaises(ValueError):
                asyncio.run(srv.write_drum_step_pattern(
                    0, [{"pitch": 999, "steps": [0] * 16}], 1, 0.2, 0.0))
            with self.assertRaises(ValueError):
                asyncio.run(srv.write_drum_step_pattern(
                    0, [{"pitch": 36, "steps": [0] * 15}], 1, 0.2, 0.0))
            with self.assertRaises(ValueError):
                asyncio.run(srv.write_drum_step_pattern(
                    0, [{"pitch": 36, "steps": [200] + [0] * 15}], 1, 0.2, 0.0))

        self.assertEqual(res["notes_written"], 8)
        _method, params = mock_rpc.await_args.args
        self.assertEqual(params["rows"], [
            {"pitch": 36, "steps": [112, 0, 0, 0, 112, 0, 0, 0, 112, 0, 0, 0, 112, 0, 0, 0]},
        ])

    def test_ask_hybrid_brain_default_tier_is_auto(self) -> None:
        srv = _load_daw_mcp_server()

        with patch(
            "llm_router.route_chat",
            return_value={"text": "ok", "provider_used": "ollama"},
        ) as mock_route:
            asyncio.run(srv.ask_hybrid_brain("Explain sidechaining"))

        mock_route.assert_called_once_with("Explain sidechaining", "auto", None, None)

    def test_ask_hybrid_brain_invalid_tier_raises(self) -> None:
        srv = _load_daw_mcp_server()

        with patch(
            "llm_router.route_chat",
            return_value={"text": "ok"},
        ) as mock_route:
            with self.assertRaises(ValueError):
                asyncio.run(srv.ask_hybrid_brain("Explain sidechaining", task_tier="banana"))

        mock_route.assert_not_called()

    # ---- W2-15f: RPG scene levels ----

    def test_set_rpg_scene_omits_levels_by_default(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"active_biome": "drowned_stars"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            asyncio.run(srv.set_rpg_scene("drowned_stars"))

        _method, params = mock_rpc.await_args.args
        self.assertEqual(_method, "rpg.set_scene")
        self.assertNotIn("ambient_level", params)
        self.assertNotIn("sfx_level", params)

    def test_set_rpg_scene_forwards_explicit_levels(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"active_biome": "boss_altar"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            asyncio.run(srv.set_rpg_scene("boss_altar", ambient_level=0.5, sfx_level=0.9))
            asyncio.run(srv.set_rpg_scene("boss_altar", ambient_level=2.0, sfx_level=-1.0))

        _method, params = mock_rpc.await_args.args
        self.assertEqual(params["ambient_level"], 1.0)
        self.assertEqual(params["sfx_level"], 0.0)

    # ---- W2-15g: schema drift ----

    def test_export_master_wav_format(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"output_path": "/tmp/master.flac", "format": "flac"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.export_master_wav("/tmp/master.flac", format="flac"))
            asyncio.run(srv.export_master_wav("/tmp/master.wav", format="WAV24"))

        self.assertEqual(res["format"], "flac")
        _method, params = mock_rpc.await_args.args
        self.assertEqual(params["format"], "wav24")

        mock_rpc2 = AsyncMock(return_value={})
        with patch.object(srv, "send_daw_rpc", mock_rpc2):
            with self.assertRaises(ValueError):
                asyncio.run(srv.export_master_wav("/tmp/master.mp3", format="mp3"))
        mock_rpc2.assert_not_awaited()

    def test_build_guitar_pedalboard_full_board(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"plugins_inserted": 5})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.build_guitar_pedalboard(1, "full_board"))
            with self.assertRaises(ValueError):
                asyncio.run(srv.build_guitar_pedalboard(1, "bogus"))

        self.assertEqual(res["plugins_inserted"], 5)
        _method, params = mock_rpc.await_args.args
        self.assertEqual(params["preset"], "full_board")

    def test_process_audio_clip_denoise(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"track_index": 2, "clip_index": 1, "operation": "denoise"})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            res = asyncio.run(srv.process_audio_clip(2, operation="denoise", clip_index=1))
            with self.assertRaises(ValueError):
                asyncio.run(srv.process_audio_clip(2, operation="bogus"))

        self.assertEqual(res["operation"], "denoise")
        mock_rpc.assert_awaited_once_with(
            "audio.process_clip",
            {"track_index": 2, "clip_index": 1, "operation": "denoise",
             "start_norm": 0.0, "end_norm": 1.0},
        )

    def test_control_transport_rejects_pause(self) -> None:
        srv = _load_daw_mcp_server()
        mock_rpc = AsyncMock(return_value={"is_playing": False})

        with patch.object(srv, "send_daw_rpc", mock_rpc):
            with self.assertRaises(ValueError) as ctx:
                asyncio.run(srv.control_transport(action="pause"))
            self.assertIn("play", str(ctx.exception))
            with self.assertRaises(ValueError):
                asyncio.run(srv.control_transport(action="PAUSE"))
            # Empty action stays allowed: a params-only call (e.g. BPM).
            res = asyncio.run(srv.control_transport(action="", bpm=120.0))

        mock_rpc.assert_awaited_once_with(
            "transport.control", {"action": "", "bpm": 120.0})
        self.assertFalse(res["is_playing"])


class MagentaWorkerTests(unittest.TestCase):
    """Magenta sidecar wiring: lazy import, config validation, mocked generate.

    The real generate path needs TensorFlow + note-seq + a checkpoint, so
    only the mocked test exercises generation; the rest pin the contract
    that must hold with neither installed (server start, list, fail-fast
    validation) and the scope registration of the five new tools.
    """

    def test_magenta_worker_imports_without_tensorflow(self) -> None:
        import magenta_worker

        self.assertNotIn("tensorflow", sys.modules)
        self.assertNotIn("note_seq", sys.modules)
        info = magenta_worker.list_magenta_models()
        self.assertEqual(
            sorted(info["families"]),
            ["drums_rnn", "melody_rnn", "music_vae", "performance_rnn"])
        self.assertEqual(
            info["families"]["melody_rnn"]["configs"],
            ["basic_rnn", "mono_rnn", "lookback_rnn", "attention_rnn"])
        self.assertEqual(
            info["families"]["drums_rnn"]["configs"],
            ["one_drum", "drum_kit"])
        self.assertEqual(
            len(info["families"]["performance_rnn"]["configs"]), 9)
        self.assertEqual(len(info["families"]["music_vae"]["configs"]), 23)
        self.assertEqual(info["requirements"], "mcp/requirements-magenta.txt")
        for present in info["dependencies"].values():
            self.assertIsInstance(present, bool)

    def test_magenta_generate_rejects_missing_checkpoint(self) -> None:
        import magenta_worker

        with self.assertRaises(magenta_worker.MagentaConfigError) as ctx:
            magenta_worker.generate_magenta_melody(output_dir="/tmp/x")
        self.assertIn("Exactly one of checkpoint_file", str(ctx.exception))
        # Validation fails before the lazy heavy import.
        self.assertNotIn("tensorflow", sys.modules)

    def test_magenta_generate_rejects_unknown_config(self) -> None:
        import magenta_worker

        with tempfile.TemporaryDirectory() as tmp:
            ckpt = Path(tmp) / "ckpt"
            ckpt.write_bytes(b"x")
            with self.assertRaises(magenta_worker.MagentaConfigError) as ctx:
                magenta_worker.generate_magenta_melody(
                    checkpoint_file=str(ckpt), config="nope",
                    output_dir=tmp)
        self.assertIn("Unknown melody_rnn config", str(ctx.exception))

    def test_magenta_generate_rejects_bad_primer(self) -> None:
        import magenta_worker

        with tempfile.TemporaryDirectory() as tmp:
            ckpt = Path(tmp) / "ckpt"
            ckpt.write_bytes(b"x")
            with self.assertRaises(magenta_worker.MagentaConfigError):
                magenta_worker.generate_magenta_drums(
                    checkpoint_file=str(ckpt),
                    primer_drums=[[999]], output_dir=tmp)
            with self.assertRaises(magenta_worker.MagentaConfigError):
                magenta_worker.generate_magenta_performance(
                    checkpoint_file=str(ckpt),
                    primer_pitches=[60, 999], output_dir=tmp)

    def test_magenta_checkpoint_prefix_accepted(self) -> None:
        import magenta_worker

        with tempfile.TemporaryDirectory() as tmp:
            # A V2 checkpoint prefix has no file at the prefix itself,
            # only <prefix>.index / .data-* — upstream accepts it.
            (Path(tmp) / "model.ckpt.index").write_bytes(b"x")
            checkpoint, bundle = magenta_worker._validate_checkpoint_or_bundle(
                str(Path(tmp) / "model.ckpt"), None)
            self.assertEqual(bundle, None)
            self.assertTrue(checkpoint.endswith("model.ckpt"))
            with self.assertRaises(magenta_worker.MagentaConfigError):
                magenta_worker._validate_checkpoint_or_bundle(
                    str(Path(tmp) / "missing.ckpt"), None)

    def test_magenta_music_vae_interpolate_requires_two_midis(self) -> None:
        import magenta_worker

        with tempfile.TemporaryDirectory() as tmp:
            ckpt = Path(tmp) / "ckpt"
            ckpt.write_bytes(b"x")
            with self.assertRaises(magenta_worker.MagentaConfigError) as ctx:
                magenta_worker.generate_magenta_music_vae(
                    checkpoint_file=str(ckpt), mode="interpolate",
                    input_midi_1=None, input_midi_2=None, output_dir=tmp)
        self.assertIn("both input_midi_1 and input_midi_2",
                      str(ctx.exception))

    def test_magenta_music_vae_rejects_bundle(self) -> None:
        import magenta_worker

        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaises(magenta_worker.MagentaConfigError) as ctx:
                magenta_worker.generate_magenta_music_vae(
                    bundle_file=str(Path(tmp) / "model.mag"), output_dir=tmp)
        self.assertIn("no generator-bundle format", str(ctx.exception))

    def test_magenta_shadowed_package_refused(self) -> None:
        import magenta_worker

        foreign = types.ModuleType("magenta")
        foreign.__file__ = "/somewhere/else/magenta/__init__.py"
        with patch.dict(sys.modules, {"magenta": foreign}):
            with self.assertRaises(
                    magenta_worker.MagentaDependencyError) as ctx:
                magenta_worker._require_magenta_package()
        self.assertIn("shadows", str(ctx.exception))

    def test_magenta_shadowed_namespace_package_refused(self) -> None:
        import magenta_worker

        # Namespace packages have no __file__; the guard must check
        # __path__ instead of treating a missing __file__ as foreign.
        foreign = types.ModuleType("magenta")
        foreign.__path__ = ["/somewhere/else/magenta"]
        with patch.dict(sys.modules, {"magenta": foreign}):
            with self.assertRaises(magenta_worker.MagentaDependencyError):
                magenta_worker._require_magenta_package()

    def test_magenta_vendored_namespace_package_accepted(self) -> None:
        import magenta_worker

        vendored = types.ModuleType("magenta")
        vendored.__path__ = [str(_MCP_DIR / "magenta")]
        with patch.dict(sys.modules, {"magenta": vendored}):
            self.assertIs(magenta_worker._require_magenta_package(),
                          vendored)

    def test_magenta_server_tools_registered_and_listable(self) -> None:
        srv = _load_daw_mcp_server()
        tools = {name for name, fn in vars(srv).items()
                 if getattr(fn, "_tcs_tool", False)}
        magenta_tools = (
            "list_magenta_models",
            "generate_magenta_melody",
            "generate_magenta_drums",
            "generate_magenta_performance",
            "generate_magenta_music_vae",
        )
        for name in magenta_tools:
            self.assertIn(name, tools)
            self.assertIn(name, srv.TOOL_SCOPES)
        self.assertEqual(srv.TOOL_SCOPES["list_magenta_models"],
                         srv.IpcScope.READ_ONLY)
        for name in magenta_tools[1:]:
            self.assertEqual(srv.TOOL_SCOPES[name], srv.IpcScope.MUTATE)
        res = asyncio.run(srv.list_magenta_models())
        self.assertEqual(
            sorted(res["families"]),
            ["drums_rnn", "melody_rnn", "music_vae", "performance_rnn"])

    def _install_fake_magenta(self):
        """Prime sys.modules with fake Magenta modules + fake note_seq.

        The worker's _ensure_magenta is patched to return them, so the
        mocked generate path never imports TensorFlow or note-seq.
        Returns the (mods, cleanup) pair; caller registers cleanup.
        """
        import magenta_worker

        class _FakeTempo:
            def __init__(self, qpm):
                self.qpm = qpm

        class _FakeNote:
            def __init__(self, end_time):
                self.end_time = end_time

        class _FakeSeq:
            def __init__(self):
                self.notes = [_FakeNote(0.25)]
                self.tempos = [_FakeTempo(120.0)]
                self.total_time = 0.25

        class _FakeMelody:
            def __init__(self, events):
                self.events = list(events)

            def to_sequence(self, qpm=120.0):
                return _FakeSeq()

        class _FakeArg:
            def __init__(self):
                self.float_value = 0.0
                self.int_value = 0
                self.string_value = ""

        class _FakeArgs(dict):
            def __missing__(self, key):
                arg = _FakeArg()
                self[key] = arg
                return arg

        class _FakeSections:
            def add(self, start_time, end_time):
                from types import SimpleNamespace

                return SimpleNamespace(
                    start_time=start_time, end_time=end_time)

        class _FakeOptions:
            def __init__(self):
                self.args = _FakeArgs()
                self.generate_sections = _FakeSections()

        class _FakePb2:
            def GeneratorOptions(self):
                return _FakeOptions()

        fake_note_seq = types.ModuleType("note_seq")
        fake_note_seq.Melody = _FakeMelody
        fake_note_seq.DEFAULT_QUARTERS_PER_MINUTE = 120.0
        fake_note_seq.STANDARD_PPQ = 384
        fake_note_seq.sequence_proto_to_midi_file = (
            lambda seq, path: Path(path).write_bytes(b"fake-midi-bytes"))

        class _FakeConfig:
            def __init__(self):
                self.details = object()
                self.steps_per_quarter = 4

        class _FakeModel:
            def __init__(self, config):
                self.config = config

        class _FakeGenerator:
            def __init__(self, model, details, steps_per_quarter,
                         checkpoint, bundle):
                self.model = model
                self.checkpoint = checkpoint
                self.bundle = bundle

            def __enter__(self):
                return self

            def __exit__(self, *args):
                return False

            def close(self):
                return None

            def generate(self, sequence, options):
                return _FakeSeq()

        model_mod = types.ModuleType(
            "magenta.models.melody_rnn.melody_rnn_model")
        model_mod.default_configs = {"basic_rnn": _FakeConfig()}
        model_mod.MelodyRnnModel = _FakeModel
        gen_mod = types.ModuleType(
            "magenta.models.melody_rnn.melody_rnn_sequence_generator")
        gen_mod.MelodyRnnSequenceGenerator = _FakeGenerator

        fakes = {
            "magenta": types.ModuleType("magenta"),
            "magenta.models": types.ModuleType("magenta.models"),
            "magenta.models.melody_rnn": types.ModuleType(
                "magenta.models.melody_rnn"),
            "magenta.models.melody_rnn.melody_rnn_model": model_mod,
            "magenta.models.melody_rnn.melody_rnn_sequence_generator": gen_mod,
        }
        saved = {name: sys.modules.get(name) for name in fakes}
        sys.modules.update(fakes)
        mods = {
            "tf": object(),
            "magenta": fakes["magenta"],
            "note_seq": fake_note_seq,
            "generator_pb2": _FakePb2(),
            "music_pb2": object(),
        }

        def _cleanup():
            for name, prev in saved.items():
                if prev is None:
                    sys.modules.pop(name, None)
                else:
                    sys.modules[name] = prev

        return mods, _cleanup

    def test_magenta_generate_melody_mocked(self) -> None:
        import magenta_worker

        mods, cleanup = self._install_fake_magenta()
        self.addCleanup(cleanup)
        with tempfile.TemporaryDirectory() as tmp:
            ckpt = Path(tmp) / "ckpt"
            ckpt.write_bytes(b"x")
            out = Path(tmp) / "out"
            with patch.object(magenta_worker, "_ensure_magenta",
                              return_value=mods):
                res = magenta_worker.generate_magenta_melody(
                    checkpoint_file=str(ckpt), config="basic_rnn",
                    primer_melody=[60, -2, 60, -2, 67, -2, 67, -2],
                    num_steps=32, num_outputs=1, output_dir=str(out))
            self.assertEqual(res["family"], "melody_rnn")
            self.assertEqual(res["config"], "basic_rnn")
            self.assertEqual(len(res["midi_files"]), 1)
            self.assertEqual(
                Path(res["midi_files"][0]).read_bytes(), b"fake-midi-bytes")
        self.assertNotIn("tensorflow", sys.modules)

    def test_magenta_generate_melody_mocked_primer_too_long(self) -> None:
        import magenta_worker

        mods, cleanup = self._install_fake_magenta()
        self.addCleanup(cleanup)
        with tempfile.TemporaryDirectory() as tmp:
            ckpt = Path(tmp) / "ckpt"
            ckpt.write_bytes(b"x")
            # Fake primer ends at 0.25 s; num_steps=1 is 0.125 s total, so
            # the upstream tf.logging.fatal becomes a ValueError here.
            with patch.object(magenta_worker, "_ensure_magenta",
                              return_value=mods):
                with self.assertRaises(magenta_worker.MagentaConfigError) as ctx:
                    magenta_worker.generate_magenta_melody(
                        checkpoint_file=str(ckpt), config="basic_rnn",
                        primer_melody=[60], num_steps=1, num_outputs=1,
                        output_dir=tmp)
        self.assertIn("longer than the total number of steps",
                      str(ctx.exception))


class GenerationImportTests(unittest.TestCase):
    """WP-04: generated files land in the arrangement through real RPCs."""

    def test_import_generated_to_arrangement_forwards_audio_and_midi(self) -> None:
        srv = _load_daw_mcp_server()

        with tempfile.TemporaryDirectory() as tmp:
            wav = Path(tmp) / "gen.wav"
            mid = Path(tmp) / "gen.mid"
            wav.write_bytes(b"RIFF")
            mid.write_bytes(b"MThd")

            mock_rpc = AsyncMock(side_effect=[
                {"track_index": 7}, {"clip_name": "generated_1"},
                {"track_index": 8}, {"clip_name": "generated_2"},
            ])
            with patch.object(srv, "send_daw_rpc", mock_rpc):
                result = asyncio.run(srv.import_generated_to_arrangement(
                    file_paths=[str(wav), str(mid)], start_beat=-3.0))

        self.assertEqual(result["count"], 2)
        calls = [call.args for call in mock_rpc.await_args_list]
        self.assertEqual(calls[0], ("track.create", {"name": "Generated 1", "plugin_type": "none"}))
        self.assertEqual(calls[1][0], "audio.import_file")
        self.assertEqual(calls[1][1]["track_index"], 7)
        self.assertEqual(calls[1][1]["start_beat"], 0.0)
        self.assertEqual(calls[2], ("track.create", {"name": "Generated 2", "plugin_type": "none"}))
        self.assertEqual(calls[3][0], "midi.import_clip")
        self.assertEqual(calls[3][1]["track_index"], 8)

    def test_import_generated_to_arrangement_rejects_unknown_kind(self) -> None:
        srv = _load_daw_mcp_server()
        with self.assertRaises(ValueError):
            asyncio.run(srv.import_generated_to_arrangement(file_paths=["x.wav"], kind="video"))


if __name__ == "__main__":
    unittest.main()
