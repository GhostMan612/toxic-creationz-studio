# REA Report — Pass 2 (decomp-REA) — Toxic Creationz Studio (7 Dec 2026)

**Repo:** GhostMan612/toxic-creationz-studio — PUBLIC C++ app, JUCE 9.0.5 + Tracktion Engine, Windows/VS2022-targeted (CMake ≥ 3.22, C++20). "AI DAW and Generator."
**Main at time of research:** `59b5e1f` (verified live 7 Dec 2026). **13 handbook sets on main.**
**Method:** decomp-REA, Glenn-authorized 2026-12-07 ~12:26–12:27 CST (decision B — decompile proprietary into separate clean rooms). Step 1 ranks the top 12 similar apps (pass-1 top 10 + 2 new); step 2 is a DEEP pass on ALL 12. Pass 1 (rea-report-2026-12-07.md) went deep on the top 3 only — this pass deepens those three further and adds deep passes on the other nine. No code was copied into the repo, no PRs/branches/commits were opened, nothing in `~/workspace/toxic-creationz-studio` was modified, no build was started.

**TARGET-LICENSE FACT — verified live by the coordinator, 7 Dec 2026:** TCS has **NO license**. GitHub API license field is `null`, the `/license` endpoint 404s, and no LICENSE file exists in the clone at main `59b5e1f`. Consequence for the whole pass: even permissive (MIT/Apache/BSD) candidate code stays **gated on Glenn's license decision** — recorded below as "would be copyable with attribution IF a compatible target license is chosen; currently gated." (Same shape as the TacPlanShooter gate in the scope file.) Nothing was copied in this pass regardless.

**TCS facts that define "similar" (verified against the local clone, read-only):**
- AI brain over Ollama (`127.0.0.1:11450`, `src/GhostBrain.cpp/h`, `mcp/llm_router.py`).
- MIDI/808 step sequencer: `StepSequencerComponent` UI exists, MidiClip-backed grid — but **zero synth voices in code**. Patterns make no sound today.
- VST3 hosting with **in-process** scan (open item B-M1: adopt Tracktion's complete out-of-process scan — adopt, don't build).
- VintageSampler; stem export / bounce-to-take (`MixdownExporter`, render epoch guard); loudness **−14 LUFS** default; GameForge Godot-manifest export; Python MCP server (`mcp/`); LAN Web Companion (planned, decision-gated); autosave + quit guard; audio-thread allocation discipline (A-M2).

**Ground rule for everything below:** TCS is a public repo with no license. The open-source REA targets are GPL-2.0 / GPL-2.0-or-later / GPL-3.0(-or-later) / AGPL-3.0(-or-later) / MIT / BSD-2-Clause. Their code is reference/ideas only — **nothing is lifted** — unless Glenn decides otherwise on licensing. Proprietary entries are ideas-only from public docs, manuals, and UI descriptions, plus the decomp-feasibility verdict in §3; no decompiling was possible on this VM (see §3), no cracked binaries.

**Process flag (worker A):** a shallow `git clone --depth 1` exec for LMMS/Ardour tripped an execution-risk check. The worker stopped that action cleanly — no retry, no route-around — and ran no further git/build commands inside the clones. All LMMS/Ardour cites below come from plain file reads of the already-fetched trees at `~/workspace/rea-scratch/lmms-full/` and `~/workspace/rea-scratch/ardour-full/`.

---

## 1. Top 12 similar apps — ranked, live-verified 7 Dec 2026

| # | App | License / access — verdict | Live facts (verified 7 Dec 2026) | Why it is relevant to TCS |
|---|---|---|---|---|
| 1 | **LMMS** | GPL-2.0 — **ideas-only** | `LMMS/lmms`, commit `dc2b71ed` (= live HEAD, 2026-12-06T20:34:51Z), **10,789★**. `LICENSE.txt` = GPL v2. | Closest full analog. Step sequencer + built-in synth voices is exactly TCS's gap; VST fully OOP; one render path; single-file autosave. Deepened §2.1. |
| 2 | **Ardour** | GPL-2.0-or-later — **ideas-only** | `Ardour/ardour`, commit `a505d842` (= live HEAD, 2026-12-07T15:48:42Z), **5,499★**. `COPYING` = GPLv2 + "Plugin Clarification" (v2.0 or later); API reads NOASSERTION. Master moved ~2.7 h past pass 1's check; pass-1 anchors re-verified and still hold. | Professional DAW architecture. Session model, freewheel export, stems, loudness, `.pending` autosave, OOP scan, debug malloc tripwire. Deepened §2.2. |
| 3 | **Carla** | GPL-2.0-or-later — **ideas-only** | `falkTX/Carla`, HEAD `97a9e07` (2026-03-19; last push 2026-11-12 was a tag/other ref, not main), **2,212★**. No root LICENSE/COPYING (`/license` 404, API field null); README + `doc/GPL.txt` (GPLv2 text) + SPDX headers. | The B-M1 reference. OOP scanner + SHM/semaphore bridges with a defined crash contract. Deepened §2.3. |
| 4 | **Hydrogen** | GPL-2.0-or-later — **ideas-only** | `hydrogen-music/hydrogen`, HEAD `857cab6` (2026-12-03), **1,370★**. `COPYING` is GPLv2 ("or (at your option) any later version"). | Drum-machine pattern workflow at 808 scale; minimal voice stack, mute groups, velocity layers. Deep pass §2.4. |
| 5 | **Surge XT** | GPL-3.0-or-later — **ideas-only** | `surge-synthesizer/surge`, HEAD `68356bc` (2026-12-07), **4,209★**. `LICENSE` is GPLv3; headers say GPL-3.0-or-later. | Voice architecture at synth depth: fixed pool, placement-new, age-based stealing, per-voice parameter copies. Deep pass §2.5. |
| 6 | **Tracktion Waveform 14.1** | Proprietary — **ideas-only** | Current 14.1 (announced 27 Oct 2026); public manual build 14.1.22-beta (`Tracktion/waveform_manual` @ `3f4c52d7…`). Pro $249, Free available. Pass-1 facts confirmed, no version drift. | Same engine as TCS. AI Assistant + render/loudness/stems map 1:1 onto TCS's brain, MixdownExporter, loudness, stem export. Behavioral spec §2.6. |
| 7 | **JUCE AudioPluginHost** | AGPL-3.0-only / commercial dual — **ideas-only** | In `juce-framework/JUCE`, **9,210★**. Read at TCS's pinned commit **`d60b7a78`** ("JUCE version 9.0.5", 2026-11-02) — confirmed exactly the `third_party/JUCE` gitlink. Path `extras/AudioPluginHost/Source/`, unchanged on master `ae9ad0d7`. | Canonical host example in the exact framework TCS uses. OOP scan already exists in the example — with a hole. Deep pass §2.7. |
| 8 | **Zrythm** | AGPL-3.0-or-later (+ §7 trademark terms; REUSE v3.0) — **ideas-only** | `Zrythm/zrythm`, master HEAD `9997895e` (30 Nov 2026), **3,233★**. License via `COPYING` → `LICENSES/LicenseRef-ZrythmLicense.txt`. | Modern DAW patterns; the production-hardened version of APH's OOP scanner — the B-M1 reference. Deep pass §2.8. |
| 9 | **Deezer Spleeter** | MIT — **would-be-copyable with attribution, currently gated** | `deezer/spleeter`, master HEAD `6f2c8a2e` (28 Oct 2026), **28,543★**. `LICENSE`, MIT, "Copyright (c) 2019-present, Deezer SA." | Stem separation standard. Applies to VintageSampler source prep / GameForge sampling as an offline sidecar — never the audio thread. Deep pass §2.9. Open check: pretrained weights' own license/terms not verified — re-check before any use of the weights. |
| 10 | **FL Studio 2026.2** | Proprietary — **ideas-only** | **Version drift — pass 1 is stale:** current stable is now **26.2.0.5858 (Windows) / 26.2.0.5708 (macOS), released 1 Dec 2026** (was 26.1.7). Windows installer 1.0 GB. 2026.2 adds 6-stem separation (All Plugins), PitchHiker, Pressure, 25 FX slots/mixer track. Fruity $99 / Producer $179, lifetime free updates. | Channel Rack is the step sequencer TCS's grid descends from; Gopher is the closest analogue to the Ollama brain. Behavioral spec §2.10. |
| 11 | **BespokeSynth** | GPL-3.0 — **ideas-only** | `BespokeSynth/BespokeSynth`, commit `0f9d5217909c81c8fdf4812342967ef44adc96a0` (main HEAD, 2026-12-07), **4,787★**. Root `LICENSE`, blob SHA `9cecc1d4669ee8af2ca727a5d8cde10cd8b2d7cc`, 35,141 bytes; per-file headers GPL-3.0-or-later. | Modular synth: 16-voice pool with click-free stealing, lock-free note queue, transport-as-clock. Deep pass §2.11. |
| 12 | **sfizz** | BSD-2-Clause — **would-be-copyable with attribution, currently gated** | `sfztools/sfizz`, commit `f5c6e29f23b8057867c08e88f5f6ac6738baa30b` (develop HEAD — default branch is `develop`, not master; 531★; latest release 1.2.3, 2024-01-14). Root `LICENSE`, blob SHA `28b1f2fea63a3d468b3cc0c5baef03fe1eef3304`, "Copyright (c) 2021-2023, sfizz contributors"; attribution = retain notice + conditions + disclaimer in source and binary redistributions. Note: develop HEAD dated 2025-03-17 despite a 2026-12-06 push (push touched another ref); master HEAD is 2024-01-14. | The only embeddable library in either pass. C API + C++ wrapper; the direct VintageSampler reference. Deep pass §2.12. |

