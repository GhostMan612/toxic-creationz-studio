# Spec 2 — Loudness Apply Rules

> Clean-room behavioral spec. Docs only — no code, no copies.
> TCS has NO license. This spec paraphrases upstream behavior with
> file:line cites and NEVER reproduces upstream source text.
> B-M1 (out-of-process VST scan) is out of scope — already built and
> merged as TCS #68; it is not re-specced here.

## Purpose

Define how Toxic Creationz Studio (TCS) measures loudness and applies a
loudness correction at export time, so that every export path agrees on
one measurement, one gain law, and one peak-ceiling rule — and so that
the parts TCS does not yet do (true-peak measurement and enforcement)
are named as gaps instead of being silently assumed.

The three upstream precedents below agree on the measurement core
(K-weighted, gated, BS.1770-family) and disagree on the apply rule:
Ardour applies a gain with no re-render, Audacity applies a scalar
multiplier after a two-pass analyse, and Tracktion Waveform applies
post-render gain under a true-peak ceiling. TCS's rule is drawn from
all three, and every place the precedents diverge is left as Glenn's
call at the end of this spec.

## Upstream evidence

All cites are paraphrase only. Upstream SHAs were given by REA passes
2 and 3; a sample was spot-checked live via the GitHub API during this
distill (see Evidence gaps).

### Ardour @ a505d842 — LUFS meter + loudness conform

- **Meter internals** — `libs/ardour/lufs_meter.cc:200-330` (file
  confirmed present at this SHA, 14,995 bytes): the meter works in
  100 ms fragments; momentary loudness uses a 400 ms window and
  short-term loudness a 3 s window; a −0.691 offset accounts for the
  K-weighting filter; gating follows BS.1770-3 verbatim — absolute
  gate at −70 LUFS, relative gate at −10 LU; integrated loudness is
  computed from a histogram of the gated blocks; loudness range (LRA)
  is the spread between the 10th and 95th percentiles of that
  histogram.
- **Conform is gain, not re-render** — `gtk2_ardour/loudness_dialog.cc:416-417`
  (file confirmed present at this SHA, 31,462 bytes): the loudness
  dialog's run step sets the master volume to the computed gain in dB
  and flips one routing flag controlling whether that volume applies
  to the output. No audio is re-rendered; the correction is a volume
  set plus a flag.

### Audacity @ c1126b12 — two-pass Loudness Normalization

- **Two-pass analyse → apply** — `src/effects/builtin_collection/loudness/normalizeloudnesseffect.cpp`
  (402 lines per REA; file confirmed present at this SHA, 12,841 bytes):
  `Process()` runs the track twice (`mSteps = 2` in LUFS mode). The
  first pass analyses the audio with an EBUR128 processor
  (`:120`, `:150 IntegrativeLoudness()`); the second pass applies a
  single scalar multiplier. Analysis and application are separate
  phases, never interleaved.
- **Two modes** — LUFS or RMS, selected by the user.
- **LUFS gain math** — the target level is doubled before conversion
  (`:82`, ratio from `DB_TO_LINEAR(clamp(mLUFSLevel * 2, …))`),
  because LUFS uses 10·log10 while the gain domain is 20·log10; the
  multiplier is the ratio divided by the measured extent; for
  dual-mono the target is halved (`mult /= 2.0`, `:171`); the
  multiplier is then square-rooted (`:176`) — the cited rationale is
  that LUFS values relate to squared quantities, so the multiplier
  must be the corresponding root.
- **RMS gain math** — RMS mode reads the track RMS (`:251`,
  `GetTrackRMS`) and averages the two stereo channels in the
  quadratic domain, `sqrt((RMS[0]² + RMS[1]²) / 2)` (`:155-157`).
  Stereo channels may also be normalized independently
  (`mStereoInd`).
- **Meter** — `au3/libraries/au3-math/EBUR128.h`: histogram bin count 65,536
  (`HIST_BIN_COUNT`, `:37`); absolute gate constant derived as
  `(−70.0 + 0.691) / 10.0` (`GAMMA_A`, `:39`) — i.e. the −70 LUFS
  absolute gate with the −0.691 K-weighting offset folded in;
  K-weighting is implemented as per-channel biquad high-shelf /
  high-pass filter pairs; integrated loudness is histogram-based.
  Buffers are pre-allocated once to the maximum block size
  (`AllocBuffers`, `:218`) — one allocation up front, none per block.
