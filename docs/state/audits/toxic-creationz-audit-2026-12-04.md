# Toxic Creationz Studio — Adversarial Deep Audit — 2026-12-04

- **Repo:** GhostMan612/toxic-creationz-studio, `main` at `41694fe` (v2.3.0, merge of PR #19 / WO-039)
- **Date:** 2026-12-04
- **Method:** 4 parallel tracks (A threading/real-time, B APVTS/UI, C wiring/dead code, D build/isolation/packaging), read-only. Handbook lens: `~/workspace/research_notes/cpp-juce-master-handbook-notes.md` (JUCE 8-targeted; TCS is JUCE 9 — every API claim verified against pinned JUCE `d60b7a7` / Tracktion `c629312`, never from memory). Full track files: `~/workspace/toxic-verify/audit/track-A-threading.md`, `track-B-apvts-ui.md`, `track-C-wiring.md`, `track-D-build.md`.
- **Counts:** **3 MAJOR, 28 MINOR = 31 distinct findings** (after dedupe; see §6).

## Verdict: NOT RECONCILED — no green light

The repo is in remarkably good shape for a v2.3.0 — zero TODO/FIXME/stubs in `src/`, no dead RPC handlers, all WO-027–031 + WO-039 features wired, 95/95 Python passing live, both CI workflows green on the merge. But three MAJORs block a green light, and the worst is a genuine crash: the VintageSampler sample buffer is reallocated on the message thread while the audio thread reads it (A-M1), triggerable by the Load WAV / Reset buttons while playing. The other two MAJORs are a per-block heap allocation on the audio thread (A-M2) and an isolation boundary that does not hold at link level (D1).

## Top 10 — ranked fix-PR candidates

| # | Finding | Fix sketch (one line) |
|---|---|---|
| 1 | **A-M1** VintageSampler UAF race — `HardwareRackPlugins.h:650,694` | Swap the sample buffer via `std::shared_ptr<const AudioBuffer<float>>` exchanged atomically (audio thread holds a local copy for the block), or suspend the plugin while loading. |
| 2 | **A-M2** RpgSoundboard heap Strings per block — `RpgSoundboardPlugin.h:190` | Parse the biome once on the message thread into an `std::atomic<int>` (same pattern the plugin already uses for trigger velocities/mask). |
| 3 | **D1** Isolation boundary porous — `CMakeLists.txt:87-90,119` | Enforce for real (compile-time `#error` guard header or a CI step failing if a GUI header/`juce_gui_basics` lands on the isolation link line) or narrow the claim to "no TCS UI code, VST3 off". |
| 4 | **A-m1** `CachedValue` read on audio thread — `VocalPitchTunerPlugins.h:126-130`, `RpgSoundboardPlugin.h:190,198,200` | Read parameters via `AutomatableParameter::getCurrentValue()` (verified atomic) like the other 15 plugins. |
| 5 | **C-02** `ghost.get_state` hard-codes Ollama unreachable — `DawIpcServer.cpp:3229-3230` | Return `GhostBrain::wasReachable()` / `getModel()` instead of constants `false` / `"qwen2.5:3b"`. |
| 6 | **A-m3** Mixdown/bounce renders freeze the UI — `MixdownExporter.cpp:149,222` | Drive the `RenderTask` on a `juce::ThreadPool` with progress + cancel instead of an inline busy loop on the message thread. |
| 7 | **C-01** `ghost.ask` ignores `use_llm` — `DawIpcServer.cpp:3245-3265` | Honour the flag in the handler (route to `GhostBrain` when true) or drop it from the MCP tool signature. |
| 8 | **D4** ASAN never runs in CI — `CMakeLists.txt:14` | Add a CI job with `-DTCS_ENABLE_ASAN=ON` running `--smoke-test` so the manual ASAN gate is reproduced on every push. |
| 9 | **D6 + D7** MCP suite stubs real deps; 12 tools untested — `mcp/test_mcp_server.py:44-91` | `pip install -r mcp/requirements.txt` in CI and test against real FastMCP/pydantic; add wrapper tests for the 12 uncovered tools. |
| 10 | **D3** No warnings-as-errors — `windows-build.yml:26-30` | Enable `/WX` + `-Werror`, extend the log scan to `LNK####`, and add a warning gate to the cross-platform workflow. |

---

## Track A — Threading & real-time safety (2 MAJOR, 5 MINOR)

Scope note: there is no `processBlock()` in this repo — all DSP is `te::Plugin::applyToBuffer()` (17 implementations audited). Every API claim verified against pinned JUCE `d60b7a7` / Tracktion `c629312`.

### MAJOR

#### A-M1 — VintageSampler sample buffer reallocated on the message thread while the audio thread reads it (UAF / crash risk) — VERIFIED
- `HardwareRackPlugins.h:463,540-541` — audio thread reads `sampleBuffer` every block (`sampleBuffer.getSample (0, frame)`).
- `HardwareRackPlugins.h:694` — `sampleBuffer.setSize (numCh, frames, false, true, true);` in `loadIntoBuffer()`; `:650` — `sampleBuffer.setSize (2, frames);` in `buildStarterStab()`. `setSize` frees the old channel data.
- Triggerable while playing via Load WAV / Reset: `HardwarePluginEditors.cpp:384,394`, `StudioPluginWindow.h:528,552`. Same exposure in `paint()`: `HardwarePluginEditors.cpp:433` reads the buffer for preview during a load.
- Fix direction: atomic `shared_ptr` swap or suspend-while-loading. (Crash not reproduced — read-only audit.)

#### A-M2 — `RpgSoundboardPlugin::applyToBuffer` allocates heap Strings on the audio thread, every block — VERIFIED
- `RpgSoundboardPlugin.h:190` — `const int requestedBiome = parseBiome (biomeValue.get());` once per render block.
- `RpgSoundboardPlugin.h:42-48` — `parseBiome` does `raw.trim().toLowerCase()` — two heap `String` allocations per block. Only allocation found in any of the 17 render paths. The plugin already owns the correct pattern for its other input (`triggerVelocities`/`triggerMask` atomics, `:349-350`).

### MINOR

#### A-m1 — `AutoPitchPlugin` and `RpgSoundboardPlugin` read `juce::CachedValue` directly on the audio thread — VERIFIED
- `VocalPitchTunerPlugins.h:126-130` (`keyValue.get()`, `scaleValue.get()`, `retuneSpeedValue.get()`, `humanizeValue.get()`, `mixValue.get()`); `RpgSoundboardPlugin.h:190,198,200` (`biomeValue.get()`, `ambientValue.get()`, `moodValue.get()`).
- Verified in JUCE 9 (`juce_CachedValue.h:226`): `get()` returns a copy of a plain member, no synchronisation — formal data race. Every other plugin uses `AutomatableParameter::getCurrentValue()`, verified atomic in Tracktion (`tracktion_AutomatableParameter.h:112,462`).

#### A-m2 — `ScopedNoDenormals` missing from all 17 `applyToBuffer()`s — VERIFIED (absence by grep: 0 hits)
- Mitigated live: Tracktion disables denormals at the top of its device callback (verified, `tracktion_DeviceManager.cpp:2371`). Gap is defence-in-depth for plugins with decaying one-pole state (`CvEnvelopeFollowerPlugin::envelope`, `SidechainCompressorPlugin::envPeak`, `VocalChannelPlugin` envelopes) when called outside that callback (smoke tests, offline renderer — renderer coverage INFERRED, not verified).

#### A-m3 — All mixdown / stem / bounce renders run synchronously on the message thread (UI freezes) — VERIFIED
- `MixdownExporter.cpp:149,222` — `while (task.runJob() == juce::ThreadPoolJob::jobNeedsRunningAgain)` driven inline instead of posted to a `ThreadPool`. Callers: `MainComponent.cpp:2453` (Export WAV button), `DawIpcServer.cpp:1211,1235` (IPC, client waits up to the 30 s budget), `ArrangementView.cpp:1065`. Same shape for clip bounce (`DawIpcServer.cpp:974`, `ArrangementView.cpp:1179`) and `WaveformEditorComponent::reloadWaveformSummary` (`:216`, full file re-read on selection change).

#### A-m4 — `DawIpcServer` posts `callAsync` with a bare `[this]` capture — VERIFIED (safe today by construction; fragile)
- `DawIpcServer.cpp:379-383` — `juce::MessageManager::callAsync ([this, flag] { ... servicePendingRequestsOnMessageThread(); });`. Safe only because the destructor stores `false` into the flag before destroying members and both run on the message thread. Note `startListening()` (`:262`) replaces `aliveFlag` with a new shared_ptr, so a lambda posted under a previous session holds a stale flag. Robust fix: capture a `weak_ptr`, not raw `this`.

#### A-m5 — Generic plugin editors capture the plugin by reference in async FileChooser lambdas; only the editor is SafePointer-guarded — INFERRED
- `StudioPluginWindow.h:493-499` (`[safeThis, &sampler]`), `:539` (`[safeThis, &vintage]`). The `SafePointer` guards the editor, not the referenced plugin. Most likely safe in practice (same-thread, editor dies with plugin) but the capture is the unguarded half. Fix: capture a `te::Plugin::Ptr`. (Also flagged by Track B as part of B-2a; counted once here.)

### Checked and clean (Track A)
- No UI calls, locks, file I/O, `DBG()`, or network in any `applyToBuffer()` except A-M2; 0 `repaint()` from the audio thread (all 103 sites message-thread).
- Meter paths are atomic-write + 30 Hz `Timer` poll; no `VBlankAttachment` / `AbstractFifo` exists in the repo (0 hits each) — Timer is the handbook's documented fallback, not a violation. SFX Forge / BGM have no audition meter at all.
- All other `callAsync`/async sites correctly `SafePointer`-guarded (incl. `GhostBrain` worker with destructor `cancel()`+`join()`, VST3 scan thread with generation guard).
- **Monitor callback exoneration (verified, not assumed):** `UiSoundService::renderCallbackBlock` fills outputs with 0, which looked like it would wipe the DAW mix — but JUCE 9 gives later callbacks a scratch buffer whose output is *added* into the real outputs (`juce_AudioDeviceManager.cpp:2210-2260`), so UI sounds are summed, not destructive. The `ScopedTryLockType` skip-if-locked is also correct.
- `LoudnessMeter` never runs on the audio thread (all callers offline). No raw sample buffers passed across threads.

---

## Track B — APVTS & UI components (0 MAJOR, 4 MINOR)

Headline: **there is no APVTS anywhere in the tree** — zero hits for `Attachment`, `AudioProcessorValueTreeState`, or `createParameterLayout`. Handbook crash pitfall #2 cannot occur. Knobs bind via manual `onValueChange` lambdas + timer polling (30 Hz `HardwareEditorBase`, 10 Hz `GenericTracktionPluginEditor`).

### MINOR

#### B-2a — `GenericTracktionPluginEditor` dtor clears no control callbacks — VERIFIED
- `StudioPluginWindow.h:134-138` — dtor only `stopTimer()`s and resets the chooser; nulls none of the ~15 `[this]`-capturing callbacks. The one editor that skips the codebase's own null-in-dtor convention. No live crash established (JUCE control destructors don't invoke callbacks). (Its `&synth`/`&sampler`/`&vintage` reference captures are counted under A-m5.)

