<!-- Genesis: new file, 8 Dec 2026 — Toxic Creationz Studio repo-root cognitive file, 4-file protocol. -->
# intent.md — Toxic Creationz Studio

**What this file is.** Toxic Creationz Studio's repo-root cognitive file
under the 4-file Cognitive Root Protocol. The north star, the locked
decisions, the active milestone and its Work Orders, and the explicit
non-goals. Updated per milestone or decision lock; finished phases move
to history, not to the bin. Distinct from the Codex Brain skill and
from the Drive/SQLite Codex store. If this file disagrees with
`docs/SHARED_BRIEF.md`, `docs/REPO_STATE.md`, or the standing merge
rule, those win — see `soul.md` for the precedence ladder.

## North star

**A fully self-aware, self-healing, self-teaching, self-building,
self-improving repo** (Glenn, 8 Dec 2026 ~02:00 CST). Concretely:

- **Self-aware:** the repo knows its own state — `docs/REPO_STATE.md`
  kept current, the live-state index in `docs/state/`, and these
  four root files stating identity, goal, memory, and knowledge so
  any agent starts from truth, not from re-deriving it.
- **Self-healing:** the audit → reconcile → merge → spec loop. Audits
  find; reconciliation batches fix what is buildable from this VM
  (Wave 1: PRs #44–#50, all merged; Waves 2–3: PRs #61, #63–#73,
  all merged 8 Dec 2026); what cannot be built is specced
  for the laptop or for Glenn, never silently dropped.
- **Self-teaching:** every repair lands with its evidence trail in
  the reconciliation log (`~/workspace/toxic-creationz-reconciliation-2026-12-06.md`)
  and in the PR body — root causes pinned to source, not asserted —
  so the next agent does not re-learn the same lesson (the #44 epoch
  diagnosis, the #47 Python 3.10 `TimeoutError` identity, the #45
  guard-shape fixes).
- **Self-building:** the Wave 2 / Wave 3 batch program — real code
  (C++ + Python), not docs-only — built one batch at a time, merged
  only green + clean under the standing rule.
- **Self-improving:** the loop compounds — each batch closes findings,
  each spec pack narrows what is left, each REPO_STATE refresh
  re-grounds the next round. The goal is a repo whose own records
  make the next audit shorter.

Nothing ships on a claim the gates did not prove. Code review alone
never proves runtime behavior; the Windows + Linux + macOS CI legs
are the acceptance authority for C++, and the Python suite is the
acceptance authority for `mcp/` — with the laptop/device legs
owning what this VM cannot run.

## Where the product stands (verified live 8 Dec 2026 ~07:10 CST)

