# Toxic Creationz Studio — Local-Model Reconciliation Spec Pack — 2026-12-04

- **Repo:** GhostMan612/toxic-creationz-studio, `main` at `a407e7b` (v2.3.0 + PR #22 D1 merged)
- **Source:** adversarial deep-audit 4 Dec 2026, report `~/workspace/toxic-creationz-audit-2026-12-04.md` (NOT RECONCILED — 3 MAJOR + 28 MINOR). The 3 MAJORs are PRs #20/#21/#22; the 28 MINORs are fixed in batches 1–6 (branches `fix/audit-minor-batch1-ghost-rpc` … `fix/audit-minor-batch6-threadpool-renders`). This pack specs ONLY what could not be done from the Linux VM.
- **Why these are specs, not PRs:** (a) `.github/workflows/*` files cannot be pushed from this VM — the token lacks `workflow` scope (git data API tree creation 404s on those paths; same fate as the Tagger M7 patch). Apply workflow edits via Glenn's browser/laptop or a token with workflow scope. (b) D5 needs a Windows build loop to iterate. (c) S-6/S-7 are small follow-ups best done with a build loop. (d) S-8 needs a live Windows run.

## How to verify any spec (WO §3 commands)

```powershell
git checkout -b <spec-branch> main

python -B -m py_compile mcp/daw_mcp_server.py mcp/ai_audio_worker.py mcp/test_mcp_server.py
python -B -m unittest discover -s mcp -p "test_*.py" -v

$CM = "C:\Users\612co\AppData\Local\Microsoft\WinGet\Links\cmake.exe"
& $CM -B build -S . -G "Visual Studio 17 2022" -A x64
& $CM --build build --config Release --target tcs_core_isolation AIDAW -j 8

for ($i = 1; $i -le 5; $i++) {
    & ".\build\AIDAW_artefacts\Release\AI DAW.exe" --smoke-test
    if ($LASTEXITCODE -ne 0) { throw "Smoke test failed on run $i with exit $LASTEXITCODE" }
}
echo "5X_RELEASE_SMOKE=PASS"

& $CM -B out/asan -S . -G "Visual Studio 17 2022" -A x64 -DCMAKE_CXX_FLAGS="/fsanitize=address /Zi"
& $CM --build out/asan --config RelWithDebInfo --target tcs_core_isolation AIDAW -j 8
# Copy clang_rt.asan_dynamic-x86_64.dll beside out/asan/AIDAW_artefacts/RelWithDebInfo/AI DAW.exe and run --smoke-test
Remove-Item -Recurse -Force out/asan

.\scripts\package-windows.ps1 -BuildConfig Release -OutputDir dist

git add CMakeLists.txt src/ mcp/ docs/SHARED_BRIEF.md .github/workflows/
git commit -m "<spec>: <one-line description>"
git -c credential.helper= -c credential.helper='!gh auth git-credential' push -u origin <spec-branch>
```

---

## S-1 — D4: ASAN CI job (workflow file — cannot be pushed from this VM)

- **Finding:** D4 (MINOR). `CMakeLists.txt:14` — `option(TCS_ENABLE_ASAN "Instrument MSVC builds with AddressSanitizer" OFF)`; neither workflow passes `-DTCS_ENABLE_ASAN=ON`. The ASAN gate in `docs/SHARED_BRIEF.md:255` is manual-only, so a memory-bug regression passes all workflows green. (Note: the option instruments **MSVC builds only** — the job belongs on Windows, not Linux/macOS.)
- **File:** `.github/workflows/windows-build.yml` — add a second job after `build-and-smoke-test`.
- **Exact change** (append this job to the file):

```yaml
  asan-smoke-test:
    # AddressSanitizer gate (audit D4): reproduces the manual ASAN check on
    # every push/PR so a memory-bug regression cannot pass CI green.
    runs-on: windows-2022

    steps:
    - name: Checkout repository with submodules
      uses: actions/checkout@v4
      with:
        submodules: recursive

    - name: Configure CMake (VS 2022 x64, ASAN)
      run: cmake -B out/asan -S . -G "Visual Studio 17 2022" -A x64 -DTCS_ENABLE_ASAN=ON

    - name: Build RelWithDebInfo (ASAN)
      run: cmake --build out/asan --config RelWithDebInfo --target tcs_core_isolation AIDAW -j 4

    - name: Run headless smoke test under ASAN
      shell: pwsh
      run: |
        $exe = "out\asan\AIDAW_artefacts\RelWithDebInfo\AI DAW.exe"
        $asanDll = Get-ChildItem -Path "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Tools\MSVC" -Recurse -Filter "clang_rt.asan_dynamic-x86_64.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($null -eq $asanDll) { throw "ASAN runtime DLL not found under MSVC tools" }
        Copy-Item $asanDll.FullName (Split-Path $exe -Parent)
        & $exe --smoke-test
        if ($LASTEXITCODE -ne 0) { throw "ASAN smoke test failed with exit $LASTEXITCODE" }
```

- **Acceptance:** the new job runs on every push/PR to `main`, builds green, and runs `--smoke-test` to completion with no ASAN report on stderr. (If the MSVC tools path differs on the runner, locate the DLL with `vswhere` instead of the hard-coded path above — the exact path is the only part allowed to vary.)
- **Verification:** push a branch with this job, open a PR, confirm the `asan-smoke-test` check appears and passes. As a tripwire, temporarily introduce a use-after-free in a scratch commit and confirm the job fails — then revert it.

---

## S-2 — D3 workflow half: warning gates (workflow files — cannot be pushed from this VM)

- **Finding:** D3 (MINOR). No warnings-as-errors anywhere; the "zero-warnings invariant" rested on a Windows-only `warning C\d+` log scan. **Status change since the audit:** Batch 5 (`fix/audit-minor-batch5-docs-packaging-cmake`) already enabled `/WX` (MSVC) + `-Werror` (GCC/Clang) in `CMakeLists.txt` and removed `-Wno-unused-parameter`, so the compiler side is now enforced by CMake on every platform. What remains for the workflow half: (a) the **linker** side — `/WX` as a compile option does not cover `LNK####` linker warnings; (b) a belt-and-braces gate in the cross-platform workflow documenting the invariant.
- **Files:** `.github/workflows/windows-build.yml`, `.github/workflows/cross-platform-build.yml`.
- **Exact change (a) — Windows, extend the existing scan** (`windows-build.yml`, "Build Release" step). Replace:

```powershell
        if (Select-String -Path build/release-build.log -Pattern 'warning C\d+' -Quiet) {
          throw "Release build emitted compiler warnings"
        }
```

with:

```powershell
        if (Select-String -Path build/release-build.log -Pattern 'warning C\d+' -Quiet) {
          throw "Release build emitted compiler warnings"
        }
        if (Select-String -Path build/release-build.log -Pattern 'warning LNK\d+' -Quiet) {
          throw "Release build emitted linker warnings"
        }
```

- **Exact change (b) — cross-platform, add a warning gate step** to both the `macos-release` and `linux-release` jobs, after the "Build core isolation and desktop app" step:

```yaml
    - name: Fail on build warnings
      run: |
        cmake --build build --config Release --target tcs_core_isolation AIDAW -j 4 2>&1 | tee build/release-build.log
        if grep -E "warning: " build/release-build.log; then
          echo "::error::Build emitted warnings (see log above)"
          exit 1
        fi
```

(Keep the existing plain build step as-is and add this as a second, logging build — or redirect the existing build's output to the log and gate on it. Either shape is acceptable; the gate must fail the job when a `warning: ` line appears. Note `-Werror` in CMakeLists already fails the build on warnings, so this step is a backstop and a readable record, not the primary enforcement.)

- **Acceptance:** both workflows fail a build that emits a `warning C\d+`, `warning LNK\d+` (Windows), or `warning: ` (macOS/Linux) line. The gate is visible as its own step/check in the Actions UI.
- **Verification:** push a branch with the edits, open a PR, confirm the checks run. Tripwire: add a deliberate unused-variable warning in a scratch commit and confirm the job fails — then revert it.

---

## S-3 — D11: CI triggers on all branches (workflow files — cannot be pushed from this VM)

- **Finding:** D11 (MINOR). Both workflows trigger only on `push` / `pull_request` to `main`. A PR targeting any other branch (e.g. a stacked PR targeting `dev/*`) gets NO CI until it is retargeted at `main`. (Matches current convention — all merges go to `main` — but stacked work builds nowhere.)
- **Files:** `.github/workflows/windows-build.yml`, `.github/workflows/cross-platform-build.yml`.
- **Exact change** — in both files, replace the `on:` block:

```yaml
on:
  push:
    branches: [ main ]
  pull_request:
    branches: [ main ]
```

with:

```yaml
on:
  push:
    branches: [ main, 'dev/**' ]
  pull_request:
```

(For `cross-platform-build.yml`, keep the existing `workflow_dispatch:` entry above `push:`.) This runs CI on pushes to `main` and any `dev/*` branch, and on pull requests targeting **any** branch. Do NOT add a `push` trigger for `fix/**` or other short-lived branches — PRs cover those once opened.

- **Acceptance:** opening a PR from a `fix/*` branch targeting a `dev/*` branch produces CI runs on that PR; pushing to a `dev/*` branch produces CI runs. CI still runs on `main` pushes exactly as before.
- **Verification:** open a test PR targeting a `dev/*` branch from a scratch branch and confirm checks appear; close it without merging.

---

## S-4 — D6: CI installs requirements + un-stub the suite, atomically (workflow + test change — land together)

- **Finding:** D6 (MINOR). No `pip install` step in either workflow. `mcp/test_mcp_server.py:44-91` (`_load_daw_mcp_server()`) injects a fake `FastMCP` (no-op `tool()` decorator) and a fake `pydantic` (only when real pydantic is absent) into `sys.modules`, so tool registration, `BaseModel` validation, and server startup against real `mcp>=1.2.0` / `pydantic>=2.0.0` are never validated in CI. The README setup path (`pip install -r mcp/requirements.txt`, then run the server) is an untested path.
- **Files:** `.github/workflows/windows-build.yml`, `.github/workflows/cross-platform-build.yml`, `mcp/test_mcp_server.py`.
- **Exact change (a) — workflow step**, added immediately before the "Run Python MCP Unit Tests" step in all three jobs (Windows job, macOS job, Linux job):

```yaml
    - name: Install MCP dependencies
      run: python -m pip install -r mcp/requirements.txt
```

(Windows job: `python`; macOS/Linux jobs: `python3 -m pip install -r mcp/requirements.txt`. The pins are `mcp>=1.2.0,<2`, `pydantic>=2.0.0,<3` per Batch 4 — `mcp` 2.3.0 exists and v2 renames `FastMCP` → `MCPServer`, so the `<2` bound is load-bearing.)

- **Exact change (b) — test change**, in `mcp/test_mcp_server.py`, function `_load_daw_mcp_server()` (`:44-91`): delete the `_StubFastMCP` / `_StubBaseModel` / `_stub_field` injection entirely and load `daw_mcp_server.py` with the real `mcp.server.fastmcp.FastMCP` and real `pydantic` on the path (i.e. plain `importlib` load with no `patch.dict(sys.modules, stubs)`). Then run the full suite against the real deps and fix what breaks. **Known stub-behavior difference to expect** (found by Batch 4): the stub `BaseModel.model_dump()` omits fields not passed explicitly (it dumps only `__dict__`), while real pydantic includes defaults — at least one Batch 4 test passes `velocity=90` explicitly for this reason; re-check every test that constructs a `BaseModel` with omitted fields and adjust the test (not the server) to real-pydantic behavior.
- **Acceptance:** the suite passes against the REAL `mcp` + `pydantic` installed from `mcp/requirements.txt` (no `sys.modules` fakes left in the file — grep for `_StubFastMCP` / `_StubBaseModel` returns zero hits); the workflow install step runs before the test step in all three jobs.
- **Verification:** run the suite locally with real deps installed (`pip install -r mcp/requirements.txt`, then `python -B -m unittest discover -s mcp -p "test_*.py" -v`) — expect 112 tests (post-Batch 4 count) to pass. **Land (a) and (b) in ONE PR** — the un-stubbed suite fails in CI without the install step, and the install step alone changes nothing without the un-stubbing.

---

## S-5 — D5: Catch2 C++ test target (needs a Windows build loop — do not write blind)

- **Finding:** D5 (MINOR). No C++ test target at all — no `add_test`, `enable_testing`, Catch2, or test executable in `CMakeLists.txt`. Only automated C++ verification is `--smoke-test` (Windows CI only, 5 runs). Cross-platform CI builds `AIDAW` on macOS/Linux but never executes it.
- **Files:** `CMakeLists.txt`, new `tests/` directory, `.github/workflows/cross-platform-build.yml` (+ `windows-build.yml` once green).
- **Exact change:**
  1. Fetch Catch2 via `FetchContent` (pin a v3 release — verify the current stable tag at build time; v3.7.x was current when this spec was written — do NOT pin a version you have not verified exists). `FetchContent_MakeAvailable(Catch2)`, `enable_testing()`.
  2. Add a headless console test target (do NOT put GUI code in it — keep it in the `tcs_core_isolation` spirit): e.g. `juce_add_console_app(tcs_tests)` linking `tcs_core` + `Catch2::Catch2WithMain`, with `ScopedJuceInitialiser_GUI` in its `main()` (required for headless JUCE tests per the handbook).
  3. First tests (start from logic already covered by smoke tests, so expected values are known): `MusicTheoryEngine` chord intervals + Euclidean patterns; DSP math (gain / EQ coefficient sanity); SFX render determinism (same seed → byte-identical buffer, seed 42). Keep the first batch to ~10 tests — the harness is the deliverable, not exhaustive coverage.
  4. `add_test(NAME tcs_tests COMMAND tcs_tests)` and a CI step `ctest --test-dir build --output-on-failure` in the cross-platform workflow (Linux + macOS first). Add the same `ctest` step to `windows-build.yml` only after it is green on the other two platforms.
- **Acceptance:** `ctest` runs green on Linux + macOS in CI; the test target contains no GUI code (the D1 isolation scan stays green); `--smoke-test` still passes 5× on Windows.
- **Verification:** build + `ctest` locally on Windows first (iterate there — that is why this is a spec, not a blind PR), then push and confirm the CI `ctest` step appears and passes. Do NOT merge a Catch2 harness that has never executed anywhere.

---

## S-6 — A-m1 residuals: VintageSampler cross-thread races left by the A-M1 fix (needs a build loop)

- **Finding:** residual flagged by the A-M1 builder (PR #20) and deliberately left out of that PR's scope. Two plain-member cross-thread accesses remain in `VintageSamplerPlugin` (`src/HardwareRackPlugins.h`), same class as audit finding A-m1:
  1. `sourceSampleRate` (plain `double`) is written on the message thread in both `buildStarterStab()` and `loadIntoBuffer()`, and read per block on the audio thread (`rateScale = sourceSampleRate / lastSampleRate`).
  2. The `voices` array (`std::array<Voice, 8>`) is reset on the message thread in both builders while the audio thread iterates it (fixed-size array, no pointers — glitch risk at worst, no UAF, which is why it was left).
- **File:** `src/HardwareRackPlugins.h` (only).
- **Exact change:** (1) make `sourceSampleRate` an `std::atomic<double>` (or publish it through the same atomic `shared_ptr` swap that now carries the sample buffer — either is acceptable; do not introduce a mutex on the audio thread). (2) For `voices`: reset them through the A-M1 suspend protocol if it exists on the branch you base on (PR #20 replaced the swap with a suspend flag + block-counter handshake — read the merged code first), or gate the reset on the same flag the audio thread checks. Do NOT widen the diff beyond this plugin.
- **Acceptance:** no plain-member cross-thread reads/writes remain in `VintageSamplerPlugin` (grep `sourceSampleRate` / `voices` and confirm every access is atomic or protocol-gated); `--smoke-test` still passes 5×; the WO-016 smoke assertions (including the A-M1 reset/failed-load assertions) still pass.
- **Verification:** WO §3 commands above (cmake build, 5× smoke, ASAN). CI on the PR is the build gate.

---

## S-7 — Batch 1 residual: `askSync` clears the shared cancel flag (needs a build loop)

- **Finding:** residual flagged by the Batch 1 builder (branch `fix/audit-minor-batch1-ghost-rpc`, C-01). `GhostBrain::askSync()` (`src/GhostBrain.cpp`) does `cancelled.store(false)` so a stale cancel cannot make a fresh sync attempt bail out before its first socket connect. But `cancelled` is shared with the in-app panel's async path (`run()` / `requestAsync` / `cancel()`): an RPC landing mid-cancel could clear a cancel the user just issued and revive a panel request that should have stayed cancelled.
- **Files:** `src/GhostBrain.cpp`, `src/GhostBrain.h` (only).
- **Exact change:** scope the flag clear to the sync path — e.g. give the sync attempt its own `std::atomic<bool> syncCancelled` that `askSync`/`attemptLlm` consult, leaving the shared `cancelled` flag owned solely by the panel's async path; or snapshot-and-restore the shared flag around the sync attempt. Either shape is acceptable; pick the smaller diff. Do not change the RPC behavior (sync ask, bundle fallback, `"source"` reporting) and do not change the panel's async behavior.
- **Acceptance:** cancelling a panel request while a `ghost.ask` RPC is in flight leaves the panel request cancelled (no revival); `ghost.ask` with `use_llm=true` still answers via Ollama and falls back to the bundle when unreachable; suite + smoke green.
- **Verification:** WO §3 commands above. The race itself needs a targeted test if one can be written headlessly (drive `cancel()` concurrently with `askSync()` and assert the panel callback never fires); if no headless test is feasible, say so in the PR body and rely on code review + CI.

---

## S-8 — Batch 6 live verification: progress / cancel behavior needs a Windows run (cannot be done from this VM)

- **Finding:** Batch 6 (`fix/audit-minor-batch6-threadpool-renders`, audit A-m3) moved mixdown/stem/bounce renders onto a shared `juce::ThreadPool` with a modal `RenderProgressWindow`. The C++ build is CI-gated, but the BEHAVIOR can only be verified with the built app on Windows.
- **What to check (in order):**
  1. Export a real mixdown (Export WAV button): the progress window appears, the bar advances, the UI stays responsive (meters/timers keep moving), and the exported WAV is byte-identical to a pre-Batch-6 export of the same session.
  2. Press Cancel mid-render: the render stops at the next block boundary, no partial file is left behind, no undo entry appears, and the status label reads "Export cancelled".
  3. Bounce a track to stem (context menu) and Normalize a clip (clip menu): same progress/cancel behavior; a cancelled bounce adds no track and no undo entry.
  4. IPC end-to-end via MCP: `audio.export_wav`, `track.bounce_to_stem`, `audio.process_clip` each complete within the 30 s budget and return the same reply shapes as before Batch 6.
  5. Waveform summary: switch clips rapidly — old peaks must stay visible until the fresh summary swaps in (no empty flash), and a stale generation must be dropped (no flicker to the wrong clip's waveform).
- **Acceptance:** all five checks pass on a Windows run. Any failure is a Batch 6 follow-up fix, not a spec — report it with the exact repro (session, clip length, and which check failed).
- **Verification:** manual, on the built `AI DAW.exe` (Release). No code change is expected from this spec unless a check fails.

---

## Not in this pack (already handled elsewhere)

- **D1 (MAJOR)** — merged as PR #22 (`a407e7b`). Nothing to spec.
- **A-M1 / A-M2 (MAJORs)** — PRs #20 / #21, open at spec time. Their CI failures were repaired in Phase 0 (suspend protocol; reload-round-trip fix). Nothing to spec — unless their CI goes red again, in which case the parent hands the failure back.
- **Batch 5 nit** — the refreshed `docs/SHARED_BRIEF.md` says "fifteen remote heads" but the remote had 16 at the time (Batch 5's own branch was counted before it was pushed). Branch counts are transient (branches prune as they merge); correct the count the next time the brief is touched for another reason. Not worth a PR on its own.
- **Batch 5 / Batch 6 overlap** — both branches delete the dead `rebuildSpectrogram` stub (Batch 5 as C-04, Batch 6 as part of its `WaveformEditorComponent` refactor). Whoever merges second will hit a 2-line conflict on that hunk at rebase; resolving it is deleting the same two lines. No spec needed.
