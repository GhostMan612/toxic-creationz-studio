# Wave 5 v1.2 Delta Track — Toxic Creationz Studio

- **Repo:** GhostMan612/toxic-creationz-studio, worktree `~/workspace/toxic-audit-wave5-delta`, detached at main `f60e30e` (PR #40 merged — the -Werror list fix + sync test)
- **Date:** 2026-12-06
- **Book:** Testing & QA 10-Pack **v1.2** (notes `~/workspace/research_notes/qa-master-handbook-notes.md`, "Changelog — 10-pack v1.1 → v1.2"; draft PR #38, head `623762b`)
- **Method:** Read-only. No branches, commits, PRs, or merges. Single delta track against the v1.2 revision only — exactly one content change site. Track file: `~/workspace/toxic-verify/audit-wave5-delta/track-qa-v12.md`.
- **Python suite run live: 114 tests, OK** (from the worktree; matches the Wave 4 baseline — QA-lens baseline was 113 at `3b6f84c`; +1 test landed with PRs #28–#40).
- **Verdict: NOT RECONCILED — no green light.**

## Counts

| Category | Count |
|---|---|
| MAJOR (new) | 0 |
| MINOR (new) | 1 (T5-01) |
| DELTAs (verdict/plan changes on Wave 4 / QA-lens items) | 2 (DELTA-T5-A on T2-01's evidence; DELTA-T5-B on the T2-01 plan) |
| Verified-no-finding entries | 5 (C1, C3, C4, C5, C6/C7, C10 — see §3) |

Severity rule as briefed: MAJOR = user-data risk, legal/distribution risk, or a broken locked invariant; MINOR = everything else.

## Lead — T2-01 reconciliation: book path vs TCS plan path

The one place v1.2 touches live repo work is the QA-M15 device-result format, and it lands directly on the Wave 4 finding T2-01 (no versioned record of smoke-run results). **The gap itself is still open — say so plainly: nothing in v1.2 closes it, because closing it requires building the record, and nothing has been built.** What v1.2 does is specify the shape, and the shape diverges from the T2-01 plan in three places. Reconciled here, with reasons:

| Aspect | Book v1.2 | T2-01 plan (Wave 4) | **Reconciled (this track)** |
|---|---|---|---|
| Directory | `docs/qa/` | `docs/` | **`docs/qa/`** — adopt the book's directory for cross-repo consistency |
| Filename | `device_results.json` | `smoke-results.jsonl` | **`smoke-results.jsonl`** — TCS runs are Windows CI smoke runs, not device results; `device_results` would mislabel them. `device_model`/`android_api` → `runner` |
| File shape | Single accumulating `.json` | Append-only `.jsonl` | **JSONL kept** — CI cadence (multiple pushes/day, concurrent PRs) makes a single accumulating JSON a whole-file rewrite per run and a merge conflict on every concurrent append; JSONL appends are line-atomic and merge cleanly |
| Timestamp field | `timestamp_utc` | `timestamp` | **`timestamp_utc`** — adopt the book's name verbatim (closes D11's extension exactly) |
| Suite field | `suite_name` | `suite` | **`suite_name`** — adopt verbatim |
| Commit | `git_sha` | `git_sha` | `git_sha` (unchanged) |
| Status | `status` (enum unstated) | `pass` (bool) | **`status` with D15 enum `pass \| fail \| flaky \| quarantined`** — the book's field, the enum the book leaves unstated |
| Run counts | — | `runs`, `runs_passed` | Keep — the book has no run-count fields; the 5× batch needs them |
| Runner | `device_model` | `runner` | `runner` (the desktop analogue of `device_model`) |
| Measurements | `cold_start_ms`, `peak_rss_mb` | `null` until A-01/A-07 | `null` until A-01/A-07 (unchanged) |
| Schema version | — (none) | `schema_version: 1` | **Keep `schema_version`** — the book has none; an accumulating record that will evolve needs one |

Resulting TCS record: **`docs/qa/smoke-results.jsonl`**, one JSON line per smoke run: `{"schema_version":1, "timestamp_utc":"<UTC ISO-8601>", "suite_name":"windows-smoke", "git_sha":"<40-char>", "status":"pass|fail|flaky|quarantined", "runs":5, "runs_passed":5, "runner":"windows-2022", "cold_start_ms":null, "peak_rss_mb":null, "log_artifact":"windows-smoke-logs"}`.

**Field-list completeness — VERIFIED complete.** `git_sha` + `timestamp_utc` + `suite_name` + `runner` uniquely identify a run. Branch is redundant given the SHA (derivable). Run index within the 5× batch is covered by `runs`/`runs_passed`. Workflow run id is derivable from `git_sha` + `timestamp_utc`. No further field is missing once `runner` + the `status` enum + `schema_version` are added.

**T2-01 gap re-verified still open at `f60e30e`:** `docs/qa/` does not exist; `docs/smoke-results.jsonl` does not exist; `grep -rn "GITHUB_SHA|github.sha" .github/ scripts/` → zero hits; `scripts/test-windows-smoke.ps1` records only per-run logs + stdout lines (`[SMOKE_RUN]`, `[SMOKE_GATE]`); the C++ smoke blocks write test-audio WAVs only, no results record. **Do not mark T2-01 closed.**

---

## §1 — New finding

### T5-01 — MINOR, NEW — The T2-01 plan has no persistence mechanism; its acceptance test cannot pass as written

**VERIFIED (plan analysis against the repo's CI shape).** The T2-01 plan has the PS script append a line to the versioned JSONL during the CI run, with acceptance "(1) a CI run on the PR head appends exactly one line … with a 40-char git_sha equal to the PR head" and verification "`git show <head>:docs/smoke-results.jsonl | tail -1`". As written this cannot pass: the append modifies only the runner's ephemeral checkout; nothing commits the line back, so the line vanishes with the runner and `git show <head>` never sees it. The plan states "the plan needs no workflow edit (GITHUB_SHA is ambient)" — true for *reading* the SHA, not for *persisting* the record. The same defect applies to the book's single-file shape, worse (whole-file rewrite needs a commit-back too, plus merge conflicts on concurrent runs).

**Why MINOR:** a draft-plan defect, not a repo defect. Nothing is misrecorded today because nothing is recorded at all (T2-01's gap). It blocks the T2-01 plan from being built as written.

**Draft PR plan P-T5-01 (revised QA-M15-TCS plan — replaces the T2-01 plan, do not open a second PR):**
- **Scope:** record, don't measure. One new step + one new file; no C++ change, no smoke-harness change. Format per the reconciled table above (`docs/qa/smoke-results.jsonl`).
- **Files:** `scripts/test-windows-smoke.ps1` (append a JSON summary write, guarded on `$env:GITHUB_ACTIONS`, SHA from `$env:GITHUB_SHA`, timestamp from `[DateTime]::UtcNow`); new `docs/qa/smoke-results.jsonl` (append-only, versioned in-repo); `docs/SHARED_BRIEF.md` (one paragraph documenting the format and the retention rule). **Plus the persistence mechanism T2-01 omitted — pick one, Glenn's call:**
  - (a) **Recommended:** the workflow commits the JSONL back to the PR branch after the smoke step (bot identity, `permissions: contents: write` scoped to that step, commit message naming the run) — the only option under which the T2-01 acceptance test passes literally. **DRAFT-FOR-GLENN** (workflow files are token-blocked from this VM).
  - (b) The record lives outside the repo (job summary + artifact with extended retention) — durable, but no longer the in-repo record the book and T2-01 specify.
  - (c) The PR author appends the line locally after CI and commits it with the PR — manual, weak, and unauditable for main-branch runs.
  - If (a) is refused, T2-01's acceptance (1) must be rewritten to match whatever sink is chosen — do not leave the plan claiming a `git show` check it cannot satisfy.
- **Acceptance:** (1) a CI run on the PR head leaves exactly one new line in `docs/qa/smoke-results.jsonl` on that head, with a 40-char `git_sha` equal to the PR head, an ISO-8601 UTC `timestamp_utc`, and `suite_name == "windows-smoke"`; (2) a local `.\scripts\test-windows-smoke.ps1 -Runs 1` run does **not** modify the JSONL file; (3) a deliberately failing smoke run (e.g. temporarily broken assertion on a scratch branch — never on the PR head) appends a line with `"status":"fail"` and the run still fails the job; (4) smoke still 39/39 PASS × 5 runs; Python suite still 114 OK.
- **Verification:** `python3 -B -m unittest discover -s mcp -p "test_*.py"`; Windows CI run on the PR head, then `git show <head>:docs/qa/smoke-results.jsonl | tail -1` and confirm the SHA matches; `Select-String` the JSONL for a `timestamp_utc` field on every line.

---

## §2 — DELTAs (verdict/plan changes on Wave 4 / QA-lens items)

| ID | Item | Old verdict | New verdict (this track) |
|---|---|---|---|
| DELTA-T5-A | T2-01's evidence: "smoke logs uploaded with 14-day retention (windows-build.yml:38-44)" | Smoke-logs artifact expires after 14 days | **Citation corrected.** `retention-days: 14` is at `windows-build.yml:72`, on the **Upload Windows Release Zip** step (`ToxicCreationzStudio-win64`), not the smoke-logs upload. The smoke-logs upload step (`:36–43`, `windows-smoke-logs`, `if-no-files-found: ignore`) has NO `retention-days` → GitHub default **90 days**. The finding stands (no durable in-repo record; artifacts still expire) but the window is 90 days, not 14 — the urgency is lower than stated, the gap identical. |
| DELTA-T5-B | T2-01's plan: `docs/smoke-results.jsonl`, fields `timestamp`/`suite`/`pass` | Plan as written in Wave 4 | **Plan revised to the reconciled format** (lead table above): `docs/qa/smoke-results.jsonl`, book field names `timestamp_utc`/`suite_name`/`status` (D15 enum), JSONL shape kept, `schema_version` kept, `runner` for `device_model`. Plus the persistence mechanism from T5-01. The finding itself (T2-01) is unchanged and still open. |

No other Wave 4 or QA-lens finding changes verdict: QA-lens 6 MAJOR / 18 MINOR all stand as filed; Wave 4 T1-01/T1-02/T1-03/T1-04 all stand as filed; v1.2 touches none of them.

---

## §3 — Verified-no-finding / unchanged items

- **C1 — QA-M14 callout: UNCHANGED in v1.2.** The diff shows the M14 callout as context only (byte-identical to v1.1). Wave 4's verdicts stand: Android surface absent; desktop analogue sound (WO-039 smoke block `src/Main.cpp:5806-6173`, `applyLayoutState` idempotent). **No DELTA.**
- **C3 — Typographic re-flow only.** The Pack 9 p.1 footer line gains a trailing space. No content change. **No finding.**
- **C4 — 24-hour quarantine SLA: PARTIALLY RESTORED, no DELTA.** The 24h number is back only as the last line of the revised QA-M15 callout ("Fix or quarantine flakes within 24 h." — diff-confirmed). The standalone "Quarantine Policy (Zero Broken Windows)" callout is NOT restored — `Zero Broken Windows` and `Quarantine Policy` have **0 hits** in the v1.2 extraction. D13 is unchanged: still the authority for red builds generally; the book now corroborates the 24h number for flakes specifically (D16). No conflict with the repo — no flake policy anywhere (sole `quarantine` hit is the VST3 scan-thread mechanism, `src/MainComponent.cpp:2022`). Pack 3 §3.2 ("quarantine with an issue link and SLA", no number) is unchanged and consistent with the M15 callout's number.
- **C5 — Test-data builders: STILL DROPPED, no DELTA.** 0 hits for "test-data builders" in the v1.2 extraction; repo re-verified: no `make_*` helpers, no fixtures in the 2,073-line test file. D14 stands as standing practice.
- **C6/C7 — Still wrong, no DELTA.** All 5 `uses:` lines still `@v4`, 0 SHA-pinned (cross-platform-build.yml:15,:32; windows-build.yml:17,:38,:68) — cross-reference only: Git/CI-CD lens B-M1, QA-lens C-09. Coverage tooling still absent — sole `coverage` hit is the comment at `mcp/test_mcp_server.py:1793` — cross-reference only: QA-lens C-05.
- **C10 — Title overstates the patch: VERIFIED, confined to the PDF metadata; no repo finding.** `pdfinfo` confirms Title `Testing & QA Master — Complete 10-Pack Masterbook (v1.2 Patched: Full QA-M14/QA-M15)`; `v1.2`/`Patched` have **0 hits** in the body extraction — the overstatement lives only in the metadata, and only M15 changed. The PR #38 title is already `docs(handbooks): add Testing / QA 10-Pack Masterbook (v1.2 Patched)` — it does NOT repeat the overstatement, and the notes' placement advice is already satisfied. The notes already record C10. The PDF title itself can only be fixed by a v1.3 re-issue at source, not from here. **No finding, no plan.**
- **C8/C9 — Everything else unchanged.** The diff is one hunk + one footer line (26 lines total, matching the notes); the Pack 10 20-row decoder, both CI templates, Packs 1–8, and the v1 corrections (TQ-M1, TQ-M12, TQ-M13, TQ-M15) are untouched. **No DELTA.**

---

## §4 — Decisions (not findings)

### D15 — Adopt the v1.2 QA-M15 format exactly as printed, or keep D11's one-file-per-run shape? — ANSWERED for TCS

Adopt the v1.2 **field list** verbatim (with `runner` substituted for `device_model`/`android_api` and `schema_version` added), keep the **JSONL** shape under `docs/qa/`, `status` enum `pass | fail | flaky | quarantined`. The single-file shape is fine for one-device/few-runs cadence (LexiForge) but wrong for TCS's CI cadence (multiple pushes/day, concurrent PRs — whole-file rewrites + merge conflicts). Recorded in the reconciled table above; the T2-01 plan is revised to match (DELTA-T5-B).

### D16 — Can the book now be cited for the 24h number? — YES, for flakes only

v1.2 restores the 24h SLA only inside the QA-M15 callout ("Fix or quarantine flakes within 24 h") — for flakes, in the device-result context. The standalone Quarantine Policy callout is still gone, and D13 (workspace rule) remains the authority for red builds generally. Cite the book for the 24h **flake** SLA only; do not claim the book restored the Quarantine Policy — it did not.

### D17 — Delta track for the v1.2 lens (not a full re-audit) — THIS TRACK

One content change site (the QA-M15 callout); everything else byte-identical to v1.1. Scope as briefed: verify the revised M15 format against the device-result gap (storage path + timestamp + suite name now specified; single-file shape vs D11), record C4 as partially restored (24h back for flakes only), carry C5 (test-data builders) forward as standing practice, and note C10 (title overstates the patch). v1/v1.1 findings stand as filed.

### D13 — 24-hour quarantine SLA as a workspace rule — UNCHANGED

Still the authority for red builds generally. The v1.2 restoration (flakes only) does not change its scope; D16 governs citation.

### D14 — Test-data builders as standing practice — UNCHANGED

Still dropped from the book (C5); the pattern is sound and applies the next time a TCS test grows a shared fixture — today there is none large enough to justify converting.

### D7 — License-key tracking kept — UNCHANGED

OSS v1 lens, not touched by this wave. TCS keeps tracking license keys anyway; the v1.1 wording drop changes nothing.

---

## §5 — PR grouping (all drafts)

Suggested order: **P-T5-01** (revised QA-M15-TCS plan — the only build in this track; the PS-script + JSONL + docs half is buildable here, the commit-back workflow half is DRAFT-FOR-GLENN). D13/D14/D15/D16 are Glenn's-call decisions/rules, not builds. No other v1.2 item produces a build: C1/C3/C10 need no code, C4/C5 are decisions, C6/C7 are already-filed cross-references (B-M1/C-09/C-05).

## §6 — Limitations

- The v1.2 PDF itself was not re-extracted in this track; the v1.1→v1.2 diff (`~/workspace/research_notes/qa-v12-diff/v11-v12.diff`, 26 lines) and `pdfinfo` output are the sources for the change-site claim, as recorded in the notes. The diff was read in full and matches the notes' account line for line.
- No build run, no device test; no live CI run (the commit-back mechanism in T5-01 can only be proven by a real workflow run on a PR head — that is the plan's acceptance test, not this track's).
- No legal conclusions anywhere. INFERRED items: none new in this track — every claim above rests on a read of the diff, the PDF metadata, or the worktree at `f60e30e`.
- `~/MEMORY.md` changed externally during this track (LexiForge/Pathfinder edits from other threads, unrelated to TCS) — ignored, no effect on findings.
