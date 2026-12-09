"""Tests for the AI-brain consent gate (REA spec 05, mcp/consent_gate.py).

Covers: mutating tool without approval fails; an approval covers one
exact (tool, args) call only; read-only tools need no approval;
end_session discards prior context; destructive actions need the extra
confirmation; enabled with no approver fails closed; gate off leaves
behavior unchanged. Plus the read-set enforcement, the small-model
guard, the chores-only list, and the require_scope hook integration.
"""

from __future__ import annotations

import asyncio
import importlib.util
import os
from pathlib import Path
import sys
import types
import unittest
from unittest.mock import patch

_MCP_DIR = Path(__file__).resolve().parent
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

import consent_gate as cg
from consent_gate import ConsentGate, SurfacedToolFailure

CHORE_ARGS = {"name": "Lead", "instrument": "4osc"}


def _load_daw_mcp_server():
    """Load daw_mcp_server.py with the FastMCP/pydantic stubs.

    Same loader shape as test_mcp_server._load_daw_mcp_server: the
    server module is loaded fresh each call, so each load gets a
    fresh CONSENT_GATE instance.
    """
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
            "daw_mcp_server_under_test", server_path
        )
        assert spec is not None and spec.loader is not None
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        # The server binds the consent_gate module singleton, which is
        # shared across loads: reset it so each test starts clean.
        mod.CONSENT_GATE.reset()
        return mod


