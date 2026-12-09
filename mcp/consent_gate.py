"""AI-brain consent gate for the TCS MCP bridge (REA spec 05).

Per-request Approve/Deny before any mutating MCP tool call, minimal
reads, no retention after the session, and a chores-only scope. The
gate is a behavioural implementation of the pattern distilled in
``docs/state/rea/`` spec 05 (Waveform scripting-API shape + FL Studio
Gopher consent-gate shape); no upstream source text is used here, and
nothing in this module is copied from any other project.

Enforcement point (CORRECTION to spec 05): the spec maps the gate to
``mcp/llm_router.py`` ("the gate is enforced here, before any tool
call"), but ``llm_router.py`` only routes chat text to a model — it
never dispatches tool calls. The single choke point every tool passes
through is ``require_scope`` in ``mcp/daw_mcp_server.py``, so the gate
is consulted there, after the existing ``TOOL_SCOPES`` check. This
module does not touch ``llm_router.py``.

Rollout flag: ``TCS_CONSENT_GATE``, default OFF. When off, the gate
is inert — ``authorize()`` returns ``True`` without consulting any
approver and existing flows are byte-for-byte unchanged. When on,
MUTATE / DESTRUCTIVE tool calls need a per-request approval for that
exact (tool name + arguments) call, and READ_ONLY tools never need
approval. Whether the gate ships default-on or opt-in for existing
automations, and the final chores-only tool-class list below, are
Glenn's call — the mechanism here is deliberately conservative (fail
closed) until he decides.

What the gate enforces when enabled:

* Per-request approval. An approval covers one exact (tool name +
  arguments) call. There are no blanket or wildcard approvals, and a
  stored approval is consumed on first use — it can never be reused
  for a later call, even an identical one (a fresh approval is needed
  per request).
* Approver callback. ``register_approver(callback)`` takes a callable
  receiving ``(tool_name, args, scope)`` and returning ``bool``. The
  gate consults it when no stored one-shot approval covers the call.
  When the gate is enabled but NO approver is registered, it FAILS
  CLOSED: MUTATE / DESTRUCTIVE calls are denied with a clear message,
  never silently approved.
* Session-scoped context. Approvals, the declared read set, the
  request-scoped context, and the failure log live in a
  ``ConsentSession``. ``end_session()`` discards all of it, so a later
  session cannot read a prior session's context or reuse its
  approvals.
* Read minimization. A request declares its read set
  (``declare_read_set``); ``check_read`` refuses reads outside it.
  When no read set has been declared, there is nothing to enforce
  against and reads are allowed.
* Chores-only classes. The only MUTATE classes the gate may approve
  are the five from spec 05: organize tracks, set levels, route
  audio, render/export, generate patterns/scripts. A MUTATE tool
  outside those classes is denied even if the approver says yes.
  The per-tool mapping in ``CHORE_CLASSES`` is provisional — the
  final list is Glenn's call.
* Extra confirmation for destructive actions. Deleting project data,
  overwriting files, and anything changing license/attribution state
  need an additional explicit confirmation beyond the per-request
  approval, via a separately registered extra confirmer. With no
  extra confirmer registered the gate fails closed. All
  DESTRUCTIVE-scope tools need it; so does any call whose arguments
  carry an explicit ``overwrite`` / ``force`` / ``delete`` flag.
* Small-model guard. The gate never auto-escalates scope on a retry
  and never silently retries: ``allow_retry_or_escalation`` always
  returns ``False``, and a failed or ambiguous tool call is recorded
  in the session failure log and surfaced by raising
  ``SurfacedToolFailure`` instead of being retried.

Out of scope (follow-up once Glenn decides the rollout): there is NO
C++ Approve/Deny UI here and NO IPC approval protocol — the spec
does not define the protocol, and inventing it is out of scope. Until
that follow-up lands, the approver is registered in-process (tests,
or a future bridge-side prompter); with the flag on and no approver,
the gate denies mutations, which is the safe default.
"""

from __future__ import annotations

import json
import os
import time
from typing import Any, Callable

