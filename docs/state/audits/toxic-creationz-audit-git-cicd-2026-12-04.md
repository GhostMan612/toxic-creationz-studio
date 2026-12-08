# Toxic Creationz Studio — Adversarial Deep Audit (Git / CI-CD lens) — 2026-12-05

**Repo:** GhostMan612/toxic-creationz-studio · **Target:** main `3b6f84c` (merge of PR #28)
**Lens:** Git & GitHub Actions CI/CD Master Handbook, 10-pack (notes `~/workspace/research_notes/git-cicd-master-handbook-notes.md`, 1,320 lines; source PDF 20 pp, no date/version/metadata)
**Method:** coordinator + 3 parallel read-only tracks (A: Pack 9 .gitattributes/hooks/secrets; B: Packs 2/3/5/6/7 workflows/pinning/release/portability; C: Packs 1/4/8/10 history/hygiene/rulesets/PR lifecycle). Read-only throughout — no branches, commits, PRs, or merges. Worktree `~/workspace/toxic-audit-git-cicd` (detached `3b6f84c`, clean). Track files under `~/workspace/toxic-verify/audit-git-cicd/` (`track-A-gitattributes-hooks-secrets.md`, `track-B-workflows-pinning-release.md`, `track-C-history-hygiene-rules.md`; Track A history-scan script `scan_history.py` kept alongside).
**Python suite run live by the coordinator on the worktree: 113 tests, OK** (13.4 s; Track C timed 22.7 s on its run — same suite, same result).

## Verdict: NOT RECONCILED — no green light

**Counts: 3 MAJOR, 15 MINOR = 18 distinct findings, plus 1 DECISION, plus 5 DELTAs.**
Per track: A 1/4, B 2/6, C 0/5. One of the 15 MINORs (B-m6) overlaps an existing spec (D11/S-3) — see DELTA-G-01; the fully-new count is 14 MINORs. The 3 MAJORs are all handbook headline gaps, all machine-confirmed (zizmor / `gh api`), none a live exploit, none a broken locked invariant — the repo is not on fire, it has no smoke alarm at any layer.

| # | Finding | Severity | Track |
|---|---------|----------|-------|
| 1 | **A-M1** — Zero secret-leak defense at any layer on a public repo (Secret Scanning + Push Protection + non-provider patterns + validity checks all `disabled`; no hook; no CI scan; `.gitignore` gap) | MAJOR | A |
| 2 | **B-M1** — All 5 `uses:` tag-pinned; no SHA pins, no Dependabot | MAJOR | B |
| 3 | **B-M2** — No `permissions:` block: default write `GITHUB_TOKEN` on all 3 jobs | MAJOR | B |
| 4 | **B-m2** — No `paths:` filters: docs-only pushes trigger full builds (~124 min in the last 20 runs) | MINOR | B |
| 5 | **B-m1** — No `concurrency: cancel-in-progress` in either workflow | MINOR | B |
| 6 | **B-m6** — `pull_request: branches: [main]` on both workflows: non-main-base PRs get no CI | MINOR | B |
| 7 | **B-m4** — No `release.yml`: no provenance, no SHA256SUMS.txt, no draft-first, no `--verify-tag`, no pre-publish smoke gate, no private symbols | MINOR | B |
| 8 | **B-m3** — Smoke-logs upload has no `retention-days` → 90-day default | MINOR | B |
| 9 | **B-m5** — `package-windows.ps1` has no platform guard; backslash literals assume Windows | MINOR | B |
| 10 | **A-m1** — No `.gitattributes` anywhere (NEW — no prior audit filed it) | MINOR | A |
| 11 | **A-m2** — `.gitignore` gaps: `.env`, key material, secrets filenames, venv, model/DB artifacts | MINOR | A |
| 12 | **A-m3** — No filter-repo readiness: tool absent, no documented procedure | MINOR | A |
| 13 | **A-m4** — 9 handbook PDFs (~15.2 MB) tracked as blobs; 8 of 9 only on unmerged docs PRs | MINOR | A |
| 14 | **C-01** — Mixed merge shapes (40 true merges + 1 squash #33); revert procedure unrecorded; "all squash" claim false | MINOR | C |
| 15 | **C-02** — PR #33 merged while the API still reports `draft: true` | MINOR | C |
| 16 | **C-03** — Bisect: Python ready (113 tests / ~13–23 s), C++ slow (~12–16 min/step), no wrapper, known-skip `c14e19b` | MINOR | C |
| 17 | **C-04** — 7 stale worktrees + 8 stale local branches inventoried; zero bleed in live branches | MINOR | C |
| 18 | **C-05** — No CODEOWNERS, no PR template, no CONTRIBUTING.md; bodies lack verification section + CI links | MINOR | C |

**Decisions for Glenn (§8, 11 items):** D1 SHA pinning + Dependabot; D2 release.yml adoption (which repo first); D3 rulesets scope; D5 .gitattributes order (TCS first); D6 composite vs reusable workflows; signing route (Windows D1 / Gradle D6); `.pdb` private-symbols storage; B-m2 filter precision; C-01 one merge shape going forward; R12 scope; `.ps1` line endings. Plus C-06 (Rules 9–12 into the repo) as a decision/plan.

**PR plans (§7, 12 draft plans):** P-A1 leak gate (committable + Glenn CI piece), P-A2 .gitattributes + .gitignore (committable), P-A3 Secret Scanning settings (Glenn-applies), P-A4 filter-repo runbook (docs-only, committable), B-P1 combined workflow hardening (DRAFT-FOR-GLENN), B-P2 package-script guard (committable), B-P3 release.yml (DRAFT-FOR-GLENN), C-01 merge-shape table + revert runbook (docs, committable), C-03 bisect wrapper + docs (committable), C-05 CODEOWNERS + PR template (presumed committable — verify token first), C-06 LOOP_RULES.md (docs, committable), C-04 worktree/branch cleanup runbook (local commands, no PR).

## 1. DELTA verdicts — what this lens changes about prior findings and notes

### DELTA-G-01 — B-m6 overlaps morning D11 / spec S-3 (pull_request half) — NOT new
Morning D11 ("CI triggers only on `main`; PRs targeting any other branch get no CI") already covers the trigger restriction, and spec S-3 already holds the exact `on:` block fix (push `[main, dev/**]`, unfiltered `pull_request:`). Track B's B-m6 is the `pull_request: branches: [main]` half of that same gap (`windows-build.yml:7–8`, `cross-platform-build.yml:8–9`). It is filed here with its own evidence because Track B verified it fresh on `3b6f84c`, but it must not be double-counted: the fix is S-3's fix, and B-P1 absorbs it into the combined hardening PR rather than creating a second change. Fully-new MINOR count is therefore 14, not 15.

### DELTA-G-02 — The "all wave merges were squash-merges" claim is FALSE for TCS (C-01)
The handbook notes (§1.4) assert squash-merge is the loop's merge mode and "all wave merges were squash-merges". Verified false on `3b6f84c`: `git log --merges origin/main` lists **40 true 2-parent merge commits**, and the only squash in the entire history is PR #33 (`7cfccc1`, single parent `c14e19b`). Every reconciliation-era merge (#19–#28, #34) is a true merge commit and reverts with `git revert -m 1 <sha>`; #33 reverts with plain `git revert <sha>`. Nothing records this anywhere (`grep -ri 'squash|merge commit|revert' docs/SHARED_BRIEF.md` → zero hits). The LexiForge G4-1 pattern (true merges needing `-m 1`) is the *norm* here, not the exception. A wrong revert fails loudly, not silently — hence MINOR — but during an incident ("main is broken, revert PR #N") the operator burns time discovering the shape instead of reverting. The coordinator spot-verified the parent counts (7cfccc1: 1 parent; 3b6f84c: 2 parents).

### DELTA-G-03 — The Python suite is unittest, not pytest (C-03)
The task brief's "~13 s pytest" figure does not match this repo. The suite is `python3 -B -m unittest discover -s mcp -p "test_*.py"` (both workflows, `cross-platform-build.yml:26,52`, `windows-build.yml:48`); pytest is not installed on this VM. 113 tests, OK — coordinator timed 13.4 s, Track C timed 22.7 s (wall 25.3 s incl. interpreter start). No finding turns on this; the bisect wrapper and every verification command in this report use the unittest form.

### DELTA-G-04 — `tcs_core_isolation` is at `CMakeLists.txt:184`, not `:121` (Track B)
The task brief's line number was wrong. Line 121 is inside a comment block about audit D1; the target is defined at `CMakeLists.txt:184` (`add_library(tcs_core_isolation STATIC src/CoreIsolationCheck.cpp)`). The ASAN option IS at `:14` as briefed (`option(TCS_ENABLE_ASAN ... OFF)`). All line references in this report use the verified numbers.

### DELTA-G-05 — `Start_*.bat` is hub ground, not TCS (Track A)
The handbook's Pack 9 fit claim ("TCS is the highest-value adoption — Windows/WSL, `.ps1`, `Start_*.bat`") is half wrong: zero `.bat`/`.cmd` files exist at HEAD and zero in all 153 commits of history. The `.ps1` half is real (3 scripts). The `*.bat text eol=crlf` line in the draft `.gitattributes` (§3) is defensive only, not evidence-driven. Likewise `*.gguf binary` is not applicable to TCS (no model files here, ever) — harmless future-proofing, not a live need.

## 2. Track A — .gitattributes, Hooks & Secret Purge (Pack 9)

**Verdict: 1 MAJOR, 4 MINOR.** No live secret leak found; no live CRLF breakage found. The exposure is structural: the repo is public, it has zero leak defenses at any layer, and it has no `.gitattributes` at all — so the next mistake, not the last one, is what this track is about. History-scan script kept at `~/workspace/toxic-verify/audit-git-cicd/scan_history.py`.

### A-M1 (MAJOR, VERIFIED) — Zero secret-leak defense at any layer on a public repo
- Evidence: (a) Secret Scanning + Push Protection + non-provider patterns + validity checks all `disabled` (verified live via `gh api repos/GhostMan612/toxic-creationz-studio`; the coordinator re-verified: all five `disabled`, repo `public`); `GET …/secret-scanning/alerts` → 404 "Secret scanning is disabled"; code scanning: no analysis found. (b) No hook of any kind in-repo or in `.git/hooks/` (only the 13 default `*.sample` files); no `.githooks/`, no pre-commit config, no lefthook. (c) No leak-scan step in either workflow (`grep -rniE 'gitleaks|leak_scan|leak-scan|secret.*scan|push.?protection'` → zero hits). (d) `.gitignore` does not cover `.env` / key material / `ai_brain_secrets.json` (A-m2 — the last layer is also open). Mitigating: the full-history scan is clean (§2, observation) and the live secret surface is env-var names only (`mcp/ai_audio_worker.py:109,148`, `mcp/llm_router.py:19-21`).
- Why MAJOR: the repo is public; a single mistaken `git add .` + push publishes a credential instantly, and nothing server-side, CI-side, or client-side would stop or flag it. This is the handbook's Rule #1 ("never commit secrets") with no enforcement behind it.
- **Draft PR plan P-A1 (leak gate) + Glenn action P-A3 (server-side):** P-A1 scope: port `tools/leak_scan.py` from IndiOSINT with TCS adaptations (drop FamilySearch/name rules; repoint third-party skip to `third_party/`; scope the absolute-path rule to user-profile paths and allowlist `C:\Toxic Creationz Studio` — otherwise it false-positives on `scripts/watch-remote.ps1:4` and `docs/PLUGIN_LINKS.md:4`; add forbidden paths `ai_brain_secrets.json`, `ai_brain_config.json`, `*.keystore`, `*.pem`, `*.key`, `*.p12`, `.env*`); add `.githooks/pre-commit` (`python3 tools/leak_scan.py --staged || exit 1`); document the one-time `git config core.hooksPath .githooks` activation in `README.md`. Files: `tools/leak_scan.py` (new), `.githooks/pre-commit` (new), `README.md` (activation note). **Committable-from-here** (no workflow file). The CI step (`leak-scan` job in `windows-build.yml`, `python tools/leak_scan.py --base ${{ github.event.pull_request.base.sha }}`) is a separate **DRAFT-FOR-GLENN** piece (token-blocked). P-A3 scope: enable Secret Scanning + Push Protection (+ non-provider patterns) in Repo Settings → Code security. No code. **Glenn-applies** (Settings UI; the API route would need `admin:repo_hook` scope this token lacks). Acceptance: `python3 tools/leak_scan.py --staged` exits 0 on a clean tree and 1 on a staged file containing a synthetic key shape; `gh api …` shows `secret_scanning.status: enabled` and `secret_scanning_push_protection.status: enabled`. Verification: `python3 tools/leak_scan.py --staged --untracked; echo $?` · `git config core.hooksPath` · `gh api repos/GhostMan612/toxic-creationz-studio --jq '.security_and_analysis'`. Caveat (Track A): `core.hookspath=/dev/null` is set on the command line in this environment (harness-injected, not repo config) — a hook installed in-repo would not execute here; test it on Glenn's machine or an environment without that override.

### A-m1 (MINOR, VERIFIED) — No `.gitattributes` (NEW — no prior audit filed this)
- Evidence: absent at repo root and at any depth; every `git check-attr` returns `unspecified`; no `core.autocrlf`/`core.eol`/`core.attributesFile` at system, global, or local level. Consequence: line-ending behaviour on a fresh checkout is whatever the check-out machine's git defaults to — Git for Windows defaults to `core.autocrlf=true`, so a Windows dev cloning today gets CRLF working-tree copies of every text file, while this Linux worktree has pure LF.
- **Draft PR plan P-A2 (.gitattributes + .gitignore hardening, combined with A-m2):** add the `.gitattributes` below verbatim (including the maintenance-rule comment); extend `.gitignore` per A-m2. Files: `.gitattributes` (new), `.gitignore` (edit). **Committable-from-here.** One deliberate deviation from the handbook template, flagged explicitly: the handbook prescribes `*.ps1 text eol=crlf`; this repo's 3 `.ps1` files are uniformly LF today and pwsh accepts LF, so the draft locks `*.ps1 text eol=lf` — `crlf` would rewrite all 3 files on the next renormalize for zero functional gain. If Glenn prefers CRLF `.ps1` for native-Windows-editor consistency, that is a one-line change plus a 3-file renormalize — a Glenn decision, not an audit assumption. Acceptance: `git ls-files --eol` unchanged for all 130 existing entries (zero renormalize churn); `git check-attr` shows the lines below. Verification: `git ls-files --eol | awk '{print $1}' | sort | uniq -c` · `git check-attr -a -- scripts/package-windows.ps1 docs/handbooks/*.pdf` · `git status --short` (clean apart from the two intended files).

```gitattributes
# .gitattributes — Toxic Creationz Studio
# Line endings are LF everywhere except Windows batch files. Binary types are
# explicit: never let git's text/binary heuristic decide for them.
# MAINTENANCE RULE: any new binary type (model, image, archive, database) MUST
# get a `binary` line here in the same PR that first adds such a file — otherwise
# it silently escapes this file and is at the mercy of text=auto + heuristics.

* text=auto eol=lf

# Source, scripts, docs, config — LF, always.
*.cpp text eol=lf
*.h text eol=lf
*.c text eol=lf
*.py text eol=lf
*.ps1 text eol=lf
*.sh text eol=lf
*.md text eol=lf
*.txt text eol=lf
*.yml text eol=lf
*.yaml text eol=lf
*.json text eol=lf
*.cmake text eol=lf
CMakeLists.txt text eol=lf

# Windows batch files are the ONLY CRLF exception (cmd.exe is LF-hostile).
# No .bat file exists in this repo today; this line is for the first one.
*.bat text eol=crlf
*.cmd text eol=crlf

# Binary — never converted, never diffed as text.
*.pdf binary
*.png binary
*.jpg binary
*.jpeg binary
*.gif binary
*.ico binary
*.zip binary
*.exe binary
*.dll binary
*.lib binary
*.pdb binary
*.apk binary
*.gguf binary
*.db binary
*.sqlite binary
*.sqlite3 binary
*.mbtiles binary
*.kml binary
*.wav binary
*.mp3 binary
```

### A-m2 (MINOR, VERIFIED) — `.gitignore` gaps
- Evidence: `.gitignore` is 36 lines; 20 `git check-ignore -v` probes show **NOT-IGNORED**: `.env`, `.env.local`, `ai_brain_secrets.json`, `ai_brain_config.json`, `release.keystore`, `foo.key`, `foo.pem`, `foo.jks`, `node_modules/`, `.venv/`, `app.apk`, `model.gguf`, `lexicon.db.gz`, `data.kml`, `map.mbtiles` — while `build/` (`:2`), `out/` (`:3`), `dist/` (`:36`) are correctly covered. Additions: `.env`, `.env.*`, `ai_brain_secrets.json`, `ai_brain_config.json`, `*.keystore`, `*.key`, `*.pem`, `*.p12`, `*.pfx`, `*.jks`, `.venv/`, `venv/`, `node_modules/`, `*.apk`, `*.gguf`, `*.db`, `*.sqlite`, `*.mbtiles`, `*.kml`. Note: `ai_brain_secrets.json` is the Q-08 filename — this finding is the *ignore* gap only; the plaintext storage design itself is consolidated-audit ground, cross-referenced, not re-reported. Historical note: a `.pyc` **was** accidentally committed once (`mcp/__pycache__/daw_mcp_server.cpython-312.pyc`, `970de62`) and removed with the ignore fix in the same breath (`267e528`). The `.gitignore` gap class has already bitten once, on a harmless file. The next bite may not be harmless.
- Plan: folded into P-A2 above (same PR, same acceptance + `git check-ignore -v` on every added pattern).

### A-m3 (MINOR, VERIFIED) — No filter-repo readiness: tool absent, no documented procedure
- Evidence: `git-filter-repo`, `gitleaks`, `pre-commit`, `lefthook`, `git-lfs` all ABSENT on this VM; no runbook, no `docs/` page, no break-glass note anywhere in the repo. Blast radius if `--force --all` were ever run (verified live counts): **9 open PRs** (#23, #29–32, #35–38) whose head branches would be invalidated; **14 tags** (`v1.0.0`–`v2.3.0`) rewritten; 21 local branches in this clone.
- **Draft PR plan P-A4 (readiness doc, plan only — no live purge):** add `docs/SECRET_PURGE_RUNBOOK.md` containing the six-step procedure (1. rotate/revoke the credential FIRST — assume scraped in seconds, the repo is public; 2. `pip install git-filter-repo` — do this *before* the emergency, not during it; 3. `git filter-repo --invert-paths --path <leaked-path>` (or `--replace-text`) on a fresh mirror clone; 4. verify locally (`git log --all --stat`, re-run the §4.1 scan, confirm the path/string is gone from every ref including tags); 5. `git push --force --all && git push --force --tags`; 6. notify all PR authors to re-clone / rebase their 9 open PR branches); install step for the VM recorded in the runbook, not a repo change. Files: `docs/SECRET_PURGE_RUNBOOK.md` (new). **Committable-from-here** (docs-only). Acceptance: runbook names the exact commands, the verification scan, and the 9-PR + 14-tag blast radius; `git filter-repo version` succeeds on this VM after install. Verification: `git filter-repo version` · `grep -c 'force --all' docs/SECRET_PURGE_RUNBOOK.md`.

### A-m4 (MINOR, VERIFIED) — 9 handbook PDFs (~15.2 MB) tracked as blobs; 8 of 9 only on unmerged docs PRs
- Evidence: top 10 blobs across all refs (`git rev-list --objects --all` + `cat-file --batch-check`; total 42,551,283 bytes across 786 blobs) — the top 9 are all PDFs (1.3–1.9 MB each, ~15.2 MB total). Only the Windows PDF (1,827,629 B, `7cfccc1`) is on `main` today; the other 8 live only on the unmerged docs PR branches (#23, #30–32, #35–38) — if they merge, main permanently gains ~13.5 MB of PDFs. That is not a violation (handbook PDFs are deliberate reference material, 40 MB total is modest), but it is the repo's entire large-blob story. The v2.3.0 ZIP itself is correctly release-only (10,679,977 bytes as a release asset, zero `.zip`/`.gguf`/`.apk`/`.db`/`.mbtiles`/`.kml` paths ever tracked; no LFS anywhere).
- **No PR plan of its own** — the fix is sequencing, not code: land the §2 `.gitattributes` (P-A2) *before* merging PRs #23, #30–32, #35–38, so the PDFs enter main already covered by `*.pdf binary`. If Glenn ever wants the PDFs out of git entirely, the route is release-asset hosting (same as the ZIP) + a filter-repo removal per P-A4 — a Glenn decision, not recommended unprompted.

### Track A observations (not findings)
- **No live CRLF problem:** 127/127 text files LF in index and working tree; 0 CRLF anywhere. The only CRLF bytes in the tree are 29 content bytes inside the main-branch PDF, which git already classifies binary (`i/-text`) via its NUL heuristic — the `*.pdf binary` line is defense against the heuristic, not a live fix. No `.sh`, no shebangs, `.py` files mode 100644 — the handbook's `/bin/bash^M: bad interpreter` scenario has no file to bite.
- **History secret scan: 0 hits.** Batched `git cat-file --batch` over all 786 blobs reachable from `--all` (153 commits, full clone, single root `fca9c4e`): 776 text blobs scanned, 10 binary skipped (9 PDFs + 1 `.pyc`), 9 patterns, zero hits; corroborated by `git log -S` (keystore: 0 commits; key names appear only as env-var identifiers). Limits stated plainly: binary blobs unscanned (PDF text streams not extracted, `.pyc` not decompiled), submodule contents unscanned (gitlinks only), bare prefix-less tokens wouldn't match, and the pre-flip check itself cannot be re-verified — no record of it survives.
- **Submodule contents unscanned:** JUCE (`d60b7a7`) and tracktion_engine (`c629312`) are gitlinks; their trees were not line-ending- or secret-scanned (third-party, not TCS-authored).

## 3. Track B — Workflows, Supply Chain, Release Engineering, Portability (Packs 2/3/5/6/7)

**Verdict: 2 MAJOR, 6 MINOR, 0 blockers.** Nothing here is a live exploit or a broken locked invariant. The two majors are the handbook's two headline security gaps, both machine-confirmed by zizmor: tag-pinned actions with no Dependabot anywhere, and default (write) `GITHUB_TOKEN` permissions on every job. Every workflow-file fix below is **DRAFT-FOR-GLENN** (token-blocked: this VM's GitHub token cannot touch `.github/workflows/*`, verified 30 Nov 2026).

### B-M1 (MAJOR, VERIFIED) — All five `uses:` are tag-pinned; no SHA pins, no Dependabot
- Evidence: `actions/checkout@v4` at `windows-build.yml:17`, `cross-platform-build.yml:15`, `:32`; `actions/upload-artifact@v4` at `windows-build.yml:38`, `:68`. `ls .github/dependabot.yml` → absent. Resolved live via `gh api` (coordinator re-verified the 5 pins): checkout@v4 → `11d5960a326750d5838078e36cf38b85af677262` (current `v4` tip; the book's `11bd7190…` is the older v4.2.2 — confirmed by resolving tag `v4.2.2`); upload-artifact@v4 → `ea165f8d65b6e75b540449e92b4886f43607fa02` (= `v4.6.2`). zizmor `error[unpinned-uses]` ×5, High confidence. Note: only first-party `actions/*` on the `v4` major line; no secrets consumed by CI, so blast radius is a poisoned build artifact, not credential theft. That bounds it; it does not downgrade it.
- **Decision D1 (SHA vs tags) — DECISION, not a finding:** Glenn decides. Honest cost of SHAs: every bump is a workflow-file edit this VM cannot push and no Dependabot exists to automate — so SHA pinning means Glenn hand-applies every bump in his browser (or a workflow-scope token) until `dependabot.yml` lands, and Dependabot itself is a workflow-adjacent file whose pushability from here is untested. Cost of staying on tags: the tag-move risk the book names. Do not silently pick SHA inside a PR.
- **Draft PR plan B-P1 (combined hardening PR — covers B-M1 + B-M2 + B-m1 + B-m2 + B-m3 + B-m6):** scope: both workflow files + new `.github/dependabot.yml` (weekly, github-actions ecosystem, Pack 5 §5.1 shape). Files: `.github/workflows/windows-build.yml`, `.github/workflows/cross-platform-build.yml`, `.github/dependabot.yml` (new). Acceptance: zizmor `unpinned-uses` 0 errors; `permissions: { contents: read }` top-level in both files; `persist-credentials: false` on all 3 checkouts; `concurrency` block in both; `paths:` filters in both; `retention-days: 7` on the smoke-logs upload; `workflow_dispatch` added to windows-build; `pull_request` trigger restriction removed (B-m6). Verification: `zizmor .github/workflows/` (0 unpinned-uses errors), `actionlint .github/workflows/*.yml` (exit 0), `gh run list` on the PR head showing a docs-only push skipping CI. **DRAFT-FOR-GLENN** (workflow files token-blocked; try `dependabot.yml` from here first — untested token scope — else include it in Glenn's patch).

### B-M2 (MAJOR, VERIFIED) — No `permissions:` block: default write `GITHUB_TOKEN` on all 3 jobs
- Evidence: `grep permissions .github/workflows/` → 0 hits (coordinator re-verified: zero `permissions:`/`concurrency`/`paths:` hits in either workflow). zizmor `warning[excessive-permissions]` ×4, Medium confidence (cross-platform workflow `:1`, macos job `:11`, linux job `:28`; windows job `:10`). Default token can write contents on every run of both workflows. Exploitability today is low (no PR-head code execution beyond building the PR; no deploy job; no secrets consumed), but the fix costs one line per file and the book's least-privilege default is unadopted everywhere in the repo. The release workflow is the deliberate exception (`contents: write` — see B-m4 draft).
- Plan: folded into B-P1 (same files, same Glenn-applied patch). Acceptance: zizmor `excessive-permissions` 0 warnings on CI workflows (release.yml keeps its scoped `contents: write` + `id-token: write` + `attestations: write`).

### B-m1 (MINOR, VERIFIED mechanism; INFERRED quantity) — No `concurrency: cancel-in-progress` in either workflow
- Evidence: no `concurrency:` in either file. The live run list shows the same PR (`fix/audit-minor-batch6-threadpool-renders`) with 3 Windows + 2 cross-platform runs inside ~2 hours, i.e. re-runs stacking rather than cancelling. Stale-run minutes not directly measurable from `gh run list` (it does not attribute minutes to cancelled-vs-completed), so the waste is marked INFERRED; the mechanism (no cancellation possible without the block) is VERIFIED. Note Glenn's rule that main CI is informational only, so cancelling main runs during a wave is expected, not a malfunction.
- Plan: folded into B-P1. Acceptance: pushing a rebased head cancels the stale run (observable in `gh run list` as `cancelled`).

### B-m2 (MINOR, VERIFIED, quantified) — No `paths:` filters: docs-only pushes trigger full builds
- Evidence: the last 20 live runs contain **10 runs triggered by docs-only handbook PRs** (5 PRs × 2 workflows each); completed durations sum to ≈ **124 minutes**, plus 4 more docs-only runs still in progress at query time. 3 of the last 30 main commits are docs-only (`47991f0` brief, `7cfccc1` Windows handbook PDF, `be3c376` WO-039 blueprint). Each docs-only PR burns ~15–20 min per workflow × 2 workflows ≈ **30–40 min per PR** against the 2,000 min/month cap (reset Dec 1). The count is from the live run list, not a full-month audit — the true monthly burn is higher; 124 min is a floor for one ~90-minute window.
- Plan: folded into B-P1. **Filter-precision caution (DECISION):** `package-windows.ps1` reads `README.md` + `docs/GHOST_KNOWNLEDGE.md` + `docs/PLUGIN_LINKS.md` as *required package contents* (D9), so a `paths:` filter that skips docs changes must NOT skip a build whose docs are packaged — exclude docs-only *handbook* paths (`docs/handbooks/**`, `docs/blueprints/**`) while still building when packaged docs change; get this wrong and the D9 packaging gate goes untested. Acceptance: a docs-only handbook PR shows both workflows skipped; a `README.md` change still triggers windows-build.

### B-m3 (MINOR, VERIFIED) — Smoke-logs upload has no `retention-days` → 90-day default
- Evidence: `windows-build.yml:38–42` — no `retention-days` on the `windows-smoke-logs` upload, while `:72` on the zip upload correctly sets 14 (compliant, inside the handbook's 7–14 range — NOT a finding). The handbook's default is 90 days.
- Plan: folded into B-P1 (one line: `retention-days: 7`). Acceptance: artifact listing shows 7-day retention on the next run. Note: cross-platform-build.yml has no `upload-artifact` step at all — nothing retained, but also **no failure logs uploaded** (no `if: always()` artifact step; a red macOS/Linux leg leaves no downloadable logs). That absence is recorded here as an observation for B-P1 to consider, not a separate finding.

### B-m4 (MINOR, VERIFIED) — No `release.yml`: no provenance, no SHA256SUMS.txt, no draft-first, no `--verify-tag`, no pre-publish smoke gate, no private symbols
- Evidence: `ls .github/workflows/release.yml` → absent (coordinator re-verified). v2.3.0 verified live (`gh release view v2.3.0`): tag `v2.3.0`, commit `41694fe`; published, **not a draft** (`draft: false`), published 2026-12-01T07:37:14Z, ~2 min after creation — shipped directly, no draft-first verification window; exactly **one** asset (`ToxicCreationzStudio-win64.zip`, 10,679,977 bytes); **no `SHA256SUMS.txt` asset** — the SHA-256 (`a7ec93d8…`) is printed in the release-notes body text only, verifiable by copy-paste, not by the book's one-command `sha256sum -c SHA256SUMS.txt` check; no provenance attestation; no automated smoke gate (the notes record "5/5 consecutive waited smoke runs pass" and an isolated ASAN run as *manual* pre-merge gates on PR #19, not a step in any release workflow); no `.pdb` archive anywhere (no private debug-symbols store exists for the shipped exe — the `mapping.txt` row is Android-only and N/A here; the TCS analogue is `.pdb`, and its absence means a production crash stack cannot be de-obfuscated). CMake 0.1.0 vs tag v2.3.0 is cross-referenced only (Windows lens; acknowledged in the v2.3.0 notes themselves) — the one new angle Pack 6 adds is mechanical: a `release.yml` that stamps the tag into the build would make the mismatch fail loudly instead of drifting silently (noted as an optional acceptance criterion, not a finding).
- **Draft PR plan B-P3 (release workflow PR):** scope: new `.github/workflows/release.yml` (the draft below verbatim, after D2 + signing decision); no other files. Acceptance: pushing a test tag creates a *draft* release with zip + `SHA256SUMS.txt` + provenance attestation; `gh attestation verify` passes on the zip; the smoke step runs `--smoke-test` before packaging; deleting the test tag/release afterwards leaves no stray release. Verification: `gh release view <tag>` (draft, 2 assets + manifest), `sha256sum -c SHA256SUMS.txt` on the download-back, `gh attestation verify`. **DRAFT-FOR-GLENN** (new workflow file, token-blocked). Signing stays out until the Windows D1 / Gradle D6 decision lands; `.pdb` archiving needs a storage decision first (private asset vs separate repo) — both recorded as decisions, not silently specified.

```yaml
# DRAFT-FOR-GLENN — .github/workflows/release.yml (new file, token-blocked from this VM)
# Pack 6 §6.1 blueprint, adapted to TCS. Do NOT apply without deciding D2 (which repo
# first) and the signing decision (Windows D1 / Gradle D6 — unsigned until decided).
name: release
on:
  push:
    tags: ['v[0-9]+.[0-9]+.[0-9]+*']
permissions:
  contents: write        # required: creating a release writes (Pack 3 §3.2 — do NOT "fix" to read)
  id-token: write        # required: build provenance attestation
  attestations: write    # required: provenance step, not optional (Pack 6 §6.1)
jobs:
  package:
    runs-on: windows-2022   # pinned — matches windows-build.yml:13; windows-latest is VS 2026, no VS 2022
    steps:
      - uses: actions/checkout@11d5960a326750d5838078e36cf38b85af677262 # v4 (live tip, verified 5 Dec)
        with:
          submodules: recursive
          persist-credentials: false
      - name: Configure CMake (VS 2022 x64)
        run: cmake -B build -S . -G "Visual Studio 17 2022" -A x64
      - name: Build Release
        run: |
          cmake --build build --config Release -j 4 2>&1 | Tee-Object -FilePath build/release-build.log
          if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
      - name: Pre-publish smoke check (release binary, not a re-build)
        shell: pwsh
        run: .\scripts\test-windows-smoke.ps1 -Runs 5 -LogDirectory build/smoke-logs
      - name: Package Windows Release Artifact
        shell: pwsh
        run: .\scripts\package-windows.ps1 -BuildConfig Release -OutputDir dist
      - name: Build SHA-256 manifest
        shell: bash
        run: |
          set -euo pipefail
          (cd dist && sha256sum *.zip > SHA256SUMS.txt)
      - uses: actions/attest-build-provenance@c074443f1aee8d4aeeae555aebba3282517141b2 # v2.2.3 (verified real)
        with:
          subject-path: 'dist/*'
      - name: Publish GitHub Release (draft first)
        env:
          GH_TOKEN: ${{ secrets.GITHUB_TOKEN }}
        run: gh release create "$GITHUB_REF_NAME" dist/* --generate-notes --draft --verify-tag
```

Notes on the draft: (a) `shell: bash` is set on the manifest step — keep it: the default shell on `windows-2022` is pwsh and `sha256sum` + `cd dist` is bash. (b) The smoke step runs *before* packaging, on the release binary, so a red smoke gate blocks the draft from ever being created. (c) `dist/*` uploads `SHA256SUMS.txt` too (it lives in `dist/` after the `cd dist` step) — intended, and the manifest does not hash itself because `sha256sum` runs before the redirect creates it. (d) The draft is flipped public by Glenn after verifying artifacts + checksums — the `--draft` rule is the release equivalent of his draft-PR rule. (e) No signing step is included — unsigned until the signing decision lands. (f) `.pdb` archiving is deliberately left out: no private symbols store exists yet; adding it needs a storage decision first.

### B-m5 (MINOR, VERIFIED) — `package-windows.ps1` has no platform guard; backslash literals assume Windows
- Evidence: backslash literals at `scripts/package-windows.ps1:8` (`"build\\AIDAW_artefacts"`), `:35–42` (`"mcp\\*.py"`), `:46`/`52–53` (`"docs\\*.md"`); `Join-Path` used everywhere else. No `$IsWindows` guard, no early refusal on non-Windows pwsh. Latent only — the script only ever runs on `windows-2022` (invoked from `windows-build.yml:51` with explicit `shell: pwsh`), so no live bug. The script is otherwise the best-hardened file in scope: `:6` `$ErrorActionPreference = "Stop"`, every failure path uses `throw`, zip validation re-hashes all 12 files.
- **Draft PR plan B-P2 (portability PR):** scope: `scripts/package-windows.ps1` only. Add at the top, after the `param` block: `if (-not $IsWindows) { throw "package-windows.ps1 is Windows-only; run on windows-2022" }` and convert the remaining backslash literals to `Join-Path` (or forward slashes, which pwsh accepts on Windows). Acceptance: script refuses immediately under non-Windows pwsh; Windows behaviour byte-identical (zip contents + hashes unchanged — verify with the existing D9 12-file validation, which the script runs on itself). Verification: run the script on `windows-2022` and confirm identical output; `pwsh -NoProfile -Command` on Linux (if available) shows the clean refusal. **Committable-from-here** as a file edit (not under `.github/workflows/`), but the track recommends batching the *decision* with B-P1 since the guard's value is tied to the workflow caller.

### B-m6 (MINOR, VERIFIED) — `pull_request: branches: [main]` on both workflows: non-main-base PRs get no CI
- Evidence: `windows-build.yml:7–8` and `cross-platform-build.yml:8–9` both restrict `pull_request` to `branches: [main]`. A PR whose base is a release or feature branch (not `main`) triggers neither workflow — the same shape as the Tagger M7 gap and the LexiForge twin (handbook notes D4), but in TCS this instance was verified fresh on `3b6f84c`. **See DELTA-G-01:** this is the `pull_request` half of morning D11 / spec S-3, not a new gap — the fix is S-3's fix, absorbed into B-P1. Plan: folded into B-P1 (delete the `branches: [main]` restriction on the `pull_request` trigger in both files, mirroring the Tagger M7 patch shape). Acceptance: a PR based on a non-main branch shows both workflows running. **DRAFT-FOR-GLENN** (workflow files).

### Track B verified-clean items (reported as results, not findings)
1. **Script injection:** 0 `${{ }}` hits anywhere in either workflow — not just no raw interpolation inside `run:` blocks, but no expression at all. Re-verified clean on `3b6f84c`.
2. **`pull_request_target`:** absent. **`continue-on-error` / `|| true` / `::set-output`:** absent in workflows + `scripts/`. (`$GITHUB_OUTPUT` also unused — no workflow passes outputs between steps, which is fine.)
3. **Runner pins:** `windows-2022`, `macos-15`, `ubuntu-22.04` — all explicit, all correct. The Template 2 "floating `windows-latest`" flag does not fire here.
4. **`retention-days: 14`** on the release zip — handbook-compliant (7–14). **`if: always()`** on smoke-logs upload. **`workflow_dispatch`** present on cross-platform (`:4`).
5. **Portability:** no awk/sed/strtonum anywhere; `$ErrorActionPreference = "Stop"` in both `.ps1` scripts; the one pipe (`Tee-Object`, `windows-build.yml:26`) is `$LASTEXITCODE`-guarded; no bash-isms in pwsh-default steps; `pathlib` already used in the MCP compile step. `scripts/test-windows-smoke.ps1` also clean (mutex-serialised smoke runs, explicit exit-code check).
6. **actionlint 1.7.7:** exit 0, zero findings. **zizmor 1.33.1** (pip-installed read-only): 18 findings, 12 shown — 5 `error[unpinned-uses]`, 3 `warning[artipacked]` (`persist-credentials: false` missing on all 3 checkouts — Low confidence, hence MINOR not MAJOR: exploitable only if a later step runs untrusted code), 4 `warning[excessive-permissions]`; no template-injection or pwn-request flags; no false positives among the shown findings. The other 6 are default suppressions, not inspected individually.
7. **Book SHAs:** the three printed SHAs are real (re-confirmed for checkout v4.2.2 = `11bd7190…` during §3 resolution). **Tag hygiene:** tag list is clean SemVer (`v1.9.0`–`v2.3.0`), no stray loose tags.
8. **ASAN cross-ref (S-1 owns it — no new finding):** `option(TCS_ENABLE_ASAN ... OFF)` at `CMakeLists.txt:14`; target at `:184` (DELTA-G-04); no workflow enables ASAN (`grep -rn ASAN .github/workflows/` → nothing). Pack 6/7 addition to the S-1 spec: the ASAN job belongs in **CI**, not in `release.yml`'s smoke step — the release smoke step must run the *shipped* binary (uninstrumented) so it proves what users download; an ASAN-instrumented binary in the release path would prove a different artifact. Pack 7 mechanical note: if the ASAN job ever pipes output through `tee`-style capture, it needs the same `$LASTEXITCODE` guard `windows-build.yml:27` already demonstrates.
9. **D6 addition (not re-reported):** neither workflow contains any `pip install` step (0 hits); `mcp/requirements.txt` exists (`mcp>=1.2.0,<2`, `pydantic>=2.0.0,<3`) but CI never installs it; the MCP unit tests pass because they are stdlib-only (spot-checked imports: `os/sys/json/unittest/pathlib/tempfile/hashlib/asyncio/re` — no third-party import). If D6 adds a pip-install step, it belongs in the same workflow-file edit as B-P1 (same two files, same token-blocked route — one Glenn-applied patch, not two), and per Pack 5 the install must be pinned.

## 4. Track C — History, Hygiene, Rulesets, PR Lifecycle (Packs 1/4/8/10)

**Verdict: 0 MAJOR, 5 MINOR, 1 DECISION (not a defect), Template 2 table (C-07), corrected lifecycle plan (C-08).** Not re-reported (closed ground): the never-chain-a-branch-delete lesson (already in `AGENTS.md:15`, PR #23 incident); main not branch-protected (QA-M12, API-verified 404 — re-confirmed here only to scope the Pack 8 delta: **0 rulesets** exist, so Pack 8 adds no enforcement today); the #26/#27 semantic-merge break (closed by PR #34; only its bisect/rebase consequences are assessed here).

### C-01 (MINOR, VERIFIED) — Mixed merge shapes (40 true merges + 1 squash #33); revert procedure unrecorded; "all squash" claim false
- Evidence: `git log --merges origin/main` = 40 true 2-parent merge commits; `7cfccc1` has exactly 1 parent (`c14e19b`) and is an ancestor of main; its diff is the whole PR (2 files, +13 lines + 1.8 MB PDF). Reconciliation-era table (verified per-PR via `gh pr view --json mergedAt,mergeCommit`): #19 `41694fe` true (revert `-m 1`), #20 `315ce15` true, #21 `f5a8af8` true, #22 `a407e7b` true, #24 `6601dd8` true, #25 `a5c69b5` true, #26 `14309a8` true, #27 `c14e19b` true, #28 `3b6f84c` true, #33 `7cfccc1` **SQUASH** (revert plain, no `-m 1`), #34 `3ceeff4` true. Same shape before the era: PRs #1–#18 are all `Merge pull request #N` 2-parent commits. **TCS main has never had a squash merge except #33.** `grep -rn -i 'squash|merge commit|revert' docs/SHARED_BRIEF.md` → zero hits; `grep -rn -i 'git revert' docs/ .github/` → zero hits. A wrong revert fails loudly, not silently (`git revert <merge-sha>` without `-m 1` is refused; `git revert -m 1 <squash-sha>` is likewise refused) — hence MINOR — but during an incident the operator burns time discovering the shape instead of reverting, and any runbook that hard-codes one form is wrong for the other shape 100% of the time in one direction.
- **Draft PR plan C-01 (committable from here — docs only):** add a "Merge shape & revert" section to `docs/SHARED_BRIEF.md` (or new `docs/LOOP_RULES.md`, see C-06) containing the table above, plus the rule: *"Check the shape before reverting: `git rev-list --parents -n 1 <sha>` — 2 parents means `git revert -m 1 <sha>`, 1 parent means `git revert <sha>`."* Files: `docs/SHARED_BRIEF.md` (one section). Acceptance: table matches `gh pr view` mergeCommit SHAs for #19–#28/#33/#34; a cold reader can revert #27 and #33 correctly from the doc alone. Verification: `git rev-list --parents -n 1 <sha>` for each row; `grep -c 'revert -m 1' docs/SHARED_BRIEF.md`. Follow-on decision for Glenn (not decided here): adopt **one** shape going forward — Pack 8 §8.2 recommends squash-merge as the default (1 PR = 1 SHA, trivial revert/bisect). TCS currently merges as true merge commits from the web UI/API default. Switching to squash is a one-line loop-rule change, not a code change; record the decision in the same doc. Until decided, the table (not an assumption) is the source of truth.

### C-02 (MINOR, VERIFIED) — PR #33 merged while the API still reports `draft: true`
- Evidence: `gh api …/pulls/33` returns `{"draft": true, "merged": true, "merged_at": "2026-12-05T05:02:36Z", "merge_commit_sha": "7cfccc11c563817322dd141d65c0a93524db56b2"}` (coordinator re-verified). Every other merged PR in the era reports `draft=false`. #33 is also the only squash in the era, merged 2 seconds after #34 (05:02:36Z vs 05:02:34Z). Most likely explanations: (a) merged from the GitHub web UI by an admin path that bypasses the draft gate, or (b) an API quirk in how `draft` is reported for squash-merged PRs. This VM cannot distinguish them from the API alone.
- Why MINOR: no code or data impact — the squash commit `7cfccc1` is a correct, complete landing of the PR's single commit (diff verified: `docs/handbooks/README.md` + the Windows packaging PDF, nothing else). It is a process anomaly, not a broken invariant.
- **No PR plan — Glenn-side check:** look at the PR #33 timeline in the web UI (who marked ready / who merged / which button) and confirm whether drafts can be merged from the UI in this repo. If the UI permits it, the "drafts cannot be merged" rule needs the gloss "via API; the web UI merge button is a separate path — do not use it on drafts." If it was an API quirk, record that and close. Do not "fix" by re-merging anything.

### C-03 (MINOR, VERIFIED) — Bisect: Python ready, C++ slow, no wrapper, known-skip `c14e19b`
- Evidence: Python suite timed live from the audit worktree (head `3b6f84c`, detached): **113 tests in 22.7 s** (coordinator: 13.4 s), `git status` clean afterwards (`-B` prevented all bytecode writes). C++ cost per bisect step: CI timings — #34 head `3ceeff4`: Windows Build ~16 min, Cross-Platform ~12 min. There is **no fast C++-level check** in the repo (no unit-test binary, no single-TU compile target — the workflows build the whole app). Every C++ bisect step therefore costs a full build. Bisect arithmetic for the wave era: 11 merges → `log2(11) ≈ 4` steps. Python bisect: ~4 × 25 s ≈ **2 minutes**. C++ bisect: ~4 × 12–16 min ≈ **1 hour** of CI time, plus queue waits. Known-skip list (from `gh run list --branch main`, verified): `c14e19b` (#27 merge) — **BROKEN, skip** (both workflows `completed/failure`, runs 47476817960/47476817944 — the #26/#27 semantic-merge break, fixed by #34). `3b6f84c` (#28 merge, current head) — **CONCLUSION UNKNOWN at audit time** (both main workflows `in_progress` at last check ~07:25Z); do NOT use as a `good` endpoint until its runs conclude success. All other wave-era main heads verified green on both workflows (`3ceeff4`, `14309a8`, `6601dd8`, `a5c69b5`, `f5a8af8`, `315ce15`, `a407e7b`, `41694fe`). **Critical limitation (state honestly):** a Python-only `bisect run` **cannot find C++ regressions** — `c14e19b` is the proof: the Python suite passes on that tree (the bug is a C++ rename mismatch in `MainComponent.cpp:1721–1722`), so a Python bisect would sail straight past it. Bisect is two tools here, not one: Python bisect for `mcp/` regressions, full-build bisect for C++ regressions.
- **Draft PR plan C-03 (committable from here):** `tools/bisect-python.sh` (wrapper below) + a "Bisect" section in `docs/SHARED_BRIEF.md` or `docs/LOOP_RULES.md` with both invocations, the exit-code contract, the known-skip list (`c14e19b`), and the Python-vs-C++ limitation stated explicitly. Files: `tools/bisect-python.sh` (new), docs section. Acceptance: wrapper returns 125 on a deliberately broken `mcp/*.py` (syntax error), 0 on main, 1 on a deliberately failing test; doc's `good` endpoints are all CI-green per `gh run list`. Verification: `bash tools/bisect-python.sh; echo $?` on main; same after a syntax break in a scratch copy (not committed); `gh run list --branch main --limit 10`. Open item for Glenn: whether a fast C++ smoke target (single-TU compile of the changed file, or a `tcs_core`-only build) is worth creating — a build-system decision, not a bisect-script decision.

```bash
#!/usr/bin/env bash
# tools/bisect-python.sh — bisect wrapper: 0 pass / 1 fail / 125 skip (unbuildable)
set -u
python3 -B -m py_compile mcp/*.py || exit 125   # cannot even compile: skip
python3 -B -m unittest discover -s mcp -p "test_*.py" >/dev/null 2>&1
exit $?
```
```bash
# Python-only bisect (fast, works today from any clean worktree):
git bisect start
git bisect bad 3b6f84c            # or HEAD — only once its main CI is green
git bisect good 41694fe          # v2.3.0, both workflows green
git bisect run bash tools/bisect-python.sh
git bisect reset                 # always return to original HEAD
# C++ bisect: no local fast check exists. The honest C++ bisect is: for each step,
# push the step's SHA as a scratch branch and read CI, or run the full CMake build
# locally where the toolchain exists (~12–16 min/step, ~4 steps for the wave era).
# Do NOT `git bisect run` a 16-minute build on this VM — it has no JUCE/Tracktion toolchain.
```

### C-04 (MINOR, VERIFIED) — 7 stale worktrees + 8 stale local branches inventoried; zero bleed in live branches
- Evidence: live worktrees (`git worktree list`, 5 Dec 2026): main clone `3b6f84c` (KEEP); `toxic-audit-git-cicd` `3b6f84c` (KEEP — this audit); `toxic-audit-qa` `3b6f84c` (STALE — QA audit delivered); `toxic-audit-python-api` `3ceeff4` (STALE — delivered); `toxic-audit-perf-mcp` `c14e19b` (STALE — delivered; note head is the *broken* main — do not build from it); `toxic-audit-expanded` `a407e7b` (STALE — delivered); `toxic-pr-b6` `2a11a10` (KEEP — live PR #29 worktree); `toxic-verify/audit-oboe/worktree` `c14e19b` (STALE — done; broken-main head); `toxic-verify/r2-b5` `89196bf` (STALE — removable after preserving untracked `vend-cmds.sh`; head is a #28-branch commit, branch merged as `3b6f84c` and pruned); `toxic-verify/r2-b6` `3e7d7f5` (STALE — removable after preserving untracked `rpw-cmd.sh`, `rpw-cmd.txt`; pre-rebase #29 snapshot, superseded by `toxic-pr-b6` at `2a11a10`). All audit worktrees are detached-HEAD, all clean except the two `r2-*` scratch scripts (untracked, not committed anywhere — copy them to `~/workspace/toxic-verify/` notes or delete deliberately; `git worktree remove` refuses with untracked files unless `--force`, which is the safety net). No `git worktree prune` needed: every registered worktree still exists on disk. Stale local branches: remote gone (safe to delete after confirming merged) — `dev/v2.3-fl-interface` (`be3c376`, PR #19), `feat/wo-010-metronome-loop-midi-packaging` (`3970d3b`, PR #10), `docs/handbooks-windows-packaging-2026-12-04` (`7cfccc1`, PR #33); local-only, merged long ago — `feat/wo-007-mcp-ipc-coproducer` (`267e528`), `feat/wo-008-audacity-waveform-editor` (`820ca4a`), `feat/wo-009-resolver-mixdown-mcp-rack` (`d487b7e`); old phase branches, remote still exists — `dev/v1.4-ghost-tutor`, `dev/v1.4b-ghostbrain`, `dev/v1.5-faceplates`, `dev/v1.6-sfx-forge`, `dev/v1.7-plugin-links` (each "ahead 1" — the old phase-close commit — **Glenn's call** to delete; local deletion alone does not clean the repo while the remote branches still exist).
- Bleed check (Pack 4 §4.1 pre-PR check, VERIFIED clean): #29 branch `fix/audit-minor-batch6-threadpool-renders` (base `3b6f84c`): `git log origin/main..HEAD` = exactly 4 commits (`f0c364c`, `9265bd0`, `ccdf783`, `2a11a10`); `git diff --name-only origin/main...HEAD` = 11 files, all render/threadpool scope. `docs/handbooks-git-cicd-10pack-2026-12-04` (PR #37): 1 commit, 2 files. `docs/handbooks-juce-expanded-2026-12-04` (PR #23): 1 commit, 2 files. The Sensors/KG class of error (branch cut from the wrong parent) is **not present** in any live branch checked. No `rebase --onto` repair needed.
- **Cleanup runbook (local commands — no PR; run after the audit tracks are delivered, never `rm -rf` a worktree):**
```bash
# Worktrees (one at a time; --force only for the two r2-* dirs after handling untracked scripts)
git worktree remove ~/workspace/toxic-audit-expanded
git worktree remove ~/workspace/toxic-audit-perf-mcp
git worktree remove ~/workspace/toxic-audit-python-api
git worktree remove ~/workspace/toxic-audit-qa
git worktree remove ~/workspace/toxic-verify/audit-oboe/worktree
# r2-b5 / r2-b6: first decide on vend-cmds.sh / rpw-cmd.sh / rpw-cmd.txt, then:
git worktree remove --force ~/workspace/toxic-verify/r2-b5
git worktree remove --force ~/workspace/toxic-verify/r2-b6
# Stale local branches (remote already gone / local-only):
git branch -d dev/v2.3-fl-interface feat/wo-010-metronome-loop-midi-packaging \
  docs/handbooks-windows-packaging-2026-12-04 \
  feat/wo-007-mcp-ipc-coproducer feat/wo-008-audacity-waveform-editor \
  feat/wo-009-resolver-mixdown-mcp-rack
git remote prune origin
# dev/v1.4–v1.7: Glenn's call (remote branches still exist).
```

### C-05 (MINOR, VERIFIED) — No CODEOWNERS, no PR template, no CONTRIBUTING.md; bodies lack verification section + CI links
- Evidence: all absent (`ls` → No such file): `.github/CODEOWNERS`, `.github/pull_request_template.md`, `.github/PULL_REQUEST_TEMPLATE.md`, `docs/CONTRIBUTING.md`, `CONTRIBUTING.md`. PR-body evidence (read via `gh pr view`, 4 recent PRs): #28 no "Verified:" section, no CI links, no head SHA; #27 free-text "Verified:" ("full Python suite run live in the branch worktree — 112 tests OK (was 96)"), no CI links; #29 free-text "Verified:" ("diff reviewed independently (11 files, +954/−143)… Python suite 96 OK"), no CI links; #34 no verification section (root-cause analysis instead), no CI links — and it *explains* red CI on #32/#33 without linking any run. The repeatable gap is precise: **no standard verification section, and no CI-run links in any of the four bodies**. A reviewer (or a later auditor) cannot click from the PR to the green run that gated it; the merge decision rests on chat reports.
- **Draft PR plan C-05 (committable from here — presumed, verify first):** `.github/CODEOWNERS` + `.github/pull_request_template.md`, exact contents below. **Token caveat:** the 30 Nov 404 was verified only for `.github/workflows/*` entries. `.github/` files outside `workflows/` were never tested — **verify with a no-op tree call before assuming the push works**; if it 404s, the plan becomes DRAFT-FOR-GLENN (browser route) with identical contents. Acceptance: both files present on main; a new PR auto-populates the template body; CODEOWNERS parses (GitHub UI shows no error). **Honest constraint (state it in the file, as drafted):** in a solo-author + agents setup, CODEOWNERS cannot enforce anything — GitHub will not request review from the PR author, and Glenn *is* the author of every PR. Without a ruleset requiring review, the file is documentation + agent guidance, not a gate. The enforcement half is D3 (rulesets); CODEOWNERS without D3 is a map, not a lock. Do not present it as a security control.

```
# CODEOWNERS — Toxic Creationz Studio.
# Solo author: @GhostMan612 is the only human author and the only merge authority.
# This file documents which paths are audit-sensitive; it does NOT enforce review
# while main is unprotected (0 rulesets; branch protection 404). Its value here is
# (a) auto-reviewer assignment if a second reviewer ever exists, and (b) a
# machine-readable map of sensitive paths for agents running the hostile-audit step.
# Audio-thread / realtime code — highest sensitivity (see audit A-m1/A-m2/A-m4/A-m5):
/src/ @GhostMan612
# MCP bridge + Python tooling (see audit C-08/C-09/D7/D8):
/mcp/ @GhostMan612
# CI/CD — workflow edits cannot be pushed from this VM (token scope); Glenn applies:
/.github/workflows/ @GhostMan612
# Build system (CMake half of D3; -Werror scope):
/CMakeLists.txt @GhostMan612
# Handbooks (docs-only PRs; still need the merge-shape + revert note):
/docs/handbooks/ @GhostMan612
# Packaging / release scripts:
*.ps1 @GhostMan612
```

```markdown
## Summary
<!-- What this PR changes and why. Link the audit finding (e.g. A-m3) or work order. -->

## Verification
<!-- Fill in before marking ready. Paste the links; "CI green" without a link does not count. -->
- [ ] PR-head CI green: Windows Build run <link>, Cross-Platform run <link>
- [ ] Head SHA: `<!-- full SHA -->`
- [ ] Python suite: `python3 -B -m unittest discover -s mcp -p "test_*.py"` — ___/113 OK
- [ ] `gh pr view --json mergeable,mergeStateStatus` → MERGEABLE / CLEAN (or state)
- [ ] Diff reviewed independently (files changed: ___)

## Revert note
<!-- Merge shape: this PR will be merged as a true merge commit — revert with `git revert -m 1 <merge-sha>`.
     (Squash merges revert with plain `git revert <sha>`. Check the shape first.) -->

## Risk / rollback
<!-- What breaks if this is wrong, and how it is undone. -->
```

### C-06 (DECISION, not a defect) — Rules 9–12 absent from the repo
- Evidence: R9 (token scope) and R10 (draft PRs) and R11 (never chain delete) exist only in `~/AGENTS.md:14–15`; R12 (minutes cap) exists nowhere as a rule (`grep -c '2,000|minutes' ~/AGENTS.md` = 0). `MEMORY.md` is not a repo file an agent reads — a rule living only there (or only in `AGENTS.md`, this VM's local file, not the repo) is invisible to any agent working from a fresh clone. **All four rules are therefore gaps in the repo, to varying degrees.**
- **Draft plan C-06 (committable from here — new docs file, no workflow scope):** new **`docs/LOOP_RULES.md`** (single home for the loop rules), linked from `docs/SHARED_BRIEF.md` with one line. Rationale: `CONTRIBUTING.md` does not exist; creating it would also work, but `LOOP_RULES.md` matches the existing naming (`SHARED_BRIEF.md` is the loop's doc) and avoids implying a contributor guide for a solo-author repo. Exact text proposed (append verbatim) — includes the C-08 lifecycle (below) as its closing section. Acceptance: all four rules present verbatim in the repo; `SHARED_BRIEF.md` links the file; an agent reading only the repo can state all four rules. Verification: `grep -c 'Rule 9\|Rule 10\|Rule 11\|Rule 12' docs/LOOP_RULES.md` = 4; `grep -n 'LOOP_RULES' docs/SHARED_BRIEF.md`.

```markdown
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
```

### C-07 — Template 2 hostile audit re-run (table, no competing plans)
Pack 10 Template 2 checklist, run read-only against TCS heads (`3b6f84c`): (1) Mutable `@v4` tags — **FLAGGED** (5; Track B / D1); (2) `pull_request_target` — **CLEAN** (no hits); (3) Unquoted `${{ }}` in `run:` — **CLEAN** (zero `${{ }}` occurrences at all in either workflow); (4) Missing concurrency — **FLAGGED** (Track B); (5) Floating `windows-latest` where VS 2022 required — **CLEAN** (pinned `windows-2022`/`macos-15`/`ubuntu-22.04`; no `windows-latest` anywhere); (6) Missing `.gitattributes` `eol=lf` — **FLAGGED** (D5); (7) `continue-on-error: true` / `|| true` masks — **CLEAN** (no hits); bonus legacy `::set-output` — **CLEAN**; bonus top-level `permissions:` — **FLAGGED** (Track B). No item here duplicates a Track B finding with a competing plan: items 1, 4, and the `permissions:` bonus are Track B's; item 6 is D5's. This track's only Template 2 deliverable is the table itself.

### C-08 — Corrected draft-PR lifecycle (plan, no finding number)
The book's `gh pr ready && gh pr merge --squash --delete-branch` is **forbidden** here and appears nowhere in this report's plans. The correct lifecycle for this repo (goes into `docs/LOOP_RULES.md` with C-06):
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
Evidence for the shape of this lifecycle: the #23 incident (4 Dec 2026 — chained delete after a failed draft-PR merge removed the head branch and auto-closed PR #23; restored from `pull/23/head`, now in `AGENTS.md:15`); the #34 merge (5 Dec 2026 — the semantic-merge fix that proved PR-head CI cannot catch cross-PR interactions, so main CI is the backstop, not the gate). **Current open PRs** (`gh pr list --state open`, 5 Dec 2026 ~07:20 UTC) — 9 open, none merged or readied by this audit: #23 draft, **CONFLICTING/DIRTY** (needs rebase onto current main — likely `docs/handbooks/README.md`, the file every handbook PR touches; Glenn's call, do not merge); #29 ready, MERGEABLE, CI **pending** (3 jobs; runs 47492869780 / 47492869584; head `2a11a10`, base `3b6f84c`, 4 commits, 11 files, no bleed — **do not merge yet**); #30–32, #35–38 drafts, MERGEABLE, awaiting Glenn. Note on #29's UNSTABLE: that is "checks pending", not "checks failed".

### Track C scope notes
- **Pack 8 delta vs QA-M12:** main is not branch-protected (re-confirmed: `gh api …/branches/main/protection` → 404 "Branch not protected"; `gh api …/rulesets` → `[]`, **0 rulesets**). What Pack 8 *adds* beyond QA-M12 is narrow and precise: rulesets are the enforcement half of CODEOWNERS and of the merge rules — and there are none. CODEOWNERS (C-05) without a ruleset is documentation, not enforcement. D3 (rulesets: block force-push + block deletion + require PR-head status checks; explicitly skip "require branches to be up to date" and do NOT require main green) remains the decision that would make any of this binding. No new finding is filed for the unprotected state itself.
- **Merge queues** (Pack 8's title topic) get no body text in the book — no adoption proposed. A queue would serialise wave merges and kill loop throughput; do not adopt on the title alone.
- **GitHub-side auto-delete of head branches** (Pack 8 §8.1) is mechanically distinct from the forbidden CLI chain: it fires only after a *successful* merge, so it cannot reproduce the #23 incident. It is compatible with Rule 11 in the letter (the merge is confirmed by the fact it succeeded) but not in the spirit (Glenn's rule is confirm-first *by a human looking at main*). If adopted with D3, adopt it knowing the distinction; the CLI chain stays forbidden either way.

## 5. Dedupe / cross-reference table

Every finding is either new to this lens or an explicit DELTA (see §1) — no double-counting, no re-reporting:

| This lens | Prior finding | Disposition |
|---|---|---|
| A-M1 | — (new) | New. Zero leak defense at any layer. |
| A-m1 | — (new) | New. No `.gitattributes` anywhere. |
| A-m2 | — (new) | New. `.gitignore` gaps. |
| A-m3 | — (new) | New. No filter-repo readiness. |
| A-m4 | — (new) | New. Handbook PDFs as blobs; sequencing fix only. |
| B-M1 | — (new) | New. All 5 `uses:` tag-pinned; no Dependabot. |
| B-M2 | — (new) | New. Default write token on all 3 jobs. |
| B-m1 | — (new) | New. No `concurrency: cancel-in-progress`. |
| B-m2 | — (new) | New. No `paths:` filters; ~124 min docs-only burn (floor). |
| B-m3 | — (new) | New. Smoke-logs upload lacks `retention-days`. |
| B-m4 | Windows Pack 9 release.yml (audit's *other* angle) | NOT re-reported as new — Pack 6's delta (attestations, provenance, tag discipline, SHA256SUMS.txt, draft-first, `.pdb`). Same missing file, different book's angle. |
| B-m5 | — (new) | New. `package-windows.ps1` has no platform guard. |
| B-m6 | D11 / S-3 (morning) | DELTA-G-01 — same gap, `pull_request` half; fix is S-3's fix. |
| C-01 | — (new) | New. Mixed merge shapes; revert unrecorded; "all squash" claim false (also DELTA-G-02). |
| C-02 | — (new) | New. PR #33 merged while `draft: true` (Glenn-side check, no PR plan). |
| C-03 | — (new) | New. Bisect readiness; known-skip `c14e19b`. |
| C-04 | — (new) | New. Stale worktrees/branches inventory; zero bleed. |
| C-05 | — (new) | New. No CODEOWNERS/PR template/CONTRIBUTING.md. |
| C-06 | — (new, DECISION) | New as a repo gap: Rules 9–12 absent from the repo. |
| — | D1 (link-level isolation) | DELTA-G-01? No — D1 is unchanged; the morning D1 fix's test scope is the only D1-adjacent item here and it is verified (see §1 DELTA list: the `test_core_isolation_no_gui_includes_or_gui_links` test's header sweep does not include `src/*.cpp` — recorded as a test-scope note, not a finding). |
| — | D3/D4/D6/D8/D11 | Not re-reported (morning); D6 addition recorded (no pip-install step exists); D11's `pull_request` half is DELTA-G-01. |
| — | QA-M12 (main unprotected) | Not re-reported; Pack 8 delta is rulesets-as-enforcement (see §4 scope notes). |
| — | S-1 (ASAN CI job) | Not re-reported; Pack 6/7 additions recorded (§3.9: ASAN job belongs in CI, not in `release.yml`'s smoke step). |
| — | Oboe D5 / Windows D1 / Gradle D6 (signing) | DECISION, not a finding — signing stays undecided (§8). |
| — | Q-08 (AI-brain key plaintext) | Not re-reported; A-m2 covers only the `.gitignore` gap for `ai_brain_secrets.json`. |
| — | Handbook "all wave merges were squash-merges" | DELTA-G-02 — false for TCS (see C-01). |
| — | "pytest" references in the handbook | DELTA-G-03 — the suite is `unittest`, not pytest. |
| — | `tcs_core_isolation at CMakeLists.txt:121` | DELTA-G-04 — it is at `:184`. |
| — | `Start_*.bat` in the TCS book | DELTA-G-05 — hub ground, not TCS. |

**Fully-new count: 14 MINORs** (A-m1, A-m2, A-m3, A-m4, B-m1, B-m2, B-m3, B-m4, B-m5, C-01, C-02, C-03, C-04, C-05). Plus 3 MAJORs (all new) and 1 DECISION (C-06, Rules 9–12). **Grand total: 3 MAJOR, 15 MINOR, 1 DECISION, 5 DELTAs.**

## 6. Index of findings

| ID | Severity | Title | Section |
|---|---|---|---|
| A-M1 | MAJOR | Zero secret-leak defense at any layer on a public repo | §2 |
| A-m1 | MINOR | No `.gitattributes` | §2 |
| A-m2 | MINOR | `.gitignore` gaps | §2 |
| A-m3 | MINOR | No filter-repo readiness: tool absent, no documented procedure | §2 |
| A-m4 | MINOR | 9 handbook PDFs (~15.2 MB) tracked as blobs; 8 of 9 only on unmerged docs PRs | §2 |
| B-M1 | MAJOR | All five `uses:` tag-pinned; no SHA pins, no Dependabot | §3 |
| B-M2 | MAJOR | No `permissions:` block — default write `GITHUB_TOKEN` on all 3 jobs | §3 |
| B-m1 | MINOR | No `concurrency: cancel-in-progress` | §3 |
| B-m2 | MINOR | No `paths:` filters — docs-only pushes trigger full builds (~124 min floor) | §3 |
| B-m3 | MINOR | Smoke-logs upload lacks `retention-days` (90-day default) | §3 |
| B-m4 | MINOR | No `release.yml` — no provenance, no SHA256SUMS.txt, no draft-first, no `--verify-tag`, no smoke gate, no `.pdb` | §3 |
| B-m5 | MINOR | `package-windows.ps1` has no platform guard; backslash literals assume Windows | §3 |
| B-m6 | MINOR | `pull_request: branches: [main]` on both workflows — non-main-base PRs get no CI | §3 |
| C-01 | MINOR | Mixed merge shapes (40 true merges + 1 squash #33); revert procedure unrecorded | §4 |
| C-02 | MINOR | PR #33 merged while the API still reports `draft: true` | §4 |
| C-03 | MINOR | Bisect: Python ready, C++ slow, no wrapper, known-skip `c14e19b` | §4 |
| C-04 | MINOR | 7 stale worktrees + 8 stale local branches inventoried; zero bleed in live branches | §4 |
| C-05 | MINOR | No CODEOWNERS, no PR template, no CONTRIBUTING.md; bodies lack verification + CI links | §4 |
| C-06 | DECISION | Rules 9–12 absent from the repo | §4 |

## 7. PR grouping (suggested order)

All plans are **drafts only** — no branches created, no PRs opened, nothing merged. Order is by dependency (what gates what), not by severity.

1. **P-A2 — `.gitattributes` + `.gitignore` (A-m1 + A-m2). Committable-from-here.** First: it gates the 8 handbook-PDF docs PRs (#23, #30–32, #35–38) — land it before any of them merge, so the PDFs enter main already covered by `*.pdf binary`. Zero renormalize churn required (acceptance: `git ls-files --eol` unchanged). Draft `.gitattributes` in §2.
2. **C-06 + C-08 + C-01 — `docs/LOOP_RULES.md` + revert table (C-06, C-08, C-01). Committable-from-here.** Docs-only; a single new file plus a one-line link in `docs/SHARED_BRIEF.md`. Records Rules 9–12, the corrected lifecycle, and the merge-shape table. Do this early — every later PR in the list follows its lifecycle.
3. **P-A1 — leak gate (A-M1). Committable-from-here** (CI step in the same PR is DRAFT-FOR-GLENN). Port `tools/leak_scan.py` + `.githooks/pre-commit` + README activation. The CI job half goes into the B-P1 Glenn patch.
4. **C-03 — bisect wrapper + doc (C-03). Committable-from-here.** `tools/bisect-python.sh` + doc section. Small, independent.
5. **C-05 — CODEOWNERS + PR template (C-05). Committable-from-here, presumed — verify token scope first** with a no-op tree call (the 30 Nov 404 was verified only for `.github/workflows/*`); if it 404s, the plan becomes DRAFT-FOR-GLENN with identical contents.
6. **B-P2 — package-script portability guard (B-m5). Committable-from-here** (file edit, not a workflow file) — but the track recommends batching the *decision* with B-P1 since the guard's value is tied to the workflow caller.
7. **B-P1 — combined workflow hardening (B-M1 + B-M2 + B-m1 + B-m2 + B-m3 + B-m6). DRAFT-FOR-GLENN.** One Glenn-applied patch covering both workflow files + `dependabot.yml`. Needs **Decision D1** (SHA vs tags) first — do not silently pick SHA inside the PR.
8. **B-P3 — `release.yml` (B-m4). DRAFT-FOR-GLENN.** Needs **Decision D2** (release.yml adoption — which repo first) + the signing decision before applying. Draft workflow in §3.
9. **P-A3 — enable Secret Scanning + Push Protection (A-M1, server-side). Glenn-applies** (Settings UI). No code.
10. **P-A4 — filter-repo runbook (A-m3). Committable-from-here** (docs-only). Can land any time; do it before the emergency, not during it.
11. **C-04 — worktree/branch cleanup (C-04). No PR — local commands.** Run after the audit tracks are delivered; `dev/v1.4–v1.7` are Glenn's call.
12. **C-02 — PR #33 draft-merged anomaly. No PR — Glenn-side check** of the PR timeline in the web UI.

## 8. Decisions for Glenn

| # | Decision | Options / recommendation | Blocks |
|---|---|---|---|
| D1 | SHA pinning vs tags (B-M1) | **SHA (book) vs tags (status quo).** Honest cost of SHAs: every bump is a workflow-file edit this VM cannot push and no Dependabot exists to automate — Glenn hand-applies every bump until `dependabot.yml` lands. Cost of staying on tags: the tag-move risk the book names. **Recommendation:** decide before B-P1 is built; do not silently pick SHA inside a PR. | B-P1 |
| D2 | `release.yml` adoption (B-m4) | **Adopt** (draft in §3, needs no new tooling) vs **defer** (keep manual releases). The draft adds provenance, SHA256SUMS.txt, draft-first, `--verify-tag`, and a pre-publish smoke gate. **Recommendation:** adopt; it is the cheapest structural fix in this lens. | B-P3 |
| D3 | Rulesets scope (Pack 8) | **Adopt minimal ruleset** (block force-push + block deletion + require PR-head status checks; explicitly skip "require branches to be up to date"; do NOT require main green — main CI is informational only) vs **stay unprotected** (QA-M12). Without it, CODEOWNERS (C-05) is documentation, not enforcement. **Recommendation:** adopt the minimal set; it makes the existing discipline binding without slowing the wave. | C-05 (enforcement half) |
| D5 | `.gitattributes` order | **TCS first** (P-A2) vs vault/overlay first (vault D4). **Recommendation:** TCS first — the 8 unmerged handbook PDFs are the immediate trigger, and P-A2 is committable-from-here today. | P-A2, docs PRs #23/#30–32/#35–38 |
| D6 | Composite vs reusable workflows (Pack 7) | **Composite action vs reusable workflow vs do nothing.** The book names the trade-off; no duplication exists in the repo today that forces it (the two workflows share no steps beyond checkout — the rest is genuinely per-OS). **Recommendation:** do nothing until a third workflow or a shared step appears; record the decision so it is not re-audited. | — |
| Signing | Code signing route | **Azure Trusted Signing (~$10/mo, OIDC, instant SmartScreen rep) vs SignPath free for OSS vs staying unsigned.** Still undecided (Windows D1 / Gradle D6). Blocks WinSparkle/Velopack and any `release.yml` signing step. **Recorded as a DECISION, not a finding.** | B-P3 (signing step) |
| `.pdb` storage | Debug-symbols archive | **Private asset vs separate repo vs none.** No `.pdb` archive exists for the shipped exe; a production crash stack cannot be de-obfuscated. **Recommendation:** decide alongside D2; the `release.yml` draft deliberately omits `.pdb` archiving until this lands. | B-P3 |
| B-m2 filter precision | `paths:` filter shape | **Exclude handbook/blueprint paths only** vs broader docs exclusion. Packaged docs (`README.md`, `docs/GHOST_KNOWNLEDGE.md`, `docs/PLUGIN_LINKS.md`) must still trigger windows-build or the D9 packaging gate goes untested. **Recommendation:** exclude `docs/handbooks/**` + `docs/blueprints/**` only. | B-P1 |
| C-01 merge shape | One merge shape going forward | **True merge commits (current practice, 40/41) vs squash (book's recommendation, 1 PR = 1 SHA, trivial revert/bisect).** Switching is a one-line loop-rule change, not a code change. **Recommendation:** record the decision in `docs/LOOP_RULES.md` with C-06; until decided, the shape table (not an assumption) is the source of truth. | C-01 |
| R12 scope | Minutes-cap rule text | **Adopt the drafted Rule 12** (2,000 min/month governs matrix size, `fail-fast`, new workflow legs; one OS per workflow unless the OS genuinely matters; docs-only pushes skip builds; stale runs cancelled). **Recommendation:** adopt verbatim with C-06. | C-06 |
| `.ps1` line endings | `eol=lf` vs `eol=crlf` | **LF (draft)** vs CRLF (handbook template). The 3 `.ps1` files are uniformly LF today; pwsh accepts LF. **Recommendation:** LF as drafted; if Glenn prefers CRLF for native-Windows-editor consistency, that is a one-line change plus a 3-file renormalize. | P-A2 |

## 9. Checked and clean (verified, not assumed)

1. **Script injection:** 0 `${{ }}` hits anywhere in either workflow — not just no raw interpolation inside `run:` blocks, but no expression at all. Re-verified clean on `3b6f84c`.
2. **`pull_request_target`:** absent. **`continue-on-error` / `|| true` / `::set-output`:** absent in workflows + `scripts/`. (`$GITHUB_OUTPUT` also unused — no workflow passes outputs between steps, which is fine.)
3. **Runner pins:** `windows-2022`, `macos-15`, `ubuntu-22.04` — all explicit, all correct. No `windows-latest` anywhere.
4. **Retention:** `retention-days: 14` on the release zip (handbook-compliant, 7–14). **`if: always()`** on smoke-logs upload. **`workflow_dispatch`** present on cross-platform (`:4`).
5. **Portability:** no awk/sed/strtonum anywhere; `$ErrorActionPreference = "Stop"` in both `.ps1` scripts; the one pipe (`Tee-Object`, `windows-build.yml:26`) is `$LASTEXITCODE`-guarded; no bash-isms in pwsh-default steps; `pathlib` already used in the MCP compile step. `scripts/test-windows-smoke.ps1` also clean (mutex-serialised smoke runs, explicit exit-code check).
6. **actionlint 1.7.7:** exit 0, zero findings. **zizmor 1.33.1** (pip-installed read-only): 18 findings, 12 shown — 5 `error[unpinned-uses]`, 3 `warning[artipacked]`, 4 `warning[excessive-permissions]`; no template-injection or pwn-request flags; no false positives among the shown findings. The other 6 are default suppressions, not inspected individually.
7. **Book SHAs:** the three printed SHAs are real (re-confirmed for checkout v4.2.2 = `11bd7190…` during §3 resolution). **Tag hygiene:** tag list is clean SemVer (`v1.9.0`–`v2.3.0`), no stray loose tags.
8. **History secret scan: 0 hits** (see §2 observations — 776 text blobs scanned, 9 patterns; limits stated there).
9. **No live CRLF problem:** 127/127 text files LF in index and working tree; 0 CRLF anywhere. No `.sh`, no shebangs, `.py` files mode 100644.
10. **No bleed in live branches:** #29 branch = exactly 4 commits, 11 files, all render/threadpool scope; docs branches #23/#37 = 1 commit, 2 files each.
11. **Merge-history shape:** all 40 merges on main are true 2-parent merge commits except #33 (single-parent squash). No `rebase --onto` repair needed anywhere.
12. **Submodule contents:** JUCE (`d60b7a7`) and tracktion_engine (`c629312`) are gitlinks; their trees were not line-ending- or secret-scanned (third-party, not TCS-authored) — recorded as scope, not a gap.

## 10. Limitations

1. **Read-only audit — no build run, no app/device test, no branches, no PRs.** All findings are source-level or live-GitHub-state; nothing was compiled, nothing was executed on a device.
2. **Python suite count:** 113 tests OK on `3b6f84c` (coordinator re-ran live from the audit worktree; Track C timed 22.7 s with `-B`).
3. **Main CI at `3b6f84c` was still `in_progress` at last check (~07:25Z).** Do not cite `3b6f84c` as a `good` bisect endpoint until its runs conclude success. `c14e19b` is the only verified-broken main head in the wave era.
4. **History scan limits (stated in §2):** binary blobs unscanned (PDF text streams not extracted, `.pyc` not decompiled); submodule contents unscanned; bare prefix-less tokens wouldn't match the 9 patterns; the pre-flip check itself cannot be re-verified — no record of it survives.
5. **zizmor run (Track B):** 18 findings total, 12 shown. The other 6 are default suppressions, not inspected individually. Tooling (zizmor 1.33.1 pip-installed read-only; actionlint 1.7.7 release tarball, scratch dir deleted after) was installed only in this audit's worktree, not in the repo.
6. **Minutes burn (B-m2):** ~124 min is a floor for one ~90-minute window (10 docs-only runs of the last 20), not a full-month audit. The true monthly burn is higher.
7. **Concurrency waste (B-m1):** the mechanism (no cancellation possible) is VERIFIED; the wasted-minutes quantity is INFERRED — `gh run list` does not attribute minutes to cancelled-vs-completed runs.
8. **PR #33 anomaly (C-02):** the API alone cannot distinguish a web-UI admin merge from a reporting quirk. Needs a Glenn-side look at the PR timeline.
9. **B-P1's `dependabot.yml`:** pushability from this VM is untested — the 30 Nov 404 was verified only for `.github/workflows/*`. Try from here first; if it 404s, include it in Glenn's patch. Same caveat for C-05's `.github/` files.
10. **Token-scope boundary:** every plan touching `.github/workflows/*` is marked **DRAFT-FOR-GLENN** and includes exact file content — no workflow file was written, edited, or pushed from this VM.
11. **When the reconciliation PRs merge, both the morning verdicts and these 18 findings need re-verification against the new head.** This report is a snapshot of `3b6f84c`, not a standing verdict.