class ConsentGateTests(unittest.TestCase):
    """Unit tests for ConsentGate with the flag on."""

    def setUp(self) -> None:
        self._env = patch.dict(
            os.environ, {cg.CONSENT_GATE_ENV: "1"}
        )
        self._env.start()
        self.gate = ConsentGate()

    def tearDown(self) -> None:
        self.gate.reset()
        self._env.stop()

    def test_mutating_tool_without_approval_fails(self) -> None:
        # Approver explicitly declines.
        self.gate.register_approver(lambda tool, args, scope: False)
        with self.assertRaises(PermissionError) as ctx:
            self.gate.authorize(
                "create_instrument_track", dict(CHORE_ARGS), "mutate"
            )
        self.assertIn("approval denied", str(ctx.exception))

    def test_approval_covers_only_exact_args_and_is_one_shot(self) -> None:
        # Approver says yes to one exact call only.
        self.gate.register_approver(
            lambda tool, args, scope: args == CHORE_ARGS
        )
        self.assertTrue(
            self.gate.authorize(
                "create_instrument_track", dict(CHORE_ARGS), "mutate"
            )
        )
        # Different args for the same tool: not covered.
        with self.assertRaises(PermissionError):
            self.gate.authorize(
                "create_instrument_track",
                {"name": "Bass", "instrument": "4osc"},
                "mutate",
            )

        # Stored one-shot approval: usable once, never reused.
        self.gate.unregister_approver()
        self.gate.register_approver(lambda tool, args, scope: True)
        self.assertTrue(
            self.gate.request_approval(
                "set_mixer_channel", {"channel": 1, "level_db": -6.0}, "mutate"
            )
        )
        self.gate.unregister_approver()
        self.assertTrue(
            self.gate.authorize(
                "set_mixer_channel", {"channel": 1, "level_db": -6.0}, "mutate"
            )
        )
        # Second identical call: the approval was consumed, and with
        # no approver the gate fails closed instead of reusing it.
        with self.assertRaises(PermissionError) as ctx:
            self.gate.authorize(
                "set_mixer_channel", {"channel": 1, "level_db": -6.0}, "mutate"
            )
        self.assertIn("no approver", str(ctx.exception))

    def test_read_only_tools_need_no_approval(self) -> None:
        # No approver registered at all: read-only still passes.
        self.assertTrue(
            self.gate.authorize("get_session_state", {}, "read_only")
        )
        self.assertTrue(
            self.gate.request_approval("get_session_state", {}, "read_only")
        )

    def test_end_session_discards_prior_context(self) -> None:
        self.gate.register_approver(lambda tool, args, scope: True)
        self.assertTrue(
            self.gate.request_approval(
                "set_mixer_channel", {"channel": 1, "level_db": -6.0}, "mutate"
            )
        )
        self.gate.set_context("tempo", 120.0)
        self.gate.declare_read_set({"tempo", "key"})
        self.gate.record_failure("set_mixer_channel", {}, "timeout")

        self.gate.end_session()
        self.gate.new_session()

        # Prior context is gone.
        self.assertIsNone(self.gate.get_context("tempo"))
        # The old read set is gone: a read outside it is allowed now
        # because no read set is declared in the new session.
        self.gate.check_read("selection")
        # The old approval is gone: with no approver, fail closed.
        self.gate.unregister_approver()
        with self.assertRaises(PermissionError):
            self.gate.authorize(
                "set_mixer_channel", {"channel": 1, "level_db": -6.0}, "mutate"
            )
        # The old failure log is gone too.
        self.assertEqual(self.gate.failures, [])

    def test_destructive_actions_need_extra_confirmation(self) -> None:
        self.gate.register_approver(lambda tool, args, scope: True)
        destructive = ("forget_voice", {"voice_id": "ghost", "delete_all": True})

        # No extra confirmer: denied, with a clear message.
        with self.assertRaises(PermissionError) as ctx:
            self.gate.authorize(*destructive, "destructive")
        self.assertIn("additional explicit confirmation", str(ctx.exception))

        # Extra confirmer declines: still denied.
        self.gate.register_extra_confirmer(
            lambda tool, args, scope: False
        )
        with self.assertRaises(PermissionError):
            self.gate.authorize(*destructive, "destructive")

        # Extra confirmer agrees: allowed.
        self.gate.register_extra_confirmer(lambda tool, args, scope: True)
        self.assertTrue(self.gate.authorize(*destructive, "destructive"))

        # An explicit overwrite flag on a MUTATE call also needs it.
        self.gate.unregister_extra_confirmer()
        with self.assertRaises(PermissionError) as ctx:
            self.gate.authorize(
                "export_master_wav",
                {"path": "mix.wav", "overwrite": True},
                "mutate",
            )
        self.assertIn("additional explicit confirmation", str(ctx.exception))

    def test_gate_enabled_with_no_approver_denies_fail_closed(self) -> None:
        with self.assertRaises(PermissionError) as ctx:
            self.gate.authorize(
                "create_instrument_track", dict(CHORE_ARGS), "mutate"
            )
        self.assertIn("no approver", str(ctx.exception))
        self.assertIn("failing closed", str(ctx.exception))
        # request_approval also refuses to store anything.
        self.assertFalse(
            self.gate.request_approval(
                "create_instrument_track", dict(CHORE_ARGS), "mutate"
            )
        )

    def test_chores_only_list_denies_non_chore_mutate(self) -> None:
        # control_transport is MUTATE scope but outside the five
        # chores-only classes: denied even though the approver says yes.
        self.gate.register_approver(lambda tool, args, scope: True)
        with self.assertRaises(PermissionError) as ctx:
            self.gate.authorize("control_transport", {"action": "play"}, "mutate")
        self.assertIn("chores-only", str(ctx.exception))

    def test_read_set_enforcement(self) -> None:
        self.gate.declare_read_set({"tempo", "key"})
        self.gate.check_read("tempo")
        self.gate.check_read("key")
        with self.assertRaises(PermissionError) as ctx:
            self.gate.check_read("selection")
        self.assertIn("outside the request's declared read set", str(ctx.exception))

    def test_small_model_guard_surfaces_instead_of_retrying(self) -> None:
        # The gate never auto-retries and never auto-escalates scope.
        self.assertFalse(
            self.gate.allow_retry_or_escalation(
                "create_instrument_track", dict(CHORE_ARGS)
            )
        )
        record = self.gate.record_failure(
            "create_instrument_track", dict(CHORE_ARGS), "ambiguous call"
        )
        self.assertEqual(record["tool"], "create_instrument_track")
        self.assertEqual(len(self.gate.failures), 1)

        # surface_failure records AND raises — the failure is surfaced,
        # not retried silently.
        with self.assertRaises(SurfacedToolFailure) as ctx:
            self.gate.surface_failure(
                "create_instrument_track", dict(CHORE_ARGS), "ambiguous call"
            )
        self.assertIn("Surfaced instead of retried", str(ctx.exception))
        self.assertIn("not escalated", str(ctx.exception))
        self.assertEqual(len(self.gate.failures), 2)


