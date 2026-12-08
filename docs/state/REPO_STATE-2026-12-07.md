# REPO_STATE — Toxic Creationz Studio — 2026-12-07

**Repo:** GhostMan612/toxic-creationz-studio — PUBLIC C++ app, JUCE 9.0.5 + Tracktion Engine, Windows/VS2022-targeted (CMake ≥ 3.22, C++20). "AI DAW and Generator."
**Snapshot date:** 2026-12-07 (evening CST). **Base main:** `59b5e1fb0a7e7ba869d589f308e54728d3a65616` (verified live 7 Dec ~18:45 CST).
**CI on base:** all 3 legs green — `build-and-smoke-test`, `linux-release`, `macos-release` (all completed/success).
**Open PRs:** 0. **Open issues:** 0. (Both verified live at snapshot time.)
**Handbooks on main:** 13 sets + README (`docs/handbooks/`). Complete — see §5.

## 1. Completion estimate (~65%, range 60–70% — estimate, not a measurement)

Denominator = the currently-defined work program: the shipped app, the handbook library, the audit-reconciliation batch program (Waves 1–3), the Phase 3 spec pack, REPO_STATE, the open decision list, and device/laptop verification. It excludes WO-040+ (unpicked — would move the denominator) and the two decision-gated handbook placements (Godot 4, TS MCP).

| Bucket | Estimate | Basis |
|---|---|---|
| Core app, WO-001–WO-039 (Phases 1–22, v2.3.0) | 100% shipped | 52 PRs merged, CI green |
| Handbook library | 100% | 13/13 sets placed and merged |
| Audit reconciliation | ~40–50% | Morning audit + Wave 1 merged; Waves 2–3 (12 items) unbuilt |
| REA research (passes 1–2) | 100% done | Building from findings: 0% — gated on Glenn's go |
| Spec pack, Phase 3 Wave 2 section | 0% | Not started |
| REPO_STATE refresh | 0% before this file | This file is the refresh |
| Open decisions | 0 of ~13 resolved | All Glenn's call (see §6) |
| Device / laptop verification | ~0–10% | Clean-PC install, real Windows run untested |

## 2. What is done

