# Testing / QA Master Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `testing_qa_master_complete_masterbook_4_u7fo.pdf` — Testing / QA Master Complete 10-Pack Masterbook, all 10 packs, 21 pp (Test Pyramid, Unit Tests & Doubles; Integration, Contract, DB/API & Flow Testing; E2E, Compose UI, ADB Device QA & CI Gates; Property-Based Testing, Fuzzing & Mutation Testing; Snapshot, Visual Regression & Golden-File Testing; Async, Concurrency, Race-Condition & Stress Testing; AI, RAG & Agent Evaluation: Golden Sets & Recall@K; Performance, Load & Soak Testing; Flaky-Test Triage, Coverage Strategy & Quality CI; QA Strategy Gallery & Master Index). This is the 10-pack EXPANSION of the original 4-pack (Packs 1–3 reproduced verbatim; Packs 4–9 new; Pack 10 revised — 20-row superset decoder, all 13 original rows preserved + 7 new; the 4-pack's Top 8 Golden Rules and Templates A–C are NOT reprinted — retained in the notes §10.5/§10.6, still valid).

Fit here: Pack 8 (C++ row: callback < 50% buffer, 0 heap allocs), Pack 6 (TSan row — still not A-M2), Pack 4 (adoption — zero PBT/mutation tooling anywhere), Pack 9 (flake triage + SHA CI).

Corrections: TSan does NOT catch A-M2, and Pack 6 §3 does not change that (TSan catches data races/mutex inversions; A-M2 is heap allocations on the audio thread). The only detection method remains the TCS 10-pack's Pack 6 §6.4 dummy-buffer drive test. No ASAN CI job exists (zero ASAN hits in TCS .github/workflows/). Internal contradiction resolved in favor of Pack 9 (Pack 3 §4 CI starter is tag-pinned @v4 while Pack 9 §2 template is SHA-pinned — both Pack 9 pins VERIFIED real: checkout v4.2.2, upload-artifact v4.6.2 19 Mar 2025; first CI template in any handbook SHA-pinned as printed). Decoder is a strict superset — no regression.

Working notes (tuned to this repo): `~/workspace/research_notes/qa-master-handbook-notes.md` (627 → 1,611 lines) on Phoenix's side.
