# REA Spec 05 — AI-brain consent gate

**Status:** spec only — clean-room behavioral spec distilled from REA
pass 2 §2.6/§2.10 and §4 pattern 7. No code copied, no build started.
**TCS has no license** — this spec adds no external code and names no
license for TCS.

**Sources:** REA pass 2 report
(`docs/state/rea/rea-report-pass2-2026-12-07.md`), §2.6 (Waveform
14.1), §2.10 (FL Studio 2026.2), §4 pattern 7, §5 (verified /
assumed / untested).

## Purpose

Give TCS's AI brain (Ollama bridge) a safety shape before it acts on
the project: per-request consent before any mutation, minimal reads,
no retention after the session, and a chores-only scope. The pattern
is a synthesis of two proprietary references — Waveform's scripting-API
shape (how the brain acts) and FL Studio Gopher's consent gate (when
it is allowed to act). Both references are behavioral specs from
public docs; neither was decompiled.

## Upstream evidence

All cites are paraphrase with file:line or document references. No
upstream source text is reproduced in this spec.

### Waveform 14.1 — the acting shape (scripting API, not chat alone)

- Tracktion Waveform 14.1 (proprietary, ideas-only; public manual
  build 14.1.22-beta, `Tracktion/waveform_manual` @ `3f4c52d7…`).
  The Assistant works via a scripting API, not chat alone: `wf.*` JS
  macros, shortcuts, render, measure, fix-and-re-measure with
  before/after numbers. Context = tempo/key/selection/Info field.
- Local-model mode via Ollama/LM Studio needs ≥16k context (32k+
  better) and Fast/Standard/Heavy Auto tiers — and small local models
  struggle with tool-calling. That warning applies directly to TCS's
  local Ollama brain: a small model driving 78 tools is the exact
  failure mode Waveform documents.
- Render queue as a behavior spec: strictly serial jobs, non-blocking
  dialog, live waveform preview, Cancel All, no half-files on
  cancel/fail, per-job measured loudness; assistant/script renders lock
  the Edit behind a Cancel overlay (closing asks Stop vs Keep
  Rendering) — a mode handshake TCS's epoch guard can adopt.

### FL Studio 2026.2 Gopher — the consent gate

- FL Studio 2026.2 (proprietary, ideas-only; current stable
  26.2.0.5858 Windows / 26.2.0.5708 macOS, released 1 Dec 2026).
  Gopher's consent gate is the AI-brain safety pattern: per-request
  **Approve/Deny** before any project mutation, reads only what the
  task needs, nothing retained after the session, chores-only scope
  (organize tracks, set levels, route audio, generate Piano Roll/VFX
  scripts — no melodies/chords/presets/automation per press reports).
- **Assumption, recorded:** Gopher's exact scope (no
  melodies/chords/presets/automation) rests on press reports, not
  Image-Line's own docs (pass 2 §5). Gopher's exact Approve/Deny
  coverage per action class is UNVERIFIED. The spec adopts the gate
  shape, not the unverified scope list — the chores-only tool classes
  for TCS are defined in the TCS mapping below, not copied from the
  press reports.

### Synthesis (pass 2 §4 pattern 7)

TCS's brain should take Waveform's API shape with Gopher's consent
gate: the brain acts through a defined tool/scripting surface (the MCP
tools), and every mutating request passes an explicit per-request
Approve/Deny before it touches the project.

## Exact TCS mapping

