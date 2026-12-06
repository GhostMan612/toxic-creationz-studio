# Secret Purge Runbook (A-m3 / P-A4)

**This is a readiness document, not a live purge.** No secret has been found in
this repo's history (full-history scan, Git/CI-CD audit 5 Dec 2026: 776 text
blobs, 9 patterns, 0 hits). Read this *before* the emergency, not during it —
in particular, install `git-filter-repo` now (step 2), so the tool is present
when it is needed.

## Blast radius (verified 6 Dec 2026)

A `--force --all` rewrite invalidates every open PR head branch and rewrites
every tag:

- **12 open PRs** (all drafts, all handbook docs): #23, #30–32, #35–39, #41–43.
  (9 at audit time on `3b6f84c`; #39, #41–#43 opened since. Re-check with
  `gh pr list --state open` before any rewrite — the count moves.)
- **14 tags** (`v1.0.0`–`v2.3.0`) rewritten.
- Every local clone and worktree must re-clone or rebase; there is no way to
  rewrite history without invalidating them.

## Procedure (six steps)

### 1. Rotate / revoke the credential FIRST

Assume it was scraped within seconds — this repo is public. Revoke the key,
token, or password at its provider **before** touching git history. Purging
first and rotating second leaves a live credential in the wild while you work.

### 2. Install git-filter-repo (do this now, not during the emergency)

```bash
pip install git-filter-repo
git filter-repo version
```

`git-filter-repo`, `gitleaks`, `pre-commit`, `lefthook`, and `git-lfs` are all
absent from this VM as of the audit — the install step is part of readiness,
not a repo change. Do not use `git filter-branch`: it is slow, error-prone,
and no longer recommended upstream.

### 3. Rewrite on a fresh mirror clone

```bash
git clone --mirror https://github.com/GhostMan612/toxic-creationz-studio.git purge-mirror.git
cd purge-mirror.git
# Remove a leaked file everywhere in history:
git filter-repo --invert-paths --path <leaked-path>
# ...or replace a leaked string everywhere in history:
git filter-repo --replace-text <(printf '<leaked-string>==>***REMOVED***\n')
```

Work on the mirror, never on a working clone: `filter-repo` refuses to run
in a non-bare repo without `--force` for exactly this reason.

### 4. Verify locally, before pushing anything

```bash
git log --all --stat | grep -i '<leaked-path>'   # must be empty
git log --all -S '<leaked-string>'               # must be empty
python3 tools/leak_scan.py --worktree --untracked   # from a fresh clone of the rewritten mirror
```

Confirm the path/string is gone from **every ref including tags**
(`git tag` still lists all 14 tags — rewritten, not deleted). If anything
remains, repeat step 3; do not push a half-purged history.

### 5. Force-push everything

```bash
git push --force --all && git push --force --tags
```

This is the one deliberate exception to the loop's never-force-push posture:
a purge that is not force-pushed is not a purge. Coordinate the moment with
Glenn — every open PR branch is invalidated by this push (see blast radius).

### 6. Notify all PR authors to re-clone / rebase

Every author of the 12 open PRs must re-clone (or `git fetch origin` +
rebase their branch onto the rewritten main). A PR branch based on the old
history will not merge cleanly and must not be force-pushed back over the
purged main. Confirm each PR's head is re-based before it is marked ready.

## After the purge

- Re-run the full-history scan (the audit's `scan_history.py` shape: 9 patterns
  over all blobs) and record the 0-hit result.
- Re-enable the leak gate everywhere: the pre-commit hook
  (`git config core.hooksPath .githooks`), the CI leak-scan step, and Secret
  Scanning + Push Protection in Settings — so the next mistake is caught
  before it needs another purge.
- If the leak came from a gap in the gate (a pattern that did not fire, a path
  that was not forbidden), fix the gate in the same week: add the pattern to
  `tools/leak_scan.py` and the path to `.gitignore`.
