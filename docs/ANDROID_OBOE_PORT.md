# Android / Oboe Port Guide (WO-020, updated 13 Dec 2026)

## Current Android surface (authoritative, 13 Dec 2026)

- A runnable Android/Oboe APK shell exists at `android/` (WO-042, released in
  `v2.6.0`): Kotlin/Compose UI, a JNI bridge (`AudioBridge.kt` /
  `jni_bridge.cpp`) and an allocation-free Oboe engine (`TcsOboeEngine`).
  `scripts/build-android.ps1` builds `:app:assembleDebug` and verifies every
  ELF `LOAD` segment is 16 KB (`0x4000`) aligned. The APK was smoke-tested on
  a Moto G 2025 and a Blu B160V (`docs/device-results.md`).
- The storage root is injectable (`tcs::setStudioRoot`, `src/TcsStorageRoot.h`)
  but the Android shell does **not** call it yet, and SAF open/save is **not**
  implemented yet. Those are WO-042 follow-ups tracked by the campaign
  (`docs/blueprints/WO-MASTER-2026-12-13-R2.md`, WP-03).
- Earlier revisions of this guide said "no first-party Android application
  sources exist yet"; that is no longer true (see `android/`).

This repository separates the platform-neutral DSP/engine layer from the
desktop GUI layer so an Android client can link the same core without VST3 or
desktop window headers.

## Core boundary

- `tcs_core` (STATIC) — every `src/*.cpp` in the `tcs_core` block of
  `CMakeLists.txt` (13 sources at the time of writing): `RiffLibrary`,
  `RecordingManager`, `MixdownExporter`, `PluginPresetManager`,
  `AudioToMidiTranscriber`, `AutomationManager`, `SfxForgeEngine`,
  `GameAssetExporter`, `MusicTheoryEngine`, `RpgSoundboardPlugin`, plus the
  header-only plugins (`GuitarTabSolver.h`, `GuitarPedalPlugins.h`,
  `FxFingerprintAnalyzer.h`, `MixCdBlender.h`, `VocalPitchTunerPlugins.h`,
  `LoudnessMeter.h`) and the storage root (`TcsStorageRoot.h`). The list in
  this paragraph is a snapshot — `CMakeLists.txt` is authoritative, and
  `mcp/test_core_link_closure.py` asserts the O-M1 link set (see below).
  Built with `JUCE_PLUGINHOST_VST3=0` and `TCS_ENABLE_DESKTOP_VST3=0`.
- `tcs_core_isolation` (STATIC, `TCS_BUILD_CORE_ISOLATION_CHECK=ON`) — compiles
  `src/CoreIsolationCheck.cpp` against the core with `TCS_CORE_ISOLATION=1`,
  proving at compile time that the DSP/Edit layer needs no desktop UI headers.
  The source scan proves the core's *includes* are GUI-free; it cannot prove
  link closure, because static libs archive without resolving symbols.
- `tcs_core_link_check` (SHARED, same option) — compiles the core TUs
  directly (same list as `tcs_core` — see `CMakeLists.txt`, pinned by
  `mcp/test_core_link_closure.py`), so a core TU referencing a symbol
  outside the core fails the link HERE, in CI, instead of at the Android
  shell's first `.so` link. The anchor TU is `src/CoreLinkCheck.cpp`; it
  references only symbols defined in the core (it must NOT call
  `tcs::core::getCoreTypeIds()` — that TU lives in `tcs_core_isolation`
  and AIDAW, not in the core, and the call failed the link with LNK2019).
  This is the O-M1 fix: `AudioToMidiTranscriber.cpp` calls
  `AutomationManager::getInsertIndexBeforeTerminalPlugins()`, and
  `AutomationManager.cpp` was not in `tcs_core` at all — the failure would
  only have surfaced at the shell's first `.so` link, which does not exist
  yet. (An earlier shape forced the whole `tcs_core` archive into this
  link; that duplicated every JUCE/Tracktion module symbol on Windows —
  LNK2005 x17,894 — and a TCS-objects-only archive could not reproduce
  the module link interface by hand — C1189 "No global header file was
  included!" — so the check target compiles the TUs itself, against the
  true module interface.) `tcs::core::getAudioBackendName()`
  (O-m6, `CoreIsolationCheck.{h,cpp}`) returns the `TCS_AUDIO_BACKEND_NAME`
  value (`"Oboe"` on Android) core-side, so the shell can read the backend
  name without a desktop-only TU.