Verified against live main `b2ecea0c` via the repo record (UVR5 Phase
A merged as #62; the AI-brain files are long-standing on main):

| Spec element | TCS location | Notes |
|---|---|---|
| Brain (local model) | `src/GhostBrain.cpp` / `src/GhostBrain.h` | In-DAW AI surface. |
| Brain settings | `src/AiBrainSettingsComponent.h` | Consent-gate UI lives here (Approve/Deny surface, per-request prompt, retention indicator). |
| Tool router | `mcp/llm_router.py` | Routes brain requests to tools; the gate is enforced here, before any tool call. |
| Tool surface | `mcp/daw_mcp_server.py` | 78 MCP tools, 20 read-only (count as merged in #62; re-verify on main — see verification commands). The gate distinguishes read-only tools (no prompt) from mutating tools (prompt). |
| Worker / sidecar | `mcp/ai_audio_worker.py` | Long-running jobs (stems, UVR5) run here; a mutating job approved once must not silently widen its scope mid-run. |
| Transport | Ollama on `127.0.0.1:11450` | Port `11434` appears nowhere in TCS code. |

Gate mechanics (required behavior):

1. **Per-request Approve/Deny.** Every brain request that would
   mutate the project (edit, add/remove clip or track, change a
   parameter, render, export, move a file) presents one Approve/Deny
   prompt naming the exact mutation before it runs. No mutation runs
   on a stale or blanket approval. Read-only requests (query state,
   measure loudness, list models) need no prompt.
2. **Read minimization.** The brain reads only what the task needs:
   the request declares its read set (tempo/key/selection/project
   state as applicable) and the router refuses reads outside it.
3. **No retention after the session.** Nothing the brain read or
   generated for a request is retained after the session ends, unless
   the user explicitly saves it into the project. Session-scoped
   context is discarded on session end.
4. **Chores-only tool classes (TCS definition).** Mutating tools the
   gate may approve, once confirmed per request: organize tracks,
   set levels, route audio, render/export (with the render-queue
   handshake from spec 08), generate patterns/scripts. The gate must
   NOT approve, even on request, without an additional explicit
   confirmation step: deleting project data, overwriting files, and
   any action that changes the license/attribution state of the
   project.
5. **Small-model guard.** The router must treat tool-calling as
   unreliable on small local models (Waveform's warning): a failed or
   ambiguous tool call is surfaced to the user instead of retried
   silently, and never auto-escalated to a broader tool class.

## Acceptance criteria

1. No mutating MCP tool call executes without a per-request
   Approve/Deny recorded for that exact request. A test that calls a
   mutating tool without approval fails.
2. The router rejects reads outside the request's declared read set.
3. After a session ends, no request-scoped context remains readable
   by a later session (verified by a test that opens a new session
   and asserts the prior context is gone).
4. The chores-only list above is enforced: destructive/overwrite
   actions require an additional explicit confirmation beyond the
   per-request approval.
5. The gate UI (Approve/Deny surface) is reachable from
   `AiBrainSettingsComponent` and shows the exact mutation before
   approval.
6. No Gopher scope claim from press reports is presented as verified
   fact in code or docs — the assumption is recorded in the spec
   (above) and in any implementation notes.

## Verification commands

```sh
# Python suite still green after any router change (baseline 173 OK
# on the #62 tree; re-verify the count on main first)
python -B -m unittest discover -s mcp -p "test_*.py"

# Tool inventory on main (re-verify the 78-tool / 20-read-only count)
grep -c "@mcp.tool" mcp/daw_mcp_server.py; grep -c "def " mcp/daw_mcp_server.py

# Gate enforcement is a code-review + test gate: mutating-tool tests
# must assert approval is required (new tests under mcp/test_*.py);
# no CI job executes tcs_tests today, so the C++ half of the gate
# is laptop-gated until the ctest step lands (see spec 07)

# No blanket approval exists in the router
grep -rn "auto_approve\|approve_all\|skip_consent" mcp/ src/GhostBrain.* || echo "no blanket approval"
```

Windows runtime runs (Approve/Deny UI on screen, end-to-end brain
request) are laptop-gated — the VM has no Windows runtime.

## Decisions still Glenn's

- **Rollout only:** default-on vs opt-in for existing automations,
  and the final chores-only tool-class list. The gate mechanics above
  are the REA recommendation the spec encodes; how it rolls out to
  existing flows is Glenn's call.
- **TCS's own license** — untouched by this spec; no external code is
  added and no license is named.
- **Model choice** — which Ollama model the brain uses (the router
  still pins `qwen2.5:3b` at `mcp/llm_router.py:18`; that pin is
  stale context, not a decision made here) is Glenn's call.
- **WO-040+ pick and D7** — untouched by this spec.
