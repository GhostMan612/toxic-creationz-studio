# Spec 3 — Pedalboard Chain Contract

> Clean-room behavioral spec. Docs only — no code, no copies.
> TCS has NO license. This spec paraphrases upstream behavior with
> file:line cites and NEVER reproduces upstream source text.
> pedalboard is GPL-3.0; its native code cannot be linked into TCS's
> JUCE 9 tree as-is. Transfer here is ideas-only, not code.
> B-M1 (out-of-process VST scan) is out of scope — already built and
> merged as TCS #68; it is not re-specced here.

## Purpose

Define the contract for an effects chain in Toxic Creationz Studio
(TCS): what an effect in the chain must provide (prepare / process /
reset, plus a latency hint), how a chain composes effects and blends
wet/dry, how external (VST3/AU) plugins are hosted, and where the
chain runs — in the DAW's live effects chain, on the rack faceplates,
or offline in the MCP sidecar for batch work.

The upstream precedent is Spotify's pedalboard: a JUCE-core Python
effects library whose per-effect contract is the same shape as a JUCE
`AudioProcessor`, whose chain composes that contract, and whose
external-plugin hosting shows both what works (in-process VST3/AU via
a patched JUCE format) and what does not transfer to TCS (JUCE 6 core
vs TCS's JUCE 9.0.5, and a Python-sidecar allocation pattern that is
unsafe on a real-time audio thread).

## Upstream evidence

All cites are paraphrase only, from REA pass 3 §2.3, spotify/pedalboard
@ `ef2aa99c` (GPL-3.0, LICENSE blob `f288702d`). A sample was
spot-checked live via the GitHub API during this distill (see Evidence
gaps).

### The 25-effect set and the chain

- **Built-in effects** — `pedalboard/plugins/`: AddLatency,
  Bitcrush, BrickwallLimiter, Chain, Chorus, Clipping, Compressor,
  Convolution, Delay, Distortion, GSMFullRateCompressor, Gain,
  HighpassFilter, IIRFilters, Invert, LadderFilter, Limiter,
  LowpassFilter, MP3Compressor, Mix, NoiseGate, Phaser, PitchShift,
  Reverb. (Count note: the task brief says 25 effects; the live tree
  at `ef2aa99c` lists 24 header files under `pedalboard/plugins/` —
  see Evidence gaps.)
- **Chain composes effects; Mix blends wet/dry.** `Chain` is itself
  an effect in the same list: a chain is a list of effects run in
  order, and `Mix` is the wet/dry blend control for a chain or an
  effect. Nesting is therefore uniform — a chain of chains behaves
  like a chain.
- **Per-effect contract is prepare / process / reset, plus a latency
  hint.** Every effect exposes the same lifecycle: prepare for a
  sample rate and block size, process a block, reset its state, and
  report how much latency it introduces. This is the same shape as a
  JUCE `AudioProcessor`, because the core of pedalboard IS JUCE.

### Rubber Band base class — the latency and allocation lessons

- **`RubberbandPlugin.h` is the base class for all Rubber
  Band-derived plugins.** Its prepare step recreates the
  RubberBandStretcher with real-time processing, no threading,
  channels-together, and high-quality pitch options
  (`OptionProcessRealTime | OptionThreadingNever |
  OptionChannelsTogether | OptionPitchHighQuality`, `:38-41`) and
  caps the process size at the host's maximum block size
  (`setMaxProcessSize(spec.maximumBlockSize)`, `:44`).
- Its process step allocates the channel-pointer arrays with stack
  allocation on every block (`alloca`, `:64-65`) — an allocation on
  every block. That is an A-M2-relevant observation: it is fine in
  the Python sidecar, where the audio thread is not real-time
  critical in the same way, and it is NOT a pattern for TCS's audio
  thread, where per-block allocation is forbidden.
- Its sample flow pushes input into the stretcher, pulls at most what
  fits the output block, and right-aligns with silence when the
  stretcher underfills — i.e. the plugin owns the underfill policy
  (silence), it does not leave the tail undefined.