- Platform-neutral header-only plugins (`CvRackPlugins.h`,
  `HardwareRackPlugins.h`, `SidechainCompressorPlugin.h`) are safe to include
  from the core; they contain zero includes of `StudioPluginWindow.h`,
  `MainComponent.h`, `MixerComponent.h`, `ModularRackComponent.h`,
  `ArrangementView.h` or `PianoRollComponent.h`.

## Android configure

```bash
cmake -B build-android -S . \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a \
  -DANDROID_PLATFORM=android-24 \
  -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release \
  -DTCS_BUILD_DESKTOP_APP=OFF \
  -DTCS_ENABLE_DESKTOP_VST3=OFF \
  -DTCS_BUILD_CORE_ISOLATION_CHECK=ON
cmake --build build-android --target tcs_core tcs_core_isolation tcs_core_link_check -j 4
```

Repeat with `-DANDROID_ABI=armeabi-v7a` for the second ABI (checklist item 1
demands both). NDK r27 or later is required — `CMakeLists.txt` fails
configure when the NDK version is known and below r27, and
`target_link_options(tcs_core INTERFACE "-Wl,-z,max-page-size=16384")` aligns
the shell's `.so` to 16 KB pages (O-m3; Play rejects non-16 KB-aligned
native libs on Android 15+ 16 KB-only devices). The `readelf -lW` gate that
proves the alignment in CI lives in the Android CI job, which is a workflow
file — DRAFT-FOR-GLENN, not in this repo change.

`ANDROID` forces both desktop options OFF in `CMakeLists.txt`, so the `AIDAW`
GUI target is not generated at all. `JUCE_USE_ANDROID_OBOE=1` and
`JUCE_PLUGINHOST_VST3=0` are applied to `tcs_core` through
`TCS_ANDROID_OBOE_DEFINITIONS` — an AIDAW-scoped define would be unreachable
because the desktop app is disabled on Android. `PlatformConfig.h` resolves
`TCS_AUDIO_BACKEND_NAME` to `"Oboe"`, `TCS_HAS_DESKTOP_VST3` to `0` and
`TCS_HAS_DESKTOP_UI` to `0` on Android.

The core boundary below remains accurate. Since WO-042 a runnable Android client
(JNI bridge, AndroidManifest/Gradle project, Oboe callback wiring and touch UI)
also exists under `android/`; the remaining storage/session work is the
checklist below (see "Current Android surface" at the top).

## Excluded from Android builds

`src/Main.cpp`, `MainComponent.*`, `ArrangementView.*`, `PianoRollComponent.*`,
`MixerComponent.*`, `ModularRackComponent.*`, `WaveformEditorComponent.*`,
`MidiKeyboardDock.*`, `StudioLookAndFeel.h`, `StudioPluginWindow.h`,
`BgmGeneratorComponent.*`, `DawIpcServer.*`.

`AutomationManager.*` and `AudioToMidiTranscriber.*` are NOT excluded — both
are in `tcs_core` (O-M1 moved `AutomationManager.cpp` into the core; the
`AudioToMidiTranscriber.*` "excluded" note in the old version of this guide
contradicted its own core list). The TCP JSON-RPC bridge (`DawIpcServer`)
stays desktop-only.

Note: `BgmArrangementSolver.*` is listed in the work order's audit set but does
not exist in this repository; the neutral BGM solver logic currently lives in
`RiffLibrary.*` / `BgmGeneratorComponent.*`, and only the neutral part is in
`tcs_core`.

## Storage root (O-M3)

`RiffLibrary`, `PluginPresetManager` and the `RecordingManager` take
directory all resolve under one injectable root, `tcs::getStudioRoot()`
(`src/TcsStorageRoot.h`). Desktop default is unchanged:
`<Documents>/Toxic Creationz Studio` (so `RiffLibrary/`, `Presets/`,
`SamplerKits/Neon808Kit`, and the `Takes/` convention). The Android shell
sets the root once at startup via `tcs::setStudioRoot()`, from
`getExternalFilesDir()` or a SAF tree — JUCE's `userDocumentsDirectory`
resolves on Android to shared public Documents, which a normal Play app
cannot write under scoped storage (API 30+), and every failure there was
silent. Directory creation is now checked everywhere it happens
(`tcs::ensureDirectory()`; `RiffLibrary::ensureStarterPack()` returns
`bool`; `commitRecordedAudioTake()` fails closed when the takes directory
cannot be created) and a failure is surfaced on stderr instead of reading
as an empty library / a dropped take.

