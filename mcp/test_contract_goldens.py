"""Contract goldens for the MCP server (M-B4 / M-B5 / M-B6, M-P9).

- M-B4 stdio purity: the real server process must emit ONLY JSON-RPC
  frames on stdout (initialize + tools/list + one tools/call). Skipped
  when the real MCP SDK is not installed, or its version is outside the
  mcp/requirements.txt pin (mcp>=1.2.0,<2 — mcp 2.x removed
  mcp.server.fastmcp, so the server cannot import under it); until D6
  lands the pinned SDK in CI, this leg is CI-only by design (the VM has
  no mcp/pydantic).
- M-B5 tool-list snapshot: mcp/tests/golden/tools_list_snapshot.json
  pins all 87 tool names + descriptions + parameter names, extracted
  from the source by AST. Until D6 lands, the snapshot is AST-extracted,
  NOT a live-server snapshot; the live-server snapshot replaces it once
  the SDK runs in CI. A rename / description / parameter change fails
  loudly here instead of silently shifting the contract.
- M-B6 transcript replay: one JSON fixture per composite tool in
  mcp/tests/golden/transcripts/*.json. RPC is mocked at send_daw_rpc
  (the B-02-approved boundary); the workers run for real (offline /
  fallback backends, deterministic). Expected blocks assert tool-owned
  shape. Normalisation follows QA B-07: absolute tmp paths -> <TMP>,
  millisecond timestamps -> <TS>, dicts compared with sorted keys,
  floats at fixed precision (JSON round-trip), no timestamps in any
  fixture (asserted).

The server is loaded with the same stub-FastMCP pattern as
test_mcp_server.py (stub tool() pass-through, stub pydantic when the
real one is absent). This file is the only place the pattern is
duplicated because test_mcp_server.py itself must not be touched
(UVR5 Phase A owns it).
"""

from __future__ import annotations

import ast
import asyncio
import importlib.util
import json
import math
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
import types
import unittest
import wave
from pathlib import Path
from unittest.mock import AsyncMock, patch

_MCP_DIR = Path(__file__).resolve().parent
_GOLDEN_DIR = _MCP_DIR / "tests" / "golden"
_TRANSCRIPTS_DIR = _GOLDEN_DIR / "transcripts"
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

# ask_hybrid_brain is a DESTRUCTIVE-scope tool; run the wrapper tests as a
# destructive-scope operator session (same convention as test_mcp_server.py).
os.environ.setdefault("TCS_DAW_IPC_SCOPE", "destructive")

_TS_RE = re.compile(r"\d{13}")
_FLOAT_RE = re.compile(r'"-?\d+\.\d{6,}"')


def _write_sine_wav(path: Path, freq: float = 440.0, seconds: float = 0.25,
                    sample_rate: int = 44100) -> None:
    """Deterministic stereo 16-bit sine WAV shared by fixtures and tests."""
    n = int(seconds * sample_rate)
    frames = bytearray()
    for i in range(n):
        v = int(12000 * math.sin(2.0 * math.pi * freq * i / sample_rate))
        frames += struct.pack("<hh", v, v)
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        wf.writeframes(bytes(frames))


def _write_tone_wav(path: Path) -> None:
    # Enrollment requires a 10-60 s reference WAV.
    _write_sine_wav(path, freq=220.0, seconds=10.0)


def normalize(value, tmp_roots: list[str]):
    """B-07 normalisation: tmp paths -> <TMP>, 13-digit stamps -> <TS>."""
    if isinstance(value, dict):
        return {k: normalize(v, tmp_roots) for k, v in value.items()}
    if isinstance(value, list):
        return [normalize(v, tmp_roots) for v in value]
    if isinstance(value, str):
        out = value
        # Longest root first: on macOS the resolved tmp root carries a
        # /private prefix (/private/var/...) over the unresolved one
        # (/var/...); replacing the short root first would leave a
        # "/private<TMP>" behind and fail the replay on macOS only.
        for root in sorted(tmp_roots, key=len, reverse=True):
            out = out.replace(root, "<TMP>")
        out = _TS_RE.sub("<TS>", out)
        # One separator: a replayed path on Windows uses backslashes
        # where the fixture pins forward slashes.
        out = out.replace("\\", "/")
        return out
    return value


def extract_tool_table() -> list[dict]:
    """AST-extract the @mcp.tool() table: name, docstring, parameters."""
    tree = ast.parse((_MCP_DIR / "daw_mcp_server.py").read_text(encoding="utf-8"))
    tools = []
    for node in tree.body:
        if not isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef)):
            continue
        for dec in node.decorator_list:
            func = dec.func if isinstance(dec, ast.Call) else dec
            if isinstance(func, ast.Attribute) and func.attr == "tool":
                tools.append({
                    "name": node.name,
                    "description": (ast.get_docstring(node) or "").strip(),
                    "parameters": [a.arg for a in node.args.args],
                })
    return tools


