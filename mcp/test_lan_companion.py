"""WO-041: LAN companion security and forwarding tests (stdlib only).

The HTTP listener runs for real on 127.0.0.1 with an ephemeral port; the DAW
JSON-RPC transport is injected, so no DAW is needed and no LAN interface is
opened by the test.
"""

from __future__ import annotations

import http.client
import json
import sys
import unittest
from pathlib import Path

_MCP_DIR = Path(__file__).resolve().parent
if str(_MCP_DIR) not in sys.path:
    sys.path.insert(0, str(_MCP_DIR))

from lan_companion_server import (  # noqa: E402
    ALLOWED_RPC_METHODS,
    DawOfflineError,
    LanCompanionServer,
    ROUTES,
)


class _FakeDaw:
    def __init__(self):
        self.calls: list[tuple[str, dict]] = []
        self.offline = False

    def __call__(self, method: str, params: dict) -> dict:
        if self.offline:
            raise DawOfflineError("DAW offline")
        self.calls.append((method, params))
        return {"ok": True, "method": method}


class LanCompanionTests(unittest.TestCase):
    def setUp(self) -> None:
        self.daw = _FakeDaw()
        self.server = LanCompanionServer("127.0.0.1", 0, rpc_sender=self.daw)
        self.server.start()
        self.port = self.server.port
        self.addCleanup(self.server.stop)

    # -- helpers --------------------------------------------------------
    def request(self, method: str, path: str, body=None, headers=None):
        connection = http.client.HTTPConnection("127.0.0.1", self.port, timeout=10)
        payload = None
        request_headers = dict(headers or {})
        if body is not None:
            payload = json.dumps(body).encode("utf-8")
            request_headers.setdefault("Content-Type", "application/json")
        try:
            connection.request(method, path, body=payload, headers=request_headers)
            response = connection.getresponse()
            raw = response.read()
            return response.status, dict(response.getheaders()), raw
        finally:
            connection.close()

    def login(self) -> dict:
        status, headers, _ = self.request("POST", "/api/auth", {"pin": self.server.pin})
        self.assertEqual(status, 200)
        cookie = headers.get("Set-Cookie", "")
        return {"Cookie": cookie.split(";", 1)[0]}

    # -- tests ----------------------------------------------------------
    def test_unauthenticated_requests_return_401(self) -> None:
        for path in ("/api/transport/play", "/api/soundboard/trigger"):
            status, _, _ = self.request("POST", path, {})
            self.assertEqual(status, 401, path)
        self.assertEqual(self.daw.calls, [])

    def test_wrong_pin_then_rate_limit_returns_429(self) -> None:
        for attempt in range(5):
            status, _, _ = self.request("POST", "/api/auth", {"pin": "000000" if self.server.pin != "000000" else "111111"})
            self.assertEqual(status, 401, f"attempt {attempt + 1}")

        status, _, _ = self.request("POST", "/api/auth", {"pin": "000000"})
        self.assertEqual(status, 429)

    def test_valid_pin_sets_strict_cookie_and_unlocks_routes(self) -> None:
        status, headers, _ = self.request("POST", "/api/auth", {"pin": self.server.pin})
        self.assertEqual(status, 200)

        cookie = headers.get("Set-Cookie", "")
        self.assertIn("HttpOnly", cookie)
        self.assertIn("SameSite=Strict", cookie)
        self.assertIn("Path=/", cookie)

        auth = {"Cookie": cookie.split(";", 1)[0]}
        status, _, _ = self.request("POST", "/api/transport/play", {}, auth)
        self.assertEqual(status, 200)
        self.assertEqual(self.daw.calls, [("transport.play", {})])

    def test_disallowed_routes_are_not_forwarded(self) -> None:
        auth = self.login()

        for path in ("/api/rpc", "/api/shell"):
            status, _, _ = self.request("POST", path, {"method": "audio.export_wav"}, auth)
            self.assertIn(status, (403, 404), path)

        status, _, _ = self.request("GET", "/../etc/passwd")
        self.assertIn(status, (403, 404))
        self.assertEqual(self.daw.calls, [])

    def test_exact_payloads_forwarded(self) -> None:
        auth = self.login()

        status, _, _ = self.request("POST", "/api/vo/punch_and_roll", {}, auth)
        self.assertEqual(status, 200)

        status, _, _ = self.request(
            "POST", "/api/soundboard/trigger", {"padIndex": 3, "velocity": 0.8}, auth)
        self.assertEqual(status, 200)

        self.assertEqual(self.daw.calls, [
            ("vo.punch_and_roll", {}),
            ("soundboard.trigger_pad", {"padIndex": 3, "velocity": 0.8}),
        ])

    def test_parameter_clamping(self) -> None:
        auth = self.login()

        self.request("POST", "/api/soundboard/trigger", {"padIndex": 99}, auth)
        self.request("POST", "/api/soundboard/gain", {"gain": 4.2}, auth)
        self.request("POST", "/api/vo/script_step", {"delta": -900}, auth)

        self.assertEqual(self.daw.calls[0], ("soundboard.trigger_pad", {"padIndex": 15, "velocity": 0.9}))
        self.assertEqual(self.daw.calls[1], ("soundboard.set_master_gain", {"gain": 1.0}))
        self.assertEqual(self.daw.calls[2], ("vo.step_script", {"delta": -16}))

    def test_offline_daw_returns_503(self) -> None:
        self.daw.offline = True
        auth = self.login()
        status, _, body = self.request("POST", "/api/transport/play", {}, auth)
        self.assertEqual(status, 503)
        self.assertEqual(json.loads(body)["error"], "DAW offline")

    def test_ui_served_without_external_cdn_urls(self) -> None:
        status, headers, raw = self.request("GET", "/")
        self.assertEqual(status, 200)
        self.assertIn("text/html", headers.get("Content-Type", ""))
        text = raw.decode("utf-8")
        self.assertNotIn("http://", text)
        self.assertNotIn("https://", text)

    def test_allowlist_is_the_documented_thirteen_routes(self) -> None:
        self.assertEqual(len(ROUTES), 13)
        self.assertEqual(len(ALLOWED_RPC_METHODS), 13)
        self.assertIn("soundboard.trigger_pad", ALLOWED_RPC_METHODS)
        self.assertNotIn("audio.export_wav", ALLOWED_RPC_METHODS)
        self.assertNotIn("configure_ai_brain", ALLOWED_RPC_METHODS)


if __name__ == "__main__":
    unittest.main()