- Its latency hint returns the stretcher's required priming samples
  plus its own latency plus the maximum block size
  (`getLatencyHint()` = `getSamplesRequired() + getLatency() +
  maximumBlockSize`, `:86-92`) — latency accounting that includes
  the stretcher's own priming requirement, not just its steady-state
  delay.
- **`PitchShift`** derives from this base (`PrimeWithSilence<RubberbandPlugin>`,
  `:31`), spans ±6 octaves (`MIN`/`MAX_SEMITONES`, `:36-37`), and
  computes its scale factor as 2 to the power of semitones over 12
  (`getScaleFactor() = pow(2, semitones/12)`, `:39`).

### VST3/AU hosting from Python (in-process, patched JUCE format)

- **`ExternalPlugin.h`** (82,813 bytes per REA; 82,819 bytes per the
  live contents API at `ef2aa99c` — see Evidence gaps) hosts
  external plugins in-process from Python, via a patched JUCE
  format.
- **VST3** goes through `juce::PatchedVST3PluginFormat`
  (`juce_overrides/juce_PatchedVST3PluginFormat.h`, `:32`, `:174`,
  `:534`); **AU** goes through `juce::AudioUnitPluginFormat`.
  Plugin descriptions are scanned per file (`scanPluginDescriptions`,
  `:312`).
- **AUv3 cannot scan synchronously**, so the scan pumps the message
  thread until the scan completes (`:336-345`) — a host must budget
  for an asynchronous scan with a message-thread pump, not a plain
  blocking call.
- **`ExternalPlugin` class** (`:520`) with `prepareToPlay` (`:929`),
  `processBlock` (`:953`), and state save/restore (`:726`, `:788`) —
  the same prepare/process/state lifecycle as the built-in effects,
  extended to hosted plugins.
- **"Audio Unit plugins are only supported on macOS"** (`:1863`) —
  AU hosting is platform-gated by definition; a Windows-targeted host
  does not get AU.

### Two operational details

- **`pedalboard/__init__.py` preloads NumPy** because pybind11's
  lazy import "can sometimes (!) cause a deadlock on the GIL if
  multiple threads are attempting it simultaneously". The lesson for
  TCS: a native module loaded lazily from multiple threads can
  deadlock; preload eagerly on one thread before any worker threads
  start.
- **Windows redist failure mode.** On Windows a failed native load
  raises an `ImportError` whose hint is "try installing the Microsoft
  Visual C++ Redistributable" — the same clean-PC redist problem as
  TCS's packaged ZIP (D1/D2). A clean PC without the redist gets a
  confusing native-load failure, not a clean error message.

### JUCE version mismatch — ideas-only transfer

- pedalboard's NOTICE says the core is **JUCE 6 (GPLv3)**; TCS pins
  **JUCE 9.0.5 (AGPL-3.0-only)**. pedalboard's native code cannot be
  linked into TCS's JUCE 9 tree as-is. Transfer is ideas-only, not
  code. No pedalboard source — native or Python — is copied into TCS
  by this spec or by any work following it.

## Exact TCS mapping

Verified live against TCS main `b2ecea0c` via the GitHub API tree
(`repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1`,
252 entries). All paths below exist on that SHA.

| Spec element | TCS path (main b2ecea0c) |
|---|---|
| Rack faceplates | `src/HardwareRackPlugins.h`, `src/HardwarePluginEditors.cpp`, `src/HardwarePluginEditors.h` |
| Rack component (UI) | `src/ModularRackComponent.cpp`, `src/ModularRackComponent.h` |
| In-DAW effects chain (guitar-pedal / CV / vocal / sidechain plugins) | `src/GuitarPedalPlugins.h`, `src/CvRackPlugins.h`, `src/VocalChannelPlugin.h`, `src/VocalPitchTunerPlugins.h`, `src/SidechainCompressorPlugin.h`, `src/RpgSoundboardPlugin.cpp`, `src/RpgSoundboardPlugin.h` |
| Plugin presets / links | `src/PluginPresetManager.cpp`, `src/PluginPresetManager.h`, `src/PluginLinksComponent.cpp`, `src/PluginLinksComponent.h`, `docs/PLUGIN_LINKS.md` |
| MCP sidecar — offline / batch effects | `mcp/ai_audio_worker.py` (with `mcp/daw_mcp_server.py`, `mcp/tcs_audio_caps.py`) |
| In-DAW plugin window | `src/StudioPluginWindow.h` |

