# WP-03 Design: Embedding `tcs_core` / Tracktion Engine in the Android App

- Status: **DESIGN (for review)**. No code changes in this document's PR.
- Campaign: RECON-GOD, WP-03. Authority: Glenn.
- Decisions already taken (14 Dec 2026): embed `tcs_core`/Tracktion; `arm64-v8a` only; studio root = `getExternalFilesDir(null)` plus an optional persisted SAF tree; v1 imports copy files into the studio root.
- WP-03 v1 target (Glenn): **open/save a session, transport playback, read-only arrangement view**. Editing stays on desktop.

## 1. Current Android surface (verified)

- `android/` is a Compose shell (AGP 8.13.1, Kotlin 2.2.20, `compileSdk`/`targetSdk` 35, `minSdk` 26, NDK 27.2.12479018, Oboe 1.9.3 via Prefab).
- The native library `tcs_android_audio` is built with `TCS_MOBILE_CORE_ONLY=1`: **no JUCE, no Tracktion**. It contains an 8-voice 808 synth (`TcsOboeEngine`) and the JUCE-free `Tr808SequencerState` clock.
- `AudioBridge.kt` + `jni_bridge.cpp` expose pads, BPM/swing/play, step toggles, Euclidean fill, step mask and telemetry.
- `MainActivity.kt` has three tabs: 808 pads/step row, LAN Companion WebView, engine diagnostics.
- Verified: APK builds; 3 ELF `LOAD` segments are `0x4000`-aligned; launch smoke passed on a Moto G 2025 and a Blu B160V (`docs/device-results.md`).
- There is **no session engine, no Tracktion Edit, no SAF and no `setStudioRoot` call** from Android today.

## 2. Desktop pieces that must be reused (not duplicated)

| Piece | Where | Android use |
| --- | --- | --- |
| Tracktion engine + Edit lifecycle | `tcs_core` (`te::Engine`, `te::Edit`) | Embedded engine, load/save `.tracktionedit` |
| Storage root injection | `src/TcsStorageRoot.h` (`tcs::setStudioRoot`, `getStudioRoot`, `ensureDirectory`) | Set once at startup from Kotlin |
| Session load/save | `MainComponent` + `SessionController` (AIDAW-only, UI-bound) | **Must be re-shaped into a headless service** (see §4) |
| 808 drum plugin | `Tr808DrumPlugin` in `tcs_core` (`HardwareRackPlugins.h`) | Insert as a Tracktion plugin in the Edit |
| LAN companion | `mcp/lan_companion_server.py` + WebView | Unchanged |
| 16 KB alignment | `scripts/build-android.ps1` | Extend to the larger `.so` |

`MainComponent::loadSessionFromFileSafely()` cannot be linked into Android (it drives desktop views, dialogs and the VST3 scanner). The design moves only the platform-neutral part into a new core service.

## 3. Target architecture

```
Kotlin/Compose (UI thread = JUCE message thread on Android)
  │  JNI: start / open / save / transport / poll
  ▼
libtcs_android_engine.so  (new)
  ├── tcs_mobile_session  (new, platform-neutral C++ service)
  │     ├── te::Engine (Oboe device via JUCE Android audio)
  │     ├── te::Edit (loaded .tracktionedit)
  │     ├── Tr808DrumPlugin / other native plugins as needed
  │     └── JSON snapshots (status, arrangement, transport) via atomics
  ├── tcs_core (Tracktion, DSP, storage root)
  └── JUCE modules (core/data/events/audio_*/gui_basics as Tracktion requires)

libtcs_android_audio.so (existing Oboe shell)
  └── only one library may own the audio device (see §8, decision D-A1)
```

