## Errata (13 Dec 2026)

The handbook PDFs are read-only references; explicit corrections live here. Each row
names a known-incorrect statement and the verified current fact.

| Where | Known-incorrect statement | Verified correction |
| --- | --- | --- |
| OSS Licensing book v1.2 (C1/C3) and this index's OSS section | "TCS has NO root LICENSE file"; JUCE/Tracktion labels conflated | Root `LICENSE` exists (Personal Use License, 8 Dec 2026). JUCE 9.0.5 is AGPL-3.0-only **or** commercial; Tracktion Engine is GPL-3.0-or-later **or** commercial. Upstream elections remain open; no commercial licence is recorded. |
| MCP Servers book, fit note | "TCS itself is C++ JUCE 9 with no MCP server inside the DAW" | `mcp/daw_mcp_server.py` is a real FastMCP server (stdio) bridging to the DAW over loopback JSON-RPC. |
| TCS Tracktion book, fit note | "the sequencer UI does not [exist]" | The 16-step TR-808 sequencer UI shipped in `v2.4.0` (WO-040). |
| Android Audio/Oboe book, fit note | "no first-party Android application sources exist yet" | `android/` is a runnable Oboe/Compose APK shell since `v2.6.0` (WO-042); storage-root/SAF work remains. |
| C++/JUCE Audio book | "Oboe boundary exists, APK shell doesn't" | The APK shell exists since `v2.6.0`; the pluggable JUCE host boundary is unchanged. |
| Git/CI-CD book / brain notes (#42) | killpg handling treated as "new ground" | M-B3 landed in PR #47; do not re-implement. |
| Media/FFmpeg book vs Tracktion book | −1.5 dBTP (FFmpeg) vs −1.0 dBTP (Tracktion) | Unresolved tension, Glenn's call. Coded default is −14 LUFS; the −16 LUFS SFX/VO split is open. |
| Windows packaging book, fit note | "CMake says 0.1.0, the tag says v2.3.0" | Latest tag is `v2.7.0`; CMake/JUCE binary version metadata is still 0.1.0 (known debt, not silently bumped). |

# Windows Desktop Packaging Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `windows_desktop_packaging_complete_masterbook_11_1x8h.pdf` — Windows Desktop Packaging Complete 10-Pack Masterbook, all 10 packs, 21 pp (Packaging Formats & Strategy; MSVC/DLLs/Portable ZIPs; Inno Setup; MSIX & Microsoft Store; Code Signing & SmartScreen; Flutter/Python/Godot Windows; Paths/DPI/UAC/Defender; Auto-Updates & GH Releases; Windows CI/CD & WinGet; Master Index & Visual Gallery)

Fit here — all 10 packs, first and essentially alone. TCS already has most of Pack 1 (package-windows.ps1 + windows-build.yml: PE check, staging, ZIP validation, 5 headless smoke runs, 14-day artifact retention). Missing vs the book: VERSION.txt, LICENSE.txt, assets/, dumpbin gate, clean-PATH smoke, SHA256SUMS, signing, Inno, release.yml, GitHub Release publishing. Pack 9's release.yml is the direct answer to the audit gap (no release.yml, manual release, no signing config, no automated smoke check) — workflow-file changes are token-blocked for this VM: draft-from-here, Glenn applies it.

Corrections, verified in code: Pack 9's workflow pins windows-latest + Visual Studio 17 2022 — today's windows-latest is the VS 2026 image with no VS 2022 instance; TCS pins windows-2022 (copy the job shape, not the runner pin). The book's workflow examples are tag-pinned (actions/checkout@v4), not SHA-pinned — re-pin to full 40-char SHA per Glenn's recorded decision. Pack 5's signtool snippet has no certificate selector (/a, /f, /sha1) — as written it errors; the Azure action is the working path. LIVE GAP (decoder row 1): no CMAKE_MSVC_RUNTIME_LIBRARY / /MT anywhere, and package-windows.ps1 bundles no VC++ DLLs and runs no redist step — the packaged ZIP fails on a clean PC without the VC++ Redist installed. No ASAN CI job exists (option exists in CMakeLists.txt:14, tcs_core_isolation at :121, but no workflow enables it). Version mismatch: CMake says 0.1.0, the tag says v2.3.0. MSIX is wrong for TCS by the book's own rule (VST3 hosting + Python/Ollama subprocesses + shared sockets/paths → Inno, not MSIX). No repo targets the Microsoft Store.

Decisions for Glenn: D1 signing route (Azure Trusted Signing ~$10/mo vs SignPath free for OSS vs staying unsigned); D2 /MT vs /MD + redist; D3 Inno AppId GUID generation + release.yml adoption (SHA-pinned, windows-2022); D4/D5 are hub-side (see Pathfinder).

Working notes (tuned to this repo): `~/workspace/research_notes/windows-desktop-packaging-master-handbook-notes.md` (922 lines) on Phoenix's side.

# TCS Tracktion Engine AI DAW Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `tcs_tracktion_engine_ai_daw_complete_masterbook_10_44y2.pdf` — TCS Tracktion Engine AI DAW Complete 10-Pack Masterbook, all 10 packs, 21 pp (Engine/Edit/ValueTree; Tracks/Clips/Transport; MIDI/Piano Roll/Theory; Plugins/VST3/Modular Racks; Mixer/Automation/Warping; Real-Time Audio & Lock-Free DSP; Offline Rendering & Stems; FL-Style UI & JUCE 9.0.5; AI Bridge/Reload/ASAN/CI; Master Index & Visual Gallery)

This is a TCS-specific 10-pack — its own set, not a rewrite of the C++/JUCE 4-pack or the JUCE Expanded 6-pack (both live on sibling branches).

Fit here — all 10 packs, first and essentially alone. Pack 3 is the direct spec for the editable 808 step-sequencer candidate (MidiClip/MidiList + te::StepClip + 16-step grid; the sound source already exists — Tr808DrumPlugin + 808 presets — the sequencer UI does not). Pack 9 is the pattern for the thin LAN Web Companion (schema gate + callAsync + localhost-only). The Android/Oboe APK shell candidate has NO coverage in this book or any set.

Corrections, verified in code against current main (c14e19b): DetachablePanelWindow does NOT use setContentNonOwned — the repo uses setContentOwned(new Host(...), false) with addAndMakeVisible(panel); setContentNonOwned appears only in StudioPluginWindow.h (VST3 editor wrapper). Do NOT "fix" the repo to match the book without verifying the Host ownership chain. The 4-step reload sequence (unbindFromEdit / freePlaybackContext / bindToEdit / te::getAllPlugins) is a template, not current code — zero hits in src/; TCS reloads via MainComponent createEmptyEdit / loadEditFromFile. renderToFile is not the repo's render call — MixdownExporter drives te::Renderer::RenderTask. UVR5 is a spec, not a feature (only a models-directory chooser exists). A-M1 is FIXED on current main (suspend protocol in HardwareRackPlugins.h, PRs #24/#26/#27) at the sampler level, NOT by the book's reload sequence — do not re-"fix" it. A-M2: Pack 6 §6.4 gives the detection method the audit lacked (drive applyToBuffer() with dummy buffers in a headless tcs_core_isolation test and count allocations); status on main unverified. Loudness split to trust: -14 LUFS / -1.0 dBTP streaming, -16 LUFS / -1.5 dBTP game SFX/VO — the vault's -16 LUFS target matches the SFX/VO row exactly. Tracktion develop c629312 verified; JUCE 9.0.5 not re-verified from source (submodule uninitialized in this clone). The book calls the FL-style interface "Phase 22"; the repo calls it WO-039 — same shipped work.

Working notes (tuned to this repo): `~/workspace/research_notes/tcs-tracktion-engine-ai-daw-master-handbook-notes.md` (1,235 lines) on Phoenix's side.

# C++/JUCE Master Handbook, Expanded (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Expanded 6-pack version of the 4-pack set absorbed the same day.

- `cpp_juce_master_handbook_expanded_6_packs_16_34p6.pdf` — expanded master set, 6 packs

Caveat: the handbook targets JUCE 8 while TCS is on JUCE 9 — verify signatures against the JUCE 9 headers.

Working notes (delta vs the 4-pack set): `~/workspace/research_notes/cpp-juce-expanded-handbook-notes.md` on Phoenix's side.

# Performance Profiling Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `performance_profiling_complete_masterbook_7_mxry.pdf` — Performance Profiling Complete 10-Pack Masterbook, all 10 packs, 21 pp (Profiling Mindset/Metrics/Flamegraphs; Android Perfetto/Trace/Frame Jank; Android Startup & Baseline Profiles; Memory/GC/Native Heaps/Leaks; Real-Time C++ & Audio DSP/JUCE; Python/FastAPI/Async I/O; SQLite/Room/sqlite-vec; GPU/Compose/Shaders/Thermals; Benchmarks/Load Tests/CI Gates; Visual Gallery/Decoder/Index)

Fit here, first and essentially alone: Pack 5 Real-Time C++ & Audio DSP (2.67 ms audio budget, lock-free SPSC, Tracy/perf, SIMD cache locality, ScopedNoDenormals — Tracy is new tooling here; A-M1 is ASAN-catchable, A-M2 is not). Also Pack 4 (ASAN/LSAN) and Pack 9 (Google Benchmark DSP kernels). Caveats: Valgrind is Linux-only (no use on the Windows builds); perf is Linux-host, simpleperf on Android; the book's figures are unsourced ranges — guidance, not measurements for this DAW.

Working notes (tuned to this repo): `~/workspace/research_notes/performance-profiling-master-handbook-notes.md` on Phoenix's side.

# MCP Servers & Agent Orchestration Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `mcp_servers_agent_orchestration_complete_masterbook_8_vmad.pdf` — MCP Servers & Agent Orchestration Complete 10-Pack Masterbook, all 10 packs, 21 pp (MCP Architecture/JSON-RPC/Transports; Python FastMCP Servers; TypeScript MCP SDK; Tool Schema Design; Security/Sandboxing/Path Guards/Auth; Hybrid MCP + REST Bridges, DAW/Godot/Ollama; Multi-Agent Orchestration/State Machines/Handoffs; Context Management/RAG/Memory Hygiene; Testing/Debugging/Evaluating MCP Servers; Visual Gallery/Decoder/Index)

Fit here: Pack 6 (DAW bridge — tcs_probe, DAW IPC 9450, async render jobs; the bridge itself lives vault-side), Pack 5 (security), Pack 3 (TS SDK, forward-looking). Caveat: Pack 2's FastMCP templates do not apply verbatim to Glenn's hand-rolled stdlib MCP servers (vault + overlay, protocol 2024-11-05) — migration target, not current code. TCS itself is C++ JUCE 9 with no MCP server inside the DAW.

Working notes (tuned to this repo): `~/workspace/research_notes/mcp-servers-agent-orchestration-master-handbook-notes.md` on Phoenix's side.

# Android Audio / Oboe / Whisper Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `android_audio_oboe_whisper_complete_masterbook_12_1mxg.pdf` — Android Audio / Oboe / Whisper Complete 10-Pack Masterbook, all 10 packs, 21 pp (Android Audio Stack & APIs; Oboe C++ Shell & Prefab; Disconnects/Buffers/XRuns; Lock-Free JNI Audio Bridges; Mic/AudioFocus/Foreground; Voice DSP/Resampling/VAD; On-Device whisper.cpp; Playback/Media3/Metronomes; Audio Testing/Latency/CI; Master Index & Visual Gallery)

Fit here: Packs 2 + 4 + Prompt 1 are the WORK ORDER for the Android/Oboe APK shell (WO-040+ candidate, awaiting Glenn's pick — this book is the first handbook coverage for it; the book does not authorize it). The Oboe core boundary already exists — docs/ANDROID_OBOE_PORT.md (WO-020), CMakeLists.txt:25 (TCS_ANDROID_OBOE_DEFINITIONS, JUCE_USE_ANDROID_OBOE=1), PlatformConfig.h resolves the backend to "Oboe" — but the doc states "no first-party Android application sources exist yet": JNI bridge, manifest/Gradle, Oboe callback wiring, touch UI are next-phase work. The doc's 6-item touch-UI/Oboe checklist is the build order. Also Pack 1 (audio stack), Pack 3 (shell recovery + burst tuning), Pack 9 (tcs_core_isolation already exists; audio DSP tests go in it). The book's examples name MemoirForge, not TCS — guidance transfers, package names don't.

Corrections: Oboe pin 1.9.3 is stale — current is 1.11.2 (Nov 23, 2026; 1.11 requires C++17 to build from source). Pack 4's SPSC snippet is partial (push only, no pop, no drain loop) — do not copy verbatim. n_threads = 4 is wrong for the Dimensity 6300 (2x A76 + 6x A55).

Decision for Glenn (D5): Oboe pin 1.11.2 recommended. The shell itself remains his pick.

Working notes (tuned to this repo): `~/workspace/research_notes/android-audio-oboe-whisper-master-handbook-notes.md` (1,377 lines) on Phoenix's side.

# Python API Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `python_api_complete_masterbook_0_i0le.pdf` — Python API Complete 10-Pack Masterbook, all 10 packs, 24 pp (Routes, Pydantic v2 & Async; Auth, Databases, Streaming & Background Jobs; Testing, uv/ruff, MCP Tools & Production Pitfalls; SSE Streaming, Backpressure, Heartbeats & WebSockets; Advanced Asyncio: TaskGroups, Semaphores & Offloading; Production Security: JWT, RBAC, Rate Limits & SSRF Defense; Background Jobs, Idempotency, Webhooks & Queues; Resilient httpx, Retries, Circuit Breakers & Ollama Bridges; Observability, structlog, Alembic & SHA-Pinned CI/CD; Architecture Gallery & Master Index). This is the 10-pack EXPANSION of the original 4-pack (Packs 1–3 reproduced verbatim; Packs 4–9 new; Pack 10 revised — all 4 blueprints rewritten).

Fit here: Pack 6 (DAW bridge + LAN exposure), Pack 8 (DAW bridge httpx), Pack 10 (blueprint D FastMCP half), Pack 3 §3.4 (the template describes THIS server — see below).

CORRECTION — READ FIRST: FastMCP IS real in Glenn's repos — HERE. TCS mcp/daw_mcp_server.py (on main, merge commit c14e19b, PR #27) is a genuine FastMCP server (FastMCP("Toxic Creationz Studio Co-Producer")). The MCP book's "both of Glenn's MCP servers are hand-rolled stdlib" covered vault + overlay only and missed the third surface. Pack 3 §3.4's template describes the TCS server; Pack 8 §3's "Stdlib vs FastMCP" row is the map: vault = stdlib single-shot JSON-RPC POST on --http --port 8790, TCS DAW = FastMCP over stdio, overlay = stdlib NDJSON-RPC.

Working notes (tuned to this repo): `~/workspace/research_notes/python-api-master-handbook-notes.md` (477 → 1,523 lines) on Phoenix's side.

# Git / GitHub Actions Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `git_github_actions_complete_masterbook_5_xshs.pdf` — Git / GitHub Actions Complete 10-Pack Masterbook, all 10 packs, 20 pp (Git Mastery, Branching, Undo/Rescue & gh CLI; Actions Workflows, Matrix & Caching; Security, OIDC, Releases & Reusable; Worktrees, Bisect & Clean Rebase; Supply-Chain & 40-Char SHA Pinning; Release Engineering & Attestations; Portability & Composite Actions; Rulesets, CODEOWNERS & PR Hygiene; .gitattributes, Hooks & Secret Purge; Gallery & Master Index). This is the 10-pack EXPANSION of the original 4-pack (Packs 1–3 reproduced verbatim — footers still read "Pack n of 4"; Packs 4–9 new; Pack 10 revised — 20-row superset decoder, all 13 original rows preserved + 7 new).

Fit here: Pack 9 (TCS is the highest-value .gitattributes adoption — Windows/WSL, .ps1, Start_*.bat; the *.pdf binary line protects the handbook PDFs just placed under docs/handbooks/; committable from this VM — not under .github/workflows/), Pack 6 (release.yml — none exists anywhere; its windows-2022 pin matches TCS's existing pin; signing still undecided — Windows D1 / Gradle D6), Pack 7 (Windows paths, pwsh default; the mawk/strtonum trap), Pack 5 (SHA pinning; no Dependabot anywhere). No ASAN CI job exists (option(TCS_ENABLE_ASAN...) at CMakeLists.txt:14, tcs_core_isolation at :121, but no workflow enables it).

Corrections: Pack 8 §2 names the token-scope limit IN THE BOOK ITSELF (first handbook to state it: standard fine-grained PATs without the workflows scope cannot push edits to .github/workflows/*.yml — agents draft workflow patches for human review and local push). Pack 8's draft-PR lifecycle command VIOLATES Glenn's Rule 11 (gh pr ready && gh pr merge --squash --delete-branch chains the branch delete after the merge — the && does not save it — ready → verify the merge commit on main → delete as a separate step). All three SHAs printed in Packs 5–7 are REAL (verified live via gh api). Template 2's hostile audit was run against current heads — headline items clean. Glenn's Rules 9–12 still need appending (the 10-pack absorbed only one — the token limit).

Working notes (tuned to this repo): `~/workspace/research_notes/git-cicd-master-handbook-notes.md` (595 → 1,320 lines) on Phoenix's side.

# Testing / QA Master Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `testing_qa_master_complete_masterbook_4_u7fo.pdf` — Testing / QA Master Complete 10-Pack Masterbook, all 10 packs, 21 pp (Test Pyramid, Unit Tests & Doubles; Integration, Contract, DB/API & Flow Testing; E2E, Compose UI, ADB Device QA & CI Gates; Property-Based Testing, Fuzzing & Mutation Testing; Snapshot, Visual Regression & Golden-File Testing; Async, Concurrency, Race-Condition & Stress Testing; AI, RAG & Agent Evaluation: Golden Sets & Recall@K; Performance, Load & Soak Testing; Flaky-Test Triage, Coverage Strategy & Quality CI; QA Strategy Gallery & Master Index). This is the 10-pack EXPANSION of the original 4-pack (Packs 1–3 reproduced verbatim; Packs 4–9 new; Pack 10 revised — 20-row superset decoder, all 13 original rows preserved + 7 new; the 4-pack's Top 8 Golden Rules and Templates A–C are NOT reprinted — retained in the notes §10.5/§10.6, still valid).

Fit here: Pack 8 (C++ row: callback < 50% buffer, 0 heap allocs), Pack 6 (TSan row — still not A-M2), Pack 4 (adoption — zero PBT/mutation tooling anywhere), Pack 9 (flake triage + SHA CI).

Corrections: TSan does NOT catch A-M2, and Pack 6 §3 does not change that (TSan catches data races/mutex inversions; A-M2 is heap allocations on the audio thread). The only detection method remains the TCS 10-pack's Pack 6 §6.4 dummy-buffer drive test. No ASAN CI job exists (zero ASAN hits in TCS .github/workflows/). Internal contradiction resolved in favor of Pack 9 (Pack 3 §4 CI starter is tag-pinned @v4 while Pack 9 §2 template is SHA-pinned — both Pack 9 pins VERIFIED real: checkout v4.2.2, upload-artifact v4.6.2 19 Mar 2025; first CI template in any handbook SHA-pinned as printed). Decoder is a strict superset — no regression.

Working notes (tuned to this repo): `~/workspace/research_notes/qa-master-handbook-notes.md` (627 → 1,611 lines) on Phoenix's side.

## v1.1 (5 Dec 2026) — Patched

PDF swapped to `testing_qa_complete_masterbook_v1_1.pdf` (21 pp, same page count as v1 — a patch revision, not an expansion; the whole diff is 43 lines with one real content change). Title metadata now reads "Testing & QA Master — Complete 10-Pack Masterbook (v1.1 Patched: QA-M14 & QA-M15)".

- **QA-M14 callout ADDED (Pack 9 p.1): gap CLOSED in-book.** Assert `ActivityScenario.recreate()` + `StateRestorationTester` survive rotation, dark-mode flips, process death via `SavedStateHandle`/`rememberSaveable`, zero duplicate collectors. All four APIs are real. Caveats: a callout, not a section — no example test body, no CI placement; sits on Pack 9 rather than Pack 3; decoder gains no row for it.
- **QA-M15 callout ADDED (Pack 9 p.1): gap PARTIALLY CLOSED in-book.** Versioned table/JSON: `device_model`, `android_api`, `git_sha`, `cold_start_ms`, `peak_rss_mb`, pass/fail evidence. Caveats: no storage location, no example JSON, **no timestamp and no test/suite name** in the field list.
- **REGRESSIONS (dropped from the book, carried as workspace rules):** the 24-hour flake-quarantine SLA ("fix flakes within 24 hours or quarantine") is gone — "quarantine" survives only in Pack 3 §3.2 with no number; the test-data-builders pattern (`make_user(role="admin")`) was dropped entirely, no replacement.
- **UNCHANGED:** Pack 3 §4 still pins `actions/checkout@v4` / `actions/upload-artifact@v4` (internal contradiction with Pack 9 §2 stands, resolved in favor of Pack 9 as before); `--cov-fail-under=80` still printed as a hard gate in Pack 3 §3.3, §4, and Pack 9 §2 — ratchet rule stands; TQ-M1, TQ-M12, TQ-M13, TQ-M15 reproduced verbatim.
- **Lens:** delta track, not a full re-audit — one content change site; everything else byte-identical including decoder, index, and both CI templates.

## v1.2 (6 Dec 2026) — Patched (Full QA-M14/QA-M15)

PDF swapped to `testing_qa_complete_masterbook_v1_2.pdf` (21 pp, same page count as v1/v1.1 — a patch revision, not an expansion; the whole diff is 26 lines with exactly ONE content change site plus one typographic re-flow). Title metadata now reads "Testing & QA Master — Complete 10-Pack Masterbook (v1.2 Patched: Full QA-M14/QA-M15)".

- **QA-M15 callout REVISED (Pack 9 p.1): C2 FIXED — the v1.1 caveats are closed.** The callout now reads "QA-M15: Physical-Device Result Format **(24h Flake SLA)**" and specifies: store runs in `docs/qa/device_results.json`: {`timestamp_utc`, `suite_name`, `device_model`, `android_api`, `git_sha`, `cold_start_ms`, `peak_rss_mb`, `status`}. Storage location, timestamp, and suite name are all specified, and the field list IS the example JSON. Two notes: "pass/fail evidence" is now a `"status"` field (no enum given — pass/fail/flaky/quarantined is the obvious reading); "versioned table/JSON" is now a **single accumulating file**, not one file per run — that cuts against D11's recommended shape (see D15).
- **QA-M14 callout: UNCHANGED in v1.2.** Byte-identical to v1.1 — all v1.1 caveats stand (callout, not a section; no example test body; no CI placement; no decoder row).
- **C4 PARTIALLY RESTORED:** the 24h number is back in the book — "Fix or quarantine flakes within 24 h." — but only for flakes, inside the device-result context. The standalone "Quarantine Policy (Zero Broken Windows)" callout is **NOT** restored; D13 remains the authority for red builds generally (see D16).
- **C5 STILL DROPPED:** test-data builders — zero hits in the v1.2 extraction; D14 (keep as standing practice) still stands.
- **STILL WRONG:** Pack 3 §4 still pins `actions/checkout@v4` / `actions/upload-artifact@v4` (C6, second patch revision in a row untouched); `--cov-fail-under=80` still printed as a hard gate in three places (C7) — ratchet rule stands.
- **C10 NEW — the title overstates the patch:** "Full QA-M14/QA-M15" implies both callouts were completed, but only M15 changed; QA-M14 is byte-identical to v1.1. The "Full" applies to M15 only.
- **New decisions D15–D17:** D15 — adopt the v1.2 field list verbatim, decide the file shape per repo (single file fine for the LexiForge smoke cadence; one-file-per-run if the hub/vault ever record device results); recommended `status` enum `pass | fail | flaky | quarantined`. D16 — cite the book for the 24h **flake** SLA only; D13 stays the authority generally; do not claim the book restored the Quarantine Policy — it did not. D17 — delta track for the v1.2 lens.
- **Lens:** delta track, not a full re-audit — one content change site; everything else byte-identical including decoder, index, and both CI templates.

# C++/JUCE Audio Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 5 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `cpp_juce_audio_complete_masterbook_2_l0j0.pdf` — C++/JUCE Audio Complete 10-Pack Masterbook, all 10 packs, 25 pp (Pack 10 sits first in the PDF file order, then Packs 1–9). Packs 1–3 reproduced verbatim (same contents/code/tables; the meter EMA is now printed in the corrected 0.82/0.18 form in the book itself); Pack 4 NEW — JUCE 9 What's New & Migration; Pack 5 NEW — Real-Time Safety & Lock-Free Bridges; Pack 6 NEW — MIDI, Poly Synth & MPE; Pack 7 NEW — Plugin Hosting, State & pluginval; Pack 8 NEW — High-FPS UI, FFT, Waveforms & WebView; Pack 9 NEW — CMake, MSVC /MT, Catch2 & SHA CI; Pack 10 revised capstone — 4 architectures, 18-row decoder verified as a strict superset (all 10 original rows + 8 new, none dropped). Pack 4 is the same JUCE 9 Quick-Peek sheet already absorbed as Pack 5 of the expanded 6-pack — no disagreement between the copies; the expanded set's Pack 6 (TCS v2.3.0 sheet) exists nowhere in the 10-pack and stays unique to the expanded notes.

Fit here — the only repo this book lands in. Corrections, verified against TCS main: C8 — the big one: the 4-pack notes' DSP/APVTS/FIFO tie-ins are NOT in TCS code (zero ProcessorChain, SmoothedValue, APVTS/getRawParameterValue, AbstractFifo hits anywhere in src/). TCS's actual juce::dsp:: usage is IIR::Coefficients/Filter (src/LoudnessMeter.h) and StateVariableTPTFilter (src/VocalChannelPlugin.h, src/CvRackPlugins.h); parameter binding goes through Tracktion ValueTree, not APVTS. Those sections are now marked PATTERN, not shipped code, in the notes §2.2–2.4 and §12. C9 — renderToFile() is not TCS's render call (src/MixdownExporter.cpp:147,221 drives te::Renderer::RenderTask). C10 — VST scan is threaded but IN-PROCESS (src/MainComponent.cpp:37 — worker thread, generation guard, cancel support, but no child process, no dead-man's pedal file). C11 — Pack 9 §1 is the direct fix for the live clean-PC gap: no CMAKE_MSVC_RUNTIME_LIBRARY / /MT anywhere; scripts/package-windows.ps1 read in full (5,289 B) — PE MZ check, 12-file ZIP with SHA-256 validation, zero VC++ DLLs, zero redist step. C12 — Pack 8's WebView row is inert: JUCE_WEB_BROWSER=0 (CMakeLists.txt:151,190,301). Pack 4 version pins all verified against the upstream JUCE changelog: 9.0.6 real (2026-11-19, AAX SDK 2.10 + CoreMIDI use-after-free + WASAPI input-only fixes), 9.0.4 MIDI disconnection listener, 9.0.3 Opus + WebP + recursive LV2, 9.0.2 MP3 default, 9.0.1 TS WebView npm, lunasvg + Drawable→juce_graphics confirmed. Unsourced book claims flagged: "CoreAudio aggregate cuts latency by 11–25 ms" (no official number), "Opus up to 8 channels (Vorbis order)", "Dirty-Rect Repaints Save 80% UI CPU", 9.0.5 native-child-window items (plausible, unverified). Pack 9's checkout SHA 11bd7190… = real v4.2.2.

Still holding, re-verified: A-M1 FIXED at sampler level (src/HardwareRackPlugins.h "(audit A-M1)" comments) — do not re-fix; A-M2 UNVERIFIED (no detection in repo; TSan doesn't catch it; detection shapes are the TCS Pack 6 §6.4 dummy-buffer test and Pack 9 §3 operator-new counter); Oboe boundary exists, APK shell doesn't; IPC 9450 verified; UVR5 spec-only; loudness −14.0 LUFS is the coded default (src/GameForgeComponent.cpp:193,210, src/MixdownExporter.h:43) with −16 as a call-site choice; CMake version 0.1.0 vs v2.3.0 tag; JUCE submodule uninitialized in this clone so the 9.0.5 pin is not re-verified from source; mouseMagnify is the JUCE 9 gesture API; ASAN manual-only (option(TCS_ENABLE_ASAN ... OFF), no CI job); workflows tag-pinned but runners pinned (windows-2022).

Decisions for Glenn: D1 /MT vs /MD + redist; D2 JUCE 9.0.5 → 9.0.6 bump; D3 APVTS adoption vs blessing ValueTree as house pattern; D4 out-of-process VST scan + dead-man's pedal; D5 pluginval strictness-5 CI gate; D6 schemaVersion state versioning; D7 808 sequencer voice stack (MPESynthesiser + sample-accurate splitting — zero synth voices in code today, Pack 6 is the direct spec); D8 AudioThumbnailCache + dsp::FFT console; D9 flip JUCE_WEB_BROWSER; D10 −16 LUFS SFX/VO as coded default; D11 A-M2 detection method; D12 adopt the Forge ProcessorChain/SmoothedValue/AbstractFifo patterns or correct the record.

Working notes (tuned to this repo): `~/workspace/research_notes/cpp-juce-master-handbook-notes.md` (398 → 1,487 lines) on Phoenix's side. The separate JUCE Expanded 6-pack notes (set #10) were NOT rewritten — cross-reference where the two books overlap or disagree.

## OSS Licensing, Commercial Compliance & SBOM Governance Complete 10-Pack Masterbook

- `oss_licensing_compliance_sbom_complete_masterbook_0_zd9d.pdf` — OSS Licensing, Commercial Compliance & SBOM Governance Complete 10-Pack Masterbook, all 10 packs, 12 pp A4 (Pack 10 first in file order, then Packs 1–9). Packs: 1 License Taxonomy; 2 Copyleft & Linking; 3 AI Model & Weight Terms; 4 Media, Fonts & Maps; 5 Android Attribution; 6 Polyglot Auditing; 7 SBOM Standards (2026); 8 Dual-License & NOTICE; 9 CI License & SBOM Gates; 10 Gallery, Decoder & Index (4 blueprints, 22-row decoder, 4 agent prompts, 10 Golden Rules). Real Title/Subject metadata; Author Gemini; no date/version. Engineering reference, not legal advice — the book says so itself (Pack 1).

Fit here: the JUCE/Tracktion dual-license question is the strongest TCS surface in the program. TCS has NO root LICENSE file (no NOTICE, no THIRD_PARTY_LICENSES; zero SPDX headers in `src/`) — Pack 1's rule ("no license = All Rights Reserved") applies to Glenn's own code here. JUCE 9.0.5 is AGPLv3/commercial dual; Tracktion Engine is GPLv3-or-later/commercial dual — no commercial-license record visible in the repo.

Corrections, verified in code: C1 — Pack 6 labels both JUCE and Tracktion as AGPLv3: right for JUCE 9.0.5 (AGPL-3.0-only or commercial — the AGPL network-use trigger DOES apply to JUCE), wrong for Tracktion (GPL-3.0-or-later or commercial). The book's AGPL label overstates the risk for Tracktion only. C2 — Pack 9's CI workflow as printed violates Glenn's SHA-pin decision (`anchore/sbom-action@v0`, `aquasecurity/trivy-action@master`) and is a fragment (starts at `jobs:` — no `on:`, no `name:`, no checkout step) — do not copy verbatim; re-pin to full 40-char SHAs. C3 — Pack 9's `scanners: "license"` + `severity: "HIGH,CRITICAL"` combination is suspect (license findings carry no severity). C13 — zero license/SBOM CI gates in ANY repo; Pack 9 is greenfield everywhere. C18 — "CISA 2026 elements" is unsourced framing (CISA's SBOM minimum-elements guidance is 2021).

Decisions for Glenn: D2 root LICENSE for TCS (MIT? GPL? LicenseRef-Proprietary?) — Pack 8's root layout is the shape; D7 JUCE/Tracktion commercial license — record it or confirm open-source compliance (AGPL for JUCE, GPL for Tracktion; revenue thresholds, license keys). No record visible in the repo; do NOT assume Glenn lacks one — it is unverified; D3 Pack 9 gate adoption order + SHA re-pinning (workflow-file changes are token-blocked for this VM: draft-from-here, Glenn applies it).

Working notes (tuned to this repo): `~/workspace/research_notes/oss-licensing-compliance-sbom-master-handbook-notes.md` on Phoenix's side.

## v1.1 (5 Dec 2026) — Patched

- `oss_licensing_compliance_sbom_complete_masterbook_v1_1.pdf` — OSS Licensing, Commercial Compliance & SBOM Governance Complete 10-Pack Masterbook (v1.1 Patched), 12 pp A4. Exactly 4 change sites, all in Packs 6 and 9; everything else text-identical to v1.

Corrections vs v1: **C1 OVERCORRECTED in v1.1** — Pack 6 now labels both as GPLv3 (not AGPLv3): right for Tracktion, WRONG for JUCE 9.0.5, which is AGPL-3.0-only (verified at the pinned JUCE submodule). The v1.1 "fix" trades one error for another — do not cite GPLv3 for JUCE. **C2 PARTIALLY FIXED** — Pack 9's workflow now has `on: [pull_request, push]` and all three actions as `<40-char-commit-sha>` placeholders with "(never @v4/@v0/@master!)" warnings, but a placeholder is not a pin and it still lacks `name:`, `permissions:`, and step names — the lens must resolve real SHAs before the gate lands (D11). **C5 PARTIALLY FIXED** — the hard-block tier now reads "Fails PR (exempt own GPL-3.0 on GPLv3-by-design repos)", but as a parenthetical, not a worked policy, and Pack 10's decoder row and Golden Rule 9 still read as unconditional "block GPL-*" (D12). **C3 STILL WRONG** — `scanners: "license"` + `severity: "HIGH,CRITICAL"` retained verbatim. Minor wording loss in v1.1: "and license keys" dropped from the tracking sentence — TCS keeps license-key tracking anyway (D7).

Lens: DELTA TRACK, not a full re-audit.

## v1.2 (7 Dec 2026) — Patched

- `oss_licensing_compliance_sbom_complete_masterbook_v1_2.pdf` — OSS Licensing, Commercial Compliance & SBOM Governance Complete 10-Pack Masterbook (v1.2 Patched), 12 pp A4, same page count as v1.1. PDF swapped; the v1.1 file is removed (one version of the book in docs/handbooks/, per the QA v1.0→v1.1→v1.2 pattern).

Exactly one content change site, plus whitespace reflow: **SDXL row ADDED (Pack 3)** — SDXL / Stability CL: sd_xl_base_1.0 Open RAIL++-M; sdxl-turbo Stability AI CL (free < $1M/yr); Conditional — verify revenue tier; pin weight URL + SHA-256 in ML-BOM.

**C1 STILL WRONG in v1.2** — Pack 6 still reads "Dual-licensed frameworks (JUCE/Tracktion GPLv3 vs. Commercial)" and "Frameworks like JUCE or Tracktion Engine offer GPLv3 (not AGPLv3—no SaaS network-use trigger)". JUCE 9.0.5 is AGPL-3.0-only — the "not AGPLv3" wording is still wrong for JUCE. **C3 STILL WRONG** — Pack 9 still reads `scanners: "license"` + `severity: "HIGH,CRITICAL"`. The v1.1 README errata above ("C1 OVERCORRECTED in v1.1", C3) stays verbatim as the mitigation until a Drive rebuild actually fixes C1 + C3. Re-placed 8 Dec 2026 on Glenn's expanded "place everything" call, errata kept — do not cite v1.2 as the fix.

Lens: DELTA TRACK, not a full re-audit — one content change site; everything else text-identical to v1.1.

## MCP Tool Bridges & Multi-Agent Complete 10-Pack Masterbook

- `mcp_tool_bridges_multiagent_complete_masterbook_3_5mtm.pdf` — MCP Tool Bridges & Multi-Agent Complete 10-Pack Masterbook, all 10 packs, 12 pp A4 (Pack 10 first in file order, then Packs 1–9). Packs: 1 MCP Transports (2026); 2 Tools, Resources & Schemas; 3 Localhost Security; 4 Studio REST/MCP Bridges; 5 Multi-Agent Orchestration; 6 Context & Compaction; 7 Timeouts & Process Groups; 8 Injection & Sandboxing; 9 Inspector & Contract CI; 10 Gallery, Decoder & Index (4 blueprints, 22-row decoder, 4 agent prompts, 10 Golden Rules). Names its protocol version — **2026-07-28** (verified real). Real Title/Subject metadata; Author Gemini; no publication date.

Fit here: TCS runs the ONLY genuine FastMCP server in Glenn's repos — `mcp/daw_mcp_server.py` (stdio → DAW IPC 127.0.0.1:9450). Packs 2, 5, 7 land here. Pack 2's consolidation spec is the direct question for the server's **75** `@mcp.tool` functions (counted 5 Dec) vs the book's 5–15 cohesive-tools ceiling — the server is otherwise disciplined (zero `print()` calls, so stdout purity holds; DAW IPC timeouts everywhere; Pydantic bounds throughout). Pack 7's `start_new_session` + `os.killpg()` process-group reaping is new ground: TCS's Demucs worker uses an argv list with `timeout=180` but reaps only the direct child — a hung Demucs (torch workers) leaves grandchildren behind. Pack 5 codifies the operating model this program already runs on (Work Orders, read-only hostile auditor, 1 Git Job per Clone, worktree isolation — the rule the 5 Dec Recovery collision broke).

Corrections, verified in code: C4 — TCS 75 tools, vault 20, both over the 5–15 ceiling; the consolidation spec lives in set #21's Pack 4 (8–15 workflow tools), which this book's decoder DROPPED. C6 — the book's retry budget (3–5 tries) contradicts Glenn's rule (2) — Glenn's rule wins. C8 — the book uses the v1-era `from mcp.server.fastmcp import FastMCP` spelling and never mentions SDK v2; TCS pins `mcp>=1.2.0,<2` (`mcp/requirements.txt`), so the v1 spelling is correct for TCS today — do NOT "fix" the import to `MCPServer` while the pin is `<2`. C9 — spec 2026-07-28 VERIFIED real; DNS-rebinding CVE-2025-66416 (Python `mcp`, fixed 1.23.0, CVSS 8.1) is real. C10 — killpg is new ground everywhere (zero `start_new_session`/`killpg` hits in TCS `mcp/`). C13 — Golden Rule "0." is a typesetting bug for Rule 10. C14 — the Pack 8 secret-scrubber regex covers `ghp_`, `AIza`, `Bearer` but not Glenn's own credential shapes (`github_pat_`, 1Password refs, MCP-local tokens) — extend before adopting. Decoder is NOT a strict superset of set #21's 15-row decoder (5 rows dropped, 1 changed, 12 new) — keep both decoders.

Decisions for Glenn: D4 TCS 75 tools — consolidate into 8–15 workflow tools (set #21 Pack 4's shape) or keep the 1-to-1 surface and accept the token cost? D6 SDK v2 pin — lift `mcp>=1.2.0,<2` and adopt the `MCPServer` spelling, or stay on v1? D7 killpg adoption — adopt Pack 7's helper in the Demucs worker (and the vault tools / hub subprocess calls)? D10 confirm Glenn's retry budget of 2 stands over this book's 3–5 (recommend yes).

Working notes (tuned to this repo): `~/workspace/research_notes/mcp-tool-bridges-multiagent-master-handbook-notes.md` on Phoenix's side.

# On-Device AI & Local LLMs Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `local_ai_complete_masterbook_3_ib7k.pdf` — On-Device AI & Local LLMs Complete 10-Pack Masterbook, all 10 packs, 24 pp (GGUF, Quantization, KV Cache & Decoding; Runtimes: llama-server, Ollama, JNI & RAG; Agents, MCP, Context & Pitfall Audit; KV-Prefix Caching & Sessions; Android NDK llama.cpp & Thermals; Structured Output & Speculative Decode; Embeddings, VLMs & Rerankers; Model Delivery & SHA-256 Integrity; Benchmarking, Peak RSS & CI Gates; Local AI Gallery & Master Index)

Fit here — light. TCS has no on-device LLM work itself. Pack 6's json_schema shape applies to the TCS `mcp/llm_router.py` Ollama calls (sampler-enforced structured output instead of post-parse validation); Pack 3's streamable-http is the shape of the TCS audio bridge (DAW IPC 9450 → MCP → REST); Pack 4 blueprint B (Local Studio Hub: Ollama/llama-server + MCP tools) is the hub-side pattern. Speculative decoding does not apply (llama-server flags, not Ollama). The Ollama bridge runs on 127.0.0.1:11450; GhostBrain.cpp/h + AiBrainSettingsComponent are the in-DAW AI surfaces. Cross-app GGUF context (Glenn, 6 Dec 2026): the shared model store is /storage/emulated/0/Documents/.Sovereign_GGUFs — TCS's Ollama leg does not currently read GGUFs from it; do not assume it does.

Corrections, verified in the notes (~/workspace/research_notes/local-ai-master-handbook-notes.md §11): the book contradicts itself on the Ollama port — Pack 2 shows 11434, Pack 7 uses 11450 correctly; 11450 wins everywhere. Packs 1–3 are reprinted verbatim from the 4-pack, so all four 4-pack errors carry over: Ollama 11434, "nomic (384d)" (nomic-embed-text is 768d), "pin n_threads to your 4 performance cores" (2 on the Dimensity 6300), and the 3B "mobile sweet spot" (a 3B Q4_K_M is ~2.2 GB at 4K ctx before OS overhead — not a realistic daily model on a 4 GB phone; the Moto G tops out at 1.7B). Model names are one generation behind the Dec 3 deep dive (qwen2.5-era in Packs 1–3; qwen3:8b in Pack 6) — the engineering is current, the names are not. TCS's `mcp/llm_router.py:18` still pins qwen2.5:3b; the qwen3.5:4b swap has not landed there either. Pack 7's int8 embedding shape is not a drop-in for a float32 vec0 store. No date or version printed anywhere in the PDF.

Working notes (tuned to this repo): `~/workspace/research_notes/local-ai-master-handbook-notes.md` (~1,500 lines) on Phoenix's side.

# Godot 4 Cheat Sheets (4-Pack) (Dec 2026)

Reference set placed 8 Dec 2026 on Glenn's "place them all" call. Keep in repo so any agent working the DAW can read the same source.

- `godot_4_complete_masterbook_v1_1.pdf` — Godot 4 Cheat Sheets (4-Pack), all 4 packs combined v1.1, 14 pp (UI, Menus & HUDs; Shaders, Lighting, Particles & Audio; Architecture, Signals, Resources, FSMs & Save-Export; Visual Node Gallery & Prompt-Builder)

Fit here — real but thin. The repo already exports Godot packs: GameForgeComponent's "Export Godot Audio Pack" button and WO-024 `game.export_godot_pack` (DawIpcServer.cpp:3384) write `audio_manifest.json` ({schema_version, bpm, assets: [{path, category, loop, duration_sec, lufs, peak_db, variation_group}]}) into `<export_root>/{bgm,sfx,ambient,vox}/`, ready to drop into a Godot project. This book is the engine-side reference for that consumer: Pack 3's architecture/signals/resources/FSMs + save-export, Pack 2's audio row, Pack 4's node gallery for naming the nodes the manifest's assets attach to. It is NOT the game-audio export book — the TC-16 Godot/game-audio export domain set (manifest schema, audio import pipeline, res://audio/ layout rules) does not exist on Drive; that commission is still Glenn's call.

Corrections, verified in code and in the book: v1.1 vs v1.0 is exactly one change site — the 16 KB Android Export row now requires Godot 4.5+ / NDK r28b export templates (was 4.4+), the Android 15+ / Google Play 16 KB ELF page requirement. That pin matters to the Android/Oboe APK shell candidate (WO-040+). Pack 2's audio coverage is one row inside a shaders/particles pack — do not cite it as the manifest or mix spec; the manifest spec lives in docs/blueprints/WO-024.md.

Decisions for Glenn: TC-16 Godot/game-audio export domain book — commission or not (the 4-pack does not cover it).

Working notes (tuned to this repo): `~/workspace/research_notes/godot-4-master-handbook-notes.md` on Phoenix's side.

# TypeScript MCP Servers, Zod Schemas & Local Tool Bridges Complete 10-Pack Masterbook (Dec 2026)

Reference set placed 8 Dec 2026 on Glenn's "place them all" call. Keep in repo so any agent working the DAW can read the same source.

- `typescript_mcp_complete_masterbook_v1_1.pdf` — TypeScript MCP Servers, Zod Schemas & Local Tool Bridges Complete 10-Pack Masterbook v1.1, all 10 packs, 12 pp (MCP TS SDK v2 Core; Zod 4.6 Tool Contracts; Streamable HTTP & 403; Resources & Path Jailing; Safe Subprocess Bridges; REST / Ollama Adapters; TS MCP Clients & Hosts; ESM Packaging & Logs; Vitest & Security CI; Gallery, Decoder & Index). Names its protocol version — 2026-07-28 (verified real).

Fit here — the companion-side reference, not the current server's. TCS's own server is Python FastMCP (mcp/daw_mcp_server.py, stdio → DAW IPC 127.0.0.1:9450); this book is TypeScript. Its landing surface is the LAN Web Companion (WO-040+ candidate): Pack 3's streamable-http + DNS-rebinding 403 is the shape of the TCS audio bridge (DAW IPC 9450 → MCP → REST); Pack 6's REST/Ollama adapters map to mcp/llm_router.py; Pack 5's process-group kill (spawn(shell: false), detached: true, process.kill(-pid)) is the same shape as MCP Tool Bridges Pack 7 — TCS's Demucs worker still reaps only the direct child. The companion itself is still decision-gated — docs/LAN_COMPANION_SECURITY_GATE.md is a GATE, not a build plan (loopback half PASS, LAN half FAIL: no LAN listener, no opt-in flag, no SSRF allowlist on llm_router.py:99, no path jail in mcp/). Placement does not authorize the build.

Corrections, verified in the book: v1.1 vs v1.0 — SDK pin >=2.3.0 (fixes CVE-2026-111770, CVSS 7.7 in v2.0–2.2; 2.4.0 current); the Node HTTP adapter is now toNodeHandler(createMcpHandler(...)) — v1.0's bare createMcpHandler is not a Node handler; the DNS-rebinding defense is now an exact URL hostname check — v1.0's startsWith("http://127.0.0.1") origin check is bypassable, do not copy it. Pack 6's auth header is now [process.env.LOCAL_AUTH_HDR ?? "X-Vault-API-Key"]. The book's 5–15 tool ceiling vs TCS's 75 FastMCP tools stands (same D4 as the MCP Tool Bridges book).

Decisions for Glenn: LAN Web Companion go/no-go (placement is not the build); D4 75-tool consolidation; D6 SDK v2 pin (Python side).

Working notes (tuned to this repo): `~/workspace/research_notes/typescript-mcp-master-handbook-notes.md` on Phoenix's side.

# Media Processing & FFmpeg Cheat Sheets (4-Pack) (Dec 2026)

Reference set placed 8 Dec 2026 on Glenn's "place them all" call. Keep in repo so any agent working the DAW can read the same source.

- `media_ffmpeg_complete_masterbook_v1_1.pdf` — Media Processing & FFmpeg Cheat Sheets (4-Pack), all 4 packs combined v1.1, 9 pp (FFmpeg Core Pipeline, Containers & Codecs; Audio Processing, Loudness, ID3 Tags & Cover Art; Video Filters, filter_complex, GPU Accel & HLS; Visual FFmpeg Pipeline Gallery & Master Index)

Fit here — LIGHT. Zero FFmpeg hits in src/, scripts/, mcp/, CMakeLists.txt — TCS does not shell out to FFmpeg anywhere. The book's value here is Pack 2 loudness as a reference for the export/normalize surface (loudnorm=I=-14:TP=-1.5:LRA=11; Whisper WAV prep -vn -ac 1 -ar 16000 -c:a pcm_s16le) and the Pack 4 decoder rows for media bugs. TCS's own loudness code pins -14.0 LUFS (src/GameForgeComponent.cpp:193,210; src/MixerComponent.cpp:1129 "Streaming -14 LUFS").

Corrections — STANDING TENSION, not resolved: the book's streaming recipe pins −14 LUFS / −1.5 dBTP, and its v1.1 glossary pins "−1.5 dBTP game/streaming target; −1.0 dBFS hard PCM ceiling". The placed Tracktion book pins −1.0 dBTP streaming (−14 LUFS / −1.0 dBTP streaming, −16 / −1.5 game SFX/VO — README:25). The two books disagree on the streaming true-peak target and Glenn has not reconciled them; do not silently adopt the FFmpeg −1.5 dBTP as the TCS streaming target. v1.1 vs v1.0 is one loudness-glossary rewording (BS.1770 citation added) plus table reflow; nothing else changed.

Decisions for Glenn: the streaming dBTP pin (−1.0 vs −1.5) — still open; do not decide it in a PR body.

Working notes (tuned to this repo): `~/workspace/research_notes/media-ffmpeg-master-handbook-notes.md` on Phoenix's side.