Behavioral rules this spec states (paraphrase of the pedalboard
precedent, mapped onto the TCS paths above):

1. **One per-effect contract everywhere.** Every effect in the
   in-DAW chain, on a rack faceplate, and in the MCP sidecar exposes
   the same lifecycle: prepare (sample rate, block size), process
   (one block), reset, and a latency hint. The contract is the same
   shape as a JUCE `AudioProcessor` — because the TCS app is JUCE 9,
   the contract should be stated in JUCE terms, not pedalboard terms.
2. **Chains compose uniformly; Mix blends wet/dry.** A chain is a
   list of effects run in order; a chain is itself usable as an
   effect in a larger chain; a Mix control blends wet/dry at any
   level. Nesting does not change the contract.
3. **Latency is accounted, including priming.** Every effect's
   latency hint must include any priming requirement of its internal
   processing (the Rubber Band lesson: required samples + own
   latency + maximum block size), so the chain's total latency is
   the sum of honest per-effect hints and delay compensation stays
   correct.
4. **No per-block allocation on the audio thread.** The pedalboard
   `alloca`-per-block pattern is acceptable in the Python MCP
   sidecar (offline/batch) and is NOT a pattern for the in-DAW live
   chain. Any effect whose process step allocates must do so in the
   sidecar only, or pre-allocate in prepare.
5. **Underfill is owned, not undefined.** When an effect cannot fill
   an output block (e.g. a time-based process still priming), it
   fills the remainder with silence — the tail is never left
   undefined.
