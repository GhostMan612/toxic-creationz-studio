# Spec 1 — 808 Voice Stack

> Clean-room behavioral spec. Docs only — no code, no copies.
> TCS has NO license. This spec paraphrases upstream behavior with
> file:line cites and NEVER reproduces upstream source text.
> B-M1 (out-of-process VST scan) is out of scope — already built and
> merged as TCS #68; it is not re-specced here.

## Purpose

Define the complete 808 voice stack for Toxic Creationz Studio (TCS):
a polyphonic drum-voice engine driven by the existing 6-row × 16-step
sequencer grid, so that a step pattern becomes audible drum voices
(kick, snare, hats, toms) with per-note shaping, voice stealing,
choke groups, and sample-accurate timing — under the A-M2 allocation
discipline (no allocation on the audio thread, ever).

Today TCS has zero synth voices: the grid exists and writes MIDI into
a clip, but nothing synthesises a drum sound from it. This spec states
that the voice engine is new code, proposes the new file paths, and
maps the grid → voice interface. It draws the design from seven
upstream precedents that agree on the shape (fixed pool, stealing,
per-note shaping) and disagree on the details (pool size, stealing
rule, per-voice vs shared filters, SIMD); every divergence is left
as Glenn's call at the end.

## Upstream evidence

All cites are paraphrase only. Upstream SHAs were given by REA pass 2
§2/§4 and pass 3 §2.4; a sample was spot-checked live via the GitHub
API during this distill (see Evidence gaps).

### LMMS @ dc2b71ed — the 808 kick shape + per-note filter

- **Kicker DSP** — the kick voice is a sine oscillator with a pitch
  sweep, an amplitude decay, and a short click transient at the
  attack. The voice ends itself (self-noteOff): the decay, not an
  external note-off, decides when the voice is done.
- **Per-note filter** — each note carries its own filter shaping,
  applied in `InstrumentSoundShaping::processAudioBuffer`
  (`src/core/InstrumentSoundShaping.cpp:108-175`). Filtering is a
  per-note property, not a shared bus effect.
- **Automation is a stub** — `AutomationTrack::play()` returns false
  (`src/tracks/AutomationTrack.cpp:42-45`). LMMS automation does not
  play back here; TCS must not assume an upstream automation model
  exists to copy. Any per-step parameter motion in TCS is new design
  (see the FL Studio per-step properties below).

### Hydrogen @ 857cab6 — minimal voice shape, stealing, choke

- **Minimal voice shape** — voices live in a playing-notes queue and
  move through three stages: note-on, per-block handling, and render
  (`m_playingNotesQueue` plus `noteOn` / `handleNote` / `renderNote`
  in `src/core/Sampler.{h,cpp}`). A voice is a queued note with a
  render step, nothing more.
- **Voice stealing = drop oldest past a cap** — when the playing-note
  count passes a configurable maximum, the oldest voice is dropped
  (`Preferences::m_nMaxNotes`, `Sampler.cpp:113-130`). Stealing is a
  count cap with oldest-first eviction, not a priority contest.
- **Mute groups with drumkit-order tie-break** — notes in the same
  mute group choke each other, and when two notes in a group compete
  the drumkit order breaks the tie (`Sampler.cpp:351-391`). This is
  the open/closed-hat choke: the open hat is silenced when the
  closed hat triggers.
- **Velocity layers + round-robin** — a note selects a velocity layer
  from its velocity, and repeated hits cycle through alternate
  samples in that layer (`Sampler.cpp:892-913`). Same velocity, same
  layer; same layer, alternating sample — the anti-machine-gun rule.
- **Pattern = multimap of tick → note** — a pattern stores notes
  keyed by tick in a multimap (`Pattern.h:66-70`). Several notes may
  share one tick; ordering within a tick is insertion order.

### Surge XT @ 68356bc — fixed pool, local parameter copy, two-stage release

- **Fixed 64-slot pool + placement-new** — voices live in a fixed
  array with a parallel in-use table, constructed in place rather
  than heap-allocated per note (`voices_array` / `voices_usedby`,
  `SurgeSynthesizer.h:201-203`, `globals.h:63`). The pool size is a
  compile-time constant; allocation never happens at note time.
- **Free-slot scan** — `getUnusedVoice` scans the in-use table for a
  free slot. No free slot means stealing, never allocation.