- **No true-peak ceiling in the normalize** — the only guard is a UI
  warning, "(Maximum 0dB)", shown when the target exceeds 0 dB
  (`au3/src/effects/Loudness.cpp`, `UpdateUI`). The legacy
  `au3/src/effects/Loudness.cpp` is dialog UI only; the effect
  itself is the file above. Audacity therefore proves that shipping
  a loudness normalize with NO peak ceiling is a real, shipped
  choice — it is one of the options Glenn is asked to choose between
  below, not an oversight.

### Tracktion Waveform 14.1 (proprietary — behavioral spec from public docs)

- Waveform's own default is **−14 LUFS / −1 dBTP** (BS.1770-4) —
  same-engine precedent for TCS's −14 LUFS default.
- Its apply rule is: post-render analyse, then gain to −14 LUFS
  under a −1 dBTP ceiling; when the ceiling binds, the export row
  reads **Limited** (not Complete). The ceiling is enforced, and the
  enforcement is visible in the UI state — a loudness correction
  that had to be limited is reported as limited, not silently
  passed.

## Exact TCS mapping

Verified live against TCS main `b2ecea0c` via the GitHub API tree
(`repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1`,
252 entries). All paths below exist on that SHA.

| Spec element | TCS path (main b2ecea0c) |
|---|---|
| Loudness targets table (single source of truth) | `docs/LOUDNESS_TARGETS.md` |
| K-weighted gated loudness meter | `src/LoudnessMeter.h` (`tcs::loudness::KWeightedLoudnessMeter`) |
| Export path (mixdown / loop / stems / VOX) | `src/MixdownExporter.cpp`, `src/MixdownExporter.h` |
| Game-asset export path | `src/GameAssetExporter.cpp`, `src/GameAssetExporter.h` |

What the TCS sources already say (read live during this distill):

- `docs/LOUDNESS_TARGETS.md` pins, as "Glenn's call, DELTA-T-01":
  streaming masters / seamless loops **−1.0 dBTP**, game SFX / VO
  barks **−1.5 dBTP**. Per-path LUFS defaults: mixer auto-balance,
  seamless loop, and adaptive stems **−14.0 LUFS**; VOX barks
  **−16.0 LUFS**; master WAV export has no normalization.
- The coded loudness default is **−14.0 LUFS**; **−16 LUFS is a
  call-site choice** (VOX barks), not a second default.
- The pinned true-peak targets are **not enforced anywhere**: there
  is **no 4x oversampled true-peak estimator in the codebase** —
  `src/LoudnessMeter.h` states this in its header comment, and the
  doc records that every existing "−1 dBFS" ceiling is a **sample-peak**
  ceiling, not a true-peak ceiling. A master can sit at −1.0 dBFS
  sample peak and still exceed −1.0 dBTP after lossy encoding or D/A
  overshoot. Closing that gap means adding the estimator (e.g. in
  `src/LoudnessMeter.h`) and enforcing the pinned target at each
  export path — not relabelling the sample-peak ceilings.
- `src/LoudnessMeter.h` already matches the upstream measurement
  core: K-weighting (high-shelf + high-pass), 100 ms mean-square
  blocks, 400 ms gated integration, absolute gate −70 LUFS,
  relative gate −10 LU.

Behavioral rules this spec states (paraphrase of the precedents,
mapped onto the TCS paths above):

1. **Measure once, with the gated K-weighted meter.** Integrated
   loudness is computed from gated 100 ms blocks (absolute −70 LUFS,
   relative −10 LU), momentary 400 ms / short-term 3 s windows for
   display. The meter in `src/LoudnessMeter.h` is the measurement
   authority for every export path.
2. **Analyse first, apply second.** Following Audacity: the export
   path analyses the rendered audio (or the mix, pre-export) and only
   then applies one scalar gain. Analysis and application are
   separate phases.
3. **Apply as gain, not re-render.** Following Ardour: the correction
   is a volume/gain set on the rendered output, not a second render
   pass.
4. **Report a limited result as limited.** Following Waveform: if a
   peak ceiling binds and the gain had to be reduced, the export
   result must say so (a "Limited" state), never silently report
   success at the target LUFS.
5. **No per-block allocation in the meter.** Following Audacity's
   `AllocBuffers`: the meter's working buffers are allocated once to
   the maximum block size, never per block.
6. **True peak is a named gap, not an assumed feature.** Until a
   4x-oversampled true-peak estimator exists in `src/LoudnessMeter.h`
   and is enforced at each export path, no export path may claim a
   true-peak ceiling. Sample-peak ceilings stay labelled sample-peak.