### Dropped / not ranked
- **Giada** — still dropped: both GitHub URLs 404, unverifiable (pass 1).
- **REAPER 7.86** (proprietary, ideas-only) — considered for slots 11–12; cut because its render/autosave ideas overlap Ardour's coverage, which pass 1 already mined.
- **Demucs** (MIT) — stale since Apr 2024; Spleeter wins the stem-separation slot on maintenance.
- **Suno / Udio / other AI-music SaaS** — no source, no public architecture to study; Waveform 14.1 and FL's Gopher already cover the "AI inside the DAW" ideas-only slot with verifiable public detail.
- **Tracktion Engine itself** — a TCS *dependency*, not a comparable app; its OOP scan is the B-M1 adoption target, already known.

---

## 2. Deep pass — all 12

### 2.1 LMMS — deepen (pass-1 caveats closed)

Commit checked: `dc2b71ed` (= live HEAD). License: GPL-2.0, ideas-only.

1. **No-LUFS confirmed by whole-tree grep** — only 2 hits in the entire tree, both LV2 meter-plugin URI allowlist entries (`src/core/lv2/Lv2Manager.cpp:90,137`). Zero native loudness code; LMMS's only LUFS path is loading a third-party LV2 meter. (Closes pass-1's rate-limited caveat.)
2. **Backup exists but is single-generation, not versioned (pass-1 correction)** — `DataFile::writeFile()` (`src/core/DataFile.cpp:315,346-347,433-438`) writes via `QSaveFile` to `<file>.new`, then rotates current → `<file>.bak`. One `.bak`, overwritten each save.
3. **Worker-thread model read in full** — fixed 8192-slot atomic `JobQueue` with Static/Dynamic modes (`include/AudioEngineWorkerThread.h:48-56`); `startAndWaitForJobs()` runs the last worker **inline in the audio thread** to avoid a sync hop (`src/core/AudioEngineWorkerThread.cpp:145-155`); `wait()` is a busy-wait (`:104-107`); render is 4 stages in `AudioEngine::renderNextPeriod()` (`src/core/AudioEngine.cpp:320-336`).
4. **Automation is pull, not push — and `AutomationTrack::play()` is a stub returning false** (`src/tracks/AutomationTrack.cpp:42-45`); models pull values via `AutomatableModel.cpp:716` (`latestClip->valueAt(...)`). Envelope/LFO is per-note: `InstrumentSoundShaping::processAudioBuffer()` (`src/core/InstrumentSoundShaping.cpp:108-175`) with per-note filter + per-frame level buffers; LFO clock advanced once per period (`src/core/EnvelopeAndLfoParameters.cpp:50-58`).
5. **Mixer is a dependency-counted DAG over the same worker pool** — sends are automatable per-route `FloatModel` amounts (`include/Mixer.h:98-117`), four sample-exact mixing paths (`src/core/Mixer.cpp:186-213`), explicit cycle check `isInfiniteLoop()`/`checkInfiniteLoop()` (`:504-532`), master-mix enqueues only channels with no incoming sends (`:591-632`).
6. **Also closed:** no scan cache (0 grep hits); `Oscillator::update()` dispatch (`src/core/Oscillator.cpp:80-114`); `.mmp` format = XML root `lmms-project` with **count-based versioning** (version = number of upgrade methods, 30; `DataFile.cpp:73-90,2063-2072`); autosave default 2 min re-verified (`include/MainWindow.h:95-96`).

**What this means for TCS — LMMS (deepened):** the worker-thread shape (fixed job queue, last worker inline in the audio thread) is a concrete alternative to TCS's current render threading; the mixer DAG's explicit cycle check is a cheap correctness pattern for any future TCS routing graph; `.mmp` count-based versioning is a simpler project-format migration scheme than a version-number table. Automation being pull-based with a stub track-play is a caution: if TCS wants automation, the push path has no reference here.

### 2.2 Ardour — deepen (pass-1 caveats closed except two low-value items)

Commit checked: `a505d842` (= live HEAD). License: GPL-2.0-or-later, ideas-only.