#### B-2b — `ChannelStrip` / `MasterStrip` dtors detach the meter client but clear no control callbacks — VERIFIED
- `MixerComponent.cpp:168-171` (`detachMeterClient()` only — itself correct, `:203-209` calls `removeClient`) and `:827-830`. EQ/pan/volume `onValueChange` and all button `onClick`s left live until member destruction. No live crash established.

#### B-2c — `MidiKeyboardDock` and `MainComponent` dtors leave some `[this]` callbacks un-nulled — VERIFIED
- `MidiKeyboardDock.cpp:33-37` misses `trackSelector.onChange` (`:24-27`); `MainComponent.cpp:1684-1770` misses `bpmSlider.onValueChange` (`:1236`) and ~30 button `onClick`s, despite otherwise being the most thorough dtor in the tree. No live crash established.

#### B-4 — `JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR` missing from ~28 classes — VERIFIED, downgraded to MINOR by base-class verification
- Missing: 7 hardware editors (`HardwarePluginEditors.h:18,75,88,102,116,126,136`), 13 native plugin classes (`CvRackPlugins.h:15,115,240,398,499`; `HardwareRackPlugins.h:38,371,725`; `SidechainCompressorPlugin.h:17`; `VocalChannelPlugin.h:24`; `VocalPitchTunerPlugins.h:19`; `RpgSoundboardPlugin.h:17`), `StudioLookAndFeel`, `StudioUIBehaviour`, 8 nested/helper classes.
- Downgrade reason (verified against pinned headers): `juce::Component` (`juce_Component.h:2777`, JUCE `d60b7a7`), `te::Plugin` (`tracktion_Plugin.h:657`, Tracktion `c629312`), and `juce::LookAndFeel` (`juce_LookAndFeel.h:298`) all declare the macro — only per-class leak attribution is lost. Sole genuinely uncovered class: `StudioUIBehaviour` (`StudioPluginWindow.h:796`), since `te::UIBehaviour` has no macro in the pinned header.

