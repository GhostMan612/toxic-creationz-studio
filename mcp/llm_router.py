"""Zero-dependency OpenAI-compatible hybrid LLM router for Toxic Creationz Studio.

Local Ollama stays the fast/offline path; configured cloud ':free' providers
handle heavy tasks with automatic fallback.

API keys are environment-only. This module NEVER writes key material to disk:
there is no secrets file, no save_api_key, and no on-disk key fallback. Set
OPENROUTER_API_KEY, OPENCODE_API_KEY, or TCS_CUSTOM_LLM_API_KEY in the
environment of the process that runs the MCP server.

DECISION NEEDED (Q-08, Glenn's call): env-var-only is the safest default
because it writes no key material anywhere and needs no new dependency. The
alternative is the OS keyring (macOS Keychain / Windows Credential Manager /
Linux Secret Service) via a small ``keyring`` dependency. If Glenn prefers
the keyring, add a keyring backend here and keep env vars as the override;
do NOT reintroduce a plaintext JSON secrets file.
"""

from __future__ import annotations

import ipaddress
import json
import os
import random
import socket
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any

PRESETS: dict[str, dict[str, str]] = {
    "ollama": {"base_url": "http://127.0.0.1:11450/v1", "model": "qwen2.5:3b", "env": ""},
    "openrouter": {"base_url": "https://openrouter.ai/api/v1", "model": "openrouter/free", "env": "OPENROUTER_API_KEY"},
    "opencode": {"base_url": "https://opencode.ai/zen/v1", "model": "opencode/free", "env": "OPENCODE_API_KEY"},
    "custom": {"base_url": "", "model": "", "env": "TCS_CUSTOM_LLM_API_KEY"},
}

DEFAULT_CONFIG: dict[str, Any] = {
    "routing_mode": "hybrid",
    "provider": "ollama",
    "base_url": "",
    "model": "",
    "uvr5_models_dir": "",
    "uvr5_default_model": "",
    "uvr5_ensembles": {},
}

HEAVY_HINTS = (
    "arrangement", "fx-chain", "fx chain", "script", "remix", "coach", "plan",
    "critique", "song form", "lyrics", "storyboard",
)

# --- Transport limits (P-16) ---
# urllib's timeout= is per socket operation, so a slow drip would stall
# forever on it alone. These are TOTAL wall-clock deadlines per attempt,
# enforced by the chunked read in _read_capped.
OLLAMA_TOTAL_TIMEOUT_SECONDS = 30.0
CLOUD_TOTAL_TIMEOUT_SECONDS = 15.0
MAX_RESPONSE_BYTES = 4 * 1024 * 1024
_READ_CHUNK_SIZE = 64 * 1024
_PER_OP_TIMEOUT_SECONDS = 8.0

# --- Retry / circuit breaker (P-17) ---
# DECISION NOTE (D5, Glenn's call): the breaker lives HERE, in llm_router,
# in-process per MCP server process. No breaker was built in C++ GhostBrain
# in this PR; if Glenn wants the breaker in GhostBrain instead (or as well),
# that is a separate, C++-side change.
# Glenn's rule of 2 (M-D10): at most 2 network attempts per route_chat
# operation, total. A standalone Ollama leg therefore gets 2 attempts
# (initial + 1 retry); when the Ollama leg runs as the fallback after a
# cloud attempt, it gets 1 — the cloud leg already spent the other one
# (see route_chat below, which passes max_attempts=1 on that path).
OLLAMA_MAX_ATTEMPTS = 2
_RETRY_BASE_SECONDS = 0.25
OLLAMA_BREAKER_FAILURES = 5
OLLAMA_BREAKER_OPEN_SECONDS = 30.0
_ollama_breaker = {"failures": 0, "opened_until": 0.0}

_APP_CONFIG_DIR = Path.home() / "Documents" / "Toxic Creationz Studio"
_CONFIG_FILE_NAME = "ai_brain_config.json"
_LEGACY_SECRETS_FILE_NAME = "ai_brain_secrets.json"