- **One audio device owner.** Either the embedded `te::Engine` device or the existing `TcsOboeEngine`, never both.
- **No desktop UI code** in Android: no `MainComponent`, `ArrangementView`, `StudioPluginWindow`, dialogs or VST3 host.
- **UI thread discipline:** every `te::Edit` mutation happens on the JUCE/Android main thread. JNI entry points post a job and return an id; Kotlin polls a cached snapshot (the same pattern as `DawIpcServer`'s queue/publish split, re-implemented for JNI, not reused).

## 4. New platform-neutral service: `tcs_mobile_session`

Proposed files: `src/MobileSessionService.h/.cpp` (compiled into `tcs_core` or a new `tcs_mobile` static library; no GUI includes).

```cpp
class MobileSessionService
{
public:
    bool start (const juce::File& studioRoot, bool headless);
    void stop();

    // Job queue (all return a job id; results published as atomics/JSON).
    int openSession (const juce::File& file);
    int saveSession();
    void transportPlay();
    void transportStop();
    void transportSetBeat (double beat);

    // Cached, lock-free-readable snapshots for the UI.
    juce::String getStatusJson() const;       // job state, error, tempo, position
    juce::String getArrangementJson() const;  // tracks, clip names/bounds, colours

private:
    std::unique_ptr<te::Engine> engine;
    std::unique_ptr<te::Edit> edit;
    // message-thread job queue + atomic snapshot storage
};
```

- `start()` calls `tcs::setStudioRoot(studioRoot)` **before** creating the engine.
- `openSession()` mirrors the safe part of `loadSessionFromFileSafely`: parse/validate the XML, `te::loadEditFromFile`, report dropped plugin types with `PluginPresetManager::findDroppedPluginTypes`, swap the Edit, clear undo history, reset changed status.
- `saveSession()` mirrors `saveSession`'s atomic write (`.tmp` sibling → `.bak` → rename).
- The arrangement JSON is read-only: track index/name/mute, clip name/start/end/type. No mutation API in v1.
- Unit-testable on desktop with the existing Catch2 target (headless, no Android needed).

## 5. Android native build changes

`android/app/src/main/cpp/CMakeLists.txt`:
- Remove the assumption of a JUCE-free build (keep `TCS_MOBILE_CORE_ONLY` only for the still-JUCE-free 808 state if useful).
- `add_subdirectory("${TCS_REPO_ROOT}/third_party/JUCE" ...)` and register the Tracktion modules.
- Add `MobileSessionService.cpp`, `jni_engine_bridge.cpp` and the needed `tcs_core` sources.
- Link `juce_core juce_data_structures juce_events juce_audio_basics juce_audio_devices juce_audio_formats juce_audio_processors juce_audio_utils juce_dsp juce_gui_basics` plus `tracktion_core tracktion_graph tracktion_engine`, `oboe::oboe`, `android`, `log`.
- Keep `-Wl,-z,max-page-size=16384` and the `llvm-readelf -l` gate for the new, much larger `.so`.
- `abiFilters` stays `arm64-v8a`.
- Expected costs: build time and APK size grow substantially; this must be measured, not assumed.

## 6. SAF and storage flow (Android)

1. On first launch: `tcs::setStudioRoot(context.getExternalFilesDir(null))` via JNI before engine start. No permission needed.
2. Optional "Choose Studio Folder": `ACTION_OPEN_DOCUMENT_TREE`, `takePersistableUriPermission`, persist the URI. If it later fails validation, fall back to `getExternalFilesDir` and tell the user.
3. Open session: `ACTION_OPEN_DOCUMENT` (`*/*` or a custom `.tracktionedit` MIME) → copy the content URI into the studio root (`Sessions/imported_<stamp>.tracktionedit`) → pass the absolute path to `nativeOpenSession`.
4. Save / Save As: `ACTION_CREATE_DOCUMENT` → write from the studio root copy through the returned URI (copy out for v1).
5. Dropped plugins: the service returns the list in its status JSON; Compose shows a dialog.
6. Every directory creation is checked (`tcs::ensureDirectory`) and failures surface in the UI.

## 7. UI (Compose, v1)

- Keep the 808 and LAN tabs. Replace the DEBUG tab's raw telemetry with real engine diagnostics (API, sample rate, frames/burst, edit loaded, tracks).
- New **Session** tab: Open / Save / Save As buttons, transport play/stop and a position readout, plus a read-only arrangement list (track → clips). No editing.
- Foreground/background lifecycle: pause transport on `onPause`, release the engine on `onDestroy`; no background audio in v1 (no foreground service).
- No 16 KB or ABI changes for the Kotlin side.

## 8. Decisions required (Glenn)

- **D-A1 audio device owner:** Tracktion/JUCE Android audio device (recommended: one engine, real playback of the Edit, Oboe under the hood) vs keeping `TcsOboeEngine` as the device and only using Tracktion offline. The former is simpler and audible; the latter keeps the current low-latency synth path.
- **D-A2 808 on Android:** insert `Tr808DrumPlugin` into the Edit (recommended, one code path) vs keep the standalone Oboe engine.
- **D-A3 editing depth for v1:** read-only arrangement (recommended, per Glenn's earlier answer) vs light editing.
- **D-A4 SAF tree:** ship the optional tree picker in v1 or only `getExternalFilesDir` until later.

## 9. Milestones

1. **M1 (headless):** `MobileSessionService` on desktop, Catch2 tests: start with a temp studio root, open a saved Edit, read arrangement JSON, save atomically, dropped-plugin list.
2. **M2 (Android JNI):** cross-compile the engine `.so`, JNI start/open/status; app loads a session copied into the studio root, no UI yet. 16 KB gate extended.
3. **M3 (transport):** play/stop through the embedded engine; audible output on a device.
4. **M4 (UI + SAF):** Session tab, document intents, import/copy, dropped-plugin dialog.
5. **M5 (device):** Moto G 2025 + Blu B160V smoke; `docs/ANDROID_OBOE_PORT.md` rewritten to the shipped reality; D15 device record.

## 10. Risks and mitigations

| Risk | Mitigation |
| --- | --- |
| Tracktion/JUCE Android build complexity and size | Build in M2 only; measure APK size and startup time; keep the Oboe shell library separate until the engine is proven |
| Two audio device owners | D-A1 decides before M3 |
| Edit access off the message thread | Job queue + atomic snapshots; no direct JNI-to-Edit calls |
| Scoped storage | `getExternalFilesDir` default + SAF copy-in/out |
| Session code drift between desktop and Android | One `MobileSessionService` in `tcs_core`, unit-tested on desktop; desktop `SessionController` stays UI-bound |
| 16 KB alignment regression on the bigger `.so` | Existing `llvm-readelf` gate runs on every build |
| Licensing | TCS Personal Use; JUCE AGPL/commercial and Tracktion GPL/commercial elections remain open (see `docs/LICENSE-STATUS.md`) |

## 11. Out of scope for WP-03 v1

- Editing (clip moves/trims, mixer, plugin editors) on Android.
- VST3 hosting on Android (`JUCE_PLUGINHOST_VST3=0`).
- Background playback / foreground service.
- `armeabi-v7a`.
- A custom `DocumentsProvider`.

## 12. Acceptance mapping

| WP-03 criterion | This design |
| --- | --- |
| Studio root set before library/preset/take access | §6.1, `MobileSessionService::start` |
| SAF tree picker + persistence, clean fallback | §6.2 (D-A4 decides v1 inclusion) |
| Desktop `.tracktionedit` opens; dropped plugins reported | §4 `openSession` + status JSON + §7 dialog |
| 808 usable offline with a visual playhead | Existing tab; D-A2 decides whether it moves into the Edit |
| LAN Companion PIN + clear errors | Existing tab (WO-041) |
| Streaming record commit | Out of scope for v1 (no recording surface on Android yet); keep the existing rule when added |
| APK arm64 + 16 KB alignment | §5 (arm64 only per Glenn; the gate already exists) |
| `docs/ANDROID_OBOE_PORT.md` matches reality | M5 |