- Main: `458406f` — "fix(w3-oboe): O-M1 link closure, O-M3 storage
  root, O-M5 file-path commit, O-m3 16KB, O-M8 dropped-plugin
  report, O-M4 streamed test + port-doc fixes (#72)",
  squash-merged 8 Dec 2026 ~07:04 CST. CI was green on the PR head
  before merge (all 3 legs). Python suite:
  **202 tests OK** (last verified on the #72 pre-merge tree).
- WO-001–WO-039 merged; tag `v2.3.0`. 16 handbook sets on main
  (Windows Packaging, TCS Tracktion, C++/JUCE Expanded, Performance
  Profiling, MCP Servers, Android Audio/Oboe/Whisper, Python API,
  Git/CI-CD, Testing/QA v1.2, C++/JUCE Audio, OSS Licensing/SBOM
  v1.2, MCP Tool Bridges & Multi-Agent, On-Device AI & Local LLMs,
  Godot 4, TypeScript MCP v1.1, Media/FFmpeg v1.1).
- Open PRs: **none** (verified live 8 Dec ~07:10 CST). The
  #53–#73 queue is fully merged (handbooks #55–#58, cognitive
  root #59, REPO_STATE #60, UVR5 Phase A #62, Wave 2/3 batches
  #61, #63–#68, #70–#73, splash #54).
- 0 open issues (verified live 8 Dec ~07:10 CST).
  `docs/qa/README.md` exists on main; `docs/qa/runs/` holds no
  records yet — no QA run attests main.

## Locked decisions

- **QA D15 — one JSON file per QA run** at
  `docs/qa/runs/<date>_<sha>.json`; status `pass | fail | flaky |
  quarantined`. Settled by Glenn, 6 Dec 2026. Overrides the Wave 5
  JSONL shape; the T2-01/T5-01 plan must be re-cut to it.
- **GGUF store — `Documents/.Sovereign_GGUFs` via SAF, never storage
  root.** Canonical for ALL Sovereign apps (Glenn, 6 Dec 2026,
  re-confirmed 7 Dec ~16:52 CST). TCS has zero on-device GGUF
  surface; the rule is recorded for any future reference.
- **Standing merge rule / auto-merge + auto-prune (Glenn, 7 Dec 2026
  ~17:17 CST):** merge only after CI verified green on the PR head
  AND MERGEABLE/CLEAN; mark drafts ready first; squash-merge; prune
  only after confirming the merge, as a separate step; red stays
  open. Applies to handbook and knowledge-base draft PRs too.
  Settles the LOOP_RULES open squash-vs-true-merge question in
  favour of squash going forward.
- **A-M2 is test-first.** The detection test (Pack 6 §6.4 dummy-buffer
  drive test + scoped operator-new counter) landed in PR #50
  (`tests/TcsDspTests.cpp`); ground truth was NOT obtained on this VM
  (host OOM killed the C++ build three times). Do not claim A-M2
  fixed until the test runs and passes. TSan does not catch A-M2;
  ASAN-green is never A-M2 proof.
- **WO-040+ do-not-build (Glenn, 6 Dec ~10:29 CST):** do NOT build
  the 808 sequencer / LAN Web Companion / Android-Oboe shell,
  INCLUDING B-M2 sub-block splitting (building it would pick the
  808 direction). Spec all three in the spec pack. B-M1 (adopt
  Tracktion's OOP VST scan) and D15 (per-run JSON) stay buildable.
- **Closeout decisions, 6 Dec 2026** — `docs/decisions/masterbook-closeout-2026-12-06.md`
  (QA D15, Geo D14, TS MCP D12, Godot D11, Federal D11, Flutter
  D1/C9, FFmpeg D2, GGUF canonical).
- **Handbook placement order (Glenn, 8 Dec ~00:15/00:17 CST):**
  "Place them all, we're keeping everything" / "Place everything
  in every repo everywhere" — every masterbook set identified as
  missing/belonging is placed as a draft PR; merges still only
  under the standing green+clean rule. Unplaceable items are held,
  not skipped silently.

## Active milestone — Wave 2 / Wave 3 + spec pack + state

The Dec-4 audit program found **~247 findings across 11 lenses**
(NOT RECONCILED). Wave 1 closed its buildable core (PRs #44–#50
merged). What remains:

- **Wave 2 — MERGED 8 Dec 2026 (fix round):** #63 B-PYHARD-B,
  #64 B-PYHARD-C, #66 B-DSP-A, #67 B-DSP-B, #68 B-M1 (OOP VST scan
  adopt), #69 D15 per-run record. B-808 is REMOVED from Wave 2
  per the WO-040+ mandate.
- **Wave 3 — MERGED 8 Dec 2026 (fix round):** #61 B-FACEPLATE,
  #65 B-GOLDENS-A, #70 B-GOLDENS-B, #71 B-LICENSING, #72 B-OBOE,
  #73 B-TESTS-B.
- **Spec pack, Phase 3 (Wave 2 section): LANDED** — 675 lines,
  specs W2-1…W2-15, all DECISION-GATED + WORKFLOW-BLOCKED +
  DEVICE-SIDE items, with real SHAs re-resolved live 8 Dec 2026
  — including the ctest step + `linux-sanitizers` job for the
  now-merged `tcs_tests` target (DRAFT-FOR-GLENN; workflow files
  are token-blocked from this VM).
- **REPO_STATE refresh:** `docs/REPO_STATE.md` refreshed 8 Dec
  2026 in the same PR as this file (main `458406f`). The 7 Dec
  snapshot in `docs/state/REPO_STATE-2026-12-07.md` is 21 merges
  behind.
- **Handbook queue: CLOSED** — #56, #57, #58 all merged 8 Dec
  2026; #54 splash merged too (`5ab34ff`). Library is 16 sets.
- **REA program:** pass 1 (top 10) + pass 2 (top 12) DONE,
  read-only research, reports in `docs/state/rea/` (PR #53).
  Building from any of it is gated on Glenn's go — and on the
  license decision (D7) first: Glenn named it 8 Dec 2026
  (private, personal use — `LICENSE` at repo root), so Spleeter
  (MIT) and sfizz (BSD-2-Clause) are now compatible with
  attribution; building from any of it is still gated on Glenn's
  go, and the Magenta copy turn is stopped on an execution-risk
  flag awaiting his call.

## Decision gates (Glenn's call — do not settle in a PR body)

- **D7 — TCS's own license DECIDED** (private, personal use,
  Glenn 8 Dec 2026). Upstream elections (JUCE AGPL vs commercial;
  Tracktion GPL vs commercial — two elections, not one) remain
  open. No longer gates permissive REA copies; GPL/AGPL stay
  ideas-only.
- **WO-040+ pick** — 808 sequencer vs LAN Web Companion vs
  Android/Oboe shell (vs none yet).
- **−16 LUFS default** (vs the current −14 LUFS default; streaming
  −14 / −1.0 dBTP vs game SFX/VO −16 / −1.5 dBTP split is the
  book's shape, Glenn's pin still open).
- **/MT vs /MD + VC++ redist**, **signing**, **Inno Setup +
  release.yml**, **JUCE 9.0.6 bump** (pin one patch behind),
  **APVTS vs ValueTree**, **LAN Companion go/no-go**, **Godot 4
  placement scope**, **M-D4 consolidate-75**, **Oboe route + D5
  pin**, **FFmpeg D2 pin** (−1.0 vs −1.5 dBTP tension between the
  Tracktion book and the FFmpeg book).
- **Workflow-blocked items** (one Glenn-applied patch, not three):
  B-P1 (permissions/concurrency/paths + QA-A + C-07 workflow half
  + D-N1 + D-N4), B-P3 release.yml, S-1 ASAN job, S-3 triggers,
  S-4 pip install, P-A6 license gate, M-P9 workflow half, T5-01
  commit-back, O-m1 Android CI job, QA-P sanitizer job, QA-K
  coverage step.
- Full list with options: the Phase 3 spec pack
  (`docs/state/local-model-specs-2026-12-04.md`, PR #53).

## Explicit non-goals

- Not a mobile app. No Android/Oboe APK shell until the WO-040+
  pick lands.
- No LAN Web Companion until its go/no-go lands
  (`docs/LAN_COMPANION_SECURITY_GATE.md` is a GATE, not a build
  plan).
- No 808 step-sequencer integration until the WO-040+ pick lands.
- No license invented (Glenn decided it: private, personal use —
  `LICENSE` at repo root), no REA copy landed, no workflow file
  edited from this VM.
- No claim from this VM about Windows runtime behavior, clean-PC
  install, ASAN (MSVC-only), or device legs — those are
  laptop/device gates.
- No re-freeze or release work (v2.3.0 ships only the `.zip`, no
  `SHA256SUMS.txt` — add on next release).