1. **Autosave default = 120 s** (`libs/ardour/ardour/rc_configuration_vars.inc.h:214`) — same 2 min as LMMS.
2. **RT malloc tripwire is two pieces** — predicate `alloc_allowed() { return !graph->in_process_thread(); }` (`libs/ardour/graph.cc:52-56`), wired at `graph.cc:88`, consulted by the interposer (`libs/pbd/debug_rt_alloc.c:56-57`). This is the complete, locatable implementation of pass 1's A-M2 tripwire finding.
3. **LUFS meter internals read in full** (`libs/ardour/lufs_meter.cc:200-330`): 100 ms fragments, momentary = 400 ms / short-term = 3 s windows, −0.691 K-weighting offset, BS.1770-3 gating verbatim (absolute −70 LUFS, relative −10), histogram-based integrated, 10–95th percentile LRA.
4. **Loudness conform = volume set + one routing flag, no re-render** — `LoudnessDialog::run()` (`gtk2_ardour/loudness_dialog.cc:416-417`): `master_volume()->set_value(gain_db())` + `set_volume_applies_to_output(!custom_pos)`; Amp-processor vs direct-trim semantics in the tooltip (`:247-255`).
5. **Snapshot migration = versioned backup** — older session → one-time copy to `backup/<snapshot>-<oldversion>.ardour`, GUI notified only on major/hecta change (`libs/ardour/session_state.cc:1280-1330`); `CURRENT_SESSION_FILE_VERSION = 7004` (`libs/ardour/wscript:10`). Plus: `ExportGraphBuilder::process()` = latency pre-roll *skipping* + EndOfInput + post-process drain (`libs/ardour/export_graph_builder.cc:170-240`); Butler = request pipe (Run/Pause/Quit) + MPMC delegate queue (`libs/ardour/ardour/butler.h:55-72`, `libs/ardour/butler.cc:187-363`).
6. **Also closed:** LV2 in-process discover/instantiate (`libs/ardour/lv2_plugin.cc:3927,717,2703`); VST3 instantiation call site (`libs/ardour/vst3_plugin.cc:1234,1239,1249`); three-way quit-guard dialog (`gtk2_ardour/ardour_ui_session.cc:1201-1260`); export filename = underscore-joined field toggles, fallback `"export"` (`libs/ardour/export_filename.cc:180-260`).
7. **Still open (low value):** `kmeterdsp.h` internals (K-meter DSP — separate meter) and `tools/CrashReporter/` (not examined, no TCS mapping).

**What this means for TCS — Ardour (deepened):** the tripwire is now fully locatable (two files, three cites) — the A-M2 enforcement mechanism has a concrete reference implementation to write a clean-room spec from. The loudness-conform pattern (gain via master volume + routing flag, no re-render) is a cheaper alternative to a two-pass export normalize. Snapshot migration via one-time versioned backup copy is a project-format lesson for TCS's session format.

### 2.3 Carla — deepen (all four pass-1 caveats closed)

HEAD checked: `97a9e07` (2026-03-19). License: GPL-2.0-or-later, ideas-only. No root LICENSE/COPYING.

1. **Version the bridge wire protocol, gate features on it.** API min 6 / current 10; opcodes stamped by version (API 7/8/9/10 additions); host refuses embed below v9 (`source/utils/CarlaBridgeDefines.hpp:24-30,59-162`; `CarlaPluginBridge.cpp:1092`). RT opcodes carry per-event frame offsets — sample-accurate, not block-quantised.
2. **The 1000 ms RT wait was never anything else.** The buffer-derived formula has been commented out since at least Dec 2016 (verified at `42a50d8`, 2018-08/09 commits, and HEAD `CarlaPluginBridge.cpp:2026,2042`) — there is no old formula to restore; it would have to be written fresh. (Closes pass-1 caveat (c).)
3. **UI bridging is two different tools:** bridged-plugin UI runs inside the bridge process (`CarlaBridgePlugin.cpp:623`); standalone LV2 UI bridges are per-toolkit executables (`ui_lv2-gtk2/qt5/x11/…`, `bridges-ui/Makefile:72-94`) with a 1 s `uiOptions` handshake (50×20 ms polls, `CarlaBridgeFormat.cpp:310-331`) and transient-window-id parenting (`CarlaBridgeToolkitQt.cpp:119,134-138`). Embed waits up to 15 s for `RespEmbedUI` (`CarlaPluginBridge.cpp:1090-1125`).
4. **Discovery failure policy:** 2 s startup / 30 s *silence* watchdog (timer refreshes on every pipe message, `PluginDiscovery.cpp:150-178`); empty results cached as empty `QByteArray` under `PluginCache/<sha1>`; filename mismatch ⇒ cache entry deleted as a hash collision (`pluginlistdialog.cpp:1044-1063`). ELF/EXE mismatch errors deliberately swallowed (`carla-discovery.cpp:160-173`).
5. **Bridging rule re-verified:** bridge iff arch mismatch, non-native binary, or prefer-bridges (`CarlaEngine.cpp:656-660`); LV2/AU excluded from arch bridging; missing bridge binary silently falls through to in-process.
6. **Pass-1 caveats closed:** (a) QSettings path: `QSafeSettings("falkTX","CarlaDatabase3")` — plain `QSettings` subclass, so Qt default locations (`~/.config/falkTX/CarlaDatabase3.conf` etc.); (b) `jackbridge_sem` = thin wrappers over `carla_sem_*` — POSIX unnamed `sem_t` in SHM, Windows `CreateSemaphoreA` (`JackBridge2.cpp:36-91`, `CarlaSemUtils.hpp:33-78`); (d) "no autosave" upgraded to repo-wide — GitHub code search for `autosave`/`AutoSave` returns 0 hits. **One caveat remains open:** the exact host-side spawn call site of the `carla-bridge-ui_*` binaries was not located (code search finds only the bridges-ui files and option plumbing); protocol/handshake/toolkit are verified, spawn site is not.

**What this means for TCS — Carla (deepened):** the B-M1 failure policy now has its sharpest form — version the wire protocol and gate features on the version; silence-based (not wall-clock) watchdog; hash-collision handling for the scan cache; and the 1000 ms RT wait is a known-bad constant with no restorable predecessor, so any TCS bridge wait must be derived fresh from block size.

### 2.4 Hydrogen — new deep pass

HEAD checked: `857cab6` (2026-12-03). License: GPL-2.0-or-later, ideas-only.