### Checked and clean (Track B)
- APVTS destroy order: vacuous (no APVTS). Default member init: only 3 candidates, all initialized on every path (`GhostWalkthroughs.h:19`, `MusicTheoryEngine.h:44-45`, `PluginLinksComponent.h:20`).
- ComboBox IDs: no ID 0 anywhere; all start at 1. LookAndFeel lifetime: sole `setLookAndFeel` is `MainComponent.cpp:208` on the first-declared member, cleared at `:1723`.
- Every timer stopped and every listener removed in its dtor; all async menus/choosers use `SafePointer`.

---

## Track C — Wiring, dead code, stubs (0 MAJOR, 10 MINOR)

### MINOR

#### C-01 — `ghost.ask` RPC silently ignores the `use_llm` parameter — VERIFIED
- `mcp/daw_mcp_server.py:999-1004` — tool defaults `use_llm=True` and sends it; `DawIpcServer.cpp:3245-3265` — handler reads only `question` and always calls `GhostKnowledge::answer`, result always `"source", "bundle"`. In-app panel does use the real LLM path (`GhostTutorComponent.cpp:167`), so this is RPC/MCP-only drift. Honour the flag or drop it from the signature.

#### C-02 — `ghost.get_state` hard-codes Ollama status and model instead of probing — VERIFIED
- `DawIpcServer.cpp:3229-3230` — `res->setProperty ("ollama_reachable", false); res->setProperty ("model", "qwen2.5:3b");`. Reachability is tracked (`GhostBrain.cpp:74` does `reachable.store (true, …)`) but never read; `GhostBrain::setModel`/`getModel` never called (see C-05). Any MCP consumer trusting `get_ghost_state` gets false telemetry.

