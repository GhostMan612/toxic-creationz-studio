<!-- Genesis: new file, 8 Dec 2026 — Toxic Creationz Studio repo-root cognitive file, 4-file protocol. -->
# memory.md — Toxic Creationz Studio

**What this file is.** Toxic Creationz Studio's repo-root cognitive file
under the 4-file Cognitive Root Protocol. A compact snapshot of verified
state: main SHA, test counts, open audit items, post-mortems. Updated
post-merge or on a milestone — not on every PR. Distinct from the Codex
Brain skill and from the Drive/SQLite Codex store. If this file
disagrees with `docs/SHARED_BRIEF.md`, `docs/REPO_STATE.md`, or the
standing merge rule, those win — see `soul.md` for the precedence
ladder.

**Snapshot date:** 8 Dec 2026. Main verified live ~07:10 CST.

**For changing state, read `docs/state/README.md`** — the live-state
index. It landed on main with PR #53 (merged 8 Dec 2026 as
`97bf8eff`, branch `docs/state-2026-12-07`, head
`e7e7fd7c1d95d88edd233df1af698b0fb8e1065b`). Open-PR states, CI
results, and the decision list go stale within hours; they live
there, not here. This file carries only the slow-moving facts.
The on-main `docs/REPO_STATE.md` was refreshed 8 Dec 2026 in the
same PR as this file (main `458406f`); the 7 Dec snapshot in
`docs/state/REPO_STATE-2026-12-07.md` is now 21 merges behind — do
not cite it as current.

## Verified main

