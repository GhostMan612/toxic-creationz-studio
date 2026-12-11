# Toxic Creationz Studio — AI DAW

A native Windows desktop DAW built with **C++20, JUCE 9, and Tracktion Engine**, featuring live audio & MIDI recording with 1-bar count-in, VST3 plugin hosting + built-in Reverb/Delay & Aux FX buses, an FL Studio-style zoomable piano roll, Reason-style modular audio/MIDI/CV racks (LFO, wobble filter, splitter, envelope follower, step modulator), time-stretched riff BGM layering, Audacity-style non-destructive waveform DSP, C++ YIN monophonic and polyphonic Constant-Q audio-to-MIDI transcription, sidechain ducking, multi-take loop comping, drawable track automation lanes, master WAV mixdown export, live stereo channel metering with 3-band EQ, dark studio theming, cross-platform `tcs_core` isolation (macOS / Linux / Android-Oboe), and an out-of-process **Python FastMCP AI Co-Producer** over a local JSON-RPC 2.0 TCP bridge (`127.0.0.1:9450`).

```text
+-------------------------------------------------------------------+
| Toxic Creationz Studio (C++20 / JUCE 9 / Tracktion Engine)        |
|  Timeline + Drawable Automation + Zoomable Piano Roll + Dark UI   |
|  Waveform Editor (Bounce-to-Take DSP + YIN Audio-to-MIDI)         |
|  3-Band EQ / Aux FX Bus / Live Meters / VST3 / Live Rec + Count-In|
|  Modular CV/Audio Rack (LFO, Wobble, 1-to-4 Splitter) + BGM Solver|
|  Master Mixdown Renderer (te::Renderer) + Virtual MIDI Step Rec   |
+---------------------------------+---------------------------------+
                                  |
            127.0.0.1:9450 (newline-delimited JSON-RPC 2.0)
                                  |
+---------------------------------v---------------------------------+
| Out-of-Process Python Worker (mcp/daw_mcp_server.py)              |
|  FastMCP Co-Producer Tools  <-->  mcp/ai_audio_worker.py          |
|  (Arioso optional backend or deterministic 44.1 kHz synth stems)  |
+-------------------------------------------------------------------+
```

> Keeping Python AI workers and optional generative models strictly out-of-process across localhost TCP keeps the C++ core cleanly modular and free of Python runtime coupling.

---

## Implemented Work Orders (`WO-001` through `WO-043`)