6. **External plugins follow the same lifecycle.** A hosted VST3
   (and, on macOS only, AU) plugin is wrapped so it exposes the same
   prepare / process / reset / latency-hint / state save-restore
   contract as a built-in effect. AU hosting is macOS-only; TCS is
   Windows-targeted, so AU is out of scope for the Windows build.
   VST scanning in TCS is out-of-process (B-M1, already built as
   #68) — this spec does not re-spec the scan.
7. **Native modules load eagerly, once.** Following the NumPy
   preload lesson: any native module the MCP sidecar or the app
   loads lazily must instead be loaded eagerly on a single thread
   before worker threads start, so a multi-threaded lazy load
   cannot deadlock.
8. **Clean-PC redist failure must be a clean error.** Following the
   pedalboard Windows `ImportError` lesson: if the packaged TCS ZIP
   (or the sidecar) fails to load native code on a clean PC, the
   failure must name the missing Visual C++ Redistributable —
   which redist route is installed is Glenn's call (D1/D2, below),
   but the error message must not be a bare native-load failure.

### CLOSED — PitchShift / time-stretch path (not a decision to revisit)

- **Rubber Band was explicitly ruled out for TCS fold-in.** Do not
  re-propose it.
- **SoundTouch (LGPL-2.1, statically linked) is already in-tree**
  as TCS's time-stretch path. The PitchShift/time-stretch question
  is settled: SoundTouch in-tree, Rubber Band out. This is recorded
  as closed, not as an open decision.

## Acceptance criteria

- [ ] Every effect in the in-DAW chain (`src/GuitarPedalPlugins.h`,
      `src/CvRackPlugins.h`, `src/VocalChannelPlugin.h`,
      `src/VocalPitchTunerPlugins.h`, `src/SidechainCompressorPlugin.h`)
      and on the rack faceplates (`src/HardwareRackPlugins.h`,
      `src/HardwarePluginEditors.*`) exposes prepare / process /
      reset plus a latency hint, in JUCE `AudioProcessor` shape.
- [ ] A chain of effects composes uniformly (a chain usable as an
      effect), with a Mix wet/dry blend at any level.
- [ ] Each effect's latency hint includes its priming requirement;
      chain total latency is the sum of per-effect hints.
- [ ] No per-block allocation on the live audio thread; any
      per-block allocation is confined to the MCP sidecar
      (`mcp/ai_audio_worker.py`) offline/batch path.
- [ ] Underfilled output blocks are filled with silence by the
      effect, never left undefined.
- [ ] Hosted VST3 plugins expose the same lifecycle + state
      save/restore as built-in effects; AU is macOS-only and out of
      scope for the Windows build; VST scanning stays out-of-process
      (B-M1 / #68, not re-specced).
- [ ] Native modules load eagerly on one thread before workers
      start (no multi-threaded lazy-load deadlock).
- [ ] A clean-PC native-load failure names the missing Visual C++
      Redistributable instead of failing bare.
- [ ] No pedalboard source (native or Python) is copied into TCS;
      no Rubber Band code is folded in; SoundTouch remains the
      in-tree time-stretch path.

## Verification commands

Laptop-gated (Windows-only / VS2022 build) — run on Glenn's laptop,
not this VM:

```powershell
# Build TCS (Windows, VS2022) — exact build command per repo README,
# then run the plugin/rack test suite and load the rack faceplates
# (src/HardwareRackPlugins.h / src/ModularRackComponent.*) in the app.
# (No VM-runnable verification exists for the C++/JUCE app paths.)
```

VM-runnable (docs / mapping checks only):

```bash
# Confirm the mapped TCS paths still exist on main
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E '^(src/(HardwareRackPlugins\.h|HardwarePluginEditors\.(cpp|h)|ModularRackComponent\.(cpp|h)|GuitarPedalPlugins\.h|CvRackPlugins\.h|VocalChannelPlugin\.h|VocalPitchTunerPlugins\.h|SidechainCompressorPlugin\.h|PluginPresetManager\.(cpp|h)|PluginLinksComponent\.(cpp|h)|StudioPluginWindow\.h)|mcp/ai_audio_worker\.py|docs/PLUGIN_LINKS\.md)$'
# Confirm the pedalboard effect set still counts 24 headers at ef2aa99c
gh api "repos/spotify/pedalboard/git/trees/ef2aa99c?recursive=1" \
  --jq '[.tree[].path | select(test("^pedalboard/plugins/[^/]+\\.h$"))] | length'
```

## Decisions still Glenn's

- **D1/D2 — redist route.** Which Visual C++ Redistributable route
  the packaged TCS ZIP takes (bundle it, download it, or document
  it) is Glenn's call. This spec records the clean-PC failure mode
  and the requirement for a clean error message; it does not decide
  the route.
- **TCS license.** TCS has no license on file. Nothing in this spec
  names one, and the license decision is Glenn's alone.
- **WO-040+ pick.** Any WO-040-or-later work-order pick that would
  follow from this chain contract is Glenn's call, not this spec's.
- **dBTP pin (−1.0 vs −1.5).** Not applicable to this spec's chain
  contract; it belongs to Spec 2 (loudness apply rules) and is
  Glenn's call there.

## Evidence gaps

- **Effect count: 24, not 25.** The live tree at `ef2aa99c` lists
  24 header files under `pedalboard/plugins/` (verified by API
  query during this distill). The brief's "25 built-in effects"
  counts one more than the live file list — the 25th may be a
  Python-side effect, a sub-directory effect, or a miscount in REA
  pass 3. The spec lists the 24 verified headers; the discrepancy
  should be resolved before the list is treated as exhaustive.
- **ExternalPlugin.h size: 82,819 vs 82,813 bytes.** The live
  contents API at `ef2aa99c` reports 82,819 bytes; REA pass 3
  cites 82,813. Six bytes apart — likely a size-vs-content-length
  difference, not a different file, but it was not chased down.
- **Line numbers carried, not re-read.** `RubberbandPlugin.h`
  (`:38-41`, `:44`, `:64-65`, `:86-92`), PitchShift (`:31`,
  `:36-37`, `:39`), and `ExternalPlugin.h` (`:32`, `:174`, `:312`,
  `:336-345`, `:520`, `:726`, `:788`, `:929`, `:953`, `:1863`) line
  cites come from REA pass 3 and were NOT re-read line-by-line in
  this pass; file presence at `ef2aa99c` was confirmed live
  (`RubberbandPlugin.h` 4,535 bytes, `ExternalPlugin.h` present).
  Re-check exact lines before implementing against them.
