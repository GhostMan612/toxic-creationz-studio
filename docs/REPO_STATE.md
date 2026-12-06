# Toxic Creationz Studio — repo state snapshot (6 Dec 2026)

Generated from **live** GitHub state on 6 Dec 2026 (`gh api` / `gh pr list`), not from memory. Main SHA and PR list were read live at snapshot time; audit/decisions lines cite the audit reports on file in `~/workspace/`.

## Head

- **Repo:** `GhostMan612/toxic-creationz-studio` (public)
- **Main:** `f60e30ed697f755727edd8632ef62df9bf0832dd`
- **Main head commit:** Merge pull request #40 — `fix(build): add RenderProgressWindow.cpp to TCS_OWN_CXX_SOURCES + sync test (audit D-DELTA-1)`
- **Default branch:** `main`

## Open pull requests — 11, all DRAFT, all docs-only handbooks

| # | Title | Head branch | Mergeable |
|---|---|---|---|
| 42 | docs(handbooks): MCP Tool Bridges & Multi-Agent 10-Pack Masterbook | `docs/handbooks-mcp-tool-bridges-multiagent-10pack-2026-12-04` | MERGEABLE |
| 41 | docs(handbooks): add OSS Licensing / Compliance / SBOM 10-Pack Masterbook (v1.1 Patched) | `docs/handbooks-oss-licensing-compliance-sbom-10pack-2026-12-04` | MERGEABLE |
| 39 | docs(handbooks): add C++/JUCE Audio 10-Pack Masterbook | `docs/handbooks-cpp-juce-10pack-2026-12-04` | MERGEABLE |
| 38 | docs(handbooks): add Testing / QA 10-Pack Masterbook (v1.2 Patched) | `docs/handbooks-testing-qa-10pack-2026-12-04` | MERGEABLE |
| 37 | docs(handbooks): add Git / CI-CD 10-Pack Masterbook | `docs/handbooks-git-cicd-10pack-2026-12-04` | MERGEABLE |
| 36 | docs(handbooks): add Python API 10-Pack Masterbook | `docs/handbooks-python-api-10pack-2026-12-04` | MERGEABLE |
| 35 | docs/handbooks: add Android Audio / Oboe / Whisper 10-Pack Masterbook | `docs/handbooks-audio-oboe-whisper-2026-12-04` | MERGEABLE |
| 32 | docs(handbooks): add TCS Tracktion Engine AI DAW 10-Pack Masterbook | `docs/handbooks-tcs-tracktion-ai-daw-2026-12-04` | UNKNOWN |
| 31 | docs(handbooks): add MCP Servers & Agent Orchestration 10-Pack Masterbook | `docs/handbooks-mcp-servers-2026-12-04` | UNKNOWN |
| 30 | docs(handbooks): add Performance Profiling 10-Pack Masterbook | `docs/handbooks-performance-profiling-2026-12-04` | UNKNOWN |
| 23 | docs(handbooks): add C++/JUCE master handbook, expanded 6-pack | `docs/handbooks-juce-expanded-2026-12-04` | UNKNOWN |

No open code PRs. All 11 open PRs are drafts; merge is Glenn's call. (This snapshot's own PR is not counted above — it was opened after the live listing.)

## Audit status — NOT RECONCILED

- **Expanded audit, 4 Dec 2026** (`~/workspace/toxic-creationz-audit-expanded-2026-12-04.md`, target main `a407e7b`): verdict **NOT RECONCILED — no green light**. 0 MAJOR, 19 MINOR + 3 delta verdicts in that lens. Morning baseline same day (`a407e7b` vs `41694fe`): 3 MAJOR + 28 MINOR, NOT RECONCILED.
- **A-M1 (VintageSampler UAF race) — verified FIXED at the sampler level** by the suspend protocol, NOT by the book's reload sequence — do not re-fix. (Settled in the TCS Tracktion Engine AI DAW handbook notes, 4 Dec 2026.)
- **A-M2 (per-block heap Strings on the audio thread) — status UNVERIFIED.** Pack 6 §6.4 of the TCS Tracktion handbook gives the detection method: drive `applyToBuffer()` with dummy buffers in a headless `tcs_core_isolation` test and count allocations.
- **D1 (isolation boundary) — CLOSED AS NARROWED** by PR #22 (merged as `a407e7b`): boundary is source-level, not link-level, enforced by `test_core_isolation_no_gui_includes_or_gui_links` in `mcp/test_mcp_server.py:1716` (suite 96 tests at that head; 114 Python tests OK at `f60e30e` per the Wave 5 delta track).
- **Wave 4 delta (5 Dec 2026, `f60e30e`) — NOT RECONCILED.** 1 new MAJOR (T1-01: the OSS v1.1 "fix" is wrong for JUCE — v1.1 says "JUCE/Tracktion GPLv3 vs. Commercial"; correct is JUCE 9.0.5 AGPL-3.0-only OR commercial, Tracktion GPL-3.0-or-later OR commercial) + 4 MINOR, 2 deltas. Report: `~/workspace/toxic-creationz-audit-wave4-delta-2026-12-04.md`.
- **Wave 5 delta (6 Dec 2026, `f60e30e`) — NOT RECONCILED.** 0 new MAJOR, 1 new MINOR (T5-01: the T2-01 plan has no persistence mechanism — a CI-run append vanishes with the ephemeral runner), 2 deltas. Report: `~/workspace/toxic-creationz-audit-wave5-delta-2026-12-04.md`.
- **No repo-specific audit reports landed for TCS in Wave 5** — the Wave 5 work for this repo is the v1.2 delta track above only. Do not invent any.

