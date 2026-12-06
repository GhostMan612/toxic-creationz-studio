"""Recon 6 (Wave 1, batch B-PYHARD-A) guards for the MCP co-producer bridge.

Single home for:

- the per-tool RPC wall-clock budget table (P-21 / Q-07) used by
  ``send_daw_rpc`` in ``daw_mcp_server.py``;
- the bounded, cancellable worker runner (F-09 wait half + P-09 work half);
- the lazy concurrency caps (P-04);
- the Step-1 in-process idempotency registry (P-12);
- the Step-1 progress emitter (P-10).

Flag wordings used by this batch (see the batch report for the full text):

- C-02: ``ghost.ask`` is budgeted at 30 s by Glenn's documented decision,
  not the 2.5 s default the design document suggests. Both the Python
  table below and the C++ extended-timeout list in ``src/DawIpcServer.cpp``
  carry 30 s.
- D8: the idempotency registry here is Step 1 only (in-process, last 128
  entries). A durable / server-side key is a later decision (Step 2) and
  is deliberately NOT built here.
- M-D7: the Demucs child-process kill helper (``start_new_session`` +
  process-group reaping in ``ai_audio_worker``) is NOT a cancellation fix
  on its own; it lands together with the stop-event half in ``run_worker``.
  The work half must land with the wait half.
- DELTA-P-01: ``asyncio.wait_for`` cancels the *wait*, not the *work*.
  ``run_worker`` closes that gap by setting a stop event (observed by the
  workers via ``current_stop_event``) on timeout or cancellation, so the
  worker thread / child process actually stops.

Step 2 items explicitly NOT built here: the async-job surface (``job_id`` /
progress / cancel / idempotency surface, Q-07 Step 2), the C++ ThreadPool
job-progress wiring (P-10 Step 2), and the durable idempotency key
(P-12 Step 2 / D8).
"""

from __future__ import annotations

import asyncio
from collections import OrderedDict
from contextlib import asynccontextmanager
from contextvars import ContextVar
import copy
import hashlib
import json
import sys
import threading
from typing import Any, AsyncIterator

# ---------------------------------------------------------------------------
# P-21 / Q-07: per-tool RPC wall-clock budgets (seconds)
# ---------------------------------------------------------------------------

#: Bound on establishing the TCP connection to the DAW IPC server. The old
#: code called ``asyncio.open_connection`` with no timeout at all, so a
#: black-holing port hung the call forever.
RPC_CONNECT_TIMEOUT = 5.0

#: Default reply-wait budget for RPC methods with no table entry. This is the
#: same 5 s the server used before this batch.
DEFAULT_RPC_BUDGET = 5.0

#: Per-method reply-wait budgets for ``send_daw_rpc``. This table is the
#: single source of truth: tool call sites no longer pass an explicit
#: ``timeout=`` and the value here is what ``wait_for`` enforces.
#:
#: Q-07 alignment (verified against ``src/DawIpcServer.cpp``):
#: - ``mixcd.render_blend`` 30 s, ``audio.analyze_vo_specs`` /
#:   ``audio.analyze_fx_chain`` 15 s, ``ghost.ask`` 30 s.
#: - ``track.bounce_to_stem`` / ``audio.process_clip`` 30 s: the C++
#:   extended-timeout list already grants them 30 s; the Python side was
#:   still at the 5 s default, so a slow bounce timed out client-side while
#:   the render kept running. Aligned here as the same class of fix.
#: - C-02: the 30 s value for ``ghost.ask`` is Glenn's documented decision
#:   (30 s vs the 2.5 s the design document suggests).
RPC_BUDGETS: dict[str, float] = {
    "audio.export_wav": 60.0,
    "audio.import_file": 15.0,
    "audio.transcribe_to_midi": 15.0,
    "audio.analyze_vo_specs": 15.0,
    "audio.analyze_fx_chain": 15.0,
    "audio.process_clip": 30.0,
    "track.bounce_to_stem": 30.0,
    "recording.comp_takes": 15.0,
    "recording.export_abc_audition": 15.0,
    "recording.punch_and_roll": 15.0,
    "vo.set_script": 15.0,
    "vo.get_script": 15.0,
    "vo.build_demo_reel_layout": 15.0,
    "mixer.auto_balance_lufs": 10.0,
    "arrangement.duplicate_section": 10.0,
    "game.forge_sfx_batch": 30.0,
    "audio.export_seamless_loop": 30.0,
    "game.export_adaptive_stems": 30.0,
    "game.process_vox_barks": 30.0,
    "game.export_godot_pack": 30.0,
    "midi.generate_song_arrangement": 30.0,
    "mixcd.render_blend": 30.0,
    # C-02: 30 s is Glenn's documented decision (not the document's 2.5 s).
    "ghost.ask": 30.0,
}