- Core app WO-001–WO-039 (Phases 1–22, v1.0.0–v2.3.0), 52 PRs merged, main green.
- Handbook library 13/13 placed and merged (PRs #23/#30–#33/#35–#39/#41/#42/#51, plus #52 GGUF-path correction).
- Morning audit + recon6 Wave 1 merged (PRs #20–#29, #34, #40, #44–#50).
- REA pass 1 + pass 2 done (see `docs/state/rea/`).
- GGUF shared store corrected to Documents/.Sovereign_GGUFs (PR #52, merged as `59b5e1f`).

## 3. What remains (VM-doable)

- **Wave 2 (6 items):** B-PYHARD-B (P-20, Q-04/F-08, Q-05, Q-06, B-02/C-08 de-echo, M-B1+M-B2), B-PYHARD-C (P-07, P-11, P-13, P-15, Q-09, Q-10, F-07, F-10 mechanism, F-12), B-DSP-A (P-08 bench harness, P-07 CPU poll, P-01 stage 1, P-09 guards), B-DSP-B (P-02–P-06, F-03, F-04, F-06+T-09+O-m16, F-14+T-10, T-04, T-05, P5-02 Opus measure-first), **B-M1** (adopt Tracktion's OOP VST scan — Zrythm policy shape per REA pass 2), **D15** (per-run JSON at `docs/qa/runs/<date>_<sha>.json` — script + docs half; commit-back workflow half is Glenn's).
- **Wave 3 (6 batches):** B-FACEPLATE, B-GOLDENS-A, B-GOLDENS-B, B-LICENSING (SBOM script + SHA256SUMS + version-from-tag; LICENSE.txt half blocked on D7), B-OBOE, B-TESTS-B.
- **Phase 3 spec pack, Wave 2 section** — append to the 225-line spec pack; includes the ctest step + linux-sanitizers job for the merged `tcs_tests` target (draft-for-Glenn).
- **REPO_STATE refresh** — this file is it.
- **Docs touches:** #31 stale FastMCP line, #42 killpg staleness, `##` heading re-leveling (OSS Licensing + MCP Tool Bridges README sections), `mcp/llm_router.py:18` still pins `qwen2.5:3b`.
- **REA builds (gated on Glenn's go):** 808 voice-stack synthesis, B-M1 Zrythm policy shape, autosave separation, loudness documentation/normalization, RT tripwire, AI-brain consent gate — all clean-room spec, no copied code.

By Wave 1's pace, Waves 2–3 are roughly twice Wave 1's volume. The VM's capabilities are not near exhaustion: the remaining buildable program is mostly VM-doable. The exhaustion point is after Waves 2–3 + spec pack + REPO_STATE land green — what remains then is decisions, workflow application, and Windows/device verification.

## 4. BLOCKER — no repo license

**TCS has NO license.** Verified live 7 Dec 2026: GitHub API license field is `null`, `/license` endpoint 404s, no LICENSE file in the repo at main `59b5e1f`. Consequence: REA auto-copy is BLOCKED — even the two would-be-copyable candidates (Spleeter, MIT; sfizz, BSD-2-Clause) stay gated until Glenn names a license. The other ten REA candidates are ideas-only regardless. Nothing was copied in REA pass 1 or 2. Unblocks only on Glenn's license decision.

## 5. Handbooks on main (13 sets — do NOT re-place)

SHA-256 shown as first 12 chars (inventory `three-repo-state-inventory-2026-12-07.md` §3b, verified live 7 Dec 2026).

| File | Size (B) | SHA-256 (first 12) |
|---|---|---:|
| `README.md` | 36,191 | `2560d5096739` |
| `android_audio_oboe_whisper_complete_masterbook_12_1mxg.pdf` | 1,794,661 | `2e059e0f874e` |
| `cpp_juce_audio_complete_masterbook_2_l0j0.pdf` | 1,841,859 | `6b2f2e309a5b` |
| `cpp_juce_master_handbook_expanded_6_packs_16_34p6.pdf` | 1,318,326 | `200eddb962ce` |
| `git_github_actions_complete_masterbook_5_xshs.pdf` | 1,604,153 | `55150905c264` |
| `local_ai_complete_masterbook_3_ib7k.pdf` | 1,721,385 | `01dbaed97445` |
| `mcp_servers_agent_orchestration_complete_masterbook_8_vmad.pdf` | 1,666,437 | `83816812da07` |
| `mcp_tool_bridges_multiagent_complete_masterbook_3_5mtm.pdf` | 1,410,129 | `dc74929ae603` |
| `oss_licensing_compliance_sbom_complete_masterbook_v1_1.pdf` | 1,494,330 | `6adb32e1da7b` |
| `performance_profiling_complete_masterbook_7_mxry.pdf` | 1,680,953 | `2d8fc4604747` |
| `python_api_complete_masterbook_0_i0le.pdf` | 1,926,359 | `550d88e3a114` |
| `tcs_tracktion_engine_ai_daw_complete_masterbook_10_44y2.pdf` | 1,769,546 | `7dd48b131166` |
| `testing_qa_complete_masterbook_v1_2.pdf` | 1,601,566 | `1a512ebdb2ec` |
| `windows_desktop_packaging_complete_masterbook_11_1x8h.pdf` | 1,827,629 | `d689206427be` |

## 6. Open decisions (Glenn's call — do not guess)

- **WO-040+ candidate:** 808 step-sequencer expansion vs LAN Web Companion vs Android/Oboe shell. (B-M2 sub-block splitting is part of the D7 voice-stack step — also not built without his call.)
- **TCS's own repo license** (see §4 — upstream of any REA copy).
- **D7:** JUCE + Tracktion licensing elections.
- **/MT vs /MD** + VC++ redistributable route (D1/D2); signing route; Inno Setup + `release.yml`.
- **JUCE 9.0.6 bump; APVTS vs ValueTree; −16 LUFS default.**
- **LAN Web Companion go/no-go** (gates the TS MCP placement); **Godot 4 placement**; MCP tool consolidation M-D4; Oboe route + D5 pin 1.11.2.

## 7. Laptop-only / device-only (not VM-doable)

- **Workflow edits** (token lacks `workflow` scope — Glenn's browser/laptop): ctest step + linux-sanitizers job, ASAN job (S-1), pip install (S-4), triggers (S-3), `release.yml` (B-P3), license gate (P-A6), T5-01 commit-back, sanitizer/coverage jobs. All exist as drafts-for-Glenn.
- **Real Windows run:** the app has never been run on real Windows hardware from here; the VM can't build or execute the Windows-targeted binary (host OOM-starved — `cc1plus` was OOM-killed 3×). CI builds it; only a Windows machine runs it.
- **Clean-PC install test:** the packaged ZIP ships zero VC++ DLLs and no redist step — it fails on a clean PC without the VC++ Redistributable. Verifying the fix needs a clean Windows box.
- **ASAN:** `TCS_ENABLE_ASAN` is MSVC-only with no CI job; D4 stays laptop/CI-gated.
- **No TCS device legs** (Windows desktop; the Android/Oboe shell is a WO-040+ candidate).

## 8. Standing rules (do not relitigate)

- **Merge rule:** merge ONLY after CI is verified green on the PR head AND the PR is MERGEABLE/CLEAN; mark drafts ready first; squash-merge; prune the branch ONLY after confirming the merge succeeded, as a separate step, never chained to the merge; red stays open. Auto-merge + auto-prune authorized 7 Dec ~17:17 CST (all green PRs, no per-PR approval card; report every merge + prune to the main chat). Repos with no CI (or a billing block) have nothing verifiably green.
- **GGUF canonical:** Documents/.Sovereign_GGUFs — `/storage/emulated/0/Documents/.Sovereign_GGUFs` — via SAF. Never the storage root (reversed 6 Dec, re-confirmed for every repo 7 Dec ~16:52 CST). New GGUF-loading projects adopt `~/workspace/shared-gguf-store/SPEC.md` from the start.
- **Execution-risk flag is a hard stop:** stop that action cleanly — no retry, no route-around — and report exactly what tripped.
- **Sovereign Mantle is off limits** for direct work.
- **QA D15:** one JSON file per run at `docs/qa/runs/<date>_<sha>.json`, status `pass | fail | flaky | quarantined`.

## 9. Triage notes (7 Dec 2026 state handoff)

- **(1) No REPO_STATE handoff dated 2026-12-07 existed** — this file is it. Newest prior state doc was the 2026-12-06 reconciliation.
- **(2) Blueprint SHA-12 "collision" resolved — the two files are DISTINCT.** `docs/blueprints/PHASE15-18-ROADMAP.md` full SHA-256 `87707b59c0a6e0dfce32dbde50c0162b427b8ea4152eed3d206d188380ffe29b` (2,106 B) vs `docs/blueprints/PHASE8-9-ROADMAP.md` full SHA-256 `2f339014ccaad89cf63e625a54daffb513984945d30b5e3449d4bd468734a9f5` (2,414 B). `cmp` differs at char 35, line 1. The inventory's identical SHA-12 prefix was a recording error — it duplicated PHASE8-9's prefix onto PHASE15-18's row; PHASE8-9's full hash matches the inventory exactly. Both files are already on main under `docs/blueprints/` — not duplicated into `docs/state/`.
- **(3) No-license blocker carried** — see §4.
- **Inventory drift:** the 2026-12-06 reconciliation was 108,187 B at inventory time (18:20 CST) and 109,390 B at placement (SHA-256 `37b937fd7f3e5b6e137e59b2dd4e609292484da1562cc45625e7b39216c31cf0`); growth is the appended check-in + standing-order entries. The placed copy is a snapshot; the live log continues at `~/workspace/toxic-creationz-reconciliation-2026-12-06.md`.
- **Audit workdirs** (`toxic-audit-*/toxic-hb-*/toxic-recon6-*`) overlap the 11 root audit files — root files are canonical and placed; workdirs are NOT placed. `toxic-verify/` per-file inventory is UNVERIFIED — NOT placed. No overlay files (`soul.md` / `intent.md` / `memory.md` / `brain.md`) exist for TCS — none authored.

## 10. Placed state (this PR)

See `docs/state/README.md` — the live-state index. Placed under `docs/state/`: this file, `README.md`, `rea/` (REA passes 1–2), `reconciliation-2026-12-04.md`, `reconciliation-2026-12-06.md` (snapshot), `local-model-specs-2026-12-04.md`, `sweep-2026-12-07.md`, `audits/` (11 root audit files).
