# Toxic Creationz Studio — Reconciliation Log — 2026-12-04

Goal: fully reconcile the repo against the 4 Dec 2026 adversarial audit
(`~/workspace/toxic-creationz-audit-2026-12-04.md`, 3 MAJOR + 28 MINOR).
Fix as much as possible from this VM; spec the rest for a local model.
**No merges ever — Glenn is the only merge authority.** Builders push branches
only; the parent verifies diffs and opens PRs.

Base: `main` 41694fe (v2.3.0). Audit verdict at start: NOT RECONCILED.

## Phase 0 — Repair the two red PRs

### PR #20 — A-M1 sampler UAF (branch `fix/audit-a-m1-vintage-sampler-uaf`)
- Was RED on Linux + macOS (Windows passed): `std::atomic<std::shared_ptr<…>>`
  does not compile on GCC 11 libstdc++ / macOS libc++.
- Fix commit `5d4fec4`: suspend protocol — block counter incremented before the
  flag check on the audio thread; message thread waits (bounded ~100 ms) for a
  later block to prove it saw the flag; failed WAV load still preserves the
  live sample; paint preview reverted to a plain reference.
- **Coordinator catch (fixup `48e9913`, pushed by the coordinator):** the guard
  captured the counter *before* setting the flag, so a block starting in that
  window let the wait exit while the block was still rendering. Reordered to
  flag-first-then-capture, with a comment explaining why. Also verified against
  pinned JUCE `d60b7a7` that `AudioBuffer::operator=(AudioBuffer&&) noexcept`
  exists (`juce_AudioSampleBuffer.h:219`).