#### C-03 — `vo.get_script` RPC has no MCP tool calling it — VERIFIED
- `DawIpcServer.cpp:2595-2623` (real handler body). 59/60 RPC methods are called from MCP; this is the only gap, called only by smoke tests (`Main.cpp:3948,4016`). Agents can write VO scripts via MCP but can't read them back.

#### C-04 — `WaveformEditorComponent::rebuildSpectrogram` is an empty dead stub — VERIFIED
- `WaveformEditorComponent.cpp:326` — `void WaveformEditorComponent::rebuildSpectrogram (const juce::AudioBuffer<float>&) {}`. Declared at `:75` in the header, zero callers. Only genuinely empty function body in `src/` (outside legitimate virtual no-ops). The spectrogram feature works — real FFT build is inline at `:292-322`. Delete declaration + definition.

#### C-05 — Dead public APIs in `GhostBrain`, `MusicTheoryEngine`, `GhostKnowledge` — VERIFIED
- `GhostBrain.h:37-39` — `wasReachable()`, `setModel()`, `getModel()` have zero callers.
- `MusicTheoryEngine.h:157` — `chordTones(...)` zero callers; its helper `chordIntervals` (`:138`) is called only from `chordTones` (`:160`) — dead as a unit.
- `GhostKnowledge.h:31,36` — `sections()` and `allSectionsText()` zero callers.