1. **Minimal voice stack = queued Note + ADSR + sample, no Voice class.** `m_playingNotesQueue` + `noteOn`/`handleNote`/`renderNote` (`src/core/Sampler.{h,cpp}`); note rendered incrementally per block at its frame offset. This is the smallest proven shape for TCS's 808 step→sound path.
2. **Voice stealing = drop oldest past a cap** (`Preferences::m_nMaxNotes`, `Sampler.cpp:113-130`) — simpler than Surge's age-based soft-kill, sufficient at drum-machine scale.
3. **Mute groups with drumkit-order tie-break** (`Sampler.cpp:351-391`) — the exact open/closed-hat mechanism TCS needs for 808 hats.
4. **Velocity layers + round-robin** (`InstrumentLayer` velocity ranges; `m_lastUsedLayersMap`, `Sampler.cpp:892-913`) — cheapest humanisation for repeated hits.
5. **Export = driver swap + writer thread, 200-silent-frame tail rule** (`DiskWriterDriver.cpp:51-360`): last column renders until sampler idle *and* 200 silent frames; lock-failure returns 2 and the writer retries (≤30). No normalisation/LUFS anywhere. **Autosave = hidden sibling file** `.<name>.autosave.h2song`, deleted on clean start; project-backed songs get none (`Filesystem.cpp:1439-1499`; `MainForm.cpp:676-693,748-765`). Also: pattern = `multimap<tick, Note>` (`Pattern.h:66-70`), virtual patterns (aliasing with transitive closure), dual playhead/queuing transports, matryoshka pan + 16 pan laws, JACK transport via `jack_transport_query` per cycle.