class UnsafeBaseUrlError(ValueError):
    """Raised when a configured base_url fails the SSRF safety check (P-02)."""


class OllamaCircuitOpenError(RuntimeError):
    """Raised when the Ollama circuit breaker is open (P-17)."""


# Non-routable space an SSRF probe can actually reach. 198.18.0.0/15
# (benchmarking) is deliberately NOT in this set: ipaddress flags it
# is_private, but it is also where some sandboxed resolvers answer the pinned
# preset hosts. The pinned name is the allowlist for presets, so the preset
# check uses this narrower set; literal IPs and custom-provider hosts get the
# strict is_private check in _ip_is_strictly_private below.
_PRIVATE_NETWORKS = tuple(
    ipaddress.ip_network(net)
    for net in (
        "10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16",  # RFC1918
        "100.64.0.0/10",  # CGNAT, shared address space
        "192.0.2.0/24", "198.51.100.0/24", "203.0.113.0/24",  # TEST-NET documentation
        "fc00::/7",  # IPv6 unique-local
        "2001:db8::/32",  # IPv6 documentation
    )
)


def _ip_is_forbidden(ip: Any) -> bool:
    """True for addresses an SSRF must never reach (narrow set, see above)."""
    if ip.is_loopback or ip.is_link_local or ip.is_multicast or ip.is_unspecified or ip.is_reserved:
        return True
    mapped = getattr(ip, "ipv4_mapped", None)
    if mapped is not None and _ip_is_forbidden(mapped):
        return True
    return any(
        ip.version == net.version and ip in net for net in _PRIVATE_NETWORKS
    )


def _ip_is_strictly_private(ip: Any) -> bool:
    """Narrow set plus everything ipaddress calls private (custom hosts)."""
    return _ip_is_forbidden(ip) or bool(ip.is_private)


def _resolved_ips(host: str, port: int) -> list[Any]:
    infos = socket.getaddrinfo(host, port, proto=socket.IPPROTO_TCP)
    ips: list[Any] = []
    for info in infos:
        try:
            ips.append(ipaddress.ip_address(info[4][0]))
        except ValueError:
            continue
    return ips


