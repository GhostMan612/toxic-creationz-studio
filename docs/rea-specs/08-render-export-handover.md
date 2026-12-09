# Spec 8 — Render / Export Handover + Tail Rule

> Clean-room behavioral spec. Docs only — no code, no copies.
> TCS has NO license. This spec paraphrases upstream behavior with
> file:line cites and NEVER reproduces upstream source text.
> B-M1 (out-of-process VST scan) is out of scope — already built and
> merged as TCS #68; it is not re-specced here.

## Purpose

Define how Toxic Creationz Studio (TCS) hands the audio engine over
to an offline render and hands it back — exactly one render at a
time, with no half-files on cancel or failure, with stems rendered
one track at a time, and with a tail rule that renders until the
sound has actually ended, not until the timeline does.

TCS already has the skeleton of this: `MixdownExporter` drives
Tracktion's `RenderTask` on a shared single-thread pool, an edit
epoch guard refuses renders whose input changed mid-render, and
exports are atomic (render to a `.tmp` sibling, move into place
only on success). What is missing, and what this spec defines, is
the handover contract itself: the busy refusal, the release-on-every-
path rule, the serial render queue, the tail rule, and the
post-render loudness shape — drawn from Zrythm, Hydrogen, and
Tracktion Waveform 14.1, and mapped onto the TCS machinery that
already exists.

## Upstream evidence

All cites are paraphrase only. Upstream SHAs were given by REA pass
2 §2/§4 and pass 3; the Zrythm cites were re-verified against the
TCS pass-2 report (`docs/state/rea/rea-report-pass2-2026-12-07.md`,
§2.8 and recommendation 1) during this distill.

### Zrythm @ 9997895e — handover, release on every path, sequential stems

- **Export = engine handover, not a second engine** — the exporter
  takes an offline render session from the engine. If a session
  already owns processing, the engine refuses with the message
  "An audio export is already in progress"
  (`project_exporter.cpp:33-48`, path as given in the pass-2
  report; the file is `project_exporter.cpp` under the Zrythm
  source tree). One render owns the engine; a second render is
  refused, not queued behind the first in silence.
- **Handover released on every path, including cancel/fail** —
  the render session is released whether the export succeeds, is
  cancelled, or fails (`:196-230`). There is no path that leaves
  the engine owned after the export ends.
- **Stems = sequential per-track bounce** — stem export renders
  one track at a time, in sequence, not in parallel
  (`export_dialog.cpp:540-565`). Each track's bounce completes
  before the next begins.
- **No loudness anywhere** — Zrythm has no loudness measurement
  in its export path; LUFS appears only as an enum value for a
  clip function. The loudness shape in this spec comes from
  Waveform, not Zrythm, and is recorded as such.
- **Graph pruned to master** — the export render uses a graph
  pruned to the master output, and the result is written as a
  16-bit stereo file named after the project title. The render
  graph is not the live graph; it is a reduced graph built for
  the export.

### Hydrogen @ 857cab6 — driver swap, tail rule, lock-failure retry

- **Export = driver swap + writer thread** — exporting swaps the
  audio driver for a disk-writer driver and runs the writer on its
  own thread (`DiskWriterDriver.cpp:51-360`). The engine keeps
  running; only the sink changes.
- **Tail rule: render until sampler idle AND 200 silent frames** —
  the export does not stop at the end of the pattern. It keeps
  rendering until the sampler reports idle and then 200 further
  frames are silent. Both conditions must hold: idle alone is not
  enough (a voice could be about to start), and silence alone is
  not enough (a voice could be ringing below the silence
  threshold and about to rise). The tail is defined by the sound,
  not by the timeline.
- **Lock-failure returns 2 and the writer retries (≤ 30)** — if
  the writer cannot take the lock it returns code 2, and the
  caller retries up to 30 times. A transient lock contention is
  retried with a bound, not treated as a fatal error and not
  retried forever.

### Tracktion Waveform 14.1 (proprietary) — serial queue, no half-files, LUFS shape

