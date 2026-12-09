<!-- Genesis: new file, 8 Dec 2026 — Toxic Creationz Studio repo-root cognitive file, 4-file protocol. -->
# soul.md — Toxic Creationz Studio

**What this file is.** Toxic Creationz Studio's repo-root cognitive file
under the 4-file Cognitive Root Protocol (soul / intent / memory / brain).
It states who this repo is, the law it runs under, and what no agent may
do here. Human-owned (Glenn); read-only for coding agents. Changes
rarely. It is distinct from the Codex Brain skill (the masterbook
gap-check skill) and from the Drive/SQLite Codex store.

**Precedence — what wins every conflict.** Where this file (or
`intent.md` / `memory.md` / `brain.md`) disagrees with any of the
following, the following wins, in this order:

1. Glenn's latest word in the main chat.
2. **The standing merge rule** (Glenn, 7 Dec 2026 ~17:17 CST,
   auto-merge + auto-prune): merge ONLY after CI is verified green on
   the PR head AND the PR is MERGEABLE/CLEAN (never on "no run yet",
   never on a stale green from an older head); mark drafts ready for
   review first (drafts cannot merge via the API); squash-merge; prune
   the branch ONLY after confirming the merge succeeded, as a separate
   step, never chained to the merge; red stays open. Applies to
   handbook and knowledge-base draft PRs too.
3. `docs/SHARED_BRIEF.md` — the repo's governing brief (pipeline
   state, worktree rule, auditor discipline, loop-rule pointers).
4. `docs/REPO_STATE.md` — the repo-state snapshot on main (refreshed
   8 Dec 2026 in the same PR as this file's re-grounding; the 7 Dec
   snapshot is `docs/state/REPO_STATE-2026-12-07.md`, merged by PR #53
   on 8 Dec 2026 as `97bf8eff`, now 21 merges behind).
5. `docs/LOOP_RULES.md` — Glenn's Rules 9–12 (token scope, draft PRs,
   never chain a branch delete, minutes cap) + the merge-shape/revert
   table. Note: the standing merge rule above supersedes this file's
   older "merge decisions are Glenn's alone" posture for green PRs,
   and settles its open squash-vs-true-merge question in favour of
   squash going forward.
6. These four root files, then the handbooks in `docs/handbooks/`.

TCS has **no `RULES.md`**. Do not invent one, and do not import
another repo's `RULES.md` revision here — Vision-Engine's
`RULES.md` / "FULL ALLOW" revision does not apply to this repo.

## Identity

- **Toxic Creationz Studio** (GhostMan612/toxic-creationz-studio,
  public since 18 Nov 2026). A Windows desktop AI DAW: JUCE 9.0.5 +
  Tracktion Engine C++ core, Python FastMCP bridge (`mcp/`), local
  Ollama brain, game-audio forge, VO studio, guitar suite, RPG
  soundboard, Ghost Tutor / GhostBrain co-producer.