def _load_daw_mcp_server():
    """Load daw_mcp_server.py without requiring external pip packages."""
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
        spec = importlib.util.spec_from_file_location(
            "daw_mcp_server_under_test_contract", server_path)
        assert spec is not None and spec.loader is not None
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        return mod


def _pinned_mcp_sdk_skip() -> str | None:
    """None when the pinned real MCP SDK is present, else the skip reason.

    The server is written against mcp 1.x (mcp/requirements.txt pins
    mcp>=1.2.0,<2): mcp 2.x removed mcp.server.fastmcp, so the server
    cannot even import under it and the test would burn its whole 90 s
    deadline reporting an empty stdout. A runner whose SDK is outside
    the pin is the D6 case (SDK not landed in CI), not a product failure.
    """
    if importlib.util.find_spec("mcp") is None:
        return ("real MCP SDK not installed (D6); stdio purity is "
                "CI-only until then")
    if importlib.util.find_spec("pydantic") is None:
        return ("real pydantic not installed (D6); stdio purity is "
                "CI-only until then")
    try:
        from importlib.metadata import version

        ver = version("mcp")
        major, minor = (int(part) for part in ver.split(".")[:2])
    except Exception:
        return ("real MCP SDK version unknown (D6); stdio purity is "
                "CI-only until then")
    if major == 1 and minor >= 2:
        return None
    return (f"real MCP SDK is {ver}, outside the mcp/requirements.txt pin "
            "(mcp>=1.2.0,<2); stdio purity is CI-only until D6 lands the "
            "pinned SDK")


_PINNED_MCP_SDK_SKIP = _pinned_mcp_sdk_skip()


class _ScriptedRpc:
    """Mock send_daw_rpc: returns scripted results in call order, records
    every (method, params) call for the transcript assertion."""

    def __init__(self, script: list[dict]):
        self._script = list(script)
        self.calls: list[dict] = []

    async def __call__(self, method, params=None, timeout=None):
        self.calls.append({"method": method, "params": params or {}})
        if not self._script:
            raise AssertionError(f"unexpected RPC call: {method} {params}")
        entry = self._script.pop(0)
        assert entry["method"] == method, (
            f"RPC order drift: expected {entry['method']}, got {method}")
        return entry["result"]