- Main: `458406f29cc71387f9875443a13513ba6004c8c6` —
  "fix(w3-oboe): O-M1 link closure, O-M3 storage root, O-M5
  file-path commit, O-m3 16KB, O-M8 dropped-plugin report, O-M4
  streamed test + port-doc fixes (#72)", squash-merged 8 Dec 2026
  ~07:04 CST. CI was green on the PR head before merge (all 3
  legs).
- WO-001–WO-039 merged; tag `v2.3.0`. 16 handbook sets on main.
- Open PRs (verified live 8 Dec ~07:10 CST): **none.** The
  #53–#73 queue is fully merged (handbooks #55–#58, cognitive
  root #59, REPO_STATE #60, UVR5 Phase A #62, Wave 2/3 batches
  #61, #63–#68, #70–#73, splash #54). 0 open issues.

## Test counts (verified)

- Python suite (`mcp/test_mcp_server.py`): **202 tests, OK**
  (last verified 8 Dec 2026 on the #72 pre-merge tree — 173
  baseline + 29 new; no fresh main run yet, the shared clone is
  not on main).
- Catch2 `tcs_tests` target (PR #50, merged): 5-test seed slice +
  A-M2 detection test + A-03/A-04 barrier tests + QA-O fast-fail
  test. **No workflow runs `tcs_tests` yet** — the ctest step +
  `linux-sanitizers` job are workflow changes the VM token cannot
  push (DRAFT-FOR-GLENN). CI builds the target on Windows only;
  cross-platform CI never builds it.
- C++ compile + Windows smoke are CI-only (no toolchain on this
  VM). A local suite run never substitutes for CI.

## Open audit items (Dec-4 program; verdict NOT RECONCILED)

- **~247 findings across 11 lenses** (morning + expanded +
  consolidated 5-lens + Oboe + Python API + Git/CI-CD + QA +
  JUCE Audio + Batch C + Wave 4/5 deltas). Detail in
  `docs/state/audits/` (PR #53). Wave 1 closed its buildable core
  (PRs #44–#50 merged); Waves 2–3 closed theirs too (fix round,
  8 Dec 2026: #61, #63–#68, #70–#73, plus #69 D15 record);
  what remains is DECISION-GATED, WORKFLOW-BLOCKED, DEVICE-SIDE,
  or DO-NOT-BUILD.
- Sharpest open items: **A-M2** (per-block heap Strings on the
  audio thread — detection test landed, ground truth NOT obtained);
  **D4/D5/D6 NOT closed** (ASAN option still OFF with no CI job; no
  C++ test target running in CI; no pip install in workflows);
  **T2-01/T5-01** (`docs/qa/README.md` exists on main, D15 shape
  documented, but `docs/qa/runs/` holds no records yet — no QA run
  attests main; the commit-back workflow half is still spec W2-7);
  **A-M1** is FIXED at the sampler level by the suspend protocol
  — do not re-fix; **B-M1 MERGED** (#68, `6c85018e` — out-of-
  process VST scan adopted; reference was Zrythm's
  `out_of_process_scanner`, 6 s per-plugin timeout; do NOT copy
  JUCE AudioPluginHost's scan loop, it `continue`s forever on
  poll timeout).
- Sound areas — do not re-litigate without new evidence: the #44
  round-5 epoch diagnosis (undo-time-only; count growth is
  bookkeeping, not an edit); the #45/#47 guard-shape fixes
  (WO-023/WO-024 smoke blocks, not the guards, were the outliers);
  the #48 M-D10 catch (per-operation retry budget of 2, not
  per-leg); the #47 Python 3.10 `asyncio.TimeoutError` identity
  (test-only, Linux runner is 3.10); the OSS C1 correction (JUCE
  AGPL, Tracktion GPL-or-later).

## Hardware / environment quirks

- **This VM has no C++ toolchain, no Java/Android SDK, no device.**
  C++ builds, Windows smoke, ASAN (MSVC-only), clean-PC install,
  and device legs cannot run here. Flutter 3.47.7 exists at
  `~/workspace/flutter-sdk/flutter/bin/flutter` on the VM, but TCS
  is not a Flutter app — that SDK is irrelevant here.
- **`/tmp` on this VM is wiped mid-task and nearly full** — keep
  working files under `~/workspace/`, never `/tmp`. (`flutter
  test` needs `TMPDIR=~/workspace/...` + `--concurrency=1` on
  this VM; same stall signature applies to any large build.)
- **Host OOM kills C++ builds here** (load 18–24 from other
  agents' processes; `cc1plus` OOM-killed 3 times on the #50
  build). Do not attempt a full JUCE/Tracktion build on this VM;
  CI is the build gate.
- **GitHub API token lacks `workflow` scope** — workflow edits
  404 on tree creation; Glenn's browser/laptop route only.
  The raw REST merge endpoint 404s on this token too — use
  `gh pr merge --squash`. Draft PRs cannot merge via the API at
  all — mark ready first (`gh pr ready`).
- **Windows CI legs run 20–32 min**; `sleep 240` execs background
  reliably, longer sleeps get SIGTERM'd — poll in 240 s chunks.
- **Moto G 5G (2025)** is the device leg for TCS-adjacent mobile
  work; zero device evidence on it yet for TCS itself.

## Post-mortems (durable lessons, earned the hard way)

1. **Never chain a branch delete after a merge.** 4 Dec 2026: a
   failed draft-PR merge was followed by the chained delete, which
   removed PR #23's head branch and auto-closed the PR. Prune only
   after confirming the merge, as a separate step.
2. **Never merge on a fabricated padded SHA.** Merges were attempted
   with invented `--match-head-commit` SHAs; GitHub rejected both,
   nothing merged. Copy SHAs verbatim from tool output only — and
   the Git Data API 404s on short SHAs; full 40-character SHAs
   everywhere.
3. **A handbook merge silently dropped the index.** PR #25's merge
   dropped the handbook index + 4 entries; the next chain audit
   caught it. Sequential handbook PRs collide on
   `docs/handbooks/README.md` (add/add): only the first merges
   cleanly; the rest need rebase + cumulative README handling.
   That is the known pattern, not a new problem.
4. **CI on the PR head alone does not catch cross-batch semantic
   conflicts.** #48's M-D10 catch proved it: run a local
   merge-check (merge locally + run the Python suite) before
   merging any batch whose files overlap an already-merged batch.
5. **Draft PRs cannot merge via the API.** Mark ready first
   (`gh pr ready N`), then squash-merge. `gh pr view` head reads
   can lag a force-push by seconds — re-check before acting.
6. **The execution-risk flag is a hard stop.** It trips
   intermittently on git fetch/checkout/merge, sometimes even on
   read-only checks. Stop cleanly, no retry, no route-around;
   report exactly what tripped + the resume point. Proven
   workarounds: no-fetch from a clone already on the branch, the
   GitHub API route with JSON payload files via `--input`, or the
   laptop/browser route.

## Decisions still Glenn's (do not settle in a PR body)

- **D7** — TCS's own license DECIDED (Glenn, main chat 8 Dec 2026
  ~18:50 CST): private, personal use (`LICENSE` at repo root).
  The upstream elections (JUCE AGPL vs commercial; Tracktion GPL
  vs commercial) remain open — no commercial licence recorded.
  REA copy is no longer license-blocked for permissive code with
  attribution; the Magenta copy turn is stopped on an
  execution-risk flag awaiting Glenn's call.
- **WO-040+ pick** — 808 sequencer vs LAN Web Companion vs
  Android/Oboe shell.
- **−16 LUFS default**; **/MT vs /MD + redist**; **signing**;
  **Inno Setup + release.yml**; **JUCE 9.0.6**; **APVTS vs
  ValueTree**; **LAN Companion go/no-go**; **Godot 4 placement
  scope** (engine-side reference placed as #55; the TC-16
  domain-book commissions are still Glenn's call); **M-D4**;
  **Oboe route + D5 pin**; **FFmpeg D2 pin**.
- **Workflow-blocked patch** (one Glenn-applied patch): B-P1,
  B-P3, S-1, S-3, S-4, P-A6, M-P9, T5-01, O-m1, QA-P, QA-K.
- Full list with options: the Phase 3 spec pack
  (`docs/state/local-model-specs-2026-12-04.md`, PR #53 — a
  snapshot; the live pack is 675 lines, specs W2-1…W2-15).

## Standing rules (pointers, not copies)

- Shared GGUF store: `Documents/.Sovereign_GGUFs` via SAF, never
  storage root. TCS has zero on-device GGUF surface.
- Merge rule: green CI on the head + MERGEABLE/CLEAN, drafts ready
  first, squash-merge, prune after confirming, red stays open.
- JUCE 9.0.5 AGPL-3.0-only; Tracktion GPL-3.0-or-later; TCS
  license is private, personal use (`LICENSE`). DAW IPC
  `127.0.0.1:9450`; Ollama `127.0.0.1:11450`;
  −14 LUFS default.