def assert_safe_base_url(base_url: str, provider: str) -> str:
    """Validate a base_url before any key-bearing request may use it (P-02).

    Enforced at config time (save_config) AND at route time (route_chat),
    so a hand-edited config file cannot smuggle an unsafe URL past the save
    path. Returns the normalized base URL (trailing slash stripped); an empty
    base_url returns the preset default for the provider.
    Raises UnsafeBaseUrlError on any violation.
    """
    raw = (base_url or "").strip()
    if not raw:
        return PRESETS[provider]["base_url"]
    parsed = urllib.parse.urlparse(raw)
    if parsed.scheme not in ("http", "https"):
        raise UnsafeBaseUrlError(f"base_url scheme must be http(s): {raw!r}")
    if parsed.username or parsed.password:
        raise UnsafeBaseUrlError("base_url must not contain userinfo (credentials in URL)")
    host = parsed.hostname
    if not host:
        raise UnsafeBaseUrlError(f"base_url has no hostname: {raw!r}")
    try:
        port = parsed.port
    except ValueError:
        raise UnsafeBaseUrlError(f"base_url has an invalid port: {raw!r}") from None
    effective_port = port if port is not None else (443 if parsed.scheme == "https" else 80)

    if provider == "ollama":
        # Ollama is 127.0.0.1:11450 ONLY.
        if host != "127.0.0.1" or effective_port != 11450:
            raise UnsafeBaseUrlError(
                f"Ollama base_url must be 127.0.0.1:11450, got: {raw!r}")
        return raw.rstrip("/")

    if provider in ("openrouter", "opencode"):
        preset_host = urllib.parse.urlparse(PRESETS[provider]["base_url"]).hostname
        if parsed.scheme != "https":
            raise UnsafeBaseUrlError(
                f"base_url for {provider} must use https, got: {raw!r}")
        if host != preset_host:
            raise UnsafeBaseUrlError(
                f"base_url for {provider} must use the preset host {preset_host}, got: {raw!r}")
        if port is not None and port != 443:
            raise UnsafeBaseUrlError(
                f"base_url for {provider} must use the preset port 443, got: {raw!r}")
        # Defense in depth: resolved preset IPs must not be SSRF-dangerous
        # (DNS-rebinding guard). A resolver outage must not break the pinned
        # path, so DNS failure here is tolerated — the name pin is the
        # control; a resolution TO a dangerous address is refused.
        try:
            ips = _resolved_ips(host, 443)
        except OSError:
            return raw.rstrip("/")
        for ip in ips:
            if _ip_is_forbidden(ip):
                raise UnsafeBaseUrlError(
                    f"base_url for {provider} resolves to a forbidden address: {host} -> {ip}")
        return raw.rstrip("/")

    # Custom provider.
    # DECISION NEEDED (D2, Glenn's call): are `custom` providers allowed at
    # all? Safest default implemented here: custom URLs are allowed, but a
    # private-IP custom URL is always refused; the allowlist for custom
    # providers is not invented here. If Glenn decides custom providers are
    # disallowed, delete this branch and raise here instead.
    try:
        literal = ipaddress.ip_address(host)
    except ValueError:
        literal = None
    if literal is not None:
        if _ip_is_strictly_private(literal):
            raise UnsafeBaseUrlError(
                f"custom base_url is a non-public address: {raw!r}")
        return raw.rstrip("/")
    try:
        ips = _resolved_ips(host, effective_port)
    except OSError as exc:
        raise UnsafeBaseUrlError(
            f"custom base_url hostname does not resolve: {host!r}") from exc
    if not ips:
        raise UnsafeBaseUrlError(f"custom base_url hostname does not resolve: {host!r}")
    for ip in ips:
        if _ip_is_strictly_private(ip):
            raise UnsafeBaseUrlError(
                f"custom base_url resolves to a non-public address: {host} -> {ip}")
    return raw.rstrip("/")


def _allowed_config_roots() -> list[Path]:
    # The config jail (P-03): the app config directory, plus the system temp
    # directory so tests and one-off operator overrides can use an isolated
    # config without touching the real one. Everywhere else is refused.
    return [_APP_CONFIG_DIR, Path(tempfile.gettempdir())]


def _require_inside_config_jail(candidate: Path) -> Path:
    # Shared jail helper (P-03): resolve + is_relative_to, same model as
    # voice_clone_worker.resolve_inside.
    from voice_clone_worker import require_inside

    try:
        return require_inside(_allowed_config_roots(), candidate)
    except ValueError as exc:
        raise ValueError(
            f"Config path escapes the AI-brain config jail "
            f"(allowed: {_APP_CONFIG_DIR} or the system temp dir): "
            f"{candidate.resolve()}"
        ) from exc


def config_path(path: str | Path | None = None) -> Path:
    if path is None:
        return _APP_CONFIG_DIR / _CONFIG_FILE_NAME
    return _require_inside_config_jail(Path(path))


def _remove_legacy_secrets_file(path: str | Path | None = None) -> None:
    """Delete the pre-recon6 plaintext secrets file, if one exists (Q-08).

    Keys used to be stored as plaintext JSON in ai_brain_secrets.json next
    to the config file. That file is deleted on first load after the
    migration; keys must be supplied via environment variables from now on.
    Best-effort: never raises.
    """
    try:
        target = config_path(path).with_name(_LEGACY_SECRETS_FILE_NAME)
    except ValueError:
        return
    try:
        if target.is_file():
            target.unlink()
            print(
                f"[llm_router] Removed legacy plaintext API-key file: {target}",
                file=sys.stderr,
            )
    except OSError:
        pass