| Phase | Highlights |
| --- | --- |
| **WO-001 – WO-002** | Atomic `.tracktionedit` session persistence (`New`, `Open`, `Save`, `Save As`), interruptible background VST3 scanner thread (`SafePointer` UI marshal + generation gating), and headless `--smoke-test`. |
| **WO-003** | Multi-track arrangement timeline (`ArrangementView`) and grid-snapping piano roll (`PianoRollComponent`) with full `UndoManager` integration. |
| **WO-004** | Multi-channel `MixerComponent` with VST3 / 4OSC insert chains, pan, dB volume faders, mute/solo, and audio/MIDI device settings dialog. |
| **WO-005** | Reason-style `ModularRackComponent` backed by `te::RackType` with virtual cable patching (`CvLfoPlugin`, `CvWobbleFilterPlugin`) and grid collision avoidance. |
| **WO-006** | Riff-layering `BgmArrangementSolver`, starter WAV riff pack provisioner (`RiffLibrary`), and time-stretched / pitch-shifted `WaveAudioClip` arrangement. |
| **WO-007** | Native TCP JSON-RPC 2.0 server (`DawIpcServer` on `127.0.0.1:9450`) and FastMCP bridge (`mcp/daw_mcp_server.py`). |
| **WO-008** | Non-destructive `WaveformEditorComponent` with selection scrubbing and bounce-to-take DSP (`Norm`, `Rev`, `Fade In`, `Fade Out`, `Silence`, `All`) plus `audio.process_clip`. |
| **WO-009** | Portable relative audio resolution (`Edit::filePathResolver`), `MixdownExporter` stereo WAV mixdowns (`Export WAV` / `audio.export_wav`), and MCP rack patching (`rack.get_state`, `rack.patch`) + stem import (`audio.import_file`). |
| **WO-010** | Two-row `1280x820` studio header, metronome `Click` & `Loop` range transport, `MidiKeyboardDock` (live synth audition + quantized `Step Rec`), and `scripts/package-windows.ps1` release archiving. |
| **WO-011** | `CvUtilityPlugin` 1-to-4 CV attenuverter/splitter (`+ CV Splitter`), per-track `te::EqualiserPlugin` 3-band EQ (`mixer.set_eq`), live L/R `LevelMeterPlugin` mixer metering, and out-of-process hybrid AI audio worker (`mcp/ai_audio_worker.py`). |
| **WO-012** | Live audio & MIDI recording via `RecordingManager`, per-track record arm (`R`), input monitoring, hardware audio/MIDI + `Virtual MIDI` input routing, 1-bar transport `Count-In`, and `recording.list_inputs` MCP support. |
| **WO-013** | `StudioLookAndFeel` dark studio theme, `AutomationManager` (`te::AutomationCurve` overlay + `Auto` lane editor), shared `Aux Send` / `Aux Return` FX bus with built-in Reverb & Delay, zoomable timeline & piano roll, and keyboard shortcuts. |
| **WO-014** | Zero-dependency C++ **YIN** monophonic pitch transcription (`AudioToMidiTranscriber`), Waveform Editor `To MIDI` button, `audio.transcribe_to_midi` MCP tool (`transcribe_audio_to_midi`), and final v1.0 packaging. |
| **WO-015** | `StudioUIBehaviour` & `StudioPluginWindow` (native VST3 + generic plugin editors), `ArrangementView` vertical track scroll, `Wave Edit` → `To MIDI` auto-switch, QWERTY virtual-keys focus routing, and Mixer `Aux FX Buses` menu items. |
| **WO-016** | Real CV-modulated `StateVariableTPTFilter` in `CvWobbleFilterPlugin`, direction-aware `ModularRackComponent` Audio/CV + Rack I/O jacks & Mixer rack insert, clip-transpose/stretch-aware `AudioToMidiTranscriber`, `DawIpcServer` alive/frame guards, and window-close unsaved guard. |
| **WO-017** | `PluginPresetManager` factory preset bank & `.trkpreset` save/load (`8` `4OSC` synth patches + CV/FX presets), `4OSC` oscillator/unison/voice/FX editor strip, `Multi-Sampler (808 + Synth Kit)` (`SamplerPlugin` + WAV loader), multi-machine `+ Machine` Modular Rack & Mixer inserts (`Compressor`, `Chorus`, `Phaser`, `LowPass`, `PitchShift`), and `set_plugin_preset` / `add_rack_machine` MCP tools. |
| **Hardware Rack Suite** | Zero-allocation native hardware modules (`Tr808DrumPlugin` 6-voice/5-out synth with CV Accent & hi-hat choke, `VintageSamplerPlugin` 12-bit DAC + ZOH decimation + stereo LPF + WAV loader, `AnalogTapePlugin` wow/flutter + 85 Hz head bump + asymmetric saturation), track/rack integration, factory presets, and `add_rack_module` / `create_instrument_track` MCP support. |
| **WO-018** | AI Co-Producer Scaling: Roman-numeral voice-led `midi.generate_progression`, `midi.quantize_scale`, peak-headroom-safe `mixer.auto_balance_lufs`, section-trimming `arrangement.duplicate_section` (`mute_drums`), optional Suno/ElevenLabs/Demucs adapters + offline 4-band stereo stem splitter (`separate_audio_stems`). |
| **WO-019** | Advanced audio DSP & recording polish: `SidechainCompressorPlugin` Pin 3/4 ducking with 3 factory presets, multi-take loop comping (`recording.comp_takes`), polyphonic Constant-Q audio-to-MIDI with a `basic_pitch` offline fallback. |
| **WO-020** | Cross-platform CMake (MSVC/GCC/Clang guards), `tcs_core` / `tcs_core_isolation`, `PlatformConfig.h`, Oboe-aware Android core, `macos-15` + `ubuntu-22.04` CI matrix, and the VST3-free core boundary proof. |
| **Sweep Reconciliation** | Restored the missing briefing CV **Envelope Follower** and **8-Step Modulator** modules, fixed the unreachable Android Oboe define, hardened the portable zip against zero-filled executables, and made cross-platform CI run on pull requests. |
| **WO-021 (Phase 7A)** | Voice Acting Studio Part 1: `VocalChannelPlugin` (HPF / hysteresis gate / split-band de-esser / limiter + 5 VO presets), punch-and-roll splice, slate-tagged takes, A/B/C audition export, and a BS.1770/ACX `VocalSpecAnalyzer`. |
| **WO-022 (Phase 7B)** | Voice Acting Studio Part 2: `VO Booth` teleprompter dock with cue markers, monitor-only Anime ADR 3-beep cue + 4-2-15 warm-up pacer, 4 Character FX rack macros, and AI Voice Director RPC/MCP tools. |
| **WO-022B (Phase 7C)** | Boutique hardware faceplates, `StudioLookAndFeel` knobs/faders/LEDs, catenary rack cables with right-click disconnect, and the Studio / Modular Rack / VO Booth workspace switcher. |
| **WO-023 (Phase 8A)** | `SfxForgeEngine`: 8 zero-asset procedural game SFX categories with seeded variation batches and a phase-locked, click-free seamless loop renderer with BS.1770 LUFS normalization. |
| **WO-024 (Phase 8B)** | Game Audio & Asset Forge Suite: `GameForgeComponent` dock, adaptive intensity BGM stems, VOX bark trimming/normalization and Godot 4 / asset-vault `audio_manifest.json` export. |
| **WO-024B (Phase 8C)** | `MusicTheoryEngine`: 12 keys, 16 scales/modes, 14 genre DNA profiles, Euclidean rhythms, rich voicings and a seeded multi-section song-form/motif/counter-melody generator wired into the BGM UI, JSON-RPC and FastMCP. |
| **WO-025 (Phase 9A)** | Pathfinder God live soundboard engine: `RpgSoundboardPlugin` with six crossfading biomes, mood drive and a lock-free 8-voice procedural SFX pool. |
| **WO-026 (Phase 9B)** | `RpgSoundboardComponent` 4×4 live pad dock, GM character-voice toggle, encounter cue MCP bridge and persisted custom pad WAV paths. |
| **WO-027 (Phase 10)** | Ghost Tutor: in-app chat dock, compiled knowledge fallback, localhost Ollama brain, guided walkthroughs, confirm-before-act chips and `ghost.*` RPC/MCP surface. |
| **WO-028 (Phase 11)** | GhostBrain Co-Producer: deterministic audio identification, strictly local voice prints with explicit consent, reference-conditioned multi-stem generation and one-undo arrangement import. |
| **WO-029 (Phase 12)** | True-to-hardware faceplates: 11-column TR-808 with bound voice levels and display-only step LEDs, SP-1200 4×4 pad grid/LCD, rotating tape reels, hardware comp and vocal strips. |
| **WO-030 (Phase 13)** | SFX Forge panel with seven deterministic UI touch sounds, lock-free `UiSoundService` one-shot monitoring, app-level mute/volume and `sfx.*` RPC/MCP tools. |
| **WO-031 (Phase 14)** | In-app "Get More Plugins" dialog with eight curated free/open-source VST3 links, explicit license badges, tap-only browser launch and rescan convenience. |
| **WO-032 (Phase 15)** | Hybrid cloud/local LLM router with Ollama fallback, local UVR5 model reuse, song-to-MIDI deconstruction and a secret-free AI Brain settings dialog. |
| **WO-033 (Phase 16)** | Six-string Viterbi guitar tab solver with ASCII export and five zero-allocation native stompboxes in a modular pedalboard. |
| **WO-034 (Phase 17)** | Acoustic studio FX chain fingerprint analyzer (`FxFingerprintAnalyzer`), one-click Wave Editor `Match FX` replicator, and riff-to-song remix workflow (`mcp/riff_remixer.py`). |
| **WO-035 (Phase 18)** | Camelot-ordered `MixCdBlender` with mixed-sample-rate resampling, `MixCdBlenderComponent` deck, and VO Career Academy sub-tab with drills/quizzes/resources (`mcp/vo_academy_worker.py`). |
| **WO-036 (Phase 19)** | Pro Arrangement & Bounce Suite: drag-and-drop audio/MIDI import, timeline clip move/trim/fade/split/markers & cached waveforms, draggable rack nodes with bypass/delete, RTZ (`Home`), multi-format export (WAV 16/24, FLAC-24, OGG), and `track.bounce_to_stem`. |
| **WO-037 (Phase 20)** | MIDI Production Powerhouse: Piano Roll velocity stalk lane, Shift-lasso, chord stamping, ghost notes & key audition, 6x16 FL-style Step Sequencer dock with swing (`midi.write_step_pattern`), and 256-note retrospective MIDI capture (`recording.capture_retrospective`). |
| **WO-038 (Phase 21)** | Pitch, Spectral & Mastering Suite: YIN-based `AutoPitchPlugin` with live needle tuner faceplate, cached FFT spectrogram & spectral-subtraction `Denoise` with wheel zoom/pan, and pinned `MasterStrip` (`mixer.apply_mastering`). |
| **WO-039 (Phase 22)** | FL-Studio-Style Interface: F11/Esc fullscreen & `layout.xml` window/layout persistence with display clamping, draggable `StretchableLayoutManager` splitters, detachable floating panel windows (`DetachablePanelWindow`), Arrangement scrollbars + clickable song overview minimap, pinch-zoom (`mouseMagnify`), inertial viewport drag-scroll, workspace-bar swipe navigation, touch mode (32 px targets), and 100–200% live UI scaling. |
| **WO-040 (Phase 23)** | TR-808 16-step hardware sequencer: 4 pattern banks with per-step velocity/accent/probability and per-voice mute, swing, Euclidean auto-fill, four factory grooves, sample-accurate transport clocking into `Tr808DrumPlugin`, session JSON persistence, bake-to-MIDI clip, `drum808.*` JSON-RPC + FastMCP tools, and a detachable faceplate UI. |
| **WO-041 (Phase 24)** | Opt-in LAN Web Companion: stdlib HTTP server with a rotating 6-digit PIN, HMAC-signed `HttpOnly; SameSite=Strict` sessions, per-IP `429` rate limiting, a strict 13-route allow-list forwarding only to the loopback DAW IPC, an offline single-file touch UI for the VO Booth (record/punch/ADR/takes/teleprompter) and 16-pad RPG soundboard (trigger, master gain, panic), matching DAW RPCs, `companion_status` / `companion_generate_pin` MCP tools, and a desktop start/stop dialog. |
| **WO-042 (Phase 25)** | Runnable Android/Oboe APK shell: platform-neutral `Tr808SequencerState` reused with `TCS_MOBILE_CORE_ONLY` (no JUCE in the native Android build), an allocation-free Oboe engine with 8-voice 808 synthesis and the 16-step clock, JNI bridge, Compose shell with 808 pads/sequencer, an embedded LAN-companion WebView tab, engine diagnostics, and a `scripts/build-android.ps1` gate that verifies 16 KB ELF `LOAD` alignment. |
| **WO-043 (Phase 26)** | Detachable-workspace hardening: pure multi-monitor/DPI bounds clamping, a Reset Layout command, detached-window shortcut forwarding (TextEditor-safe), deterministic reload/shutdown ordering, NaN/wrong-type config resilience across layout and 808 state, and an expanded WO-043 headless regression block. |

