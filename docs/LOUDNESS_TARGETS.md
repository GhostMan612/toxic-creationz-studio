# Loudness Targets — Toxic Creationz Studio

Single source of truth for every export path's loudness target and peak
ceiling (F-04). Until this file existed, the targets differed by export
path with no documented table, and three `-1 dBFS` sample-peak ceilings
were written as if they were true-peak ceilings. They are not.

## Pinned true-peak targets (Glenn's call, DELTA-T-01)

| Use | True-peak target |
| --- | --- |
| Streaming masters / seamless loops | **-1.0 dBTP** |
| Game SFX / VO barks | **-1.5 dBTP** |

## What is actually measured today

- **LUFS**: `tcs::loudness::KWeightedLoudnessMeter` (BS.1770-style,
  K-weighting, gated) — real measurement, used by auto-balance, loop
  export, adaptive stems, and VOX barks.
- **Peak**: **sample peak only**. There is **no 4x oversampled true-peak
  estimator anywhere in the codebase** — `LoudnessMeter.h` says so in its
  header comment. Every `-1 dBFS` ceiling below is a sample-peak ceiling,
  not a true-peak ceiling. True peak is **unmeasured** on every path.

## Per-path table

| Export path | LUFS target (default) | Peak ceiling (enforced) | Peak ceiling (type) |
| --- | --- | --- | --- |
| `mixer.auto_balance_lufs` | -14.0 LUFS | `headroom_db` default -1.0 dBFS | sample peak |
| `audio.export_seamless_loop` | -14.0 LUFS | -1.0 dBFS | sample peak |
| `game.export_adaptive_stems` | -14.0 LUFS | -1.0 dBFS (via the loop render) | sample peak |
| `game.process_vox_barks` | -16.0 LUFS | -1.0 dBFS | sample peak |
| `audio.export_wav` (master) | none (no normalization) | none | — |

## Open gap (F-04, implementation)

The true-peak targets above are pinned but **not enforced**: no path
measures true peak, so a master can sit at -1.0 dBFS sample peak and
still exceed -1.0 dBTP after lossy encoding or D/A overshoot. Closing
the gap means adding a 4x oversampled true-peak estimator (e.g. in
`LoudnessMeter.h`) and enforcing the pinned target at each export path —
not relabelling the existing sample-peak ceilings.