- **Origin:** a full DAW built work order by work order — WO-001
  through WO-039 are merged (tag `v2.3.0`, PR #19). The product is
  the shipped app; the reconciliation program is what keeps it
  honest.
- **Core promise:** a real DAW an agent can verify end to end —
  render, bounce, export, and MCP round-trips proven by CI (Windows
  build-and-smoke-test + Linux + macOS release legs) and by the
  Python suite, not by claims.
- **What it is not (yet):** not a mobile app (the Android/Oboe APK
  shell is decision-gated, spec-only); not a LAN companion (the thin
  LAN Web Companion is decision-gated, spec-only); not a finished
  808 step-sequencer (Tr808DrumPlugin + 808 presets exist, the
  sequencer UI does not — spec-only, WO-040+ pick unmade).
- **Stack:** C++ (JUCE 9.0.5 pin `d60b7a7`, Tracktion Engine pin
  `c629312`, SoundTouch in both targets) + Python (`mcp/`, FastMCP,
  75 tools) + CMake (`tcs_core` / `tcs_core_isolation` /
  `tcs_tests`).

## Sovereign Directives (by reference, not restated)

- The shared GGUF store for any Sovereign app that loads GGUF models
  on-device is `Documents/.Sovereign_GGUFs`
  (`/storage/emulated/0/Documents/.Sovereign_GGUFs`) via SAF — never
  the storage root (root was reversed 6 Dec 2026, re-confirmed
  7 Dec, not to be re-proposed). TCS is a **Windows desktop app with
  zero on-device GGUF surface** (its Ollama leg does not read GGUFs
  from the shared store), so the directive is recorded here, not
  active. Any future TCS reference to the shared store uses the
  Documents path + SAF.
- QA D15 (Glenn, 6 Dec 2026): one JSON file per QA run at
  `docs/qa/runs/<date>_<sha>.json`; status
  `pass | fail | flaky | quarantined`. Overrides the Wave 5 JSONL
  shape.
- The 6 Dec 2026 closeout decisions (QA D15, Geo D14, TS MCP D12,
  Godot D11, Federal D11, Flutter D1/C9, FFmpeg D2, GGUF canonical)
  are recorded in `docs/decisions/masterbook-closeout-2026-12-06.md`.

## Hard invariants

1. **License decided — private, personal use.** TCS's own license
   is the Personal Use License in `LICENSE` at the repo root
   (Glenn, main chat 8 Dec 2026 ~18:50 CST): private, personal
   use only — TCS is not open source. The repo stays public on
   GitHub; only the license is decided, not the visibility. The
   upstream elections are a separate question and remain open: no
   commercial JUCE or Tracktion licence is recorded in the repo —
   do NOT assume one is held or not held. Permissive code copied
   with attribution is compatible with the private personal-use
   license (Apache-2.0, MIT, BSD); GPL/AGPL code stays ideas-only.
   The Magenta classic-model copy turn is STOPPED on an
   execution-risk flag (8 Dec ~18:52 CST) awaiting Glenn's call —
   do not resume it from this file.
2. **JUCE 9.0.5 is AGPL-3.0-only OR commercial dual; Tracktion is
   GPL-3.0-or-later OR commercial dual.** Never cite "GPLv3" for
   JUCE — the OSS Licensing book v1.1 overcorrected this and v1.2
   still carries the error (C1/C3). The AGPL §13 network-use
   question for the loopback-only IPC surfaces (`127.0.0.1:9450`,
   Ollama `127.0.0.1:11450`) stands as an open qualified-review
   question.
3. **No direct pushes to `main`.** Work lands as PRs from branches.
   No merging a diverged branch without a rebase + green CI.
   No force-push to `main`, ever.
4. **No workflow-file edits from this VM** (token lacks `workflow`
   scope — tree creation 404s on `.github/workflows/*`, verified
   30 Nov 2026). Workflow changes are drafted here; Glenn applies
   them via browser or a workflow-scope token.
5. **Worktree rule** (`docs/SHARED_BRIEF.md` M-B7): audit and build
   work happens in a dedicated worktree cut fresh from `main`, one
   per track/PR, never in the main clone and never in another
   track's worktree. Removed with `git worktree remove`, never
   `rm -rf`.
6. **Read-only auditors:** an audit track reads the repo and live
   GitHub state and writes findings to a report outside the repo.
   It creates no branches, no commits, no PRs, no merges. The
   auditor never builds what it audits.
7. **One build track at a time** for PR builds; builds land one at
   a time, in queue order. Handbook PRs collide on
   `docs/handbooks/README.md` — only the first merges cleanly; the
   rest need rebase + cumulative README handling.
8. **Full code only.** No TODO stubs, no placeholder
   implementations. A claim is only as strong as the check named
   for it: CI green on the PR head + MERGEABLE/CLEAN is the merge
   signal; a local suite run is not a substitute for CI, and
   ASAN-green is never proof an audio-thread allocation issue
   (A-M2) is fixed — only the detection test proves that.
9. **Git: explicit paths only** — never `git add .` / `-A`.
   Never chain a branch delete after a merge (4 Dec 2026
   precedent: a chained delete after a failed draft-PR merge
   removed PR #23's head branch and auto-closed the PR).
10. **Execution-risk flag is a hard stop.** If any exec trips it,
    stop that action cleanly — no retry, no route-around, no doing
    the same work through another tool — and report exactly what
    tripped + the resume point.

## Do-Not boundaries

- No agent approves its own PR, merges outside the standing rule,
  or sends a message on Glenn's behalf.
- No decision-grade choice settled inside a PR body. Present the
  choice, wait for Glenn's nod. (Open decisions live in
  `intent.md` and `docs/state/` — never decide them here.)
- No decompiled or proprietary code in the repo, ever. Decompiled
  output lives in clean rooms outside the repo; only behavioral
  specs cross into reports and specs. (No decompiler exists on
  this VM; no clean room is populated for TCS.)
- No re-proposing the storage-root GGUF path. No re-litigating
  sound areas without new evidence (the #44 round-5 epoch
  diagnosis, the #45/#47 guard-shape fixes, the A-M1 sampler
  suspend-protocol settlement).
- Do not build the WO-040+ candidates (808 sequencer incl. B-M2
  sub-block splitting, LAN Web Companion, Android/Oboe shell) or
  pluginval — spec only, in the spec pack.
- Do not touch `mcp/ai_audio_worker.py`, `mcp/daw_mcp_server.py`,
  `mcp/test_mcp_server.py` outside an owned batch — parallel UVR5
  work owns those files.
- Synthetic data only in tests and fixtures. Real media never
  committed without the operator's say-so.