class ContractGoldensTests(unittest.TestCase):
    def setUp(self) -> None:
        self._tmp = tempfile.TemporaryDirectory()
        self.tmp = Path(self._tmp.name)
        self.tmp_roots = [str(self.tmp), str(self.tmp.resolve())]
        self.srv = _load_daw_mcp_server()
        # Fresh idempotency state per test so a replay never hits a
        # previous test's cached result.
        from mcp_guards import IDEMPOTENCY_REGISTRY
        IDEMPOTENCY_REGISTRY.clear()
        # Point the server's fixed output dirs at the tmp dir.
        self._generated = self.tmp / "GeneratedStems"
        self._separated = self.tmp / "SeparatedStems"
        self.srv.get_generated_stems_dir = lambda: self._generated
        self.srv.get_separated_stems_dir = lambda: self._separated

    def tearDown(self) -> None:
        self._tmp.cleanup()

    def _replace_tmp_placeholder(self, value):
        if isinstance(value, dict):
            return {k: self._replace_tmp_placeholder(v)
                    for k, v in value.items()}
        if isinstance(value, list):
            return [self._replace_tmp_placeholder(v) for v in value]
        if isinstance(value, str):
            return value.replace("<TMP>", str(self.tmp))
        return value

    def _run_tool(self, fixture: dict):
        """Run one transcript fixture's tool call under its scripted RPC."""
        tool = getattr(self.srv, fixture["tool"])
        args = self._replace_tmp_placeholder(fixture["args"])
        rpc = _ScriptedRpc(fixture.get("rpc", []))
        setup = fixture.get("setup")
        if setup == "write_mix_wav":
            _write_sine_wav(self.tmp / "mix.wav")
        elif setup == "write_song_wav":
            _write_sine_wav(self.tmp / "song.wav", freq=330.0)
        elif setup == "enroll_voice":
            from voice_clone_worker import enroll_voice
            import voice_clone_worker as vc
            wav = self.tmp / "ref.wav"
            _write_tone_wav(wav)
            root = self.tmp / "VoicePrints"
            enroll_voice("ghost", "Ghost", wav, consent=True,
                         voice_prints_dir=root)
            self._vc_patch = patch.object(
                vc, "voice_prints_root", lambda d=None: root)
            self._vc_patch.start()
            self.addCleanup(self._vc_patch.stop)
        extra_patches = []
        if fixture.get("transport") == "raise":
            import llm_router
            import urllib.error

            def _raising_opener(request, timeout):
                raise urllib.error.URLError("simulated cloud failure")

            extra_patches.append(patch.object(
                llm_router, "_default_opener", lambda: _raising_opener))
            cfg = fixture.get("config", {})
            if cfg:
                cfg_path = str(self.tmp / "ai_brain_config.json")
                llm_router.save_config(cfg, cfg_path)
                args["config_path"] = cfg_path
            env = fixture.get("env", {})
            if env:
                extra_patches.append(patch.dict(os.environ, env))
        try:
            for p in extra_patches:
                p.start()
            with patch.object(self.srv, "send_daw_rpc", rpc):
                result = asyncio.run(tool(**args))
        finally:
            for p in extra_patches:
                p.stop()
        return result, rpc

    # -- M-B4: stdio stdout purity ------------------------------------
    @unittest.skipUnless(
        _PINNED_MCP_SDK_SKIP is None,
        _PINNED_MCP_SDK_SKIP or "real MCP SDK not installed (D6)")
    def test_stdio_stdout_purity(self) -> None:
        """Every stdout line of the real server is a JSON-RPC 2.0 frame.

        Spawns `python mcp/daw_mcp_server.py`, sends initialize +
        tools/list + one tools/call (get_session_state, which fails
        without the DAW — the test asserts framing, not the result),
        and asserts no stray print() ever reaches stdout.
        """
        proc = subprocess.Popen(
            [sys.executable, str(_MCP_DIR / "daw_mcp_server.py")],
            stdin=subprocess.PIPE, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, text=True, bufsize=1)
        lines: list[str] = []
        err_lines: list[str] = []

        def _reader():
            assert proc.stdout is not None
            for line in proc.stdout:
                lines.append(line)

        def _err_reader():
            assert proc.stderr is not None
            for line in proc.stderr:
                err_lines.append(line)

        reader = threading.Thread(target=_reader, daemon=True)
        reader.start()
        err_reader = threading.Thread(target=_err_reader, daemon=True)
        err_reader.start()
        try:
            assert proc.stdin is not None
            requests = [
                {"jsonrpc": "2.0", "id": 1, "method": "initialize",
                 "params": {"protocolVersion": "2025-03-26",
                            "capabilities": {},
                            "clientInfo": {"name": "tcs-test",
                                           "version": "0.1"}}},
                {"jsonrpc": "2.0", "method": "notifications/initialized"},
                {"jsonrpc": "2.0", "id": 2, "method": "tools/list",
                 "params": {}},
                {"jsonrpc": "2.0", "id": 3, "method": "tools/call",
                 "params": {"name": "get_session_state", "arguments": {}}},
            ]
            for req in requests:
                proc.stdin.write(json.dumps(req) + "\n")
            proc.stdin.flush()
            # 90 s: importing the real SDK alone costs ~13-18 s on this
            # loaded VM (measured), so 30 s was flaky on cold import.
            deadline = 90.0
            seen_ids: set[int] = set()
            import time
            end = time.monotonic() + deadline
            while time.monotonic() < end:
                for line in lines:
                    try:
                        obj = json.loads(line)
                    except json.JSONDecodeError:
                        continue
                    if isinstance(obj, dict) and "id" in obj:
                        seen_ids.add(obj["id"])
                if {1, 2, 3} <= seen_ids:
                    break
                # Fail fast when the server dies at startup (e.g. an SDK
                # import error): without this the loop burns the whole
                # 90 s deadline reporting an empty stdout.
                if proc.poll() is not None:
                    break
                threading.Event().wait(0.1)
            self.assertEqual(seen_ids, {1, 2, 3},
                             "server did not answer all requests: "
                             f"{lines} (server exit={proc.poll()}, "
                             f"stderr={''.join(err_lines)[-2000:]!r})")
        finally:
            # Close stdin first: a clean server exit flushes its stdout
            # buffer, so even a bare print() at import (block-buffered
            # behind the SDK's writes, invisible while the server runs)
            # lands on the wire and fails this test. Terminate only if
            # the server does not exit on stdin EOF.
            try:
                if proc.stdin is not None:
                    proc.stdin.close()
            except (BrokenPipeError, OSError):
                pass
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.terminate()
                try:
                    proc.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.wait(timeout=5)
            reader.join(timeout=5)
            err_reader.join(timeout=5)
            for stream in (proc.stdin, proc.stdout, proc.stderr):
                try:
                    if stream is not None:
                        stream.close()
                except (BrokenPipeError, OSError):
                    pass
        # Assert AFTER the exit flush above: lines captured during the
        # run plus anything the clean exit flushed.
        for line in lines:
            stripped = line.strip()
            if not stripped:
                continue
            obj = json.loads(stripped)  # raises on a stray print()
            self.assertIsInstance(obj, dict)
            self.assertEqual(obj.get("jsonrpc"), "2.0")

    # -- M-B5: tool-list snapshot --------------------------------------
    def test_tools_list_snapshot(self) -> None:
        """The committed tool table equals the AST-extracted table."""
        snapshot = json.loads(
            (_GOLDEN_DIR / "tools_list_snapshot.json").read_text(
                encoding="utf-8"))
        extracted = extract_tool_table()
        self.assertEqual(snapshot["tool_count"], 87,
                         "snapshot must pin the verified-live count of 87")
        self.assertEqual(len(snapshot["tools"]), 87)
        self.assertEqual(snapshot["tools"], extracted,
                         "tool table drifted: rename / description / "
                         "parameter change — update the snapshot deliberately, "
                         "never silently")

    # -- M-B6: transcript replay ---------------------------------------
    def test_transcript_replay(self) -> None:
        """Each transcript fixture replays to deep equality (result + RPC
        calls), after B-07 normalisation. No fixture may contain a
        timestamp, an absolute path, or an API key."""
        fixtures = sorted(_TRANSCRIPTS_DIR.glob("*.json"))
        self.assertGreaterEqual(len(fixtures), 5,
                                "expected >= 5 transcript fixtures")
        for path in fixtures:
            with self.subTest(fixture=path.name):
                raw = path.read_text(encoding="utf-8")
                self.assertIsNone(
                    _TS_RE.search(raw),
                    f"{path.name} contains a millisecond timestamp")
                self.assertNotIn("/tmp/", raw,
                                 f"{path.name} contains an absolute path")
                self.assertNotIn(str(Path.home()), raw,
                                 f"{path.name} contains an absolute path")
                self.assertNotRegex(raw, r"sk-[A-Za-z0-9]{8,}",
                                    f"{path.name} may contain an API key")
                fixture = json.loads(raw)
                requires = fixture.get("requires", {})
                if "no_module" in requires and importlib.util.find_spec(
                        requires["no_module"]) is not None:
                    self.skipTest(
                        f"{path.name} requires {requires['no_module']} "
                        "to be absent")
                result, rpc = self._run_tool(fixture)
                got = normalize(result, self.tmp_roots)
                want = normalize(fixture["expected"], [])
                self.assertEqual(
                    json.dumps(got, sort_keys=True),
                    json.dumps(want, sort_keys=True),
                    f"{path.name}: tool result drifted from the transcript")
                got_calls = normalize(rpc.calls, self.tmp_roots)
                want_calls = normalize(
                    fixture["expected_rpc_calls"], [])
                self.assertEqual(
                    json.dumps(got_calls, sort_keys=True),
                    json.dumps(want_calls, sort_keys=True),
                    f"{path.name}: RPC call sequence drifted")

    # -- M-B6: clamp / default behaviour -------------------------------
    def test_set_track_eq_clamps_to_18db(self) -> None:
        """set_track_eq(25.0) sends 18.0; -25.0 sends -18.0."""
        rpc = AsyncMock(return_value={"ok": True})
        with patch.object(self.srv, "send_daw_rpc", rpc):
            asyncio.run(self.srv.set_track_eq(
                0, low_db=25.0, mid_db=-25.0, high_db=18.0))
        rpc.assert_called_once_with(
            "mixer.set_eq",
            {"track_index": 0, "low_db": 18.0, "mid_db": -18.0,
             "high_db": 18.0})

    def test_set_mixer_channel_clamps(self) -> None:
        """set_mixer_channel clamps volume to [-60, +6] and pan to [-1, 1]."""
        rpc = AsyncMock(return_value={"ok": True})
        with patch.object(self.srv, "send_daw_rpc", rpc):
            asyncio.run(self.srv.set_mixer_channel(
                0, volume_db=10.0, pan=2.0))
            asyncio.run(self.srv.set_mixer_channel(
                1, volume_db=-70.0, pan=-2.0))
        self.assertEqual(rpc.call_args_list[0].args, (
            "mixer.set_track",
            {"track_index": 0, "volume_db": 6.0, "pan": 1.0}))
        self.assertEqual(rpc.call_args_list[1].args, (
            "mixer.set_track",
            {"track_index": 1, "volume_db": -60.0, "pan": -1.0}))


if __name__ == "__main__":
    unittest.main()