__all__ = [
    "CHORE_CLASSES",
    "CHORE_CLASS_NAMES",
    "CONSENT_GATE",
    "CONSENT_GATE_ENV",
    "EXTRA_CONFIRMATION_TOOLS",
    "ConsentGate",
    "ConsentGateError",
    "ConsentSession",
    "SurfacedToolFailure",
    "consent_gate_enabled",
]

# Env flag for the rollout. Default OFF: existing flows are unchanged
# until Glenn decides default-on vs opt-in. Accepted "on" values are
# "1" / "true" / "yes" / "on" (case-insensitive); anything else is off.
CONSENT_GATE_ENV = "TCS_CONSENT_GATE"

_READ_ONLY = "read_only"
_MUTATE = "mutate"
_DESTRUCTIVE = "destructive"

# Chores-only MUTATE classes (spec 05 §"Chores-only tool classes").
# Tool name -> class. PROVISIONAL: the final list is Glenn's call.
# A MUTATE tool absent from this table is outside the chores-only
# scope and the gate denies it even if the approver says yes.
CHORE_CLASSES: dict[str, str] = {
    # organize tracks
    "create_instrument_track": "organize tracks",
    "duplicate_arrangement_section": "organize tracks",
    "comp_track_takes": "organize tracks",
    "punch_and_roll_splice": "organize tracks",
    "import_audio_stem": "organize tracks",
    "load_vo_script": "organize tracks",
    "build_vo_demo_reel_layout": "organize tracks",
    # set levels
    "set_mixer_channel": "set levels",
    "set_track_eq": "set levels",
    "auto_balance_mix_lufs": "set levels",
    "apply_mastering_preset": "set levels",
    "write_track_automation": "set levels",
    # route audio
    "configure_fx_send": "route audio",
    "patch_modular_rack": "route audio",
    "add_rack_machine": "route audio",
    "add_rack_module": "route audio",
    "build_guitar_pedalboard": "route audio",
    # render/export
    "export_master_wav": "render/export",
    "export_abc_audition": "render/export",
    "export_seamless_game_loop": "render/export",
    "export_adaptive_bgm_stems": "render/export",
    "export_godot_audio_pack": "render/export",
    "render_mix_cd_blend": "render/export",
    "bounce_track_to_stem": "render/export",
    "separate_audio_stems": "render/export",
    "separate_audio_stems_batch": "render/export",
    "generate_ai_audio_stem": "render/export",
    # generate patterns/scripts
    "write_piano_roll_notes": "generate patterns/scripts",
    "generate_bgm_arrangement": "generate patterns/scripts",
    "generate_chord_progression": "generate patterns/scripts",
    "generate_song_arrangement": "generate patterns/scripts",
    "generate_arrangement": "generate patterns/scripts",
    "write_drum_step_pattern": "generate patterns/scripts",
    "generate_vo_practice_script": "generate patterns/scripts",
    "generate_vo_line": "generate patterns/scripts",
    "transcribe_audio_to_midi": "generate patterns/scripts",
    "deconstruct_song_to_midi": "generate patterns/scripts",
    "remix_from_snatched_riff": "generate patterns/scripts",
    "quantize_track_to_scale": "generate patterns/scripts",
    "capture_retrospective_midi": "generate patterns/scripts",
}
CHORE_CLASS_NAMES = frozenset(
    {
        "organize tracks",
        "set levels",
        "route audio",
        "render/export",
        "generate patterns/scripts",
    }
)

# MUTATE tools that always need the extra confirmation even though
# their scope is not DESTRUCTIVE (deleting project data, overwriting
# files, license/attribution changes). Today only forget_voice is
# named here — it is already DESTRUCTIVE scope, listed for the
# "deleting project data" rule so the reason survives a scope-table
# edit. No current MUTATE tool changes license/attribution state; a
# future one must be added here, not silently approved.
EXTRA_CONFIRMATION_TOOLS = frozenset({"forget_voice"})

# Argument keys whose explicit True value marks a call as
# overwriting / deleting, and therefore needing extra confirmation.
_OVERWRITE_ARG_KEYS = ("overwrite", "force", "delete")


class ConsentGateError(RuntimeError):
    """A consent-gate denial or surfaced failure."""