### Free Plugins

The **Get More Plugins** button in the studio header opens a curated list of
free and open-source VST3 plugins. Links open only on tap in your own browser —
the app never downloads or runs installers. Links only — no plugin binaries are
bundled or distributed by TCS.

| Name | What it is | License | Official URL |
|---|---|---|---|
| Surge XT 1.3.4 | Full hybrid synth, 2,800+ patches | GPL-3.0-only | https://surge-synthesizer.github.io/ |
| Vital | Modern wavetable synth, spectral warping | GPL-3.0-only | https://vital.audio/ |
| Dexed | Yamaha DX7 FM emulation, loads DX7 sysex | GPL-3.0-only | https://asb2m10.github.io/dexed/ |
| OB-Xd | Oberheim-style analog poly synth | GPL-3.0-only | https://www.discodsp.com/obxd/ |
| Helm | Clean poly synth, light on CPU | GPL-3.0-only | https://tytel.org/helm/ |
| Odin 2 | 24-voice wavetable/FM/subtractive | GPL-3.0-only | https://www.thewavewarden.com/odin2 |
| ChowKick | Open-source kick synth (ChowDSP family) | BSD-3-Clause | https://github.com/Chowdhury-DSP/ChowKick |
| TAL-NoiseMaker | Free workhorse synth | Freeware (not open source) | https://tal-software.com/products/tal-noisemaker |