**What this means for TCS — Hydrogen:** the minimal 808 voice shape (queue + ADSR + sample, no Voice class) is the smallest proven starting point for the D7 voice-stack step — simpler than LMMS's NotePlayHandle and cheaper than Surge's pool. Mute groups are the direct hi-hat choke answer (sfizz's `off_by` is the same mechanism in sampler form). The 200-silent-frame tail rule is a concrete export-tail spec for MixdownExporter.

### 2.5 Surge XT — new deep pass

HEAD checked: `68356bc` (2026-12-07). License: GPL-3.0-or-later, ideas-only.

1. **Fixed pool (64) + placement-new + age-based stealing.** `voices_array`/`voices_usedby` (`SurgeSynthesizer.h:201-203`, `globals.h:63`); `getUnusedVoice` scans for a free slot; HEAD commit is literally "Pool Twist oscillator memory so starting and ending a note doesn't allocate". The A-M2 answer at synth depth.
2. **Voice owns a local parameter copy; modulation never touches the shared patch** (`localcopy[n_scene_params]`, `applyModulationToLocalcopy`, `SurgeVoice.cpp:1289+`) — per-note overrides live on the voice, pattern stays declarative.
3. **Two-stage release:** `release()` (ADSR) vs `uber_release()` (fast fade for stealing); stealing picks max `age` (gated) else max `age_release` (`SurgeSynthesizer.cpp:540-613,634-652`).
4. **Osc evaluation follows the FM graph (osc3→osc2→osc1, modulators first); all levels slewed via `lipol`** (`SurgeVoice.cpp:1039-1282`). 3 oscs + noise + ring, 6 voice LFOs + 6 scene LFOs, AEG/FEG.
5. **Filters are shared per scene in SIMD quads of 4 voices, not per voice** (`ProcessQuadFB`, `SurgeSynthesizer.cpp:5130-5147`) — per-voice filtering is a deliberate cost choice TCS should make knowingly. FX: 16 slots, ~17 types, fixed `fxslot_order`. Tuning is storage-level, applied at note-on (unmapped notes dropped, `SurgeSynthesizer.cpp:449-458`).

**What this means for TCS — Surge XT:** the voice-pool + stealing design at synth depth — fixed 64-slot pool, placement-new, two-stage release, age-based stealing — is the most complete A-M2-compliant voice model in either pass. The local-parameter-copy rule is the per-note-override pattern for TCS's step properties (velocity/pitch per step). Shared scene filters in SIMD quads is a cost decision to make explicitly, not accidentally.

### 2.6 Tracktion Waveform 14.1 — behavioral spec (proprietary, ideas-only)

Docs checked live 7 Dec 2026: Waveform 14.1 (announced 27 Oct 2026), public manual build 14.1.22-beta (`Tracktion/waveform_manual` @ `3f4c52d7…`) — "What's New", "The AI Assistant", "Rendering and Stems", "Importing and Exchanging Projects" read in full, plus Tracktion's what's-new page and press (MusicTech, KVR, BPB). Pro $249, Free available. Pass-1 facts confirmed, no version drift.

1. **LUFS-normalize shape is the MixdownExporter template:** post-render analyse → gain to **−14 LUFS (BS.1770-4)** under a **−1 dBTP true-peak ceiling**; when the ceiling binds the queue row says *Limited* (not Complete) with measured figures. Waveform's own default is −14/−1 — TCS's −14 default has a same-engine precedent.
2. **Render queue as a behavior spec:** strictly serial jobs, non-blocking dialog, live waveform preview, Cancel All, no half-files on cancel/fail, per-job measured loudness; assistant/script renders lock the Edit behind a Cancel overlay (closing asks Stop vs Keep Rendering) — a mode handshake TCS's epoch guard can adopt.
3. **Include Source Tracks = stem correctness rule:** silent sidechain/aux feeders are processed so stems sum back to the mix; the documented trap (track-in-submix rendered alone skips bus plugins) belongs in TCS's stem-export spec.
4. **Assistant works via a scripting API, not chat alone:** `wf.*` JS macros, shortcuts, render, measure, fix-and-re-measure with before/after numbers; context = tempo/key/selection/Info field; local-model mode via Ollama/LM Studio with **≥16k context (32k+ better)** and Fast/Standard/Heavy Auto tiers — the direct precedent for TCS's 127.0.0.1:11450 brain, including the warning that small local models struggle with tool-calling.
5. **DAWproject:** open format, no options; import always creates a new Edit (never merges); export self-contained; automation curves, sends/buses, Step clips do NOT travel; missing plugins are silently dropped — the failure modes a TCS interchange spec must name.

**Decomp:** not decompiled — see §3. UNVERIFIED: Waveform 14.1 installer size; plugin-sandboxing default (review anecdote only).

### 2.7 JUCE AudioPluginHost — new deep pass

Read at TCS's pinned commit `d60b7a78` ("JUCE version 9.0.5", 2026-11-02) — confirmed exactly the `third_party/JUCE` gitlink; path `extras/AudioPluginHost/Source/`, unchanged on master `ae9ad0d7`. License: AGPL-3.0-only / commercial dual, ideas-only.

1. **OOP scan already exists in the example — same executable relaunched as worker.** `Superprocess` (`ChildProcessCoordinator`) launches the current exe (`UI/MainHostWindow.cpp:43-50`); `PluginHostApp::initialise()` detects the worker command line and becomes `PluginScannerSubprocess` (`HostStartup.cpp:136-155`), which calls `findAllTypesForFile` and returns `<LIST>` XML (`HostStartup.cpp:96-130`). In-process vs OOP is a user combo box persisted as `pluginScanMode` (`MainHostWindow.cpp:214-264`).
2. **The hole: no per-plugin timeout, no kill.** On a 50 ms poll timeout the scan loop just `continue`s forever (`MainHostWindow.cpp:176-178`). A hanging plugin hangs the scan indefinitely; only a *crash* is handled (connection loss → `scanAndAddFile` blacklists the file, `juce_KnownPluginList.cpp:195-196`).
3. **Dead-man's pedal is the cheap crash protection for the in-process path:** file-under-scan is written to a sibling `RecentlyCrashedPluginsList` (`MainHostWindow.cpp:277-282`); on next launch its contents are blacklisted and the file deleted (`juce_PluginListComponent.cpp:479-480`).
4. **Incremental persistence:** the known-plugin list XML is saved to settings on *every* change, "so that if we're scanning and it crashes, we've still saved the previous ones" (`MainHostWindow.cpp:486-493`).
5. **Graph wiring:** async instance creation with alert-window failure (`PluginGraph.cpp:96-127`), `enableAllBuses()` then `addNode`; connections validated with `canConnect` before `addConnection` (`GraphEditorPanel.cpp:954,997`); XML persistence `<FILTERGRAPH>` with base64 `<STATE>` + bus `<LAYOUT>` (`PluginGraph.cpp:370-529`); no autosave — quit is `saveIfNeededAndUserAgreesAsync` with a 500 ms retry so plugins flush GUI events (`MainHostWindow.cpp:411-466`).

**What this means for TCS — AudioPluginHost:** the mechanism (custom scanner + ChildProcessCoordinator pair) is adopt-don't-build. The failure policy is the gap: add a bounded wait + terminate + blacklist; do not copy APH's scan loop verbatim — it hangs forever on a hung plugin. Zrythm (§2.8) is the production-hardened version of this same pattern.

### 2.8 Zrythm — new deep pass

Checked at master HEAD `9997895e` (30 Nov 2026). License: AGPL-3.0-or-later (+ §7 trademark terms; REUSE v3.0), ideas-only.

1. **OOP scanner is APH's pattern, production-hardened — the B-M1 reference.** Same JUCE primitives and 50 ms poll, plus the three things APH lacks: **6 s per-plugin timeout** (`PLUGIN_SCAN_TIMEOUT = 6s`, `src/plugins/out_of_process_scanner.cpp:51`, error at `:195-208`); a **cancel callback** polled in the wait loop, with the abandoned coordinator dropped and relaunched fresh (`:181-190`); **coordinator replacement on transport failure** (`:145-150`). Scanner path overridable via `ZRYTHM_PLUGIN_SCANNER_PATH` (`:56-82`).
2. **Scan bookkeeping in the catalog:** `PluginCatalog` owns descriptors + blacklist + scan timestamps (`src/plugins/plugin_catalog.h:26-28`); `ScanState` is `UpToDate / NeedsScan / Blacklisted` (`:54-63`) — changed files detected by timestamp, not just blacklist.
3. **Clip model — second opinion for TCS sequencer/clip work:** `Clip` owns a `ContentTimeWarp` + loop triplet (clip-start/loop-start/loop-end) with content in "unwound content space" and looping expanded in the content domain (`src/structure/arrangement/clip.h:28-46`); `set_loop_range()` writes the triplet atomically to avoid sequential-clamp corruption (`:204-235`). Automation is a first-class clip type (`AutomationClip : Clip`, `automation_clip.h:26-33`), evaluated per-segment via `get_value_at_virt_tick()`. Chord pads map MIDI notes 60–71 (C3–B3) to 12 triggerable pads (`chord_pad_bank.h:39-49`). Scenes/clip-launcher exist (`src/structure/scenes/`, not read in depth).
4. **Export = engine handover, not a second engine.** `ProjectExporter::exportAudio()` takes an offline render session; if one already owns processing the engine refuses ("An audio export is already in progress", `project_exporter.cpp:33-48`); graph pruned to master, rendered async, written as 16-bit stereo `"<title>- Mixdown.wav"`; handover released on every path incl. cancel/fail (`:196-230`). Stems = sequential per-track bounce (`export_dialog.cpp:540-565`). **No loudness anywhere:** 0 `.cpp` hits for "loudness"; LUFS appears only as a `NormalizeLUFS` clip-function enum value (`audio_function.h:34`).
5. **Autosave is compiled out.** `ProjectSaver::autosave_cb()` body is entirely inside `#if 0` (`project_saver.cpp:208-305`, returns 0); backup-dir code likewise (`:127-157`). The disabled design is still the best "when is it safe to autosave" checklist seen: skip while rolling/count-in, while master peak ≥ 0.0001, mid-action, if no new action, if any modal window is open. Zrythm currently ships no working autosave — cautionary data point, not a pattern to copy.

**What this means for TCS — Zrythm:** B-M1's reference implementation is Zrythm's `out_of_process_scanner.cpp`, not APH's — same JUCE primitives, plus the timeout, cancel, and coordinator-replacement that APH lacks. The clip loop-triplet with atomic `set_loop_range()` is the second opinion on TCS's clip model. The export handover ("already in progress" refusal + release on every path) is the mode-handshake shape for MixdownExporter.

### 2.9 Deezer Spleeter — new deep pass

Checked at master HEAD `6f2c8a2e` (28 Oct 2026). License: MIT — **would-be-copyable with attribution, currently gated** (TCS has no license). Nothing copied in this pass.

1. **Architecture:** U-Net mask estimation (`"model": {"type": "unet.unet"}`, ELU activations; `4stems.json`), per-instrument magnitude masks with optional multichannel Wiener filtering via `norbert` (`spleeter/model/__init__.py:352-382`). Pretrained models at 44.1 kHz: 2-stem (vocals/accompaniment), 4-stem (vocals/drums/bass/other), 5-stem (+piano); 16 kHz variants exist. Weights download on first use from GitHub releases into `pretrained_models/`.
2. **Chunking:** STFT Hann window, frame 4096 / hop 1024 (75% overlap), magnitude spectrogram sliced by `pad_and_partition` into **T=512-frame segments ≈ 11.9 s each** (`model/__init__.py:249-275`, `utils/tensor.py:96-120`); segments processed independently, reassembled by inverse STFT. F=1024 bins kept, rest mask-extended.
3. **API/CLI:** `Separator('spleeter:4stems').separate_to_file(...)` with `offset/duration` (default 600 s cap), codec, filename format `{filename}/{instrument}.{codec}` (`separator.py:228-303`); CLI `python -m spleeter separate` (Typer, `__main__.py:110-160`). File writes farmed to a `multiprocessing.Pool`; TF session caps GPU at 70%. I/O via ffmpeg/ffprobe subprocesses (`audio/ffmpeg.py:58-64`). Stack: Python ≥3.8 <3.12, TensorFlow 2.12.1; README claims "4 stems 100x faster than real-time on a GPU" (unbenchmarked here).
4. **Would / would not apply:** WOULD apply to VintageSampler source prep / GameForge sampling (separate a mixed loop, then chop clean drums/vocals) as an offline sidecar job via TCS's Python MCP server — never the audio thread. Would NOT apply to MixdownExporter/stem export (TCS stems are mixdown from multitrack data; separation would be strictly worse) and NOT realtime/in-DAW (whole-file-in-memory, ~12 s segments, TF 2.12 Estimator API, no C++ API, no streaming mode).
5. **Open check:** code is MIT, but the pretrained weights' own license/terms were not verified — re-check before any use of the weights.

**What this means for TCS — Spleeter:** the only stem-separation reference, and it belongs in the MCP sidecar, not the DAW. The 11.9 s segment + 75% overlap STFT shape is the chunking spec if separation ever becomes a TCS feature. Keep stem separation and stem export as distinct features — FL Studio's UI (§2.10) conflates them in naming; the code does not.

### 2.10 FL Studio 2026.2 — behavioral spec (proprietary, ideas-only)

Docs checked live 7 Dec 2026: Image-Line's official manual (Channel Rack, Playlist, What's New, release history) plus Gopher/stem-separation coverage. Current stable **26.2.0.5858 (Windows) / 26.2.0.5708 (macOS), released 1 Dec 2026** — pass 1's 26.1.7 is stale. Fruity $99 / Producer $179, lifetime free updates.

