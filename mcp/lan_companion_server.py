"""WO-041: opt-in LAN web companion for the VO Booth and RPG Soundboard.

Standard library only. The HTTP listener is OFF unless the user starts this
process. It authenticates with a rotating 6-digit PIN plus an HMAC-signed
HttpOnly session cookie, rate-limits failed PINs, and forwards ONLY the
explicit allow-list below to the local DAW JSON-RPC socket. There is no
generic RPC passthrough, file browser or shell.

The DAW IPC endpoint is a raw TCP JSON-RPC socket (127.0.0.1:9450) with a
first-frame auth token, despite the work order spelling it as an http:// URL:
--rpc-url is parsed for host/port and the scheme is documented, not used.
"""

from __future__ import annotations

import argparse
import hashlib
import hmac
import json
import os
import secrets
import socket
import threading
import time
from collections import defaultdict, deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

APP_NAME = "Toxic Creationz Studio LAN Companion"
COOKIE_NAME = "tcs_companion_session"
MAX_BODY_BYTES = 16 * 1024
RPC_TIMEOUT_SEC = 2.0
RATE_LIMIT_MAX_FAILURES = 5
RATE_LIMIT_WINDOW_SEC = 60.0
SESSION_TTL_SEC = 12 * 60 * 60

# Route -> DAW JSON-RPC method. This table IS the security boundary: the
# companion can forward nothing that is not listed here.
ROUTES: dict[tuple[str, str], str] = {
    ("POST", "/api/transport/play"): "transport.play",
    ("POST", "/api/transport/stop"): "transport.stop",
    ("POST", "/api/transport/record"): "transport.record",
    ("POST", "/api/vo/punch_and_roll"): "vo.punch_and_roll",
    ("POST", "/api/vo/adr_cue"): "vo.trigger_adr_cue",
    ("POST", "/api/vo/tag_take"): "vo.tag_take",
    ("GET", "/api/vo/script"): "vo.get_script_state",
    ("POST", "/api/vo/script_step"): "vo.step_script",
    ("GET", "/api/soundboard/state"): "soundboard.get_state",
    ("POST", "/api/soundboard/trigger"): "soundboard.trigger_pad",
    ("POST", "/api/soundboard/stop_all"): "soundboard.stop_all",
    ("POST", "/api/soundboard/gain"): "soundboard.set_master_gain",
    ("GET", "/api/status"): "session.get_status",
}

ALLOWED_RPC_METHODS: tuple[str, ...] = tuple(sorted(set(ROUTES.values())))


class CompanionError(Exception):
    """Base class for companion forwarding errors."""


class DawOfflineError(CompanionError):
    """The local DAW JSON-RPC socket could not be reached."""


class DawRpcError(CompanionError):
    """The DAW answered with a JSON-RPC error."""


def _parse_rpc_endpoint(rpc_url: str) -> tuple[str, int]:
    parsed = urlparse(rpc_url if "://" in rpc_url else "tcp://" + rpc_url)
    host = parsed.hostname or "127.0.0.1"
    port = parsed.port or 9450
    return host, port