## Acceptance criteria

- [ ] `src/LoudnessMeter.h` measures integrated LUFS with the gated
      K-weighted method (100 ms blocks, −70 LUFS absolute / −10 LU
      relative gates) and exposes momentary (400 ms) and short-term
      (3 s) values; no per-block allocation.
- [ ] Each export path in `src/MixdownExporter.cpp` /
      `src/GameAssetExporter.cpp` runs analyse-then-apply: measure
      the rendered audio, compute one scalar gain, apply it as gain
      (no re-render).
- [ ] Per-path LUFS defaults match `docs/LOUDNESS_TARGETS.md`:
      −14.0 LUFS (mixer auto-balance, seamless loop, adaptive
      stems), −16.0 LUFS (VOX barks), none (master WAV).
- [ ] When a peak ceiling binds, the export result reports a
      "Limited" state (Waveform precedent) instead of claiming the
      target LUFS was reached.
- [ ] No export path claims a true-peak ceiling until a 4x
      oversampled true-peak estimator exists and is enforced; until
      then every ceiling is labelled sample-peak, per
      `docs/LOUDNESS_TARGETS.md`.
- [ ] The dBTP pin recorded in `docs/LOUDNESS_TARGETS.md` is either
      enforced by a true-peak estimator or explicitly marked
      unenforced — never silently assumed enforced.

## Verification commands

Laptop-gated (Windows-only / VS2022 build) — run on Glenn's laptop,
not this VM:

```powershell
# Build TCS (Windows, VS2022) — exact build command per repo README
# then run the export-path tests / loudness unit tests.
# (No VM-runnable verification exists for the C++/JUCE app paths.)
```

VM-runnable (docs / mapping checks only):

```bash
# Confirm the mapped TCS paths still exist on main
gh api "repos/GhostMan612/toxic-creationz-studio/git/trees/b2ecea0c?recursive=1" \
  --jq '.tree[].path' | grep -E '^(docs/LOUDNESS_TARGETS.md|src/LoudnessMeter.h|src/MixdownExporter\.(cpp|h)|src/GameAssetExporter\.(cpp|h))$'
# Confirm the pinned targets table is unchanged
gh api "repos/GhostMan612/toxic-creationz-studio/contents/docs/LOUDNESS_TARGETS.md?ref=b2ecea0c" --jq '.content' | base64 -d | head -20
```

## Decisions still Glenn's

- **Streaming dBTP pin — −1.0 vs −1.5.** `docs/LOUDNESS_TARGETS.md`
  already records −1.0 dBTP for streaming (DELTA-T-01) and −1.5 dBTP
  for game SFX/VO, but this spec does not re-decide or lock that pin:
  the choice between a −1.0 dBTP streaming ceiling, a −1.5 dBTP
  streaming ceiling, and the **no-ceiling alternative** (Audacity
  ships loudness normalize with no true-peak ceiling at all — a real
  shipped choice) is Glenn's call. Record all three options; decide
  none here.
- **−16 LUFS default question.** Whether −16 LUFS should become a
  second default (rather than a VOX-bark call-site choice) is Glenn's
  call.
- **TCS license.** TCS has no license on file. Nothing in this spec
  names one, and the license decision is Glenn's alone.
- **True-peak enforcement order.** Whether to add the 4x oversampled
  true-peak estimator before or after the next export-path work, and
  which export path gets enforcement first, is Glenn's call.

## Evidence gaps

- `au3/libraries/au3-math/EBUR128.h` at Audacity `c1126b12` — the
  pass-3 cite gave the path as `au3-math/EBUR128.h`, which 404s; the
  coordinator re-verified live during this distill (code search at the
  same SHA) and the file exists at
  `au3/libraries/au3-math/EBUR128.h` (with `EBUR128.cpp` beside it).
  The `HIST_BIN_COUNT` / `GAMMA_A` line numbers are still carried
  from REA pass 3, not re-read — re-check before relying on them for
  implementation. (Also corrected in the Meter bullet above.)
- Ardour `lufs_meter.cc:200-330` and `loudness_dialog.cc:416-417`
  line ranges were carried from REA pass 2; file presence at
  `a505d842` was confirmed live, but the exact line numbers were not
  re-read in this pass.
- Tracktion Waveform 14.1 evidence is a behavioral spec from public
  docs (proprietary product); no source was or can be read.