- Head now: `48e9913`. CI: re-running (all three jobs pending as of 17:25 CST).
- Known cost: the ~100 ms bounded wait runs in full whenever no blocks are
  running (constructor's starter stab; reset/load while stopped). Stall, not hang.

### PR #21 — A-M2 soundboard alloc (branch `fix/audit-a-m2-rpg-soundboard-alloc`)
- Was RED only on Windows smoke (`[SMOKE_TEST] FAIL: WO-025/A-M2 reloaded biome
  index did not follow the saved state`). Linux/macOS passed only because the
  smoke test runs on Windows CI alone — the failure is deterministic anywhere.
- Diagnosis (verified by the coordinator against pinned Tracktion `c629312`):
  the A-M2 commit itself introduced it. `biomeIndex` was synced only in
  `setBiome()` / `restorePluginStateFromValueTree()` / `initialise()`, and the
  reload path hits none of them: `createExistingPlugin` calls only
  `initialiseFully()` → `restoreChangedParametersFromState()`; the engine
  NEVER calls `restorePluginStateFromValueTree()` on load, and `initialise()`
  doesn't run before the test reads the index. Suspects (a) wrong instance and
  (c) missing property both ruled out in code.
- Fix commit `b0889b4`: constructor syncs the atomic from the persisted value
  immediately after the `referTo` bindings. Fixes the root cause for every
  pre-`initialise()` reader, not just the test. Smoke comment corrected.
- Head now: `b0889b4`. CI: re-running (all three jobs pending as of 17:25 CST).
- Note: the builder initialised the `third_party/tracktion_engine` submodule
  shallowly inside `~/workspace/toxic-pr-a-m2` to read the engine load path
  (read-only after the fetch). Main clone's submodule state untouched.

### PR #22 — D1 isolation (branch `fix/audit-d1-core-isolation-boundary`)
- Untouched by Phase 0. Head `58b23d8`. CI GREEN on all three platforms
  (Windows 16m8s, Linux 13m47s, macOS 14m45s).

## Phase 1 — MINOR batches (sequential, one branch each)

- [x] Batch 1 — Ghost RPC/MCP: C-01, C-02, C-05, C-03 — DONE, branch `fix/audit-minor-batch1-ghost-rpc` @ `50233fb`, worktree `~/workspace/toxic-pr-b1`, base a407e7b. 11 files +132/−46. Verified by coordinator: diff read, zero refs to deleted APIs, handler reports live brain state (fallback `"qwen2.5:3b"` only when model empty), Python suite re-run 97 OK. Residuals: `ghost.ask` blocks the message thread while Ollama answers (documented in code); `askSync` clears the shared `cancelled` flag, so an RPC landing mid-cancel could theoretically revive a panel request the user just cancelled (edge case). Awaiting parent: diff verification + PR.
- [x] Batch 2 — Audio-thread hygiene: A-m1, A-m2, A-m4, A-m5 + B-2a — DONE, branch `fix/audit-minor-batch2-audio-thread` @ `2f76bee`, worktree `~/workspace/toxic-pr-b2`, base a407e7b. 9 files +146/−23. Verified by coordinator: 17/17 ScopedNoDenormals vs 17 applyToBuffer defs; AutoPitch + RpgSoundboard (ambient/mood/sfx/crossfade/ceiling) converted to getCurrentValue(); A-m4 flag-value reset + capture-by-value (weak_ptr impossible — server not shared-owned, documented); A-m5 Ptr captures verified sound against pinned Tracktion (Plugin IS ReferenceCountedObject, tracktion_Plugin.h:143-144, Ptr :157). MERGE SEQUENCING: PR #21 must merge BEFORE this batch — the biome line (parseBiome, RpgSoundboardPlugin.h:195) is untouched here by design and #21 is NOT on main (verified via merge-base), so the biome half of A-m1 closes only when #21 lands; expect a possible conflict in applyToBuffer (adjacent lines). Awaiting parent: diff verification + PR.
- [x] Batch 3 — UI dtors + leak macro: B-2b, B-2c, B-4 — DONE, branch `fix/audit-minor-batch3-ui-dtors` @ `6904d91`, worktree `~/workspace/toxic-pr-b3`, base a407e7b. 5 files +71/−0, pure additions. Verified by coordinator: macro added in exactly 3 genuinely-uncovered classes (StudioUIBehaviour + 2 the audit missed: StudioMonitorCallback, WorkspaceSwipeListener); cross-checked MainComponent 38 onClick assignments vs 38 dtor nulls — 0 missed, 0 extra; onValueChange/onChange likewise fully nulled file-wide. Awaiting parent: diff verification + PR.
- [x] Batch 4 — Python/MCP: C-08, C-09, D7, D8 — DONE, branch `fix/audit-minor-batch4-python-mcp` @ `1245ecb`, worktree `~/workspace/toxic-pr-b4`, base a407e7b. 6 files +313/−25. Verified by coordinator: C-08 SHA-256[:12] deterministic filenames; zero old Placeholder names repo-wide; D8 pins `mcp>=1.2.0,<2`, `pydantic>=2.0.0,<3` (builder verified mcp 2.3.0 exists and v2 renames FastMCP → MCPServer, so `<2` genuinely matters); Python suite re-run by me in the worktree: **112 tests, OK** (96 baseline + 16 new methods covering all 12 tools). Awaiting parent: diff verification + PR.
- [x] Batch 5 — Docs, packaging, CMake (non-workflow): C-06, C-10, C-04, C-07, D2, D10, D9, D3-CMake-half — DONE, branch `fix/audit-minor-batch5-docs-packaging-cmake` @ `5d524be`, worktree `~/workspace/toxic-pr-b5`, base a407e7b. 6 files +102/−35. Verified by coordinator: C-07 both blocks replaced with real layout assertions (WO-031 `areAllButtonsVisible()`, WO-032 every child exists/visible/non-empty bounds); C-04 stub deleted (0 refs); brief says v2.3.0/a407e7b/WO-039 merged/fourteen tags/eleven releases, 0 "LCD", 0 stale markers; D2 suppression gone, `/WX` + `-Werror` present; CoreIsolationCheck.cpp listed exactly once; package script fails loudly on missing docs + validates 12 files with per-file SHA-256. NIT (flag, not a blocker): the brief says "fifteen remote heads" but the remote now has 16 — the builder counted before pushing its own branch; the count is transient (branches prune as they merge) and will drift again. Awaiting parent: diff verification + PR.
- [x] Batch 6 — A-m3 (ThreadPool renders, own PR, highest risk) — DONE, branch `fix/audit-minor-batch6-threadpool-renders` @ `10cb603`, worktree `~/workspace/toxic-pr-b6`, base a407e7b. 11 files +954/−143. Verified by coordinator: full diff read; `RenderTask` ctor takes `std::atomic<float>*` progress + `setCancellationCheck` confirmed against pinned Tracktion c629312 (tracktion_Renderer.h:131-133,172,175; cancel polled in tracktion_NodeRenderContext.cpp:226,237); pool wait pumps the message loop, cancel via atomic only (never `signalJobShouldExit` — pool drops signalled jobs without re-calling `runJob()`), timeout cancels and awaits; `RenderBusyGuard` fails a second render fast with `busy`; undo/file commits only after a successful wait; `RenderProgressWindow` added to the AIDAW target only (not `tcs_core`); no GUI includes in core files; Python suite re-run by me in the worktree: **96 tests, OK**. Residuals: (1) IPC budget for `track.bounce_to_stem` / `audio.process_clip` deliberately raised 2.5 s → 30 s (old budget timed the client out while the render still ran — documented); (2) live progress/cancel behavior needs a Windows run — spec'd as S-8; (3) this branch ALSO deletes the dead `rebuildSpectrogram` stub (C-04) as part of its refactor — Batch 5 does the same, so whichever merges second hits a 2-line rebase conflict on that hunk (resolve by deleting the same two lines). Awaiting parent: diff verification + PR.
- [ ] Batch 2 — Audio-thread hygiene: A-m1, A-m2, A-m4, A-m5 + B-2a
- [ ] Batch 3 — UI dtors + leak macro: B-2b, B-2c, B-4
- [ ] Batch 4 — Python/MCP: C-08, C-09, D7, D8
- [ ] Batch 5 — Docs, packaging, CMake (non-workflow): C-06, C-10, C-04, C-07, D2, D10, D9, D3-CMake-half
- [x] Batch 6 — A-m3 (ThreadPool renders, own PR, highest risk)

## Repair — PR #28 / #29 RED, fix commits (5 Dec 2026, repair coordinator)

### MAIN BREAK (blocks both rebases)
- Main c14e19b is BROKEN: Batch 3 (PR #26, B-2c) added a dtor nulling block
  at src/MainComponent.cpp:1721-1722 using `gameForgePlaceholder` /
  `rpgBoardPlaceholder`, and Batch 4 (PR #27, C-09) renamed those members
  to `gameForgeToggleButton` / `rpgBoardToggleButton` in MainComponent.h.
  Each PR's own CI was green; the merge combined them into undeclared
  identifiers on all three platforms. Parent opened the fix as **PR #34**
  (branch `fix/main-dtor-placeholder-rename`, head f703d7b, two lines).
  Do NOT rebase onto c14e19b — rebase both branches onto the post-#34
  main head after #34 merges. PR #29's new CI runs (47479826953 /
  47479826952) fail on this main break, not on the ThreadPool fix.

### PR #28 (Batch 5) — RED on all 3 platforms, fix commit c1a7e99 (NOT yet pushed)
- Red cause: the PR's own /WX + -Werror surfaced pre-existing warnings.
  macOS/Clang: -Wsign-conversion (CvRackPlugins.h:517-519,585;
  MusicTheoryEngine.h:295-299,305), -Wshadow-field (5 `double sampleRate`
  members shadowing te::Plugin::sampleRate). Linux/GCC: vendored
  opusfile.c -Wmaybe-uninitialized (tcs_core inherits -Werror because
  JUCE module sources compile into the consuming target). Windows:
  LINK error LNK2001 getCoreTypeIds — the D10 dedupe wrongly removed
  CoreIsolationCheck.cpp from AIDAW.
- Fix (20 files, +92/−67, commit c1a7e99 on top of rebased 46688c4):
  explicit casts / size_t indices; the 5 sampleRate members RENAMED to
  clampedSampleRate (removal would change behaviour — derived code relies
  on max(8000, info.sampleRate)); float-equal -> epsilon / bit_cast
  (MainComponent.h beep, Main.cpp BPM + sample/determinism, Waveform
  editor wheel delta); CoreIsolationCheck.cpp restored to AIDAW;
  GCC-only C-only -Wno-error=maybe-uninitialized carve-out; brief base
  updated f5a8af8 -> c14e19b, 15 remote heads. Local GCC sweep found
  9 more sites (DawIpcServer:3411, ArrangementView:711/715,
  MixerComponent pluginSlots/strips, ModularRack samples/screw,
  PianoRoll x4, WaveformEditor:662) — all fixed. Local Clang 18.1.3
  sweep found 4 more (DawIpcServer:3399 shorten-64-to-32,
  GhostTutor/PluginLinks unused [this], ScriptPrompter dead
  lineStartSec field) — all fixed. Also completes the C-09 rename in
  MainComponent.cpp:1721-1722 — the same two lines as PR #34, so the
  post-#34 rebase folds them together (expect a trivial identical-hunk
  conflict, resolve by taking main's version).
- Verified: full GCC 13.3 sweep 34 TUs zero errors; full Clang 18.1.3
  sweep (JUCE recommended Clang flags) zero errors; Python 113 tests OK.
- POST-#34 (5 Dec 23:02 CT): PR #34 merged as 3ceeff4, all 3 CI green.
  Rebased cleanly onto 3ceeff4 (NO conflict — the identical placeholder
  hunk folded in); brief base updated to 3ceeff4 + 16 remote heads
  (commit 47991f0). PUSHED: head **47991f0**. New CI runs:
  Windows 47481837387, Linux+macOS 47481837306 (pending at push).
- ROUND 2 (5 Dec 00:16 CT): Linux FAILED on run 47481837306 — in VENDORED
  Tracktion/JUCE code, not TCS code: -Werror=ignored-qualifiers
  (tracktion_WaveNode.cpp:567), -Werror=maybe-uninitialized
  (tracktion_LaunchHandle.cpp:162-163,269, C++ — the old C-only opusfile
  carve-out did not cover it), -Werror=unknown-pragmas (SoundTouch
  `#pragma omp parallel`, OpenMP off). Round-1 local GCC sweep covered
  only TCS's own 34 TUs, not the vendored module TUs — that is the gap.
  Windows + macOS PASSED on 47481837387. Fix (commit 89196bf, PUSHED,
  head **89196bf**): -Werror is NO LONGER target-wide on GCC/Clang.
  -Wall -Wextra stay target-wide (vendored warnings stay visible);
  -Werror applies per-file via set_source_files_properties to
  TCS_OWN_CXX_SOURCES — the exact 33-file union of the .cpp files in
  tcs_core, tcs_core_isolation and AIDAW (verified by comm against the
  target lists). The C-only opusfile carve-out is removed (nothing to
  carve out from anymore). MSVC keeps /WX target-wide (flag line
  untouched — Windows passed with it). New TCS .cpp files must be added
  to TCS_OWN_CXX_SOURCES or they silently escape the gate (commented
  in CMakeLists.txt). Verified locally in a scratch worktree with the
  pinned submodules (JUCE d60b7a7, Tracktion c629312) and a real
  `cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`: compile_commands.json shows 39
  TCS TU entries with -Werror and 168 third_party TUs without it, zero
  problems; the three previously-failing module TUs compile clean with
  their exact CI commands (model_1, playback, timestretch — exit 0),
  and the negative control (playback TU with -Werror appended) fails
  with exactly the CI error (WaveNode.cpp:567 ignored-qualifiers).
  Python 113 tests OK. New CI runs: Windows 47487985288,
  Linux+macOS 47487985750 (in progress at push).

### PR #29 (Batch 6) — RED on all 3 platforms, fix commit e60d2e4 (PUSHED)
- Red cause: (1) RenderOptions NSDMI `int timeoutMs = 0;` cannot be used
  by a default argument `= {}` on the enclosing class's member functions
  (GCC + Clang agree; local repro proved the C++ rule). (2)
  `runDispatchLoopUntil` does not exist in the default JUCE 9 build —
  it is declared/defined only under `#if JUCE_MODAL_LOOPS_PERMITTED`,
  which defaults to 0 in JUCE 9.0.5 (juce_PlatformDefs.h).
- Fix (3 files, +26/−4, commit e60d2e4, pushed with --force-with-lease
  after the STEP 0 rebase onto c14e19b replaced the stale remote tip
  5619ab7): explicit `RenderOptions() : timeoutMs (0) {}` (default 0 =
  wait until finished, unchanged; also covers the 5th = {} site in
  WaveformEditorComponent.h:58); define JUCE_MODAL_LOOPS_PERMITTED=1 on
  tcs_core, tcs_core_isolation, AIDAW (documented opt-in for the nested
  message pump; must stay uniform — MessageManager's class definition
  differs with it). NO wait redesign was needed — the pump is real JUCE
  9 API, only compiled out. Also renamed LambdaJob ctor param `jobName`
  -> `name` (shadows inherited ThreadPoolJob::jobName; caught by the
  local strict-flag check, would have fired once #28's -Werror lands).
- Verified: g++ 13.3 + clang++ 18.1.3 syntax-check of MixdownExporter.cpp
  clean under full CI-equivalent flag sets (without the modal flag the
  runDispatchLoopUntil error reproduces); Python 113 tests OK.
- STILL TO DO after PR #34 merges: rebase onto post-#34 main,
  force-with-lease push, watch new CI.
- POST-#34 (5 Dec 23:02 CT): PR #34 merged as 3ceeff4, all 3 CI green.
  Rebased cleanly onto 3ceeff4 (no conflicts — b6 never touched the
  placeholder lines; the #34 fix arrives via the rebase, verified
  `gameForgeToggleButton` / `rpgBoardToggleButton` present, zero
  Placeholder refs). PUSHED with --force-with-lease: head **4702e39**.
  New CI runs: Windows 47481837729, Linux+macOS 47481837686 (pending
  at push). The earlier runs 47479826953/47479826952 failed on the old
  main break, as expected — superseded by these.
- ROUND 2 (5 Dec 00:16 CT): ALL THREE platforms FAILED on runs
  47481837729 / 47481837686 — one error: RenderProgressWindow.cpp:15,
  `requestCancel()` is private within this context.
  RenderProgressContent is a SEPARATE class from RenderProgressWindow
  (its Cancel button calls owner.requestCancel()), but requestCancel()
  was declared private in RenderProgressWindow.h:40. Round-1 local
  compile checks evidently never compiled this file. Fix (commit
  3e7d7f5, PUSHED, head **3e7d7f5**): requestCancel() moved to public —
  it is the window's deliberate cancel entry point (the button IS its
  UI), so public is the honest fix. No other change — the RenderOptions
  ctor and the JUCE_MODAL_LOOPS_PERMITTED flag were correct and are NOT
  the failure. Verified locally in a scratch worktree with the pinned
  submodules and a real cmake configure: RenderProgressWindow.cpp
  compiles clean with its exact CI command under g++ 13.3
  (object file produced, exit 0). No clang++ on this VM — CI covers
  Clang/macOS. Python 113 tests OK. New CI runs: Windows 47487977073,
  Linux+macOS 47487976995 (in progress at push).

## Phase 2 — Local-model specs (DONE)

Spec pack: `~/workspace/toxic-creationz-reconciliation-local-model-specs-2026-12-04.md` (written 5 Dec 2026 ~00:19 UTC by the coordinator). 8 specs, each with finding, file:line, exact change (copy-ready YAML/code), acceptance criteria, WO §3 verification commands:
- S-1 (D4): ASAN CI job in `windows-build.yml` — exact job YAML, MSVC-only (`TCS_ENABLE_ASAN` instruments MSVC builds only).
- S-2 (D3 workflow half): Windows log scan extended to `LNK####` (compiler side already enforced by Batch 5's `/WX`/`-Werror` — spec notes this status change); belt-and-braces warning gate in the cross-platform workflow.
- S-3 (D11): CI triggers on all branches — exact `on:` block for both workflows (`push: [main, dev/**]`, `pull_request:` unfiltered).
- S-4 (D6): CI `pip install -r mcp/requirements.txt` in all three jobs + remove the FastMCP/pydantic fakes from `mcp/test_mcp_server.py:44-91` — land in ONE PR (un-stubbed suite fails in CI without the install step). Known stub-behavior difference flagged: real pydantic `model_dump()` includes defaults, the stub omits them.
- S-5 (D5): Catch2 C++ test target — FetchContent (pin a verified v3 tag), `enable_testing()`, headless `tcs_tests` console app, first ~10 tests from smoke-covered DSP/math logic, `ctest` step in cross-platform CI first.
- S-6 (A-m1 residuals): VintageSampler `sourceSampleRate` (plain double, cross-thread) + `voices` array reset — fix via the A-M1 suspend protocol / atomics, no audio-thread mutex.
- S-7 (Batch 1 residual): `askSync` clears the shared `cancelled` flag — scope it to the sync path so an RPC can't revive a cancelled panel request.
- S-8 (Batch 6 live verification): progress/cancel behavior on a Windows run — 5-check acceptance list (progress window + responsiveness, cancel leaves no partial file/undo entry, stem/normalize cancel, IPC 30 s end-to-end, waveform summary swap without flash/flicker).

## Findings determined NOT fixable as written

(none yet)