def resolve_rpc_budget(method: str, timeout: float | None = None) -> float:
    """Effective reply-wait budget for an RPC method.

    An explicit ``timeout`` still wins (escape hatch for callers); otherwise
    the per-tool table applies, falling back to :data:`DEFAULT_RPC_BUDGET`.
    """
    if timeout is not None:
        return timeout
    return RPC_BUDGETS.get(method, DEFAULT_RPC_BUDGET)


# ---------------------------------------------------------------------------
# F-09 / P-09: bounded, cancellable worker runner
# ---------------------------------------------------------------------------

#: Default budget for light worker calls (identify / enroll / quiz / ...).
LIGHT_WORKER_BUDGET = 30.0

#: Per-worker ``wait_for`` budgets (seconds). Separation is the long pole at
#: 300 s; stem generation at 120 s; everything else is light at 30 s unless
#: listed here. Two values are judgement calls, flagged in the batch report:
#: ``generate_arrangement`` (multi-stem generation, 300 s) and ``route_chat``
#: (LLM routing, heavy tier can run long, 120 s).
WORKER_BUDGETS: dict[str, float] = {
    "separate_stems": 300.0,
    "generate_stem": 120.0,
    "generate_arrangement": 300.0,
    "generate_voice_line": 120.0,
    "route_chat": 120.0,
}


def worker_budget(func_name: str) -> float:
    """Effective ``wait_for`` budget for a worker function by name."""
    return WORKER_BUDGETS.get(func_name, LIGHT_WORKER_BUDGET)


#: Stop event for the worker currently running on this task's thread.
#:
#: ``asyncio.to_thread`` propagates the calling context into the worker
#: thread, so a worker can read this var and stop early instead of running
#: to completion after the caller has already timed out or been cancelled.
#: ``run_worker`` sets it per call; workers that cannot poll (short pure
#: functions, in-flight HTTP) simply ignore it and are bounded by the wait.
current_stop_event: ContextVar[threading.Event | None] = ContextVar(
    "recon6_stop_event", default=None
)


class WorkerCancelledError(RuntimeError):
    """A worker stopped early because its stop event was set."""


async def run_worker(func: Any, *args: Any, budget: float | None = None, **kwargs: Any) -> Any:
    """Run a sync worker in a thread, bounded and cancellable (F-09 + P-09).

    The ``wait_for`` budget bounds the *wait* (F-09). On timeout or on
    cancellation of the awaiting task, the per-call stop event is set before
    re-raising, so a polling worker (Demucs child, offline splitter, synth
    fallback) actually stops its *work* instead of running on unobserved
    (P-09 / DELTA-P-01). The event is visible to the worker thread through
    :data:`current_stop_event`.
    """
    name = getattr(func, "__name__", "worker")
    timeout = WORKER_BUDGETS.get(name, LIGHT_WORKER_BUDGET) if budget is None else budget
    stop = threading.Event()
    token = current_stop_event.set(stop)
    try:
        return await asyncio.wait_for(
            asyncio.to_thread(func, *args, **kwargs), timeout
        )
    except (TimeoutError, asyncio.TimeoutError, asyncio.CancelledError):
        # Timeout or cancellation abandons the wait; signal the work to
        # stop too (DELTA-P-01: the wait half alone is not a fix).
        stop.set()
        raise
    finally:
        current_stop_event.reset(token)


# ---------------------------------------------------------------------------
# P-04: lazy concurrency caps
# ---------------------------------------------------------------------------

#: Concurrency caps by work class: 1 separation, 2 stem-gen, 4 route_chat.
SEMAPHORE_LIMITS: dict[str, int] = {
    "separation": 1,
    "stem-gen": 2,
    "route_chat": 4,
}

_semaphores: dict[str, asyncio.Semaphore] = {}


