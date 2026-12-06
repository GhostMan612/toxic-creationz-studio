# Contributing to Toxic Creationz Studio

Solo-author repo: @GhostMan612 is the only human author and the only merge
authority. Agents working here follow the loop rules in
[docs/LOOP_RULES.md](docs/LOOP_RULES.md) — read them before opening or
merging a PR. This file is the short version; the loop rules win on any
conflict.

## How work lands

- One feature branch per PR, cut fresh from `main`.
- Build as a **draft** PR; verify CI green on the PR head; then `gh pr ready`.
  Draft PRs cannot be merged via the API.
- Main CI is informational only — the gate is PR-head CI, never main.
- Never chain a branch delete after a merge. Confirm the merge commit landed
  on main first, then delete the branch as a separate step.
- Merge shape is true merge commits (see `docs/LOOP_RULES.md` for the
  merge-shape table and the revert rule). Check the shape before reverting:
  `git rev-list --parents -n 1 <sha>`.

## Verification expected on every PR

Fill in the PR template's Verification section with links, not assertions:

- PR-head CI green (Windows Build + Cross-Platform runs, linked).
- Head SHA.
- Python suite: `python3 -B -m unittest discover -s mcp -p "test_*.py"` — 114 tests OK.
- `gh pr view --json mergeable,mergeStateStatus` → MERGEABLE / CLEAN (or state).
- Diff reviewed independently (files changed).

"CI green" without a link does not count.

## What not to do from this VM

- Do not push edits to `.github/workflows/*` — this VM's token cannot touch
  them (tree creation 404s). Draft workflow changes; Glenn applies them via
  browser or a workflow-scope token.
- Do not run a 16-minute C++ build on this VM for bisect — it has no
  JUCE/Tracktion toolchain. Use `tools/bisect-python.sh` for `mcp/`
  regressions; see `docs/LOOP_RULES.md` for the C++ bisect shape.

## Secrets

Never commit secrets. Activate the pre-commit leak gate once per clone:

```powershell
git config core.hooksPath .githooks
```

It runs `tools/leak_scan.py --staged` on every commit. If a secret ever does
land, follow `docs/SECRET_PURGE_RUNBOOK.md` — rotate first, purge second.

## Docs

- Pipeline status and work-order records: `docs/SHARED_BRIEF.md`.
- Loop rules, merge shape, PR lifecycle, bisect: `docs/LOOP_RULES.md`.
- Release process: `docs/RELEASE_CHECKLIST.md`.
