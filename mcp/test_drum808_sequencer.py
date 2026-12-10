"""WO-040: TR-808 16-step sequencer MCP tool tests (zero external dependencies).

Covers bank/voice/step/pulse/bars clamping, velocity/probability validation,
scope registration and mocked JSON-RPC round-trips. The DAW-side C++ smoke
suite covers the sequencer clock, JSON persistence and MIDI bake.
"""

from __future__ import annotations

import asyncio
import importlib.util
import os
import sys
import types
import unittest
from pathlib import Path
from unittest.mock import AsyncMock, patch

_MCP_DIR = Path(__file__).resolve().parent
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

# The tool wrappers are scope-gated; these tests exercise the wrappers with a
# mocked transport, so run them as an operator session.
os.environ.setdefault("TCS_DAW_IPC_SCOPE", "destructive")

_TOOL_NAMES = (
    "drum808_get_pattern",
    "drum808_set_step",
    "drum808_apply_euclidean",
    "drum808_bake_to_midi",
)


def _load_daw_mcp_server():
    """Load daw_mcp_server.py without requiring external pip packages in CI."""
    mcp_pkg = types.ModuleType("mcp")
    server_pkg = types.ModuleType("mcp.server")
    fastmcp_pkg = types.ModuleType("mcp.server.fastmcp")

    class _StubFastMCP:
        def __init__(self, name: str):
            self.name = name

        def tool(self):
            def _decorator(fn):
                return fn

            return _decorator

        def run(self):
            return None

    fastmcp_pkg.FastMCP = _StubFastMCP
    server_pkg.fastmcp = fastmcp_pkg
    mcp_pkg.server = server_pkg

    stubs: dict[str, types.ModuleType] = {
        "mcp": mcp_pkg,
        "mcp.server": server_pkg,
        "mcp.server.fastmcp": fastmcp_pkg,
    }

    if importlib.util.find_spec("pydantic") is None:
        pydantic_pkg = types.ModuleType("pydantic")

        class _StubBaseModel:
            def __init__(self, **kwargs):
                for key, value in kwargs.items():
                    setattr(self, key, value)

            def model_dump(self):
                return dict(self.__dict__)

        def _stub_field(default=..., **_kwargs):
            return None if default is ... else default

        pydantic_pkg.BaseModel = _StubBaseModel
        pydantic_pkg.Field = _stub_field
        stubs["pydantic"] = pydantic_pkg

    server_path = _MCP_DIR / "daw_mcp_server.py"
    with patch.dict(sys.modules, stubs):
        spec = importlib.util.spec_from_file_location("daw_mcp_server_drum808_under_test", server_path)
        assert spec is not None and spec.loader is not None
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module


class Drum808SequencerToolTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.srv = _load_daw_mcp_server()

    def _call(self, tool_name: str, **kwargs):
        tool = getattr(self.srv, tool_name)
        mock_rpc = AsyncMock(return_value={"ok": True})
        with patch.object(self.srv, "send_daw_rpc", mock_rpc):
            result = asyncio.run(tool(**kwargs))
        return result, mock_rpc

    def test_tools_registered_with_expected_scopes(self) -> None:
        self.assertEqual(self.srv.TOOL_SCOPES["drum808_get_pattern"], self.srv.IpcScope.READ_ONLY)
        for name in _TOOL_NAMES:
            self.assertIn(name, self.srv.TOOL_SCOPES)
            self.assertTrue(getattr(self.srv, name)._tcs_tool)
        for name in ("drum808_set_step", "drum808_apply_euclidean", "drum808_bake_to_midi"):
            self.assertEqual(self.srv.TOOL_SCOPES[name], self.srv.IpcScope.MUTATE)

    def test_get_pattern_clamps_track_and_bank(self) -> None:
        _, rpc = self._call("drum808_get_pattern", track_index=-3, bank=99)
        self.assertEqual(rpc.await_args.args[0], "drum808.get_pattern")
        self.assertEqual(rpc.await_args.args[1], {"trackIndex": 0, "bank": 3})

        _, rpc = self._call("drum808_get_pattern", track_index=4, bank=-1)
        self.assertEqual(rpc.await_args.args[1], {"trackIndex": 4, "bank": 0})

    def test_set_step_clamps_every_range(self) -> None:
        _, rpc = self._call(
            "drum808_set_step",
            track_index=-1, bank=9, voice=99, step=-4,
            active=True, velocity=999, accent=True, probability=999,
        )
        self.assertEqual(rpc.await_args.args[0], "drum808.set_step")
        self.assertEqual(
            rpc.await_args.args[1],
            {"trackIndex": 0, "bank": 3, "voice": 7, "step": 0,
             "active": True, "velocity": 127, "accent": True, "probability": 100},
        )

        _, rpc = self._call("drum808_set_step", velocity=-5, probability=-1, active=False)
        params = rpc.await_args.args[1]
        self.assertEqual(params["velocity"], 1)
        self.assertEqual(params["probability"], 0)
        self.assertFalse(params["active"])

    def test_apply_euclidean_clamps_pulses_and_steps(self) -> None:
        _, rpc = self._call("drum808_apply_euclidean", pulses=99, steps=99, rotation=-3)
        self.assertEqual(rpc.await_args.args[0], "drum808.apply_euclidean")
        self.assertEqual(rpc.await_args.args[1]["pulses"], 16)
        self.assertEqual(rpc.await_args.args[1]["steps"], 16)
        self.assertEqual(rpc.await_args.args[1]["rotation"], -3)

        _, rpc = self._call("drum808_apply_euclidean", pulses=-8, steps=0)
        self.assertEqual(rpc.await_args.args[1]["pulses"], 0)
        self.assertEqual(rpc.await_args.args[1]["steps"], 1)

    def test_bake_to_midi_clamps_bars_and_returns_rpc_result(self) -> None:
        tool = self.srv.drum808_bake_to_midi
        mock_rpc = AsyncMock(return_value={"bakedNotes": 12, "clipName": "808 Bank B"})
        with patch.object(self.srv, "send_daw_rpc", mock_rpc):
            result = asyncio.run(tool(track_index=2, bank=1, bars=99))
        self.assertEqual(result, {"bakedNotes": 12, "clipName": "808 Bank B"})
        self.assertEqual(mock_rpc.await_args.args[0], "drum808.bake_to_midi")
        self.assertEqual(mock_rpc.await_args.args[1], {"trackIndex": 2, "bank": 1, "bars": 16})

        _, rpc = self._call("drum808_bake_to_midi", bank=-2, bars=0)
        self.assertEqual(rpc.await_args.args[1], {"trackIndex": 0, "bank": 0, "bars": 1})


if __name__ == "__main__":
    unittest.main()