## Key open decisions for this repo

- **QA D15 (Glenn, 6 Dec 2026) — adopted.** One JSON file per run, `docs/qa/runs/<date>_<sha>.json`, v1.2 M15 fields verbatim, status enum `pass | fail | flaky | quarantined`. Overrides the Wave 5 reconciliation that had kept the T2-01 JSONL shape — the T2-01/T5-01 plan must be re-cut to one-file-per-run before it is built. See `docs/decisions/masterbook-closeout-2026-12-06.md`.
- **D7 — license election, UNDECIDED (Glenn's call).** Two separate elections, not one: JUCE AGPL-3.0-only vs commercial; Tracktion GPL-3.0-or-later vs commercial. No root LICENSE, NOTICE, or THIRD_PARTY_LICENSES in the repo (Batch C A-M2); no license-key, commercial-licence, or revenue-threshold record anywhere in the repo at `f60e30e` (zero grep hits). The OSS v1.1 book dropped "and license keys" from its tracking sentence — a wording loss in the book; TCS keeps tracking license keys anyway, per D7. AGPL §13 consequence from Batch C DELTA-A1 stands as an open qualified-review question for the loopback-only IPC surfaces (`127.0.0.1:9450`, Ollama `127.0.0.1:11450`).
- **TCS WO-040+ candidate pick — UNMADE (Glenn's call).** Candidates floated 1 Dec, none started: (1) editable 808 step-sequencer integration (`te::StepClip` + 16-step grid; Tr808DrumPlugin + 808 presets exist, sequencer UI does not — zero `StepClip` hits in `src/`); (2) thin LAN Web Companion for VO Booth / RPG Soundboard (Pack 9 companion pattern: schema gate + `callAsync` + localhost-only); (3) Android/Oboe APK shell (no coverage in the TCS Tracktion book or any set). Ghost chatbot tutorial bot (suggested 27 Nov 2026): Glenn chose "spec it as a work order first" — spec, not build.
- **Loudness split (from the TCS Tracktion book):** −14 LUFS / −1.0 dBTP streaming, −16 LUFS / −1.5 dBTP game SFX/VO.
- **Handbook caveats on file:** the C++/JUCE handbook targets JUCE 8 while TCS is on JUCE 9 — verify signatures against JUCE 9 headers. JUCE pin one patch behind 9.0.6 (`d60b7a7` → `654bdbc7` recommended, audit P5-03).

## Live catches (still open at `f60e30e`)

- **T2-01 (Wave 4, QA):** no versioned record of smoke-run results. `docs/qa/` does not exist; `docs/smoke-results.jsonl` does not exist; zero `GITHUB_SHA`/`github.sha` hits in `.github/`/`scripts/`; `scripts/test-windows-smoke.ps1` records only per-run logs + stdout lines. Gap still open.
- **T5-01 (Wave 5, MINOR):** the T2-01 plan's acceptance test cannot pass as written — the CI append is never committed back. Persistence mechanism is Glenn's call: (a) workflow commits the record back to the PR branch (recommended; workflow files are token-blocked from this VM), (b) record lives outside the repo, or (c) PR author appends locally. Now also re-cut to QA D15's one-file-per-run shape.
- **D-DELTA-1 — FIXED, merged as PR #40** (`RenderProgressWindow.cpp` added to `TCS_OWN_CXX_SOURCES` + sync test). Listed here as the most recent live catch closed.
- **T1-01 (Wave 4, MAJOR):** OSS v1.1 C1 wording wrong for JUCE (see Audit status above); fix is a docs correction + `docs/LICENSE-ELECTION.md` per Batch C P-A1, election itself pending D7.
- **T1-03 (Wave 4, MINOR, delta):** Trivy licence findings DO carry severity (AGPL-3.0 → CRITICAL, GPL-3.0/LGPL → HIGH) — the gate fails closed on the headline copyleft; do not copy `severity: "HIGH,CRITICAL"` with the book's comment.
- **No Catch2 target, no ASAN CI job** (D4/D5, unchanged): `TCS_ENABLE_ASAN` still OFF; the Pack 6 sheet's "makes headless Catch2 + ASAN CI possible" overstates — possible in principle, not existing.
- **Release gap:** v2.3.0 ships only the `.zip`, no `SHA256SUMS.txt` — add on next release (Git/CI-CD lens).
- **ASAN note:** ASAN/UBSAN catches A-M1-class UAF but NOT A-M2-class audio-thread allocations — an ASAN-green run must never be read as proof the allocation issue is fixed.

## Stack facts (for context)

- JUCE 9.0.5 (pin `d60b7a7`), Tracktion Engine (pin `c629312`), SoundTouch enabled in both targets (`CMakeLists.txt:155`, `:321`).
- Python MCP suite: 114 tests, OK at `f60e30e` (Wave 5 delta track, run live 6 Dec 2026).
- Public repo (approved to go public 18 Nov 2026). Local AI handbook loaded for TCS as bridge-transport lens only.
