# REA Specs — clean-room behavioral specs for Toxic Creationz Studio

Distilled from REA passes 1–3 (reports in `docs/state/rea/`).
**No code is copied in these specs.** Each spec is paraphrase with
upstream `repo + SHA + file:line` cites — no upstream source text is
reproduced anywhere. If a spec quotes code, it is a failed spec.

**TCS has no license** (verified live: API `license: null`,
`/license` 404s, no LICENSE file). That gates every copy, including
the one would-be-copyable item (Magenta, Apache-2.0 code +
CC-BY-4.0 weights). The auto-copy preparation — exact Magenta files,
attribution requirements, and target TCS paths — lives in the
reconciliation tracking log
(`~/workspace/toxic-creationz-reconciliation-2026-12-06.md`, distill
entry 8 Dec 2026 ~17:12 CST), not in this directory. No copy PR is
part of this set.

B-M1 (out-of-process VST scan) is **excluded** — it is already built
and merged (PR #68, `6c85018e`); it is not re-specced here.

## Index

| # | Spec | Purpose in one line | Upstream sources |
|---|---|---|---|
| 01 | [01-808-voice-stack.md](01-808-voice-stack.md) | Complete 808 voice-stack spec — sampler + pool + synth halves, glide, choke groups | sfizz, Surge XT, Vital, FL Studio, Hydrogen, LMMS, BespokeSynth |
| 02 | [02-loudness-apply-rules.md](02-loudness-apply-rules.md) | BS.1770 measurement (cross-confirmed) + two apply-side rules | Ardour, Audacity, Waveform 14.1 |
| 03 | [03-pedalboard-chain-contract.md](03-pedalboard-chain-contract.md) | Effect-chain contract: catalog, Chain/Mix, latency-hint accounting | Spotify pedalboard |
| 04 | [04-magenta-threading-sidecar.md](04-magenta-threading-sidecar.md) | Magenta threading contract + Python sidecar shape; platform split | Magenta, Magenta RealTime, DDSP |
| 05 | [05-ai-brain-consent-gate.md](05-ai-brain-consent-gate.md) | Per-request Approve/Deny gate for the Ollama brain | FL Studio Gopher, Waveform Assistant |
| 06 | [06-autosave-separation.md](06-autosave-separation.md) | Recovery file, never the live file; when it is safe to autosave | LMMS, Ardour, Hydrogen, Zrythm |
| 07 | [07-rt-tripwire.md](07-rt-tripwire.md) | A-M2 enforcement: alloc predicate + interposer + pool discipline | Ardour, Surge XT, BespokeSynth, LMMS |
| 08 | [08-render-export-handover.md](08-render-export-handover.md) | Export handover + 200-silent-frame tail rule + serial render queue | Zrythm, Hydrogen, Waveform 14.1 |

## Rules each spec follows

- **Purpose / Upstream evidence / Exact TCS mapping / Acceptance
  criteria / Verification commands / Decisions still Glenn's** — all
  six sections, in every spec.
- **TCS paths are verified against live main** (`b2ecea0c` at distill
  time) via the GitHub API tree — no invented paths.
- **Decisions are never made inside a spec.** The standing
  decision-gated list — streaming dBTP pin (−1.0 vs −1.5), WO-040+
  pick, TCS license, D7 elections, `/MT` vs `/MD` + redist — is
  recorded in each spec's "Decisions still Glenn's" section where it
  applies.
- **Recorded as CLOSED, not open:** the PitchShift/time-stretch path
  (Rubber Band ruled out for fold-in; SoundTouch already in-tree) —
  spec 03.

## Corrections found during the distill

- **Pedalboard effect count is 24, not 25.** REA pass 3 says "25
  built-in effects" but its own list has 24 names, and the live tree
  at `ef2aa99c` lists 24 headers under `pedalboard/plugins/`. Spec
  03 lists the 24 verified headers and flags the discrepancy.
- **Audacity `EBUR128.h` path.** The pass-3 cite gave
  `au3-math/EBUR128.h`, which 404s at `c1126b12`. The file exists at
  `au3/libraries/au3-math/EBUR128.h` (verified live by code search at
  the same SHA). Spec 02 is corrected; the line numbers are still
  carried from pass 3, not re-read.
- **Line numbers are carried, not re-read.** Upstream file:line cites
  come from REA passes 2/3; only samples were re-verified live.
  Specs flag this in their evidence-gap sections — re-check cites
  before implementing against them.

## How to use these specs

1. Pick a spec. Its "Decisions still Glenn's" section says what must
   be decided before building; the rest is implementable as written.
2. The 808 voice stack (01) is gated on the WO-040+ pick and on the
   license for any sfizz embed (BSD-2-Clause, would-be-copyable with
   attribution). The Magenta sidecar (04) is gated on the license.
   The RT tripwire (07) is gated on the ctest + linux-sanitizers
   workflow halves (Glenn's browser/laptop step).
3. Verification commands in each spec are exact. Windows-only checks
   are labelled laptop-gated; the VM cannot run the Windows build.
4. Building from a spec is a separate decision per spec — research
   and planning are not authorization to modify code.