#### C-06 — `docs/SHARED_BRIEF.md` is stale relative to merged main `41694fe` — VERIFIED
- `:3` — "Current base: `origin/main` / tag `v2.2.0` at `a17e701`; WO-001–WO-038 are merged." Main is now `41694fe` (merge of PR #19, WO-039).
- `:4-7`, `:189` — WO-039 described as "implemented and locally verified in PR #19 … not merged". PR #19 is merged.
- `:194-198` — reconciliation predates the merge. `:225-226` — "thirteen version tags v1.0.0–v2.2.0" — a `v2.3.0` tag exists, so fourteen.

#### C-07 — Two smoke-test size assertions are tautological — VERIFIED
- `Main.cpp:5175-5180` (WO-031) and `:5191-5197` (WO-032) — `panel.setSize (640, 460)` then `if (panel.getWidth() != 640 …)` cannot fail on a plain `juce::Component`. Each block also contains real assertions, so the block as a whole is not vacuous.

#### C-08 — `generate_vo_line` filenames use salted `hash()`, not reproducible across restarts — VERIFIED
- `mcp/daw_mcp_server.py:1082` — `output = f"vo_{voice_id}_{abs(hash(text)) % 100000}.wav"`. Python string `hash()` is salted per process, so the same voice + text yields a different filename on every MCP server restart; `% 100000` could silently overwrite on collision. Use `hashlib` (e.g. SHA-256 of the text).

#### C-09 — Toggle buttons named `*Placeholder` are wired, but the names lie — VERIFIED
- `MainComponent.h:289-290` — `gameForgePlaceholder`, `rpgBoardPlaceholder`. Both fully wired (`MainComponent.cpp:946-950`, `:1002-1006`; layout persistence `:1434-1435, :1495-1496`). Leftover from when the WO-022B switcher called these "Phase 8/9 placeholders only". Rename to `gameForgeToggleButton` / `rpgBoardToggleButton`.

#### C-10 — Doc wording over-claims the sampler faceplate — VERIFIED
- `docs/SHARED_BRIEF.md:62-64` (Phase 12) claims the sampler faceplate has "SP-1200 4×4 pad grid and LCD". The 4×4 grid is real (16 pads, `HardwarePluginEditors.cpp:403-414`). There is no LCD element: the display is a waveform-preview box (`:430-447`) plus a sample-name label (`:399-401`). (The three-headers-missing-from-CMakeLists half of this finding is counted once under D10.)

### Checked and clean (Track C)
- Zero TODO/FIXME/XXX/HACK in `src/`; zero `jassertfalse`; zero MCP calls to nonexistent RPC methods. RPC↔MCP parity: 60 unique RPC methods, 74 `@mcp.tool` functions, 59/60 RPC methods called from MCP (only `vo.get_script`, C-03). No stub RPC handlers.
- Smoke-test integrity: 39 `[SMOKE_TEST] … PASS` blocks, 363 `FAIL` lines; every PASS block contains FAIL lines (min 2, max 50), every FAIL site does `return 1`. Python suite run live: `Ran 95 tests … OK`, matching the 95/95 doc claim.
- WO-027/028/029/030/031/039 all confirmed wired into `MainComponent`/`Main.cpp` (not file-only). Theory counts 12/16/14, 7 UI sounds, 8 plugin links all verified against code.

---

## Track D — Build, isolation & packaging (1 MAJOR, 9 MINOR)

### MAJOR

#### D1 — `tcs_core_isolation` transitively links `juce_gui_extra` / `juce_gui_basics` via Tracktion Engine: the "no desktop UI" boundary does not hold at link level — VERIFIED
- `CMakeLists.txt:119` — isolation target links `tcs_core`; `:87-90` — `tcs_core` links `tracktion_engine` PUBLIC, so every Tracktion dependency propagates.
- Pinned Tracktion `tracktion_engine.h` (`c629312`) declares `dependencies: … juce_gui_extra …`; pinned JUCE `juce_gui_extra.h` (`d60b7a78`) declares `dependencies: juce_gui_basics`; JUCE's CMake helper (`JUCEModuleSupport.cmake:651-652`) turns those into INTERFACE link libraries. So `tcs_core_isolation` → `tcs_core` → `tracktion_engine` → `juce_gui_extra` → `juce_gui_basics`.
- Consequence: including a GUI header in any `tcs_core` file would still compile and link. The boundary is enforced only by comment guards (`HardwarePluginEditors.h:4`, `LayoutState.h:4`) and a Python file-list test. No compile-time tripwire.
- The VST3-off half of the claim *does* hold (`CMakeLists.txt:112-118`: `JUCE_PLUGINHOST_VST3=0`, etc.). TCS's own core code is verified GUI-free (all 9 `tcs_core` .cpps + 14 isolation-transitive headers). The leak is inherited from Tracktion's module dependencies, not TCS code — but the boundary claim as written does not account for it.

### MINOR

#### D2 — `-Wno-unused-parameter` silences a warning class on all GCC/Clang builds — VERIFIED
- `CMakeLists.txt:41` — `set(TCS_PLATFORM_COMPILE_OPTIONS -Wall -Wextra -Wno-unused-parameter)`. Only suppression in repo code (no pragma suppressions anywhere in `CMakeLists.txt`, `src/`, `.github/`, `scripts/`).

#### D3 — Warnings-as-errors enabled nowhere; the "zero-warnings invariant" rests on a single Windows-only log scan — VERIFIED
- No `/WX`, `-Werror`, or equivalent anywhere. Only enforcement: `windows-build.yml:26-30` scans the build log for `warning C\d+` — MSVC compiler warnings only; linker warnings (`LNK####`) would pass. `cross-platform-build.yml` has no warning gate at all.

#### D4 — ASAN is opt-in OFF and no CI job enables it — VERIFIED
- `CMakeLists.txt:14` — `option(TCS_ENABLE_ASAN … OFF)`; neither workflow passes `-DTCS_ENABLE_ASAN=ON`. `docs/SHARED_BRIEF.md:255` records an ASAN gate as passed manually; nothing in CI reproduces it, so a memory-bug regression passes all workflows green.

#### D5 — No C++ test target at all — VERIFIED
- No `add_test`, `enable_testing`, Catch2, or test executable in `CMakeLists.txt`. Only automated C++ verification is `--smoke-test` (Windows CI only, 5 runs). Cross-platform CI builds `AIDAW` on macOS/Linux but never executes it.

#### D6 — CI never installs `mcp/requirements.txt`; the test suite stubs both pinned deps — VERIFIED
- No `pip install` step in either workflow. `mcp/test_mcp_server.py:44-91` injects a fake `FastMCP` (no-op `tool()` decorator) and fake `pydantic`, so tool registration, `BaseModel` validation, and server startup against real `mcp>=1.2.0` / `pydantic>=2.0.0` are never validated in CI. The README setup path (`pip install -r mcp/requirements.txt` then run the server) is an untested path. Deps themselves are complete (workers stdlib-only).

#### D7 — 12 of 74 MCP tools have zero test coverage as wrappers — VERIFIED
- Untested: `get_session_state`, `write_piano_roll_notes`, `get_piano_roll_notes`, `process_audio_clip`, `get_modular_racks`, `patch_modular_rack`, `import_audio_stem`, `export_master_wav`, `identify_audio_clip`, `generate_vo_line`, `ask_hybrid_brain`, `grade_vo_academy_quiz`. Mitigation: the 62 covered tools are tested substantively (exact RPC names, clamped payloads, timeouts; worker tests assert real WAV integrity).

#### D8 — `mcp/requirements.txt` uses open lower bounds only, no upper bound or lockfile — VERIFIED
- Entire file: `mcp>=1.2.0`, `pydantic>=2.0.0`. A future `mcp` 2.x / `pydantic` 3.x breaking change would be installed fresh by any user following the README, with no CI job catching it. Compounded by D6.

#### D9 — Package script silently skips missing docs; zip validation weaker than the brief's manual record — VERIFIED
- `scripts/package-windows.ps1:43-51` guards the three doc copies with `Test-Path` (silently omitted if missing; the 8 `mcp/` copies fail loudly). Script zip validation (`:55-62`) only checks entry count ≥ 1; CI (`windows-build.yml:52-64`) only checks the exe exists and is ≥ 1024 bytes. Neither checks file count or hashes, while `SHARED_BRIEF.md:256` records the manual gate as "12 expected files, all CRCs valid … every packaged file hash matches its source".

#### D10 — Three headers not listed in any CMake target; `CoreIsolationCheck.cpp` compiled twice — VERIFIED
- `AdrCueGenerator.h`, `LoudnessMeter.h`, `VocalSpecAnalyzer.h` are `#include`d but absent from `target_sources` (harmless — header-only, still compiles; also flagged by Track C as part of C-10, counted once here). `CoreIsolationCheck.cpp` is compiled twice (once in `tcs_core_isolation`, once in `AIDAW`) — harmless, no ODR issue.

#### D11 — CI triggers only on `main`; PRs targeting any other branch get no CI — VERIFIED
- Both workflows: `push`/`pull_request` on `main` only. `windows-build.yml` has no `workflow_dispatch` (cross-platform does). A stacked-PR workflow targeting `dev/*` builds nowhere until retargeted at `main`. Matches current convention (all merges go to `main`).

### Checked and clean (Track D)
- All 33 `src/*.cpp` listed in CMakeLists; all 81 listed paths exist. C++20 + `/W4`/`-Wall -Wextra`. No pragma suppressions in repo code.
- `tcs_core`'s own code is GUI-free. Package script core behavior sound (`$ErrorActionPreference = "Stop"`, PE `MZ` check, 12 files matching the brief). Python suite is 95 tests as claimed; MCP deps complete. `test-windows-smoke.ps1` well-built (named-mutex serialization, exit-code check, ASAN stderr scan).

---

## Contradictions with docs / v2.3.0 release claims

| Claim (source) | Reality (verified) | Finding |
|---|---|---|
| "Current base: `origin/main` / tag `v2.2.0` at `a17e701`; WO-039 not merged" (`SHARED_BRIEF.md:3-7,189`) | Main is `41694fe`, PR #19 merged, `v2.3.0` tag exists (14 tags) | C-06 |
| Sampler faceplate has "SP-1200 4×4 pad grid and LCD" (`SHARED_BRIEF.md:62-64`) | 4×4 grid real; no LCD element — waveform preview + sample-name label | C-10 |
| Isolation target: "Built with VST3 off and no desktop UI" (`CMakeLists.txt:105-108`) | VST3-off holds; "no desktop UI" does not hold at link level (transitive `juce_gui_extra`/`juce_gui_basics`) | D1 |
| "Zero compiler warnings" invariant | No warnings-as-errors anywhere; Windows-only `C\d+` log scan; macOS/Linux no gate; `-Wno-unused-parameter` silences a class | D2, D3 |
| ASAN gate passed (`SHARED_BRIEF.md:255`, `:7,106`) | Manual-only; no CI job enables ASAN, so the gate is not reproduced | D4 |
| README setup path (`pip install -r mcp/requirements.txt`, run server) | Untested in CI; suite stubs FastMCP + pydantic; 12 tools untested as wrappers | D6, D7 |
| "Portable Windows ZIP — 12 expected files, all CRCs valid, hashes match" (`SHARED_BRIEF.md:256`) | CI/package validation checks only entry count ≥ 1 and exe ≥ 1024 bytes | D9 |
| v2.3.0 sign-off: "95/95 Python, 5/5 Release smoke, ASAN clean" | 95/95 verified live; smoke 5× is Windows CI only (cross-platform never executes); "ASAN clean" was manual, not CI | D4, D5 |

## Dedupe notes

Two overlaps found across tracks and counted once:
1. A-m5 (Track A) and B-2a (Track B) both flag the `&sampler`/`&vintage` reference captures in `StudioPluginWindow.h:493,539` — merged under A-m5; B-2a keeps only its dtor-nulling half.
2. C-10 and D10 both flag the three headers missing from `CMakeLists.txt` — merged under D10; C-10 keeps only its LCD wording over-claim.

Raw track counts were A 2+5, B 0+4, C 0+10, D 1+9 (3 MAJOR, 28 MINOR after dedupe — the two merges remove one duplicate each from the raw 30 MINOR).

## Notes / limitations

- Read-only audit; no build was run on this VM (Windows-targeted repo) and no app run / device test was performed. All findings are code-verified (VERIFIED) except A-m5 (INFERRED — Tracktion plugin→editor teardown order not read) and the offline-renderer half of A-m2 (INFERRED).
- A `MEMORY.md` change landed mid-audit from another track (Sovereign Tagger second audit, 4 Dec 2026). Unrelated to this audit; it did not affect any finding.