def load_config(path: str | Path | None = None) -> dict[str, Any]:
    _remove_legacy_secrets_file(path)
    cfg = dict(DEFAULT_CONFIG)
    try:
        target = config_path(path)
    except ValueError:
        # A config we refuse to read is the same as no config.
        return cfg
    if target.is_file():
        try:
            loaded = json.loads(target.read_text(encoding="utf-8"))
            if isinstance(loaded, dict):
                cfg.update({k: v for k, v in loaded.items() if k in DEFAULT_CONFIG})
        except (OSError, ValueError):
            pass
    return cfg


def save_config(settings: dict[str, Any], path: str | Path | None = None) -> dict[str, Any]:
    cfg = load_config(path)
    for key in DEFAULT_CONFIG:
        if key in settings:
            cfg[key] = settings[key]
    if cfg["routing_mode"] not in ("local_only", "cloud_primary", "hybrid"):
        raise ValueError(f"Invalid routing_mode: {cfg['routing_mode']!r}")
    if cfg["provider"] not in PRESETS:
        raise ValueError(f"Invalid provider: {cfg['provider']!r}")
    assert_safe_base_url(str(cfg.get("base_url") or ""), cfg["provider"])
    target = config_path(path)  # raises ValueError outside the jail
    target.parent.mkdir(parents=True, exist_ok=True)
    # Atomic write (also closes the non-atomic half of F-15, subsumed here).
    tmp = target.with_name(target.name + ".tmp")
    tmp.write_text(json.dumps(cfg, indent=2), encoding="utf-8")
    os.replace(tmp, target)
    return cfg


def _api_key(provider: str) -> str:
    """API keys come from the environment only (Q-08). No disk fallback."""
    env_name = PRESETS[provider]["env"]
    if env_name:
        return os.environ.get(env_name, "")
    return ""


def _endpoint(cfg: dict[str, Any], provider: str) -> tuple[str, str]:
    preset = PRESETS[provider]
    if provider == "ollama":
        # The local leg is pinned to 127.0.0.1:11450; a configured base_url
        # applies to the cloud provider only, so it can never hijack the
        # local fallback leg (P-02).
        base = preset["base_url"]
    else:
        base = str(cfg.get("base_url") or preset["base_url"]).rstrip("/")
    model = str(cfg.get("model") or preset["model"])
    return f"{base}/chat/completions", model


def _task_tier(prompt: str, requested: str = "auto") -> str:
    if requested in ("fast", "heavy"):
        return requested
    lowered = prompt.lower()
    return "heavy" if any(hint in lowered for hint in HEAVY_HINTS) else "fast"


class _NoRedirectHandler(urllib.request.HTTPRedirectHandler):
    """Refuse redirects: a key-bearing POST must never follow a redirect to
    an unvetted host (P-16). Returning None makes urllib raise HTTPError."""

    def redirect_request(self, req, fp, code, msg, headers, newurl):  # noqa: N802
        return None


_NO_REDIRECT_OPENER: Any = None


def _default_opener() -> Any:
    """Non-redirecting opener with the urlopen call signature (request, timeout).

    NOTE: OpenerDirector itself is NOT callable, so this returns its bound
    .open method rather than the opener object.
    """
    global _NO_REDIRECT_OPENER
    if _NO_REDIRECT_OPENER is None:
        _NO_REDIRECT_OPENER = urllib.request.build_opener(_NoRedirectHandler())
    return _NO_REDIRECT_OPENER.open


def _read_capped(response: Any, total_timeout: float, deadline: float) -> bytes:
    """Read a response body in chunks under a total deadline and a cap (P-16).

    urllib's timeout= is per socket operation, so a slow drip would stall
    forever without this deadline check between chunks. Raises TimeoutError
    past the deadline and ValueError past the 4 MiB cap.
    """
    chunks: list[bytes] = []
    total = 0
    while True:
        if time.monotonic() >= deadline:
            raise TimeoutError(
                f"LLM response exceeded total deadline of {total_timeout:.0f}s")
        chunk = response.read(_READ_CHUNK_SIZE)
        if not chunk:
            break
        total += len(chunk)
        if total > MAX_RESPONSE_BYTES:
            raise ValueError(
                f"LLM response exceeded {MAX_RESPONSE_BYTES} byte cap")
        chunks.append(chunk)
    return b"".join(chunks)


