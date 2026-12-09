<!-- Genesis: new file, 8 Dec 2026 — Toxic Creationz Studio repo-root cognitive file, 4-file protocol. -->
# brain.md — Toxic Creationz Studio

**What this file is.** Toxic Creationz Studio's repo-root cognitive file
under the 4-file Cognitive Root Protocol. A map, not an encyclopedia:
directory / module topology, entry points, commands, and typed links
to external knowledge. Pointers only — never inline full docs. Every
path in the on-main sections below was verified against main's tree
(`458406f`, 8 Dec 2026). Paths in open PRs are marked as such and are
NOT on main yet. Distinct from the Codex Brain skill and from the
Drive/SQLite Codex store. If this file disagrees with
`docs/SHARED_BRIEF.md`, `docs/REPO_STATE.md`, or the standing merge
rule, those win — see `soul.md` for the precedence ladder.

## Read order

`soul.md` → `intent.md` → `memory.md` → `brain.md`, before touching
code. (`AGENTS.md` carries the same instruction.)

## Topology (on main)

```
.                               # repo root
├── soul.md / intent.md / memory.md / brain.md
│                               # 4-file Cognitive Root Protocol
├── AGENTS.md                   # read order + working pointers
├── cognitive-root-manifest.json# file inventory + hashes
├── README.md / CONTRIBUTING.md / CODEOWNERS (.github/)
│                               # README: product + build; CONTRIBUTING:
│                               # contribution rules; CODEOWNERS: a map,
│                               # not a gate
├── CMakeLists.txt              # tcs_core / tcs_core_isolation /
│                               # tcs_tests; TCS_OWN_CXX_SOURCES (new
│                               # .cpp files MUST be added here
│                               # alphabetically — a sync test enforces it)
├── .gitmodules                 # third_party/JUCE + third_party/tracktion_engine
├── .gitattributes / .gitignore # P-A2 (incl. *.ps1 eol=lf vs crlf flag)
├── .githooks/pre-commit        # leak gate (staged scope only)
├── src/                        # C++ JUCE/Tracktion DAW core (~100 files)
├── mcp/                        # Python FastMCP bridge (75 tools)
├── scripts/                    # package-windows.ps1, test-windows-smoke.ps1,
│                               # test-release-smoke.ps1, watch-remote.ps1
├── tests/                      # Catch2 tcs_tests (TcsTests.cpp,
│                               # TcsDspTests.cpp, TcsTestMain.cpp,
│                               # TcsTestSupport.h)
├── tools/                      # leak_scan.py, coverage-report.py,
│                               # bisect-python.sh
├── docs/                       # SHARED_BRIEF.md, REPO_STATE.md (refreshed
│                               # 8 Dec 2026, this PR), LOOP_RULES.md,
│                               # FUZZING.md, LAN_COMPANION_SECURITY_GATE.md,
│                               # SECRET_PURGE_RUNBOOK.md, RELEASE_CHECKLIST.md,
│                               # PLUGIN_LINKS.md, ANDROID_OBOE_PORT.md,
│                               # device-results.md, decisions/,
│                               # blueprints/ (WO-021..WO-039, PHASE8-9,
│                               # PHASE15-18, RELEASE-v1.0.0), handbooks/
├── docs/handbooks/             # 16 books on main + README.md
├── .github/workflows/          # cross-platform-build.yml,
│                               # windows-build.yml (TOKEN-BLOCKED from
│                               # this VM — Glenn's browser route)
└── docs/qa/                    # README.md only — no run records yet,
                                # no QA run attests main
```

## Modules

