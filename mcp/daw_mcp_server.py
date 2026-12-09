"""Toxic Creationz Studio AI co-producer bridge.

Out-of-process FastMCP server that speaks newline-delimited JSON-RPC 2.0 to the
DAW's native DawIpcServer on 127.0.0.1:9450. Start the DAW first, then run:

    pip install -r mcp/requirements.txt
    python mcp/daw_mcp_server.py

Recon6-AUTH (Q-01/P-01): the IPC bridge is authenticated and scope-gated.

The DAW mints a random per-launch loopback token (never persisted to disk)
and requires it as the first frame on every IPC connection. This bridge
reads the token from TCS_DAW_IPC_TOKEN and sends it on every call; without
it, send_daw_rpc fails closed before connecting. Get the token from the
DAW's stdout handshake line ("[DAW_IPC] listening ... token=<hex>"), or
pre-share one by setting TCS_DAW_IPC_TOKEN in the environment before
launching both processes (the reliable path for a GUI double-click launch).

The token carries a scope (TCS_DAW_IPC_SCOPE, default "read_only"): every
one of the 83 tools is mapped in TOOL_SCOPES to READ_ONLY / MUTATE /
DESTRUCTIVE, and require_scope enforces the mapping before dispatch — a
tool called without its required scope fails with a clear error instead of
silently succeeding. The DAW enforces the same read-only line on its side,
so a read-only token cannot mutate even over a raw socket.

Consent gate (REA spec 05, mcp/consent_gate.py): when TCS_CONSENT_GATE=1,
MUTATE / DESTRUCTIVE tools additionally need a per-request approval for
that exact (tool, arguments) call, from the chores-only classes only,
with an extra confirmation for destructive actions. Default OFF — with
the flag off, require_scope behaves exactly as before. Rollout
(default-on vs opt-in) and the final chores-only list are Glenn's call.
"""

import asyncio
import atexit
import functools
import hashlib
import inspect
import json
import logging
import os
from enum import IntEnum
from pathlib import Path
import re
import shutil
import signal
import socket
import sys
import threading
import time
from typing import Any

from mcp.server.fastmcp import FastMCP
from pydantic import BaseModel, Field

_MCP_DIR = str(Path(__file__).resolve().parent)
if _MCP_DIR not in sys.path:
    sys.path.insert(0, _MCP_DIR)

from ai_audio_worker import (
    generate_stem,
    generate_vo_practice_script as generate_vo_practice_script_worker,
    parse_uvr5_stem_name,
    separate_stems,
)
from magenta_worker import (
    generate_magenta_drums as generate_magenta_drums_worker,
    generate_magenta_melody as generate_magenta_melody_worker,
    generate_magenta_music_vae as generate_magenta_music_vae_worker,
    generate_magenta_performance as generate_magenta_performance_worker,
    list_magenta_models as list_magenta_models_worker,
)
from consent_gate import CONSENT_GATE
from mcp_guards import (
    IDEMPOTENCY_REGISTRY,
    RPC_BUDGETS,
    RPC_CONNECT_TIMEOUT,
    concurrency_slot,
    current_stop_event,
    emit_progress,
    resolve_rpc_budget,
    run_worker,
)

mcp = FastMCP("Toxic Creationz Studio Co-Producer")

DAW_HOST = "127.0.0.1"
DAW_PORT = 9450

# Q-01/P-01: loopback IPC token and scope, shared with the DAW (which reads
# the same variables when it mints its per-launch token). The scope defaults
# to read_only in both processes; raise it only by relaunching both with
# TCS_DAW_IPC_SCOPE=mutate (or destructive) — a session can never escalate
# past the scope the DAW issued its token with.
DAW_IPC_TOKEN_ENV = "TCS_DAW_IPC_TOKEN"
DAW_IPC_SCOPE_ENV = "TCS_DAW_IPC_SCOPE"

_rpc_counter = 0

#: JSON-RPC id of the most recent DAW call (W2-15k / P-15). send_daw_rpc
#: records it here so the per-tool log line joins to the DAW-side audit
#: line by id; the id is never returned to the MCP caller.
_last_rpc_id: int | None = None


def get_last_rpc_id() -> int | None:
    """JSON-RPC id of the most recent DAW call, or None if none yet."""
    return _last_rpc_id


# W2-15k (P-15): observability — stdlib logging ONLY (no structlog, no
# OpenTelemetry, no Alembic — those are decisions, not drive-bys).
# Logs go to stderr ONLY: stdout is the stdio MCP transport, and a stray
# line there corrupts the protocol. One line per tool call (see
# require_scope): tool name, JSON-RPC id, redacted params summary,
# duration_ms, outcome.
_TCS_LOGGER = logging.getLogger("tcs.mcp")
if not _TCS_LOGGER.handlers:
    _stderr_handler = logging.StreamHandler(sys.stderr)
    _stderr_handler.setFormatter(
        logging.Formatter("%(asctime)s %(levelname)s %(name)s %(message)s")
    )
    _TCS_LOGGER.addHandler(_stderr_handler)
_TCS_LOGGER.setLevel(logging.INFO)
_TCS_LOGGER.propagate = False

#: Param names whose values must never reach a log line (W2-15k). The
#: tools take no API key today (Q-08: keys are environment-only), but the
#: scrubber is the guard for any future secret-bearing param.
_SECRET_PARAM_SUBSTRINGS = ("api_key", "apikey", "token", "secret", "password", "authorization")


def _redact_params(params: dict[str, Any]) -> dict[str, Any]:
    """Summarize tool params for a log line, redacting secret values."""
    summary: dict[str, Any] = {}
    for key, value in params.items():
        lowered = str(key).lower()
        if any(secret in lowered for secret in _SECRET_PARAM_SUBSTRINGS):
            summary[key] = "[redacted]"
            continue
        text = value if isinstance(value, (str, int, float, bool)) else repr(value)
        text = str(text)
        summary[key] = text[:120] + ("..." if len(text) > 120 else "")
    return summary


def _log_tool_call(
    tool_name: str,
    params: dict[str, Any],
    duration_ms: float,
    outcome: str,
    error: str | None = None,
) -> None:
    """Emit the single per-tool-call log line (stderr only)."""
    record: dict[str, Any] = {
        "event": "tool_call",
        "tool": tool_name,
        "rpc_id": _last_rpc_id,
        "params": _redact_params(params),
        "duration_ms": round(duration_ms, 1),
        "outcome": outcome,
    }
    if error is not None:
        record["error"] = error[:200]
    _TCS_LOGGER.info(json.dumps(record))


def probe_daw_reachable(
    host: str = DAW_HOST, port: int = DAW_PORT, timeout: float = 2.0
) -> bool:
    """Startup probe (W2-15k): one TCP connect to the DAW IPC port.

    Logs reachable/unreachable to stderr and returns the result; the
    server runs anyway — the DAW is often started after the bridge.
    """
    try:
        with socket.create_connection((host, port), timeout=timeout):
            _TCS_LOGGER.info(
                json.dumps({"event": "daw_probe", "reachable": True, "host": host, "port": port})
            )
            return True
    except OSError as exc:
        _TCS_LOGGER.warning(
            json.dumps({
                "event": "daw_probe",
                "reachable": False,
                "host": host,
                "port": port,
                "detail": "DAW unreachable — tools will fail until the DAW starts",
                "error": str(exc)[:120],
            })
        )
        return False


# W2-15k (P-15): scratch pruning. GeneratedStems / SeparatedStems grow one
# timestamped entry per generation/separation and nothing ever reaped them.
# N = 30 days and keep-newest-50 are the spec's documented values (Glenn
# can change them; they are constants, not a decision settled here).
SCRATCH_PRUNE_MAX_AGE_DAYS = 30
SCRATCH_PRUNE_KEEP_NEWEST = 50

#: Naming shapes the tools themselves write (W2-15k). Only entries matching
#: these are ever pruned — user files and anything else in the dirs are
#: never touched. GeneratedStems: `{slug}_{ms}.wav`, `vo_{id}_{digest}.wav`,
#: and timestamped arrangement dirs `{slug}_{ms}`. SeparatedStems:
#: `{slug}_{ms}` / `batch_{ms}` dirs (deconstruct dirs gain the same
#: timestamp under W2-15m).
_GENERATED_FILE_RE = re.compile(
    r"^(?:[A-Za-z0-9_]+_[0-9]{10,}|vo_[A-Za-z0-9_-]+_[0-9a-f]{12})\.wav$"
)
_GENERATED_DIR_RE = re.compile(r"^[A-Za-z0-9_]+_[0-9]{10,}$")
_SEPARATED_DIR_RE = re.compile(r"^(?:[A-Za-z0-9_]+_[0-9]{10,}|batch_[0-9]{10,})$")


def prune_scratch_dirs(
    max_age_days: int = SCRATCH_PRUNE_MAX_AGE_DAYS,
    keep_newest: int = SCRATCH_PRUNE_KEEP_NEWEST,
    generated_dir: Path | None = None,
    separated_dir: Path | None = None,
) -> dict[str, int]:
    """Prune the tools' own scratch entries (W2-15k).

    Deletes matching entries older than `max_age_days` and, per dir, any
    matching entries beyond the newest `keep_newest`. Non-matching entries
    are never touched. Returns {"generated": n, "separated": n} and logs
    the counts to stderr. Missing dirs prune to zero, never raise.
    """
    now = time.time()
    cutoff = now - max_age_days * 86400.0
    reclaimed: dict[str, int] = {"generated": 0, "separated": 0}
    targets = (
        ("generated", generated_dir or get_generated_stems_dir(), (_GENERATED_FILE_RE, _GENERATED_DIR_RE)),
        ("separated", separated_dir or get_separated_stems_dir(), (_SEPARATED_DIR_RE,)),
    )
    for label, root, patterns in targets:
        if not root.is_dir():
            continue
        try:
            entries = list(root.iterdir())
        except OSError as exc:
            _TCS_LOGGER.warning(
                json.dumps({"event": "scratch_prune", "dir": label, "error": str(exc)[:120]})
            )
            continue
        matching = [
            entry for entry in entries
            if any(pattern.fullmatch(entry.name) for pattern in patterns)
        ]
        matching.sort(key=lambda e: e.stat().st_mtime, reverse=True)
        doomed: set[Path] = set()
        for entry in matching:
            try:
                if entry.stat().st_mtime < cutoff:
                    doomed.add(entry)
            except OSError:
                continue
        for entry in matching[keep_newest:]:
            doomed.add(entry)
        for entry in sorted(doomed):
            try:
                if entry.is_dir():
                    shutil.rmtree(entry)
                else:
                    entry.unlink()
                reclaimed[label] += 1
            except OSError as exc:
                _TCS_LOGGER.warning(
                    json.dumps({"event": "scratch_prune", "dir": label,
                                "entry": entry.name, "error": str(exc)[:120]})
                )
        _TCS_LOGGER.info(
            json.dumps({"event": "scratch_prune", "dir": label,
                        "reclaimed": reclaimed[label], "kept": len(matching) - reclaimed[label]})
        )
    return reclaimed


#: Set on shutdown (W2-15k): the P-09 stop event for any running worker is
#: set from the signal handler; this module-level flag is the fallback
#: when no per-call event is live in this context.
_SHUTDOWN_EVENT = threading.Event()


def get_shutdown_event() -> threading.Event:
    """Module-level shutdown event, set by the SIGINT/SIGTERM/atexit path."""
    return _SHUTDOWN_EVENT


def _handle_shutdown_signal(signum: int, _frame: Any) -> None:
    """SIGINT/SIGTERM handler (W2-15k): log shutdown, stop any worker."""
    _TCS_LOGGER.warning(
        json.dumps({"event": "shutdown", "signal": signum,
                    "detail": "shutting down; signalling running workers to stop"})
    )
    _SHUTDOWN_EVENT.set()
    try:
        stop = current_stop_event.get()
    except LookupError:
        stop = None
    if stop is not None:
        stop.set()


def _register_shutdown_handlers() -> None:
    """Register the atexit + SIGINT/SIGTERM shutdown path (W2-15k).

    Called from __main__ only (import must stay side-effect-free for the
    test harness, which loads this module in-process).
    """
    def _on_exit() -> None:
        _TCS_LOGGER.info(json.dumps({"event": "shutdown", "detail": "server exiting"}))
        _SHUTDOWN_EVENT.set()

    atexit.register(_on_exit)
    for sig in (signal.SIGINT, signal.SIGTERM):
        try:
            signal.signal(sig, _handle_shutdown_signal)
        except (ValueError, OSError, RuntimeError):
            # Not the main thread (or signals unavailable): the atexit
            # half still logs the shutdown.
            pass


class IpcScope(IntEnum):
    """Privilege ladder for the loopback token and for MCP tools.

    READ_ONLY < MUTATE < DESTRUCTIVE. A tool requires the listed scope; a
    session holding a lower scope is refused before dispatch.
    """

    READ_ONLY = 0
    MUTATE = 1
    DESTRUCTIVE = 2

    @property
    def env_name(self) -> str:
        return {IpcScope.READ_ONLY: "read_only",
                IpcScope.MUTATE: "mutate",
                IpcScope.DESTRUCTIVE: "destructive"}[self]

    @classmethod
    def from_name(cls, name: str) -> "IpcScope":
        normalized = name.strip().lower()
        for scope in cls:
            if scope.env_name == normalized:
                return scope
        raise ValueError(
            f"Unknown IPC scope {name!r}; expected one of: "
            + ", ".join(s.env_name for s in cls)
        )


def get_daw_ipc_token() -> str:
    """Per-launch loopback token for the DAW IPC bridge.

    Fail closed: without a token there is no anonymous access to 9450.
    """
    token = os.environ.get(DAW_IPC_TOKEN_ENV, "").strip()
    if not token:
        raise RuntimeError(
            "DAW IPC token is not configured. The DAW prints its per-launch "
            "token on startup as '[DAW_IPC] listening ... token=<hex> "
            "scope=<scope>'; set TCS_DAW_IPC_TOKEN to that value (or pre-share "
            "a token with the DAW via the same variable before launching it) "
            "and restart this server."
        )
    return token