def _get_semaphore(name: str) -> asyncio.Semaphore:
    """Lazily create the semaphore for a work class inside the running loop."""
    sem = _semaphores.get(name)
    if sem is None:
        sem = asyncio.Semaphore(SEMAPHORE_LIMITS[name])
        _semaphores[name] = sem
    return sem


@asynccontextmanager
async def concurrency_slot(name: str) -> AsyncIterator[None]:
    """Hold one concurrency slot for a work class, or fail fast when busy.

    The check-then-acquire is atomic with respect to the event loop: no
    ``await`` sits between the ``locked()`` check and the decrement in the
    ``acquire()`` fast path, so a second task cannot slip in between.
    """
    sem = _get_semaphore(name)
    if sem.locked():
        raise RuntimeError(
            f"{name} busy: concurrency cap ({SEMAPHORE_LIMITS[name]}) reached; "
            "retry later"
        )
    await sem.acquire()
    try:
        yield
    finally:
        sem.release()


# ---------------------------------------------------------------------------
# P-12 Step 1: in-process idempotency registry
# ---------------------------------------------------------------------------

#: D8: Step 1 only. In-process, last 128 entries, keyed by the SHA-256 of the
#: canonical (sorted-key JSON) tool params. A retry with identical params
#: returns the stored result with ``replayed: True`` instead of re-running
#: the work (and re-writing timestamped outputs). A durable / server-side
#: key is Step 2 and is deliberately NOT built here.
class IdempotencyRegistry:
    def __init__(self, max_entries: int = 128) -> None:
        self._max_entries = max_entries
        self._entries: OrderedDict[str, Any] = OrderedDict()

    @staticmethod
    def _key(tool: str, params: dict[str, Any]) -> str:
        canonical = json.dumps(params, sort_keys=True, default=str, separators=(",", ":"))
        return f"{tool}:{hashlib.sha256(canonical.encode('utf-8')).hexdigest()}"

    def lookup(self, tool: str, params: dict[str, Any]) -> dict[str, Any] | None:
        entry = self._entries.get(self._key(tool, params))
        if entry is None:
            return None
        self._entries.move_to_end(self._key(tool, params))
        replayed = copy.deepcopy(entry)
        if isinstance(replayed, dict):
            replayed["replayed"] = True
        return replayed

    def store(self, tool: str, params: dict[str, Any], result: Any) -> None:
        key = self._key(tool, params)
        self._entries[key] = copy.deepcopy(result)
        self._entries.move_to_end(key)
        while len(self._entries) > self._max_entries:
            self._entries.popitem(last=False)

    def clear(self) -> None:
        self._entries.clear()

    def __len__(self) -> int:
        return len(self._entries)


IDEMPOTENCY_REGISTRY = IdempotencyRegistry()


# ---------------------------------------------------------------------------
# P-10 Step 1: progress emitter
# ---------------------------------------------------------------------------

async def emit_progress(
    progress: float,
    total: float | None = None,
    message: str | None = None,
    ctx: Any | None = None,
    fastmcp: Any | None = None,
) -> str:
    """Emit one progress update for a long-running tool call.

    Prefers ``ctx.report_progress`` (FastMCP ``Context``, present in the
    pinned ``mcp>=1.2.0,<2`` SDK as ``report_progress(progress, total)``,
    verified against the mcp 1.2.0 wheel) when a context is available, either
    passed in directly or via ``fastmcp.get_context()`` during a request.
    Otherwise falls back to a single JSON line on stderr, so progress is
    still observable when no MCP client asked for progress notifications
    (``report_progress`` itself no-ops without a progress token).

    Returns ``"ctx"`` when the SDK path was used, else ``"stderr"``.
    """
    target = ctx
    if target is None and fastmcp is not None:
        get_context = getattr(fastmcp, "get_context", None)
        if callable(get_context):
            try:
                target = get_context()
            except Exception:
                target = None
    if target is not None:
        report = getattr(target, "report_progress", None)
        if callable(report):
            try:
                await report(progress, total)
                return "ctx"
            except Exception:
                pass  # fall through to the stderr emitter
    sys.stderr.write(
        json.dumps(
            {
                "type": "mcp_progress",
                "progress": progress,
                "total": total,
                "message": message,
            }
        )
        + "\n"
    )
    sys.stderr.flush()
    return "stderr"