1. **Per-step property set is the 808 grid's missing spec:** Graph Editor (Ctrl+K) tabs — Note, Velocity, Release (release-velocity, *not* envelope), Fine Pitch, Mod X/Y (filter cutoff/resonance), Shift (delays start up to one step, one direction only); values survive step removal ("Mute removed steps"); two-level swing (global knob + per-channel) with truncate-overlap rule; patterns to 512 steps, per-channel looping with ghost steps.
2. **Gopher's consent gate is the AI-brain safety pattern:** per-request **Approve/Deny** before any project mutation, reads only what the task needs, nothing retained after the session, chores-only scope (organize tracks, set levels, route audio, generate Piano Roll/VFX scripts — no melodies/chords/presets/automation per press reports). Safer default for TCS's brain than Waveform's act-first model.
3. **Stem separation ≠ stem export — keep them distinct:** 4-stem (Vocals/Drums/Bass/Instruments, Producer+) vs 6-stem (+Guitar/Piano, All Plugins, 2026.2); each stem becomes an aligned child Playlist track; UI **blocks while it runs** (a negative example vs Waveform's background queue). Remix-a-Song one-click flow is the UX shape for any future TCS separation feature; Spleeter (MIT) remains the open reference.
4. **Pattern-as-reusable-unit + Track Mode as opt-in migration:** patterns placed as clips, unique-before-edit, PAT vs SONG transport; Playlist lanes unbound from Mixer tracks, with 1:1 Instrument↔Playlist↔Mixer only as opt-in Track Mode.
5. **Slide notes = the 808 glide mechanism:** per-note pitch/volume/pan ramps over a note's duration — the expression primitive TCS's voice stack needs for 808 pitch drops.

**Decomp:** not decompiled — see §3. UNVERIFIED: Gopher's exact Approve/Deny coverage per action class; 26.2.1 RC contents (not stable).

### 2.11 BespokeSynth — new deep pass

Commit checked: `0f9d5217909c81c8fdf4812342967ef44adc96a0` (main HEAD, 2026-12-07). License: GPL-3.0, ideas-only.

1. **Voice pool with click-free stealing:** fixed 16-voice pool (`Source/SynthGlobals.h:89`, `kNumVoices = 16`); round-robin allocation from last voice, oldest-voice stealing (`Source/PolyphonyMgr.cpp:58,69-81`), stolen voices faded over a dedicated 50-sample ring buffer (`PolyphonyMgr.h:35`, `PolyphonyMgr.cpp:94-100`). Cleanest stealing contract for the TCS 808 stack (D7 step 1) — better than LMMS's unbounded pool from pass 1.
2. **Lock-free note queue:** `NoteOutputQueue` uses a moodycamel ReaderWriterQueue (`Source/NoteOutputQueue.h:49`), drained at the top of the audio callback (`Source/ModularSynth.cpp:2511`) — the pattern for UI-thread/AI-brain note injection into the audio thread.
3. **Transport-as-clock:** sequencers register as `ITimeListener`s with interval + offset and ask `GetSyncedStep()` (`Source/Transport.h:124-125,160`); the graph is dependency-sorted each load with cycle detection (`Source/ModularSynth.cpp:2653-2743`). Patch cables are typed (Note/Audio/UIControl/Grid/Pulse/Modulator…), max 32 outputs per source (`Source/PatchCable.h:44-53`).
4. **What does NOT transfer:** the modular paradigm itself — no tracks, clips, timeline, or mixer; nothing about its session model maps onto TCS's clip/sequencer model. Also do NOT copy its blocking `mAudioThreadMutex` in `AudioOut` (`ModularSynth.cpp:2504`) — violates A-M2. No offline render/export path and no loudness to borrow.

**What this means for TCS — BespokeSynth:** the 16-voice pool + 50-sample fade stealing is the click-free stealing reference; the lock-free note queue is the UI→audio injection pattern (directly relevant to the AI brain triggering notes). The blocking audio-thread mutex is a documented anti-pattern to avoid.

### 2.12 sfizz — new deep pass

Commit checked: `f5c6e29f23b8057867c08e88f5f6ac6738baa30b` (develop HEAD — default branch is `develop`, not master). License: BSD-2-Clause — **would-be-copyable with attribution, currently gated** (TCS has no license). Nothing copied in this pass.

1. **The only embeddable library in either pass:** C API (`src/sfizz.h`) — `sfizz_create_synth()` `:92`, `sfizz_load_file()` `:127`, delay-stamped `sfizz_send_note_on()` `:350`, `sfizz_render_block()` `:727`; C++ wrapper `src/sfizz.hpp`; CMake static libs `sfizz::parser`/`sfizz::messaging`/`sfizz::import`. The direct VintageSampler reference.
2. **Best polyphony design seen in any pass:** five checks in order (note → region → group → set → engine, `src/sfizz/VoiceManager.cpp:147-154`), three selectable stealing algorithms (First/Oldest/EnvelopeAndAge, `src/sfizz/VoiceStealing.h`), free-voice search prefers already-releasing voices (`VoiceManager.cpp:156-175`), pool pre-allocated with overflow headroom (default 64, max 256, `src/sfizz/Config.h:37-38`). `off_by` choke groups (`Synth.cpp:1318-1328`) are the exact hi-hat choke mechanism TCS's 808 patterns need.
3. **Note-on → sound path:** `Synth::noteOn` (`Synth.cpp:1252`) → region match → `Impl::startVoice` (`:1300`) → `Voice::renderBlock` (`Voice.cpp:776`: delay subspan, fill, amp→pan→filter stages, self-cleanup to `cleanMeUp`); `fillWithData` (`Voice.cpp:1067`) does pitch-envelope resampling with loop crossfade partitions; `one_shot` regions ignore note-off (`Voice.cpp:638`) — the correct 808 one-shot rule. Samples preload async on background threads with a freewheel wait so exports never render half-loaded audio (`Synth.cpp:1117-1118`).
4. **Caveats:** no sequencer/clips/mixer/loudness — voice engine only; Abseil is a hard dependency; vendored deps need a per-dep notice audit if ever copied; upstream is slow-moving (release 1.2.3 is Jan 2024).

**What this means for TCS — sfizz:** the VintageSampler reference and the only permissive-licensed embeddable library in the pass. The five-check polyphony ladder + selectable stealing + `off_by` choke groups + `one_shot` rule together form the most complete sampler-voice spec for the 808 stack. Gated on Glenn's license decision (TCS has no license; sfizz is BSD-2-Clause with attribution).

---

## 3. Decomp ledger

| Candidate | Binary | Tool | Clean-room path | Result |
|---|---|---|---|---|
| LMMS | n/a — source read directly | n/a | n/a | No binary; GPL-2.0 source read at `dc2b71ed`. |
| Ardour | n/a — source read directly | n/a | n/a | No binary; GPL-2.0-or-later source read at `a505d842`. |
| Carla | n/a — source read directly | n/a | n/a | No binary; GPL-2.0-or-later source read at `97a9e07`. |
| Hydrogen | n/a — source read directly | n/a | n/a | No binary; GPL-2.0-or-later source read at `857cab6`. |
| Surge XT | n/a — source read directly | n/a | n/a | No binary; GPL-3.0-or-later source read at `68356bc`. |
| Tracktion Waveform 14.1 | Waveform Free 14.1 Windows installer via Tracktion Download Manager (**not downloaded**) | none available | `~/workspace/rea-cleanrooms/toxic-creationz-studio/waveform-14.1/` — **not created** | **Not decompiled — no desktop decompiler available on VM; behavioral spec from public docs only.** |
| JUCE AudioPluginHost | n/a — source read directly | n/a | n/a | No binary; AGPL-3.0-only source read at `d60b7a78`. |
| Zrythm | n/a — source read directly | n/a | n/a | No binary; AGPL-3.0-or-later source read at `9997895e`. |
| Deezer Spleeter | n/a — source read directly | n/a | n/a | No binary; MIT source read at `6f2c8a2e`. |
| FL Studio 2026.2 | FL Studio 2026.2 Windows installer 26.2.0.5858, 1.0 GB (**not downloaded**) | none available | `~/workspace/rea-cleanrooms/toxic-creationz-studio/fl-studio-2026/` — **not created** | **Not decompiled — no desktop decompiler available on VM; behavioral spec from public docs only.** FL Studio Mobile APK route also unavailable (no authorized APK source on this VM). |
| BespokeSynth | n/a — source read directly | n/a | n/a | No binary; GPL-3.0 source read at `0f9d5217`. |
| sfizz | n/a — source read directly | n/a | n/a | No binary; BSD-2-Clause source read at `f5c6e29f`. |

**Decomp feasibility — core verdict:** `which ghidra ida radare2 r2 cutter retdec` → nothing; searches of `/opt`, `/usr/local`, `~/workspace/tools` → no hits; no wine, no `capstone`/`lief`/`pefile`. Only binutils (`objdump`/`strings`/`nm`/`readelf` — inspection, not decompilation). jadx 1.5.7 / apktool 3.0.3 / androguard 4.1.4 are present but **Android-only and inapplicable to Windows PE binaries** (jadx wouldn't even run as invoked — JAVA_HOME unset, no `java` on PATH). **No decompiled output exists anywhere; no clean room was populated.** To get real decomp coverage later, the single gap is: install Ghidra (or equivalent) on a machine with disk/network for it, download the official installers there, decompile into the clean-room paths above. This is a tooling gap, recorded rather than silently downgraded — the proprietary findings in §2.6 and §2.10 are docs-based behavioral specs only, and their internals (render threading, voice allocation, scripting-API implementation) remain unobservable.

---

## 4. Synthesis — what this means for TCS (updated from pass 1)

| # | Pattern | TCS item | The takeaway (pass-2 evidence) |
|---|---|---|---|
| 1 | **One render path for realtime and export.** | MixdownExporter / stem export | LMMS (file device as sink) and Ardour (freewheel) confirmed; Zrythm adds the handover shape — export takes an offline render session, engine refuses a second ("An audio export is already in progress"), handover released on every path incl. cancel/fail. Hydrogen adds the tail rule: render until sampler idle *and* 200 silent frames. Adopt the handover + tail rule alongside the existing epoch guard. |
| 2 | **A step is a note with a flag; the voice owns its tail — and the 808 voice is a synthesis, not a copy.** | 808 voices (D7 voice-stack step 1 / B-M2) | No single candidate gives the 808 voice directly. The synthesis: LMMS Kicker DSP (sine + pitch sweep + decay + click, self-`noteOff`); Hydrogen's minimal queue + ADSR + sample shape, mute groups (hat choke), velocity layers + round-robin; Surge's fixed 64-slot pool + placement-new + age-based stealing + two-stage release + per-voice parameter copies; BespokeSynth's 16-voice pool + 50-sample fade stealing + lock-free note queue for UI→audio injection; sfizz's five-check polyphony ladder + selectable stealing + `off_by` choke groups + `one_shot` rule. FL's slide notes are the glide primitive; FL's per-step property set (velocity/release/fine pitch/Mod X/Y/shift) is the grid's missing spec. |
| 3 | **Scan out-of-process, host in-process — with a failure policy, not just a mechanism.** | B-M1 (adopt Tracktion OOP scan) | Zrythm is now the reference implementation: same JUCE primitives as APH, plus 6 s per-plugin timeout, cancel callback with coordinator relaunch, coordinator replacement on transport failure, catalog with UpToDate/NeedsScan/Blacklisted states and timestamp change detection. APH itself is the negative example — its scan loop `continue`s forever on poll timeout. Carla adds: silence-based watchdog, versioned wire protocol, hash-collision cache handling. Adopt Zrythm's policy shape onto Tracktion's scanner. |
| 4 | **Autosave writes a recovery file, never the live file.** | Autosave + quit guard | LMMS (`recover.mmp`) and Ardour (`.pending` + atomic temp+rename) confirmed; Hydrogen adds the hidden-sibling-file variant (` .<name>.autosave.h2song`, deleted on clean start); Zrythm's autosave is `#if 0`'d but its disabled design is the best "when is it safe" checklist (skip while rolling/count-in, master peak ≥ 0.0001, mid-action, no new action, modal open). Ardour's three-way quit-guard dialog is now located. |
| 5 | **−14 LUFS is a streaming preset, not a default — except on the same engine.** | Loudness (−14 LUFS default) | Ardour's default is −23, −14 only as a preset; LMMS/Hydrogen/Surge/Zrythm have no loudness at all (Zrythm: only a `NormalizeLUFS` enum). But Waveform 14.1's own default IS −14 LUFS / −1 dBTP (BS.1770-4) — same-engine precedent for TCS's −14. The export-normalize shape is now fully specified behaviorally: post-render analyse → gain to −14 under a −1 dBTP ceiling, row reads *Limited* (not Complete) when the ceiling binds. Ardour's LUFS meter internals (100 ms fragments, BS.1770-3 gating) and loudness-conform path (master volume + routing flag, no re-render) are the implementation references. |
| 6 | **RT discipline is structural, plus a debug tripwire.** | A-M2 (audio-thread allocations) | Ardour's tripwire is now fully locatable (`graph.cc:52-56,88` + `debug_rt_alloc.c:56-57`). Surge's HEAD commit is literally "Pool Twist oscillator memory so starting and ending a note doesn't allocate" — the pool pattern at synth depth. BespokeSynth's lock-free note queue is the UI→audio injection pattern; its blocking `mAudioThreadMutex` is a documented anti-pattern to avoid. LMMS's worker model (last worker inline in the audio thread) is a threading alternative. |
| 7 | **AI brain: scripting API + consent gate, not chat alone.** | AI brain (Ollama 127.0.0.1:11450) | Waveform's Assistant acts through a `wf.*` JS scripting API (macros, render, measure, fix-and-re-measure with before/after numbers); local-model mode via Ollama/LM Studio needs ≥16k context (32k+ better), Fast/Standard/Heavy Auto tiers, and small local models struggle with tool-calling. FL's Gopher adds the safety pattern Waveform lacks: per-request Approve/Deny before any project mutation, reads only what the task needs, nothing retained after the session, chores-only scope. TCS's brain should take Waveform's API shape with Gopher's consent gate. |
| 8 | **Clip/arrangement model: loop triplet + atomic range writes.** | Sequencer / clip work | Zrythm's `Clip` loop triplet (clip-start/loop-start/loop-end) with atomic `set_loop_range()`; FL's pattern-as-reusable-unit with unique-before-edit and PAT vs SONG transport, plus Track Mode as opt-in migration; LMMS's `.mmp` count-based versioning (30 upgrade methods). Second and third opinions on TCS's clip model beyond pass 1. |

**On GameForge / LAN Companion:** still nothing in any of the 12. Waveform's DAWproject import/export is the nearest analogue for a project-interchange surface (import always creates a new Edit, never merges; automation/sends/buses/Step clips do NOT travel; missing plugins silently dropped) — and it is ideas-only.

**On Spleeter vs stem export:** keep them distinct. Spleeter (MIT) is separation for VintageSampler source prep / GameForge sampling as an offline MCP sidecar; TCS stem export is mixdown from multitrack data. FL Studio's UI conflates the two in naming; the code does not.

---

## 5. Verified / assumed / untested

**Verified:** all 12 licenses read live from the LICENSE/COPYING file (or, for Carla, README + `doc/GPL.txt` + SPDX headers — no root license file exists); all 12 commits/releases recorded in §1; TCS's no-license status verified live (API license=null, /license 404, no LICENSE file in clone); all file:line cites in §2 read from live source or fetched trees; Waveform 14.1 and FL Studio 2026.2 versions/docs checked live; the no-desktop-decompiler verdict verified by searching `/opt`, `/usr/local`, `~/workspace/tools` and `which`.

**Assumed:** FL Studio's Gopher scope (no melodies/chords/presets/automation) rests on press reports, not Image-Line's own docs; Waveform's plugin-sandboxing default rests on a review anecdote only; Spleeter's "100x faster than real-time on a GPU" is a README claim, unbenchmarked here; Zrythm's scenes/clip-launcher were not read in depth.

**Untested:** sfizz's Windows/VS2022 build; BespokeSynth's VST hosting internals; Spleeter's pretrained weights license; Carla's UI-bridge spawn call site; Ardour's `kmeterdsp.h` internals and `tools/CrashReporter/` (both low value); Hydrogen's per-instrument export orchestration; Surge's oscillator internals; LMMS's per-effect DSP. One exec timeout occurred mid-pass on a fetch batch (worker E); all cited files were re-fetched successfully afterward (only unneeded `Defaults.h` was skipped). No HTTP 429 hit during this pass.

**Pass-1 caveats — closure status:** LMMS — all closed (no-LUFS by whole-tree grep, no scan cache, single-`.bak` backup shape, `Oscillator::update()`, worker-thread scheduling). Ardour — all closed except `kmeterdsp.h` internals and `tools/CrashReporter/` (low value). Carla — all four closed (QSettings path, `jackbridge_sem` wrappers, 1000 ms wait never anything else since Dec 2016, no-autosave repo-wide); one new open item (UI-bridge spawn site).

**Gaps no candidate answers:** AI-in-DAW internals (no open-source reference; Waveform/Gopher are behavioral specs only); GameForge Godot export; LAN Web Companion; loudness implementation (Ardour + Waveform behavior only); an 808-specific voice design (a synthesis is specified in §4 pattern 2, but no candidate gives it directly); **new gap — push automation render path:** LMMS automation is pull-based with a stub track-play, and Ardour's per-callback automation list was not examined — a future pass could read it if TCS wants that reference.

---

## 6. Ledger — copied / rewritten / ideas-only

| | Count | Items |
|---|---|---|
| **Copied into the repo** | 0 | Nothing. |
| **Rewritten into the repo** | 0 | Nothing. |
| **Would-be-copyable with attribution (gated)** | 2 | Spleeter (MIT) — offline sidecar only, weights license unchecked; sfizz (BSD-2-Clause) — VintageSampler embed candidate. Both gated on Glenn's license decision: TCS has no license. |
| **Ideas-only** | 10 | LMMS, Ardour, Carla, Hydrogen, Surge XT, Waveform 14.1, JUCE AudioPluginHost, Zrythm, FL Studio 2026.2, BespokeSynth. |

**Not done:**
- **No code copied.** All findings above are paraphrase/summary with upstream `file:line` cites or behavioral specs from public docs. Nothing from any candidate was copied into `~/workspace/toxic-creationz-studio` or anywhere else in the repo.
- **No decompiled output exists.** No clean room was populated (§3). Nothing was decompiled on this VM.
- **No build started.** No branches, PRs, commits, or code changes were made. No voice, scan, export, autosave, loudness, or AI-brain work was begun from these findings.
- **Awaiting Glenn's go.** Building from any of §4 — the 808 voice stack synthesis, B-M1 scan adoption (Zrythm policy shape), autosave separation, loudness documentation/normalization, the RT tripwire, the AI-brain consent gate — is gated on Glenn's decision, per the standing rule that research/planning is not authorization to modify code. Two decisions sit upstream of any copy: (1) TCS's own license — the repo currently has none; (2) Ghidra (or equivalent) on a machine with disk/network, if real decomp coverage of Waveform/FL Studio is wanted later.

*Research notes: `~/workspace/rea-scratch/rea-pass2-lmms-ardour.md`, `~/workspace/rea-scratch/rea-pass2-carla-hydrogen-surge.md` (44 KB), `~/workspace/rea-scratch/rea-pass2-waveform-flstudio.md`, `~/workspace/rea-scratch/rea-pass2-jucerehost-zrythm-spleeter.md`, `~/workspace/rea-scratch/rea-pass2-bespoke-sfizz.md` (30 KB); fetched upstream sources under `~/workspace/rea-scratch/lmms-full/`, `~/workspace/rea-scratch/ardour-full/` for line verification.*
