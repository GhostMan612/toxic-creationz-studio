# Toxic Creationz Studio — repo state snapshot (8 Dec 2026)

Generated from **live** GitHub state on 8 Dec 2026 (`gh api` / `gh pr checks`), not from memory. Main SHA and PR list were read live at snapshot time; audit/decisions lines cite the audit reports on file in `~/workspace/`.

## Head

- **Repo:** `GhostMan612/toxic-creationz-studio` (public)
- **Main:** `5d679c19d48e11bd3c38e979fa5180e1e08f93e5`
- **Main head commit:** docs(handbooks): place Godot 4 Cheat Sheets (4-Pack) v1.1 (#55)
- **Default branch:** `main`

## Merged during this run (8 Dec 2026, merge coordinator, parallel)

- **#53** — docs(state): REPO_STATE 2026-12-07 + live-state index — merged 02:09 CST as `97bf8ef`. `docs/state/` (19 files: REPO_STATE-2026-12-07, live-state index README, REA passes 1–2, reconciliations, spec pack snapshot, sweep, 11 audit files) is now on main. The fresh snapshot in `docs/state/REPO_STATE-2026-12-07.md` is the base this file refreshes from.
- **#55** — docs(handbooks): place Godot 4 Cheat Sheets (4-Pack) v1.1 — merged 02:12 CST as `5d679c1`. Handbook library is now **14 sets**.

Main history now: `5d679c1` (#55) ← `97bf8ef` (#53) ← `59b5e1f` (#52) ← `6d2ef96` (#51) ← `d2131a5` (#42).

## Open pull requests — 5, all DRAFT

| # | Title | Head branch | Head | CI (as observed 8 Dec ~02:30 CST) | Mergeable |
|---|---|---|---|---|---|
| 54 | feat(splash): JUCE startup splash screen (dark chassis, wordmark, timed dismiss) | `feature/juce-splash-screen` | `04f77a3` | all 3 pending (new head) | MERGEABLE |
| 56 | docs(handbooks): place TypeScript MCP Servers, Zod Schemas & Local Tool Bridges (10-Pack) v1.1 | `docs/handbooks-typescript-mcp-2026-12-08` | `8db64bb` | all 3 pass on old head | CONFLICTING (rebase after #55) |
| 57 | docs(handbooks): place Media Processing & FFmpeg Cheat Sheets (4-Pack) v1.1 | `docs/handbooks-ffmpeg-2026-12-08` | `15947ba` | all 3 pass on old head | CONFLICTING (rebase after #55) |
| 58 | docs(handbooks): OSS Licensing v1.1 -> v1.2 (SDXL row; C1/C3 errata kept) | `docs/handbooks-oss-licensing-v1.2-2026-12-08` | `ca6b190` | all 3 pass | MERGEABLE |
| 59 | docs(cognitive-root): add soul/intent/memory/brain repo-root files | `docs/cognitive-root-2026-12-08` | `cd4ba38` | all 3 pending | MERGEABLE |

- **#54 note:** was RED on all 3 legs on `fae1c21` — `src/SplashScreenComponent.cpp:94` error C2662 (`removeFromTop` on a `const juce::Rectangle<float>`). Fixed on the branch as `04f77a3` ("fix(splash): drop const on bounds so removeFromTop compiles"); CI re-running on the new head. Laptop gate still owed after merge: Windows cold-start check (splash first, 700 ms minimum, 5 s animation cap, MainWindow deferred). Logo design is a separate task — `SplashScreenComponent::drawLogoMark()` draws nothing today.
- **#56/#57 note:** green on their heads but CONFLICTING after #55 merged (all four handbook branches touch `docs/handbooks/README.md`). Rebase one at a time onto latest main, same UNION pattern as the #36–#42 queue; merge in order #56 → #57 → #58 (or Glenn's order), re-checking mergeable after each merge.
- **#58 note:** OSS v1.2 = exactly one content site (SDXL / Open RAIL++-M row, Pack 3). C1 + C3 are STILL WRONG in v1.2 (verified in extraction: lines 390/401, 518–519); the v1.1 README errata are kept verbatim. Do not cite v1.2 as the fix — a Drive rebuild is still owed.
- **#59 note:** new in this run (opened 8 Dec 02:17 CST) — soul/intent/memory/brain root files. Docs-only, CI pending at snapshot time.

No open code PRs other than #54. All 5 open PRs are drafts; merge only under the standing green+clean rule (CI verified green on the PR head AND MERGEABLE/CLEAN; mark drafts ready first; squash-merge; prune only after confirming the merge, as a separate step).

## Handbook library — 14 sets on main

The 13 sets from the 7 Dec snapshot (Windows Packaging, TCS Tracktion, C++/JUCE Expanded, Performance Profiling, MCP Servers, Android Audio/Oboe/Whisper, Python API, Git/CI-CD, Testing/QA v1.2, C++/JUCE Audio, OSS Licensing/SBOM v1.1, MCP Tool Bridges & Multi-Agent, On-Device AI & Local LLMs) **plus Godot 4 Cheat Sheets (4-Pack) v1.1** (`godot_4_complete_masterbook_v1_1.pdf`, 867,201 B, SHA-256 `df22900f…`, 14 pp — #55). Fit real but thin (GameForgeComponent/WO-024 `audio_manifest.json` export; engine-side reference, NOT the TC-16 domain book). In flight: TypeScript MCP v1.1 (#56), Media/FFmpeg v1.1 (#57), OSS v1.2 (#58). No re-place needed for Local AI or QA (Drive copies byte-identical to placed copies; no corrected Drive version exists).

## Audit status — Wave 1 merged; Waves 2–3 unbuilt; spec pack Wave 2 section landed

- **Expanded audit, 4 Dec 2026** (`~/workspace/toxic-creationz-audit-expanded-2026-12-04.md`, target main `a407e7b`): verdict **NOT RECONCILED — no green light**. Morning baseline same day (`a407e7b` vs `41694fe`): 3 MAJOR + 28 MINOR, NOT RECONCILED.
- **Wave 1 (recon6) — MERGED.** PRs #44–#50 (AUTH, EXPORT, KEYS-SSRF, PYHARD-A, CPP-SAFETY, DOCS-1, TESTS-A) all on main. The `tcs_tests` Catch2 suite exists on main (`CMakeLists.txt:15`, `:438–451` Catch2 v3.9.1 commit `644821ce…`, `:453` `enable_testing()`, `:509` `catch_discover_tests`) — but **no workflow runs it yet** (no ctest step; cross-platform CI builds only `tcs_core_isolation AIDAW`). The A-M2 detection test has never executed anywhere.
- **A-M1 (VintageSampler UAF race) — verified FIXED at the sampler level** by the suspend protocol, NOT by the book's reload sequence — do not re-fix. (Settled in the TCS Tracktion Engine AI DAW handbook notes, 4 Dec 2026.)
- **A-M2 (per-block heap Strings on the audio thread) — status UNVERIFIED.** The detection test exists (`tests/TcsDspTests.cpp`, scoped global `operator new` counter, 17 plugins × 100 blocks at 128 samples, assert 0 allocs). It needs the ctest step (spec W2-1) before any verdict.
- **D1 (isolation boundary) — CLOSED AS NARROWED** by PR #22 (merged as `a407e7b`): boundary is source-level, not link-level, enforced by `test_core_isolation_no_gui_includes_or_gui_links` in `mcp/test_mcp_server.py:1716`.
- **Spec pack — Wave 2 section appended 8 Dec 2026** (`~/workspace/toxic-creationz-reconciliation-local-model-specs-2026-12-04.md`, now 537 lines, specs W2-1…W2-14): ctest step + `linux-sanitizers` job for merged `tcs_tests`, ASAN job status, pip-install status, B-P1 combined workflow hardening, `release.yml`, D15 commit-back, LICENSE.txt half of B-LICENSING (blocked on D7), P-A6 license gate, O-m1 Android CI job, QA-K workflow half, W-05 clean-PATH smoke + /MT-vs-/MD, decision-gated index, device-side procedures. Action SHAs re-resolved live 8 Dec 2026 (checkout v4.2.2 `11bd7190…`, sbom-action v0.24.4 `dfcb83b9…`, trivy-action v0.36.0 `ed142fd0…`).
- **Wave 4 delta (5 Dec 2026, `f60e30e`) — NOT RECONCILED.** 1 new MAJOR (T1-01: the OSS v1.1 "fix" is wrong for JUCE — correct is JUCE 9.0.5 AGPL-3.0-only OR commercial, Tracktion GPL-3.0-or-later OR commercial) + 4 MINOR, 2 deltas. The JUCE/Tracktion license correction landed on main with #41 (`02fc69b`); the book v1.1 OVERCORRECTS (right for Tracktion, wrong for JUCE) and v1.2 does not fix it.
- **Wave 5 delta (6 Dec 2026, `f60e30e`) — NOT RECONCILED.** 0 new MAJOR, 1 new MINOR (T5-01: the T2-01 plan has no persistence mechanism — a CI-run append vanishes with the ephemeral runner), 2 deltas.
- **REA passes 1–2 — DONE, research only, nothing copied.** Reports in `docs/state/rea/` (placed by #53). TCS has NO license (GitHub API `license: null`, `/license` 404, no LICENSE file) — REA auto-copy is BLOCKED until Glenn names a license, even for the two would-be-copyable candidates (Spleeter MIT, sfizz BSD-2-Clause).

## Key open decisions for this repo

- **QA D15 (Glenn, 6 Dec 2026) — adopted.** One JSON file per run, `docs/qa/runs/<date>_<sha>.json`, v1.2 M15 fields verbatim, status enum `pass | fail | flaky | quarantined`. Overrides the Wave 5 JSONL shape. See `docs/decisions/masterbook-closeout-2026-12-06.md`. The T2-01/T5-01 plan must be re-cut to this shape before it is built; the commit-back workflow half is spec W2-7 (Glenn-applied).
- **D7 — license election, UNDECIDED (Glenn's call).** Two separate elections, not one: JUCE AGPL-3.0-only vs commercial; Tracktion GPL-3.0-or-later vs commercial. No root LICENSE, NOTICE, or THIRD_PARTY_LICENSES in the repo; no license-key, commercial-licence, or revenue-threshold record anywhere. AGPL §13 consequence from Batch C DELTA-A1 stands as an open qualified-review question for the loopback-only IPC surfaces (`127.0.0.1:9450`, Ollama `127.0.0.1:11450`). Upstream of all REA copy, the LICENSE.txt half, and the P-A6 gate waivers.
- **TCS WO-040+ candidate pick — UNMADE (Glenn's call).** (1) editable 808 step-sequencer integration; (2) thin LAN Web Companion; (3) Android/Oboe APK shell. B-M2 sub-block splitting is part of the D7 voice-stack step — not built without his call. Ghost chatbot tutorial bot: Glenn chose "spec it as a work order first" — spec, not build.
- **/MT vs /MD + VC++ redist route — UNDECIDED (Glenn's call).** The packaged ZIP ships zero VC++ DLLs and no redist step; it fails on a clean PC without the VC++ Redistributable. Only a clean-PC install test proves either route (spec W2-12, procedure W2-14c).
- **Signing route — UNDECIDED.** Azure Trusted Signing vs SignPath free for OSS vs staying unsigned. Blocks WinSparkle/Velopack and any `release.yml` signing step.
- **Inno Setup + `release.yml` (D2/D3) — UNDECIDED.** Adopt (draft in spec W2-6) vs defer; Inno AppId GUID is Glenn's call.
- **dBTP pin −1.0 vs −1.5 — STANDING TENSION, do not decide in a PR body.** Placed Tracktion book pins −1.0 dBTP; FFmpeg book v1.1 pins −1.5 dBTP streaming. Recorded in the #57 README.
- **Loudness split (from the TCS Tracktion book):** −14 LUFS / −1.0 dBTP streaming, −16 LUFS / −1.5 dBTP game SFX/VO. The *default* (−16 LUFS or not) is still open.
- **Handbook caveats on file:** the C++/JUCE handbook targets JUCE 8 while TCS is on JUCE 9 — verify signatures against JUCE 9 headers. JUCE pin one patch behind 9.0.6 (`d60b7a7` → `654bdbc7` recommended, audit P5-03).
- **TC-16 domain-book commissions — NOT on Drive, Glenn's call.** Godot/game-audio export, VO/ACX, music-theory/guitar-tab, Android/Oboe APK shell books do not exist on Drive; the Godot 4 placement (#55) is the engine-side reference, not the domain book. OSS C1/C3 Drive rebuild still owed.

## Live catches (still open at `5d679c1`)

- **T2-01 (Wave 4, QA):** no versioned record of smoke-run results. `docs/qa/` does not exist; `docs/smoke-results.jsonl` does not exist; zero `GITHUB_SHA`/`github.sha` hits in `.github/`/`scripts/`; `scripts/test-windows-smoke.ps1` records only per-run logs + stdout lines. Gap still open. D15 decided the shape; nothing has been built.
- **T5-01 (Wave 5, MINOR):** the T2-01 plan's acceptance test cannot pass as written — the CI append is never committed back. Persistence mechanism is Glenn's call: (a) workflow commits the record back to the PR branch (recommended; workflow files are token-blocked from this VM), (b) record lives outside the repo, or (c) PR author appends locally. Now also re-cut to QA D15's one-file-per-run shape.
- **T1-01 (Wave 4, MAJOR):** OSS v1.1 C1 wording wrong for JUCE — the repo-side correction landed with #41, but the book (v1.1 and v1.2) still prints the wrong label. Fix is a Drive rebuild + `docs/LICENSE-ELECTION.md` per Batch C P-A1; the election itself pending D7.
- **T1-03 (Wave 4, MINOR, delta):** Trivy licence findings DO carry severity (AGPL-3.0 → CRITICAL, GPL-3.0/LGPL → HIGH) — the gate fails closed on the headline copyleft; do not copy `severity: "HIGH,CRITICAL"` with the book's comment.
- **No ctest step, no sanitizer CI job** (D4/D5/W2-1/W2-2, unchanged): `TCS_ENABLE_ASAN` still OFF with no job; `TCS_ENABLE_TSAN`/`TCS_ENABLE_UBSAN` options exist (PR #50) with no job. **ASAN note:** ASAN/UBSAN catches A-M1-class UAF but NOT A-M2-class audio-thread allocations — an ASAN-green run must never be read as proof the allocation issue is fixed.
- **Release gap:** v2.3.0 ships only the `.zip`, no `SHA256SUMS.txt` — add on next release (Git/CI-CD lens; spec W2-6). No `VERSION.txt` or `LICENSE.txt` in the package; `CMakeLists.txt:2` still says `0.1.0` while the tag is v2.3.0.
- **No pip install in workflows** (D6/S-4, unchanged): the MCP test stubs (`mcp/test_mcp_server.py:57–100`) are still present; the suite is never validated against real `mcp`/`pydantic` in CI.
- **Stale docs touches owed (do not block merges):** #31 stale FastMCP line ("TCS itself is C++ JUCE 9 with no MCP server inside the DAW" — FastMCP is real in `mcp/daw_mcp_server.py`); #42 killpg staleness (Fit + C10 call killpg "new ground" — M-B3 landed in #47); OSS Licensing + MCP Tool Bridges README sections are `##` headings as authored (re-leveling is a separate cosmetic touch); `mcp/llm_router.py:18` still pins `qwen2.5:3b`.

## Stack facts (for context)

- JUCE 9.0.5 (pin `d60b7a7`), Tracktion Engine (pin `c629312`), SoundTouch enabled in both targets (`CMakeLists.txt:155`, `:321`).
- Python MCP suite: 162 tests, OK at `59b5e1f` (last verified baseline, 6 Dec 2026). Not re-run on `5d679c1` in this turn — the shared local clone carries an unrelated uncommitted change to `mcp/ai_audio_worker.py` (+80/−14, not this refresh's work, left untouched), so a local suite run would not be a clean main measurement.
- Public repo (approved to go public 18 Nov 2026). Local AI handbook loaded for TCS as bridge-transport lens only.
- GGUF canonical (Glenn, 6 Dec ~22:13 CST, re-confirmed 7 Dec ~16:52 CST): shared store is `/storage/emulated/0/Documents/.Sovereign_GGUFs` via SAF — never the storage root. TCS is a Windows desktop app (no on-device GGUF loading itself); README already cites the Documents path (fixed in #52).
