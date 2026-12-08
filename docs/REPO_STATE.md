# Toxic Creationz Studio — repo state snapshot (8 Dec 2026)

Generated from **live** GitHub state on 8 Dec 2026 (`gh api`), not from memory. Main SHA, PR list, and commit chain were read live at snapshot time; audit/decisions lines cite the audit reports on file in `~/workspace/` and the tracking log.

## Head

- **Repo:** `GhostMan612/toxic-creationz-studio` (public)
- **Main:** `458406f29cc71387f9875443a13513ba6004c8c6`
- **Main head commit:** fix(w3-oboe): O-M1 link closure, O-M3 storage root, O-M5 file-path commit, O-m3 16KB, O-M8 dropped-plugin report, O-M4 streamed test + port-doc fixes (#72)
- **Merged:** 8 Dec 2026 13:04:24Z
- **Default branch:** `main`

## Merged since the last snapshot — 19 merges since base `5d679c1`

The previous `docs/REPO_STATE.md` (merged as #60, `cbb84a34`) was a snapshot of main `5d679c1` (#55). Everything below landed after that base, in merge order (squash SHAs, UTC):

- **#56** — docs(handbooks): place TypeScript MCP Servers, Zod Schemas & Local Tool Bridges (10-Pack) v1.1 — `fbc5985`, 08:55:42Z
- **#54** — feat(splash): JUCE startup splash screen (dark chassis, wordmark, timed dismiss) — `5ab34ff`, 09:01:22Z
- **#62** — feat(uvr5): Phase A — arch-aware selection, per-model params, ensembles, batch — `10f9ae5`, 09:27:03Z
- **#57** — docs(handbooks): place Media Processing & FFmpeg Cheat Sheets (4-Pack) v1.1 — `b2f6dbe`, 09:43:57Z
- **#63** — fix(mcp): RPG error branch, live RPG levels, transport/pedalboard unknown-input rejection (P-20, Q-05, Q-06 C++ halves) — `940d0a7`, 09:46:30Z
- **#58** — docs(handbooks): OSS Licensing v1.1 -> v1.2 (SDXL row; C1/C3 errata kept) — `05913c7`, 09:49:16Z
- **#59** — docs(cognitive-root): add soul/intent/memory/brain repo-root files — `15513ef`, 09:50:43Z
- **#60** — docs(state): refresh REPO_STATE.md to post-#53/#55 main `5d679c1` — `cbb84a3`, 09:53:53Z
- **#64** — fix(recon6): RPC audit log, daw.ping, F-10 input caps (Q-09, Q-10, F-10) — `c96068d`, 09:56:53Z
- **#70** — test(python): B-01/B-05/B-06 PBT + mutation scaffold, kill tests M-1..M-6, properties (Wave 3 Goldens-B) — `7c1e209`, 11:12:00Z
- **#69** — feat(qa): per-run D15 smoke record (T5-01, D15) — `40ded79`, 11:16:49Z
- **#68** — fix(recon6): out-of-process VST3 scan, dead-man's pedal + blacklist (B-M1) — `6c85018`, 11:56:46Z
- **#61** — fix(faceplate): EMA meters, real tape stereo, conditional repaint, L&F reach, punch pre-roll, decode off paint, bounce size cap — `a56a64c`, 11:58:30Z
- **#71** — docs+build: P-A1/A-m6 licence election record, A-m4 SPDX labels + parity, A-m1 SBOM, W-02 version-from-tag + VERSION.txt, W-04 SHA256SUMS (Wave 3 Licensing) — `2e11e0f`, 12:04:05Z
- **#65** — test(goldens): QA-D ghost+routing goldens, M-B4/M-B5/M-B6 contract goldens — `ac34062`, 12:09:13Z
- **#66** — fix(recon6): YIN two-pass + hop-skip, engine CPU poll, DSP bench harness, denormal guards (P-01, P-07, P-08, P-09) — `44dfcf1`, 12:13:21Z
- **#67** — fix(recon6): DSP hot paths, sample-rate policy, loudness table, Opus opt-in (P-02–P-06, F-03, F-04, F-06, F-14, T-04, T-05, T-09, T-10, O-m16, P5-02) — `bc1a189`, 12:52:32Z
- **#73** — fix(w3-tests-b): QA-F 128-sample timing, QA-J A-05/A-06/A-07, T5-01 D15 schema gate — `a023687`, 13:02:47Z
- **#72** — fix(w3-oboe): O-M1 link closure, O-M3 storage root, O-M5 file-path commit, O-m3 16KB, O-M8 dropped-plugin report, O-M4 streamed test + port-doc fixes — `458406f`, 13:04:24Z

Main history now: `458406f` (#72) ← `a023687` (#73) ← `bc1a189` (#67) ← `44dfcf1` (#66) ← `ac34062` (#65) ← `2e11e0f` (#71) ← `a56a64c` (#61) ← `6c85018` (#68) ← `40ded79` (#69) ← `7c1e209` (#70) ← `c96068d` (#64) ← `cbb84a3` (#60) ← `15513ef` (#59) ← `05913c7` (#58) ← `940d0a7` (#63) ← `b2f6dbe` (#57) ← `10f9ae5` (#62) ← `5ab34ff` (#54) ← `fbc5985` (#56) ← `5d679c1` (#55) ← `97bf8ef` (#53) ← `59b5e1f` (#52).

## Open pull requests — 0

Zero open PRs and zero open issues (verified live 8 Dec 2026 ~07:05 CST). The #53–#73 queue is fully merged. The next PR to open is this refresh itself (with the foundation re-ground riding in the same PR) — merge only under the standing green+clean rule (CI verified green on the PR head AND MERGEABLE/CLEAN; mark drafts ready first; squash-merge; prune only after confirming the merge, as a separate step).

## Handbook library — 16 sets on main

The 13 sets from the 7 Dec snapshot (Windows Packaging, TCS Tracktion, C++/JUCE Expanded, Performance Profiling, MCP Servers, Android Audio/Oboe/Whisper, Python API, Git/CI-CD, Testing/QA v1.2, C++/JUCE Audio, OSS Licensing/SBOM, MCP Tool Bridges & Multi-Agent, On-Device AI & Local LLMs) **plus three placements, all merged 8 Dec 2026**: Godot 4 Cheat Sheets (4-Pack) v1.1 (#55), TypeScript MCP Servers, Zod Schemas & Local Tool Bridges (10-Pack) v1.1 (#56), Media Processing & FFmpeg Cheat Sheets (4-Pack) v1.1 (#57) — and OSS Licensing upgraded v1.1 → v1.2 (#58). Fit notes: Godot 4 real but thin (GameForgeComponent/WO-024 `audio_manifest.json` export; engine-side reference, NOT the TC-16 domain book); TypeScript MCP is the companion-side reference (TCS's server is Python FastMCP; the LAN Web Companion build is still decision-gated); Media/FFmpeg is LIGHT (zero FFmpeg hits in `src/`/`scripts/`/`mcp/`/`CMakeLists.txt`). OSS v1.2 = exactly one content site (SDXL / Open RAIL++-M row, Pack 3); C1 + C3 are STILL WRONG in v1.2 — do not cite v1.2 as the fix; the v1.1 README errata are kept verbatim and remain the mitigation until a Drive rebuild lands. No re-place needed for Local AI or QA (Drive copies byte-identical to placed copies; no corrected Drive version exists).

## Audit status — Waves 1–3 all merged; spec pack Wave 2 section landed

- **Expanded audit, 4 Dec 2026** (`~/workspace/toxic-creationz-audit-expanded-2026-12-04.md`, target main `a407e7b`): verdict **NOT RECONCILED — no green light**. Morning baseline same day (`a407e7b` vs `41694fe`): 3 MAJOR + 28 MINOR, NOT RECONCILED.
- **Wave 1 (recon6) — MERGED.** PRs #44–#50 (AUTH, EXPORT, KEYS-SSRF, PYHARD-A, CPP-SAFETY, DOCS-1, TESTS-A) all on main.
- **Wave 2 — MERGED 8 Dec 2026 (fix round).** #63 B-PYHARD-B (P-20, Q-05, Q-06 C++ halves), #64 B-PYHARD-C (Q-09, Q-10, F-10), #66 B-DSP-A (P-01, P-07, P-08, P-09), #67 B-DSP-B (P-02–P-06, F-03, F-04, F-06, F-14, T-04, T-05, T-09, T-10, O-m16, P5-02), #68 B-M1 (out-of-process VST3 scan, dead-man's pedal + blacklist), #69 D15 per-run smoke record (T5-01).
- **Wave 3 — MERGED 8 Dec 2026 (fix round).** #61 B-FACEPLATE, #65 B-GOLDENS-A, #70 B-GOLDENS-B, #71 B-LICENSING, #72 B-OBOE, #73 B-TESTS-B. The fix round went 8/8: every red PR was diagnosed from its CI logs and fixed in its own diff (shadowed SafePointer, float `==` under `-Werror=float-equal`, stale smoke assertion vs the A-m4 SPDX label, UVR5 staleness in the goldens fixtures, LNK2019 bench target, channel-set API + deleted `floorAtten` + shadowed bool, NOMINMAX + no `juce::SHA256` + ping fast-path + 7-digit ISO timestamp, LNK2005 whole-archive duplication → C1189 module settings). No `git fetch` anywhere in the round; API-route rebases only where needed.
- **UVR5 Phase A — MERGED** (#62, `10f9ae5`): arch-aware model selection, per-model params, ensembles, batch — on top of the WO-032 reuse bridge (discover + `separate_stems(backend="uvr5")` via `audio-separator` against the user's own models dir). Still unbuilt: arch-aware *default* selection (alphabetical-first now), VR/MDX23C detection beyond filename substrings, secondary-model flow, `stop_event` in the uvr5 path, 6-stem guitar/piano routing.
- **Splash — MERGED** (#54, `5ab34ff`): JUCE startup splash (700 ms minimum display, 5 s animation-motion cap, dismiss on init-complete). Laptop gate still owed: Windows cold-start check. Logo design is a separate task — `SplashScreenComponent::drawLogoMark()` draws nothing today; no logo exists in the repo.
- **4-file foundation — ON MAIN** (#59, `15513ef`): `soul.md` / `intent.md` / `memory.md` / `brain.md` at the repo root, plus `cognitive-root-manifest.json`. Re-grounded in this same PR (counts/state only).
- **Spec pack — Wave 2 section LANDED** (`~/workspace/toxic-creationz-reconciliation-local-model-specs-2026-12-04.md`, now 675 lines, specs W2-1…W2-15): ctest step + `linux-sanitizers` job for merged `tcs_tests`, ASAN job status, pip-install status, B-P1 combined workflow hardening, `release.yml`, D15 commit-back, LICENSE.txt half of B-LICENSING (blocked on D7), P-A6 license gate, O-m1 Android CI job, QA-K workflow half, W-05 clean-PATH smoke + /MT-vs-/MD, decision-gated index, device-side procedures, W2-15 UVR5-collision specs. Action SHAs re-resolved live 8 Dec 2026 (checkout v4.2.2 `11bd7190…`, sbom-action v0.24.4 `dfcb83b9…`, trivy-action v0.36.0 `ed142fd0…`).
- **A-M1 (VintageSampler UAF race) — verified FIXED at the sampler level** by the suspend protocol, NOT by the book's reload sequence — do not re-fix. (Settled in the TCS Tracktion Engine AI DAW handbook notes, 4 Dec 2026.)
- **A-M2 (per-block heap Strings on the audio thread) — status UNVERIFIED.** The detection test exists (`tests/TcsDspTests.cpp`, scoped global `operator new` counter, 17 plugins × 100 blocks at 128 samples, assert 0 allocs). It needs the ctest step (spec W2-1) before any verdict.
- **D1 (isolation boundary) — CLOSED AS NARROWED** by PR #22 (merged as `a407e7b`): boundary is source-level, not link-level, enforced by `test_core_isolation_no_gui_includes_or_gui_links` in `mcp/test_mcp_server.py:1716`.
- **Wave 4 delta (5 Dec 2026, `f60e30e`) — NOT RECONCILED.** 1 new MAJOR (T1-01: the OSS v1.1 "fix" is wrong for JUCE — correct is JUCE 9.0.5 AGPL-3.0-only OR commercial, Tracktion GPL-3.0-or-later OR commercial) + 4 MINOR, 2 deltas. The JUCE/Tracktion license correction landed on main with #41 (`02fc69b`); the book v1.1 OVERCORRECTS (right for Tracktion, wrong for JUCE) and v1.2 does not fix it.
- **Wave 5 delta (6 Dec 2026, `f60e30e`) — NOT RECONCILED.** 0 new MAJOR, 1 new MINOR (T5-01: the T2-01 plan has no persistence mechanism — a CI-run append vanishes with the ephemeral runner), 2 deltas. The record half landed in #69 (`docs/qa/README.md` + the D15 write in `scripts/test-windows-smoke.ps1`); the commit-back workflow half is still spec W2-7.
- **REA passes 1–2 — DONE, research only, nothing copied.** Reports in `docs/state/rea/` (placed by #53). TCS has NO license (GitHub API `license: null`, `/license` 404, no LICENSE file — re-verified live 8 Dec 2026) — REA auto-copy is BLOCKED until Glenn names a license, even for the two would-be-copyable candidates (Spleeter MIT, sfizz BSD-2-Clause).

## Key open decisions for this repo

- **QA D15 (Glenn, 6 Dec 2026) — adopted.** One JSON file per run, `docs/qa/runs/<date>_<sha>.json`, v1.2 M15 fields verbatim, status enum `pass | fail | flaky | quarantined`. Overrides the Wave 5 JSONL shape. See `docs/decisions/masterbook-closeout-2026-12-06.md`. The record half is on main (#69); the commit-back workflow half is spec W2-7 (Glenn-applied).
- **D7 — license election, UNDECIDED (Glenn's call).** Two separate elections, not one: JUCE AGPL-3.0-only vs commercial; Tracktion GPL-3.0-or-later vs commercial. No root LICENSE, NOTICE, or THIRD_PARTY_LICENSES in the repo; no license-key, commercial-licence, or revenue-threshold record anywhere. AGPL §13 consequence from Batch C DELTA-A1 stands as an open qualified-review question for the loopback-only IPC surfaces (`127.0.0.1:9450`, Ollama `127.0.0.1:11450`). Upstream of all REA copy, the LICENSE.txt half, and the P-A6 gate waivers.
- **TCS WO-040+ candidate pick — UNMADE (Glenn's call).** (1) editable 808 step-sequencer integration; (2) thin LAN Web Companion; (3) Android/Oboe APK shell. B-M2 sub-block splitting is part of the D7 voice-stack step — not built without his call. Ghost chatbot tutorial bot: Glenn chose "spec it as a work order first" — spec, not build.
- **/MT vs /MD + VC++ redist route — UNDECIDED (Glenn's call).** The packaged ZIP ships zero VC++ DLLs and no redist step; it fails on a clean PC without the VC++ Redistributable. Only a clean-PC install test proves either route (spec W2-12, procedure W2-14c).
- **Signing route — UNDECIDED.** Azure Trusted Signing vs SignPath free for OSS vs staying unsigned. Blocks WinSparkle/Velopack and any `release.yml` signing step.
- **Inno Setup + `release.yml` (D2/D3) — UNDECIDED.** Adopt (draft in spec W2-6) vs defer; Inno AppId GUID is Glenn's call.
- **dBTP pin −1.0 vs −1.5 — STANDING TENSION, do not decide in a PR body.** Placed Tracktion book pins −1.0 dBTP; FFmpeg book v1.1 pins −1.5 dBTP streaming. Recorded in the #57 README.
- **Loudness split (from the TCS Tracktion book):** −14 LUFS / −1.0 dBTP streaming, −16 LUFS / −1.5 dBTP game SFX/VO. The *default* (−16 LUFS or not) is still open.
- **Handbook caveats on file:** the C++/JUCE handbook targets JUCE 8 while TCS is on JUCE 9 — verify signatures against JUCE 9 headers. JUCE pin one patch behind 9.0.6 (`d60b7a7` → `654bdbc7` recommended, audit P5-03).
- **TC-16 domain-book commissions — NOT on Drive, Glenn's call.** Godot/game-audio export, VO/ACX, music-theory/guitar-tab, Android/Oboe APK shell books do not exist on Drive; the Godot 4 placement (#55) is the engine-side reference, not the domain book. OSS C1/C3 Drive rebuild still owed.
- **O-M3 storage-root interpretation — NOT triggered in #72.** The Oboe fix round never hit the storage-root question (pure link-check mechanism); the Documents-settled root stands as implemented. If Glenn meant `.Sovereign_GGUFs` literally, that is still his call to say so.
- **QA-F baseline numbers + A-07 tripwire tightening — follow-ups from #73, not done.** The `[SMOKE_TEST] TIMING:` lines are in the green Windows log (job 147456824724, run 48060443310); the `[BASELINE PENDING]` markers in `docs/SHARED_BRIEF.md` still stand, as does the A-07 1 GiB tightening from first CI numbers.

## Live catches (still open at `458406f`)

- **T2-01 (Wave 4, QA):** `docs/qa/README.md` now exists on main (D15 shape documented; #69) and `scripts/test-windows-smoke.ps1` writes the record — but `docs/qa/runs/` holds no files yet: no QA run attests main. The commit-back workflow half (spec W2-7) is still unapplied, so a CI run's record still vanishes with the runner.
- **T5-01 (Wave 5, MINOR):** same as T2-01 — the persistence mechanism is the W2-7 commit-back (Glenn-applied), or (b) record lives outside the repo, or (c) PR author appends locally. Re-cut to QA D15's one-file-per-run shape: done in #69.
- **T1-01 (Wave 4, MAJOR):** OSS v1.1 C1 wording wrong for JUCE — the repo-side correction landed with #41, but the book (v1.1 and v1.2) still prints the wrong label. Fix is a Drive rebuild + `docs/LICENSE-ELECTION.md` per Batch C P-A1; the election itself pending D7.
- **T1-03 (Wave 4, MINOR, delta):** Trivy licence findings DO carry severity (AGPL-3.0 → CRITICAL, GPL-3.0/LGPL → HIGH) — the gate fails closed on the headline copyleft; do not copy `severity: "HIGH,CRITICAL"` with the book's comment.
- **No ctest step, no sanitizer CI job** (D4/D5/W2-1/W2-2, unchanged): `TCS_ENABLE_ASAN` still OFF with no job; `TCS_ENABLE_TSAN`/`TCS_ENABLE_UBSAN` options exist (PR #50) with no job. **ASAN note:** ASAN/UBSAN catches A-M1-class UAF but NOT A-M2-class audio-thread allocations — an ASAN-green run must never be read as proof the allocation issue is fixed.
- **Release gap, narrowed by #71:** W-02 version-from-tag landed (version is now derived from the git tag at configure time; `scripts/package-windows.ps1` writes tag + SHA into `VERSION.txt` in the ZIP — no more `0.1.0` EXE) and W-04 SHA256SUMS landed (packaging script). Still missing: `release.yml` itself (spec W2-6, Glenn-applied), any signing step, and the `.pdb` store decision.
- **No pip install in workflows** (D6/S-4, unchanged): the MCP test stubs (`mcp/test_mcp_server.py:57–100`) are still present; the suite is never validated against real `mcp`/`pydantic` in CI.
- **Stale docs touches owed (do not block merges):** #31 stale FastMCP line ("TCS itself is C++ JUCE 9 with no MCP server inside the DAW" — FastMCP is real in `mcp/daw_mcp_server.py`); #42 killpg staleness (Fit + C10 call killpg "new ground" — M-B3 landed in #47); OSS Licensing + MCP Tool Bridges README sections are `##` headings as authored (re-leveling is a separate cosmetic touch); `mcp/llm_router.py:18` still pins `qwen2.5:3b`.
- **Laptop handoff pointer:** the laptop-crew handoff lives at `~/workspace/goals/toxic-creationz-studio/files/laptop-handoff-2026-12-08.md` (VM-side, not on main). Its §1 live state was written at main `5d679c1` and is superseded by this refresh — the workflow specs (§2, W2-1…W2-15), decision tables (§6), and procedures (§4–§5) in it stand.

## Stack facts (for context)

- JUCE 9.0.5 (pin `d60b7a7`), Tracktion Engine (pin `c629312`), SoundTouch enabled in both targets (`CMakeLists.txt:155`, `:321`).
- Python MCP suite: **202 tests, OK** (last verified 8 Dec 2026 on the #72 pre-merge tree — 173 baseline + 29 new; no fresh main run yet — the shared local clone is not on main, so a local run would not be a clean main measurement).
- Public repo (approved to go public 18 Nov 2026). Local AI handbook loaded for TCS as bridge-transport lens only.
- GGUF canonical (Glenn, 6 Dec ~22:13 CST, re-confirmed 7 Dec ~16:52 CST): shared store is `/storage/emulated/0/Documents/.Sovereign_GGUFs` via SAF — never the storage root. TCS is a Windows desktop app (no on-device GGUF loading itself); README already cites the Documents path (fixed in #52).