Full reference also lives in [docs/PLUGIN_LINKS.md](docs/PLUGIN_LINKS.md).

---

## Keyboard Shortcuts & Zoom Controls

- **`Space`**: Toggle Play / Stop (or stop active recording)
- **`Home`**: Return transport to the start
- **`F11`**: Toggle fullscreen; **`Esc`** exits fullscreen
- **`Ctrl + Z`** / **`Ctrl + Y`** (or **`Ctrl + Shift + Z`**): Undo / Redo
- **`Ctrl + S`**: Save session
- **`Ctrl + =`** (or **`Ctrl + +`**) / **`Ctrl + -`**: Horizontal zoom in / out across Timeline and Piano Roll
- **`Ctrl + Mouse Wheel`**: Zoom timeline or piano roll at cursor; **`Shift + Mouse Wheel`** (or horizontal wheel): scroll beat offset
- **`Ctrl + 1 / 2 / 3`**: Studio / Modular Rack / VO Booth workspace

### Layout, detached panels & touch (WO-039)

- Drag the 4 px dividers to resize Arrangement, Piano/Wave Editor, Mixer and Rack.
  Pane minima are 120 / 120 / 80 / 80 logical pixels; a tall dock stack scrolls
  instead of crushing the panes. Default dock heights and the 30/32/rest split are preserved.