- **Voice owns a local parameter copy** — a voice copies the
  parameters it needs at trigger time; modulation writes to the
  voice's copy and never touches the shared patch
  (`SurgeVoice.cpp:1289+`). The patch is read-only during playback;
  a voice cannot corrupt another voice's sound by modulating.
- **Two-stage release** — a normal release runs the ADSR release
  stage (`release()`), while a stolen voice gets a fast fade instead
  (`uber_release()`). Stealing is a different, shorter release, not
  an instant cut — stolen voices fade out instead of clicking.
- **Stealing picks max age** — the steal victim is the oldest voice,
  gated by a condition, else the oldest voice already in release
  (`SurgeSynthesizer.cpp:540-613,634-652`). Age is the steal metric;
  release-stage voices are preferred victims.
- **Filters shared per scene in SIMD quads** — filters are not
  per-voice: four voices share one filter processed as a SIMD quad
  (`ProcessQuadFB`, `SurgeSynthesizer.cpp:5130-5147`). The filter
  count scales with scenes, not with voices. This is the opposite
  pole from LMMS's per-note filter — the spec records both and does
  not choose.

### BespokeSynth @ 0f9d5217 — small pool, faded stealing, lock-free queue

- **16-voice pool** — the pool holds 16 voices
  (`kNumVoices = 16`, `Source/SynthGlobals.h:89`). Small and fixed.
- **Round-robin allocation, oldest-voice stealing** — allocation
  walks round-robin from the last used voice; when the pool is full
  the oldest voice is stolen (`Source/PolyphonyMgr.cpp:58,69-81`).
- **Stolen voices fade over a dedicated ring buffer** — a stolen
  voice is not cut: it fades out over a 50-sample ring buffer
  (`PolyphonyMgr.h:35`, `PolyphonyMgr.cpp:94-100`). The fade buffer
  is a separate, fixed-size structure, not part of the voice.
- **Lock-free note queue** — note events cross from the UI/message
  side to the audio side through a lock-free single-producer /
  single-consumer queue (`NoteOutputQueue` uses moodycamel
  `ReaderWriterQueue`, `Source/NoteOutputQueue.h:49`), drained at
  the top of the audio callback (`Source/ModularSynth.cpp:2511`).
  The audio thread never waits on the message thread for notes.
- **ANTI-PATTERN — do not copy** — `AudioOut` takes a blocking
  mutex on the audio thread (`mAudioThreadMutex`,
  `ModularSynth.cpp:2504`). A blocking lock in the audio callback
  violates A-M2 and can stall the audio thread indefinitely. TCS
  must use the lock-free queue half of this design and reject the
  mutex half.

### sfizz @ f5c6e29f (develop branch) — C API, polyphony ladder, stealing choice

- **C API surface** — the public entry points are create, load,
  note-on, and render: `sfizz_create_synth` (`:92`),
  `sfizz_load_file` (`:127`), delay-stamped `sfizz_send_note_on`
  (`:350`), and `sfizz_render_block` (`:727`) in `src/sfizz.h`.
  Note-on carries a delay stamp, so events are scheduled inside a
  block rather than only at block boundaries.
- **Five-check polyphony ladder, in order** — a new note is checked
  against five limits in a fixed order: note, then region, then
  group, then set, then engine
  (`src/sfizz/VoiceManager.cpp:147-154`). Each level can refuse or
  steal before the next level is consulted.
- **Three selectable stealing algorithms** — First, Oldest, and
  EnvelopeAndAge (`src/sfizz/VoiceStealing.h`). Stealing is a
  policy, not a hardcoded rule; the engine offers the choice.
- **Pool pre-allocated with overflow headroom** — the voice pool is
  pre-allocated with room above the default: default 64, maximum 256
  (`src/sfizz/Config.h:37-38`). The default is the normal cap; the
  headroom exists so a burst does not force an allocation.
- **off_by choke groups** — regions declare which group chokes them
  (`off_by`, `Synth.cpp:1318-1328`). Same shape as Hydrogen's mute
  groups, declared per region rather than per drumkit.
- **one_shot regions ignore note-off** — a region flagged one-shot
  plays to completion regardless of note-off (`Voice.cpp:638`).
  This is the LMMS self-noteOff idea in sample form: the voice's
  own length, not the key, ends it.
- **Samples preload async** — samples load on background threads
  and rendering waits for the preload to finish via a freewheel wait
  (`Synth.cpp:1117-1118`). Loading never blocks the audio thread;
  the render side waits, once, for the background load.