Behavioral spec from public docs only. No Waveform source was read,
and no Waveform behavior is quoted from its binaries.

- **Serial render queue** — renders run one at a time from a
  queue. A render job waits its turn; two renders never run
  concurrently.
- **Non-blocking dialog** — the render dialog does not block the
  application while a render runs. Progress is shown, the user
  can keep working, and cancellation is available throughout.
- **Live waveform preview** — the render dialog shows the
  waveform being written as it renders, so a failed or silent
  render is visible while it happens, not only afterwards.
- **Cancel All** — the queue can be cancelled as a whole, not
  only job by job.
- **No half-files on cancel/fail** — cancelling or failing a
  render leaves no partial output file. The destination either
  holds a complete render or nothing (the previous good file, if
  any, is untouched).
- **Per-job measured loudness** — each render job reports its
  measured loudness. Loudness is a per-job measurement, not a
  global setting.
- **Assistant/script renders lock the Edit behind a Cancel
  overlay** — when a render is started by an assistant or a
  script, the Edit is locked behind a Cancel overlay, and closing
  the overlay asks Stop vs Keep Rendering. An automated render
  cannot be silently abandoned, and it cannot be interfered
  with while it runs; the only exit is an explicit stop-or-keep
  choice.
- **LUFS-normalize shape** — post-render analyse, then gain to
  −14 LUFS (BS.1770-4) under a −1 dBTP ceiling. The queue row
  reads Limited (not Complete) when the ceiling binds — i.e.
  when the gain needed to reach −14 LUFS would push a true peak
  over −1 dBTP, the gain is limited by the ceiling and the job
  is marked as limited rather than silently completing at the
  wrong loudness. The ceiling binds visibly.

## Exact TCS mapping

Verified against live main `b2ecea0c` via the GitHub API tree
(`git/trees/b2ecea0c?recursive=1`) and file contents at that SHA
during this distill. All paths below exist on that SHA unless
marked PROPOSED (new code).

### What exists today

- `src/MixdownExporter.h` / `src/MixdownExporter.cpp` — the
  render driver. It drives `te::Renderer::RenderTask`
  (`renderEditToFile`, `:201`; `renderTrackStem`, `:221`) — note
  that `renderToFile()` is NOT the render call; the `RenderTask`
  object, run through the pool job, is. Renders run on a single
  shared `juce::ThreadPool` (one thread, so renders on the same
  Edit serialise) while the caller waits on the message thread
  with the message loop pumping (`waitForPoolJob`, `:187`), so
  repaints, timers, and the progress window stay live. Progress
  and cancel cross the threads as atomics; UI updates go through
  the message thread only; Tracktion `ValueTree` / `UndoManager`
  edits happen on the message thread after the pool job finishes.
- `src/MixdownExporter.h:97-104` — `RenderOutcome` already has
  the outcomes this spec needs: `succeeded`, `failed`,
  `cancelled`, `timedOut`, `busy` (another render or bounce is
  already running), and `editedDuringRender` (the Edit changed
  underneath the render; the output was discarded, not trusted).
  The `busy` outcome IS the Zrythm "already in progress"
  refusal, in TCS form.
- `src/MixdownExporter.h` — `EditEpoch` with
  `movedSince()`: the epoch guard is undo-time-only (round 5).
  A bare transaction-begin flips the action count without moving
  the undo time and must not read as an edit; a count that grew
  by one with the time unchanged is Tracktion's own async
  bookkeeping, not an edit. Only a moved undo time counts.
  `waitForPoolJob` captures the epoch before the render and
  re-checks it after (`MixdownExporter.cpp:127,194,216,230-231`).
  This guard is already merged and is NOT re-decided here.
- `src/MixdownExporter.cpp:294` and `:517` — atomic export:
  the `RenderTask` destination is a `.tmp` sibling, moved into
  place (see `src/ExportPathGuard.h`) only after a successful
  wait. The previous good file is only replaced on success.
  This IS the Waveform "no half-files" rule, in TCS form.