- Use a pane's **Pop** button to float it; **Re-dock** or the window close button
  returns the same component, without reloading the session or changing Undo.
- Arrangement has draggable horizontal/vertical scrollbars and a whole-song
  overview above the ruler. Click the overview to navigate or drag its viewport.
- Pinch zoom is available in Arrangement, Piano Roll and Wave Editor.
  Drag empty Mixer/Rack/plugin-parameter backgrounds to scroll with inertia;
  faders, parameter sliders and rack-module drags retain their editing behaviour.
- Swipe horizontally **on the workspace switcher only** to cycle workspaces.
  Swipes inside Arrangement remain timeline scrolling.
- **Audio Settings** includes **UI Scale** (100 / 125 / 150 / 175 / 200%) and
  **Touch Mode** (at least 32 px transport/workspace targets). Header rows wrap
  when needed rather than overlap.
- Window placement, native maximization, panel visibility, splitter positions,
  floating windows, scale and touch mode are saved separately from the session in
  `Documents/Toxic Creationz Studio/layout.xml`. Off-screen windows are clamped
  to connected monitors. F11 fullscreen is never restored at startup.

Repository/branch and work-order reconciliation is recorded in
[docs/SHARED_BRIEF.md](docs/SHARED_BRIEF.md#repository-reconciliation-wo-001wo-039).

---

## Prerequisites

- **OS:** Windows 10 / 11 (x64)
- **Compiler:** Visual Studio 2022 (`Desktop development with C++`)
- **Build System:** CMake >= 3.22
- **Python (optional, for MCP Co-Producer):** Python >= 3.10

### Fetch Submodules

```powershell
git submodule update --init --recursive
```

This populates `third_party/JUCE` and `third_party/tracktion_engine` (`tracktion_core`, `tracktion_graph`, `tracktion_engine`).

---

## Build, Smoke Test & Windows Packaging

```powershell
# 1. Configure & build Release (VS 2022 x64)
cmake -B build -S . -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release -j 8

# 2. Run headless end-to-end engine & IPC smoke test
.\scripts\test-windows-smoke.ps1 -Runs 5

# 3. Run zero-dependency Python MCP worker unit tests
python -B -m unittest discover -s mcp -p "test_*.py" -v

# 4. Package portable Windows Release archive (dist/ToxicCreationzStudio-win64.zip)
.\scripts\package-windows.ps1 -BuildConfig Release -OutputDir dist
```

### Secret-leak gate (pre-commit hook)

This repo is public, so a single mistaken `git add .` + push would publish a
credential instantly. The client-side gate is `tools/leak_scan.py` (9 secret
patterns + user-profile absolute paths + forbidden paths such as
`ai_brain_secrets.json`, `*.key`, `*.pem`, `.env*`). Activate it once per clone:

```powershell
git config core.hooksPath .githooks
```

The hook runs `python tools/leak_scan.py --staged` on every commit and blocks
on any hit (bypass only deliberately with `git commit --no-verify`, and only
for a confirmed false positive — never for a real secret). It prints counts and
`file:line` locations only, never the matched text. Run it by hand any time:

```powershell
python tools/leak_scan.py --staged --untracked
```

**Deferred (Glenn-applies, not in this repo):** the CI leak-scan step (a
`leak-scan` job in `windows-build.yml`) and the server-side enable — Secret
Scanning + Push Protection (+ non-provider patterns) in Repo Settings →
Code security. This VM's token cannot push workflow files or change those
settings, so both are recorded here rather than attempted.

---

## AI Co-Producer MCP Server Setup (`127.0.0.1:9450`)

1. Launch **Toxic Creationz Studio** (`AI DAW.exe`); the native IPC server automatically listens on `127.0.0.1:9450`.
2. The IPC bridge is authenticated (Recon6-AUTH): the DAW mints a random per-launch loopback token, prints it once on startup as `[DAW_IPC] listening on 127.0.0.1:9450 token=... scope=...`, and requires it as the first frame on every connection. Set it for the bridge before starting it:

```powershell
$env:TCS_DAW_IPC_TOKEN="<token from the DAW's [DAW_IPC] line>"
```

   Or pre-share a token by setting `TCS_DAW_IPC_TOKEN` before launching both the DAW and the bridge (the reliable path for a GUI launch). The token defaults to `read_only` scope: only read-only tools work until both processes are relaunched with `TCS_DAW_IPC_SCOPE=mutate` (or `destructive` for delete/spend tools such as `forget_voice`). See `TOOL_SCOPES` in `mcp/daw_mcp_server.py` for the per-tool scope table.
3. Install Python dependencies and start the MCP server (for Claude Desktop, Cursor, or Antigravity):

```powershell
pip install -r mcp/requirements.txt
python mcp/daw_mcp_server.py
```

### Exposed MCP Tools

- **Session, Recording & Transport:** `get_session_state`, `control_transport` (`play`, `stop`, `record`, `bpm`, `beat`, `click`, `loop`, `loop_start_beat`, `loop_end_beat`, `count_in_bars`), `list_recording_inputs`
- **Tracks, Chords & Piano Roll:** `create_instrument_track` (`4osc`, `tr808`, `sampler`, `tape`, `none`), `generate_chord_progression` (voice-led Roman numerals), `quantize_track_to_scale` (scale pitch + beat grid), `write_piano_roll_notes`, `get_piano_roll_notes`, `duplicate_arrangement_section`
- **Mixer, EQ, FX Sends, Presets & Automation:** `set_mixer_channel` (volume, pan, mute, solo, record arm, input device), `auto_balance_mix_lufs` (BS.1770-style K-weighted, gated LUFS gain-matching with peak-headroom safety), `set_plugin_preset` (list/apply built-in synth, FX & hardware factory presets), `set_track_eq` (`low_db`, `mid_db`, `high_db` in `[-18, +18]` dB), `configure_fx_send` (Aux Send to shared Reverb/Delay return bus), `write_track_automation`, `get_track_automation`
- **Modular Rack:** `get_modular_racks`, `add_rack_machine` (`4osc`, `sampler`, `tr808`, `vintage_sampler`, `tape`, `compressor`, `chorus`, `phaser`, `lowpass`, `pitchshift`, `reverb`, `delay`, `eq`, `cv_lfo`, `cv_wobble`, `cv_splitter`, `cv_envelope`, `cv_step`), `add_rack_module` (placed CV/hardware modules with pin introspection), `patch_modular_rack`
- **Audio, Pitch Transcription, Stems, BGM & Export:** `generate_bgm_arrangement`, `process_audio_clip`, `transcribe_audio_to_midi` (YIN monophonic or polyphonic Constant-Q audio-to-MIDI into a new or existing MIDI track), `comp_track_takes` (multi-take loop comping), `generate_ai_audio_stem` (Arioso / Suno / ElevenLabs / offline synth), `separate_audio_stems` (Demucs or offline 4-band stereo stem splitter + DAW import), `import_audio_stem`, `export_master_wav`
- **Voice Acting Studio (Phase 7):** `analyze_vo_specs` (BS.1770 / ACX pass-fail), `export_abc_audition`, `punch_and_roll_splice`, `load_vo_script`, `generate_vo_practice_script` (copyright-free copy + 5-P cues), `build_vo_demo_reel_layout` (vocal strip + ducked bed)

`generate_ai_audio_stem` delegates WAV synthesis to `mcp/ai_audio_worker.py` (automatically using `arioso` when installed, or falling back to a stereo 44.1 kHz key/tempo-synced synthesizer), saves stems to `~/Documents/Toxic Creationz Studio/GeneratedStems/`, and imports them cleanly via `audio.import_file`.

---

## Repository Layout

```text
CMakeLists.txt                       # JUCE 9 + Tracktion Engine build configuration
.github/workflows/windows-build.yml  # Windows CI build, --smoke-test, Python unit tests, zip validate & artifact
.github/workflows/cross-platform-build.yml # macOS-15 / Ubuntu-22.04 core-isolation + MCP tests on PRs & main
scripts/package-windows.ps1          # Portable Win64 release zipper (exe + mcp + README)
docs/SHARED_BRIEF.md                 # Pipeline status & Work Order engineering records
mcp/
  daw_mcp_server.py                  # FastMCP server speaking JSON-RPC 2.0 over 127.0.0.1:9450
  ai_audio_worker.py                 # Hybrid AI stem generator (Arioso optional + offline synth fallback)
  test_mcp_server.py                 # Zero-dependency unittest suite
  requirements.txt                   # mcp, pydantic
src/
  Main.cpp                           # JUCEApplication + headless --smoke-test regression suite
  MainComponent.h/.cpp               # Engine/Edit lifecycle, two-row studio header, shortcuts, IPC
  StudioLookAndFeel.h                # Dark studio LookAndFeel palette
  StudioPluginWindow.h               # Native VST3, preset bar, 4OSC/Sampler & generic plugin editors
  LayoutState.h                      # Desktop-only layout.xml model and connected-display clamping
  DetachablePanelWindow.h/.cpp        # Non-owning floating panel host with safe asynchronous re-dock
  PluginPresetManager.h/.cpp         # Factory preset bank, .trkpreset XML save/load & 808 Sampler kit seeder
  ArrangementView.h/.cpp             # Zoomable multi-track timeline, loop range, arm pills & automation overlay
  PianoRollComponent.h/.cpp          # Zoomable grid-snapping MIDI editor
  MixerComponent.h/.cpp              # Channel strips, 3-band EQ, Reverb/Delay inserts, Aux sends, meters, rec arm
  RecordingManager.h/.cpp            # Live Wave/MIDI device enumeration, arming, virtual MIDI & count-in
  AutomationManager.h/.cpp           # Tracktion AutomationCurve & AuxSend/AuxReturn FX bus helpers
  CvRackPlugins.h                    # CvLFO, Wobble SVF, 1-to-4 Splitter, Envelope Follower & 8-Step Modulator
  HardwareRackPlugins.h              # Built-in TR-808 Drum Synth, 12-Bit Vintage Sampler & Analog Tape Deck
  ModularRackComponent.h/.cpp        # Reason-style te::RackType patchbay GUI
  RiffLibrary.h/.cpp                 # Starter riff pack provisioner & key/energy metadata
  BgmGeneratorComponent.h/.cpp       # Generative riff-layering UI & solver
  DawIpcServer.h/.cpp                # Localhost TCP JSON-RPC 2.0 server
  WaveformEditorComponent.h/.cpp     # Non-destructive waveform viewer, bounce-to-take DSP & To MIDI trigger
  AudioToMidiTranscriber.h/.cpp      # Zero-dependency C++ YIN pitch tracker & MidiClip transcriber
  MixdownExporter.h/.cpp             # Synchronous offline stereo WAV renderer
  MidiKeyboardDock.h/.cpp            # Virtual QWERTY/click keyboard with live audition & Step Rec
```