class SurfacedToolFailure(ConsentGateError):
    """A failed or ambiguous tool call, surfaced instead of retried.

    Raised by ``ConsentGate.surface_failure`` after the failure is
    recorded in the session log. The gate never silently retries and
    never auto-escalates scope (see ``allow_retry_or_escalation``).
    """


def consent_gate_enabled() -> bool:
    """True only when TCS_CONSENT_GATE is explicitly on; default OFF."""
    return os.environ.get(CONSENT_GATE_ENV, "").strip().lower() in {
        "1",
        "true",
        "yes",
        "on",
    }


def _canonical_args(args: Any) -> str:
    """Stable key for an exact (tool, args) call; dict keys sorted."""
    return json.dumps(args, sort_keys=True, default=str)


class ConsentSession:
    """Session-scoped consent state: approvals, context, read set.

    Everything the brain read or generated for a request lives here
    and is discarded by ``end()`` — nothing survives into the next
    session unless the user explicitly saved it into the project.
    """

    def __init__(self) -> None:
        # One-shot approvals: approval key -> {"extra_confirmed": bool}.
        # Consumed (deleted) on first use; never reused, never wildcard.
        self._approvals: dict[str, dict[str, bool]] = {}
        # Request-scoped context (tempo/key/selection/project state
        # the request declared it needs). Discarded with the session.
        self._context: dict[str, Any] = {}
        # Declared read set, or None when the request declared none.
        self._read_set: frozenset[str] | None = None
        # Surfaced tool failures (small-model guard audit trail).
        self._failures: list[dict[str, Any]] = []

    # -- approvals (one-shot, exact-match only) --------------------

    def store_approval(self, key: str, *, extra_confirmed: bool) -> None:
        self._approvals[key] = {"extra_confirmed": extra_confirmed}

    def consume_approval(self, key: str) -> dict[str, bool] | None:
        """Take the stored approval for ``key`` if present, else None.

        Consuming deletes it: the same approval can never authorize a
        second call, even an identical one.
        """
        return self._approvals.pop(key, None)

    # -- request-scoped context ------------------------------------

    def set_context(self, name: str, value: Any) -> None:
        self._context[name] = value

    def get_context(self, name: str, default: Any = None) -> Any:
        return self._context.get(name, default)

    # -- read minimization -----------------------------------------

    def declare_read_set(self, reads: Any) -> None:
        """Declare the reads this request needs (e.g. tempo/key)."""
        self._read_set = frozenset(str(r) for r in reads)

    def check_read(self, name: str) -> None:
        """Refuse a read outside the declared read set.

        Raises PermissionError only when a read set was declared and
        ``name`` is not in it; with no declared set there is nothing
        to enforce against.
        """
        if self._read_set is not None and name not in self._read_set:
            raise PermissionError(
                f"Consent gate: read {name!r} is outside the request's "
                f"declared read set {sorted(self._read_set)}; refusing."
            )

    # -- small-model guard: surfaced failures ----------------------

    def record_failure(
        self, tool_name: str, args: Any, error: Any
    ) -> dict[str, Any]:
        record = {
            "tool": tool_name,
            "args": args,
            "error": str(error),
            "timestamp": time.monotonic(),
        }
        self._failures.append(record)
        return record

    @property
    def failures(self) -> list[dict[str, Any]]:
        return list(self._failures)

    # -- teardown ----------------------------------------------------

    def end(self) -> None:
        """Discard everything session-scoped. Nothing is retained."""
        self._approvals.clear()
        self._context.clear()
        self._read_set = None
        self._failures.clear()


# Approver callback: (tool_name, args, scope) -> bool, where scope is
# one of "read_only" / "mutate" / "destructive". The extra confirmer
# has the same signature and is consulted only for the additional
# explicit confirmation destructive actions require.
Approver = Callable[[str, Any, str], bool]