def get_daw_ipc_scope() -> IpcScope:
    """Scope this bridge session runs with; defaults to read_only."""
    raw = os.environ.get(DAW_IPC_SCOPE_ENV, "").strip()
    if not raw:
        return IpcScope.READ_ONLY
    try:
        return IpcScope.from_name(raw)
    except ValueError as exc:
        raise RuntimeError(
            f"Invalid {DAW_IPC_SCOPE_ENV}={raw!r}: {exc}"
        ) from exc


def get_generated_stems_dir() -> Path:
    """Directory where out-of-process generated AI stems are stored."""
    return Path.home() / "Documents" / "Toxic Creationz Studio" / "GeneratedStems"


def get_separated_stems_dir() -> Path:
    """Directory where out-of-process separated stems are stored."""
    return Path.home() / "Documents" / "Toxic Creationz Studio" / "SeparatedStems"


class MidiNote(BaseModel):
    pitch: int = Field(..., ge=0, le=127, description="MIDI note number (60 = C4)")
    start_beat: float = Field(..., ge=0.0, description="Start position in beats from bar 1")
    length_beats: float = Field(..., gt=0.0, description="Duration in beats (1.0 = quarter note)")
    velocity: int = Field(100, ge=1, le=127, description="Note velocity (1-127)")


class AutomationPoint(BaseModel):
    beat: float = Field(..., ge=0.0, description="Timeline position in beats")
    value: float = Field(..., description="Parameter domain value (dB for volume/EQ, -1..1 for pan)")
    curve: float = Field(0.0, ge=-1.0, le=1.0, description="Tracktion curve curvature (-1..1, 0 = linear)")


# W2-15e (P-20 Python half): typed shapes for the three tool params that
# carried a bare dict/Any. These are the schema FastMCP validates against
# with real pydantic (requirements.txt pins pydantic>=2,<3); the tools
# below ALSO validate explicitly, because the unit-test environment runs
# the stub BaseModel in test_mcp_server.py, which does not validate
# (D6/S-4 unresolved) — the explicit checks are what fail fast there.
class BgmLayer(BaseModel):
    name: str = Field(..., description="Layer name; used as the stem file-name fragment, so it must be a plain file name")
    track_indices: list[int] = Field(..., description="DAW track indices mixed into this layer")


class MixCdTrack(BaseModel):
    file_path: str = Field(..., description="WAV file to blend")
    bpm: float = Field(120.0, gt=0.0, description="Track tempo in BPM for beat matching")
    key: str = Field("C", description="Track key name for Camelot-wheel harmonic ordering")
    is_major: bool = Field(True, description="True for a major key, False for minor")


class DrumStepRow(BaseModel):
    pitch: int = Field(..., ge=0, le=127, description="MIDI note number for this drum row")
    steps: list[int] = Field(..., min_length=16, max_length=16, description="16 step velocities (0 = rest, 1-127 = hit velocity)")


# W2-15d (M-B2): output paging. Hard ceiling 50 items per page (the book's
# number); total_matches is computed before slicing.
_PAGE_LIMIT = 50
# W2-15d: cap on ask_hybrid_brain returned text.
_HYBRID_BRAIN_TEXT_LIMIT = 8000


def _paginate_items(items: list[Any], limit: int = 50, offset: int = 0) -> dict[str, Any]:
    """Slice ``items`` into the book's Pack 6 page shape.

    ``limit`` is clamped to the hard ceiling of 50 (and floored at 0);
    ``offset`` is floored at 0. ``total_matches`` is the pre-slice count.
    """
    try:
        limit = int(limit)
        offset = int(offset)
    except (TypeError, ValueError) as exc:
        raise ValueError(f"limit and offset must be integers, got limit={limit!r}, offset={offset!r}") from exc
    limit = max(0, min(_PAGE_LIMIT, limit))
    offset = max(0, offset)
    page = list(items[offset:offset + limit]) if limit else []
    end = offset + len(page)
    total = len(items)
    return {
        "total_matches": total,
        "returned": len(page),
        "next_offset": end if end < total else None,
        "truncated": end < total,
        "items": page,
    }


def _paginated_result(result: Any, key: str, limit: int = 50, offset: int = 0) -> dict[str, Any]:
    """Page the list under ``key`` of an RPC result, keeping the other keys.

    A bare-list result pages as-is; a dict result keeps every key except
    ``key`` (e.g. track_index, clip_name, notes_transcribed) alongside the
    page fields. The RPC still returns the full array — for midi.get_notes
    the IPC frame still carries it, so the 4 MiB cap can still fire on a
    huge range; the handler-side cap is a follow-up if Glenn wants it.
    """
    if isinstance(result, list):
        items, rest = result, {}
    elif isinstance(result, dict):
        raw = result.get(key, [])
        items = raw if isinstance(raw, list) else []
        rest = {k: v for k, v in result.items() if k != key}
    else:
        items, rest = [], {}
    return {**rest, **_paginate_items(items, limit, offset)}


def _normalize_bgm_layers(layers: list[BgmLayer] | list[dict[str, Any]] | None) -> dict[str, list[int]]:
    """Validate BGM layers into the handler's {name: [track indices]} map."""
    if layers is None:
        return {"calm": [0], "combat": [1]}
    result: dict[str, list[int]] = {}
    for layer in layers:
        if isinstance(layer, dict):
            layer = BgmLayer(**layer)
        if not isinstance(layer, BgmLayer):
            raise ValueError(f"BgmLayer expected, got {layer!r}")
        name = getattr(layer, "name", None)
        indices = getattr(layer, "track_indices", None)
        if not isinstance(name, str) or not name.strip():
            raise ValueError(f"BgmLayer.name must be a non-empty string, got {name!r}")
        if not isinstance(indices, list) or any(
            not isinstance(i, int) or isinstance(i, bool) or i < 0 for i in indices
        ):
            raise ValueError(f"BgmLayer.track_indices must be a list of track indices >= 0, got {indices!r}")
        result[name.strip()] = [int(i) for i in indices]
    return result