The storage-root question is settled to Documents, not root (Glenn 6 Dec
~22:13 CST, re-confirmed 7 Dec). The GGUF model store is a SEPARATE root
and is never the storage root: `Documents/.Sovereign_GGUFs` is the
canonical GGUF path for MODELS only — presets, takes and riff libraries
live under the studio root, not under `.Sovereign_GGUFs`.

## Unsupported plugins on load (O-m8)

A desktop session that names a plugin type this build cannot instantiate
loads with that plugin silently gone — on Android that is every VST3 type
(`JUCE_PLUGINHOST_VST3=0`). `PluginPresetManager::findDroppedPluginTypes()`
compares the type names in the Edit file's saved state against the plugins
actually instantiated (audio-track plugin lists + rack plugin lists) and
returns the dropped set. `MainComponent::loadSessionFromFileSafely()` calls
it on every session load and prints one `[SESSION_LOAD] WARNING` line
naming exactly which types were dropped; nothing is printed when nothing
was lost, so desktop / smoke behaviour is unchanged for clean sessions.
The Android shell must make the same call at its session-load path and
surface the list in its UI — silent plugin loss is a data-loss bug, not a
missing feature.

## Touch-UI / Oboe integration checklist

1. Build `tcs_core` + `tcs_core_isolation` + `tcs_core_link_check` for
   `arm64-v8a` and `armeabi-v7a`.
2. Implement a JNI bridge that forwards Oboe input buffers into the
   recording path. The real work (O-M4): an Oboe input stream feeds an SPSC
   ring into a worker-thread accumulator that streams the take to a
   disk-backed WAV file in drain chunks (4096 frames max in RAM), and the
   worker commits it with `RecordingManager::commitRecordedAudioTakeFromFile()`
   — clip insertion + take-lane bookkeeping only, no audio bytes in RAM, no
   file I/O on the message thread beyond the insert. Do NOT call the
   whole-buffer `commitRecordedAudioTake()` from the input path: its
   signature forces the entire take into RAM (a 10-minute stereo take at
   48 kHz is ~115 MB before the WAV write) and it does synchronous file I/O
   + UndoManager + Edit mutation on the calling thread. Separately, the
   engine-record path needs a replacement for `startRecording()` /
   `syncHardwareInputAssignments()` that does not depend on
   `te::InputDevice` enumeration — that replacement is a design decision
   for Glenn (engine-record vs accumulator-commit), not settled here.
   The WO-012 smoke block proves the file-path commit end to end from a
   simulated streamed capture (5 x 4096-frame chunks appended to one temp WAV).
3. Replace desktop popup menus and `juce::FileChooser` with Android intents for
   session open/save and take import. Set the studio storage root first
   (`tcs::setStudioRoot()` from `getExternalFilesDir()` / a SAF tree) — see
   "Storage root" above; never write presets, takes or riff libraries into
   shared public Documents or into `.Sovereign_GGUFs`.
4. Map the existing `ArrangementView` take chip interactions to a touch
   selector (tap = cycle take, long-press = flatten comp).
5. Keep all `Edit` mutation on the JUCE message thread; never touch engine
   state from the Oboe audio callback. The desktop IPC marshal pattern
   (`DawIpcServer`: reader thread queues frames, the message thread drains
   them via `callAsync`, `aliveFlag` guards lifetime) is the SHAPE to
   re-implement, not code to reuse — `DawIpcServer` is desktop-only, and
   its blocking wait (up to 2.5 s per method, 30 s for renders) does NOT
   transfer to an RT drain. Shell-side design (O-m10): three threads —
   Oboe RT callback -> SPSC ring -> worker thread (accumulate to disk) ->
   message thread (commit + UI); the drain is a non-blocking try-pop, never
   the IPC promise/future wait. Overflow policy (count + drop oldest vs
   stop the take) is Glenn's call — the shell must pick one and log it.
   The Oboe callback itself does zero allocation and zero file I/O.
6. Run `python -B -m unittest discover -s mcp -p "test_*.py" -v` in CI; the core
   boundary tests are platform independent.
