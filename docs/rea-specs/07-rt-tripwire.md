# REA Spec 07 — RT tripwire (A-M2 enforcement)

**Status:** spec only — clean-room behavioral spec distilled from REA
pass 2 §2.2/§2.5/§2.11 and §4 pattern 6. No code copied, no build
started. **TCS has no license** — this spec adds no external code and
names no license for TCS.

**Sources:** REA pass 2 report
(`docs/state/rea/rea-report-pass2-2026-12-07.md`), §2.2 (Ardour),
§2.5 (Surge XT), §2.11 (BespokeSynth), §4 pattern 6, §5. TCS paths
verified live against main `b2ecea0c` during this distill (see TCS
mapping).

## Purpose

Give the A-M2 audio-thread allocation rule an enforcement mechanism
instead of a code-reading verdict. A-M2 (heap allocations on the
audio thread) stays unverified until a detection test proves the
result — code reading alone does not count (Glenn, 6 Dec 2026).
Ardour's tripwire is the complete, locatable reference
implementation; Surge's pool and BespokeSynth's lock-free queue are
the structural patterns that make the tripwire stay quiet; the
blocking mutex is the documented anti-pattern.

## Upstream evidence

All cites are paraphrase with file:line references. No upstream
source text is reproduced in this spec.

### Ardour — the tripwire, fully locatable

- `Ardour/ardour` @ `a505d842` (GPL-2.0-or-later, ideas-only). The RT
  malloc tripwire is two pieces: a predicate `alloc_allowed()` that
  returns true only when not in the process (audio) thread
  (`libs/ardour/graph.cc:52-56`), wired at `graph.cc:88`, and
  consulted by the interposer (`libs/pbd/debug_rt_alloc.c:56-57`).
  This is the complete implementation of pass 1's A-M2 tripwire
  finding — predicate, wiring point, and interposer, all cited.

### Surge XT — the pool pattern at synth depth

- `surge-synthesizer/surge` @ `68356bc` (GPL-3.0-or-later,
  ideas-only). HEAD commit is literally "Pool Twist oscillator memory
  so starting and ending a note doesn't allocate" — the pool pattern
  at synth depth. Fixed 64-slot pool + placement-new (see spec 01
  for the full cites; referenced here, not duplicated): if nothing
  allocates at note-on, the tripwire has nothing to catch. The pool
  is the prevention; the tripwire is the detection.

### BespokeSynth — lock-free injection, and the anti-pattern

- `BespokeSynth/BespokeSynth` @ `0f9d5217` (GPL-3.0, ideas-only).
  Lock-free note queue: `NoteOutputQueue` uses a moodycamel
  ReaderWriterQueue (`Source/NoteOutputQueue.h:49`), drained at the
  top of the audio callback (`Source/ModularSynth.cpp:2511`) — the
  pattern for UI-thread/AI-brain note injection into the audio
  thread. Notes cross the boundary without allocation and without a
  lock.
- ANTI-PATTERN, do not copy: the blocking `mAudioThreadMutex` in
  `AudioOut` (`ModularSynth.cpp:2504`) — a mutex held on the audio
  thread violates A-M2. Any TCS audio path that takes a lock is the
  same defect in a different shape.

### LMMS — threading alternative (recorded, not adopted)

- `LMMS/lmms` @ `dc2b71ed` (GPL-2.0, ideas-only). Fixed 8192-slot
  atomic `JobQueue` with Static/Dynamic modes
  (`include/AudioEngineWorkerThread.h:48-56`);
  `startAndWaitForJobs()` runs the last worker inline in the audio
  thread to avoid a sync hop
  (`src/core/AudioEngineWorkerThread.cpp:145-155`); `wait()` is a
  busy-wait (`:104-107`). Recorded as a threading alternative to
  TCS's current render threading, not as the tripwire mechanism.

## Exact TCS mapping

