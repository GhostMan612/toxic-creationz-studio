## Pipeline State

- WO-043 / Phase 26 (detachable-workspace hardening and regression sweep) is
  under implementation on `dev/v2.7-v23-polish` in the dedicated worktree
  `C:\tcs-worktrees\v2.7-v23-polish`, cut from `origin/main` `b08a1dc`.
- WO-042 / Phase 25 (Android/Oboe APK shell) is implemented and locally verified
  on `dev/v2.6-android-oboe-shell` in the dedicated worktree
  `C:\tcs-worktrees\v2.6-android-oboe-shell`. All Android-specific code lives
  under `android/` + `scripts/build-android.ps1`; the desktop CMake targets are
  unchanged. `Tr808SequencerState.h` becomes JUCE-free only under
  `TCS_MOBILE_CORE_ONLY=1`, which the Android native build defines. See the
  WO-042 verification record below.
- WO-041 / Phase 24 (LAN Web Companion) is under implementation on
  `dev/v2.5-lan-companion` in the dedicated worktree
  `C:\tcs-worktrees\v2.5-lan-companion`. The companion is opt-in (OFF at
  startup), binds only when the user starts it, authenticates with a rotating
  PIN + HMAC session, and forwards ONLY its 13-route allow-list to the loopback
  DAW IPC. `docs/LAN_COMPANION_SECURITY_GATE.md` remains the broader gate: its
  SSRF-guard and general path-jail items are outside this companion's
  allow-listed surface and are not claimed complete by WO-041.