- `src/MixdownExporter.h:215` — `bounceTrackToStem()`; `:221`
  — `renderTrackStem()` ("Track Stem Bounce" task,
  `MixdownExporter.cpp:553`). Stems render per track; the
  sequential-per-track ordering (Zrythm shape) is the rule this
  spec adds on top of the existing per-track entry point. A
  `bounce_to_stem` tool surface also exists in the DawIpcServer /
  MCP layer (code-search hit in `src/DawIpcServer.cpp` and
  `mcp/daw_mcp_server.py`; exact lines not pinned — see
  Evidence gaps).
- `src/RenderProgressWindow.h` / `src/RenderProgressWindow.cpp`
  — the progress window driven through the render wait: the
  non-blocking progress surface (Waveform shape). Cancellation
  is read by the `RenderTask` via its cancellation-check
  predicate once per block.
- `src/WaveformEditorComponent.cpp:759` —
  `applyBounceToTakeDsp()`: the bounce path closes the epoch
  guard's residual hole at commit time. An edit that appends to
  the already-open transaction (< 350 ms before the render,
  no timer fire in between) does not move the undo time and is
  missed by `movedSince()`; the bounce path re-resolves the
  target clip by ID at commit time (`:853`, `:864`) and checks
  its source, so a mid-render continuation cannot silently
  replace the bounced clip. The mixdown/stem paths carry the
  hole (a mid-render continuation renders the pre-edit snapshot,
  with no crash). See `src/MixdownExporter.h` struct comment
  for the full round-5 reasoning.
