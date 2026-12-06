## Summary
<!-- What this PR changes and why. Link the audit finding (e.g. A-m3) or work order. -->

## Verification
<!-- Fill in before marking ready. Paste the links; "CI green" without a link does not count. -->
- [ ] PR-head CI green: Windows Build run <link>, Cross-Platform run <link>
- [ ] Head SHA: `<!-- full SHA -->`
- [ ] Python suite: `python3 -B -m unittest discover -s mcp -p "test_*.py"` — ___/114 OK
- [ ] `gh pr view --json mergeable,mergeStateStatus` → MERGEABLE / CLEAN (or state)
- [ ] Diff reviewed independently (files changed: ___)

## Revert note
<!-- Merge shape: this PR will be merged as a true merge commit — revert with `git revert -m 1 <merge-sha>`.
     (Squash merges revert with plain `git revert <sha>`. Check the shape first:
     `git rev-list --parents -n 1 <sha>` — 2 parents means `-m 1`, 1 parent means plain.
     See docs/LOOP_RULES.md for the merge-shape table.) -->

## Risk / rollback
<!-- What breaks if this is wrong, and how it is undone. -->