### FL Studio 2026.2 (26.2.0.5858) — slide notes + per-step properties

- **Slide notes = per-note ramps** — a slide note is a pitch,
  volume, and pan ramp applied over one note's duration. It is the
  glide primitive: continuous per-note motion, not a global
  pitch-bend.
- **Per-step property set** — each step carries its own velocity,
  release velocity, fine pitch, Mod X/Y (filter cutoff and
  resonance), and shift (delaying the step's start by up to one
  step). A step is a note plus its own shaping, not just on/off.
- **Patterns to 512 steps** — patterns hold up to 512 steps. The
  16-step TCS grid is a window onto a longer pattern, not a hard
  ceiling on pattern length.

### Vital @ 636ca0ef — five-state key machine, sample-accurate events

- **Five-state key machine** — a voice is always in exactly one of
  five states: triggering, held, sustained, released, or dead
  (`kTriggering` / `kHeld` / `kSustained` / `kReleased` / `kDead`,
  `src/synthesis/framework/voice_handler.h:55`). State, not a
  boolean playing flag, decides what a voice does next.
- **Sample-accurate events** — note, aftertouch, and slide events
  carry a sample offset inside the block (`event_sample_` /
  `aftertouch_sample_` / `slide_sample_`), and events are shifted
  across block boundaries when a block ends mid-event. Timing is
  sample-accurate, not block-quantised.
- **Five stealing priorities + override** — stealing can prefer
  newest, oldest, highest, lowest, or round-robin
  (`:265-269`), and a voice override can force kill or steal
  (`kKill` / `kSteal`, `:259-260`). Priority and override are
  separate knobs.
- **Voice grab API** — three entry points: grab a voice, grab a free
  voice, or find a voice to kill (`grabVoice` / `grabFreeVoice` /
  `getVoiceToKill`, `:418-422`). Allocation, free lookup, and victim
  selection are three separate operations.
- **Pre-allocated circular queues** — free voices and active voices
  live in pre-allocated circular queues (`free_voices_` /
  `active_voices_`, `:480`). No allocation at note time; the queues
  are the pool.
- **SIMD by construction** — voices process in SIMD lanes
  (SSE2/NEON poly_float lanes); AVX2 is explicitly unsupported and
  compilation REQUIRES SIMD. SIMD is not an optimisation pass here;
  it is a build requirement with a portability cost.
- **LineMaps** — note, velocity, aftertouch, slide, lift, mod-wheel,
  and pitch-wheel are remapped through line maps
  (`src/synthesis/modules/synth_voice_handler.h:107-111`). Input
  values pass through a remapping stage before they reach a voice.
- **Dead-modulation pruning** — modulation sources that feed nothing
  are disabled (`disableUnnecessaryModSources`, `:53`). A voice
  does no work for modulation that has no destination.

## Exact TCS mapping

Verified against live main `b2ecea0c` via the GitHub API tree
(`git/trees/b2ecea0c?recursive=1`) during this distill. All paths
below exist on that SHA unless marked PROPOSED (new code).

### What exists today

- `src/StepSequencerComponent.h` / `src/StepSequencerComponent.cpp`
  — the grid. 6 rows × 16 steps (`numRows = 6`, `numSteps = 16`),
  row pitches `{ 36, 38, 42, 46, 45, 48 }` with row names Kick,
  Snare, CHat, OHat, LoTom, MidTom, a per-cell velocity table, a
  swing slider, and Clear / Write-to-Clip buttons. The header
  comment (WO-037) states the dock writes cleanly into
  `te::MidiClip` sequences through `midi.write_step_pattern`.
  The grid is MIDI-only: it produces clip data, not sound.
- `src/MainComponent.h` / `src/MainComponent.cpp` — the host
  component the sequencer dock lives in; the voice engine's UI
  (voice count, choke indicator) attaches here or in the dock.
- `src/MixdownExporter.h` / `src/MixdownExporter.cpp` — the render
  path the voice engine must be audible through. A voice that only
  plays live and never renders is half a feature; see Spec 8 for
  the render handover. The exporter drives
  `te::Renderer::RenderTask` (renderToFile is NOT the render call).
- `src/LoudnessMeter.h` — the K-weighted loudness meter; the voice
  stack's output level is measured here, not by ear. (Loudness
  apply rules are Spec 2; the dBTP ceiling is Spec 8.)
