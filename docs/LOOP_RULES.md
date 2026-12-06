# Loop Rules (Glenn's Rules 9–12) — read before opening or merging a PR

These four rules sit alongside the handbook's Top 8 Golden Rules (Pack 10 §10.4).
Where they conflict with the handbook, these rules win.

## Rule 9 — Token scope

This VM's GitHub API token cannot touch `.github/workflows/*` (verified 30 Nov 2026:
tree creation 404s on workflow entries while identical calls succeed for other paths).
Workflow edits are drafted from here; Glenn applies them via browser or a
workflow-scope token. Never propose pushing a workflow edit from this VM.

## Rule 10 — Draft PRs

Draft PRs must be marked ready for review before they can be merged via the API.
Build as draft, verify CI green on the head, then `gh pr ready`.

## Rule 11 — Never chain a branch delete after a merge

Confirm the merge commit landed on main first (`gh pr view --json state,mergedAt,mergeCommit`),
then delete the branch as a separate step (`gh pr branch --delete` or
`git push origin --delete <branch>`). Never `gh pr ready && gh pr merge --squash --delete-branch`
(Pack 8 §8.1's one-liner violates this rule). Precedent: 4 Dec 2026, a chained delete
after a failed draft-PR merge removed PR #23's head branch and auto-closed the PR.

## Rule 12 — Minutes cap

GitHub Actions free tier: 2,000 minutes/month (reset Dec 1). The cap governs matrix size,
`fail-fast`, and every new workflow leg. One OS per workflow unless the OS genuinely
matters; docs-only pushes should skip builds (`paths:` filters); stale runs get
cancelled (`concurrency: cancel-in-progress`).

> **Scope note (Glenn's call):** Rule 12's exact text scope — in particular whether
> the "one OS per workflow" and `paths:`-filter clauses bind future workflow
> designs or are guidance only — is Glenn's decision. This file records the rule
> as drafted by the Git/CI-CD audit (5 Dec 2026); amend it only on his word.

---

## Merge shape & revert (C-01)

TCS main does **not** merge as squash commits. Verified on main `f60e30e`
(6 Dec 2026): **42 true 2-parent merge commits and exactly 1 squash merge**
in the entire history. The handbook's "all wave merges were squash-merges"
claim is false for this repo.

| PR | Merge commit | Shape | Revert with |
| --- | --- | --- | --- |
| #19 | `41694fe` | true merge | `git revert -m 1 41694fe` |
| #20 | `315ce15` | true merge | `git revert -m 1 315ce15` |
| #21 | `f5a8af8` | true merge | `git revert -m 1 f5a8af8` |
| #22 | `a407e7b` | true merge | `git revert -m 1 a407e7b` |
| #24 | `6601dd8` | true merge | `git revert -m 1 6601dd8` |
| #25 | `a5c69b5` | true merge | `git revert -m 1 a5c69b5` |
| #26 | `14309a8` | true merge | `git revert -m 1 14309a8` |
| #27 | `c14e19b` | true merge | `git revert -m 1 c14e19b` |
| #28 | `3b6f84c` | true merge | `git revert -m 1 3b6f84c` |
| #29 | `3159448` | true merge | `git revert -m 1 3159448` |
| #33 | `7cfccc1` | **SQUASH** (only one in repo history) | `git revert 7cfccc1` (no `-m 1`) |
| #34 | `3ceeff4` | true merge | `git revert -m 1 3ceeff4` |
| #40 | `f60e30e` | true merge | `git revert -m 1 f60e30e` |

PRs #1–#18 are likewise all `Merge pull request #N` 2-parent commits.

**Check the shape before reverting:** `git rev-list --parents -n 1 <sha>` —
2 parents means `git revert -m 1 <sha>`, 1 parent means `git revert <sha>`.
A wrong revert fails loudly, not silently (`git revert <merge-sha>` without
`-m 1` is refused; `git revert -m 1 <squash-sha>` is likewise refused) — but
during an incident ("main is broken, revert PR #N") the operator burns time
discovering the shape instead of reverting. This table, not an assumption,
is the source of truth.

**Follow-on decision for Glenn (not decided here):** adopt **one** shape going
forward — Pack 8 §8.2 recommends squash-merge as the default (1 PR = 1 SHA,
trivial revert/bisect). TCS currently merges as true merge commits from the
web UI/API default. Switching to squash is a one-line loop-rule change, not a
code change; record the decision here when it lands.

---

## Draft-PR lifecycle (C-08)

The book's `gh pr ready && gh pr merge --squash --delete-branch` is
**forbidden** here (Rule 11) and appears nowhere in this repo's plans.
The correct lifecycle:

```bash
# 1. Draft first (one feature branch per PR, cut fresh from main)
git switch -c fix/<scope> origin/main
gh pr create --draft --base main --title "fix: ..." --body-file pr.md
# 2. CI green on the HEAD (never on main — main CI is informational only)
gh pr checks --watch
gh run view <id> --log-failed        # only if red
# 3. Pre-ready hygiene (Pack 4 §4.1)
gh pr diff --name-only               # zero stray files
git log origin/main..HEAD            # only intended commits
git diff --name-only origin/main...HEAD   # no bleed from adjacent branches
# 4. Mark ready, then merge — mergeability is checked, not assumed
gh pr ready
gh pr view --json mergeable,mergeStateStatus   # want MERGEABLE / CLEAN
gh pr merge --squash                 # or --merge per the recorded shape decision (C-01);
                                     # NOTE: current TCS practice is true merge commits, NOT squash.
                                     # Do not pass --delete-branch here, ever.
# 5. Verify the merge commit on main FIRST
gh pr view --json state,mergedAt,mergeCommit
git fetch origin && git log -1 --format='%H %s' origin/main   # merge commit visible on main
# 6. Delete the branch as a SEPARATE step, only after step 5 confirms
gh pr branch --delete
#    (or: git push origin --delete <branch>; then git branch -d <branch> locally)
```

---

## Bisect (C-03)

Two tools, not one — a Python-only `bisect run` **cannot find C++ regressions**.
`c14e19b` is the proof: the Python suite passes on that tree (the bug is a C++
rename mismatch in `MainComponent.cpp:1721–1722`), so a Python bisect would
sail straight past it. Use the Python wrapper for `mcp/` regressions and a
full-build bisect for C++ regressions.

```bash
# Python-only bisect (fast, works today from any clean worktree):
git bisect start
git bisect bad f60e30e              # current main head; both workflows green
git bisect good 41694fe            # v2.3.0, both workflows green
git bisect run bash tools/bisect-python.sh
git bisect reset                   # always return to original HEAD
# C++ bisect: no local fast check exists. The honest C++ bisect is: for each step,
# push the step's SHA as a scratch branch and read CI, or run the full CMake build
# locally where the toolchain exists (~12–16 min/step, ~4 steps for the wave era).
# Do NOT `git bisect run` a 16-minute build on this VM — it has no JUCE/Tracktion toolchain.
```

Wrapper contract (`tools/bisect-python.sh`): exit 0 pass / 1 fail / 125 skip
(unbuildable — `py_compile` of `mcp/*.py` failed).

**Known-skip list (verified live):**

- `c14e19b` (#27 merge) — **BROKEN, skip** (both workflows `completed/failure`
  at the time; the #26/#27 semantic-merge break, fixed by #34).
- `3b6f84c` (#28 merge) — was **CONCLUSION UNKNOWN** at audit time (both main
  workflows `in_progress`); its runs have since concluded **success** on both
  workflows (verified 6 Dec 2026), so it may now be used as a `good` endpoint.
  Do not cite a head as `good` until its runs conclude success — check with
  `gh run list --branch main`.

Open item for Glenn: whether a fast C++ smoke target (single-TU compile of the
changed file, or a `tcs_core`-only build) is worth creating — a build-system
decision, not a bisect-script decision.
