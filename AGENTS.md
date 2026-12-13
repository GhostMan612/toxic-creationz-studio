# AGENTS.md — Toxic Creationz Studio

> Read order before touching code: `soul.md` → `intent.md` →
> `memory.md` → `brain.md` (repo-root cognitive files, 4-file
> protocol). Precedence when anything disagrees: Glenn's latest
> word → the standing merge rule (Glenn, 7 Dec 2026 ~17:17 CST:
> CI green on the PR head AND MERGEABLE/CLEAN, drafts ready first,
> squash-merge, prune only after confirming) → `docs/SHARED_BRIEF.md`
> → `docs/REPO_STATE.md` (fresh snapshot in `docs/state/`, merged
> by PR #53, 8 Dec 2026)
> → `docs/LOOP_RULES.md` (Rules 9–12) → these four root files →
> the handbooks. See `soul.md` for the full ladder. TCS has no
> `RULES.md` — do not invent one or import another repo's.

## What this is

Windows desktop AI DAW. C++ core (JUCE 9.0.5 AGPL-3.0-only pin
`d60b7a7` + Tracktion Engine GPL-3.0-or-later pin `c629312`,
`src/`) + Python FastMCP bridge (89 tools, `mcp/`) + local
Ollama brain (`127.0.0.1:11450`). WO-001–WO-043 merged
(latest release tag `v2.7.0`), plus the RECON-GOD campaign.
**TCS is licensed for private, personal use** (`LICENSE` at the
repo root; Glenn, 8 Dec 2026). The upstream JUCE and Tracktion
commercial-vs-open elections remain open and no commercial
licence is recorded in the repo. No code from another project is
copied in without an explicit decision.

## Working rules (the short form; the files above are authoritative)

- **Worktree rule:** audit/build work in a dedicated worktree cut
  fresh from `main`, one per track/PR, never in the main clone.
  Exit with `git worktree remove`, never `rm -rf`.
- **Auditors are read-only:** findings go to a report outside the
  repo; no branches, commits, PRs, or merges. Never build what
  you audit.
- **One build track at a time.** Handbook PRs collide on
  `docs/handbooks/README.md` — only the first merges cleanly;
  rebase the rest.
- **No direct pushes to `main`.** PRs from branches; rebase +
  green CI before merging. Never chain a branch delete after a
  merge — confirm the merge first, prune as a separate step.
- **No workflow-file edits from this VM** (token lacks `workflow`
  scope). Draft them; Glenn applies them.
- **No decision-grade choice settled in a PR body.** Present the
  choice, wait for Glenn.
- **Full code only** — no TODO stubs. A claim is only as strong as
  the check named for it. **Execution-risk flag is a hard stop:**
  stop cleanly, no retry, report what tripped + the resume point.
- **Do not build** the 808 sequencer (incl. B-M2 sub-block),
  LAN Web Companion, or Android/Oboe shell — spec only.
- **Do not touch** `mcp/ai_audio_worker.py`,
  `mcp/daw_mcp_server.py`, `mcp/test_mcp_server.py` outside an
  owned batch (parallel UVR5 work owns those files).
- New `.cpp` file? Add it to `TCS_OWN_CXX_SOURCES` in
  `CMakeLists.txt` alphabetically — a sync test enforces it.

## Key commands

```powershell
# Python suite (runs on this VM) — expect 162 passed
python -m pytest mcp/test_mcp_server.py -q
# Leak gate (staged scope only)
python tools/leak_scan.py
# C++ build + smoke are CI-only (no toolchain on this VM):
# Windows build-and-smoke-test, Linux linux-release, macOS macos-release
```

## Where the live state is

- `docs/state/README.md` — live-state index (merged by PR #53,
  8 Dec 2026). `docs/REPO_STATE.md` on main is stale (6 Dec, `f60e30e`).
- Reconciliation log (VM-side, live):
  `~/workspace/toxic-creationz-reconciliation-2026-12-06.md`.
- `docs/SHARED_BRIEF.md` — the governing brief.
  `docs/LOOP_RULES.md` — Rules 9–12 + merge-shape/revert table.