- `src/` — C++ DAW core. Entry: `src/Main.cpp` (JUCEApplication,
  `--smoke-test` headless mode, WO-001..WO-039 smoke blocks).
  `src/DawIpcServer.cpp/.h` — JSON-RPC over loopback
  `127.0.0.1:9450` (75 tools' server half; per-launch 256-bit
  loopback token, first-frame auth, 30 s idle timeout, read-only
  default scope — PR #46). `src/MixdownExporter.cpp/.h` —
  bounce/render + the undo-time-only `EditEpoch` guard (PR #44
  round 5). `src/ExportPathGuard.h` — export choke point (PR #45).
  `src/GhostBrain.cpp/.h` + `src/AiBrainSettingsComponent.h` —
  in-DAW AI surfaces. `src/LoudnessMeter.h` — BS.1770-style
  K-weighted gated LUFS. `src/StepSequencerComponent.cpp/.h` —
  the sequencer UI exists (MidiClip-backed grid; the perf report's
  "zero `te::StepClip` hits" was about the Tracktion class, not the
  UI). `src/RpgSoundboardPlugin`, `src/Tr808DrumPlugin` (in
  `HardwareRackPlugins.h`), `src/VintageSamplerPlugin`,
  `src/GameForgeComponent`, `src/MusicTheoryEngine`,
  `src/GhostTutorComponent`, `src/MixCdBlender`.
- `mcp/` — Python FastMCP bridge. Entry: `mcp/daw_mcp_server.py`
  (FastMCP server; `TOOL_SCOPES` 19 READ_ONLY / 54 MUTATE /
  2 DESTRUCTIVE over all 75 tools; `send_daw_rpc` fails closed
  without `TCS_DAW_IPC_TOKEN`). `mcp/llm_router.py` — local Ollama
  fast path (pinned `127.0.0.1:11450`, model `qwen2.5:3b` at
  `:18`; cloud `:free` heavy path; env-var-only keys, no
  `api_key` persistence). `mcp/mcp_guards.py` — bounded workers,
  semaphores 1/2/4, idempotency registry, RPC budget table
  (ghost.ask → 30 s). `mcp/ai_audio_worker.py`,
  `mcp/voice_clone_worker.py`, `mcp/vo_academy_worker.py`,
  `mcp/audio_identify_worker.py`, `mcp/riff_remixer.py` —
  out-of-process workers (Demucs killpg + `start_new_session` +
  scrubbed env). `mcp/test_mcp_server.py` — 202 tests (last
  verified on the #72 pre-merge tree).
- `tests/` — Catch2 `tcs_tests`. `tests/TcsDspTests.cpp` — the
  A-M2 detection test (scoped global operator-new counter, 17
  plugins × 100 blocks at 128 samples, assert 0 allocs) + the
  `[!shouldfail]` sabotage canary. `tests/TcsTests.cpp` — QA-B
  seed slice + splash timing tests (PR #54, merged `5ab34ff`).
- `docs/blueprints/` — WO-021..WO-039 work orders + PHASE8-9 /
  PHASE15-18 roadmaps + RELEASE-v1.0.0. (Note: the two roadmap
  files are DISTINCT — an inventory once duplicated one's SHA-12
  prefix onto the other's row; resolved 7 Dec 2026.)
- `docs/decisions/` — `masterbook-closeout-2026-12-06.md` (the
  6 Dec closeout decisions).

## Entry points

- `src/Main.cpp` — app entry; `--smoke-test` runs the WO smoke
  blocks (WO-008 bounce, WO-023 SFX forge, WO-024 Godot pack).
- `src/DawIpcServer.cpp` — RPC handlers (`game.forge_sfx_batch`,
  `game.export_godot_pack`, `mixer.auto_balance_lufs`,
  `track.bounce_to_stem`, `ghost.ask`, …).
- `mcp/daw_mcp_server.py` — MCP entry (`python -m` / FastMCP
  stdio); DAW must be running first (IPC `127.0.0.1:9450`).
- `mcp/llm_router.py` — LLM routing entry (Ollama
  `127.0.0.1:11450` only; cloud leg needs env-var key).
- `tools/leak_scan.py` — the pre-commit leak gate (run manually:
  `python tools/leak_scan.py`; staged scope only).
- `tools/coverage-report.py` — QA-K coverage baseline
  (`mcp/COVERAGE.md`).

## Commands (exact; CI is the acceptance authority for C++)

- Python suite (runs on this VM): `python -m pytest mcp/test_mcp_server.py -q`
  — expect **162 passed**. (Linux CI runner is Python 3.10:
  `asyncio.TimeoutError` is a DISTINCT class from builtin
  `TimeoutError` there — assert on `asyncio.TimeoutError`.)
- C++ build + smoke (CI only; no toolchain on this VM):
  Windows `build-and-smoke-test`, Linux `linux-release`, macOS
  `macos-release`. Do not attempt a full JUCE/Tracktion build on
  this VM — host OOM kills it.
- New `.cpp` file? Add it to `TCS_OWN_CXX_SOURCES` in
  `CMakeLists.txt` alphabetically — the sync test fails otherwise.
- Leak gate: `python tools/leak_scan.py` (staged files).
- Worktrees: one per track/PR, cut fresh from main;
  `git worktree remove` (never `rm -rf`) to exit.

## Verified technical facts (pointers, not a stale copy)

- **JUCE 9.0.5, AGPL-3.0-only** (pin `d60b7a7`) **OR commercial
  dual; Tracktion Engine, GPL-3.0-or-later** (pin `c629312`) **OR
  commercial dual.** Verified three ways at the pinned submodules
  (`third_party/JUCE`, `third_party/tracktion_engine`). Never cite
  "GPLv3" for JUCE.
- **TCS license decided — private, personal use** (`LICENSE` at
  the repo root, Glenn, main chat 8 Dec 2026 ~18:50 CST). TCS is
  not open source; the repo stays public on GitHub. Permissive
  code with attribution is compatible; GPL/AGPL stays ideas-only.
  The Magenta copy turn is STOPPED on an execution-risk flag
  (8 Dec ~18:52 CST) awaiting Glenn's call. The upstream JUCE /
  Tracktion commercial-vs-open elections remain open (no
  commercial licence recorded).
- **GGUF canonical:** `/storage/emulated/0/Documents/.Sovereign_GGUFs`
  via SAF, never storage root. TCS is Windows desktop — zero
  on-device GGUF surface; the Ollama leg does not read GGUFs from
  the shared store.
- **DAW IPC `127.0.0.1:9450`** (`src/DawIpcServer.cpp`,
  `mcp/daw_mcp_server.py:4`); **Ollama `127.0.0.1:11450`**
  (`mcp/llm_router.py:36,167` — the book's 11434 is wrong).
- **−14 LUFS default** (`src/MixdownExporter.h:230`
  `targetLufs = -14.0`; `src/DawIpcServer.cpp:2391`
  `params.getProperty("target_lufs", -14.0)`). Book split:
  streaming −14 / −1.0 dBTP, game SFX/VO −16 / −1.5 dBTP;
  Glenn's −16 pin still open. Waveform 14.1's own default is
  −14 LUFS/−1 dBTP (same-engine precedent, REA pass 2).
- **Isolation boundary (D1, CLOSED AS NARROWED):** source-level,
  not link-level, enforced by
  `test_core_isolation_no_gui_includes_or_gui_links` in
  `mcp/test_mcp_server.py:1716`.

## Knowledge links (typed)

- **Governing docs:** `docs/SHARED_BRIEF.md` (brief + worktree
  rule), `docs/REPO_STATE.md` (refreshed 8 Dec 2026, this PR),
  `docs/LOOP_RULES.md` (Rules 9–12 + merge-shape/revert table),
  `docs/decisions/masterbook-closeout-2026-12-06.md`.
- **Live state:** `docs/state/` — merged by PR #53 (8 Dec 2026,
  `97bf8eff`):
  `REPO_STATE-2026-12-07.md` (fresh snapshot),
  `README.md` (index + SHA-256 table), `audits/` (11 root audit
  files), `rea/` (REA pass-1 + pass-2 reports),
  `reconciliation-2026-12-04.md` + `reconciliation-2026-12-06.md`
  (snapshots), `local-model-specs-2026-12-04.md` (spec pack),
  `sweep-2026-12-07.md`.
- **Handbooks on main** (`docs/handbooks/`, 16 books +
  `README.md`): Windows Desktop Packaging; TCS Tracktion Engine
  AI DAW; C++/JUCE Expanded 6-pack; Performance Profiling; MCP
  Servers & Agent Orchestration; Android Audio / Oboe / Whisper;
  Python API; Git / CI-CD; Testing / QA v1.2; C++/JUCE Audio; OSS
  Licensing / SBOM v1.2; MCP Tool Bridges & Multi-Agent;
  On-Device AI & Local LLMs; Godot 4; TypeScript MCP v1.1;
  Media/FFmpeg v1.1. No open handbook PRs.
  Known staleness (flagged, not fixed here): #31's "TCS itself is
  C++ JUCE 9 with no MCP server inside the DAW" line (FastMCP is
  real in `mcp/daw_mcp_server.py`); #42's killpg "new ground"
  (M-B3 landed in #47); OSS v1.2 C1/C3 still wrong (Drive rebuild
  owed); FFmpeg −1.5 dBTP vs Tracktion −1.0 dBTP tension.
- **Drive — "coding cheat sheets" folder** (Google Drive, link
  only — do not move; the Codex Brain skill inventories it by
  path, 64 sets + 1 zip). PDFs are human reading; the canonical
  agent memory is Markdown.
- **Reconciliation log (VM-side, live):**
  `~/workspace/toxic-creationz-reconciliation-2026-12-06.md` —
  the running record; the placed copy in `docs/state/` is a
  snapshot of it.
- **REA scratch (VM-side):** `~/workspace/rea-scratch/rea-*.md`
  (per-candidate deep notes); `~/workspace/goals/toxic-creationz-studio/files/rea-report-*.md`
  (pass-1 + pass-2 reports). No decompiled output exists; no
  clean room is populated.

## Merged since this file was written (all on main now)

- `src/SplashScreenComponent.h/.cpp` + Main.cpp wiring + 4 Catch2
  timing tests — JUCE startup splash (700 ms minimum display,
  5 s animation-motion cap, dismiss on init-complete; logo seam
  is `SplashScreenComponent::drawLogoMark()`, draws nothing today).
  PR #54 (merged `5ab34ff`). Untested: no Windows runtime run
  from this VM — laptop cold-start check owed.
- `docs/handbooks/` additions — 3 books, all merged 8 Dec 2026:
  TypeScript MCP v1.1 (#56, `fbc5985`), Media/FFmpeg v1.1 (#57,
  `b2f6dbe`), OSS Licensing v1.2 (#58, `05913c7`).

## Pending — in open PRs, NOT on main (do not cite as on-main paths)

- Nothing — zero open PRs (verified live 8 Dec 2026 ~07:10 CST).