- `src/PianoRollComponent.h` / `src/PianoRollComponent.cpp` —
  the neighbouring MIDI editor; the voice engine must not
  duplicate its note model. The step grid is the drum-voice
  input; the piano roll is the melodic input.

### What is new (PROPOSED paths — do not exist on main b2ecea0c)

- `src/Voice808Engine.h` / `src/Voice808Engine.cpp` — the voice
  engine itself: pool, allocation, stealing, choke groups, and the
  render callback that mixes voices into the Tracktion graph.
  Owns the pool; owns no UI.
- `src/Voice808Pool.h` — the fixed voice pool (Surge/Vital shape):
  pre-allocated voice slots, free/active circular queues, no
  audio-thread allocation. Size is a compile-time constant;
  the value is Glenn's call (see Decisions).
- `src/DrumVoice.h` / `src/DrumVoice.cpp` — one voice: sine +
  pitch sweep + decay + click for the kick (LMMS shape), per-note
  filter (LMMS shape), one-shot self-ending (LMMS/sfizz shape),
  five-state key machine (Vital shape), sample-accurate event
  offsets (Vital shape).
- `src/StepVoiceRouter.h` / `src/StepVoiceRouter.cpp` — the
  grid → voice interface: translates a step (row, step, velocity,
  swing-shifted start, per-step properties) into a voice trigger
  with a sample-accurate delay stamp (sfizz shape). Lives between
  `StepSequencerComponent` and `Voice808Engine`.
- `src/VoiceStealingPolicy.h` — the stealing policy as a separate
  knob (sfizz/Vital shape): oldest, newest, highest, lowest,
  round-robin, envelope-and-age. Default is Glenn's call.
- `src/NoteEventQueue.h` — the lock-free note queue (Bespoke
  shape, moodycamel-style single-producer/single-consumer):
  message thread enqueues, audio thread drains at the top of the
  callback. No mutex on the audio path — the Bespoke blocking
  mutex is explicitly excluded.

### Grid → voice interface (the contract)

1. The grid stays the source of truth for the pattern: 6 rows,
   16 steps per bar, per-cell velocity, swing. The router reads
   the grid; it does not own a second copy of the pattern.
2. A triggered step becomes a note event with: row pitch (36/38/
   42/46/45/48), velocity, swing-shifted start (delay up to one
   step — FL shift shape), and per-step properties where the grid
   grows them (fine pitch, filter cutoff/resonance — FL Mod X/Y
   shape). Per-step properties the grid does not yet have are
   future work, not silent defaults.
3. Events cross to the audio thread only through the lock-free
   queue, drained at the top of the audio callback (Bespoke
   shape). No direct UI → voice call on the audio thread.
4. The open hat (row OHat, pitch 46) and closed hat (row CHat,
   pitch 42) form one choke group (Hydrogen/sfizz shape): a
   closed-hat trigger silences a ringing open hat with a fast
   fade, never an instant cut (Surge `uber_release` / Bespoke
   50-sample-fade shape).
5. Voices are one-shot by default (LMMS self-noteOff / sfizz
   one_shot shape): the voice's decay ends it. Note-off ends a
   voice only where a voice type declares itself gated.
6. The voice engine renders into the same Tracktion graph the
   mixdown exporter renders (Spec 8), so live playback and
   exported audio hear the same voices.

### A-M2 allocation discipline (binding on this build)

- The pool is pre-allocated before playback starts (Surge/Vital/
  sfizz shape). No `new`, no container growth, no string work on
  the audio thread.
- Stealing never allocates: the victim's slot is reused in place
  (placement-new shape, Surge).
- Dead-modulation pruning (Vital shape): a voice computes only
  the modulation its destinations need.
- The Bespoke blocking audio-thread mutex is forbidden in this
  engine. Any design review that finds a lock on the audio path
  fails the review.

## Acceptance criteria

1. A 16-step pattern on the existing grid plays all six rows
   audibly, with the correct row pitch per row, and the same
   pattern renders identically through `MixdownExporter`
   (live == render, within floating-point tolerance).
2. Voice pool is fixed-size and pre-allocated: starting playback,
   triggering every step, and stealing under overload perform zero
   audio-thread allocations (verified by the allocation tripwire
   in the Verification commands, not by inspection).
