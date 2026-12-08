# Wave 4 v1.1 Delta Tracks — Toxic Creationz Studio

- **Repo:** GhostMan612/toxic-creationz-studio, worktree `~/workspace/toxic-audit-wave4-delta`, detached at main `f60e30e` (PR #40 merged — the -Werror list fix + sync test)
- **Date:** 2026-12-05
- **Books:** OSS Licensing / Compliance / SBOM 10-Pack **v1.1** (notes `~/workspace/research_notes/oss-licensing-compliance-sbom-master-handbook-notes.md`, v1.1 section; draft PR #41, head `2cf4847`) and Testing & QA 10-Pack **v1.1** (notes `~/workspace/research_notes/qa-master-handbook-notes.md`, "Changelog — 10-pack v1 → v1.1"; draft PR #38, head `583847a`)
- **Method:** Read-only. No branches, commits, PRs, or merges. Two parallel delta tracks (Track 1 OSS v1.1, Track 2 QA v1.1), each against its v1 baseline only. Full track files: `~/workspace/toxic-verify/audit-wave4-delta/track-1-oss-v11.md`, `~/workspace/toxic-verify/audit-wave4-delta/track-2-qa-v11.md`.
- **Python suite run live: 114 tests, OK** (Track 2, from the worktree; coordinator baseline 114 OK, matches — QA-lens baseline was 113 at `3b6f84c`; +1 test landed with PRs #28–#40).
- **Verdict: NOT RECONCILED — no green light.**

## Counts

| Track | MAJOR | MINOR | Total |
|---|---|---|---|
| Track 1 — OSS Licensing v1.1 | 1 | 3 | 4 |
| Track 2 — QA v1.1 | 0 | 1 | 1 |
| **Consolidated (distinct new findings)** | **1** | **4** | **5** |
| DELTAs (verdict changes on v1 / Batch C / QA-lens items) | 2 (DELTA-T1-01 on C1; DELTA-T1-03 on C3) | — | 2 |
| Verified-no-finding entries | — | 3 | — |

Severity rule as briefed: MAJOR = user-data risk, legal/distribution risk, or a broken locked invariant; MINOR = everything else.

## Headline — lead with the C1 re-verification

**The v1.1 "fix" is wrong for JUCE, in the opposite direction from the v1 error. VERIFIED three ways at the pinned commit by Track 1, and independently re-verified by the coordinator just now by live fetch at the exact pins.**

- v1 said "JUCE/Tracktion AGPLv3 vs. Commercial" — right for JUCE, wrong for Tracktion.
- v1.1 says "JUCE/Tracktion GPLv3 vs. Commercial" and "GPLv3 (not AGPLv3—no SaaS network-use trigger)" — right for Tracktion, **wrong for JUCE**.
- Correct correction, restated: **JUCE 9.0.5 (`d60b7a7`): AGPL-3.0-only OR commercial. Tracktion (`c629312`): GPL-3.0-or-later OR commercial.**
- **The AGPL §13 consequence from Batch C DELTA-A1 STANDS.** Nothing about §13 falls on this verification — the v1.1 wording would make it never be asked at all. Whether §13 is *triggered* by TCS's loopback-only IPC (`127.0.0.1:9450`, Ollama `127.0.0.1:11450`) remains a qualified-review question, not settled here.
- The notes file itself is now wrong in three places (C1 correction text, TCS fit-table row, v1.1 Sites 1–2 "C1 FIXED" verdict) — flagged for correction in T1-01; the repo itself contains no "JUCE GPLv3" string.

Coordinator's independent re-verification (live fetch, 5 Dec 2026):

- JUCE `LICENSE.md` at `d60b7a78030661574a615b586d9325ba7a7fa7dd`: *"The JUCE Framework modules are dual-licensed under the AGPLv3 and the commercial JUCE licence."*
- Tracktion `LICENSE.md` at `c6293127cdc0a8488aea2ae0907f4709ee89c228`: *"Tracktion Engine is published under a dual GPL3 (or later)/Commercial license."*

---

## §1 — Track 1 findings: OSS Licensing v1.1

### T1-01 — MAJOR, NEW — v1.1 "C1 fix" is a book regression: JUCE is AGPLv3, not GPLv3 — DELTA overturning the notes' C1 correction

**VERIFIED** — re-fetched live 5 Dec 2026 at the exact pins Batch C used (submodules uninitialized in this clone, so all evidence is remote fetch, not local tree):

| Source | Pin | Evidence |
|---|---|---|
| JUCE `LICENSE.md` | `d60b7a78030661574a615b586d9325ba7a7fa7dd` | L8–L12: "The JUCE Framework modules are dual-licensed under the [AGPLv3](https://www.gnu.org/licenses/agpl-3.0.en.html) and the commercial [JUCE licence](https://juce.com/legal/juce-9-licence/)". L18–L22 repeat the AGPLv3 framing. URL: `https://raw.githubusercontent.com/juce-framework/JUCE/d60b7a78030661574a615b586d9325ba7a7fa7dd/LICENSE.md` |
| JUCE root `CMakeLists.txt` | same pin | L46–L48: "# You may also use this code under the terms of the AGPLv3: # https://www.gnu.org/licenses/agpl-3.0.en.html" |
| JUCE `JUCE.spdx.json` | same pin | L42–L44 (top-level package): `"licenseConcluded": "AGPL-3.0-only OR LicenseRef-JUCE-Commercial"`, `"name": "JUCE-9.0.5"`; same string repeats per module (e.g. `juce_core` L304–L306, `juce_audio_processors` L208–L210) |
| Tracktion `LICENSE.md` | `c6293127cdc0a8488aea2ae0907f4709ee89c228` | L3–L4: "Tracktion Engine is published under a dual [GPL3 (or later)](https://www.gnu.org/licenses/gpl-3.0.en.html)/[Commercial license](https://www.tracktion.com/develop/tracktion-engine)" |

Corroboration: JUCE 8 was already AGPLv3/commercial — the GPLv3 era ended with JUCE 7 (Batch C). The v1.1 book's parenthetical "(not AGPLv3—no SaaS network-use trigger)" is therefore exactly backwards for the JUCE half: AGPLv3 §13 *is* the network-use trigger, and it *does* apply to the JUCE half of the combined work.

**What v1.1 got right:** the Tracktion half. The v1 label "AGPLv3" was wrong for Tracktion; v1.1's "GPLv3" is right for Tracktion. The error is that v1.1 applied one family to both frameworks. The correct correction is split, not uniform.

**Why MAJOR:** it changes the copyleft family of the largest dependency in the build, re-opens the AGPL §13 network question for TCS's loopback IPC/MCP surfaces, and invalidates a correction the programme treats as settled — now in the opposite direction. Any gate/waiver written against "GPLv3-only" (including a future Pack 9 gate — see T1-04 / Batch C A-m7) would misclassify JUCE.

**AGPL §13 — STANDS or falls: STANDS.** DELTA-A1's §13 consequence stands on this verification. The combined work (statically-linked exe, `CMakeLists.txt:111` JUCE + `:114-118` Tracktion) is AGPLv3 (JUCE) + GPLv3-or-later (Tracktion) IF no commercial licence is held for either. Whether §13 is triggered by the loopback-only surfaces is a qualified-review question, unchanged from Batch C.

**Notes-file damage (part of this finding):** the notes file was NOT corrected by v1.1 — it now contradicts the verified facts in three places, all still reading "GPLv3" for JUCE:

1. Corrections **C1** (v1 section): "Both are GPLv3/commercial dual." — wrong for JUCE.
2. Repo fit table, TCS row: "JUCE 9.0.5 + Tracktion, GPLv3/commercial dual" — wrong for JUCE.
3. v1.1 section, Sites 1–2: "C1 FIXED" / "The book now corrects the family AND names why it matters (no AGPL network-use trigger)" — the family correction is wrong for JUCE, and the "no network-use trigger" reasoning is inverted for the JUCE half. The v1.1 section's further claim, "The book's two fixes agree with the already-verified repo facts", is wrong for this fix: the ingest spot-check verified only that Tagger's LICENSE is still GPL-3.0 and TCS main is still `f60e30e` — it did not re-fetch either upstream LICENSE.md.

The repo itself does **not** contain the v1.1 error: `grep -rniE 'juce.*gplv?3|gpl.*juce' docs/ README.md CMakeLists.txt` returns nothing naming JUCE as GPLv3. The closest repo line, `docs/SHARED_BRIEF.md:339` ("remains cleanly AGPLv3/GPLv3-compliant during R&D…"), names both families and is the subject of Batch C A-m6 (asserted compliance without evidence) — it is not the book's error, and v1.1's GPLv3-only wording would make that line look wrong when it is in fact closer to correct than the book now is.

**Draft PR plan P-T1-01 (docs-only; folds into Batch C P-A1, do not open a second docs PR):**
- Scope: `docs/SHARED_BRIEF.md` (:339 rewrite per Batch C P-A8) + new `docs/LICENSE-ELECTION.md` (per Batch C P-A1). No code, no workflow, no licence *choice* — the election stays undecided pending D7.
- Content: JUCE 9.0.5 AGPL-3.0-only OR commercial (pin `d60b7a7`, three upstream URLs above); Tracktion GPL-3.0-or-later OR commercial (pin `c629312`, LICENSE.md URL above); explicit statement that the v1.1 book's "GPLv3 (not AGPLv3)" wording is wrong for JUCE and must not be cited; §13 noted as an open qualified-review question for the loopback IPC surfaces, not as triggered and not as dismissed.
- Acceptance: no `JUCE … GPLv3` string remains in the repo (grep); the election file names both horns, both pins, and the D7 decision; no "compliant" assertion remains without a cited artefact (Batch C A-m6 acceptance, unchanged).
- Verification: `grep -rniE 'juce.*gplv?3|gpl.*juce' docs/ README.md CMakeLists.txt` returns only the corrected AGPL wording; upstream URLs re-fetched at the pins return the same licence lines.
- Notes-file correction (parent coordinator owns the notes file, not a repo PR): C1 correction text → split JUCE AGPLv3 / Tracktion GPLv3; TCS fit-table row → same split; v1.1 Sites 1–2 verdict → "C1 fix WRONG for JUCE (book regression), right for Tracktion only". Do not re-issue the v1.1 PDF placement on the strength of the v1.1 section as written.
- Sequence: independent of D7's decision; do not merge the election half until Glenn decides D7 (Batch C P-A1 note, unchanged).

### T1-02 — MINOR — C2 partially fixed: the fragment is answered, the SHAs are still placeholders (verified against the v1.1 text as quoted in the notes)

**VERIFIED (against the notes' quotation of the v1.1 Pack 9 workflow).** The v1.1 text as quoted in the notes' v1.1 Site 3:

- Fragment charge — **substantially answered**: `on: [pull_request, push]` trigger added (note: `push` included, so the gate runs on push to main too, not PR-only); `jobs:` + complete step list + checkout present; header comment now "(Complete, SHA-Pinned Fail-Closed CI Gate)".
- SHA charge — **only half-answered**: all three actions are pinned as `@<40-char-commit-sha>` **placeholders** with inline warnings (checkout "# pin exact commit SHA (never @v4)", sbom-action "# CycloneDX 1.7 JSON (never @v0)", trivy-action "# never @master!"). A placeholder is not a pin. The workflow still cannot be copied verbatim; real 40-char SHAs must be resolved first (D11 — resolved in this track, §4).
- Still missing: a `name:` line, a `permissions:` block, and step `name:` labels (steps are now bare `- uses:` lines). No JDK/Android setup was added — correctly, since a pure SBOM/license gate needs none.
- Why MINOR: a placeholder cannot be pasted into CI by accident and go green — it fails loudly at parse time — so this is a completeness gap, not a silent fail-open. It blocks landing the gate, it does not misclassify anything.

**Draft PR plan P-T1-02 (folds into Batch C P-A6, the Pack 9 gate PR — one Glenn-applied patch, not two; DRAFT-FOR-GLENN — workflow files are token-blocked from this VM):**
- Scope: new workflow file (or a job folded into the combined hardening PR) + `.license-waivers.json` (see T1-04). Use the D11 SHAs from §4, not the book's placeholders; add `name:`, `permissions: contents: read` (minimum; extend only if the SBOM-upload step needs more, and record why), and step `name:` labels.
- Acceptance: `zizmor` reports 0 `unpinned-uses` on the new file; a PR adding a GPL Python dep goes red; the gate PR's own CI run is green *because of* the waivers, not in spite of them (T1-04).
- Verification: `zizmor` + `actionlint` on the PR head; a scratch PR with a forbidden dep, observed red. Re-resolve the SHAs at PR-build time against the tags in §4 — do not copy blindly if upstream moved.

### T1-03 — MINOR — C3 re-characterised (DELTA): the severity filter DOES apply to license findings — the gate fails on GPL/AGPL, but NOT on Unknown (and not on MEDIUM reciprocal licences)

**VERIFIED against Trivy's own docs and source — this overturns the v1 premise in part.** Batch C's C3 (and A-m3) said Trivy licence findings "carry no severity", so `severity: "HIGH,CRITICAL"` next to `scanners: "license"` was "either ignored or makes the gate silently pass". That premise is wrong. What Trivy actually does:

1. **License findings DO carry a severity.** Trivy's license scanner classifies each licence (Google License Classification) and maps classification → severity. Official docs, `docs/guide/scanner/license.md` (fetched live from `aquasecurity/trivy` main): "License checking classifies the identified licenses and maps the classification to severity." Table: Forbidden → CRITICAL; Restricted → HIGH; Reciprocal → MEDIUM; Notice → LOW; Permissive → LOW; Unencumbered → LOW; Unknown → UNKNOWN.
2. **Severity filtering supports the license scanner.** Official docs, `https://trivy.dev/docs/v0.71/guide/configuration/filtering/` (fetched live): "By Severity" table lists License ✓ alongside Vulnerability, Misconfiguration, Secret. `trivy-action`'s `action.yaml` passes its `severity` input through to the Trivy CLI (`--severity`), default `UNKNOWN,LOW,MEDIUM,HIGH,CRITICAL`.
3. **The category assignments (source, `pkg/licensing/expression/category.go`, fetched live from `aquasecurity/trivy` main):** `ForbiddenLicenses` includes `AGPL-1.0`, `AGPL-3.0`, `CC-BY-NC-*`, `CC-BY-NC-ND-*`, `CC-BY-NC-SA-*`; `RestrictedLicenses` includes `GPL-1.0/2.0/3.0`, `LGPL-2.0/2.1/3.0`, `CC-BY-SA-*`; `ReciprocalLicenses` includes `MPL-1.0/1.1/2.0`, `EPL-1.0/2.0`, `CDDL-1.0/1.1`. So: AGPL-3.0 → Forbidden → **CRITICAL**; GPL-3.0 and LGPL-2.1 → Restricted → **HIGH**; MPL-2.0 → Reciprocal → **MEDIUM**; unrecognised → Unknown → **UNKNOWN**.
4. **What happens if the step is copied into the Pack 9 gate as printed** (`scanners: "license"`, `severity: "HIGH,CRITICAL"`, `exit-code: "1"`): the severity filter is honoured, not ignored. The gate **fails (exit 1)** on any detected AGPL-3.0/CC-BY-NC (CRITICAL) or GPL-3.0/LGPL (HIGH) licence in the scanned SBOM — i.e. it fails closed on exactly the headline copyleft the book targets, including TCS's own JUCE (AGPL-3.0 → CRITICAL) and Tracktion (GPL-3.0 → HIGH) if they ever appear in the scanned SBOM. It does **not** silently pass.
5. **The remaining error, narrowed:** the filter **drops** everything outside HIGH/CRITICAL — so the book's own comment "# Blocks PR on GPL/AGPL/CC-BY-NC/Unknown!" is **false for Unknown**: an `UNKNOWN`/`NOASSERTION` licence is filtered out before the exit-code decision and never fails the gate. MEDIUM reciprocal licences (MPL-2.0, EPL-2.0, CDDL-1.0) likewise pass silently, although Pack 9's own tiers put MPL-2.0/LGPL in "Review Required" — LGPL is caught (HIGH) but MPL-2.0 is not (MEDIUM). The gate as printed is therefore fail-closed for strong copyleft and fail-open for unknown and reciprocal licences, while its comment claims the opposite for Unknown.

Why MINOR (same tier as Batch C A-m3, re-characterised rather than upgraded): the headline GPL/AGPL blocking works as printed; the hole is the Unknown/reciprocal tail, which the waiver/policy design (T1-04) must close explicitly. It is a gate-correctness defect, not a distribution event.

**Draft PR plan P-T1-03 (folds into Batch C P-A6 — one gate PR; DRAFT-FOR-GLENN):**
- Scope: the Trivy step in the Pack 9 gate only.
- Content: keep `scanners: "license"` with `exit-code: 1`, but replace the book's severity line with an explicit, commented policy: either (a) `severity: "UNKNOWN,HIGH,CRITICAL"` so Unknown findings fail the gate (the book's stated intent), with a comment stating MEDIUM reciprocal licences (MPL-2.0/EPL-2.0/CDDL) intentionally pass this step and are handled by the Review-Required tier + `.license-waivers.json`; or (b) drop `severity:` entirely (Trivy's default is all severities) and let the policy tiers + waivers decide — record which option was chosen and why in the PR body. Do **not** copy `severity: "HIGH,CRITICAL"` with the book's comment.
- Acceptance: a scratch SBOM containing (i) a GPL-3.0 dep, (ii) an AGPL-3.0 dep, (iii) an UNKNOWN/NOASSERTION dep each fails the gate; a scratch SBOM containing only MPL-2.0 is documented as passing this step and routed to Review Required.
- Verification: run the gate workflow against synthetic SBOM fixtures (GPL / AGPL / UNKNOWN / MPL-only) on a scratch branch and record the exit codes; cite the Trivy docs/source lines above in the PR body. Trivy was not run live on this VM (no Trivy binary here) — the behaviour claim rests on the docs + source above, and the fixture run is the PR's acceptance test, not this track's.

### T1-04 — MINOR — C5 partially fixed: the carve-out is named, not designed — and for TCS it is the wrong carve-out (engine deps, not a GPL-first repo)

**VERIFIED (against the notes' quotation of the v1.1 Pack 9 text + the v1.1 diff statement).** The v1.1 change is real but parenthetical:

- Hard Block tier outcome: "Fails PR immediately; must swap dep or isolate process" → "Fails PR (exempt own GPL-3.0 on GPLv3-by-design repos)".
- Trivy step exit-code comment: "# Blocks PR on GPL/AGPL/CC-BY-NC/Unknown!" → "# For GPLv3-by-design repos, allowlist own GPL-3.0 in policy".
- What is still missing: no allowlist snippet, no `.license-waivers.json` entry shape, no statement of how the exemption is expressed in Trivy config (custom `license:` classification in `trivy.yaml`, `--ignored-licenses`, or a waiver file the gate reads — the book picks none). The mechanism does not exist; the exemption is a parenthetical.
- **Pack 10 still reads as unconditional in v1.1 — confirmed:** the notes' diff states Packs 1–5, 7, 8, and 10 are text-identical in v1.1, so the decoder row ("Block GPL/research deps on pull requests — Fail-closed Trivy SBOM license scan") and Golden Rule 9 ("block GPL-*, AGPL-*, CC-BY-NC*, and NOASSERTION before code merges to main") are unchanged. A reader who follows Pack 10 alone still blocks GPL-* with no exception.
- **For TCS specifically, the v1.1 parenthetical does not help at all.** The carve-out is for a repo's *own* GPL-3.0 code on a GPLv3-by-design repo (Tagger: root LICENSE is GPL-3.0, LICENSES.md documents the deliberate GPL FFmpeg build). TCS is not GPL-first by design: TCS's own code has **no licence at all** (Batch C A-M2 — no root LICENSE, NOTICE, or THIRD_PARTY_LICENSES; verified again this track: root listing shows no LICENSE/NOTICE/THIRD_PARTY/SBOM/`.license-waivers.json` files), so there is no "own GPL-3.0" to exempt. The carve-out TCS needs is for its **engine dependencies** — JUCE AGPL-3.0-only, Tracktion GPL-3.0-or-later, SoundTouch LGPL-2.1 (Batch C A-m7, verified: `CMakeLists.txt:155` and `:321` enable SoundTouch in both targets) — keyed to D7's election, until D7 is decided. The v1.1 parenthetical names neither the engine deps nor the election linkage.
- Why MINOR: this is a policy-design gap in a gate that does not exist yet (Batch C C13: zero licence/SBOM CI gates in the repo — re-confirmed this track: zero `trivy|syft|pip-licenses|reuse|sbom|license.*scan` hits in `.github/workflows/`). Nothing is blocked or misclassified today; the gap bites only when the gate lands.

**Draft PR plan P-T1-04 (folds into Batch C P-A6 — one gate PR; DRAFT-FOR-GLENN):**
- Scope: `.license-waivers.json` (new) + the policy tiers in the gate workflow. No code.
- Content: PURL-pinned waiver entries for JUCE (`pkg:github/juce-framework/JUCE@d60b7a7…`), Tracktion, and SoundTouch, each with justification + expiry tied to D7, and the policy tiers putting "engine deps as waived" in Review Required, not Hard Block (Batch C A-m7 plan, unchanged). The waiver file must name the D7 decision that will retire each entry. Separately, record the Tagger carve-out mechanism shape in D12 (§4) — it is a Tagger-side design, not a TCS finding.
- Acceptance: the gate PR's own CI run is green *because of* the waivers, not in spite of them; a PR adding a *new* GPL dep (not on the waiver list) goes red.
- Verification: as P-A6 (zizmor + actionlint + scratch forbidden-dep PR, observed red).

### §1.5 — License-key tracking (v1.1 wording drop) — verified, no change for TCS

The v1.1 Pack 6 callout drops "and license keys" ("Track revenue thresholds explicitly" vs v1's "Track revenue thresholds and license keys explicitly"). **Confirmed: the drop changes nothing for TCS.**

- Repo grep at `f60e30e` (`license.?key|commercial licen|revenue threshold` across `docs/`, `README.md`, `CMakeLists.txt`, `.gitmodules`): **zero hits** for "license key", "commercial license", or "revenue threshold" anywhere. The only licence-family hit in the repo is `docs/SHARED_BRIEF.md:339` (AGPLv3/GPLv3, see T1-01). There is no license-key record, no commercial-licence record, and no revenue-threshold record in the repo — the same position Batch C filed as D7 ("no record visible in the repo; do NOT assume Glenn lacks one — it is unverified").
- The v1 lens's license-key tracking therefore still stands as a repo-side practice to be established (D7), and the book no longer reminds the reader to do it. That is a wording loss in the book, not a repo change.
- **D7 unchanged by v1.1:** the two-election JUCE/Tracktion commercial-vs-open-source question stands exactly as Batch C framed it — now sharpened by T1-01 into two *separate* elections (JUCE AGPLv3-vs-commercial; Tracktion GPLv3-vs-commercial), not one.

---

## §2 — Track 2 findings: QA v1.1

### QA-M14 — Verified-no-finding (both halves)

**Android surface: VERIFIED ABSENT.** TCS is a C++ JUCE desktop DAW. There is no Android Activity, no Compose, no SavedStateHandle anywhere in the repo:

```
grep -rn "ActivityScenario|StateRestorationTester|SavedStateHandle|rememberSaveable" --exclude-dir=third_party .
→ zero hits (all four terms)

grep -rn "recreate()" src/ mcp/
→ zero hits
```

QA-M14 as written is an Android-only gap with **no TCS surface**. The odd placement (rotation is a Pack 3 topic, landed on Pack 9) does not matter for TCS — there is no Pack 3 E2E/device surface in this repo for it to have landed on either.

**Desktop analogue: VERIFIED SOUND.** The book's placement misses the desktop analogue, so it was assessed directly: config-change / window-recreation resilience in TCS is the WO-039 FL-style workspace — `src/LayoutState.h` (versioned `layout.xml`), `src/DetachablePanelWindow.cpp`, and `MainComponent` window-state handling. The analogue is **already tested, thoroughly, in the WO-039 smoke block** (`src/Main.cpp:5806-6173`):

- **Save/load round-trip** — splitter weights, window placement, UI scale (125%), detached mixer bounds all survive a save → mutate-memory → reload cycle and are asserted field-by-field (`src/Main.cpp:5845-5898`).
- **Corrupt-layout rollback** — a `<BROKEN/>` layout file must fail to load *and* must not partially replace the in-memory layout: `loadLayoutState()` returns false and splitter weights are unchanged (`src/Main.cpp:5899-5913`). This is the desktop equivalent of "survive process death with no state loss" — and it is the strongest half of QA-M14, already present.
- **Off-screen / unplugged-monitor clamp** — `LayoutState::clampWindowBounds` returns a centred 1280×840 window when the saved rectangle is off-screen (`src/Main.cpp:5915-5926`; implementation `src/LayoutState.h:170-216`, plus per-display clamping `clampToConnectedDisplays` `:218-254`).
- **Detach / re-dock round-trip for all 5 panels with identity preserved** — the same component object re-parents into `dockedPanelContainer`, visibility is restored, and the session edit is untouched (same `edit` pointer, same undo count, zero dirty flag) (`src/Main.cpp:5928-5975`). Double-detach is asserted idempotent (`detachPanel(panel) || !detachPanel(panel)` pattern, `:5963`).
- **Fullscreen state machine** — F11/Esc restores exact prior bounds with zero real fullscreen calls under `--smoke-test` (`src/Main.cpp:5824-5843`).
- **State-load sanitisation** — `fromXml` clamps workspace to 0–2, scale to the nearest of {100,125,150,175,200}, split weights to [0.05, 0.9], rejects non-finite values (`src/LayoutState.h:106-148`). A hostile/hand-edited `layout.xml` cannot produce an out-of-range state.

The "zero duplicate collectors" acceptance criterion also has a desktop analogue — duplicate listener/subscription registration on re-apply — and it is structurally absent: `MainComponent::applyLayoutState` (`src/MainComponent.cpp:1459-1519`) redocks all detached panels first, sets `suppressLayoutSaves` for the duration, and applies every toggle with `dontSendNotification`, so re-applying a layout cannot re-fire handlers or double-register anything. No listener is added anywhere in the apply path (verified by reading `:1459-1519` in full).

Two QA-M14 sub-cases have no desktop counterpart and are N/A, not gaps: **dark-mode flips** — TCS has a single fixed dark studio theme (`StudioLookAndFeel`), no runtime theme switch exists to flip (`grep -rni "darkMode|dark_mode" src/` → zero hits; WO-013 only asserts the static theme); **screen rotation** — no orientation concept on desktop; window resize/reopen is the analogue and is covered above.

**No finding. No plan.**

### T2-01 — MINOR, VERIFIED — No versioned record of smoke-run results; CI artifacts expire after 14 days

**Android surface: VERIFIED ABSENT** (`cold_start_ms` / `device_model` / `peak_rss` / `device-results`: zero hits repo-wide). But the desktop analogue is a real gap: the TCS analogue of a hardware smoke run is the 5× `--smoke-test` run in CI plus the Python suite. There is **no versioned record of smoke-run results anywhere**:

- `scripts/test-windows-smoke.ps1` writes per-run `smoke-$i.stdout.log` / `smoke-$i.stderr.log` into `build/smoke-logs` and prints `[SMOKE_RUN] $i/$Runs exit=0, final PASS verified` (`test-windows-smoke.ps1:22-50`). That is the entire record.
- The Windows workflow uploads `build/smoke-logs` as an artifact with **14-day retention** (`.github/workflows/windows-build.yml:38-44`, `retention-days: 14`). After 14 days the evidence is gone; there is no in-repo table, JSON, or log.
- `grep -rn "github.sha|GITHUB_SHA" .github/ scripts/` → zero hits. No CI step records which commit a smoke run belonged to; the only durable trace is the prose line in `docs/SHARED_BRIEF.md:253` ("5/5 consecutive instances… WO-001–WO-039") with no commit, no date, no per-run detail.
- No timing or memory figure is measured at all in the smoke path: `grep -n "elapsed|steady_clock|duration_cast" src/Main.cpp` finds only `std::chrono` RPC waits (`:831`, `:1337`); there is no cold-start timer and no RSS snapshot in the smoke harness. (Measurement itself is QA-lens A-01/A-07 territory — **not** re-filed here; this finding is only about *recording*.)
- The book's field-list omission matters for the TCS analogue and is confirmed, not theoretical: QA-M15's six fields have **no timestamp and no test/suite name**. A smoke result without `git_sha` + timestamp + suite/run identity is unauditable across runs — exactly the state TCS is in today: two green runs a week apart cannot be told apart or attributed to a commit from anything stored in the repo. Any TCS record must add `timestamp` and `suite` (and `git_sha`, which the book does have) to the book's six fields.

**Why MINOR, not MAJOR:** no user-data risk, no distribution risk, no broken locked invariant. It is CI auditability: a smoke regression that appears and disappears across runs leaves no durable evidence to bisect against, and the 14-day artifact expiry makes even recent history unrecoverable.

**Cross-references (not re-filings):** QA-lens A-06/C-04 (what 5× proves — determinism across fresh processes — is the *content* that deserves recording); A-01 (timing measurement) and A-07 (RSS/soak measurement) supply the numbers a record would eventually carry, once those plans land. This finding does not depend on them: recording pass/fail + sha + timestamp is valuable even before any timing exists.

**Draft PR plan (QA-M15-TCS, DRAFT only):**
- **Scope:** record, don't measure. One new step + one new file; no C++ change, no smoke-harness change.
- **Files:** `scripts/test-windows-smoke.ps1` (append a JSON summary write); new `docs/smoke-results.jsonl` (append-only, versioned in-repo); `docs/SHARED_BRIEF.md` (one paragraph documenting the format and the retention rule). Workflow change is limited to passing the SHA through — see the DRAFT-FOR-GLENN note.
- **Format (book's six fields + the two missing ones):** one JSON line per smoke *run* (not per block): `{"schema_version":1, "timestamp":"<UTC ISO-8601>", "git_sha":"<40-char>", "suite":"windows-smoke", "runs":5, "runs_passed":5, "pass":true, "runner":"windows-2022", "log_artifact":"windows-smoke-logs"}`. `cold_start_ms` / `peak_rss_mb` are **omitted until A-01/A-07 land** — record the fields as `null` with a comment rather than inventing numbers. `device_model` / `android_api` are N/A on desktop; use `runner` instead and say so in the brief.
- **Mechanics:** the PS script already knows `$Runs` and the pass/fail outcome; add a final block that writes the JSONL line to `docs/smoke-results.jsonl` only when run from CI (guard on `$env:GITHUB_ACTIONS`), taking the SHA from `$env:GITHUB_SHA` and the timestamp from `[DateTime]::UtcNow`. The workflow step passes nothing new — `GITHUB_SHA` is already in the environment. A local run must not append to the versioned file (guard is the acceptance test for this).
- **Acceptance:** (1) a CI run on the PR head appends exactly one line to `docs/smoke-results.jsonl` with a 40-char `git_sha` equal to the PR head, an ISO-8601 UTC timestamp, and `suite == "windows-smoke"`; (2) a local `.\scripts\test-windows-smoke.ps1 -Runs 1` run does **not** modify the JSONL file; (3) a deliberately failing smoke run (e.g. temporarily broken assertion on a scratch branch — never on the PR head) appends a line with `"pass":false` and the run still fails the job; (4) smoke still 39/39 PASS × 5 runs; Python suite still 114 OK.
- **Verification:** `python3 -B -m unittest discover -s mcp -p "test_*.py"`; Windows CI run on the PR head, then `git show <head>:docs/smoke-results.jsonl | tail -1` and confirm the SHA matches; `Select-String` the JSONL for a `timestamp` field on every line.
- **DRAFT-FOR-GLENN:** the workflow-file half (if any `uses:`-adjacent step edit is needed at apply time) is token-blocked from this VM per the standing GitHub-workflows rule — the PS-script + JSONL + docs half is buildable here; the workflow edit, if required, is Glenn's browser/merge-time call. As written above the plan needs **no** workflow edit (`GITHUB_SHA` is ambient), so this is expected to be fully buildable; flag it in the PR body either way.

### Dropped 24-hour quarantine SLA — DECISION D13, no DELTA

**Verification of the drop in the repo:** the word `quarantine` appears exactly once in TCS code, and it is not the test policy — it is the VST3 scan-thread mechanism (`src/MainComponent.cpp:2022`: "Never destroy a thread that may still be running: quarantine and reap later", `retiredScanThreads`). A case-insensitive word-boundary grep for `quarantine|sla|flake|flaky` across the whole tree (excluding `third_party/`) returns **no test-quarantine policy, no SLA, and no flake-handling practice anywhere** — not in `docs/`, `.github/workflows/`, `mcp/test_*.py`, or `CMakeLists.txt`. (The unfiltered grep's hits are all false positives on "slate".) TCS never implemented the v1 24-hour rule, so its removal from the book removes nothing from TCS practice.

**DECISION D13 (recorded, not a finding):** the 24-hour quarantine SLA ("fix flakes within 24 hours or quarantine with a tracked issue — never let red builds become normal") is adopted as a **workspace rule only**, per the v1.1 ingest. It is not book content anymore and it is not enforced anywhere in the repo. Enforcement shape (for Glenn's call, not this track): a `docs/SHARED_BRIEF.md` paragraph stating the rule + a CI-adjacent convention that a red `main` gets a tracked issue within 24 h. No code change is proposed here because no flake currently exists to quarantine — the smoke suite is 39/39 × 5 and the Python suite is 114/114.

**DELTA assessment — no verdict moves.** The QA lens never cited the 24-hour window as a basis for any finding: the only "quarantine" mentions in the lens are the same scan-thread mechanism (A-07) and the PR #29 C4456 worked example (A-06/C-04: "the correct response was a code fix, not a re-run or a quarantine"), whose reasoning holds without any time window — a deterministic failure is a bug, not a flake, at any SLA. The v1 notes' Pack 9 §9.1 Glenn line citing a window that no longer exists is a **book-text staleness note, not a TCS verdict change**: no TCS finding depended on the window. **No DELTA.**

**Neighbour cross-reference (not re-filed):** QA-lens C-09 (gate honesty — main unprotected, gates advisory) and C-04/A-06 (smoke-flake root causes). The dropped SLA interacts with C-09 only in the sense that an unenforced SLA on an unprotected main is doubly advisory — but that is C-09's finding, already filed, and this drop does not change its severity.

### Dropped test-data builders — DECISION D14, no finding

**Verification in TCS's own tests:** `mcp/test_mcp_server.py` (2,073 lines, 114 tests) has **no `make_*` factory helpers and no giant fixtures** — the pattern is absent in both directions:

- `grep -n "def make_|factory|Fixture|fixture" mcp/test_mcp_server.py` → zero hits. The only helpers are small, purpose-built ones: `_load_daw_mcp_server` (`:42`), `_fake_rpc` (`:630`), `_write_tone_wav` (`:1260`), `_fake_response` (`:1504`).
- Fixtures are small inline literals at the point of use (e.g. `cfg = {"routing_mode": "hybrid", ...}` at `:1416`; a 3-key split dict at `:1479`; a 4-key fingerprint dict at `:1625`). The longest line in the file is 128 characters; there is no shared 200-line JSON fixture anywhere in the repo (consistent with QA-lens DELTA-QA-06: no `*golden*` file exists in TCS).
- The closest neighbour is QA-lens B-02 (mock-echo assertions) — a discipline gap about *assertions*, not about fixture construction. The dropped builder pattern would not have addressed B-02, and B-02 is not re-filed here.

**DECISION D14 (recorded, not a finding):** test-data builders (`make_user(role="admin")` factory functions with sensible defaults, highlighting only the field each test cares about) are adopted as a **standing workspace rule**, not book content. They apply the next time a TCS test grows a shared fixture — today there is no fixture large enough to justify converting. **No finding:** there is no concrete giant-fixture problem in TCS test code for the dropped pattern to have addressed.

### Unchanged: Pack 3 @v4 and --cov-fail-under=80 — no DELTA

**(a) `actions/checkout@v4` / `actions/upload-artifact@v4` — still tag-pinned, unchanged since the QA lens.** Grepped at `f60e30e` (after PRs #28/#29/#34/#40 merged):

```
.github/workflows/cross-platform-build.yml:15  uses: actions/checkout@v4
.github/workflows/cross-platform-build.yml:32  uses: actions/checkout@v4
.github/workflows/windows-build.yml:17          uses: actions/checkout@v4
.github/workflows/windows-build.yml:38          uses: actions/upload-artifact@v4
.github/workflows/windows-build.yml:68          uses: actions/upload-artifact@v4
```

**5 `uses:` lines, all `@v4`, 0 SHA-pinned** — byte-identical to the QA-lens C-09 evidence. No merged fix since the QA lens touched the pins. **No DELTA.** Cross-reference only: Git/CI-CD lens B-M1 and QA-lens C-09 already file the SHA-pinning gap; it is not re-filed here.

**(b) `--cov-fail-under=80` — still no coverage measurement in TCS.** `grep -rni "coverage|cov-fail|cov_fail" .github/ CMakeLists.txt mcp/ scripts/` → a single hit, and it is a comment: `mcp/test_mcp_server.py:1793` ("coverage as wrappers…"). No coverage tool, no `--cov` flag, no `coverage.py` / `gcov` / `llvm-cov` invocation exists in either workflow or in `CMakeLists.txt`. The QA-lens C-05 finding (no coverage measurement; the Python suite's ~83.5% was measured ad hoc, not gated) stands **unchanged**. **No DELTA.** Cross-reference only; not re-filed.

---

## §3 — DELTAs (verdict changes on v1 / Batch C / QA-lens items)

| ID | Item | Old verdict | New verdict (this report) |
|---|---|---|---|
| DELTA-T1-01 | Notes C1 correction ("Both are GPLv3/commercial dual") + TCS fit-table row + v1.1 Sites 1–2 ("C1 FIXED") | C1 settled: JUCE/Tracktion both GPLv3; v1.1 fix agrees with verified repo facts | **Overturned for JUCE.** JUCE is AGPLv3/commercial dual (T1-01, verified three ways at `d60b7a7`, independently re-verified by the coordinator by live fetch); Tracktion GPLv3/commercial dual is the only half v1.1 gets right. The notes' C1 text, fit-table row, and v1.1 "C1 FIXED" verdict all need correction. DELTA-A1's AGPL §13 consequence **stands**. |
| DELTA-T1-03 | C3 ("licence findings carry no severity; `severity: HIGH,CRITICAL` is either ignored or makes the gate silently pass") + Batch C A-m3's statement of it | Suspect combination; gate may silently pass | **Premise overturned in part.** Trivy licence findings DO carry severity (Forbidden→CRITICAL, Restricted→HIGH, Reciprocal→MEDIUM, Unknown→UNKNOWN — docs + source, T1-03). The gate as printed DOES fail on GPL/AGPL. The remaining error is narrower: Unknown is filtered out (book's "Blocks … Unknown!" comment false) and MEDIUM reciprocal licences pass silently. Finding stays MINOR, re-characterised. |

No other Batch C or QA-lens finding changes verdict: Batch C A-M1 (now restated as T1-01's repo-side half — the book-regression half is new), A-M2, A-M3, A-m1, A-m2, A-m4, A-m5, A-m6, A-m7 all stand as filed; QA-lens 6 MAJOR / 18 MINOR all stand as filed; v1.1 touches none of them. OSS C17/C18/C6/C19/C7–C16/C20 stand as filed in the notes (v1.1 untouched per its own diff statement).

---

## §4 — C2/C5 partial-fix assessment (summary)

| v1.1 site | What it resolves | What it leaves open |
|---|---|---|
| Site 1 — Pack 6 table (C1) | Removes the "AGPLv3" label for Tracktion (correct for Tracktion) | Reintroduces the error for JUCE: now labels JUCE GPLv3. Net: one error swapped for another (T1-01, MAJOR). |
| Site 2 — Pack 6 callout (C1 + wording) | States the consequence explicitly ("no SaaS network-use trigger") | The stated consequence is wrong for JUCE (AGPL §13 *is* the network-use trigger); drops "and license keys" from the tracking sentence (§1.5 — no repo effect). |
| Site 3 — Pack 9 workflow (C2) | Fragment answered: trigger + `jobs:` + complete steps + checkout | SHAs still `<40-char-commit-sha>` placeholders (T1-02); no `name:`/`permissions:`/step names. |
| Site 4 — Pack 9 tiers + comment (C5) | GPL carve-out for GPL-first repos now named in two places | No mechanism (no snippet, no waiver-file shape, no Trivy config statement); not carried into Pack 10 (decoder row + Rule 9 still unconditional); does not help TCS, whose carve-out is engine deps, not own GPL (T1-04). |
| C3 | Nothing changed in the book | Severity question now answered from Trivy docs/source: filter applies; Unknown hole remains (T1-03). |

---

## §5 — Decisions (not findings)

### D11 — Resolve real 40-char SHAs + `permissions:`/`name:` before the Pack 9 gate lands — RESOLVED (SHAs verified live via `gh api`, 5 Dec 2026)

All three SHAs below were resolved by `gh api` in Track 1 and are the commit SHAs the gate PR must use. Re-resolve at PR-build time against the same tags — do not copy blindly if upstream moved.

| Action | Tag (latest release at check time) | Commit SHA (40-char, verified) | How verified |
|---|---|---|---|
| `actions/checkout` | `v4.2.2` | `11bd71901bbe5b1630ceea73d27597364c9af683` | `gh api repos/actions/checkout/git/ref/tags/v4.2.2` → object SHA (type `commit`); commit message "Prepare 4.2.2 Release (#1953)". Already the verified SHA from Batch C. |
| `anchore/sbom-action` | `v0.24.4` (latest, published 2026-11-23) | `dfcb83b97731532d72be422cbc51ee64adb6fd56` | `gh api repos/anchore/sbom-action/git/ref/tags/v0.24.4` → annotated-tag object `cbc38865ddc58538a945a03d89c790e960422bf2`, peeled via `git/tags/<tag-sha>` → commit `dfcb83b9…`. |
| `aquasecurity/trivy-action` | `v0.36.0` (latest, published 2026-04-22) | `ed142fd0673e97e23eac54620cfb913e5ce36c25` | `gh api repos/aquasecurity/trivy-action/git/ref/tags/v0.36.0` → annotated-tag object `a9c7b0f06e461e9d4b4d1711f154ee024b8d7ab8`, peeled via `git/tags/<tag-sha>` → commit `ed142fd0…`. |

Notes: (a) `actions/checkout` latest release is now `v7.0.1` — the gate PR should stay on the already-verified `v4.2.2` SHA above unless Glenn decides to move; do not chase latest. (b) `sbom-action` and `trivy-action` tags are annotated tags — the tag-object SHA is **not** the pin; the peeled commit SHA above is. (c) `permissions:` + `name:` still to be added in the gate PR (T1-02); the minimum is `permissions: contents: read`, extended only with a recorded reason. (d) All three SHAs are recorded here for the gate PR's use; if any cannot be re-verified at build time, the PR must say so and not print an unverified one — no SHA in this file is unverified: all three were resolved live in this track.

### D12 — Tagger carve-out mechanism design (Tagger-side design, not a TCS finding)

Recorded here because the v1.1 parenthetical leaves the mechanism undesigned and Pack 10 still reads unconditional. The mechanism shape the TCS lens would need if it ever applies here is the same shape, keyed to engine deps instead of own code:

1. **Waiver file as the source of truth:** `.license-waivers.json`, one entry per exempted licence-by-PURL: `{ "purl": "pkg:github/<org>/<repo>@<pin>", "license": "<SPDX id>", "justification": "<why>", "expires": "<date tied to the deciding decision>", "decided_by": "<decision id>" }`. For Tagger: own GPL-3.0 code (repo scope, not a PURL — record as `"scope": "repo-own-code"`) + the deliberate GPL FFmpeg build. For TCS (if ever): JUCE/Tracktion/SoundTouch PURLs, each expiring on D7.
2. **Trivy expression:** a checked-in `trivy.yaml` with a custom `license:` classification moving the exempted licences out of `forbidden`/`restricted` for that repo (Trivy's `--generate-default-config` output is the starting shape — see the docs' Custom Classification section), **or** `--ignored-licenses` for the exempted SPDX ids — pick one, record it, do not mix both. The gate step must reference the config file explicitly (`trivy-config: trivy.yaml`) so the exemption is visible in the workflow, not hidden in a default.
3. **Reconciliation with Pack 10:** the decoder row and Golden Rule 9 need a footnote in the lens ("block GPL-* except entries in `.license-waivers.json`") — the book text stays unconditional, so the repo's waiver file + gate config are the operative policy, and the PR body must say so.
4. **TCS applicability:** none today. TCS has no own GPL-3.0 code to exempt and no waiver file; its carve-out is the engine-dep waivers in T1-04, which retire on D7 rather than on a repo-design decision.

### D13 — 24-hour quarantine SLA as a workspace rule

The 24-hour quarantine SLA ("fix flakes within 24 hours or quarantine with a tracked issue — never let red builds become normal") is adopted as a **workspace rule only**. It is not book content anymore and it is not enforced anywhere in the repo. Enforcement shape (for Glenn's call): a `docs/SHARED_BRIEF.md` paragraph stating the rule + a CI-adjacent convention that a red `main` gets a tracked issue within 24 h. No code change is proposed here because no flake currently exists to quarantine — the smoke suite is 39/39 × 5 and the Python suite is 114/114.

### D14 — Test-data builders as a workspace rule

Test-data builders (`make_user(role="admin")` factory functions with sensible defaults, highlighting only the field each test cares about) are adopted as a **standing workspace rule**, not book content. They apply the next time a TCS test grows a shared fixture — today there is no fixture large enough to justify converting.

### D7 — License-key tracking kept; two-election JUCE/Tracktion question unchanged by v1.1

The two-election JUCE/Tracktion commercial-vs-open-source question stands exactly as Batch C framed it — now sharpened by T1-01 into two *separate* elections (JUCE AGPLv3-vs-commercial; Tracktion GPLv3-vs-commercial), not one. The election record is `docs/LICENSE-ELECTION.md` (Batch C P-A1 / P-T1-01); the licence *choice* is Glenn's. License-key tracking still stands as a repo-side practice to be established; the book no longer reminds the reader to do it.

---

## §6 — PR grouping (all drafts)

Suggested order: **P-T1-01** (docs-only record correction, folds into Batch C P-A1) → D7 decision → **P-T1-02 + P-T1-03 + P-T1-04** (fold into Batch C P-A6 — one Glenn-applied gate patch, DRAFT-FOR-GLENN) → **QA-M15-TCS** (T2-01 smoke-results JSONL, independent, likely no workflow edit). D13/D14 are Glenn's-call workspace rules, not builds. Workflow coordination note: B-P1, P-A6 (now carrying P-T1-02/P-T1-03/P-T1-04), and M-P9's workflow half are three Glenn-applied workflow changes — sequence them as one Glenn-applied patch where possible, not three.

## §7 — Checked and clean (verified-no-finding)

- **QA-M14 Android surface:** zero hits repo-wide for `ActivityScenario` / `StateRestorationTester` / `SavedStateHandle` / `rememberSaveable` / `recreate()`.
- **QA-M14 desktop analogue:** WO-039 smoke block (`src/Main.cpp:5806-6173`) already tests layout save/load round-trip, corrupt-layout rollback, off-screen clamping, and detach/re-dock identity for all 5 panels; `applyLayoutState` (`src/MainComponent.cpp:1459-1519`) is idempotent with `dontSendNotification` — no duplicate-collector analogue. Dark-mode flips and rotation are N/A (single fixed dark theme, no orientation concept).
- **QA-M15 Android surface:** zero hits for `cold_start_ms` / `device_model` / `peak_rss` / `device-results`.
- **QA-lens unchanged items:** 5 `uses:` lines still `@v4`, 0 SHA-pinned; coverage tooling still absent (sole `coverage` hit is a comment at `mcp/test_mcp_server.py:1793`).
- **Repo contains no "JUCE GPLv3" string** — the v1.1 error lives in the book and the notes file, not in the repo.

## §8 — Limitations

- Track 1 assessed the v1.1 workflow text from the notes file's quotation of it (the notes' full-text diff is the source for "exactly 4 change sites"); the v1.1 PDF itself was not re-extracted in this track. The notes' diff method (`pdftotext -layout`, line diff) is recorded in the notes file.
- Trivy behaviour was verified from Trivy's own docs and source, not by running Trivy (no binary on this VM); the synthetic-SBOM fixture run is the gate PR's acceptance test.
- No build run, no device test; no live MCP host run. INFERRED items labelled throughout the track files (SoundTouch compiled-in, torch grandchildren — Batch C; none new in this report).
- No legal conclusions anywhere; "would require X IF no commercial licence is held" is always stated as the conditional.
- `~/MEMORY.md` changed externally during both tracks (LexiForge edits from other threads, unrelated to TCS) — ignored, no effect on findings.