- Current base: `origin/main` at `f60e30e` (merge of PR #40, fix/audit-werror-list-render-progress-window, on top of the PR #29 render/threadpool merge `3159448`, the PR #34 main-break fix `3ceeff4`, and the PR #19 / WO-039 merge `41694fe`, tag `v2.3.0`); WO-001–WO-039 are merged.
- WO-039 / Phase 22 is merged to `main` in [PR #19](https://github.com/GhostMan612/toxic-creationz-studio/pull/19) (`41694fe`, tag `v2.3.0`).
  The user explicitly overrode the blueprint's old no-PR rule. Release 5/5, Python 114/114,
  default Windows ASAN and portable-package gates passed; see the verification record
  and sanitizer limitation below.
- WO-040 / Phase 23 (editable 16-step TR-808 sequencer) is under implementation on
  `dev/v2.4-808-sequencer` in the dedicated worktree `C:\tcs-worktrees\v2.4-808-sequencer`,
  cut from `origin/main` `d8ca026`. Its blueprint package (`PHASE23-26-ROADMAP.md`,
  `WO-040`..`WO-043`) is committed there. No PR, merge or release is claimed yet.
- Remote inventory: sixteen branch heads (main + eight dev branches + five docs/handbooks branches + two audit-fix branches). No branches, tags,
  or existing releases are deleted or rewritten by this reconciliation.
- See [Repository reconciliation](#repository-reconciliation-wo-001wo-039) for
  content-equivalence findings, specification gaps, release metadata and verification scope.

## Audits & multi-agent orchestration (M-B7)

- **Worktree rule:** audit and build work happens in a dedicated worktree cut
  fresh from `main` (one worktree per track/PR), never in the main clone and
  never in another track's worktree. A worktree is removed after its work
  lands or is abandoned; `git worktree remove` (never `rm -rf`) is the way
  out. Stale worktrees and branches are inventoried, not silently deleted —
  see the Git/CI-CD audit C-04 for the inventory shape.
- **Read-only auditors:** an audit track reads the repo (and the live GitHub
  state via `gh api` / `gh pr view`) and writes its findings to a report
  outside the repo. It creates no branches, no commits, no PRs, and no
  merges. Implementation PRs are built by a separate builder from the audit's
  draft plans; the auditor never builds what it audits.
- **One track at a time for builds:** PR builds land one at a time; merge
  decisions are Glenn's alone (see [Loop Rules](LOOP_RULES.md)).
- **Loop rules, merge shape, PR lifecycle, bisect:**
  [docs/LOOP_RULES.md](LOOP_RULES.md). Read it before opening or merging a PR.

### Historical implementation milestones (not current branch/PR status)

- Merged (PRs #1-#11): WO-001 through WO-011 on `main` (`c632f8c`, PR #11 merge of WO-011 `918625a`).
- Merged (PR #12): WO-012 through WO-020 from `dev/v1-complete` into `main` — continuous-build batch
  reconciled; zero open PRs remain.
- Merged (PRs #13-#16): cross-platform CI repairs — Linux XInput2 headers, `macos-15`
  runner label, Linux core-isolation build fixes, and `libatomic` link. `main` @ `3ef620c`
  is green on both Windows and cross-platform workflows.
- Phase 7 is active on `dev/v1.1-vas` (branched from `bddfb78` after the `v1.0.0` tag).
  WO-021 (Voice Acting Studio Suite) implemented directly on that branch with no PR
  per the work order: `VocalChannelPlugin` (4-stage HPF/gate/de-esser/limiter +
  5 VO presets), punch-and-roll splice, slate-tagged takes, A/B/C audition export,
  `VocalSpecAnalyzer` (BS.1770 + ACX/audition checks), 3 RPCs + 3 MCP tools,
  and 4 new Python tests (36/36 total). WO-022 (Script Teleprompter, monitor-only
  Anime ADR 3-beep cue + 4-2-15 pacer, 4 Character FX macro presets, AI Voice
  Director RPC/MCP tools) implemented directly on the same branch with no PR;
  Python suite now 40/40. Phase 7 Voice Acting Studio Suite (WO-021–WO-022) complete.
  WO-022B added boutique hardware faceplates, custom rotary/fader/LED LookAndFeel
  controls, catenary rack cables with hover/right-click disconnect, and the
  Studio / Modular Rack / VO Booth workspace suite switcher (Phase 8/9 placeholders only).
- Phase 8 Game Forge opened on `dev/v1.2-game-forge` with the WO-023..WO-026 blueprints
  committed. WO-023 (procedural `SfxForgeEngine`, seeded variation batcher, zero-click
  seamless loop renderer, 2 RPCs + 2 MCP tools) implemented directly on that branch
  with no PR; Python suite now 44/44.
- Phase 8 Game Audio & Asset Forge Suite (WO-023..WO-024) is complete: the
  `GameForgeComponent` dock drives seeded SFX forging, adaptive phase-locked stems,
  VOX bark trimming/normalization and a Godot 4 `audio_manifest.json` pack; 3 RPCs +
  3 MCP tools, Python 48/48.
- Phase 8 deep music theory (`WO-024B`) is complete on `dev/v1.2-game-forge`:
  `MusicTheoryEngine` (12 keys, 16 scales/modes, 14 genre profiles, Bjorklund-style
  Euclidean rhythms, multi-section song-form/motif/counter-melody generator), wired
  into the BGM UI, IPC (`theory.get_catalog`, `midi.generate_song_arrangement`) and
  FastMCP; Python 52/52.
- Phase 9 (`WO-025`) on `dev/v1.3-rpg-soundboard`: zero-allocation `RpgSoundboardPlugin`
  with six crossfading procedural biomes, mood intensity, 8-voice lock-free SFX pool,
  3 RPCs and 3 MCP tools; Python 56/56.
- Phase 9 Pathfinder God Live Soundboard Suite (WO-025–WO-026) is complete:
  `RpgSoundboardComponent` 4×4 pad dock, six biomes, GM voice toggle bar, encounter
  cue RPC/MCP bridge and persisted custom pad WAV paths; Python 60/60.
- Phase 10 Ghost Tutor (WO-027) is complete on `dev/v1.4-ghost-tutor`:
  `GhostTutorComponent` chat dock, compiled `GHOST_KNOWLEDGE.md` fallback, local
  Ollama brain, guided walkthroughs, confirm-before-act chips and `ghost.*` RPCs;
  Python 64/64.
- Phase 11 GhostBrain Co-Producer (WO-028) is complete on `dev/v1.4b-ghostbrain`:
  local-only voice prints with explicit consent, deterministic audio identification,
  reference-conditioned multi-stem generation and one-undo arrangement import;
  Python 69/69.
- Phase 12 True-to-Hardware Rack Faceplates (WO-029) is complete on
  `dev/v1.5-faceplates`: 11-column TR-808 strip with 10 bound voice-level knobs
  and a display-only 16-step LED row, SP-1200 4×4 pad grid and waveform preview + sample-name label, rotating tape
  reels, hardware bus-comp and vocal channel strips, all vector-drawn and
  image-free.
- Phase 13 SFX Forge Panel & UI Touch Sounds (WO-030) extends `GameForgeComponent`
  with seven deterministic touch-sound presets and `UiSoundService` lock-free
  one-shot monitoring, app-level mute/volume settings and `sfx.*` RPCs; Python
  73/73.
- Phase 14 In-App Free Plugin Discovery (WO-031) adds a dark `Get More Plugins`
  dialog with eight curated VST3 links, explicit license badges, tap-only browser
  launch and rescan convenience; doc/UI URL parity is enforced by unit test.
- Phase 15 Hybrid Cloud/Local LLM Router (WO-032) adds `mcp/llm_router.py`
  (local Ollama fast path, cloud `:free` heavy path, automatic fallback), local
  UVR5 model discovery/reuse, one-shot song-to-MIDI deconstruction MCP tools and
  an AI Brain settings dialog that never writes secrets into `te::Edit`; Python
  79/79.
- Phase 15b UVR5 Phase A (worker-only, no C++) extends the WO-032 reuse bridge:
  arch-aware model discovery (VR Architecture, MDX-Net, MDX23C, BS-RoFormer,
  MelBand RoFormer, Demucs v3/v4; 2/4/6 stems), a configured default model
  instead of alphabetical-first, per-model parameters (segment/overlap/window/
  aggression, only where the installed `audio-separator` exposes them),
  named ensembles with per-model caching and per-stem plans, a secondary-model
  cleanup pass, batch separation, `stop_event` on the uvr5 path, and 6-stem
  (guitar/piano) routing into `deconstruct_song_to_midi`. Single-model default;
  ensemble is opt-in — on a CPU-only machine each extra model costs a full
  separation pass. See `docs/THIRD_PARTY_NOTICES.md` for the UVR /
  audio-separator credit. The AiBrainSettingsComponent ensemble picker is
  Phase B (C++), not this run.
- Phase 16 Guitar Tablature Roll & Digital Pedalboard (WO-033) + Full Repo De-Stubbing Sweep
  complete on `dev/v1.9-guitar-suite` (`v1.9.0`): platform-neutral Viterbi six-string solver
  with six tunings and graphical 6-string + ASCII tab roll, five zero-allocation native
  stompboxes (`getBusses()` stereo routing + rack/mixer/preset wiring), hardened Python
  voice/identify workers, real `AudioIODeviceCallback` monitor output for `UiSoundService`
  + `AdrCueGenerator`, persisted `AiBrainSettingsComponent`, race-free `GhostBrain`, repaired
  `GhostTutor`/`RpgSoundboard`/`VintageSamplerEditor` SP-1200 pads, and `PluginLinksComponent`
  button layout + `PLUGIN_LINKS.md` packaging; Python 84/84.
- Phase 17 Studio FX Chain Reverse-Engineer & Riff Remixer (WO-034) complete on
  `dev/v2.0-fx-remixer` (`v2.0.0`): `FxFingerprintAnalyzer`, `audio.analyze_fx_chain` /
  audio.replicate_fx_chain RPCs, Wave Editor Match FX button, and mcp/riff_remixer.py;
  Python 88/88.
- Phase 18 Seamless Mix-CD Blender & VO Career Academy (WO-035) complete on
  `dev/v2.1-mixcd-vo-academy` (`v2.1.0`): Camelot-ordered `MixCdBlender` with mixed-SR
  resampling, `MixCdBlenderComponent`, VO Career Academy sub-tab, `mixcd.render_blend` RPC,
  and `mcp/vo_academy_worker.py`; Python 92/92.
- Phases 19–21 Core DAW Pro Power Suite (WO-036..WO-038) complete on
  `dev/v2.2-daw-pro-suite` (`v2.2.0`): smart timeline drag/trim/fade/markers/drop, draggable
  rack nodes, multi-format export (WAV/FLAC-24/OGG) & `track.bounce_to_stem`, Piano Roll
  velocity lane/lasso/chord stamps/ghost/audition, 6x16 Step Sequencer dock, 256-note
  retrospective MIDI capture, `AutoPitchPlugin` YIN tuner, FFT Spectrogram + `Denoise`, and
  pinned `MasterStrip` (`mixer.apply_mastering`); Python 94/94.
- Phase 22 FL-Studio-Style Interface (WO-039) merged to `main` in PR #19 (`41694fe`, `v2.3.0`):
  F11/Esc fullscreen toggle, `layout.xml` window/splitter/panel/scale persistence with display
  clamping, `StretchableLayoutManager` draggable splitters, detachable floating panel windows
  (`DetachablePanelWindow`), real Arrangement `ScrollBar`s + clickable `ArrangementOverviewStrip`
  minimap, `mouseMagnify` pinch zoom, inertial `Viewport` drag-scroll, workspace-bar swipe
  navigation, touch-mode 32 px targets, and 100–200% UI scaling. Local automated gates
  passed (Python 114/114, Release 5/5, default Windows ASAN, validated portable ZIP).
- Full repo sweep / reconciliation (local on `fix/repo-sweep-reconciliation`): verified
  WO-001..WO-020 against source; restored the two unimplemented briefing CV modules
  (`CvEnvelopeFollowerPlugin`, `CvStepModulatorPlugin`), fixed the unreachable Android
  Oboe define (now applied to `tcs_core`), made the `basic_pitch` fallback return an
  explicit `status: unavailable`, hardened `package-windows.ps1` + Windows CI against
  zero-filled executables, enabled cross-platform CI on pull requests, and refreshed
  the README/Android guide. `auto_balance_lufs` now measures BS.1770-style
  K-weighted gated LUFS via `src/LoudnessMeter.h`; a runnable Android client (JNI/Oboe
  app + touch UI) remains next-phase work, not a WO-020 deliverable.
- Continuous Dev (`dev/v1-complete`, branched from `918625a`): `WO-012` (`4268ada`), `WO-013` (`cc59e83`),
  `WO-014` (`08a89a1`), `WO-015` (`16522de`), `WO-016` (`6ecc571`), `WO-017` (`43eb2e0`),
  `Hardware Rack Suite` (`525d672` + `0780725`), `WO-018` (`d424c5e`), `WO-019` (`e5000ab`)
  and `WO-020` complete and locally verified —
  `PluginPresetManager` factory preset bank & `.trkpreset` XML round-trip, `4OSC` oscillator/unison/FX
  editor strip, `Multi-Sampler (808 + Synth Kit)`, native `HardwareRackPlugins.h` suite (`Tr808DrumPlugin`
  5-out + 2-ch stereo + CHat->OHat choke, `VintageSamplerPlugin` 12-bit ZOH + stereo reconstruction LPF +
  WAV loader, `AnalogTapePlugin` wow/flutter + 85 Hz head bump + asymmetric saturation on both 3-ch rack &
  2-ch track inserts), `WO-018` AI Co-Producer Scaling (`midi.generate_progression`, `midi.quantize_scale`,
  `mixer.auto_balance_lufs`, `arrangement.duplicate_section`, Suno/ElevenLabs/Demucs optional adapters +
  offline 4-band stereo stem splitter `separate_stems` / `separate_audio_stems`, `WO-019` Advanced Audio DSP
  (`SidechainCompressorPlugin` Pin 3/4 ducking + 3 factory presets, multi-take loop comping with
  `recording.comp_takes`, polyphonic Constant-Q `transcribePolyphonic` + `basic_pitch` offline fallback),
  `WO-020` Cross-Platform CMake (MSVC guards, macOS/Linux/Android-Oboe, `tcs_core` / `tcs_core_isolation`,
  `PlatformConfig.h`, `cross-platform-build.yml`), 5/5 Release
  `--smoke-test` (`PASS`), isolated ASAN `RelWithDebInfo` `--smoke-test` (`exit 0`, clean), `28/28` Python
  `unittest` (`OK`), and portable Release zip `dist/ToxicCreationzStudio-win64.zip`.
- Workflow: Local development on `dev/v1-complete` (no PRs opened during continuous build). Muse is a
  post-completion PR doctor only — engaged after a full section is built and coded, never alongside
  development of a specific module. LongCat 2.5 is the sole local writer for work orders.
- Smoke convention: Release build + `--smoke-test`; all temp dirs under
  `%TEMP%`, never `%LOCALAPPDATA%\hermes`.
- What the 5× smoke runs prove — and do not prove (QA-J A-06): each of the
  five runs is a fresh process, serialised by a named mutex, so 5× proves
  determinism across processes. It does not prove order-independence within
  one process (the 39 `PASS` blocks run in fixed order every time; no
  shuffled-order run exists), no repeated render, no repeated load/save
  loop, and no concurrency. The A-07 soak block (10× edit/render loop in
  one process) covers the repeated-loop half; the scan generation guard
  covers the concurrency half. The WO-002 persistence check compares file
  size + SHA-256 content hash, not `getLastModificationTime()` equality —
  filesystem timestamp granularity can make "unmodified" read as modified.
  The two IPC port-scan ranges are 50 ports each (19450–19499,
  19500–19549, plus 19550–19599 for the A-05 stress block): a
  deterministic-failure cliff, not a flake — if every port in a range is
  occupied the smoke run fails 5/5 with "could not bind a loopback test
  port". Wider ranges make the cliff harder to hit; they do not remove it.
- QA run records (D15, Glenn 6 Dec 2026 — DECIDED, overrides the Wave 5
  JSONL shape): one JSON file per smoke run at
  `docs/qa/runs/<date>_<sha>.json` (UTC date + full 40-char SHA), status
  `pass | fail | flaky | quarantined`, written by
  `scripts/test-windows-smoke.ps1` in CI only (a local run writes nothing)
  and in a `finally` block so a failing run still records `"fail"` and
  still fails the job. Record contract: `docs/qa/README.md` (written by
  PR #69); schema gate: `mcp/test_qa_runs_schema.py`. The record only
  becomes versioned if the workflow commits it back to the PR branch
  (commit-back, DRAFT-FOR-GLENN — Glenn's call); until then it dies with
  the runner. Retention: records are per-run evidence, kept with the
  branch they attest; reclassify a known flake by editing that run's file
  on its branch (24-hour quarantine rule), never by rewriting history.
- QA-F timing baseline (A-01, first run — informational, never gated):
  the `--smoke-test` QA-F block renders all 17 rack plugins at 128 samples
  / 48 kHz, N=1000 blocks in series, and prints per-plugin and full-chain
  `steady_clock` mean/p95/max as `[SMOKE_TEST] TIMING:` lines. The numbers
  below are the first CI run's baseline, recorded here so a later run can
  be compared; wall-clock p95 trends nightly on a pinned machine with a
  20–25% regression threshold. [BASELINE PENDING — fill from the first CI
  run of the B-TESTS-B PR; do not invent numbers.]
- Engine quirk surfaced by WO-008 (resolved in WO-009): `insertWaveClip` can
  store a clip source as a path relative to the edit file, which previously
  did not resolve without a project or `Edit::filePathResolver`. `WO-009`
  installs a `SafePointer`-guarded `Edit::filePathResolver` on `attachEdit`
  and after `Save As` (cleared on all 3 teardown paths before `edit.reset()`).

## Work Order Index (LongCat <-> Muse)

| Work Order | Title | State |
| --- | --- | --- |
| WO-001 | Phase 1 Hardening, Session Persistence & Automated Verification | Merged to `main` (`7d67dba`, PR #1) |
| WO-002 | Project Data Safety & Scanner Lifecycle Hardening | Merged to `main` (`77aea26`, PR #2) |
| WO-003 | Multi-Track Arrangement Timeline & FL Studio-Style Piano Roll | Merged to `main` (`f0ea3cb`, PR #3) |
| WO-004 | Interactive Channel Mixer, VST3 Plugin Rack & Audio Device Settings | Merged to `main` (`757e8cc`, PR #4) |
| WO-005 | Reason-Style `RackType` Modular Audio, MIDI & CV Patchbay | Merged to `main` (`5e36347`, PR #5) |
| WO-006 | Phase 3 Riff-Layering BGM Solver, Starter WAV Provisioner & Time-Stretched Audio Clips | Merged to `main` (`4105512`, PR #6) |
| WO-007 | Phase 4 Native JSON-RPC 2.0 IPC Server (`DawIpcServer`) & Python FastMCP Co-Producer Bridge | Merged to `main` (`074feb9`, PR #7) |
| WO-008 | Phase 5 Audacity-Style Non-Destructive Waveform Editor & Bounce-to-Take DSP | Merged to `main` (`2f1264f`, PR #8) |
| WO-009 | Phase 6 Session Portability (`filePathResolver`), Master Mixdown Export (`Export WAV`) & MCP Rack/Stem RPCs | Merged to `main` (`e9fe611`, PR #9) |
| WO-010 | Phase 7 Two-Row Studio Header, Metronome/Loop Transport, Virtual MIDI Step-Rec & Windows Packaging | Merged to `main` (`377c51c`, PR #10) |
| WO-011 | v1.0 Release Candidate: 1-to-4 CV Splitter, Track 3-Band EQ & Metering, Hybrid AI Worker & Production Docs | Merged to `main` (`c632f8c`, PR #11) |
| WO-012 | Live Audio & MIDI Recording, Per-Track Record Arming & 1-Bar Count-In | Merged to `main` (`dev/v1-complete`, `4268ada`, PR #12) |
| WO-013 | Automation Lanes, Aux Send/Return FX Bus, Zoomable Views & Studio Ergonomics | Merged to `main` (`dev/v1-complete`, `cc59e83`, PR #12) |
| WO-014 | YIN Audio-to-MIDI Pitch Transcription, Waveform Editor `To MIDI`, MCP Transcription Tool & Final v1.0 Packaging | Merged to `main` (`dev/v1-complete`, `08a89a1`, PR #12) |
| WO-015 | Live Studio QA Polish: Plugin Editor Windows, Timeline Vertical Scroll, Wave-to-MIDI Switch, QWERTY Focus & Mixer Aux Sends | Merged to `main` (`dev/v1-complete`, `16522de`, PR #12) |
| WO-016 | Post-v1.0 Architectural Audit Hardening: Real SVF CV Wobble Filter, RackType I/O & Pin Directionality, Clip-Transpose Transcription & Lifecycle Safety | Merged to `main` (`dev/v1-complete`, `6ecc571`, PR #12) |
| WO-017 | Factory Sound Preset Bank, `.trkpreset` XML Save/Load, `4OSC`/Sampler UI, Multi-Machine Rack & `set_plugin_preset`/`add_rack_machine` MCP | Merged to `main` (`dev/v1-complete`, `43eb2e0`, PR #12) |
| WO-016B | Reason-Style Native Hardware Rack Suite: `Tr808DrumPlugin`, `VintageSamplerPlugin`, `AnalogTapePlugin`, `rack.add_module` & Hardware Presets/Hardening | Merged to `main` (`dev/v1-complete`, `0780725`, PR #12) |
| WO-018 | AI Co-Producer Scaling: `midi.generate_progression`, `midi.quantize_scale`, `mixer.auto_balance_lufs`, `arrangement.duplicate_section` & Cloud/Demucs Stem Worker | Merged to `main` (`dev/v1-complete`, `d424c5e`, PR #12) |
| WO-019 | Advanced Audio DSP & Recording Polish: `SidechainCompressorPlugin` Pin 3/4 ducking, multi-take loop comping (`recording.comp_takes`), polyphonic Constant-Q Audio-to-MIDI + `basic_pitch` fallback | Merged to `main` (`dev/v1-complete`, `e5000ab`, PR #12) |
| WO-020 | Cross-Platform CMake (MSVC guards, macOS/Linux/Android-Oboe), `tcs_core` / `tcs_core_isolation`, `PlatformConfig.h` & `cross-platform-build.yml` | Merged to `main` (`dev/v1-complete`, `dbe72a4`, PR #12) |
| WO-021 | Voice Acting Studio: vocal DSP, punch-and-roll, auditions and spec analysis | Merged to `main` (`6ed8045`, `v1.1.0`) |
| WO-022 | Script Teleprompter, ADR cue, Character FX and Voice Director | Merged to `main` (`6ed8045`, `v1.1.0`) |
| WO-022B | Hardware faceplates and workspace suite switcher | Merged to `main` (`6ed8045`, `v1.1.0`); local blueprint intentionally untracked |
| WO-023 | Procedural game SFX and seamless loop renderer | Merged to `main` (`b40f420`, `v1.2.0`) |
| WO-024 | Adaptive stems, VOX barks and Game Audio Asset Forge | Merged to `main` (`b40f420`, `v1.2.0`) |
| WO-024B | Deep MusicTheoryEngine and seeded song forms | Merged to `main` (`b40f420`, `v1.2.0`); blueprint `wo_024b.md` |
| WO-025 | RPG procedural soundboard and biome crossfader | Merged to `main` (`d467289`, `v1.3.0`) |
| WO-026 | Live pad dock, GM voice and encounter cues | Merged to `main` (`d467289`, `v1.3.0`) |
| WO-027 | Ghost Tutor chat, walkthroughs and confirm-before-act | Merged to `main` (`5445770`, included in `v1.4.0`) |
| WO-028 | GhostBrain Co-Producer, local voice prints and one-undo stems | Merged to `main` (`4e35e7d`, `v1.4.0`) |
| WO-029 | True-to-hardware rack faceplates | Merged to `main` (`bc582e0`, `v1.5.0`) |
| WO-030 | SFX Forge UI and monitor-only touch sounds | Merged to `main` (`ca0d9e1`, `v1.6.0`) |
| WO-031 | Curated in-app free plugin discovery | Merged to `main` (`bdd8b24`, `v1.7.0`) |
| WO-032 | Hybrid AI Brain, UVR5 reuse and song deconstruction | Merged to `main` (`97b9595`, `v1.8.0`) |
| WO-033 | Guitar tab solver, pedalboard and de-stubbing sweep | Merged to `main` (`7ac7dce`, `v1.9.0`) |
| WO-034 | Studio FX fingerprinting and riff remixer | Merged to `main` (`20dce8f`, `v2.0.0`) |
| WO-035 | Seamless Mix-CD Blender and VO Career Academy | Merged to `main` (`8b328d6`, `v2.1.0`) |
| WO-036 | Pro Arrangement and multi-format bounce | Merged to `main` (`a17e701`, `v2.2.0`) |
| WO-037 | MIDI Production Powerhouse and retrospective capture | Merged to `main` (`a17e701`, `v2.2.0`) |
| WO-038 | AutoPitch, spectral denoise and mastering | Merged to `main` (`a17e701`, `v2.2.0`) |
| WO-039 | Fullscreen, persisted layout, splitters, detachable panes, touch and scaling | Merged to `main` (`41694fe`, PR #19, `v2.3.0`) |

**Phase 6+ Master Expansion Map (WO-016 → WO-020): COMPLETE.** All five work orders are implemented,
verified and merged to `main` via PR #12 (the WO-012–WO-020 continuous-build batch).

## Repository reconciliation (WO-001–WO-039)

Rechecked against remote `origin/main` (`3ceeff4`) and all sixteen remote heads.
The runtime regression harness in `src/Main.cpp` retains WO-001–WO-039 checks;
Python worker tests cover the MCP bridge
and deterministic/offline workers. This is not a claim of interactive hardware,
external paid-provider, or Android application QA.

| Remote dev branch | Tip at audit | Behind / ahead of main | Reconciliation |
| --- | --- | --- | --- |
| `dev/v1.2-game-forge` | `a9fa18c` | 29 / 1 | Not an ancestor, but its sole unique commit adds WO-027–WO-031 blueprints whose five blob IDs are identical to main. No missing implementation to merge. |
| `dev/v1.3-rpg-soundboard` | `82e8185` | 26 / 0 | Fully merged |
| `dev/v1.4-ghost-tutor` | `619d582` | 23 / 0 | Fully merged |
| `dev/v1.4b-ghostbrain` | `d174a5e` | 20 / 0 | Fully merged |
| `dev/v1.5-faceplates` | `db02ef7` | 17 / 0 | Fully merged |
| `dev/v1.6-sfx-forge` | `ab95012` | 14 / 0 | Fully merged |
| `dev/v1.7-plugin-links` | `7b35b63` | 11 / 0 | Fully merged |
| `dev/v1.8-hybrid-uvr5` | `38764cd` | 9 / 0 | Fully merged |
| `dev/v2.3-fl-interface` | (branch deleted after merge) | — | Merged to main in PR #19 (`41694fe`, `v2.3.0`); remote branch deleted after merge |

- Local-only `dev/v1.1-vas`, `dev/v1.9-guitar-suite`, `dev/v2.0-fx-remixer`,
  `dev/v2.1-mixcd-vo-academy`, and `dev/v2.2-daw-pro-suite` are ancestors of main.
  They are retained; cleanup was not requested.
- WO-001–WO-020 have historical engineering records in this brief rather than
  separate tracked blueprint files. WO-016B is the recorded Hardware Rack Suite.
  Tracked standalone blueprints cover WO-021–WO-035, WO-024B (`wo_024b.md`) and WO-039.
  WO-036–WO-038 are implemented in `13e34b4` and indexed above, but have no
  standalone blueprint files; no original specifications were invented.
- `Muse.txt`, `docs/TO_HERMES.md`, and `docs/blueprints/wo_022b.md` remain
  untracked and excluded from implementation commits.
- All fourteen version tags `v1.0.0`–`v2.3.0` (including `v1.9.0`, `v2.0.0`,
  `v2.1.0`) exist remotely and point into main history. GitHub has eleven published
  Releases; **v1.9.0, v2.0.0 and v2.1.0 have tags but no Release entries**.
  Creating/backfilling releases or uploading assets is deliberately left for release approval.
- JUCE is pinned at `d60b7a7` (9.0.5), Tracktion Engine at `c629312`.
  CMake uses the top-level JUCE checkout; Tracktion's unused nested JUCE
  submodule is uninitialized, not a second required build dependency.
- Release metadata debt: `project(AIDAW VERSION 0.1.0)` still supplies the binary's
  JUCE application version, despite later Git tags. No version/tag is silently
  bumped in this feature PR; align binary version metadata in the next release cut.
- Optional cloud/TTS/voice/Demucs/basic-pitch providers have explicit unavailable
  or fallback paths. Offline tests do not certify those optional integrations.
- CI now waits for the GUI smoke executable via `scripts/test-windows-smoke.ps1`,
  verifies each actual process exit and final PASS, and runs five sequential
  smoke instances. Bare PowerShell GUI invocation was not a reliable exit-code gate.
- Phase 22 reconciliation fixes include isolated per-instance smoke settings,
  live scrollbar synchronization, anchored wheel/pinch zoom, preserving fader
  and rack drag editing, non-owning/re-entrancy-safe floating windows, scrollable
  dock overflow with hard pane minima, and layout-only Ghost-panel visibility.

### WO-039 verification

Feature/test source: `378af41`. The follow-up changes only the ASAN linker setting
and this verification record.

| Gate | Result |
| --- | --- |
| Release `tcs_core_isolation` + `AIDAW` | PASS; zero compiler warnings |
| Compile every `mcp/*.py` | PASS; all eight Python files |
| Python unittest | PASS; 114/114 |
| Waited Release `--smoke-test` | PASS; 5/5 consecutive instances, actual exit 0 and final PASS in every run, including WO-001–WO-039 regressions |
| Isolated RelWithDebInfo ASAN | PASS; 1/1, exit 0, Windows defaults with `halt_on_error=1`; zero compiler/linker warnings and no sanitizer errors; owned `out/asan` removed after success |
| Portable Windows ZIP | PASS; 12 expected files, all CRCs valid, x64 PE signatures checked, every packaged file hash matches its source |
| Windows/macOS/Linux GitHub CI | All three passed on `378af41`; PR #19 merged at `41694fe` (`v2.3.0`) |

Archive: `dist/ToxicCreationzStudio-win64.zip` (10,679,977 bytes).
SHA-256: `a7ec93d8b03d955b21d7a451e89b9f0437633d72ff786a0a94bd9e66da078ef7`.
Local evidence is retained under `%LOCALAPPDATA%/Temp/opencode/tcs-wo039/`:
`release-378af41-build.log`, `release-378af41-smoke/`, `python-tests-final.log`,
`asan-final-build.log`, `asan-final-smoke/`, and `package-validation.log`.
Interactive hardware/touch/multi-monitor QA and optional external providers are
not certified by these automated gates. PR #19 is merged (`41694fe`); tag `v2.3.0` is published as a GitHub Release.

#### Windows ASAN diagnostic limitation

The additional `alloc_dealloc_mismatch=1` experiment is **not a passing gate** on
the installed MSVC 14.44.35207 runtime: a standalone program (no JUCE/Tracktion)
using matching `new char[]` / `delete[]` also fails at destruction of a global
buffer, with allocation attributed to `asan_win_new_scalar_thunk` through
`asan_win_new_array_thunk`. The same probe exits 0 with Windows ASAN defaults.
JUCE String's source likewise pairs `new char[]` (`juce_String.cpp:82`) with
`delete[]` (`:163`); vendored source was not changed to work around the report.

The normal memory gate uses `ASAN_OPTIONS=halt_on_error=1`, leaving the optional
allocation-family check at its documented Windows default (off). Standard
AddressSanitizer bounds/use-after-free checks remain enabled; this does **not**
claim that the supplementary allocation-family check passed. See
[Microsoft's documentation](https://learn.microsoft.com/en-us/cpp/sanitizers/error-alloc-dealloc-mismatch?view=msvc-170).
ASAN builds also disable incremental linking to avoid the unrelated LNK4300 warning.

### WO-041 verification

Feature source: `dev/v2.5-lan-companion` (PR pending). Local gates:

| Gate | Result |
| --- | --- |
| Release `tcs_core_isolation` + `AIDAW` | PASS; zero compiler warnings |
| Python compile + unittest | PASS; 341 tests OK (5 skipped), including `test_lan_companion.py` (9 security/forwarding tests) |
| Waited Release `--smoke-test` | PASS; 5/5 consecutive runs including WO-041 |
| Isolated RelWithDebInfo ASAN | PASS; 1/1, exit 0, Windows defaults with `halt_on_error=1`, no sanitizer errors or compiler/linker warnings; owned `out/asan` removed |
| Portable ZIP | PASS; 15 files incl. `mcp/lan_companion_server.py` + `mcp/companion_ui.html`, forward-slash names, CRC, x64 PE and source hashes; pre-tag SHA-256 `705343b0ed92602995e21863fdd666a011e12a907c979469e7780e13421c9bff` (rebuilt after `v2.5.0`) |

The companion is opt-in and forwards only the 13 allow-listed methods; the
broader LAN security gate's SSRF-guard and general path-jail items are outside
that surface and are not claimed complete by WO-041. CI results on the PR head
must be checked separately, and per-run JSON QA records are still absent.

### WO-042 verification

Feature source: `dev/v2.6-android-oboe-shell` (PR pending). Local gates:

| Gate | Result |
| --- | --- |
| Desktop Release `tcs_core_isolation` + `AIDAW` | PASS; zero compiler warnings |
| Python unittest | PASS; 341 tests OK (5 skipped) |
| Desktop Release `--smoke-test` | PASS; 5/5 consecutive runs |
| Isolated Windows ASAN smoke | PASS; 1/1, exit 0, no sanitizer errors or compiler/linker warnings; owned `out/asan` removed |
| Android `:app:assembleDebug` | PASS; `app-debug.apk` produced with the NDK 27.2 toolchain |
| 16 KB ELF alignment | PASS; 3 `LOAD` segments, all `0x4000`, verified with the NDK `llvm-readelf -l` |
| Portable ZIP | PASS; 15 files, forward-slash names, CRC, x64 PE and source hashes; pre-tag SHA-256 `03b0b5248a037043f146cdf3f7d15cfae239cd437d6b540aedafc0ee2983d03a` (rebuilt after `v2.6.0`) |

No Android device was attached (`adb devices` was empty), so the optional
on-device launch smoke was not run. The Android UI is Kotlin/Compose over the
Oboe engine; `Tr808SequencerState` compiles without JUCE under
`TCS_MOBILE_CORE_ONLY`. CI results on the PR head must be checked separately.

### WO-043 verification

Feature source: `dev/v2.7-v23-polish` (PR pending). Local gates:

| Gate | Result |
| --- | --- |
| Release `tcs_core_isolation` + `AIDAW` | PASS; zero compiler warnings |
| Python unittest | PASS; 341 tests OK (5 skipped) |
| Release `--smoke-test` | PASS; 5/5 consecutive runs, including the WO-043 block |
| Isolated RelWithDebInfo ASAN smoke | PASS; 1/1, exit 0, no sanitizer errors or compiler/linker warnings; owned `out/asan` removed |
| Portable ZIP | PASS; 15 files, forward-slash names, CRC, x64 PE and source hashes; pre-tag SHA-256 `f91e5dd087e253e68f94db7449aad5c1c68c4aa21a5b828f7e7ae418d6e533b3` (rebuilt after `v2.7.0`) |

WO-043 adds the pure `clampWindowBoundsToDisplays()` restore clamp, the Reset
Layout command, detached-window shortcut forwarding, and NaN/wrong-type guards
in the sequencer config loader. The headless regression block exercises
off-screen and oversized restore, corrupt layout/sequencer configs, a
detach-reload-redock stress cycle and shortcut forwarding. Device/touch and
multi-monitor physical QA remain manual gates.

### WP-01 verification (command palette / reduced information architecture)

Campaign plan archived at `docs/blueprints/WO-MASTER-2026-12-13-R2.md`.
Feature source: `wo/god-master/wp01-command-palette` (PR pending). Local gates:

| Gate | Result |
| --- | --- |
| Release `tcs_core_isolation` + `AIDAW` | PASS; zero compiler warnings |
| Python unittest | PASS; 341 tests OK (5 skipped) |
| Catch2 `tcs_tests` | PASS; 43 cases (2 expected-failure canaries), including 7 `[command-palette]` cases |
| Release `--smoke-test` | PASS; 5/5 consecutive runs including the WP-01 block |
| Isolated RelWithDebInfo ASAN smoke | PASS; 1/1, exit 0, no sanitizer errors or compiler/linker warnings; owned `out/asan` removed |
| Portable ZIP | PASS; 15 files, forward-slash names, CRC, x64 PE and source hashes; pre-merge SHA-256 `02da3bcffc2dcc0a9477aeb7a68e48edd2ca3e6009b85f100fa8e6380f158bf8` (rebuilt after merge) |

The header now keeps exactly eight persistent buttons (RTZ, Play, Stop, Record,
Loop, File, Command, Workspace). Every other former header action remains as a
hidden button with its original handler and is registered as one of 39 palette
commands, so existing behaviour and smoke seams are unchanged. `Ctrl+K` opens
the palette; `Esc` closes it; `File` and `Workspace` are popup menus; legacy
`layout.xml` files still load.

### WP-05 verification (documentation reconciliation)

Docs-only track (`wo/god-master/wp05-docs-reconciliation`); no build required.

- `AGENTS.md` now matches the root `LICENSE`: TCS code is Personal Use; the
  upstream JUCE/Tracktion elections are open and no commercial licence is recorded.
- `docs/ANDROID_OBOE_PORT.md` opens with the authoritative Android surface:
  the Oboe/Compose APK shell shipped in `v2.6.0`, the storage root is injectable
  but not wired from Android, and SAF open/save is not implemented yet.
- `docs/REPO_STATE.md` carries a 13 Dec delta with the current HEAD and the
  corrected decision status (licence split; obsolete WO-040+ pick).
- `docs/handbooks/README.md` carries one consolidated errata table naming every
  known-incorrect handbook statement and its verified correction.
- CI (Windows/macOS/Linux) validates the branch like any other PR.

### WP-06 / WP-07 verification (license surface & decision closure)

Docs-only track (`wo/god-master/wp06-07-license-decisions`); no build required.

- `docs/LICENSE-STATUS.md`: TCS = Personal Use; JUCE = AGPL-3.0-only or commercial;
  Tracktion = GPL-3.0-or-later or commercial; no commercial licence recorded; the
  AGPL §13 loopback/LAN question is recorded as open, not settled.
- `docs/decisions/README.md`: one register row for every flagged item with a
  DECIDED / OPEN / PROVISIONAL / OBSOLETE status and the pinned default. The
  obsolete WO-040+ pick is closed; nothing is silently settled.
- `docs/LICENSE-ELECTION.md` now points at the consolidated statement.
- Enforcement unchanged: DAW IPC token + scope, bridge token handling, and the
  opt-in consent gate.

### WP-08 verification (E2E and test expansion)

Track `wo/god-master/wp08-test-expansion` (docs-only; the code half landed earlier).

- Command Palette registration + an end-to-end execute path: in the headless
  smoke block from WP-01 (`WP-01 command palette registration, filtering,
  execution & legacy layout PASS`).
- Legacy `layout.xml` migration without a crash: same WP-01 smoke block.
- Catch2 suite green: 43 cases, 41 passed, 2 expected-failure canaries.
- Python MCP suite green: 341 tests, 5 skipped.
- Android manual gate: `docs/qa/ANDROID_DEVICE_CHECKLIST.md` plus the D15 record
  `docs/qa/runs/2026-12-12_b08a1dc4d70a82435d92baabe4d313e08b1f51e1.json`
  (Moto G 2025 + Blu B160V; install/launch/stream/UI verified, audible and LAN
  WebView checks remain manual).
- `tools/leak_scan.py` still gates secrets on staged content (it blocks this
  repo's own commits on hits).

### WP-04 verification (generation -> arrangement closed loop)

Track `wo/god-master/wp04-generation-loop`. Local gates:

| Gate | Result |
| --- | --- |
| Release `tcs_core_isolation` + `AIDAW` | PASS; zero compiler warnings |
| Python unittest | PASS; 343 tests OK (3 skipped) |
| Release `--smoke-test` | PASS; 5/5 consecutive runs including the WP-04 block |
| Isolated RelWithDebInfo ASAN smoke | PASS; 1/1, exit 0, no sanitizer errors or compiler/linker warnings; owned `out/asan` removed |
| Portable ZIP | PASS; 15 files, forward-slash names, CRC, x64 PE and source hashes; pre-merge SHA-256 `9d9d5aba2121e4363459cbd5962ecd7cf7ac7b55ff721766df42dcac13e23fa7` (rebuilt after merge) |

The new MCP tool `import_generated_to_arrangement` imports the newest (or named)
file from `GeneratedStems` through the existing undoable DAW RPCs
(`track.create` + `audio.import_file` / `midi.import_clip`). The desktop palette
command "Import Latest Generated to Arrangement" uses the same path. Stems, AI
audio, song arrangements and SfxForge already had import paths; this closes the
gap for Magenta and seamless-loop output without moving files out of scratch.

---

\### Multi-Agent Execution Contract (`Toxic Creationz Studio`)



With \*\*Gemini\*\* as Chief R\&D / Architect, \*\*LongCat 2.5 (Hermes)\*\* as Chief Local Executor on the Windows workstation, \*\*Muse Mobile\*\* as GitHub PR Doctor, \*\*ChatGPT\*\* as Supporting Auditor, and \*\*you\*\* as Project Director, every implementation cycle will follow a strict \*\*Work Order (`WO-XXX`)\*\* pipeline:



```text

\[Gemini: WO-XXX Spec + Verified Code]

&#x20;      │

&#x20;      ▼

\[LongCat 2.5: Branch feat/wo-xxx -> Edit -> MSVC Build -> --smoke-test -> gh pr create]

&#x20;      │

&#x20;      ▼

\[Muse Mobile: Diff \& Lifecycle Audit -> Complete Implementation PR Summary]

&#x20;      │

&#x20;      ▼

\[ChatGPT: Architectural Audit] ──▶ \[Glenn: Final Merge Approval]



```



\*\*Hard Engineering Rules for All Work Orders:\*\*



1\. \*\*Single Local Writer:\*\* Only LongCat 2.5 modifies `C:\\Toxic Creationz Studio` and pushes branches. Mobile agents operate strictly via GitHub PRs and Work Order artifacts.

2\. \*\*Reconciled Tracktion `develop` (`c629312`) / JUCE `9.0.5` API Rules:\*\*

\* `TimePosition`, `TimeDuration`, `TimeRange`, `BeatPosition`, and `BeatDuration` live in `tracktion::` (via `tracktion::inline core`), \*\*never\*\* `tracktion::engine` (`te::`).

\* `AudioTrack::insertNewClip(...)` returns a raw `te::Clip\*` (never call `.get()`).

\* JUCE 9 disables synchronous modal loops by default; all file dialogs must use `juce::FileChooser::launchAsync(...)`.





3\. \*\*License Boundary (position, not a compliance claim — see `docs/LICENSE-ELECTION.md`):\*\* Keep third-party AI workers, Python MCP servers, and any proprietary SDKs strictly out-of-process over localhost TCP (`127.0.0.1:9450`). That boundary keeps the Python workers out of the linked C++ work; it does NOT satisfy AGPL/GPL conditions for the exe, whose copyleft exposure is the statically-linked JUCE 9.0.5 (AGPL-3.0-only OR commercial, pin `d60b7a7`) + Tracktion Engine (GPL-3.0-or-later OR commercial, pin `c629312`) + SoundTouch (LGPL-2.1-or-later). The per-component election is undecided pending D7 (Glenn's call); no commercial licence is recorded in the repo — do NOT assume one is held or not held. No "compliant" assertion may rest on this boundary alone.



\---



\### Work Order `WO-001`: Phase 1 Hardening, Session Persistence \& Automated Verification



\*\*Target Branch:\*\* `feat/wo-001-phase1-hardening` (from `main` @ `bb79d32`)



\*\*Resolves Audit Findings:\*\*



1\. \*\*Dangling `this` \& Data Race in VST3 Scanner:\*\* Replaces detached `juce::Thread::launch` + raw `this` capture with an owned, interruptible `juce::Thread` (`Vst3ScanThread`), thread-local `juce::KnownPluginList` scanning, `juce::Component::SafePointer<MainComponent>` UI callbacks, and XML plugin cache persistence (`known\_vst3\_plugins.xml`).

2\. \*\*Session Persistence (`.tracktionedit`):\*\* Replaces destructive temp-file deletion on startup with real `New`, `Open...`, `Save`, and `Save As...` workflows backed by `te::EditFileOperations` and a persistent default project directory (`Documents/Toxic Creationz Studio/Projects/`).

3\. \*\*Headless Smoke Test \& GitHub Actions CI:\*\* Adds `--smoke-test` CLI mode to `AI DAW.exe` (exercises `te::Engine`, `te::Edit`, `4OSC`, `MidiClip` serialization/deserialization, and exit codes without requiring an interactive display or audio hardware) plus `.github/workflows/windows-build.yml`.

4\. \*\*Briefing Reconciliation:\*\* Updates `docs/BRIEFING.md` so Part 2's upcoming `DawIpcServer.h` snippet uses `tracktion::` time/beat types and raw `Clip\*` pointers before Phase 4 begins.



\---



\### Complete Implementation Files for LongCat 2.5



\#### 1. `src/MainComponent.h`



```cpp

\#pragma once



\#include <juce\_gui\_basics/juce\_gui\_basics.h>

\#include <juce\_audio\_processors/juce\_audio\_processors.h>

\#include <tracktion\_engine/tracktion\_engine.h>



namespace te = tracktion::engine;



class MainComponent : public juce::Component,

&#x20;                     private juce::Timer

{

public:

&#x20;   MainComponent();

&#x20;   \~MainComponent() override;



&#x20;   void paint (juce::Graphics\& g) override;

&#x20;   void resized() override;



private:

&#x20;   class Vst3ScanThread;



&#x20;   void timerCallback() override;



&#x20;   juce::File getStudioRootDir() const;

&#x20;   juce::File getDefaultProjectFile() const;

&#x20;   juce::File getPluginCacheFile() const;



&#x20;   void loadCachedPlugins();

&#x20;   void saveCachedPlugins();

&#x20;   void startVst3Scan();

&#x20;   void stopVst3Scan();



&#x20;   void createNewSession (const juce::File\& targetFile, bool seedDefaultContent);

&#x20;   void openSessionDialog();

&#x20;   void saveSession();

&#x20;   void saveSessionAsDialog();

&#x20;   void updateWindowTitle();



&#x20;   te::Engine engine { "AI DAW" };

&#x20;   std::unique\_ptr<te::Edit> edit;

&#x20;   juce::File currentEditFile;



&#x20;   std::unique\_ptr<Vst3ScanThread> scanThread;

&#x20;   std::unique\_ptr<juce::FileChooser> activeFileChooser;



&#x20;   juce::TextButton newButton         { "New" };

&#x20;   juce::TextButton openButton        { "Open..." };

&#x20;   juce::TextButton saveButton        { "Save" };

&#x20;   juce::TextButton saveAsButton      { "Save As..." };

&#x20;   juce::TextButton playButton        { "Play" };

&#x20;   juce::TextButton stopButton        { "Stop" };

&#x20;   juce::TextButton scanPluginsButton { "Scan VST3" };

&#x20;   juce::Label statusLabel            { {}, "Ready" };



&#x20;   JUCE\_DECLARE\_NON\_COPYABLE\_WITH\_LEAK\_DETECTOR (MainComponent)

};



```



\#### 2. `src/MainComponent.cpp`



```cpp

\#include "MainComponent.h"



// ============================================================================

// Owned, Interruptible Background VST3 Scanner (Zero Dangling `this`)

// ============================================================================

class MainComponent::Vst3ScanThread : public juce::Thread

{

public:

&#x20;   explicit Vst3ScanThread (MainComponent\& ownerComponent)

&#x20;       : juce::Thread ("Vst3ScanThread"),

&#x20;         safeOwner (\&ownerComponent)

&#x20;   {

&#x20;   }



&#x20;   void run() override

&#x20;   {

&#x20;       juce::VST3PluginFormat vst3Format;

&#x20;       const juce::FileSearchPath searchPaths = vst3Format.getDefaultLocationsToSearch();

&#x20;       juce::KnownPluginList threadLocalList;



&#x20;       juce::PluginDirectoryScanner scanner (

&#x20;           threadLocalList,

&#x20;           vst3Format,

&#x20;           searchPaths,

&#x20;           true,

&#x20;           juce::File());



&#x20;       juce::String currentPlugin;

&#x20;       while (! threadShouldExit() \&\& scanner.scanNextFile (true, currentPlugin))

&#x20;       {

&#x20;           auto safeTarget = safeOwner;

&#x20;           const juce::String pluginNameCopy = currentPlugin;



&#x20;           juce::MessageManager::callAsync (\[safeTarget, pluginNameCopy]

&#x20;           {

&#x20;               if (safeTarget != nullptr)

&#x20;                   safeTarget->statusLabel.setText ("Scanning: " + pluginNameCopy,

&#x20;                                                    juce::dontSendNotification);

&#x20;           });

&#x20;       }



&#x20;       if (threadShouldExit())

&#x20;           return;



&#x20;       auto xmlSnapshot = threadLocalList.createXml();

&#x20;       auto safeTarget = safeOwner;



&#x20;       juce::MessageManager::callAsync (\[safeTarget, xml = std::move (xmlSnapshot)]() mutable

&#x20;       {

&#x20;           if (safeTarget == nullptr)

&#x20;               return;



&#x20;           auto\& knownList = safeTarget->engine.getPluginManager().knownPluginList;

&#x20;           knownList.clear();

&#x20;           if (xml != nullptr)

&#x20;               knownList.recreateFromXml (\*xml);



&#x20;           safeTarget->saveCachedPlugins();

&#x20;           safeTarget->scanPluginsButton.setEnabled (true);

&#x20;           safeTarget->statusLabel.setText (

&#x20;               "VST3 Scan Complete. Found " + juce::String (knownList.getNumTypes()) + " plugins.",

&#x20;               juce::dontSendNotification);

&#x20;       });

&#x20;   }



private:

&#x20;   juce::Component::SafePointer<MainComponent> safeOwner;

};



// ============================================================================

// MainComponent Implementation

// ============================================================================

MainComponent::MainComponent()

{

&#x20;   loadCachedPlugins();



&#x20;   const auto defaultFile = getDefaultProjectFile();

&#x20;   if (defaultFile.existsAsFile())

&#x20;   {

&#x20;       edit = te::loadEditFromFile (engine, defaultFile);

&#x20;       if (edit != nullptr)

&#x20;       {

&#x20;           currentEditFile = defaultFile;

&#x20;           statusLabel.setText ("Loaded: " + currentEditFile.getFileName(), juce::dontSendNotification);

&#x20;       }

&#x20;   }



&#x20;   if (edit == nullptr)

&#x20;   {

&#x20;       createNewSession (defaultFile, true);

&#x20;       saveSession();

&#x20;   }



&#x20;   addAndMakeVisible (newButton);

&#x20;   addAndMakeVisible (openButton);

&#x20;   addAndMakeVisible (saveButton);

&#x20;   addAndMakeVisible (saveAsButton);

&#x20;   addAndMakeVisible (playButton);

&#x20;   addAndMakeVisible (stopButton);

&#x20;   addAndMakeVisible (scanPluginsButton);

&#x20;   addAndMakeVisible (statusLabel);



&#x20;   newButton.onClick = \[this]

&#x20;   {

&#x20;       createNewSession (getDefaultProjectFile(), true);

&#x20;       saveSession();

&#x20;       statusLabel.setText ("Created new session: " + currentEditFile.getFileName(),

&#x20;                            juce::dontSendNotification);

&#x20;   };



&#x20;   openButton.onClick   = \[this] { openSessionDialog(); };

&#x20;   saveButton.onClick   = \[this] { saveSession(); };

&#x20;   saveAsButton.onClick = \[this] { saveSessionAsDialog(); };



&#x20;   playButton.onClick = \[this]

&#x20;   {

&#x20;       if (edit != nullptr)

&#x20;           edit->getTransport().play (false);

&#x20;   };



&#x20;   stopButton.onClick = \[this]

&#x20;   {

&#x20;       if (edit != nullptr)

&#x20;           edit->getTransport().stop (false, false);

&#x20;   };



&#x20;   scanPluginsButton.onClick = \[this] { startVst3Scan(); };



&#x20;   setSize (1040, 620);

&#x20;   startTimerHz (30);

&#x20;   updateWindowTitle();

}



MainComponent::\~MainComponent()

{

&#x20;   stopTimer();

&#x20;   stopVst3Scan();

&#x20;   activeFileChooser.reset();



&#x20;   if (edit != nullptr)

&#x20;   {

&#x20;       edit->getTransport().stop (false, false);

&#x20;       edit.reset();

&#x20;   }

}



juce::File MainComponent::getStudioRootDir() const

{

&#x20;   auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)

&#x20;                  .getChildFile ("Toxic Creationz Studio");

&#x20;   dir.createDirectory();

&#x20;   return dir;

}



juce::File MainComponent::getDefaultProjectFile() const

{

&#x20;   auto projectsDir = getStudioRootDir().getChildFile ("Projects");

&#x20;   projectsDir.createDirectory();

&#x20;   return projectsDir.getChildFile ("autosave\_session.tracktionedit");

}



juce::File MainComponent::getPluginCacheFile() const

{

&#x20;   return getStudioRootDir().getChildFile ("known\_vst3\_plugins.xml");

}



void MainComponent::loadCachedPlugins()

{

&#x20;   const auto cacheFile = getPluginCacheFile();

&#x20;   if (! cacheFile.existsAsFile())

&#x20;       return;



&#x20;   if (auto xml = juce::XmlDocument::parse (cacheFile))

&#x20;   {

&#x20;       auto\& knownList = engine.getPluginManager().knownPluginList;

&#x20;       knownList.clear();

&#x20;       knownList.recreateFromXml (\*xml);

&#x20;       statusLabel.setText ("Loaded " + juce::String (knownList.getNumTypes()) + " cached VST3 plugins.",

&#x20;                            juce::dontSendNotification);

&#x20;   }

}



void MainComponent::saveCachedPlugins()

{

&#x20;   if (auto xml = engine.getPluginManager().knownPluginList.createXml())

&#x20;       xml->writeTo (getPluginCacheFile());

}



void MainComponent::startVst3Scan()

{

&#x20;   stopVst3Scan();

&#x20;   scanPluginsButton.setEnabled (false);

&#x20;   statusLabel.setText ("Scanning VST3 directories...", juce::dontSendNotification);



&#x20;   scanThread = std::make\_unique<Vst3ScanThread> (\*this);

&#x20;   scanThread->startThread();

}



void MainComponent::stopVst3Scan()

{

&#x20;   if (scanThread != nullptr)

&#x20;   {

&#x20;       scanThread->signalThreadShouldExit();

&#x20;       scanThread->stopThread (3000);

&#x20;       scanThread.reset();

&#x20;   }

}



void MainComponent::createNewSession (const juce::File\& targetFile, bool seedDefaultContent)

{

&#x20;   if (edit != nullptr)

&#x20;   {

&#x20;       edit->getTransport().stop (false, false);

&#x20;       edit.reset();

&#x20;   }



&#x20;   targetFile.getParentDirectory().createDirectory();

&#x20;   if (targetFile.existsAsFile())

&#x20;       targetFile.deleteFile();



&#x20;   currentEditFile = targetFile;

&#x20;   edit = te::createEmptyEdit (engine, currentEditFile);

&#x20;   edit->ensureNumberOfAudioTracks (4);

&#x20;   edit->tempoSequence.getTempo (0)->setBpm (124.0);



&#x20;   if (seedDefaultContent)

&#x20;   {

&#x20;       auto tracks = te::getAudioTracks (\*edit);

&#x20;       if (! tracks.isEmpty())

&#x20;       {

&#x20;           auto\* track1 = tracks\[0];

&#x20;           track1->setName ("Lead Synth");



&#x20;           if (auto synth = edit->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))

&#x20;               track1->pluginList.insertPlugin (synth, 0, nullptr);



&#x20;           const tracktion::TimeRange barOne {

&#x20;               tracktion::TimePosition::fromSeconds (0.0),

&#x20;               edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (4.0))

&#x20;           };



&#x20;           if (auto\* clip = dynamic\_cast<te::MidiClip\*> (

&#x20;                   track1->insertNewClip (te::TrackItem::Type::midi, "Intro Riff", barOne, nullptr)))

&#x20;           {

&#x20;               auto\& seq = clip->getSequence();

&#x20;               auto\& um = edit->getUndoManager();

&#x20;               seq.addNote (60, tracktion::BeatPosition::fromBeats (0.0), tracktion::BeatDuration::fromBeats (1.0), 110, 0, \&um);

&#x20;               seq.addNote (63, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (1.0), 105, 0, \&um);

&#x20;               seq.addNote (67, tracktion::BeatPosition::fromBeats (2.0), tracktion::BeatDuration::fromBeats (1.0), 115, 0, \&um);

&#x20;               seq.addNote (70, tracktion::BeatPosition::fromBeats (3.0), tracktion::BeatDuration::fromBeats (1.0), 120, 0, \&um);

&#x20;           }

&#x20;       }

&#x20;   }



&#x20;   updateWindowTitle();

}



void MainComponent::saveSession()

{

&#x20;   if (edit == nullptr)

&#x20;       return;



&#x20;   if (currentEditFile == juce::File())

&#x20;       currentEditFile = getDefaultProjectFile();



&#x20;   edit->editFile = currentEditFile;

&#x20;   te::EditFileOperations fileOps (\*edit);

&#x20;   if (fileOps.save (true, true, false))

&#x20;   {

&#x20;       statusLabel.setText ("Saved: " + currentEditFile.getFileName(), juce::dontSendNotification);

&#x20;       updateWindowTitle();

&#x20;   }

&#x20;   else

&#x20;   {

&#x20;       statusLabel.setText ("Save failed: " + currentEditFile.getFullPathName(), juce::dontSendNotification);

&#x20;   }

}



void MainComponent::openSessionDialog()

{

&#x20;   auto projectsDir = getStudioRootDir().getChildFile ("Projects");

&#x20;   activeFileChooser = std::make\_unique<juce::FileChooser> (

&#x20;       "Open Tracktion Edit",

&#x20;       projectsDir,

&#x20;       "\*.tracktionedit");



&#x20;   juce::Component::SafePointer<MainComponent> safeThis (this);

&#x20;   activeFileChooser->launchAsync (

&#x20;       juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,

&#x20;       \[safeThis] (const juce::FileChooser\& chooser)

&#x20;       {

&#x20;           if (safeThis == nullptr)

&#x20;               return;



&#x20;           const auto chosen = chooser.getResult();

&#x20;           if (! chosen.existsAsFile())

&#x20;               return;



&#x20;           if (safeThis->edit != nullptr)

&#x20;           {

&#x20;               safeThis->edit->getTransport().stop (false, false);

&#x20;               safeThis->edit.reset();

&#x20;           }



&#x20;           safeThis->edit = te::loadEditFromFile (safeThis->engine, chosen);

&#x20;           if (safeThis->edit != nullptr)

&#x20;           {

&#x20;               safeThis->currentEditFile = chosen;

&#x20;               safeThis->statusLabel.setText ("Opened: " + chosen.getFileName(), juce::dontSendNotification);

&#x20;               safeThis->updateWindowTitle();

&#x20;           }

&#x20;           else

&#x20;           {

&#x20;               safeThis->statusLabel.setText ("Failed to open: " + chosen.getFileName(), juce::dontSendNotification);

&#x20;           }

&#x20;       });

}



void MainComponent::saveSessionAsDialog()

{

&#x20;   if (edit == nullptr)

&#x20;       return;



&#x20;   auto projectsDir = getStudioRootDir().getChildFile ("Projects");

&#x20;   activeFileChooser = std::make\_unique<juce::FileChooser> (

&#x20;       "Save Tracktion Edit As",

&#x20;       projectsDir.getChildFile ("untitled.tracktionedit"),

&#x20;       "\*.tracktionedit");



&#x20;   juce::Component::SafePointer<MainComponent> safeThis (this);

&#x20;   activeFileChooser->launchAsync (

&#x20;       juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles

&#x20;           | juce::FileBrowserComponent::warnAboutOverwriting,

&#x20;       \[safeThis] (const juce::FileChooser\& chooser)

&#x20;       {

&#x20;           if (safeThis == nullptr || safeThis->edit == nullptr)

&#x20;               return;



&#x20;           auto target = chooser.getResult();

&#x20;           if (target == juce::File())

&#x20;               return;



&#x20;           if (! target.hasFileExtension (".tracktionedit"))

&#x20;               target = target.withFileExtension (".tracktionedit");



&#x20;           safeThis->currentEditFile = target;

&#x20;           safeThis->saveSession();

&#x20;       });

}



void MainComponent::updateWindowTitle()

{

&#x20;   if (auto\* topWindow = findParentComponentOfClass<juce::DocumentWindow>())

&#x20;   {

&#x20;       const auto suffix = currentEditFile.exists() ? (" — " + currentEditFile.getFileName()) : juce::String();

&#x20;       topWindow->setName (JUCE\_APPLICATION\_NAME\_STRING + suffix);

&#x20;   }

}



void MainComponent::timerCallback()

{

&#x20;   if (edit != nullptr \&\& edit->getTransport().isPlaying())

&#x20;   {

&#x20;       const double posSec = edit->getTransport().getPosition().inSeconds();

&#x20;       statusLabel.setText ("Playing: " + juce::String (posSec, 2) + "s", juce::dontSendNotification);

&#x20;   }

}



void MainComponent::paint (juce::Graphics\& g)

{

&#x20;   g.fillAll (juce::Colour (0xff181a1f));

}



void MainComponent::resized()

{

&#x20;   auto area = getLocalBounds().reduced (12);

&#x20;   auto topBar = area.removeFromTop (36);



&#x20;   auto addToolbarBtn = \[\&topBar] (juce::TextButton\& btn, int width)

&#x20;   {

&#x20;       btn.setBounds (topBar.removeFromLeft (width));

&#x20;       topBar.removeFromLeft (6);

&#x20;   };



&#x20;   addToolbarBtn (newButton, 64);

&#x20;   addToolbarBtn (openButton, 74);

&#x20;   addToolbarBtn (saveButton, 64);

&#x20;   addToolbarBtn (saveAsButton, 82);

&#x20;   topBar.removeFromLeft (8);

&#x20;   addToolbarBtn (playButton, 68);

&#x20;   addToolbarBtn (stopButton, 68);

&#x20;   topBar.removeFromLeft (8);

&#x20;   addToolbarBtn (scanPluginsButton, 100);

&#x20;   topBar.removeFromLeft (10);



&#x20;   statusLabel.setBounds (topBar);

}



```



\#### 3. `src/Main.cpp` (With Headless `--smoke-test` Harness)



```cpp

\#include "MainComponent.h"

\#include <iostream>



namespace

{

int runHeadlessSmokeTest()

{

&#x20;   std::cout << "\[SMOKE\_TEST] Initializing Tracktion Engine..." << std::endl;

&#x20;   te::Engine engine { "AI DAW SmokeTest" };



&#x20;   const auto tempFile = juce::File::getSpecialLocation (juce::File::tempDirectory)

&#x20;                             .getChildFile ("aidaw\_ci\_smoke.tracktionedit");

&#x20;   tempFile.deleteFile();



&#x20;   {

&#x20;       auto edit = te::createEmptyEdit (engine, tempFile);

&#x20;       if (edit == nullptr)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: createEmptyEdit returned nullptr" << std::endl;

&#x20;           return 1;

&#x20;       }



&#x20;       edit->ensureNumberOfAudioTracks (4);

&#x20;       edit->tempoSequence.getTempo (0)->setBpm (128.0);



&#x20;       auto tracks = te::getAudioTracks (\*edit);

&#x20;       if (tracks.size() != 4)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: expected 4 tracks, got " << tracks.size() << std::endl;

&#x20;           return 1;

&#x20;       }



&#x20;       auto\* track1 = tracks\[0];

&#x20;       track1->setName ("Smoke Lead");



&#x20;       auto synth = edit->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {});

&#x20;       if (synth == nullptr)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: failed to instantiate FourOscPlugin" << std::endl;

&#x20;           return 1;

&#x20;       }

&#x20;       track1->pluginList.insertPlugin (synth, 0, nullptr);



&#x20;       const tracktion::TimeRange barOne {

&#x20;           tracktion::TimePosition::fromSeconds (0.0),

&#x20;           edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (4.0))

&#x20;       };



&#x20;       auto\* clip = dynamic\_cast<te::MidiClip\*> (

&#x20;           track1->insertNewClip (te::TrackItem::Type::midi, "Smoke Riff", barOne, nullptr));

&#x20;       if (clip == nullptr)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: insertNewClip did not return MidiClip\*" << std::endl;

&#x20;           return 1;

&#x20;       }



&#x20;       auto\& seq = clip->getSequence();

&#x20;       auto\& um = edit->getUndoManager();

&#x20;       seq.addNote (60, tracktion::BeatPosition::fromBeats (0.0), tracktion::BeatDuration::fromBeats (1.0), 100, 0, \&um);

&#x20;       seq.addNote (64, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (1.0), 105, 0, \&um);

&#x20;       seq.addNote (67, tracktion::BeatPosition::fromBeats (2.0), tracktion::BeatDuration::fromBeats (1.0), 110, 0, \&um);

&#x20;       seq.addNote (72, tracktion::BeatPosition::fromBeats (3.0), tracktion::BeatDuration::fromBeats (1.0), 115, 0, \&um);



&#x20;       edit->editFile = tempFile;

&#x20;       te::EditFileOperations fileOps (\*edit);

&#x20;       if (! fileOps.save (false, true, false))

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: EditFileOperations::save failed" << std::endl;

&#x20;           return 1;

&#x20;       }

&#x20;   }



&#x20;   // Reload from disk and verify round-trip persistence

&#x20;   {

&#x20;       auto reloaded = te::loadEditFromFile (engine, tempFile);

&#x20;       if (reloaded == nullptr)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: loadEditFromFile returned nullptr" << std::endl;

&#x20;           tempFile.deleteFile();

&#x20;           return 1;

&#x20;       }



&#x20;       auto tracks = te::getAudioTracks (\*reloaded);

&#x20;       if (tracks.size() != 4)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: reloaded track count mismatch" << std::endl;

&#x20;           tempFile.deleteFile();

&#x20;           return 1;

&#x20;       }



&#x20;       int totalNotes = 0;

&#x20;       for (auto\* c : tracks\[0]->getClips())

&#x20;           if (auto\* mc = dynamic\_cast<te::MidiClip\*> (c))

&#x20;               totalNotes += mc->getSequence().getNumNotes();



&#x20;       if (totalNotes != 4)

&#x20;       {

&#x20;           std::cerr << "\[SMOKE\_TEST] FAIL: expected 4 reloaded MIDI notes, got " << totalNotes << std::endl;

&#x20;           tempFile.deleteFile();

&#x20;           return 1;

&#x20;       }

&#x20;   }



&#x20;   tempFile.deleteFile();

&#x20;   std::cout << "\[SMOKE\_TEST] PASS: Engine, 4OSC, MIDI sequence, and .tracktionedit round-trip verified." << std::endl;

&#x20;   return 0;

}

} // namespace



class AIDAWApplication : public juce::JUCEApplication

{

public:

&#x20;   const juce::String getApplicationName() override    { return JUCE\_APPLICATION\_NAME\_STRING; }

&#x20;   const juce::String getApplicationVersion() override { return JUCE\_APPLICATION\_VERSION\_STRING; }

&#x20;   bool moreThanOneInstanceAllowed() override          { return false; }



&#x20;   void initialise (const juce::String\& commandLine) override

&#x20;   {

&#x20;       if (commandLine.contains ("--smoke-test"))

&#x20;       {

&#x20;           setApplicationReturnValue (runHeadlessSmokeTest());

&#x20;           quit();

&#x20;           return;

&#x20;       }



&#x20;       mainWindow = std::make\_unique<MainWindow> (getApplicationName());

&#x20;   }



&#x20;   void shutdown() override

&#x20;   {

&#x20;       mainWindow.reset();

&#x20;   }



&#x20;   void systemRequestedQuit() override

&#x20;   {

&#x20;       quit();

&#x20;   }



&#x20;   class MainWindow : public juce::DocumentWindow

&#x20;   {

&#x20;   public:

&#x20;       explicit MainWindow (juce::String name)

&#x20;           : DocumentWindow (name, juce::Colour (0xff181a1f), DocumentWindow::allButtons)

&#x20;       {

&#x20;           setUsingNativeTitleBar (true);

&#x20;           setContentOwned (new MainComponent(), true);

&#x20;           setResizable (true, true);

&#x20;           centreWithSize (getWidth(), getHeight());

&#x20;           setVisible (true);

&#x20;       }



&#x20;       void closeButtonPressed() override

&#x20;       {

&#x20;           JUCEApplication::getInstance()->systemRequestedQuit();

&#x20;       }

&#x20;   };



private:

&#x20;   std::unique\_ptr<MainWindow> mainWindow;

};



START\_JUCE\_APPLICATION (AIDAWApplication)



```



\#### 4. `.github/workflows/windows-build.yml`



```yaml

name: Windows Build \& Smoke Test



on:

&#x20; push:

&#x20;   branches: \[ main ]

&#x20; pull\_request:

&#x20;   branches: \[ main ]



jobs:

&#x20; build-and-smoke-test:

&#x20;   runs-on: windows-latest



&#x20;   steps:

&#x20;     - name: Checkout repository with submodules

&#x20;       uses: actions/checkout@v4

&#x20;       with:

&#x20;         submodules: recursive



&#x20;     - name: Configure CMake (VS 2022 x64)

&#x20;       run: cmake -B build -S . -G "Visual Studio 17 2022" -A x64



&#x20;     - name: Build Release

&#x20;       run: cmake --build build --config Release -j 4



&#x20;     - name: Run Headless Engine Smoke Test

&#x20;       run: |

&#x20;         \& ".\\build\\AIDAW\_artefacts\\Release\\AI DAW.exe" --smoke-test

&#x20;         if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }



```



\---



\### Execution Commands for LongCat 2.5 (Hermes)



Copy/paste this block directly to LongCat 2.5 in `C:\\Toxic Creationz Studio`:



```powershell

\# 1. Create feature branch for WO-001

git checkout -b feat/wo-001-phase1-hardening



\# 2. Write src/MainComponent.h, src/MainComponent.cpp, src/Main.cpp,

\#    and .github/workflows/windows-build.yml from WO-001 above.

\# 3. Also patch docs/BRIEFING.md: replace any remaining `te::TimeRange`,

\#    `te::TimePosition`, `te::BeatPosition`, `te::BeatDuration` with `tracktion::\*`

\#    and remove `.get()` on `insertNewClip(...)` inside the DawIpcServer reference snippet.



\# 4. Build \& run headless smoke test

$CM = "cmake"

\# cmake from PATH (install via WinGet with: winget install Kitware.CMake).
\# Glenn's machine previously used a WinGet shim path here; that path was one
\# machine's install, not a build path, and is not needed (audit P6-04).

\& $CM -B build -S . -G "Visual Studio 17 2022" -A x64

\& $CM --build build --config Release -j 8

\& ".\\build\\AIDAW\_artefacts\\Release\\AI DAW.exe" --smoke-test

echo "SMOKE\_EXIT=$LASTEXITCODE"



\# 5. Commit, push branch, and open PR for Muse Mobile review

git add -A

git commit -m "WO-001: safe async VST3 scanner, session persistence, smoke test \& Windows CI"

git -c credential.helper= -c credential.helper='!gh auth git-credential' push -u origin feat/wo-001-phase1-hardening

gh pr create --base main --head feat/wo-001-phase1-hardening `

&#x20; --title "WO-001: Phase 1 Hardening, Session Persistence \& Windows CI" `

&#x20; --body "Implements thread-safe Vst3ScanThread with SafePointer lifecycle protection, .tracktionedit New/Open/Save/Save As persistence, --smoke-test CLI verification, GitHub Actions Windows CI, and docs/BRIEFING.md API reconciliation."



```



\---



\### Acceptance Checklist for Muse Mobile (PR Doctor)



When LongCat opens the `WO-001` PR, Muse should verify these four gates before recommending merge:



1\. \*\*Zero Dangling `this`:\*\* `MainComponent.cpp` contains zero calls to `juce::Thread::launch`; `Vst3ScanThread` captures `juce::Component::SafePointer<MainComponent>` for every `MessageManager::callAsync` and is joined in `\~MainComponent()`.

2\. \*\*Thread-Safe Plugin List Mutation:\*\* `PluginDirectoryScanner` writes to a thread-local `juce::KnownPluginList` and merges into `engine.getPluginManager().knownPluginList` exclusively on the message thread.

3\. \*\*JUCE 9 Non-Blocking Dialogs:\*\* `openSessionDialog()` and `saveSessionAsDialog()` use `juce::FileChooser::launchAsync(...)` with `SafePointer<MainComponent>` (no synchronous `browseForFileToOpen()`).

4\. \*\*CI \& Smoke Test Evidence:\*\* GitHub Actions `build-and-smoke-test` passes green and prints `\[SMOKE\_TEST] PASS` with exit code `0`.