3. Stealing is audible as a fast fade, never a click or a cut:
   triggering past the pool cap steals the policy-selected victim
   and the victim fades out over a bounded number of samples.
4. Open/closed-hat choke: triggering CHat while OHat is ringing
   silences the open hat within one block; triggering OHat while
   CHat is ringing does not silence the closed hat (choke is
   directional by group declaration, as in Hydrogen/sfizz).
5. One-shot voices end themselves: a kick triggered with no
   note-off stops sounding after its decay, and its slot returns
   to the free queue without any message-thread action.
6. Per-step velocity changes the voice's level; per-step fine
   pitch (when the grid grows it) changes the voice's pitch; no
   per-step property leaks into another step's voice (Surge local
   parameter copy shape — a voice's modulation never touches the
   shared patch or another voice).
7. Sample-accurate timing: a swing-shifted step starts at its
   shifted sample offset inside the block, not at the next block
   boundary (Vital/sfizz delay-stamp shape).
8. No blocking lock on the audio path: the note queue is lock-free
   and the audio callback never waits on the message thread.
9. No upstream source text appears in the TCS tree: the engine is
   a clean-room paraphrase of the behaviors above, with attribution
   in docs only.
10. B-M1 is untouched by this spec: no VST-scan code is added,
    moved, or re-specified here.

## Verification commands

Labelled: commands that need Windows/VS2022 are laptop-gated and
cannot run on this VM. Commands that run on the VM are marked VM.

```text
# VM — confirm the grid and render paths this spec maps onto exist on main b2ecea0c
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E 'StepSequencerComponent|MixdownExporter|LoudnessMeter'

# VM — confirm the proposed paths do NOT already exist (they must be new files)
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E 'Voice808|DrumVoice|StepVoiceRouter|VoiceStealing|NoteEventQueue' \
  || echo "proposed paths clear"

# LAPTOP-GATED (Windows/VS2022) — build TCS with the voice engine
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release

# LAPTOP-GATED — run the TCS test suite, including the new voice-stack tests
# (pool cap, stealing fade, choke direction, one-shot self-end, sample offsets)
ctest --test-dir build -C Release --output-on-failure

# LAPTOP-GATED — allocation tripwire: run the voice engine under a debug
# allocator hook / allocation counter and trigger every step at full density;
# assert zero audio-thread allocations during playback (A-M2)

# LAPTOP-GATED — live-vs-render parity: render the 16-step demo pattern via
# MixdownExporter and compare against a live capture of the same pattern;
# assert identical voice triggering (sample offsets, choke events, steal events)

# LAPTOP-GATED — choke/steal audibility check: render a pattern that triggers
# OHat then CHat one step later, and a pattern that overflows the pool cap;
# assert no full-scale transient (click) at the choke/steal point in the render
```

## Decisions still Glenn's

- **WO-040+ pick gates the build.** Nothing in this spec is
  authorised to be built until Glenn picks the WO-040+ work order
  that carries it. This spec is a design document, not a build
  order.
- **TCS license.** TCS has no license. No license is named for TCS
  in this spec. The license decision gates any embedding of
  third-party code — in particular, any sfizz embed (sfizz is
  BSD-2-Clause and would be copyable with attribution *if* TCS
  had a compatible license posture; that is a decision, not a
  fact in this spec). Until Glenn decides, the voice engine is
  clean-room paraphrase only.
- **SIMD-by-construction is a cost decision, recorded not made.**
  Vital requires SIMD to compile; Surge processes filters in SIMD
  quads. Adopting either shape makes SIMD a build requirement for
  TCS with a portability cost (NEON/SSE2 paths, no AVX2 in the
  Vital shape). Whether TCS pays that cost, and on which
  platforms, is Glenn's call.
- **Pool size and stealing policy.** Surge uses 64 slots,
  Bespoke 16, sfizz defaults 64 with a 256 max. The TCS pool size
  and the default stealing policy (oldest / newest / highest /
  lowest / round-robin / envelope-and-age) are not chosen here.
- **Per-voice vs shared filters.** LMMS filters per note; Surge
  shares one filter per scene across four voices. Which shape TCS
  takes is not chosen here.
- **dBTP pin — not decided here.** The true-peak ceiling for
  exported audio belongs to Spec 8 (render/export handover) and
  Spec 2 (loudness apply rules); this spec decides nothing about
  it.
- **D7 elections — not decided here.** No D7 election is made or
  implied by this spec.
