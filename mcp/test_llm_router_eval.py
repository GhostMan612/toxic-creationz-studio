"""Routing goldens for the hybrid LLM router (QA-D, C-03).

Drives the real llm_router.route_chat over every case in
mcp/tests/golden/routing_cases.jsonl with a fake transport opener —
never the live network, never a mocked route_chat. Each case pins
(prompt, requested_tier, routing_mode, provider) ->
(provider_used, tier), including the substring traps (heavy hint
"script" fires on "description"/"transcript"; "plan" fires on
"explanation") and the explicit fast/heavy overrides.

Tool-level test: calls the real ask_hybrid_brain MCP tool with the
fake opener. NOTE on the seam: the audit plan says "patched at
urllib.request.urlopen", but route_chat's default opener is built with
urllib.request.build_opener, not urlopen, so patching urlopen would not
reach the code path. The test patches llm_router._default_opener
instead — route_chat stays fully real and only the transport is faked.

Default tier is "auto", CHANGED by W2-15e (spec pack 4 Dec 2026):
ask_hybrid_brain used to default task_tier="heavy" while route_chat
defaults "auto", so a no-arg tool call always went cloud-first (cost +
key use) where the router's own default would have let the prompt's
hints decide. The tool now defaults to "auto" like route_chat: a
no-hint prompt routes fast/local, a heavy-hint prompt still routes
heavy/cloud. The tool-level test below pins the new behaviour; the
routing goldens are unchanged (route_chat's own default was always
"auto" and every case passes requested_tier explicitly).
"""

from __future__ import annotations

import asyncio
import importlib.util
import json
import os
import sys
import tempfile
import types
import unittest
import urllib.error
from pathlib import Path
from unittest.mock import patch

_MCP_DIR = Path(__file__).resolve().parent
_GOLDEN_DIR = _MCP_DIR / "tests" / "golden"
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

# ask_hybrid_brain is a DESTRUCTIVE-scope tool; run the wrapper tests as a
# destructive-scope operator session (same convention as test_mcp_server.py).
os.environ.setdefault("TCS_DAW_IPC_SCOPE", "destructive")

import llm_router  # noqa: E402

_FAKE_KEY = "test-key-never-real"


class _FakeResponse:
    """Minimal canned chat-completion response for the fake opener."""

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


def _fake_opener_factory(fail_cloud: bool = False):
    def _opener(request, timeout):
        url = request.full_url
        if fail_cloud and ("openrouter.ai" in url or "opencode.ai" in url):
            raise urllib.error.URLError("simulated cloud failure")
        return _FakeResponse("answered")

    return _opener


def _load_jsonl(path: Path) -> list[dict]:
    return [json.loads(line) for line in
            path.read_text(encoding="utf-8").splitlines() if line.strip()]


def _load_daw_mcp_server():
    """Load daw_mcp_server.py without requiring external pip packages.

    Same stub-FastMCP pattern as test_mcp_server.py: stub tool()
    pass-through decorator, stub pydantic BaseModel/Field. This file is
    the only place the pattern is duplicated because test_mcp_server.py
    itself must not be touched (UVR5 Phase A owns it).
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
            "daw_mcp_server_under_test_router", server_path)
        assert spec is not None and spec.loader is not None
        mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(mod)
        return mod


class RoutingEvalTests(unittest.TestCase):
    def test_routing_goldens(self) -> None:
        """Every routing case resolves to its pinned provider and tier."""
        cases = _load_jsonl(_GOLDEN_DIR / "routing_cases.jsonl")
        self.assertEqual(len(cases), 30, "golden set must hold 30 cases")
        with tempfile.TemporaryDirectory() as tmp:
            config_file = str(Path(tmp) / "nope.json")
            for case in cases:
                with self.subTest(prompt=case["prompt"],
                                  mode=case["routing_mode"],
                                  provider=case["provider"],
                                  tier=case["requested_tier"]):
                    tier = llm_router._task_tier(
                        case["prompt"], case["requested_tier"])
                    self.assertEqual(tier, case["expected_tier"])
                    env_name = llm_router.PRESETS[case["provider"]]["env"]
                    opener = _fake_opener_factory(
                        fail_cloud=bool(case.get("cloud_fails")))
                    settings = {"routing_mode": case["routing_mode"],
                                "provider": case["provider"]}
                    if case.get("no_key"):
                        saved = os.environ.pop(env_name, None)
                        try:
                            result = llm_router.route_chat(
                                case["prompt"], case["requested_tier"],
                                settings, config_file, opener)
                        finally:
                            if saved is not None:
                                os.environ[env_name] = saved
                    else:
                        env = {env_name: _FAKE_KEY} if env_name else {}
                        with patch.dict(os.environ, env):
                            result = llm_router.route_chat(
                                case["prompt"], case["requested_tier"],
                                settings, config_file, opener)
                    self.assertEqual(
                        result["provider_used"],
                        case["expected_provider_used"])
                    self.assertNotIn(_FAKE_KEY, str(result),
                                     "API key leaked into the result")
                    if "expected_fallback_reason" in case:
                        self.assertEqual(
                            result["fallback_reason"],
                            case["expected_fallback_reason"])
                    else:
                        self.assertIsNone(result["fallback_reason"])
                    self.assertEqual(result["text"], "answered")

    def test_ask_hybrid_brain_tool_default_is_auto(self) -> None:
        """Tool-level: ask_hybrid_brain with no task_tier routes by hint.

        W2-15e: the tool default changed from "heavy" to "auto" (see module
        docstring). With a hybrid + cloud-provider config, a no-hint
        default call stays local, a heavy-hint default call still hits the
        cloud leg, and an explicit fast call stays local. Transport is
        faked at llm_router._default_opener; route_chat is fully real.
        """
        llm_router.reset_ollama_breaker()
        srv = _load_daw_mcp_server()
        with tempfile.TemporaryDirectory() as tmp:
            cfg_path = str(Path(tmp) / "ai_brain_config.json")
            llm_router.save_config(
                {"routing_mode": "hybrid", "provider": "openrouter"},
                cfg_path)
            with patch.dict(os.environ,
                            {"OPENROUTER_API_KEY": _FAKE_KEY}), \
                    patch.object(llm_router, "_default_opener",
                                 lambda: _fake_opener_factory()):
                default_no_hint = asyncio.run(srv.ask_hybrid_brain(
                    "Explain sidechaining", config_path=cfg_path))
                self.assertEqual(default_no_hint["provider_used"], "ollama")
                self.assertEqual(default_no_hint["text"], "answered")
                self.assertNotIn(_FAKE_KEY, str(default_no_hint))
                default_heavy_hint = asyncio.run(srv.ask_hybrid_brain(
                    "plan an arrangement", config_path=cfg_path))
                self.assertEqual(default_heavy_hint["provider_used"], "openrouter")
                self.assertEqual(default_heavy_hint["text"], "answered")
                fast = asyncio.run(srv.ask_hybrid_brain(
                    "plan an arrangement", task_tier="fast",
                    config_path=cfg_path))
                self.assertEqual(fast["provider_used"], "ollama")
                self.assertEqual(fast["text"], "answered")


if __name__ == "__main__":
    unittest.main()