def _normalize_mix_cd_tracks(tracks: list[MixCdTrack] | list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Validate Mix-CD tracks into the handler's per-track dicts."""
    result: list[dict[str, Any]] = []
    for track in tracks:
        if isinstance(track, dict):
            track = MixCdTrack(**track)
        if not isinstance(track, MixCdTrack):
            raise ValueError(f"MixCdTrack expected, got {track!r}")
        file_path = getattr(track, "file_path", None)
        bpm = getattr(track, "bpm", None)
        key = getattr(track, "key", None)
        is_major = getattr(track, "is_major", None)
        if not isinstance(file_path, str) or not file_path.strip():
            raise ValueError(f"MixCdTrack.file_path must be a non-empty string, got {file_path!r}")
        if not isinstance(bpm, (int, float)) or isinstance(bpm, bool) or not bpm > 0:
            raise ValueError(f"MixCdTrack.bpm must be a number > 0, got {bpm!r}")
        if not isinstance(key, str) or not key.strip():
            raise ValueError(f"MixCdTrack.key must be a non-empty string, got {key!r}")
        result.append({
            "file_path": file_path.strip(),
            "bpm": float(bpm),
            "key": key.strip(),
            "is_major": bool(is_major),
        })
    return result


def _normalize_drum_rows(rows: list[DrumStepRow] | list[dict[str, Any]]) -> list[dict[str, Any]]:
    """Validate drum step rows into the handler's per-row dicts."""
    result: list[dict[str, Any]] = []
    for row in rows:
        if isinstance(row, dict):
            row = DrumStepRow(**row)
        if not isinstance(row, DrumStepRow):
            raise ValueError(f"DrumStepRow expected, got {row!r}")
        pitch = getattr(row, "pitch", None)
        steps = getattr(row, "steps", None)
        if not isinstance(pitch, int) or isinstance(pitch, bool) or not 0 <= pitch <= 127:
            raise ValueError(f"DrumStepRow.pitch must be a MIDI note 0-127, got {pitch!r}")
        if (
            not isinstance(steps, list)
            or len(steps) != 16
            or any(not isinstance(s, int) or isinstance(s, bool) or not 0 <= s <= 127 for s in steps)
        ):
            raise ValueError("DrumStepRow.steps must be 16 velocities, each 0-127")
        result.append({"pitch": pitch, "steps": list(steps)})
    return result


async def send_daw_rpc(
    method: str, params: dict[str, Any] | None = None, timeout: float | None = None
) -> dict[str, Any]:
    """Send one JSON-RPC request to the DAW IPC server and await the reply.

    Budgets (P-21 / Q-07): the reply wait comes from the per-tool table in
    ``mcp_guards.RPC_BUDGETS`` (``timeout`` is an escape hatch that still
    wins when given); the TCP connect itself is bounded by
    ``RPC_CONNECT_TIMEOUT`` (5 s) so a black-holing DAW port cannot hang
    the call forever — previously ``open_connection`` had no timeout at all.
    """
    global _rpc_counter
    global _last_rpc_id

    _rpc_counter += 1
    req_id = _rpc_counter
    _last_rpc_id = req_id

    # Q-01: the DAW requires the per-launch loopback token as the first frame
    # on every connection, plus the scope the token is used with. Both are
    # resolved (and fail closed when missing/invalid) before connecting, so
    # a misconfigured bridge never opens an anonymous connection.
    token = get_daw_ipc_token()
    scope = get_daw_ipc_scope()

    payload = {
        "jsonrpc": "2.0",
        "id": req_id,
        "method": method,
        "params": params or {},
    }

    budget = resolve_rpc_budget(method, timeout)
    reader, writer = await asyncio.wait_for(
        asyncio.open_connection(DAW_HOST, DAW_PORT), timeout=RPC_CONNECT_TIMEOUT
    )

    try:
        # First frame: auth. The DAW sends no reply to it on success, so the
        # first line read back is always the RPC response; on failure it is
        # one -32001 error frame and the connection is closed.
        writer.write((json.dumps({"auth": token, "scope": scope.env_name}) + "\n").encode("utf-8"))
        writer.write((json.dumps(payload) + "\n").encode("utf-8"))
        await writer.drain()

        raw_line = await asyncio.wait_for(reader.readline(), timeout=budget)

        if not raw_line:
            raise RuntimeError("DAW closed IPC connection unexpectedly.")

        response = json.loads(raw_line.decode("utf-8"))

        if "error" in response:
            err = response["error"]
            if err.get("code") == -32001 and "authentication failed" in str(err.get("message", "")):
                raise RuntimeError(
                    "DAW IPC authentication failed: "
                    f"{err.get('message', '')}. Check TCS_DAW_IPC_TOKEN matches "
                    "the token the DAW printed on startup, and TCS_DAW_IPC_SCOPE "
                    "does not exceed the scope the DAW was launched with."
                )
            raise RuntimeError(
                f"DAW RPC Error {err['code']}: {err['message']}"
            )

        return response["result"]

    except (ConnectionResetError, BrokenPipeError) as exc:
        # The DAW reset the connection mid-call (e.g. it closed the socket
        # after an auth failure). Report it as a closed connection, not a
        # raw socket error — the finally below still runs.
        raise RuntimeError("DAW closed IPC connection unexpectedly.") from exc
    finally:
        writer.close()
        try:
            await writer.wait_closed()
        except (ConnectionResetError, BrokenPipeError):
            # The peer already reset the connection (e.g. an auth failure
            # closed it from the DAW side). That must not mask the error
            # raised above.
            pass


# P-01: per-tool authorization. Every @mcp.tool() in this module MUST have
# exactly one entry here, keyed by the tool function's name; require_scope
# raises at import time for a tool with no entry, so an unmapped tool can
# never run (fail closed). The count stays 83 — tools are not consolidated
# (M-D4 is Glenn's call).
#
#   READ_ONLY   — pure reads / local computation; no DAW, file, or settings
#                 state changes. These are the only tools a default
#                 (read-only) token may call, and each of them only calls
#                 read-only DAW RPC methods, so the DAW-side gate agrees.
#   MUTATE      — creates or modifies DAW state, files, voice prints, or
#                 settings. Undoable in the DAW or regenerable on disk; the
#                 output path / destination is caller-chosen.
#   DESTRUCTIVE — irreversible loss or spend: deleting data (forget_voice,
#                 including a single print, not just delete_all=True) or
#                 spending money on a paid provider (ask_hybrid_brain routes
#                 heavy tasks to a cloud LLM by design in hybrid mode).
#                 NOTE (judgment call, flag for Glenn): generate_ai_audio_stem
#                 / separate_audio_stems / deconstruct_song_to_midi accept an
#                 explicit paid backend (e.g. Suno) that spends when a key is
#                 configured; they stay MUTATE because their default backends
#                 are local and the spend needs an explicit backend choice.
TOOL_SCOPES: dict[str, IpcScope] = {
    # READ_ONLY (21)
    "get_session_state": IpcScope.READ_ONLY,
    "get_piano_roll_notes": IpcScope.READ_ONLY,
    "list_recording_inputs": IpcScope.READ_ONLY,
    "get_modular_racks": IpcScope.READ_ONLY,
    "get_track_automation": IpcScope.READ_ONLY,
    "get_vo_script": IpcScope.READ_ONLY,
    "get_rpg_soundboard_state": IpcScope.READ_ONLY,
    "get_music_theory_catalog": IpcScope.READ_ONLY,
    "get_ghost_state": IpcScope.READ_ONLY,
    "ask_ghost_tutor": IpcScope.READ_ONLY,
    "identify_audio_clip": IpcScope.READ_ONLY,
    "list_voices": IpcScope.READ_ONLY,
    "list_uvr5_models": IpcScope.READ_ONLY,
    "list_uvr5_ensembles": IpcScope.READ_ONLY,
    "list_magenta_models": IpcScope.READ_ONLY,
    "get_vo_academy_quiz": IpcScope.READ_ONLY,
    "grade_vo_academy_quiz": IpcScope.READ_ONLY,
    "get_vo_tryout_drill": IpcScope.READ_ONLY,
    "get_vo_career_resources": IpcScope.READ_ONLY,
    "analyze_vo_specs": IpcScope.READ_ONLY,
    "solve_guitar_tab": IpcScope.READ_ONLY,
    # DESTRUCTIVE (2)
    "forget_voice": IpcScope.DESTRUCTIVE,
    "ask_hybrid_brain": IpcScope.DESTRUCTIVE,
    # MUTATE (60)
    "create_instrument_track": IpcScope.MUTATE,
    "write_piano_roll_notes": IpcScope.MUTATE,
    "set_mixer_channel": IpcScope.MUTATE,
    "control_transport": IpcScope.MUTATE,
    "generate_bgm_arrangement": IpcScope.MUTATE,
    "process_audio_clip": IpcScope.MUTATE,
    "patch_modular_rack": IpcScope.MUTATE,
    "import_audio_stem": IpcScope.MUTATE,
    "export_master_wav": IpcScope.MUTATE,
    "set_track_eq": IpcScope.MUTATE,
    "generate_ai_audio_stem": IpcScope.MUTATE,
    "write_track_automation": IpcScope.MUTATE,
    "configure_fx_send": IpcScope.MUTATE,
    "transcribe_audio_to_midi": IpcScope.MUTATE,
    "comp_track_takes": IpcScope.MUTATE,
    "set_plugin_preset": IpcScope.MUTATE,
    "add_rack_machine": IpcScope.MUTATE,
    "add_rack_module": IpcScope.MUTATE,
    "generate_chord_progression": IpcScope.MUTATE,
    "quantize_track_to_scale": IpcScope.MUTATE,
    "auto_balance_mix_lufs": IpcScope.MUTATE,
    "duplicate_arrangement_section": IpcScope.MUTATE,
    "separate_audio_stems": IpcScope.MUTATE,
    "separate_audio_stems_batch": IpcScope.MUTATE,
    "save_uvr5_ensemble": IpcScope.MUTATE,
    "export_abc_audition": IpcScope.MUTATE,
    "punch_and_roll_splice": IpcScope.MUTATE,
    "load_vo_script": IpcScope.MUTATE,
    "generate_vo_practice_script": IpcScope.MUTATE,
    "build_vo_demo_reel_layout": IpcScope.MUTATE,
    "forge_game_sfx_batch": IpcScope.MUTATE,
    "export_seamless_game_loop": IpcScope.MUTATE,
    "export_adaptive_bgm_stems": IpcScope.MUTATE,
    "process_vox_barks": IpcScope.MUTATE,
    "export_godot_audio_pack": IpcScope.MUTATE,
    "generate_song_arrangement": IpcScope.MUTATE,
    "set_rpg_scene": IpcScope.MUTATE,
    "trigger_rpg_sfx": IpcScope.MUTATE,
    "apply_rpg_encounter_cue": IpcScope.MUTATE,
    "set_gm_voice_mode": IpcScope.MUTATE,
    "set_ghost_proactive": IpcScope.MUTATE,
    "enroll_voice": IpcScope.MUTATE,
    "generate_vo_line": IpcScope.MUTATE,
    "generate_arrangement": IpcScope.MUTATE,
    "forge_ui_sound_bank": IpcScope.MUTATE,
    "set_ui_sounds": IpcScope.MUTATE,
    "configure_ai_brain": IpcScope.MUTATE,
    "deconstruct_song_to_midi": IpcScope.MUTATE,
    "build_guitar_pedalboard": IpcScope.MUTATE,
    "reverse_engineer_fx_chain": IpcScope.MUTATE,
    "remix_from_snatched_riff": IpcScope.MUTATE,
    "render_mix_cd_blend": IpcScope.MUTATE,
    "bounce_track_to_stem": IpcScope.MUTATE,
    "write_drum_step_pattern": IpcScope.MUTATE,
    "capture_retrospective_midi": IpcScope.MUTATE,
    "apply_mastering_preset": IpcScope.MUTATE,
    "generate_magenta_melody": IpcScope.MUTATE,
    "generate_magenta_drums": IpcScope.MUTATE,
    "generate_magenta_performance": IpcScope.MUTATE,
    "generate_magenta_music_vae": IpcScope.MUTATE,
}


def _consent_call_args(fn, args, kwargs) -> dict[str, Any]:
    """Bind a tool call to its named parameters for the consent gate.

    The gate approves one exact (tool, arguments) call, so the
    approver sees the call the way the tool declares it. Falls back
    to the raw positional/keyword form if binding fails.
    """
    try:
        bound = inspect.signature(fn).bind_partial(*args, **kwargs)
        return dict(bound.arguments)
    except (TypeError, ValueError):
        return {"args": list(args), "kwargs": dict(kwargs)}


def require_scope(fn):
    """Enforce TOOL_SCOPES before a tool dispatches.

    Applied under @mcp.tool() so the wrapper is what FastMCP registers.
    A tool with no table entry raises at import time (fail closed); a tool
    called with a lower session scope raises PermissionError with a clear
    message and never reaches its body — it does not silently succeed.

    After the scope check, MUTATE / DESTRUCTIVE calls are passed to the
    consent gate (mcp/consent_gate.py). The gate is inert unless
    TCS_CONSENT_GATE=1, so with the flag off this wrapper behaves
    exactly as before; READ_ONLY tools never consult the gate.
    """
    required = TOOL_SCOPES.get(fn.__name__)
    if required is None:
        raise RuntimeError(
            f"MCP tool {fn.__name__!r} has no entry in TOOL_SCOPES; "
            "refusing to register it. Add its READ_ONLY / MUTATE / "
            "DESTRUCTIVE scope to the table."
        )

    @functools.wraps(fn)
    async def _checked(*args, **kwargs):
        current = get_daw_ipc_scope()
        if current < required:
            raise PermissionError(
                f"Tool {fn.__name__!r} requires IPC scope "
                f"{required.env_name!r} but the loopback token scope is "
                f"{current.env_name!r}. Relaunch the DAW and this bridge "
                f"with TCS_DAW_IPC_SCOPE={required.env_name} to allow it."
            )
        if required is not IpcScope.READ_ONLY:
            # Consent gate (spec 05): authorize() returns True
            # immediately when TCS_CONSENT_GATE is off, and raises
            # PermissionError on denial before the tool body runs.
            # Correction to spec 05: the gate is enforced here, not in
            # llm_router.py — the router never dispatches tool calls.
            CONSENT_GATE.authorize(
                fn.__name__,
                _consent_call_args(fn, args, kwargs),
                required.env_name,
            )
        # W2-15k (P-15): one log line per tool call, stderr only — tool
        # name, JSON-RPC id (see _last_rpc_id), redacted params summary,
        # duration_ms, outcome. The RPC id joins this line to the DAW-side
        # audit line for the same call.
        _call_params = _consent_call_args(fn, args, kwargs)
        _started = time.perf_counter()
        try:
            result = await fn(*args, **kwargs)
        except BaseException as exc:
            _log_tool_call(
                fn.__name__, _call_params,
                (time.perf_counter() - _started) * 1000.0,
                "error", error=f"{type(exc).__name__}: {exc}",
            )
            raise
        _log_tool_call(
            fn.__name__, _call_params,
            (time.perf_counter() - _started) * 1000.0,
            "ok",
        )
        return result

    # Marker for the test suite: the set of wrapped functions is the set of
    # registered tools, and _required_scope is the enforced scope per tool.
    _checked._tcs_tool = True
    _checked._required_scope = required
    return _checked


@mcp.tool()
@require_scope
async def get_session_state(summary_only: bool = False) -> dict[str, Any]:
    """Inspect current DAW tempo (BPM), playback state, rack count, and all audio/MIDI tracks.

    The full dump is unbounded: it enumerates every audio track with full
    per-track detail, so a large session's state is one unbounded JSON
    object. Pass summary_only=True for track count + track names only, with
    no per-track detail.
    """
    state = await send_daw_rpc("daw.get_state")
    if not summary_only or not isinstance(state, dict):
        return state
    tracks = state.get("tracks")
    track_list = tracks if isinstance(tracks, list) else []
    names = [t["name"] for t in track_list if isinstance(t, dict) and isinstance(t.get("name"), str)]
    summary = {k: v for k, v in state.items() if k != "tracks"}
    summary["track_count"] = len(track_list)
    summary["track_names"] = names
    return summary


@mcp.tool()
@require_scope
async def create_instrument_track(name: str, instrument: str = "4osc") -> dict[str, Any]:
    """Create a new track with an instrument: '4osc', 'tr808', 'sampler', 'tape', or 'none'."""
    return await send_daw_rpc("track.create", {"name": name, "plugin_type": instrument})


@mcp.tool()
@require_scope
async def write_piano_roll_notes(
    track_index: int, notes: list[MidiNote], clip_name: str = "AI Pattern"
) -> dict[str, Any]:
    """Write MIDI notes into the piano roll of the specified track index."""
    serialized = [n.model_dump() for n in notes]

    return await send_daw_rpc(
        "midi.add_notes",
        {"track_index": track_index, "clip_name": clip_name, "notes": serialized},
    )


@mcp.tool()
@require_scope
async def get_piano_roll_notes(
    track_index: int, start_beat: float = 0.0, end_beat: float = 64.0,
    limit: int = 50, offset: int = 0,
) -> dict[str, Any]:
    """Read existing MIDI notes from a track within [start_beat, end_beat].

    Returns a page: {"total_matches", "returned", "next_offset", "truncated",
    "items"} plus the RPC's other keys. ``limit`` defaults to 50 and is
    capped at 50 (hard ceiling); ``offset`` pages through the full set.
    The notes are sliced Python-side after the RPC — the IPC frame still
    carries the full array, so the 4 MiB frame cap can still fire on a huge
    range (a handler-side cap is a follow-up, not this change).
    """
    result = await send_daw_rpc(
        "midi.get_notes",
        {"track_index": track_index, "start_beat": start_beat, "end_beat": end_beat},
    )
    return _paginated_result(result, "notes", limit, offset)


@mcp.tool()
@require_scope
async def set_mixer_channel(
    track_index: int,
    volume_db: float | None = None,
    pan: float | None = None,
    mute: bool | None = None,
    solo: bool | None = None,
    armed: bool | None = None,
    input_device: str | None = None,
) -> dict[str, Any]:
    """Adjust mixer volume (-60 to +6 dB), pan (-1 to 1), mute, solo, record arm, or input device on a track."""
    params: dict[str, Any] = {"track_index": track_index}

    if volume_db is not None:
        params["volume_db"] = max(-60.0, min(6.0, volume_db))

    if pan is not None:
        params["pan"] = max(-1.0, min(1.0, pan))

    if mute is not None:
        params["mute"] = mute

    if solo is not None:
        params["solo"] = solo

    if input_device is not None:
        params["input_device"] = input_device

    if armed is not None:
        params["armed"] = armed

    return await send_daw_rpc("mixer.set_track", params)


@mcp.tool()
@require_scope
async def control_transport(
    action: str = "",
    bpm: float | None = None,
    beat: float | None = None,
    click: bool | None = None,
    loop: bool | None = None,
    loop_start_beat: float | None = None,
    loop_end_beat: float | None = None,
    count_in_bars: int | None = None,
) -> dict[str, Any]:
    """Control DAW transport: play/stop/record, BPM, playhead seek, metronome click, count-in, and loop range.

    ``action`` must be "", "play", "stop", or "record" — "" means no
    transport action (other params only). Anything else (notably "pause",
    which the handler used to silently accept) raises ValueError here,
    before any RPC is sent.
    """
    action = action.strip().lower()
    if action not in ("", "play", "stop", "record"):
        raise ValueError(
            f"Unknown transport action: {action!r} "
            "(expected '', 'play', 'stop', or 'record')"
        )
    params: dict[str, Any] = {"action": action}

    if bpm is not None:
        params["bpm"] = max(40.0, min(240.0, bpm))

    if beat is not None:
        params["beat"] = max(0.0, beat)

    if click is not None:
        params["click"] = click

    if loop is not None:
        params["loop"] = loop

    if loop_start_beat is not None:
        params["loop_start_beat"] = max(0.0, loop_start_beat)

    if loop_end_beat is not None:
        params["loop_end_beat"] = max(1.0, loop_end_beat)

    if count_in_bars is not None:
        params["count_in_bars"] = 1 if count_in_bars > 0 else 0

    return await send_daw_rpc("transport.control", params)


@mcp.tool()
@require_scope
async def list_recording_inputs() -> dict[str, Any]:
    """List available Windows audio inputs and hardware MIDI input devices discovered by the DAW."""
    return await send_daw_rpc("recording.list_inputs")


@mcp.tool()
@require_scope
async def generate_bgm_arrangement(
    genre: str = "Cyberpunk",
    key: str = "Am",
    energy: int = 4,
    bars: int = 8,
    scale: str | None = None,
    seed: int | None = None,
    complexity: str | None = None,
    time_signature: str | None = None,
    bpm: float | None = None,
) -> dict[str, Any]:
    """Generate a multi-stem BGM arrangement with optional theory-engine controls."""
    params: dict[str, Any] = {"genre": genre, "key": key, "energy": energy, "bars": bars}
    if scale is not None:
        params["scale"] = scale.strip().lower()
    if seed is not None:
        params["seed"] = max(0, int(seed))
    if complexity is not None:
        params["complexity"] = complexity.strip().lower()
    if time_signature is not None:
        params["time_signature"] = time_signature.strip()
    if bpm is not None:
        params["bpm"] = max(30.0, min(300.0, float(bpm)))
    return await send_daw_rpc("bgm.generate", params)


@mcp.tool()
@require_scope
async def process_audio_clip(
    track_index: int,
    operation: str = "silence",
    clip_index: int = 0,
    start_norm: float = 0.0,
    end_norm: float = 1.0,
) -> dict[str, Any]:
    """Apply non-destructive bounce-to-take DSP (normalize/reverse/fade_in/fade_out/silence/denoise) to a clip.

    ``operation`` must be one of "normalize", "reverse", "fade_in",
    "fade_out", "silence", or "denoise"; anything else raises ValueError
    here, before any RPC is sent.
    """
    operation = operation.strip().lower()
    if operation not in ("normalize", "reverse", "fade_in", "fade_out", "silence", "denoise"):
        raise ValueError(
            f"Unknown audio operation: {operation!r} "
            "(expected 'normalize', 'reverse', 'fade_in', 'fade_out', 'silence', or 'denoise')"
        )
    return await send_daw_rpc(
        "audio.process_clip",
        {
            "track_index": track_index,
            "clip_index": clip_index,
            "operation": operation,
            "start_norm": max(0.0, min(1.0, start_norm)),
            "end_norm": max(0.0, min(1.0, end_norm)),
        },
    )


@mcp.tool()
@require_scope
async def get_modular_racks() -> dict[str, Any]:
    """Inspect all Reason-style modular racks, their plugin nodes/pins, and active Audio/MIDI/CV patch cables."""
    return await send_daw_rpc("rack.get_state")


@mcp.tool()
@require_scope
async def patch_modular_rack(
    action: str,
    source_id: int,
    source_pin: int,
    dest_id: int,
    dest_pin: int,
    rack_index: int = 0,
) -> dict[str, Any]:
    """Connect ('connect') or unplug ('disconnect') a virtual Audio/MIDI/CV cable in a modular rack (use ID 0 for Rack I/O)."""
    return await send_daw_rpc(
        "rack.patch",
        {
            "rack_index": rack_index,
            "action": action,
            "source_id": source_id,
            "source_pin": source_pin,
            "dest_id": dest_id,
            "dest_pin": dest_pin,
        },
    )


@mcp.tool()
@require_scope
async def import_audio_stem(
    track_index: int,
    file_path: str,
    start_beat: float = 0.0,
    length_beats: float = 0.0,
    clip_name: str = "",
    auto_tempo: bool = False,
    pitch_shift: float = 0.0,
) -> dict[str, Any]:
    """Import an external WAV stem (e.g. from Arioso/Suno/Lyria) onto a timeline track without blocking playback."""
    params: dict[str, Any] = {
        "track_index": track_index,
        "file_path": file_path,
        "start_beat": max(0.0, start_beat),
        "auto_tempo": auto_tempo,
        "pitch_shift": pitch_shift,
    }
    if length_beats > 0.0:
        params["length_beats"] = length_beats
    if clip_name:
        params["clip_name"] = clip_name
    return await send_daw_rpc("audio.import_file", params)


@mcp.tool()
@require_scope
async def export_master_wav(
    output_path: str,
    start_beat: float | None = None,
    end_beat: float | None = None,
    format: str = "wav16",
) -> dict[str, Any]:
    """Render a stereo master mixdown of the current DAW session.

    ``format`` must be "wav16", "wav24", "flac", or "ogg" (default "wav16");
    anything else raises ValueError here, before any RPC is sent. The
    target file is overwritten by the render.
    """
    fmt = format.strip().lower()
    if fmt not in ("wav16", "wav24", "flac", "ogg"):
        raise ValueError(
            f"Unknown export format: {format!r} "
            "(expected 'wav16', 'wav24', 'flac', or 'ogg')"
        )
    params: dict[str, Any] = {"output_path": output_path, "format": fmt}
    if start_beat is not None:
        params["start_beat"] = max(0.0, start_beat)
    if end_beat is not None:
        params["end_beat"] = max(0.0, end_beat)
    return await send_daw_rpc("audio.export_wav", params)


@mcp.tool()
@require_scope
async def set_track_eq(
    track_index: int,
    low_db: float | None = None,
    mid_db: float | None = None,
    high_db: float | None = None,
) -> dict[str, Any]:
    """Insert or update the 3-band EQ (Low/Mid/High in dB, -18.0 to +18.0) on a DAW track."""
    params: dict[str, Any] = {"track_index": track_index}
    if low_db is not None:
        params["low_db"] = max(-18.0, min(18.0, low_db))
    if mid_db is not None:
        params["mid_db"] = max(-18.0, min(18.0, mid_db))
    if high_db is not None:
        params["high_db"] = max(-18.0, min(18.0, high_db))
    return await send_daw_rpc("mixer.set_eq", params)


@mcp.tool()
@require_scope
async def generate_ai_audio_stem(
    prompt: str,
    track_index: int = 0,
    start_beat: float = 0.0,
    duration_sec: float = 4.0,
    key: str = "Am",
    bpm: float = 124.0,
    backend: str = "auto",
    clip_name: str = "",
    auto_tempo: bool = True,
) -> dict[str, Any]:
    """Generate an AI WAV stem out-of-process and import it onto a DAW timeline track."""
    # P-12 Step 1: identical params replay the stored result instead of
    # re-generating (and re-writing a new timestamped output file).
    idem_params: dict[str, Any] = {
        "prompt": prompt,
        "track_index": track_index,
        "start_beat": start_beat,
        "duration_sec": duration_sec,
        "key": key,
        "bpm": bpm,
        "backend": backend,
        "clip_name": clip_name,
        "auto_tempo": auto_tempo,
    }
    cached = IDEMPOTENCY_REGISTRY.lookup("generate_ai_audio_stem", idem_params)
    if cached is not None:
        return cached

    stems_dir = get_generated_stems_dir()
    # W2-15i (P-11): blocking mkdir off the event loop.
    await run_worker(stems_dir.mkdir, parents=True, exist_ok=True)

    slug = re.sub(r"[^a-zA-Z0-9]+", "_", prompt.strip()).strip("_")[:32] or "ai_stem"
    out_wav = stems_dir / f"{slug}_{int(time.time() * 1000)}.wav"

    await emit_progress(0.0, 1.0, f"Generating AI stem: {slug}", fastmcp=mcp)
    # W2-15j (P-13): if the import fails after generation, return a
    # structured partial result carrying the generated path so the caller
    # can import it manually — never a bare raise with an orphaned WAV.
    # Partials are NOT stored in the idempotency registry.
    completed: list[str] = []
    gen_meta: dict[str, Any] = {}
    async with concurrency_slot("stem-gen"):
        try:
            gen_meta = await run_worker(
                generate_stem,
                prompt,
                duration_sec,
                out_wav,
                backend,
                key,
                bpm,
            )
        except Exception as exc:
            return _partial_result(completed, "generate", exc, generation={},
                                   output_path=str(out_wav))
    completed.append("generated")

    import_params: dict[str, Any] = {
        "track_index": track_index,
        "file_path": gen_meta["output_path"],
        "start_beat": max(0.0, start_beat),
        "auto_tempo": auto_tempo,
        "clip_name": clip_name or slug,
    }
    try:
        import_res = await send_daw_rpc("audio.import_file", import_params)
    except Exception as exc:
        return _partial_result(completed, "import", exc, generation=gen_meta,
                               output_path=str(out_wav))
    result = {"generation": gen_meta, "import": import_res}
    IDEMPOTENCY_REGISTRY.store("generate_ai_audio_stem", idem_params, result)
    await emit_progress(1.0, 1.0, f"AI stem ready: {slug}", fastmcp=mcp)
    return result


@mcp.tool()
@require_scope
async def write_track_automation(
    track_index: int,
    parameter: str,
    points: list[AutomationPoint],
    clear_existing: bool = True,
) -> dict[str, Any]:
    """Write automation curve points ('volume', 'pan', 'eq_low', 'eq_mid', 'eq_high') on a track."""
    return await send_daw_rpc(
        "automation.set_points",
        {
            "track_index": track_index,
            "parameter": parameter,
            "points": [p.model_dump() for p in points],
            "clear_existing": clear_existing,
        },
    )


@mcp.tool()
@require_scope
async def get_track_automation(
    track_index: int,
    parameter: str = "volume",
    limit: int = 50,
    offset: int = 0,
) -> dict[str, Any]:
    """Read automation curve points for a track parameter ('volume', 'pan', 'eq_low', 'eq_mid', 'eq_high').

    Returns a page: {"total_matches", "returned", "next_offset", "truncated",
    "items"} plus the RPC's other keys. ``limit`` defaults to 50 and is
    capped at 50 (hard ceiling); ``offset`` pages through the full set.
    """
    result = await send_daw_rpc(
        "automation.get_points",
        {"track_index": track_index, "parameter": parameter},
    )
    return _paginated_result(result, "points", limit, offset)


@mcp.tool()
@require_scope
async def configure_fx_send(
    track_index: int,
    send_db: float = -6.0,
    bus_index: int = 0,
    effect: str = "reverb",
    wet_level: float = 0.35,
) -> dict[str, Any]:
    """Route a track via Aux Send to an FX Return bus hosting built-in Reverb or Delay."""
    return await send_daw_rpc(
        "mixer.set_fx_send",
        {
            "track_index": track_index,
            "bus_index": max(0, min(7, bus_index)),
            "send_db": max(-60.0, min(6.0, send_db)),
            "effect": effect.lower().strip(),
            "wet_level": max(0.0, min(1.0, wet_level)),
        },
    )


@mcp.tool()
@require_scope
async def transcribe_audio_to_midi(
    track_index: int,
    clip_index: int = 0,
    target_track_index: int = -1,
    quantize_beats: float = 0.25,
    min_note_beats: float = 0.125,
    polyphonic: bool = False,
    max_voices: int = 4,
    limit: int = 50,
    offset: int = 0,
) -> dict[str, Any]:
    """Transcribe an audio clip into an editable MIDI clip (YIN mono or polyphonic peak tracker).

    Returns a page of transcribed notes: {"total_matches", "returned",
    "next_offset", "truncated", "items"} plus the RPC's other keys
    (target_track_index, clip_name, notes_transcribed). ``limit`` defaults
    to 50 and is capped at 50 (hard ceiling); ``offset`` pages through the
    full set.
    """
    params: dict[str, Any] = {
        "track_index": track_index,
        "clip_index": max(0, clip_index),
        "target_track_index": target_track_index,
        "quantize_beats": max(0.0, min(2.0, quantize_beats)),
        "min_note_beats": max(0.03125, min(2.0, min_note_beats)),
        "polyphonic": bool(polyphonic),
        "max_voices": max(1, min(8, int(max_voices))),
    }
    result = await send_daw_rpc("audio.transcribe_to_midi", params)
    return _paginated_result(result, "notes", limit, offset)


@mcp.tool()
@require_scope
async def comp_track_takes(
    track_index: int,
    action: str = "list",
    take_index: int = -1,
    crossfade_ms: float = 10.0,
    start_beat: float = 0.0,
    end_beat: float = 4.0,
    lane_index: int = 0,
) -> dict[str, Any]:
    """List, select or flatten multi-take loop comps on a track."""
    params: dict[str, Any] = {
        "track_index": track_index,
        "action": action.lower().strip(),
        "take_index": take_index,
        "crossfade_ms": max(0.0, min(2000.0, crossfade_ms)),
        "start_beat": max(0.0, start_beat),
        "end_beat": max(0.0, end_beat),
        "lane_index": lane_index,
    }
    return await send_daw_rpc("recording.comp_takes", params)


@mcp.tool()
@require_scope
async def set_plugin_preset(
    track_index: int = 0,
    preset_name: str = "",
    plugin_index: int = 0,
) -> dict[str, Any]:
    """List or apply a factory sound preset (e.g. 'Reese Neuro Bass', 'Supersaw Anthem Lead') on a track plugin."""
    return await send_daw_rpc(
        "plugin.set_preset",
        {
            "track_index": max(0, track_index),
            "plugin_index": max(0, plugin_index),
            "preset_name": preset_name.strip(),
        },
    )


@mcp.tool()
@require_scope
async def add_rack_machine(
    machine_type: str = "4osc",
    rack_index: int = 0,
) -> dict[str, Any]:
    """Insert a synth, sampler, effect, or CV utility ('4osc', 'sampler', 'compressor', 'chorus', 'phaser', 'lowpass', 'pitchshift', 'reverb', 'delay', 'eq', 'cv_lfo', 'cv_wobble', 'cv_splitter', 'cv_envelope', 'cv_step', 'vocal_strip') into a modular rack."""
    return await send_daw_rpc(
        "rack.add_machine",
        {
            "rack_index": max(0, rack_index),
            "machine_type": machine_type.strip().lower(),
        },
    )


@mcp.tool()
@require_scope
async def add_rack_module(
    module_type: str = "cv_lfo",
    rack_index: int = 0,
    x: float = 0.25,
    y: float = 0.5,
) -> dict[str, Any]:
    """Insert a CV or hardware module into a modular rack.

    module_type: 'cv_lfo', 'cv_filter', 'cv_splitter', 'cv_envelope', 'cv_step',
    'vocal_strip', 'tr808', 'sampler', 'tape', or '4osc'. x/y are normalised 0..1 rack positions.
    """
    return await send_daw_rpc(
        "rack.add_module",
        {
            "rack_index": max(0, rack_index),
            "module_type": module_type.strip().lower(),
            "x": x,
            "y": y,
        },
    )


@mcp.tool()
@require_scope
async def generate_chord_progression(
    track_index: int = 0,
    key: str = "C",
    scale: str = "minor",
    progression: list[str] | None = None,
    start_beat: float = 0.0,
    beats_per_chord: float = 4.0,
    octave: int = 4,
    velocity: int = 96,
    voice_lead: bool = True,
    seed: int | None = None,
    bars: int | None = None,
    complexity: str | None = None,
    time_signature: str | None = None,
) -> dict[str, Any]:
    """Generate a Roman-numeral voice-led chord progression on a MIDI/instrument track."""
    params: dict[str, Any] = {
        "track_index": max(0, track_index),
        "key": key.strip() or "C",
        "scale": scale.strip().lower() or "minor",
        "progression": progression or ["i", "VI", "III", "VII"],
        "start_beat": max(0.0, start_beat),
        "beats_per_chord": max(0.25, min(32.0, beats_per_chord)),
        "octave": max(1, min(7, octave)),
        "velocity": max(1, min(127, velocity)),
        "voice_lead": voice_lead,
    }
    if seed is not None:
        params["seed"] = max(0, int(seed))
    if bars is not None:
        params["bars"] = max(8, min(64, int(bars)))
    if complexity is not None:
        params["complexity"] = complexity.strip().lower()
    if time_signature is not None:
        params["time_signature"] = time_signature.strip()
    return await send_daw_rpc("midi.generate_progression", params)


@mcp.tool()
@require_scope
async def quantize_track_to_scale(
    track_index: int = 0,
    key: str = "C",
    scale: str = "minor",
    grid_beats: float = 0.25,
    snap_pitch: bool = True,
    snap_timing: bool = True,
) -> dict[str, Any]:
    """Snap MIDI notes on a track into a musical scale and/or beat grid."""
    return await send_daw_rpc(
        "midi.quantize_scale",
        {
            "track_index": max(0, track_index),
            "key": key.strip() or "C",
            "scale": scale.strip().lower() or "minor",
            "grid_beats": max(0.03125, min(4.0, grid_beats)),
            "snap_pitch": snap_pitch,
            "snap_timing": snap_timing,
        },
    )


@mcp.tool()
@require_scope
async def auto_balance_mix_lufs(
    target_lufs: float = -14.0,
    max_gain_db: float = 6.0,
    min_gain_db: float = -18.0,
    headroom_db: float = -1.0,
) -> dict[str, Any]:
    """Gain-balance non-muted mixer tracks toward a target LUFS loudness with headroom clamping."""
    clamped_min = max(-60.0, min(6.0, min_gain_db))
    clamped_max = max(clamped_min, min(6.0, max_gain_db))
    return await send_daw_rpc(
        "mixer.auto_balance_lufs",
        {
            "target_lufs": max(-40.0, min(-3.0, target_lufs)),
            "max_gain_db": clamped_max,
            "min_gain_db": clamped_min,
            "headroom_db": max(-12.0, min(0.0, headroom_db)),
        }
    )


@mcp.tool()
@require_scope
async def duplicate_arrangement_section(
    start_beat: float,
    end_beat: float,
    dest_beat: float,
    track_indices: list[int] | None = None,
    mute_drums: bool = False,
) -> dict[str, Any]:
    """Duplicate MIDI and audio clip sections in [start_beat, end_beat) to dest_beat."""
    params: dict[str, Any] = {
        "start_beat": max(0.0, start_beat),
        "end_beat": max(0.25, end_beat),
        "dest_beat": max(0.0, dest_beat),
        "mute_drums": mute_drums,
    }
    if track_indices is not None:
        params["track_indices"] = [max(0, i) for i in track_indices]
    return await send_daw_rpc("arrangement.duplicate_section", params)


def _normalize_separation_stems(stems: Any) -> list[tuple[str, str]]:
    """Normalize separate_stems output to [(stem_name, path)].

    Accepts the dict shape (name -> path) the Demucs/offline/uvr5 paths
    return, and the legacy list-of-paths shape the uvr5 path returned
    before Phase A.
    """
    if isinstance(stems, dict):
        return [(str(name), str(path)) for name, path in stems.items() if path]
    if isinstance(stems, (list, tuple)):
        return [(parse_uvr5_stem_name(p), str(p)) for p in stems if p]
    return []


def _partial_result(
    completed: list[str], failed_step: str, error: BaseException, **extra: Any
) -> dict[str, Any]:
    """Structured partial result (W2-15j / P-13).

    Multi-step tools RETURN this on mid-chain failure instead of raising,
    so the caller can see exactly what landed. No automatic track deletion
    is ever performed here — that would be a new destructive primitive and
    is Glenn's call; tracks are cheap, deletion is riskier than leaving
    them (documented choice, spec W2-15j).
    """
    result: dict[str, Any] = {
        "status": "partial",
        "completed": list(completed),
        "failed_step": failed_step,
        "error": f"{type(error).__name__}: {error}"[:500],
    }
    result.update(extra)
    return result


async def _import_separated_stems(
    stems: Any, slug: str, start_beat: float,
    completed: list[str] | None = None,
    imported_out: list[dict[str, Any]] | None = None,
) -> list[dict[str, Any]]:
    """Create one track per stem and import it (shared by the stem tools).

    Each successful import appends its stem name to `completed` (when
    given) and its result to `imported_out`, so a mid-chain failure still
    reports what landed (W2-15j).
    """
    imported: list[dict[str, Any]] = imported_out if imported_out is not None else []
    clamped_start = max(0.0, start_beat)
    for stem_name, stem_path in _normalize_separation_stems(stems):
        track_res = await send_daw_rpc(
            "track.create",
            {"name": f"{slug} ({stem_name.capitalize()})", "plugin_type": "none"},
        )
        imp_res = await send_daw_rpc(
            "audio.import_file",
            {
                "track_index": track_res["track_index"],
                "file_path": stem_path,
                "start_beat": clamped_start,
                "clip_name": f"{slug}_{stem_name}",
            }
        )
        imported.append(imp_res)
        if completed is not None:
            completed.append(f"imported:{stem_name}")
    return imported


def _load_uvr5_brain_config() -> dict[str, Any]:
    """Configured UVR5 defaults (default model + saved ensembles).

    Best-effort: a missing or unreadable config is the same as no
    configured defaults, so the tools keep working with explicit args.

    W2-15i (P-11): load_config does blocking disk I/O — async callers
    must run this via run_worker, never call it directly.
    """
    try:
        from llm_router import load_config

        cfg = load_config()
        return cfg if isinstance(cfg, dict) else {}
    except Exception:
        return {}


@mcp.tool()
@require_scope
async def separate_audio_stems(
    input_wav: str,
    import_to_daw: bool = True,
    start_beat: float = 0.0,
    backend: str = "auto",
    model_name: str | None = None,
    model_params: dict[str, Any] | None = None,
    ensemble: Any = None,
    secondary_model: str | None = None,
    uvr5_models_dir: str | None = None,
) -> dict[str, Any]:
    """Separate an audio WAV into stems via UVR5 / Demucs / offline splitter and optionally import into tracks.

    Single-model default: pass model_name, or set a configured default
    with configure_ai_brain(uvr5_default_model=...). Ensemble runs
    several local models and averages each stem (CPU-only, so ensemble is
    opt-in and slow — see the UVR5 Phase A notes in SHARED_BRIEF.md).
    """
    # P-12 Step 1: identical params replay the stored result instead of
    # re-separating (and re-writing a new timestamped output directory).
    idem_params: dict[str, Any] = {
        "input_wav": str(input_wav),
        "import_to_daw": import_to_daw,
        "start_beat": start_beat,
        "backend": backend,
        "model_name": model_name,
        "model_params": model_params,
        "ensemble": ensemble,
        "secondary_model": secondary_model,
        "uvr5_models_dir": uvr5_models_dir,
    }
    cached = IDEMPOTENCY_REGISTRY.lookup("separate_audio_stems", idem_params)
    if cached is not None:
        return cached

    src = Path(input_wav)
    slug = re.sub(r"[^a-zA-Z0-9]+", "_", src.stem).strip("_")[:32] or "mix"
    out_dir = get_separated_stems_dir() / f"{slug}_{int(time.time() * 1000)}"
    brain_cfg = await run_worker(_load_uvr5_brain_config)

    # W2-15j (P-13): mid-chain failure returns a structured partial result
    # naming what landed instead of raising after side effects. Partial
    # results are NOT stored in the idempotency registry — a retry must
    # redo the chain rather than replay the partial.
    completed: list[str] = []
    imported: list[dict[str, Any]] = []
    sep_meta: dict[str, Any] = {}
    await emit_progress(0.0, 1.0, f"Separating stems: {src.name}", fastmcp=mcp)
    # The slot entry stays outside the try: a P-04 semaphore refusal
    # ("separation busy") must still raise, not become a partial result.
    async with concurrency_slot("separation"):
        try:
            sep_meta = await run_worker(
                separate_stems, src, out_dir, backend, model_name, uvr5_models_dir,
                model_params=model_params, ensemble=ensemble,
                secondary_model=secondary_model,
                default_model=(brain_cfg.get("uvr5_default_model") or None),
                saved_ensembles=(brain_cfg.get("uvr5_ensembles") or None),
            )
        except Exception as exc:
            return _partial_result(completed, "separate", exc,
                                   separation={}, imported=[],
                                   output_dir=str(out_dir))
    completed.append("separated")
    if import_to_daw:
        try:
            imported = await _import_separated_stems(
                sep_meta.get("stems", {}), slug, start_beat, completed, imported)
        except Exception as exc:
            return _partial_result(completed, "import", exc,
                                   separation=sep_meta, imported=imported,
                                   output_dir=str(out_dir))

    result = {"separation": sep_meta, "imported": imported}
    IDEMPOTENCY_REGISTRY.store("separate_audio_stems", idem_params, result)
    await emit_progress(1.0, 1.0, f"Stems ready: {src.name}", fastmcp=mcp)
    return result


@mcp.tool()
@require_scope
async def separate_audio_stems_batch(
    input_wavs: list[str],
    import_to_daw: bool = True,
    start_beat: float = 0.0,
    backend: str = "auto",
    model_name: str | None = None,
    model_params: dict[str, Any] | None = None,
    ensemble: Any = None,
    secondary_model: str | None = None,
    uvr5_models_dir: str | None = None,
) -> dict[str, Any]:
    """Separate several WAVs in one call, one subdir + track set per file.

    Per-file failures are recorded and the batch continues; a set stop
    cancels the batch between files. Same model/ensemble options as
    separate_audio_stems, applied to every file.
    """
    from ai_audio_worker import separate_stems_batch

    idem_params: dict[str, Any] = {
        "input_wavs": [str(w) for w in input_wavs],
        "import_to_daw": import_to_daw,
        "start_beat": start_beat,
        "backend": backend,
        "model_name": model_name,
        "model_params": model_params,
        "ensemble": ensemble,
        "secondary_model": secondary_model,
        "uvr5_models_dir": uvr5_models_dir,
    }
    cached = IDEMPOTENCY_REGISTRY.lookup("separate_audio_stems_batch", idem_params)
    if cached is not None:
        return cached

    out_dir = get_separated_stems_dir() / f"batch_{int(time.time() * 1000)}"
    brain_cfg = await run_worker(_load_uvr5_brain_config)
    await emit_progress(0.0, 1.0, f"Separating stems: {len(input_wavs)} files", fastmcp=mcp)
    async with concurrency_slot("separation"):
        # Explicit budget: one single-file budget (300 s) per input, not
        # the 30 s LIGHT_WORKER_BUDGET the unknown function name would
        # otherwise fall back to.
        batch = await run_worker(
            separate_stems_batch, [Path(w) for w in input_wavs], out_dir, backend,
            model_name, uvr5_models_dir,
            model_params=model_params, ensemble=ensemble,
            secondary_model=secondary_model,
            default_model=(brain_cfg.get("uvr5_default_model") or None),
            saved_ensembles=(brain_cfg.get("uvr5_ensembles") or None),
            budget=300.0 * max(1, len(input_wavs)),
        )
    imported: list[dict[str, Any]] = []
    if import_to_daw:
        for entry in batch.get("results", []):
            if not entry.get("ok"):
                continue
            slug = re.sub(r"[^a-zA-Z0-9]+", "_", Path(entry["input"]).stem).strip("_")[:32] or "mix"
            imported.extend(await _import_separated_stems(
                entry["result"].get("stems", {}), slug, start_beat))

    result = {"batch": batch, "imported": imported}
    IDEMPOTENCY_REGISTRY.store("separate_audio_stems_batch", idem_params, result)
    await emit_progress(1.0, 1.0, f"Batch stems ready: {batch.get('succeeded', 0)}/{batch.get('files', 0)} files", fastmcp=mcp)
    return result


@mcp.tool()
@require_scope
async def analyze_vo_specs(
    file_path: str = "",
    track_index: int = 0,
    clip_index: int = 0,
    profile: str = "acx",
) -> dict[str, Any]:
    """Analyze a WAV (or the selected audio clip) against ACX or audition loudness specs."""
    selected = (profile or "acx").strip().lower()
    if selected not in ("acx", "audition"):
        selected = "acx"
    params: dict[str, Any] = {
        "file_path": file_path.strip(),
        "track_index": max(0, track_index),
        "clip_index": max(0, clip_index),
        "profile": selected,
    }
    return await send_daw_rpc("audio.analyze_vo_specs", params)


@mcp.tool()
@require_scope
async def export_abc_audition(
    track_index: int = 0,
    take_indices: list[int] | None = None,
    gap_seconds: float = 1.5,
    mono: bool = True,
    output_path: str = "",
) -> dict[str, Any]:
    """Concatenate A/B/C slate takes with clean gaps into a submission-ready WAV."""
    params: dict[str, Any] = {
        "track_index": max(0, track_index),
        "take_indices": take_indices or [0, 1, 2],
        "gap_seconds": min(10.0, max(0.0, float(gap_seconds))),
        "mono": bool(mono),
        "output_path": output_path.strip(),
    }
    return await send_daw_rpc("recording.export_abc_audition", params)


@mcp.tool()
@require_scope
async def punch_and_roll_splice(
    track_index: int = 0,
    prior_wav: str = "",
    new_take_wav: str = "",
    punch_seconds: float = 0.0,
    crossfade_ms: float = 15.0,
    output_path: str = "",
) -> dict[str, Any]:
    """Stitch the pre-punch portion of a prior WAV into the new take with an equal-power crossfade."""
    params: dict[str, Any] = {
        "track_index": max(0, track_index),
        "prior_wav": prior_wav.strip(),
        "new_take_wav": new_take_wav.strip(),
        "punch_seconds": max(0.0, float(punch_seconds)),
        "crossfade_ms": min(100.0, max(5.0, float(crossfade_ms))),
        "output_path": output_path.strip(),
    }
    return await send_daw_rpc("recording.punch_and_roll", params)


@mcp.tool()
@require_scope
async def load_vo_script(
    text: str,
    title: str = "VO Script",
    wpm: int = 140,
    adr_enabled: bool = False,
    adr_line_sec: float = 4.0,
) -> dict[str, Any]:
    """Load original script copy into the VO booth teleprompter and Edit state."""
    params: dict[str, Any] = {
        "title": title.strip() or "VO Script",
        "text": text,
        "wpm": min(220, max(80, int(wpm))),
        "adr_enabled": bool(adr_enabled),
        "adr_line_sec": min(15.0, max(1.0, float(adr_line_sec))),
    }
    return await send_daw_rpc("vo.set_script", params)


@mcp.tool()
@require_scope
async def get_vo_script() -> dict[str, Any]:
    """Read the VO booth script state plus timeline cue markers back from the DAW."""
    return await send_daw_rpc("vo.get_script", {})


@mcp.tool()
@require_scope
async def generate_vo_practice_script(
    genre: str = "anime",
    emotion: str = "determined",
    duration_sec: float = 15.0,
    load_into_booth: bool = True,
) -> dict[str, Any]:
    """Generate copyright-free audition copy with 5-P direction and ADR windows."""
    script = await run_worker(
        generate_vo_practice_script_worker, genre, emotion, duration_sec
    )
    if not load_into_booth:
        return {"script": script, "loaded_into_booth": False}

    loaded = await send_daw_rpc(
        "vo.set_script",
        {
            "title": script["title"],
            "text": script["text"],
            "wpm": script["wpm"],
            "adr_enabled": script["adr_enabled"],
            "adr_line_sec": script["adr_line_sec"],
        }
    )
    return {"script": script, "loaded_into_booth": True, "booth": loaded}


@mcp.tool()
@require_scope
async def build_vo_demo_reel_layout(
    voice_track_index: int = 0,
    bed_track_index: int | None = None,
    duck_threshold_db: float = -20.0,
    duck_ratio: float = 6.0,
) -> dict[str, Any]:
    """Wire a vocal booth strip on the voice track and a sidechain ducked music bed."""
    params: dict[str, Any] = {
        "voice_track_index": max(0, int(voice_track_index)),
        "duck_threshold_db": min(0.0, max(-60.0, float(duck_threshold_db))),
        "duck_ratio": min(20.0, max(1.0, float(duck_ratio))),
    }
    if bed_track_index is not None:
        params["bed_track_index"] = max(0, int(bed_track_index))
    return await send_daw_rpc("vo.build_demo_reel_layout", params)


@mcp.tool()
@require_scope
async def forge_game_sfx_batch(
    category: str = "gunshot_tactical",
    count: int = 6,
    seed: int = 42,
    output_path: str = "",
    prefix: str = "",
    duration_sec: float = 0.5,
    peak_db: float = -1.0,
    import_first_to_track: int = -1,
) -> dict[str, Any]:
    """Forge seeded, non-repetitive procedural game SFX takes into a WAV batch."""
    params: dict[str, Any] = {
        "category": category.strip().lower(),
        "count": min(16, max(1, int(count))),
        "seed": max(0, int(seed)),
        "output_dir": output_path.strip(),
        "prefix": prefix.strip(),
        "duration_sec": min(10.0, max(0.05, float(duration_sec))),
        "peak_db": min(0.0, max(-60.0, float(peak_db))),
        "import_first_to_track": int(import_first_to_track),
    }
    return await send_daw_rpc("game.forge_sfx_batch", params)


@mcp.tool()
@require_scope
async def export_seamless_game_loop(
    start_beat: float = 0.0,
    end_beat: float = 8.0,
    output_path: str = "",
    tail_seconds: float = 2.0,
    target_lufs: float = -14.0,
) -> dict[str, Any]:
    """Render a beat range with tail-wrapped, click-free looping and BS.1770 normalization."""
    params: dict[str, Any] = {
        "start_beat": float(start_beat),
        "end_beat": float(end_beat),
        "output_path": output_path.strip(),
        "tail_seconds": min(5.0, max(0.1, float(tail_seconds))),
        "target_lufs": min(-3.0, max(-40.0, float(target_lufs))),
    }
    return await send_daw_rpc("audio.export_seamless_loop", params)


@mcp.tool()
@require_scope
async def export_adaptive_bgm_stems(
    start_beat: float = 0.0,
    end_beat: float = 8.0,
    output_path: str = "",
    layers: list[BgmLayer] | None = None,
    target_lufs: float = -14.0,
) -> dict[str, Any]:
    """Export phase-locked adaptive intensity BGM stems for Godot 4 crossfades.

    ``layers`` is a list of BgmLayer (name + track_indices); omit it for the
    default calm/combat layers. Each layer name becomes a stem file-name
    fragment, so it must be a plain file name.
    """
    params: dict[str, Any] = {
        "start_beat": float(start_beat),
        "end_beat": float(end_beat),
        "output_dir": output_path.strip(),
        "layers": _normalize_bgm_layers(layers),
        "target_lufs": min(-3.0, max(-40.0, float(target_lufs))),
    }
    return await send_daw_rpc("game.export_adaptive_stems", params)


@mcp.tool()
@require_scope
async def process_vox_barks(
    input_files: list[str],
    output_path: str = "",
    prefix: str = "actor_bark",
    target_lufs: float = -16.0,
) -> dict[str, Any]:
    """Trim, fade and normalize VOX bark WAVs to a -16 LUFS game-ready batch."""
    params: dict[str, Any] = {
        "input_files": [p.strip() for p in input_files],
        "output_dir": output_path.strip(),
        "prefix": prefix.strip(),
        "target_lufs": min(0.0, max(-60.0, float(target_lufs))),
    }
    return await send_daw_rpc("game.process_vox_barks", params)


@mcp.tool()
@require_scope
async def export_godot_audio_pack(
    output_path: str = "",
    include_manifest: bool = True,
    bpm: float = 120.0,
) -> dict[str, Any]:
    """Build a Godot 4 / asset-vault pack with audio_manifest.json."""
    params: dict[str, Any] = {
        "output_dir": output_path.strip(),
        "include_manifest": bool(include_manifest),
        "bpm": float(bpm),
    }
    return await send_daw_rpc("game.export_godot_pack", params)


@mcp.tool()
@require_scope
async def get_music_theory_catalog() -> dict[str, Any]:
    """Return all 12 keys, 16 scales/modes, 14 genre profiles and time signatures."""
    return await send_daw_rpc("theory.get_catalog", {})


@mcp.tool()
@require_scope
async def generate_song_arrangement(
    genre: str = "ambient_cinematic",
    key: str = "C",
    scale: str = "",
    bars: int = 16,
    bpm: float = 0.0,
    seed: int = 42,
    complexity: str = "standard",
    include_counter_melody: bool = True,
) -> dict[str, Any]:
    """Generate a seeded multi-section Drums/Bass/Chords/Lead(+Counter) song arrangement."""
    params: dict[str, Any] = {
        "genre": genre.strip().lower(),
        "key": key.strip() or "C",
        "scale": scale.strip().lower(),
        "bars": max(8, min(64, int(bars))),
        "bpm": max(0.0, min(300.0, float(bpm))),
        "seed": max(0, int(seed)),
        "complexity": complexity.strip().lower(),
        "include_counter_melody": bool(include_counter_melody),
    }
    return await send_daw_rpc("midi.generate_song_arrangement", params)


@mcp.tool()
@require_scope
async def set_rpg_scene(
    biome: str = "drowned_stars",
    mood_intensity: float = 0.35,
    crossfade_sec: float = 2.0,
    ambient_level: float | None = None,
    sfx_level: float | None = None,
) -> dict[str, Any]:
    """Crossfade the live RPG soundboard ambience and set encounter mood.

    ``ambient_level`` / ``sfx_level`` (0..1) are optional: when given they
    are applied, when omitted they are NOT sent, so a scene change leaves
    the user's ambient and SFX levels untouched instead of silently
    resetting them.
    """
    params: dict[str, Any] = {
        "biome": biome.strip().lower(),
        "mood_intensity": min(1.0, max(0.0, float(mood_intensity))),
        "crossfade_sec": min(5.0, max(0.5, float(crossfade_sec))),
    }
    if ambient_level is not None:
        params["ambient_level"] = min(1.0, max(0.0, float(ambient_level)))
    if sfx_level is not None:
        params["sfx_level"] = min(1.0, max(0.0, float(sfx_level)))
    return await send_daw_rpc("rpg.set_scene", params)


@mcp.tool()
@require_scope
async def trigger_rpg_sfx(sfx_name: str = "sword_clash", velocity: float = 0.9) -> dict[str, Any]:
    """Fire a one-shot procedural tabletop SFX on the live soundboard."""
    params: dict[str, Any] = {
        "sfx_name": sfx_name.strip().lower(),
        "velocity": min(1.0, max(0.0, float(velocity))),
    }
    return await send_daw_rpc("rpg.trigger_sfx", params)


@mcp.tool()
@require_scope
async def get_rpg_soundboard_state() -> dict[str, Any]:
    """Read the active RPG biome, mood and available biomes/SFX."""
    return await send_daw_rpc("rpg.get_state", {})


@mcp.tool()
@require_scope
async def apply_rpg_encounter_cue(
    event: str = "exploration",
    biome: str = "",
    gm_voice: str = "",
    sfx_name: str = "",
) -> dict[str, Any]:
    """Apply a tabletop encounter cue: biome, mood, SFX and GM voice atomically."""
    params: dict[str, Any] = {
        "event": event.strip().lower(),
        "biome": biome.strip().lower(),
        "gm_voice": gm_voice.strip().lower(),
        "sfx_name": sfx_name.strip().lower(),
    }
    return await send_daw_rpc("rpg.apply_encounter_cue", params)


@mcp.tool()
@require_scope
async def set_gm_voice_mode(
    preset: str = "ACX Audiobook",
    track_index: int = -1,
) -> dict[str, Any]:
    """Instantly swap the GM VocalChannelPlugin preset without touching ambience."""
    return await send_daw_rpc("vo.apply_preset", {
        "preset": preset.strip(), "track_index": track_index,
    })


@mcp.tool()
@require_scope
async def ask_ghost_tutor(question: str, use_llm: bool = True) -> dict[str, Any]:
    """Ask the in-app Ghost Tutor; answers are grounded in the local knowledge bundle."""
    return await send_daw_rpc("ghost.ask", {
        "question": question.strip(), "use_llm": bool(use_llm),
    })


@mcp.tool()
@require_scope
async def get_ghost_state() -> dict[str, Any]:
    """Read Ghost panel state, proactive setting, model and walkthrough progress."""
    return await send_daw_rpc("ghost.get_state", {})


@mcp.tool()
@require_scope
async def set_ghost_proactive(enabled: bool = False) -> dict[str, Any]:
    """Persist Ghost proactive mode (default off; never auto-acts)."""
    return await send_daw_rpc("ghost.set_proactive", {"enabled": bool(enabled)})


@mcp.tool()
@require_scope
async def identify_audio_clip(
    file_path: str = "",
    track_index: int | None = None,
    clip_index: int = 0,
    clip_name: str = "",
) -> dict[str, Any]:
    """Identify instrument family, key/BPM hints and a fingerprint for a WAV clip."""
    from audio_identify_worker import identify_clip

    resolved = file_path.strip()
    if not resolved and track_index is not None:
        info = await send_daw_rpc("audio.get_clip_info", {
            "track_index": max(0, int(track_index)),
            "clip_index": max(0, int(clip_index)),
            "clip_name": clip_name.strip(),
        })
        resolved = info.get("file_path", "")
    if not resolved:
        raise ValueError("file_path or track_index is required")
    return await run_worker(identify_clip, resolved)


@mcp.tool()
@require_scope
async def enroll_voice(
    voice_id: str,
    name: str,
    reference_wav: str,
    consent: bool = False,
    overwrite: bool = False,
) -> dict[str, Any]:
    """Enroll a local-only voice print with explicit consent."""
    from voice_clone_worker import enroll_voice as _enroll

    return await run_worker(
        _enroll, voice_id, name, reference_wav, consent, overwrite)


@mcp.tool()
@require_scope
async def list_voices(limit: int = 50, offset: int = 0) -> dict[str, Any]:
    """List locally enrolled voice print metadata (never raw audio).

    Returns a page: {"total_matches", "returned", "next_offset", "truncated",
    "items"}. ``limit`` defaults to 50 and is capped at 50 (hard ceiling);
    ``offset`` pages through the full set.
    """
    from voice_clone_worker import list_voices as _list

    voices = await run_worker(_list)
    return _paginate_items(voices if isinstance(voices, list) else [], limit, offset)


@mcp.tool()
@require_scope
async def forget_voice(voice_id: str = "", delete_all: bool = False) -> dict[str, Any]:
    """Delete one local voice print, or all prints with delete_all=True."""
    from voice_clone_worker import forget_voice as _forget

    removed = await run_worker(_forget, voice_id or None, delete_all)
    return {"removed": removed}


@mcp.tool()
@require_scope
async def generate_vo_line(
    voice_id: str,
    text: str,
    track_index: int = -1,
    emotion: str = "neutral",
) -> dict[str, Any]:
    """Generate a line with a local clone model and import the WAV into the DAW."""
    from voice_clone_worker import generate_voice_line, resolve_inside, validate_voice_id

    # Audit C-08: deterministic filename. Python's built-in string hash is
    # salted per process, so the same voice + text produced a different
    # filename on every MCP server restart (and % 100000 could silently
    # overwrite on collision). SHA-256 of the text keeps the
    # vo_{voice_id}_*.wav shape while making the name reproducible across
    # restarts.
    # P-03: the voice_id is validated BEFORE it reaches the filename, and the
    # output lives at a fixed location under GeneratedStems — never a bare
    # relative filename in the process working directory.
    safe_id = validate_voice_id(voice_id)
    digest = hashlib.sha256(text.encode("utf-8")).hexdigest()[:12]
    safe_id = validate_voice_id(voice_id)
    digest = hashlib.sha256(text.encode("utf-8")).hexdigest()[:12]
    output = resolve_inside(get_generated_stems_dir(), f"vo_{safe_id}_{digest}.wav")
    await emit_progress(0.0, 1.0, f"Generating voice line: {voice_id}", fastmcp=mcp)
    async with concurrency_slot("stem-gen"):
        result = await run_worker(
            generate_voice_line, safe_id, text, str(output), emotion)
    await emit_progress(1.0, 1.0, f"Voice line ready: {voice_id}", fastmcp=mcp)
    if result.get("status") != "ok":
        return result
    if track_index >= 0:
        await send_daw_rpc("audio.import_file", {
            "file_path": str(output), "track_index": track_index,
        })
    return result


@mcp.tool()
@require_scope
async def generate_arrangement(
    prompt: str,
    output_path: str = "",
    key: str = "Am",
    bpm: float = 124.0,
    style: str = "trap",
    stems: list[str] | None = None,
    reference_wav: str = "",
) -> dict[str, Any]:
    """Generate stems offline, then import them into one undoable arrangement."""
    from ai_audio_worker import generate_arrangement as _generate

    if not output_path:
        # P-03: default write location is the fixed GeneratedStems dir, not
        # the process working directory.
        # W2-15m (F-12): a timestamped subdir, not the GeneratedStems root
        # itself — two runs must never share (and clobber) one directory.
        output_path = str(
            get_generated_stems_dir() / f"arrangement_{int(time.time() * 1000)}"
        )
    await emit_progress(0.0, 1.0, "Generating arrangement", fastmcp=mcp)
    # W2-15j (P-13): an import failure after generation returns a partial
    # result carrying the generated stems instead of a bare raise.
    completed: list[str] = []
    result: dict[str, Any] = {}
    async with concurrency_slot("stem-gen"):
        try:
            result = await run_worker(
                _generate, prompt, output_path, key, bpm, style,
                tuple(stems) if stems else ("drums", "bass", "lead", "pad"),
                reference_wav or None,
            )
        except Exception as exc:
            return _partial_result(completed, "generate", exc, generated={},
                                   output_path=output_path)
    completed.append("generated")
    await emit_progress(1.0, 1.0, "Arrangement ready", fastmcp=mcp)
    payload = {"stems": [
        {"name": item["stem"], "file_path": item["file_path"]}
        for item in result["stems"]
    ]}
    try:
        imported = await send_daw_rpc("audio.import_arrangement", payload)
    except Exception as exc:
        return _partial_result(completed, "import", exc, generated=result,
                               output_path=output_path)
    return {"generated": result, "imported": imported}


@mcp.tool()
@require_scope
async def forge_ui_sound_bank(seed: int = 42) -> dict[str, Any]:
    """Re-render the seven deterministic UI touch sounds at a given seed."""
    return await send_daw_rpc("sfx.render_ui_bank", {"seed": max(0, int(seed))})


@mcp.tool()
@require_scope
async def set_ui_sounds(enabled: bool = True, volume_db: float = -18.0) -> dict[str, Any]:
    """Enable/mute UI touch sounds and set their volume (app-level setting)."""
    return await send_daw_rpc("sfx.set_ui_sounds", {
        "enabled": bool(enabled),
        "volume_db": min(0.0, max(-60.0, float(volume_db))),
    })


@mcp.tool()
@require_scope
async def configure_ai_brain(
    routing_mode: str = "hybrid",
    provider: str = "openrouter",
    base_url: str | None = None,
    model: str | None = None,
    uvr5_models_dir: str | None = None,
    config_path: str | None = None,
    uvr5_default_model: str | None = None,
    uvr5_ensembles: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Persist non-secret AI brain settings (config is jailed, base_url is SSRF-checked).

    API keys are NEVER accepted or stored here (Q-08): set OPENROUTER_API_KEY,
    OPENCODE_API_KEY, or TCS_CUSTOM_LLM_API_KEY in the MCP server environment.
    DECISION NEEDED (Q-08, Glenn's call): env-var-only is the safest default;
    the alternative is the OS keyring — see llm_router.py module docstring.
    """
    from llm_router import save_config

    settings: dict[str, Any] = {"routing_mode": routing_mode, "provider": provider}
    if base_url is not None:
        settings["base_url"] = base_url
    if model is not None:
        settings["model"] = model
    if uvr5_models_dir is not None:
        settings["uvr5_models_dir"] = uvr5_models_dir
    if uvr5_default_model is not None:
        settings["uvr5_default_model"] = uvr5_default_model
    if uvr5_ensembles is not None:
        settings["uvr5_ensembles"] = uvr5_ensembles
    # W2-15i (P-11): save_config does blocking disk I/O (mkdir +
    # atomic write); run it off the event loop. No save_api_key call
    # remains here — Q-08 made keys environment-only.
    cfg = await run_worker(save_config, settings, config_path)
    return {
        "configured": True,
        **cfg,
        "api_key_note": (
            "API keys are environment-only and are never stored on disk; "
            "set the provider env var (OPENROUTER_API_KEY, OPENCODE_API_KEY, "
            "or TCS_CUSTOM_LLM_API_KEY) in the MCP server environment."
        ),
    }


@mcp.tool()
@require_scope
async def list_uvr5_models(uvr5_models_dir: str | None = None) -> dict[str, Any]:
    """Discover locally installed UVR5 / audio-separator models (no downloads)."""
    from ai_audio_worker import discover_uvr5_models

    return await run_worker(discover_uvr5_models, uvr5_models_dir)


@mcp.tool()
@require_scope
async def save_uvr5_ensemble(
    name: str,
    models: Any,
    config_path: str | None = None,
) -> dict[str, Any]:
    """Save a named UVR5 ensemble (model list or per-stem dict) in AI brain config.

    The ensemble only ever runs models already installed locally — it is
    resolved against discovery at separation time, so saving a name for a
    model that is not installed yet is allowed; using it then fails with
    a clear "unknown models" error instead of downloading anything.
    """
    from llm_router import load_config, save_config

    clean = (name or "").strip()
    if not clean:
        raise ValueError("ensemble name must not be empty")
    if isinstance(models, (list, tuple)):
        spec: Any = [str(m) for m in models]
        if not spec or any(not m for m in spec):
            raise ValueError("ensemble models must be a non-empty list of model names")
    elif isinstance(models, dict):
        spec = {}
        for stem, names in models.items():
            key = str(stem).strip().lower()
            if not isinstance(names, (list, tuple)) or not names:
                raise ValueError(f"ensemble stem {stem!r} must name at least one model")
            spec[key] = [str(n) for n in names]
        if not spec:
            raise ValueError("ensemble must name at least one stem")
    else:
        raise ValueError("ensemble models must be a list of model names or a per-stem dict")
    # W2-15i (P-11): blocking config disk I/O off the event loop.
    cfg = await run_worker(load_config, config_path)
    ensembles = dict(cfg.get("uvr5_ensembles") or {})
    ensembles[clean] = spec
    saved = await run_worker(save_config, {"uvr5_ensembles": ensembles}, config_path)
    return {"saved": clean, "ensembles": saved.get("uvr5_ensembles", {})}


@mcp.tool()
@require_scope
async def list_uvr5_ensembles(config_path: str | None = None) -> dict[str, Any]:
    """List saved UVR5 ensembles from AI brain config (no downloads)."""
    from llm_router import load_config

    try:
        # W2-15i (P-11): blocking config disk I/O off the event loop.
        cfg = await run_worker(load_config, config_path)
    except Exception:
        cfg = {}
    return {"ensembles": cfg.get("uvr5_ensembles") or {}}


# Magenta classic-model sidecar (mcp/magenta_worker.py): generation-only,
# offline, lazy import. The server starts with no TensorFlow / note-seq
# installed; each generate tool fails with a clear MagentaDependencyError
# naming the missing packages only when generation is requested.
# Checkpoints / .mag bundles are caller-supplied local files — nothing is
# downloaded, and no weights are bundled. The 600 s worker budget is a
# judgment call (TF model load + sampling on CPU is the long pole, same
# class as the 300 s separation budget); the stem-gen concurrency slot
# caps concurrent generations at 2.
_MAGENTA_WORKER_BUDGET = 600.0


@mcp.tool()
@require_scope
async def list_magenta_models() -> dict[str, Any]:
    """List the wired Magenta classic models, their configs, and whether the TF/note-seq runtime is installed (no downloads)."""
    return await run_worker(list_magenta_models_worker)


@mcp.tool()
@require_scope
async def generate_magenta_melody(
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    primer_melody: list[int] | None = None,
    primer_midi: str | None = None,
    num_steps: int = 128,
    num_outputs: int = 1,
    temperature: float = 1.0,
    beam_size: int = 1,
    branch_factor: int = 1,
    steps_per_iteration: int = 1,
    qpm: float | None = None,
) -> dict[str, Any]:
    """Generate monophonic melodies with Melody RNN from a local checkpoint or .mag bundle (offline, MIDI out)."""
    out_dir = get_generated_stems_dir() / f"magenta-melody_{int(time.time() * 1000)}"
    async with concurrency_slot("stem-gen"):
        return await run_worker(
            generate_magenta_melody_worker,
            checkpoint_file=checkpoint_file,
            bundle_file=bundle_file,
            config=config,
            primer_melody=primer_melody,
            primer_midi=primer_midi,
            num_steps=num_steps,
            num_outputs=num_outputs,
            temperature=temperature,
            beam_size=beam_size,
            branch_factor=branch_factor,
            steps_per_iteration=steps_per_iteration,
            qpm=qpm,
            output_dir=out_dir,
            budget=_MAGENTA_WORKER_BUDGET,
        )


@mcp.tool()
@require_scope
async def generate_magenta_drums(
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    primer_drums: list[list[int]] | None = None,
    primer_midi: str | None = None,
    num_steps: int = 128,
    num_outputs: int = 1,
    temperature: float = 1.0,
    beam_size: int = 1,
    branch_factor: int = 1,
    steps_per_iteration: int = 1,
    qpm: float | None = None,
) -> dict[str, Any]:
    """Generate drum tracks with Drums RNN from a local checkpoint or .mag bundle (offline, MIDI out)."""
    out_dir = get_generated_stems_dir() / f"magenta-drums_{int(time.time() * 1000)}"
    async with concurrency_slot("stem-gen"):
        return await run_worker(
            generate_magenta_drums_worker,
            checkpoint_file=checkpoint_file,
            bundle_file=bundle_file,
            config=config,
            primer_drums=primer_drums,
            primer_midi=primer_midi,
            num_steps=num_steps,
            num_outputs=num_outputs,
            temperature=temperature,
            beam_size=beam_size,
            branch_factor=branch_factor,
            steps_per_iteration=steps_per_iteration,
            qpm=qpm,
            output_dir=out_dir,
            budget=_MAGENTA_WORKER_BUDGET,
        )


@mcp.tool()
@require_scope
async def generate_magenta_performance(
    checkpoint_file: str | None = None,
    bundle_file: str | None = None,
    config: str | None = None,
    primer_pitches: list[int] | None = None,
    primer_melody: list[int] | None = None,
    primer_midi: str | None = None,
    num_steps: int = 3000,
    num_outputs: int = 1,
    temperature: float = 1.0,
    beam_size: int = 1,
    branch_factor: int = 1,
    steps_per_iteration: int = 1,
    controls: dict[str, str] | None = None,
    disable_conditioning: str | None = None,
) -> dict[str, Any]:
    """Generate expressive performances with Performance RNN from a local checkpoint or .mag bundle (offline, MIDI out)."""
    out_dir = get_generated_stems_dir() / f"magenta-performance_{int(time.time() * 1000)}"
    async with concurrency_slot("stem-gen"):
        return await run_worker(
            generate_magenta_performance_worker,
            checkpoint_file=checkpoint_file,
            bundle_file=bundle_file,
            config=config,
            primer_pitches=primer_pitches,
            primer_melody=primer_melody,
            primer_midi=primer_midi,
            num_steps=num_steps,
            num_outputs=num_outputs,
            temperature=temperature,
            beam_size=beam_size,
            branch_factor=branch_factor,
            steps_per_iteration=steps_per_iteration,
            controls=controls,
            disable_conditioning=disable_conditioning,
            output_dir=out_dir,
            budget=_MAGENTA_WORKER_BUDGET,
        )


@mcp.tool()
@require_scope
async def generate_magenta_music_vae(
    checkpoint_file: str | None = None,
    config: str | None = None,
    mode: str = "sample",
    input_midi_1: str | None = None,
    input_midi_2: str | None = None,
    num_outputs: int = 1,
    temperature: float = 0.5,
    length: int | None = None,
) -> dict[str, Any]:
    """Sample or interpolate with MusicVAE from a local checkpoint (offline, MIDI out)."""
    out_dir = get_generated_stems_dir() / f"magenta-music-vae_{int(time.time() * 1000)}"
    async with concurrency_slot("stem-gen"):
        return await run_worker(
            generate_magenta_music_vae_worker,
            checkpoint_file=checkpoint_file,
            config=config,
            mode=mode,
            input_midi_1=input_midi_1,
            input_midi_2=input_midi_2,
            num_outputs=num_outputs,
            temperature=temperature,
            length=length,
            output_dir=out_dir,
            budget=_MAGENTA_WORKER_BUDGET,
        )


@mcp.tool()
@require_scope
async def deconstruct_song_to_midi(
    input_wav: str,
    target_stems: tuple[str, ...] = ("vocals", "guitar", "bass", "drums", "piano"),
    import_audio_stems: bool = True,
    transcribe_stems: tuple[str, ...] = ("guitar", "bass", "vocals", "piano"),
    polyphonic: bool = True,
    backend: str = "auto",
    uvr5_models_dir: str | None = None,
    model_name: str | None = None,
    model_params: dict[str, Any] | None = None,
    ensemble: Any = None,
    secondary_model: str | None = None,
) -> dict[str, Any]:
    """Song -> stems -> key/BPM -> one-undo audio import -> editable MIDI clips.

    Piano joins the default target/transcribe stems (Phase A): a 6-stem
    model (htdemucs_6s) produces guitar + piano stems alongside the usual
    four, and they route through the same import + transcription path.

    Import (W2-15a, WO-028 contract): the ``audio.import_arrangement``
    handler reads ONLY a ``stems`` array of
    ``{"name", "file_path", "start_beat"}`` — every separated stem is
    imported, one track per stem, in one undo transaction. ``target_stems``
    is accepted for compatibility; the handler has no filter, so it does
    not narrow the import. Transcription addresses the IMPORTED clips by
    the ``track_indices`` the import returns (each new track holds its
    clip at ``clip_index`` 0) — the handler never reads ``file_path``, so
    transcribing by path would transcribe track 0 repeatedly. A
    separated stem with no imported clip (import off, or not imported)
    is reported as ``{"stem": ..., "skipped": ...}`` instead of being
    transcribed from the wrong clip; a transcribe stem the model never
    produced is simply absent, as before.
    """
    from ai_audio_worker import separate_stems
    from audio_identify_worker import identify_clip
    from voice_clone_worker import resolve_inside

    # P-03: stems always land under the fixed SeparatedStems dir, in a
    # subdir named for the (sanitized) input song — never next to the input
    # file, which let a crafted input path choose the write directory.
    # W2-15m (F-12): the subdir is timestamped like separate_audio_stems
    # does — two runs on different inputs in the same folder must not
    # share (and clobber) one stems/ dir.
    song_stem = re.sub(r"[^A-Za-z0-9_-]", "_", Path(input_wav).stem).strip("_")[:64] or "song"
    stems_dir = resolve_inside(
        get_separated_stems_dir(), f"{song_stem}_{int(time.time() * 1000)}"
    )
    brain_cfg = await run_worker(_load_uvr5_brain_config)
    # W2-15j (P-13): mid-chain failure returns a structured partial result
    # naming what landed (separation / identification / import /
    # transcriptions so far) instead of raising after side effects.
    completed: list[str] = []
    split: dict[str, Any] = {}
    identification: dict[str, Any] = {}
    imported: dict[str, Any] = {}
    transcriptions: list[dict[str, Any]] = []
    step = "separate"
    # P-04: separation is capped at 1 concurrent run. The slot entry stays
    # outside the try: a semaphore refusal must raise, not become partial.
    async with concurrency_slot("separation"):
        try:
            split = await run_worker(
                separate_stems, input_wav, str(stems_dir),
                backend, model_name, uvr5_models_dir,
                model_params=model_params, ensemble=ensemble,
                secondary_model=secondary_model,
                default_model=(brain_cfg.get("uvr5_default_model") or None),
                saved_ensembles=(brain_cfg.get("uvr5_ensembles") or None),
            )
        except Exception as exc:
            return _partial_result(completed, "separate", exc, separation={},
                                   identification={}, imported={},
                                   transcriptions=[],
                                   stems_dir=str(stems_dir))
    completed.append("separated")
    try:
        step = "identify"
        identification = await run_worker(identify_clip, input_wav)
        completed.append("identified")
        # Phase A: separate_stems returns stems as a {name: path} dict (the
        # legacy list-of-paths shape is still accepted here).
        stem_items = _normalize_separation_stems(split.get("stems", []))
        # W2-15a: only stems whose file exists can be imported — the handler
        # skips a missing file without saying which, which would shift the
        # stem -> track_index mapping below. (Separated stems were just
        # written, so this filters nothing in the normal case.)
        stem_items = [(name, path) for name, path in stem_items if Path(path).is_file()]
        imported_stems: list[tuple[str, str, int]] = []
        if import_audio_stems:
            step = "import"
            # W2-15a (Q-04/F-08): the handler reads ONLY a "stems" array of
            # {name, file_path, start_beat} (WO-028 contract) — the old
            # {"files", "target_stems", "atomic"} payload always failed with
            # -32602 "Missing stems array".
            imported = await send_daw_rpc("audio.import_arrangement", {
                "stems": [
                    {"name": name, "file_path": path, "start_beat": 0.0}
                    for name, path in stem_items
                ],
            })
            completed.append("imported")
            # The handler returns track_indices in stems order (one per
            # imported stem); each new track holds its clip at clip_index 0.
            track_indices = imported.get("track_indices", []) if isinstance(imported, dict) else []
            imported_stems = [
                (name, path, int(track_index))
                for (name, path), track_index in zip(stem_items, track_indices)
            ]
        step = "transcribe"
        for stem in transcribe_stems:
            hits = [
                (name, path, track_index)
                for name, path, track_index in imported_stems
                if stem.lower() == name.lower() or stem.lower() in name.lower()
            ]
            if hits:
                for name, path, track_index in hits:
                    # W2-15a: transcribe the IMPORTED clip by track/clip index —
                    # the handler never reads file_path, so the old payload
                    # transcribed track 0 clip 0 for every stem.
                    result = await send_daw_rpc("audio.transcribe_to_midi", {
                        "track_index": track_index, "clip_index": 0,
                        "polyphonic": bool(polyphonic),
                    })
                    transcriptions.append({
                        "stem": stem, "name": name, "file_path": str(path),
                        "track_index": track_index, "clip_index": 0, "result": result,
                    })
                    completed.append(f"transcribed:{stem}")
                continue
            # No imported clip. Report it only when the stem was actually
            # separated — a transcribe stem the model never produced (e.g.
            # "bass" from a 2-stem model) is simply absent, as before.
            if any(stem.lower() == name.lower() or stem.lower() in name.lower()
                   for name, _ in stem_items):
                transcriptions.append({
                    "stem": stem,
                    "skipped": "no imported clip for this stem "
                               "(import_audio_stems=False or stem not imported)",
                })
    except Exception as exc:
        return _partial_result(completed, step, exc, separation=split,
                               identification=identification, imported=imported,
                               transcriptions=transcriptions,
                               stems_dir=str(stems_dir))
    return {
        "backend_used": split.get("backend_used", split.get("backend", "unknown")),
        "fallback_reason": split.get("fallback_reason", ""),
        "identification": identification,
        "imported": imported,
        "transcriptions": transcriptions,
    }


@mcp.tool()
@require_scope
async def ask_hybrid_brain(
    prompt: str,
    task_tier: str = "auto",
    config_path: str | None = None,
) -> dict[str, Any]:
    """Route a heavy/fast reasoning task through the hybrid local/cloud router.

    ``task_tier`` defaults to "auto" (the router picks fast vs heavy from
    the prompt's hints); "fast" routes local-first, "heavy" routes
    cloud-first under hybrid routing (a paid call). Anything else raises
    ValueError instead of silently degrading to auto. Returned ``text`` is
    capped at 8000 chars: over-long text is truncated, and the result then
    carries "truncated": true and "text_char_limit": 8000.
    """
    from llm_router import route_chat

    tier = task_tier.strip().lower()
    if tier not in ("auto", "fast", "heavy"):
        raise ValueError(
            f"Unknown task_tier: {task_tier!r} "
            "(expected 'auto', 'fast', or 'heavy')"
        )

    # P-16: total wall-clock deadline for the whole route (45 s), on top of
    # the per-leg deadlines in llm_router (30 s Ollama / 15 s cloud).
    async with concurrency_slot("route_chat"):
        result = await asyncio.wait_for(
            run_worker(route_chat, prompt, tier, None, config_path),
            timeout=45.0,
        )
    if isinstance(result, dict) and isinstance(result.get("text"), str):
        text = result["text"]
        if len(text) > _HYBRID_BRAIN_TEXT_LIMIT:
            return {
                **result,
                "text": text[:_HYBRID_BRAIN_TEXT_LIMIT],
                "truncated": True,
                "text_char_limit": _HYBRID_BRAIN_TEXT_LIMIT,
            }
    return result


@mcp.tool()
@require_scope
async def solve_guitar_tab(
    track_index: int = 0,
    clip_index: int = 0,
    tuning: str = "Standard E",
) -> dict[str, Any]:
    """Solve a MIDI clip into six-string tablature with ASCII rendering."""
    return await send_daw_rpc("guitar.solve_tab", {
        "track_index": max(0, int(track_index)),
        "clip_index": max(0, int(clip_index)),
        "tuning": tuning,
    })


@mcp.tool()
@require_scope
async def build_guitar_pedalboard(
    track_index: int = 0,
    preset: str = "vintage_crunch",
) -> dict[str, Any]:
    """Insert an ordered native guitar pedal chain in one undo transaction.

    ``preset`` must be "vintage_crunch", "clean_ambient", "metal_high_gain",
    or "full_board" (all five pedals); anything else raises ValueError here,
    before any RPC is sent.
    """
    if preset not in ("metal_high_gain", "clean_ambient", "vintage_crunch", "full_board"):
        raise ValueError(f"Unknown pedalboard preset: {preset!r}")
    return await send_daw_rpc("guitar.build_pedalboard", {
        "track_index": max(0, int(track_index)), "preset": preset,
    })


@mcp.tool()
@require_scope
async def reverse_engineer_fx_chain(
    track_index: int = 0,
    source_file_path: str | None = None,
    clip_index: int = 0,
) -> dict[str, Any]:
    """Analyze a clip or stem WAV's acoustic FX signature and replicate it with native plugins."""
    from riff_remixer import build_fx_replication_plan

    analyze_params: dict[str, Any] = {
        "track_index": max(0, int(track_index)),
        "clip_index": max(0, int(clip_index)),
    }
    if source_file_path:
        analyze_params["file_path"] = source_file_path

    fingerprint = None
    plan: dict[str, Any] = {}
    applied: dict[str, Any] = {}
    # W2-15j (P-13): if replication fails after a successful analysis,
    # return the fingerprint + plan in a partial result instead of losing
    # the analysis to a bare raise.
    completed: list[str] = []
    step = "analyze"
    try:
        fingerprint = await send_daw_rpc("audio.analyze_fx_chain", analyze_params)
        completed.append("analyzed")
        step = "plan"
        plan = build_fx_replication_plan(fingerprint)
        completed.append("planned")
        step = "replicate"
        applied = await send_daw_rpc("audio.replicate_fx_chain", {
            "track_index": max(0, int(track_index)),
            "chain": plan["chain"],
        })
        completed.append("applied")
    except Exception as exc:
        return _partial_result(completed, step, exc,
                               fingerprint=fingerprint, plan=plan, applied=applied)
    return {"fingerprint": fingerprint, "plan": plan, "applied": applied}


@mcp.tool()
@require_scope
async def remix_from_snatched_riff(
    source_wav: str,
    target_genre: str = "synthwave_80s",
    bars: int = 16,
    seed: int = 77,
) -> dict[str, Any]:
    """Identify key & BPM from a snatched riff WAV and generate a full remix arrangement."""
    from audio_identify_worker import identify_clip
    from riff_remixer import plan_riff_remix

    ident = await run_worker(identify_clip, source_wav)
    raw_key = str(ident.get("key") or "C minor")
    parts = raw_key.split()
    key_name = parts[0] if parts else "C"
    scale_name = "major" if (len(parts) > 1 and parts[1].lower().startswith("maj")) else "natural_minor"
    bpm_val = float(ident.get("bpm") or 124.0)

    remix_plan = plan_riff_remix(
        key=key_name,
        scale=scale_name,
        bpm=bpm_val,
        target_genre=target_genre,
        bars=bars,
        seed=seed,
    )
    arrangement = await send_daw_rpc(remix_plan["rpc_method"], remix_plan["params"])
    return {"identification": ident, "plan": remix_plan, "arrangement": arrangement}


@mcp.tool()
@require_scope
async def render_mix_cd_blend(
    tracks: list[MixCdTrack],
    output_path: str,
    crossfade_sec: float = 4.0,
    harmonic_reorder: bool = True,
) -> dict[str, Any]:
    """Order tracks harmonically on the Camelot wheel and render an equal-power crossfade Mix-CD WAV.

    ``tracks`` is a list of MixCdTrack (file_path plus the bpm / key /
    is_major the handler reads for beat matching and harmonic ordering).
    """
    return await send_daw_rpc("mixcd.render_blend", {
        "tracks": _normalize_mix_cd_tracks(tracks),
        "output_path": output_path,
        "crossfade_sec": max(0.2, min(16.0, float(crossfade_sec))),
        "harmonic_reorder": bool(harmonic_reorder),
    })


@mcp.tool()
@require_scope
async def get_vo_academy_quiz(question_index: int = 0) -> dict[str, Any]:
    """Fetch a curated Voice Acting Academy quiz question (ACX specs, ADR, vocal health, 5-P)."""
    from vo_academy_worker import get_vo_quiz

    return await run_worker(get_vo_quiz, question_index)


@mcp.tool()
@require_scope
async def grade_vo_academy_quiz(question_id: str, choice_index: int) -> dict[str, Any]:
    """Grade a Voice Acting Academy quiz response and return the industry explanation."""
    from vo_academy_worker import grade_vo_quiz

    return await run_worker(grade_vo_quiz, question_id, choice_index)


@mcp.tool()
@require_scope
async def get_vo_tryout_drill(drill_index: int = 0) -> dict[str, Any]:
    """Fetch a daily vocal warm-up + emotional-switch cold-read drill."""
    from vo_academy_worker import get_vo_tryout_drill as _drill

    return await run_worker(_drill, drill_index)


@mcp.tool()
@require_scope
async def get_vo_career_resources() -> list[dict[str, str]]:
    """Return official curated links for voiceover career roadmaps, auditions, ACX specs, and rates."""
    from vo_academy_worker import get_vo_career_resources as _res

    return await run_worker(_res)


@mcp.tool()
@require_scope
async def bounce_track_to_stem(
    track_index: int = 0,
    output_path: str = "",
    import_track: bool = True,
) -> dict[str, Any]:
    """Bounce a single track (with its FX chain) to a 24-bit WAV stem and optionally import onto a new track."""
    return await send_daw_rpc("track.bounce_to_stem", {
        "track_index": max(0, int(track_index)),
        "output_path": output_path,
        "import_track": bool(import_track),
    })


@mcp.tool()
@require_scope
async def write_drum_step_pattern(
    track_index: int = 0,
    rows: list[DrumStepRow] | None = None,
    bars: int = 1,
    swing: float = 0.15,
    start_beat: float = 0.0,
) -> dict[str, Any]:
    """Write a multi-row 16-step drum pattern (with optional swing) into a MIDI clip.

    ``rows`` is a list of DrumStepRow (pitch 0-127 + exactly 16 step
    velocities, 0 = rest, 1-127 = hit); a row without "steps", a pitch
    outside 0-127, or a steps list that is not 16 velocities raises
    ValueError here, before any RPC is sent.
    """
    default_rows = [
        DrumStepRow(pitch=36, steps=[112, 0, 0, 0, 112, 0, 0, 0, 112, 0, 0, 0, 112, 0, 0, 0]),
        DrumStepRow(pitch=38, steps=[0, 0, 0, 0, 104, 0, 0, 0, 0, 0, 0, 0, 104, 0, 0, 0]),
    ]
    return await send_daw_rpc("midi.write_step_pattern", {
        "track_index": max(0, int(track_index)),
        "rows": _normalize_drum_rows(rows if rows is not None else default_rows),
        "bars": max(1, min(8, int(bars))),
        "swing": max(0.0, min(0.75, float(swing))),
        "start_beat": max(0.0, float(start_beat)),
    })


@mcp.tool()
@require_scope
async def capture_retrospective_midi(track_index: int = -1) -> dict[str, Any]:
    """Flush recently played un-recorded live MIDI notes into a new MIDI clip."""
    return await send_daw_rpc("recording.capture_retrospective", {
        "track_index": int(track_index),
    })


@mcp.tool()
@require_scope
async def apply_mastering_preset(preset: str = "Streaming -14 LUFS") -> dict[str, Any]:
    """Apply a native master bus chain preset ('Streaming -14 LUFS', 'Club Punch', or 'Warm Broadcast')."""
    return await send_daw_rpc("mixer.apply_mastering", {
        "preset": str(preset),
    })


if __name__ == "__main__":
    # W2-15k (P-15): lifecycle — shutdown handlers, scratch pruning, and
    # the DAW reachability probe run before the stdio server starts. The
    # probe only logs: the DAW is often started after the bridge.
    _register_shutdown_handlers()
    prune_scratch_dirs()
    probe_daw_reachable()
    mcp.run()