def _chat(url: str, model: str, key: str, prompt: str, opener: Any,
          total_timeout: float) -> str:
    """POST one chat completion over urllib (no httpx — see note below).

    NOTE (P-16, adapter half): no vendored SDK adapters exist in this repo
    (zero httpx/requests/aiohttp in mcp/, no LLM SDK in requirements), so
    there is no SDK timeout/retry behaviour to fix here — SDK timeout/retry
    is unverifiable from this VM and must not be assumed. Any future
    SDK-based adapter must match these invariants: per-call timeout, a total
    wall-clock deadline, a response cap, and no redirects on key-bearing
    POSTs.

    NOTE (D3, Glenn's call): httpx-vs-urllib-first stays open. This keeps the
    urllib shape — per-phase timeouts, total deadlines, response cap,
    non-redirecting opener — and does NOT add httpx. If Glenn picks httpx,
    the same invariants must be re-implemented on the httpx client.
    """
    payload = json.dumps({
        "model": model,
        "messages": [{"role": "user", "content": prompt}],
        "stream": False,
    }).encode("utf-8")
    headers = {"Content-Type": "application/json"}
    if key:
        headers["Authorization"] = f"Bearer {key}"
    request = urllib.request.Request(url, data=payload, headers=headers, method="POST")
    deadline = time.monotonic() + total_timeout
    per_op = min(_PER_OP_TIMEOUT_SECONDS, total_timeout)
    with opener(request, timeout=per_op) as response:
        raw = _read_capped(response, total_timeout, deadline)
    body = json.loads(raw.decode("utf-8"))
    return str(body["choices"][0]["message"]["content"])


def reset_ollama_breaker() -> None:
    """Reset the in-process Ollama circuit breaker (tests / operator recovery)."""
    _ollama_breaker["failures"] = 0
    _ollama_breaker["opened_until"] = 0.0


def _ollama_breaker_open() -> bool:
    if _ollama_breaker["failures"] < OLLAMA_BREAKER_FAILURES:
        return False
    if time.monotonic() < _ollama_breaker["opened_until"]:
        return True
    _ollama_breaker["failures"] = 0
    _ollama_breaker["opened_until"] = 0.0
    return False


def _record_ollama_failure() -> None:
    _ollama_breaker["failures"] += 1
    if _ollama_breaker["failures"] >= OLLAMA_BREAKER_FAILURES:
        _ollama_breaker["opened_until"] = time.monotonic() + OLLAMA_BREAKER_OPEN_SECONDS


def _record_ollama_success() -> None:
    _ollama_breaker["failures"] = 0
    _ollama_breaker["opened_until"] = 0.0


def _retry_delay(attempt: int) -> float:
    """Jittered backoff between Ollama attempts: uniform(0, base * 2**attempt)."""
    return random.uniform(0.0, _RETRY_BASE_SECONDS * (2 ** attempt))


def _ollama_chat_with_retry(url: str, model: str, prompt: str, opener: Any,
                            max_attempts: int = OLLAMA_MAX_ATTEMPTS) -> str:
    """Ollama leg with retry (P-17). Transport errors only (OSError/URLError).

    Retry budget vs the overall ladder (M-D10, Glenn's rule of 2): at most
    2 network attempts per route_chat operation, TOTAL. max_attempts is the
    Ollama leg's own cap: 2 for a standalone Ollama call, 1 when the leg
    runs as the fallback after a cloud attempt (route_chat passes 1 there —
    the cloud leg already spent one attempt). There is no second ladder
    pass and no cloud-leg retry.
    """
    last_exc: Exception | None = None
    for attempt in range(max_attempts):
        try:
            text = _chat(url, model, "", prompt, opener, OLLAMA_TOTAL_TIMEOUT_SECONDS)
        except (OSError, urllib.error.URLError) as exc:
            last_exc = exc
            if attempt + 1 < max_attempts:
                time.sleep(_retry_delay(attempt))
                continue
            raise
        _record_ollama_success()
        return text
    assert last_exc is not None  # unreachable; keeps type checkers honest
    raise last_exc