class ConsentGateOffTests(unittest.TestCase):
    """Gate off: behavior is exactly as today, no approver needed."""

    def test_gate_off_leaves_behavior_unchanged(self) -> None:
        gate = ConsentGate()
        for value in ("", "0", "false", "off"):
            with patch.dict(os.environ, {cg.CONSENT_GATE_ENV: value}):
                self.assertFalse(cg.consent_gate_enabled())
                # No approver registered: still allowed.
                self.assertTrue(
                    gate.authorize(
                        "create_instrument_track", dict(CHORE_ARGS), "mutate"
                    )
                )
                self.assertTrue(
                    gate.authorize(
                        "forget_voice",
                        {"voice_id": "ghost", "delete_all": True},
                        "destructive",
                    )
                )
                self.assertTrue(
                    gate.request_approval(
                        "create_instrument_track", dict(CHORE_ARGS), "mutate"
                    )
                )
        # Unknown values are off too (explicit opt-in only).
        with patch.dict(os.environ, {cg.CONSENT_GATE_ENV: "maybe"}):
            self.assertFalse(cg.consent_gate_enabled())

    def test_gate_on_values(self) -> None:
        for value in ("1", "true", "yes", "on", "TRUE", " On "):
            with patch.dict(os.environ, {cg.CONSENT_GATE_ENV: value}):
                self.assertTrue(cg.consent_gate_enabled())


class RequireScopeHookTests(unittest.TestCase):
    """The gate consulted by require_scope, after the scope check."""

    def _run_wrapped(self, srv, name, scope_env, gate_env, fn):
        wrapped = srv.require_scope(fn)
        with patch.dict(
            os.environ,
            {
                "TCS_DAW_IPC_SCOPE": scope_env,
                cg.CONSENT_GATE_ENV: gate_env,
            },
        ):
            return asyncio.run(wrapped())

    def test_hook_gate_off_mutate_tool_runs_unchanged(self) -> None:
        srv = _load_daw_mcp_server()
        ran = []

        async def set_mixer_channel():
            ran.append(True)
            return {"ok": True}

        res = self._run_wrapped(srv, "set_mixer_channel", "mutate", "0", set_mixer_channel)
        self.assertEqual(res, {"ok": True})
        self.assertEqual(ran, [True])

    def test_hook_gate_on_no_approver_denies_before_body(self) -> None:
        srv = _load_daw_mcp_server()
        ran = []

        async def set_mixer_channel():
            ran.append(True)
            return {"ok": True}

        with self.assertRaises(PermissionError) as ctx:
            self._run_wrapped(srv, "set_mixer_channel", "mutate", "1", set_mixer_channel)
        self.assertIn("Consent gate", str(ctx.exception))
        self.assertEqual(ran, [])

    def test_hook_gate_on_approver_allows_chore_tool(self) -> None:
        srv = _load_daw_mcp_server()
        srv.CONSENT_GATE.register_approver(
            lambda tool, args, scope: tool == "set_mixer_channel"
        )
        ran = []

        async def set_mixer_channel():
            ran.append(True)
            return {"ok": True}

        res = self._run_wrapped(srv, "set_mixer_channel", "mutate", "1", set_mixer_channel)
        self.assertEqual(res, {"ok": True})
        self.assertEqual(ran, [True])

    def test_hook_gate_on_read_only_never_needs_approval(self) -> None:
        srv = _load_daw_mcp_server()
        ran = []

        async def get_session_state():
            ran.append(True)
            return {"bpm": 120.0}

        res = self._run_wrapped(srv, "get_session_state", "read_only", "1", get_session_state)
        self.assertEqual(res, {"bpm": 120.0})
        self.assertEqual(ran, [True])

    def test_hook_gate_on_destructive_needs_extra_confirmation(self) -> None:
        srv = _load_daw_mcp_server()
        srv.CONSENT_GATE.register_approver(lambda tool, args, scope: True)
        ran = []

        async def forget_voice():
            ran.append(True)
            return {"removed": 1}

        with self.assertRaises(PermissionError) as ctx:
            self._run_wrapped(srv, "forget_voice", "destructive", "1", forget_voice)
        self.assertIn("additional explicit confirmation", str(ctx.exception))
        self.assertEqual(ran, [])

        srv.CONSENT_GATE.register_extra_confirmer(
            lambda tool, args, scope: True
        )
        res = self._run_wrapped(srv, "forget_voice", "destructive", "1", forget_voice)
        self.assertEqual(res, {"removed": 1})
        self.assertEqual(ran, [True])

    def test_hook_scope_check_still_runs_first(self) -> None:
        # A read-only token is refused by the scope check before the
        # gate is ever consulted, even with the gate on and no approver.
        srv = _load_daw_mcp_server()
        ran = []

        async def set_mixer_channel():
            ran.append(True)
            return {"ok": True}

        with self.assertRaises(PermissionError) as ctx:
            self._run_wrapped(srv, "set_mixer_channel", "read_only", "1", set_mixer_channel)
        self.assertIn("requires IPC scope 'mutate'", str(ctx.exception))
        self.assertEqual(ran, [])


if __name__ == "__main__":
    unittest.main()
