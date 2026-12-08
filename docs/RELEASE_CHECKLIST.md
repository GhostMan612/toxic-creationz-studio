# Release Checklist (C-10)

Version-agnostic. Fill in `<version>` for the release being cut; do not copy
a previous release's numbers into this file — the checklist is the process,
the release notes are the record.

## Before tagging

- [ ] `main` head is the intended release commit; record its full SHA below.
- [ ] Python suite green on the release head:
      `python3 -B -m unittest discover -s mcp -p "test_*.py"` — 114 tests OK.
- [ ] PR-head CI green on the last merged PR (Windows Build + Cross-Platform
      runs, linked in the PR body — main CI is informational only).
- [ ] `docs/SHARED_BRIEF.md` base line names the release head (see
      `docs/LOOP_RULES.md` — the brief goes stale silently otherwise).
- [ ] No open `BLOCKER`-severity audit finding is unaddressed for this release.
      (Non-blockers ride the next wave; blockers hold the tag.)

## Tagging

- [ ] Tag is SemVer (`v<major>.<minor>.<patch>`, e.g. `v2.4.0`) and points at
      the release head. Verify with `git rev-list -n 1 <tag>`.
- [ ] Tag is pushed (`git push origin <tag>`). Tags are never moved or
      deleted after a release is published — a bad tag is superseded by a new
      patch tag, not rewritten.

## Packaging & smoke (device-side — see below)

- [ ] Release zip built from the tag (not from a branch tip):
      `.\scripts\package-windows.ps1 -BuildConfig Release -OutputDir dist`
- [ ] `scripts/test-release-smoke.ps1 -ZipPath dist\ToxicCreationzStudio-win64.zip`
      passes: unzip → run packaged exe `--smoke-test` → final PASS line
      asserted. **This step runs on Glenn's Windows machine against the real
      release zip — it cannot run on this VM (no Windows toolchain, no exe).**
- [ ] Zip validation passes (the D9 gate inside `package-windows.ps1`): exactly
      the 13 expected files (12 + `VERSION.txt`), every packaged file's SHA-256
      matches its source.
- [ ] `SHA256SUMS.txt` emitted alongside the zip by `package-windows.ps1`
      (W-04) and published with the release (release.yml does the publishing
      when it lands).

## Publishing

- [ ] Release created as a **draft first**, artifacts + checksums verified,
      then flipped public. Never publish directly — the draft window is the
      verification window.
- [ ] Release notes record: head SHA, Python suite count, smoke result
      (`scripts/test-release-smoke.ps1` output, linked), and the zip SHA-256.
- [ ] No `.pdb` archive exists yet for the shipped exe (storage decision
      pending — see the Git/CI-CD audit B-m4). Until that decision lands, note
      its absence in the release notes rather than silently shipping without one.

## After publishing

- [ ] Download the published zip back and re-run
      `scripts/test-release-smoke.ps1` against the downloaded copy.
- [ ] Append the result to `docs/device-results.md` (one row per release).
- [ ] Record the release in `docs/SHARED_BRIEF.md` (version, tag, head SHA).

---

**Release record (fill in per release):**

- Version: `<version>`
- Tag: `<tag>`
- Head SHA: `<full SHA>`
- Python suite: `___/114 OK`
- Release smoke: `scripts/test-release-smoke.ps1` — PASS / FAIL (link to `docs/device-results.md` row)
- Zip SHA-256: `<hash>`