- `docs/LOUDNESS_TARGETS.md` — the pinned true-peak targets
  (Glenn's call, DELTA-T-01): streaming masters / seamless
  loops −1.0 dBTP; game SFX / VO barks −1.5 dBTP. And the open
  gap (F-04): no path measures true peak today — `LoudnessMeter.h`
  measures sample peak only; there is no 4× oversampled
  true-peak estimator anywhere in the codebase. The pinned
  targets are not enforced. The LUFS-normalize shape below
  depends on closing F-04; until then it is a specified shape
  with an unbuilt measurement.
- `src/LoudnessMeter.h` — the K-weighted, gated loudness meter
  (BS.1770-style). The per-job measured loudness (Waveform
  shape) is measured here. Loudness apply rules are Spec 2.

### What is new (PROPOSED paths — do not exist on main b2ecea0c)

- `src/RenderQueue.h` / `src/RenderQueue.cpp` — the serial render
  queue (Waveform/Zrythm shape): one render at a time, FIFO
  ordering, Cancel All, per-job outcome. Owns the `busy`
  refusal: a second render request while one owns the engine
  returns `RenderOutcome::busy` with the Zrythm message
  ("An audio export is already in progress" — paraphrase of the
  refusal, not a copied string requirement), and the request is
  refused, not silently queued, unless the caller explicitly
  enqueues it.
- `src/RenderTailRule.h` — the tail rule (Hydrogen shape):
  render until the voice engine / sampler reports idle AND a
  bounded run of silent frames follows. The frame count and the
  silence threshold are constants in this file, not magic
  numbers at the call site. The 200-frame figure is Hydrogen's;
  the TCS figure is Glenn's call (see Decisions).
- `src/RenderHandoverGuard.h` — the handover guard (Zrythm
  shape): acquires the engine for a render, releases it on
  every exit path — success, cancel, failure, timeout,
  edit-during-render. A render that returns without releasing
  the engine is a bug by construction; the guard is RAII so
  the release cannot be forgotten on any path.
- `src/LufsNormalizeStep.h` — the post-render LUFS-normalize
  step (Waveform shape, Spec 2 rules): analyse the rendered
  file, compute the gain to the LUFS target under the dBTP
  ceiling, apply the gain, and report Limited (not Complete)
  when the ceiling binds. Depends on F-04 (true-peak
  measurement) being closed first.

### Handover contract (the rules)

1. **One render owns the engine.** A render acquires the
   handover guard; any second render request while the guard is
   held returns `busy` and is refused. The refusal is visible
   to the caller and to the user (progress window / log), never
   silent.
2. **Release on every path.** Success, cancel, failure, timeout,
   and edit-during-render all release the guard. A cancelled
   render releases the engine exactly as a completed one does.
3. **Serial stems.** Stem export renders tracks sequentially
   (Zrythm shape) through the single-thread pool: one track's
   bounce completes — including its tail — before the next
   begins. No parallel stem renders.
4. **Tail rule.** A render does not stop at the end of the
   export range. It continues until the voice/sampler side
   reports idle AND the trailing silence condition holds
   (Hydrogen shape: idle + N silent frames). The tail applies
   to mixdown, stems, and bounce-to-take alike: a reverb or
   ringing voice tail is rendered, not truncated.
5. **No half-files.** The `.tmp`-sibling + move-into-place rule
   (already in `MixdownExporter`) applies to every render path
   including stems and bounce. Cancel or fail leaves no partial
   output; the previous good file is untouched.
6. **Epoch guard stays.** The undo-time-only `movedSince()`
   check runs before and after every render (already merged).
   An edit during a render discards the output
   (`editedDuringRender`) instead of trusting it. The known
   residual hole (edit appending to the already-open
   transaction) stays closed on the bounce path by
   `applyBounceToTakeDsp`'s commit-time clip re-resolution by
   ID, and stays accepted-but-open on the mixdown/stem paths —
   this spec does not re-decide it.
7. **Bounded retry on transient lock failure.** A transient
   lock contention during the writer handover is retried with
   a bound (Hydrogen shape: ≤ 30), then reported as failure.
   Never retried forever, never fatal on first contention.
8. **LUFS-normalize shape (after F-04).** Post-render analyse
   → gain to the LUFS target under the dBTP ceiling → the job
   reports Limited, not Complete, when the ceiling binds
   (Waveform shape). The LUFS target and the ceiling value are
   Glenn's calls (see Decisions); the Limited-vs-Complete
   distinction is not optional — a limited job must never read
   as complete.
9. **Assistant/script renders lock the Edit.** A render started
   by an assistant or script locks the Edit behind a Cancel
   overlay (Waveform shape); closing the overlay asks Stop vs
   Keep Rendering. There is no silent abandon path and no
   interference path while the render owns the engine.

## Acceptance criteria

1. Second render while one is running returns `busy` and the
   user sees the refusal; the first render is unaffected and
   completes normally.
2. Cancelling a render (progress-window Cancel, or Cancel All
   from the queue) releases the engine: a render started
   immediately afterwards succeeds, and no partial output file
   exists at the destination.
3. Failing a render (e.g. unwritable destination) releases the
   engine and leaves no partial output; the previous good file,
   if any, is byte-identical afterwards.
4. Stem export renders tracks one at a time in order: the
   second track's bounce does not start until the first track's
   bounce (including tail) has finished.
5. Tail rule: a render of a pattern ending with a ringing voice
   (open hat, reverb tail) continues past the export-range end
   until the voice is idle and the trailing silence condition
   holds; the rendered file contains the full tail and then
   stops (it does not render silence indefinitely).
6. Edit-during-render: an undoable edit made during a mixdown
   returns `editedDuringRender` and the output is discarded;
   the same edit during a bounce is caught by the commit-time
   clip re-resolution in `applyBounceToTakeDsp`.
7. Transient lock contention during the writer handover is
   retried (bounded) and then either succeeds or reports
   failure — never hangs, never spins forever.
8. LUFS-normalize (once F-04 is closed): a render whose gain to
   the LUFS target would breach the dBTP ceiling is gain-limited
   by the ceiling and its queue row reads Limited, not Complete;
   a render that reaches the target within the ceiling reads
   Complete.
9. Assistant/script render: the Edit is locked behind a Cancel
   overlay for the render's duration, and closing the overlay
   offers Stop vs Keep Rendering — no silent abandon, no
   interference.
10. No upstream source text appears in the TCS tree: the
    handover, tail rule, and normalize shape are clean-room
    paraphrases of the behaviors above, with attribution in
    docs only.
11. B-M1 is untouched by this spec: no VST-scan code is added,
    moved, or re-specified here.

## Verification commands

Labelled: commands that need Windows/VS2022 are laptop-gated and
cannot run on this VM. Commands that run on the VM are marked VM.

```text
# VM — confirm the render paths this spec maps onto exist on main b2ecea0c
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E 'MixdownExporter|RenderProgressWindow|WaveformEditorComponent|ExportPathGuard|LoudnessMeter'

# VM — confirm the epoch guard and atomic-export comments at the cited lines
gh api "repos/GhostMan612/toxic-creationz-studio/contents/src/MixdownExporter.h?ref=b2ecea0c" \
  --jq '.content' | base64 -d | grep -nE 'movedSince|editedDuringRender|busy'
gh api "repos/GhostMan612/toxic-creationz-studio/contents/src/WaveformEditorComponent.cpp?ref=b2ecea0c" \
  --jq '.content' | base64 -d | grep -nE 'applyBounceToTakeDsp|re-resolve the clip'

# VM — confirm the proposed paths do NOT already exist (they must be new files)
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E 'RenderQueue|RenderTailRule|RenderHandoverGuard|LufsNormalizeStep' \
  || echo "proposed paths clear"

# LAPTOP-GATED (Windows/VS2022) — build TCS with the render-queue work
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release

# LAPTOP-GATED — run the TCS test suite, including the new render-handover tests
# (busy refusal, release-on-cancel, release-on-fail, serial stems, tail rule,
#  edited-during-render, bounded retry, Limited-vs-Complete)
ctest --test-dir build -C Release --output-on-failure

# LAPTOP-GATED — busy-refusal check: start a long render, issue a second render
# while it runs; assert the second returns busy and the first completes normally

# LAPTOP-GATED — no-half-file check: cancel a render mid-way and fail a render
# with an unwritable destination; assert no partial file at either destination
# and the previous good file (if any) is byte-identical

# LAPTOP-GATED — tail check: render a pattern ending in a ringing voice;
# assert the output extends past the export-range end and ends after the
# trailing silence condition, with no runaway silence

# LAPTOP-GATED — loudness check (after F-04): render a loud master whose gain
# to the LUFS target would breach the dBTP ceiling; assert the job reports
# Limited, not Complete, and the rendered true peak does not exceed the ceiling
```

## Decisions still Glenn's

- **dBTP pin (−1.0 vs −1.5).** The pinned targets in
  `docs/LOUDNESS_TARGETS.md` (DELTA-T-01) are −1.0 dBTP for
  streaming masters / seamless loops and −1.5 dBTP for game SFX /
  VO barks — but the pin this spec needs is which ceiling the
  LUFS-normalize step enforces per export path, and whether the
  streaming −1.0 or the game −1.5 (or another value) applies to
  the mixdown path. This spec does not pin it. The choice also
  depends on F-04 (true-peak measurement) being closed: until a
  4× oversampled true-peak estimator exists, no ceiling can be
  enforced at all, only recorded.
- **Tail length.** Hydrogen's tail rule is idle + 200 silent
  frames. The TCS frame count and silence threshold are not
  chosen here. 200 is the precedent, not the decision.
- **WO-040+ pick gates the build.** Nothing in this spec is
  authorised to be built until Glenn picks the WO-040+ work
  order that carries it. This spec is a design document, not a
  build order.
- **TCS license.** TCS has no license. No license is named for
  TCS in this spec. The license decision does not block this
  spec's paraphrase design, but it gates any future embedding
  of third-party render code.
- **Epoch guard — not re-decided.** The undo-time-only
  `movedSince()` guard and its accepted residual hole on the
  mixdown/stem paths are already merged; this spec records
  them and does not re-decide them.
- **D7 elections — not decided here.** No D7 election is made
  or implied by this spec.
