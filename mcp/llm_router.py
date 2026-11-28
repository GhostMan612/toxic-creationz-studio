"""Zero-dependency OpenAI-compatible hybrid LLM router for Toxic Creationz Studio.

Local Ollama stays the fast/offline path; configured cloud ':free' providers
handle heavy tasks with automatic fallback. API keys are read from environment
or a local OS user secrets file and are NEVER returned in metadata.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
import urllib.error
import urllib.request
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
}

HEAVY_HINTS = (
    "arrangement", "fx-chain", "fx chain", "script", "remix", "coach", "plan",
    "critique", "song form", "lyrics", "storyboard",
)


def config_path(path: str | Path | None = None) -> Path:
    if path is not None:
        return Path(path)
    return (Path.home() / "Documents" / "Toxic Creationz Studio" / "ai_brain_config.json")


def secrets_path(path: str | Path | None = None) -> Path:
    if path is not None:
        return Path(path).with_name("ai_brain_secrets.json")
    return (Path.home() / "Documents" / "Toxic Creationz Studio" / "ai_brain_secrets.json")


def load_config(path: str | Path | None = None) -> dict[str, Any]:
    cfg = dict(DEFAULT_CONFIG)
    target = config_path(path)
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
    target = config_path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(cfg, indent=2), encoding="utf-8")
    return cfg


def save_api_key(key: str, path: str | Path | None = None) -> None:
    target = secrets_path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps({"api_key": key}), encoding="utf-8")


def _api_key(provider: str, path: str | Path | None = None) -> str:
    env_name = PRESETS[provider]["env"]
    if env_name and os.environ.get(env_name):
        return os.environ[env_name]
    target = secrets_path(path)
    if target.is_file():
        try:
            return str(json.loads(target.read_text(encoding="utf-8")).get("api_key", ""))
        except (OSError, ValueError):
            pass
    return ""


def _endpoint(cfg: dict[str, Any], provider: str) -> tuple[str, str]:
    preset = PRESETS[provider]
    base = str(cfg.get("base_url") or preset["base_url"]).rstrip("/")
    model = str(cfg.get("model") or preset["model"])
    return f"{base}/chat/completions", model


def _task_tier(prompt: str, requested: str = "auto") -> str:
    if requested in ("fast", "heavy"):
        return requested
    lowered = prompt.lower()
    return "heavy" if any(hint in lowered for hint in HEAVY_HINTS) else "fast"


def _chat(url: str, model: str, key: str, prompt: str, opener: Any) -> str:
    payload = json.dumps({
        "model": model,
        "messages": [{"role": "user", "content": prompt}],
        "stream": False,
    }).encode("utf-8")
    headers = {"Content-Type": "application/json"}
    if key:
        headers["Authorization"] = f"Bearer {key}"
    request = urllib.request.Request(url, data=payload, headers=headers, method="POST")
    with opener(request, timeout=8) as response:
        body = json.loads(response.read().decode("utf-8"))
    return str(body["choices"][0]["message"]["content"])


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
    opener = opener or urllib.request.urlopen

    use_cloud = mode == "cloud_primary" or (mode == "hybrid" and tier == "heavy")
    if mode == "local_only" or not use_cloud or provider == "ollama":
        url, model = _endpoint(cfg, "ollama")
        try:
            return {"text": _chat(url, model, "", prompt, opener),
                    "provider_used": "ollama", "model_used": model, "fallback_reason": None}
        except (OSError, urllib.error.URLError, ValueError, KeyError) as exc:
            return {"text": local_answer(prompt), "provider_used": "local-fallback",
                    "model_used": "deterministic", "fallback_reason": type(exc).__name__}

    url, model = _endpoint(cfg, provider)
    key = _api_key(provider, config_file)
    if not key:
        reason = "no_api_key"
    else:
        try:
            text = _chat(url, model, key, prompt, opener)
            return {"text": text, "provider_used": provider, "model_used": model,
                    "fallback_reason": None}
        except (OSError, urllib.error.URLError, ValueError, KeyError) as exc:
            reason = type(exc).__name__
    try:
        ollama_url, ollama_model = _endpoint(cfg, "ollama")
        return {"text": _chat(ollama_url, ollama_model, "", prompt, opener),
                "provider_used": "ollama", "model_used": ollama_model,
                "fallback_reason": reason}
    except (OSError, urllib.error.URLError, ValueError, KeyError):
        return {"text": local_answer(prompt), "provider_used": "local-fallback",
                "model_used": "deterministic", "fallback_reason": reason}