| Spec element | TCS location | Notes |
|---|---|---|
| A-M2 rule | Standing rule (Glenn, 6 Dec 2026) | Heap allocations on the audio thread remain unverified until a detection test proves the result. Code reading alone does not count. |
| Original defect + fix | `RpgSoundboardPlugin::parseBiome` | The allocation defect was fixed by PR #21 and later verified gone by code reading — but code reading is not detection, so A-M2 stayed open. |
| Detection test | `tests/TcsTests.cpp` (16,814 bytes, 380 lines on main `b2ecea0c`, verified live during this distill) | The Catch2 `tcs_tests` suite and A-M2 detection test merged in PR #50. The file contains the `RpgSoundboardPlugin::parseBiome` tests (`TEST_CASE "RpgSoundboardPlugin::parseBiome maps literal names to indices"`, `[soundboard]`, :77-86). |
| Test harness | `tests/TcsTestMain.cpp`, `tests/TcsTestSupport.h`, `tests/TcsDspTests.cpp` | Catch2 suite layout on main. |
| Accepted detection method | TCS Pack 6 §6.4 (C++/JUCE Audio masterbook, `docs/handbooks/cpp_juce_master_handbook_expanded_6_packs_16_34p6.pdf` on main) | The dummy-buffer drive test with an allocation counter is the ONLY accepted detection method. The exact §6.4 text was not re-read during this distill — it is cited per the reconciliation record; re-check the section before implementing against it. |
| CI gap | `.github/workflows/` | NO workflow executes `tcs_tests` yet. The ctest step and linux-sanitizers job remain workflow changes for Glenn (token lacks workflow scope). A-M2 therefore still has no CI verdict. |

What does NOT count as A-M2 proof (recorded explicitly):

- TSan does not catch A-M2.
- ASAN-green is never A-M2 proof.
- A code-reading verdict that the defect is gone (PR #21's
  verification) is not detection.

## Acceptance criteria

1. The tripwire exists as a test, not a review note: the Pack 6 §6.4
   dummy-buffer drive test with an allocation counter runs against
   the audio path and fails if any allocation occurs on the audio
   thread.
2. The tripwire has the Ardour shape: a predicate that answers
   "am I on the audio thread?" plus an interposer/counter that
   observes allocations — the two pieces, wired together, not one
   without the other.
3. The `parseBiome` path (the original A-M2 defect) passes the
   drive test with a zero allocation count.
4. The voice path (spec 01) is covered by the same tripwire: pool
   + placement-new means note-on allocates nothing, and the test
   proves it instead of asserting it.
5. UI→audio injection (notes from the AI brain or the sequencer)
   crosses via a lock-free queue in the BespokeSynth shape — no
   allocation and no lock on the audio thread. Any blocking mutex on
   the audio path fails review by construction.
6. The tripwire runs in CI (ctest step) once the workflow half lands
   — until then, A-M2 stays UNVERIFIED and the spec records that
   plainly. No claim of "A-M2 verified" is made from a local-only
   run.

## Verification commands

```sh
# Test target exists on main
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E "^tests/"

# A-M2 area tests present in the suite
gh api "repos/GhostMan612/toxic-creationz-studio/contents/tests/TcsTests.cpp?ref=b2ecea0c" \
  --jq '.content' | base64 -d | grep -n "parseBiome\|RpgSoundboard"

# Python suite still green after any MCP-side change (baseline 173 OK
# on the #62 tree; re-verify the count on main first)
python -B -m unittest discover -s mcp -p "test_*.py"

# The C++ gate is a workflow gap, not a code gap — confirm no workflow
# executes tcs_tests yet (expected: no hits; the ctest step is Glenn's
# workflow step, see below)
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep "^\.github/workflows/"; grep -rn "tcs_tests\|ctest" .github/workflows/ || echo "no ctest step yet"
```

Running the Catch2 suite needs a Windows (or Linux) build — the
VM cannot run it (Windows-targeted build, OOM-starved host), so
execution is laptop/CI-gated. The drive test itself must be runnable
from the suite once built.

## Decisions still Glenn's

- **The ctest step + linux-sanitizers job** — workflow changes for
  Glenn (token lacks workflow scope; browser/laptop step). Until they
  land, A-M2 has no CI verdict and this spec stays unproven.
- **Detection-test thresholds** — what allocation count (zero) and
  what drive duration constitute a pass are implementation details
  the spec fixes at zero allocations; any tolerance above zero is
  Glenn's call, and the spec recommends none.
- **TCS's own license** — untouched by this spec; no external code is
  added and no license is named.
- **WO-040+ pick and D7** — untouched by this spec.