class ConsentGate:
    """Per-request consent gate for MCP tool calls.

    The gate is a mechanism, not a UI: the approver (and the extra
    confirmer) are registered in-process. The C++ Approve/Deny surface
    and the IPC approval protocol are a follow-up once Glenn decides
    the rollout; until then, enabled + no approver fails closed.
    """

    def __init__(self) -> None:
        self._approver: Approver | None = None
        self._extra_confirmer: Approver | None = None
        self._session: ConsentSession | None = None

    # -- wiring ------------------------------------------------------

    def register_approver(self, callback: Approver) -> None:
        self._approver = callback

    def unregister_approver(self) -> None:
        self._approver = None

    def register_extra_confirmer(self, callback: Approver) -> None:
        self._extra_confirmer = callback

    def unregister_extra_confirmer(self) -> None:
        self._extra_confirmer = None

    def reset(self) -> None:
        """Clear callbacks and discard the session (tests / restart)."""
        self._approver = None
        self._extra_confirmer = None
        self._session = None

    # -- sessions ----------------------------------------------------

    def new_session(self) -> ConsentSession:
        """End any current session and start a fresh, empty one."""
        if self._session is not None:
            self._session.end()
        self._session = ConsentSession()
        return self._session

    def end_session(self) -> None:
        """Discard the current session: approvals, context, read set."""
        if self._session is not None:
            self._session.end()
            self._session = None

    @property
    def session(self) -> ConsentSession | None:
        return self._session

    def _ensure_session(self) -> ConsentSession:
        if self._session is None:
            self._session = ConsentSession()
        return self._session

    # -- classification ----------------------------------------------

    @staticmethod
    def requires_extra_confirmation(
        tool_name: str, args: Any, scope: str
    ) -> bool:
        """True when a call needs confirmation beyond per-request approval.

        DESTRUCTIVE-scope tools always; so do tools in
        EXTRA_CONFIRMATION_TOOLS, and any call whose arguments carry
        an explicit overwrite / force / delete flag.
        """
        if scope == _DESTRUCTIVE:
            return True
        if tool_name in EXTRA_CONFIRMATION_TOOLS:
            return True
        if isinstance(args, dict):
            return any(bool(args.get(key)) for key in _OVERWRITE_ARG_KEYS)
        return False

    # -- approval ----------------------------------------------------

    def _approval_key(self, tool_name: str, args: Any) -> str:
        return f"{tool_name}\x00{_canonical_args(args)}"

    def request_approval(
        self,
        tool_name: str,
        args: Any,
        scope: str,
        *,
        extra_confirmed: bool = False,
    ) -> bool:
        """Ask the approver for one exact (tool, args) call.

        Returns True and stores a one-shot approval when the approver
        says yes (and, for destructive calls, the extra confirmation
        was given). Returns False without storing anything otherwise.
        READ_ONLY never needs approval. When the gate flag is off this
        is a no-op returning True and nothing is stored.
        """
        if not consent_gate_enabled():
            return True
        if scope == _READ_ONLY:
            return True
        if scope == _MUTATE and tool_name not in CHORE_CLASSES:
            return False
        if self.requires_extra_confirmation(tool_name, args, scope):
            if not extra_confirmed and not self._confirm_extra(
                tool_name, args, scope
            ):
                return False
            extra_confirmed = True
        if self._approver is None:
            return False
        if not self._approver(tool_name, args, scope):
            return False
        self._ensure_session().store_approval(
            self._approval_key(tool_name, args),
            extra_confirmed=extra_confirmed,
        )
        return True

    def consume_approval(self, tool_name: str, args: Any) -> bool:
        """True if a stored one-shot approval covers this exact call.

        Consumes (deletes) it: no stale-approval reuse, no second use
        of an identical call.
        """
        session = self._session
        if session is None:
            return False
        record = session.consume_approval(
            self._approval_key(tool_name, args)
        )
        return record is not None

    def _confirm_extra(self, tool_name: str, args: Any, scope: str) -> bool:
        """The additional explicit confirmation destructive actions need.

        Fail closed: with no extra confirmer registered there is no
        confirmation to give, so this returns False.
        """
        if self._extra_confirmer is None:
            return False
        return bool(self._extra_confirmer(tool_name, args, scope))

    def authorize(
        self,
        tool_name: str,
        args: Any,
        scope: str,
        *,
        extra_confirmed: bool = False,
    ) -> bool:
        """Allow or deny one exact tool call; raises on denial.

        The single choke point ``require_scope`` calls after the
        TOOL_SCOPES check. READ_ONLY always passes. When the flag is
        off this returns True immediately — behavior is exactly as
        today. When on: a stored one-shot approval for this exact call
        is consumed; otherwise the approver is consulted now (and its
        yes covers this call only). Destructive calls additionally
        need the extra confirmation. Every denial raises
        PermissionError with a clear message before any tool body
        runs; nothing is ever silently approved.
        """
        if not consent_gate_enabled():
            return True
        if scope == _READ_ONLY:
            return True
        session = self._ensure_session()
        if scope == _MUTATE and tool_name not in CHORE_CLASSES:
            raise PermissionError(
                f"Consent gate: tool {tool_name!r} is outside the "
                "chores-only classes (organize tracks, set levels, "
                "route audio, render/export, generate patterns/"
                "scripts); the gate cannot approve it. The final "
                "class list is Glenn's call."
            )
        needs_extra = self.requires_extra_confirmation(
            tool_name, args, scope
        )
        stored = session.consume_approval(
            self._approval_key(tool_name, args)
        )
        if stored is not None:
            if not needs_extra or stored["extra_confirmed"] or extra_confirmed:
                return True
            # Stored approval predates the extra-confirmation
            # requirement: discard it (never reused) and fall through
            # to the inline path, which re-confirms explicitly.
        if needs_extra and not extra_confirmed:
            if not self._confirm_extra(tool_name, args, scope):
                raise PermissionError(
                    f"Consent gate: {tool_name!r} is destructive "
                    "(deleting project data, overwriting files, or "
                    "changing license/attribution state) and needs an "
                    "additional explicit confirmation beyond the "
                    "per-request approval; none was given (no extra "
                    "confirmer is registered, or it declined)."
                )
        if self._approver is None:
            raise PermissionError(
                f"Consent gate: {tool_name!r} needs per-request "
                "approval, but the gate is enabled with no approver "
                "registered; failing closed. Register an approver "
                "(the C++ Approve/Deny surface / IPC protocol is the "
                "follow-up for this) or turn the gate off with "
                f"{CONSENT_GATE_ENV}=0."
            )
        if not self._approver(tool_name, args, scope):
            raise PermissionError(
                f"Consent gate: approval denied for {tool_name!r} "
                f"with args {_canonical_args(args)}."
            )
        return True

    # -- read minimization (delegated to the session) ----------------

    def declare_read_set(self, reads: Any) -> None:
        self._ensure_session().declare_read_set(reads)

    def check_read(self, name: str) -> None:
        self._ensure_session().check_read(name)

    # -- request-scoped context (delegated to the session) -----------

    def set_context(self, name: str, value: Any) -> None:
        self._ensure_session().set_context(name, value)

    def get_context(self, name: str, default: Any = None) -> Any:
        session = self._session
        if session is None:
            return default
        return session.get_context(name, default)

    # -- small-model guard -------------------------------------------

    def record_failure(
        self, tool_name: str, args: Any, error: Any
    ) -> dict[str, Any]:
        """Record a failed or ambiguous tool call in the session log."""
        return self._ensure_session().record_failure(tool_name, args, error)

    @property
    def failures(self) -> list[dict[str, Any]]:
        session = self._session
        if session is None:
            return []
        return session.failures

    def surface_failure(self, tool_name: str, args: Any, error: Any) -> None:
        """Record a failed/ambiguous call and raise; never retry it.

        The failure is surfaced to the caller instead of retried
        silently, and scope is never auto-escalated on a retry.
        """
        self.record_failure(tool_name, args, error)
        raise SurfacedToolFailure(
            f"Consent gate: tool call {tool_name!r} with args "
            f"{_canonical_args(args)} failed or was ambiguous: {error}. "
            "Surfaced instead of retried; scope was not escalated."
        )

    @staticmethod
    def allow_retry_or_escalation(tool_name: str, args: Any) -> bool:
        """Always False: the gate never auto-retries or auto-escalates.

        A failed or ambiguous tool call is surfaced (see
        ``surface_failure``); a retry, if the user wants one, is a new
        per-request approval at the same scope — never a broader one.
        """
        return False


# Module-level gate wired into require_scope in daw_mcp_server.py.
# Tests construct their own ConsentGate() instead of using this one.
CONSENT_GATE = ConsentGate()