def _default_rpc_sender(rpc_host: str, rpc_port: int, method: str, params: dict) -> dict:
    token = os.environ.get("TCS_DAW_IPC_TOKEN", "")
    scope = os.environ.get("TCS_DAW_IPC_SCOPE", "mutate")

    try:
        with socket.create_connection((rpc_host, rpc_port), timeout=RPC_TIMEOUT_SEC) as sock:
            sock.settimeout(RPC_TIMEOUT_SEC)
            auth = json.dumps({"auth": token, "scope": scope}).encode("utf-8") + b"\n"
            request = json.dumps({"jsonrpc": "2.0", "id": 1, "method": method,
                                  "params": params or {}}).encode("utf-8") + b"\n"
            sock.sendall(auth + request)

            chunks = bytearray()
            while b"\n" not in chunks:
                block = sock.recv(4096)
                if not block:
                    break
                chunks.extend(block)
    except OSError as exc:
        raise DawOfflineError(f"DAW offline: {exc}") from exc

    raw = bytes(chunks).split(b"\n", 1)[0]
    if not raw:
        raise DawOfflineError("DAW closed the IPC connection")

    try:
        response = json.loads(raw.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise DawRpcError(f"DAW returned an invalid JSON-RPC frame: {exc}") from exc

    if "error" in response:
        error = response["error"]
        raise DawRpcError(str(error.get("message", "DAW RPC error")))

    result = response.get("result")
    return result if isinstance(result, dict) else {}


class LanCompanionServer:
    """Opt-in, PIN-authenticated HTTP front end for an allow-list of DAW RPCs."""

    def __init__(self, host: str = "0.0.0.0", port: int = 9460,
                 rpc_url: str = "http://127.0.0.1:9450",
                 rpc_sender=None, status_file: str | Path | None = None):
        self.host = host
        self.requested_port = int(port)
        self.rpc_url = rpc_url
        self.rpc_host, self.rpc_port = _parse_rpc_endpoint(rpc_url)
        self._rpc_sender = rpc_sender or (
            lambda method, params: _default_rpc_sender(self.rpc_host, self.rpc_port, method, params))
        self.status_file = Path(status_file) if status_file else None

        self.pin = self._generate_pin()
        self._hmac_key = secrets.token_bytes(32)
        self._sessions: dict[str, float] = {}
        self._failures: dict[str, deque[float]] = defaultdict(deque)
        self._lock = threading.Lock()

        self._httpd: ThreadingHTTPServer | None = None
        self._thread: threading.Thread | None = None

    # -- lifecycle ------------------------------------------------------
    def start(self) -> None:
        if self._httpd is not None:
            return

        companion = self

        class _Server(ThreadingHTTPServer):
            daemon_threads = True
            allow_reuse_address = True

            def __init__(self, address):
                super().__init__(address, _CompanionHandler)
                self.companion = companion

        self._httpd = _Server((self.host, self.requested_port))
        self._thread = threading.Thread(target=self._httpd.serve_forever,
                                        name="tcs-lan-companion", daemon=True)
        self._thread.start()
        self.write_status_file()

    def stop(self) -> None:
        httpd, thread = self._httpd, self._thread
        self._httpd = None
        self._thread = None
        if httpd is not None:
            httpd.shutdown()
            httpd.server_close()
        if thread is not None:
            thread.join(timeout=5.0)

    @property
    def port(self) -> int:
        if self._httpd is not None:
            return int(self._httpd.server_address[1])
        return self.requested_port

    def is_running(self) -> bool:
        return self._httpd is not None

    # -- auth -----------------------------------------------------------
    @staticmethod
    def _generate_pin() -> str:
        return f"{secrets.randbelow(1_000_000):06d}"

    def rotate_pin(self) -> str:
        with self._lock:
            self.pin = self._generate_pin()
            self._sessions.clear()
        self.write_status_file()
        return self.pin

    def check_pin(self, candidate: str) -> bool:
        return hmac.compare_digest(str(candidate), self.pin)

    def issue_session(self) -> str:
        token = secrets.token_urlsafe(24)
        with self._lock:
            self._sessions[token] = time.time() + SESSION_TTL_SEC
        signature = hmac.new(self._hmac_key, token.encode("utf-8"), hashlib.sha256).hexdigest()
        return f"{token}.{signature}"

    def validate_session(self, cookie_value: str | None) -> bool:
        if not cookie_value or "." not in cookie_value:
            return False
        token, signature = cookie_value.rsplit(".", 1)
        expected = hmac.new(self._hmac_key, token.encode("utf-8"), hashlib.sha256).hexdigest()
        if not hmac.compare_digest(signature, expected):
            return False
        with self._lock:
            expiry = self._sessions.get(token)
            if expiry is None or expiry < time.time():
                self._sessions.pop(token, None)
                return False
        return True

    def is_rate_limited(self, client_ip: str) -> bool:
        now = time.time()
        with self._lock:
            attempts = self._failures[client_ip]
            while attempts and now - attempts[0] > RATE_LIMIT_WINDOW_SEC:
                attempts.popleft()
            return len(attempts) >= RATE_LIMIT_MAX_FAILURES

    def record_failure(self, client_ip: str) -> None:
        with self._lock:
            self._failures[client_ip].append(time.time())

    def clear_failures(self, client_ip: str) -> None:
        with self._lock:
            self._failures.pop(client_ip, None)

    # -- forwarding -----------------------------------------------------
    def forward_rpc(self, method: str, params: dict) -> dict:
        if method not in ALLOWED_RPC_METHODS:
            raise DawRpcError(f"method not allowed: {method}")
        return self._rpc_sender(method, params or {})

    # -- discovery ------------------------------------------------------
    def get_lan_urls(self) -> list[str]:
        addresses: set[str] = set()
        probe = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            probe.settimeout(0.2)
            probe.connect(("10.255.255.255", 1))
            addresses.add(probe.getsockname()[0])
        except OSError:
            pass
        finally:
            probe.close()

        if not addresses:
            addresses.add("127.0.0.1")

        return [f"http://{address}:{self.port}" for address in sorted(addresses)]

    def write_status_file(self) -> None:
        if self.status_file is None:
            return
        try:
            self.status_file.parent.mkdir(parents=True, exist_ok=True)
            self.status_file.write_text(json.dumps({
                "urls": self.get_lan_urls(),
                "pin": self.pin,
                "port": self.port,
                "updated": time.time(),
            }), encoding="utf-8")
        except OSError:
            pass


class _CompanionHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"
    server_version = ""
    sys_version = ""

    @property
    def companion(self) -> LanCompanionServer:
        return self.server.companion  # type: ignore[attr-defined]

    def setup(self):
        super().setup()
        # Bound a stalled/slow-loris client instead of pinning a handler thread.
        self.connection.settimeout(10.0)

    # No server banner.
    def send_response(self, code, message=None):
        self.log_request(code)
        self.send_response_only(code, message)
        self.send_header("Date", self.date_time_string())

    def log_message(self, fmt, *args):
        if os.environ.get("TCS_COMPANION_QUIET") == "1":
            return
        print(f"[companion] {self.client_address[0]} {fmt % args}", flush=True)

    def _send_json(self, status: int, payload: dict, extra_headers: dict | None = None) -> None:
        body = json.dumps(payload, sort_keys=True).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        for name, value in (extra_headers or {}).items():
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(body)

    def _read_json_body(self) -> dict | None:
        length_header = self.headers.get("Content-Length", "0")
        try:
            length = int(length_header)
        except ValueError:
            return None
        if length < 0 or length > MAX_BODY_BYTES:
            raise ValueError("body too large")
        raw = self.rfile.read(length) if length else b""
        if not raw:
            return {}
        try:
            parsed = json.loads(raw.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError):
            return None
        return parsed if isinstance(parsed, dict) else None

    def _cookie_value(self) -> str | None:
        for part in (self.headers.get("Cookie") or "").split(";"):
            name, _, value = part.strip().partition("=")
            if name == COOKIE_NAME:
                return value
        return None

    def _is_authorized(self) -> bool:
        if self.companion.validate_session(self._cookie_value()):
            return True

        supplied_pin = self.headers.get("X-TCS-PIN", "")
        if not supplied_pin:
            return False

        client_ip = self.client_address[0]
        if self.companion.is_rate_limited(client_ip):
            return False
        if self.companion.check_pin(supplied_pin):
            self.companion.clear_failures(client_ip)
            return True

        self.companion.record_failure(client_ip)
        return False

    # -- verbs ----------------------------------------------------------
    def do_GET(self):
        self._dispatch("GET")

    def do_POST(self):
        self._dispatch("POST")

    def _dispatch(self, verb: str) -> None:
        path = urlparse(self.path).path

        if path == "/" and verb == "GET":
            self._serve_ui()
            return

        if path == "/api/health" and verb == "GET":
            self._send_json(200, {"ok": True, "app": APP_NAME})
            return

        # Read the bounded body exactly once for every POST, even when the
        # route is rejected: an unread body would be parsed as the next
        # request on a keep-alive connection.
        try:
            body = self._read_json_body() if verb == "POST" else {}
        except ValueError:
            self._send_json(413, {"error": "request body too large"})
            return

        if body is None:
            self._send_json(400, {"error": "invalid JSON object body"})
            return

        if path == "/api/auth" and verb == "POST":
            self._handle_auth(body)
            return

        if ".." in path or "\\" in path or not path.startswith("/api/"):
            self._send_json(404, {"error": "not found"})
            return

        route = ROUTES.get((verb, path))
        is_rotate = path == "/api/rotate_pin" and verb == "POST"

        # Unknown routes are 404 whether or not the caller is authenticated:
        # there is nothing to unlock, and no auth prompt for a non-route.
        if route is None and not is_rotate:
            self._send_json(404, {"error": "route not allowed"})
            return

        if not self._is_authorized():
            self._send_json(401, {"error": "unauthorized"})
            return

        if is_rotate:
            self._send_json(200, {"pin": self.companion.rotate_pin()})
            return

        validated = self._validate_params(path, body)
        if validated is None:
            self._send_json(400, {"error": "invalid parameters"})
            return

        try:
            result = self.companion.forward_rpc(route, validated)
        except DawOfflineError:
            self._send_json(503, {"error": "DAW offline"})
        except DawRpcError as exc:
            self._send_json(502, {"error": str(exc)})
        else:
            self._send_json(200, result)

    def _handle_auth(self, body: dict) -> None:
        client_ip = self.client_address[0]
        if self.companion.is_rate_limited(client_ip):
            self._send_json(429, {"error": "too many failed PIN attempts"})
            return

        if not self.companion.check_pin(str(body.get("pin", ""))):
            self.companion.record_failure(client_ip)
            self._send_json(401, {"error": "invalid PIN"})
            return

        self.companion.clear_failures(client_ip)
        cookie = (f"{COOKIE_NAME}={self.companion.issue_session()}; "
                  f"HttpOnly; SameSite=Strict; Path=/; Max-Age={SESSION_TTL_SEC}")
        self._send_json(200, {"ok": True}, {"Set-Cookie": cookie})

    @staticmethod
    def _validate_params(path: str, params: dict) -> dict | None:
        def as_int(key: str, default: int) -> int | None:
            value = params.get(key, default)
            if isinstance(value, bool) or not isinstance(value, (int, float)):
                return None
            return int(value)

        def as_float(key: str, default: float) -> float | None:
            value = params.get(key, default)
            if isinstance(value, bool) or not isinstance(value, (int, float)):
                return None
            return float(value)

        if path == "/api/soundboard/trigger":
            pad = as_int("padIndex", as_int("pad_index", 0) if "pad_index" in params else 0)
            if pad is None:
                return None
            return {"padIndex": max(0, min(15, pad)),
                    "velocity": max(0.0, min(1.0, as_float("velocity", 0.9) or 0.0))}

        if path == "/api/soundboard/gain":
            gain = as_float("gain", as_float("master_gain", 0.75) if "master_gain" in params else 0.75)
            if gain is None:
                return None
            return {"gain": max(0.0, min(1.0, gain))}

        if path == "/api/vo/tag_take":
            tag = str(params.get("tag", "A")).strip().upper()
            if tag not in ("A", "B", "C"):
                return None
            return {"tag": tag}

        if path == "/api/vo/script_step":
            delta = as_int("delta", 1)
            if delta is None:
                return None
            return {"delta": max(-16, min(16, delta))}

        return {}

    def _serve_ui(self) -> None:
        ui_path = Path(__file__).with_name("companion_ui.html")
        try:
            body = ui_path.read_bytes()
        except OSError:
            self._send_json(500, {"error": "companion UI missing"})
            return

        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(body)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=APP_NAME)
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=9460)
    parser.add_argument("--rpc-url", default="http://127.0.0.1:9450")
    parser.add_argument("--status-file", default="")
    parser.add_argument("--quiet", action="store_true",
                        help="Do not echo the PIN; use with --status-file for the DAW dialog.")
    args = parser.parse_args(argv)

    server = LanCompanionServer(args.host, args.port, args.rpc_url,
                                status_file=args.status_file or None)
    server.start()
    if not args.quiet:
        print(f"[companion] {APP_NAME} listening on {', '.join(server.get_lan_urls())}", flush=True)
        print(f"[companion] PIN: {server.pin}", flush=True)
        print(f"[companion] Allowed routes: {', '.join(sorted(ROUTES))}", flush=True)
    try:
        while True:
            time.sleep(1.0)
    except KeyboardInterrupt:
        pass
    finally:
        server.stop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