def _route_ollama_or_local(
    prompt: str,
    cfg: dict[str, Any],
    opener: Any,
    cloud_reason: str | None = None,
    max_attempts: int = OLLAMA_MAX_ATTEMPTS,
) -> dict[str, str | None]:
    """Ollama leg (retry + breaker), then the deterministic local fallback."""
    url, model = _endpoint(cfg, "ollama")
    if _ollama_breaker_open():
        return {"text": local_answer(prompt), "provider_used": "local-fallback",
                "model_used": "deterministic",
                "fallback_reason": cloud_reason or "ollama_circuit_open"}
    try:
        text = _ollama_chat_with_retry(url, model, prompt, opener, max_attempts)
    except (OSError, urllib.error.URLError, ValueError, KeyError) as exc:
        _record_ollama_failure()
        return {"text": local_answer(prompt), "provider_used": "local-fallback",
                "model_used": "deterministic",
                "fallback_reason": cloud_reason or type(exc).__name__}
    return {"text": text, "provider_used": "ollama", "model_used": model,
            "fallback_reason": cloud_reason}


def local_answer(prompt: str) -> str:
    """Deterministic offline fallback — never contacts the network."""
    return f"Local deterministic response to: {prompt.strip()[:120]}"


def route_chat(
    prompt: str,
    task_tier: str = "auto",
    settings: dict[str, Any] | None = None,
    config_file: str | Path | None = None,
    opener: Any = None,
) -> dict[str, str | None]:
    """Route a chat completion, falling back to Ollama then deterministic local."""
    cfg = dict(load_config(config_file))
    if settings:
        cfg.update({k: v for k, v in settings.items() if k in DEFAULT_CONFIG})
    mode = cfg["routing_mode"]
    provider = cfg["provider"]
    tier = _task_tier(prompt, task_tier)
    opener = opener or _default_opener()

    use_cloud = mode == "cloud_primary" or (mode == "hybrid" and tier == "heavy")
    if mode == "local_only" or not use_cloud or provider == "ollama":
        return _route_ollama_or_local(prompt, cfg, opener)

    # Cloud leg: single attempt, no retry (see _ollama_chat_with_retry).
    cloud_base = str(cfg.get("base_url") or PRESETS[provider]["base_url"]).rstrip("/")
    try:
        assert_safe_base_url(cloud_base, provider)
    except UnsafeBaseUrlError as exc:
        return _route_ollama_or_local(prompt, cfg, opener,
                                      cloud_reason=type(exc).__name__)
    url, model = _endpoint(cfg, provider)
    key = _api_key(provider)
    if not key:
        return _route_ollama_or_local(prompt, cfg, opener, cloud_reason="no_api_key")
    try:
        text = _chat(url, model, key, prompt, opener, CLOUD_TOTAL_TIMEOUT_SECONDS)
        return {"text": text, "provider_used": provider, "model_used": model,
                "fallback_reason": None}
    except (OSError, urllib.error.URLError, ValueError, KeyError) as exc:
        # M-D10: the cloud leg already spent 1 of the 2-attempt budget, so
        # the Ollama fallback gets exactly 1 attempt here. (The unsafe-URL
        # and no-key paths above made no cloud attempt, so they keep the
        # default 2.)
        return _route_ollama_or_local(prompt, cfg, opener,
                                      cloud_reason=type(exc).__name__,
                                      max_attempts=1)
