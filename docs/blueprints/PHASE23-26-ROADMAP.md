# Toxic Creationz Studio — Phases 23–26 Master Expansion Map (808 Hardware Sequencer, LAN Web Companion, Android/Oboe APK Shell & v2.3.0 Hardening)

Designed to extend **Toxic Creationz Studio `v2.3.0`** (`main` at `41694fe`, `WO-001`–`WO-039` shipped) across four sequential, tightly scoped phases while keeping the **Dell Latitude 5400 (Intel i5)** desktop build fast, warning-free, and ASAN-clean.

| Phase | Target Tag | Worktree Branch | Work Order | Suite & Core Deliverables | Core C++ / Python / Android Modules |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Phase 23** | `v2.4.0` | `dev/v2.4-808-sequencer` | `WO-040.md` | **Editable 16-Step Hardware Sequencer Wired to `Tr808DrumPlugin`** | `src/Tr808SequencerState.h`, `Tr808DrumPlugin` clock wiring, `src/Tr808SequencerComponent.h/.cpp`, `drum808.*` RPCs & MCP tools |
| **Phase 24** | `v2.5.0` | `dev/v2.5-lan-companion` | `WO-041.md` | **Lightweight LAN Web Companion (VO Booth & RPG Soundboard)** | `mcp/lan_companion_server.py`, `mcp/companion_ui.html`, PIN/HMAC auth, `MainComponent` Companion status/toggle |
| **Phase 25** | `v2.6.0` | `dev/v2.6-android-oboe-shell` | `WO-042.md` | **Runnable Android / Oboe APK Shell (ARM64, 16 KB Aligned)** | `android/` Gradle + CMake + JNI + `TcsOboeEngine.h/.cpp`, `MainActivity.kt` (Compose 808 + LAN Companion), `scripts/build-android.ps1` |
| **Phase 26** | `v2.7.0` | `dev/v2.7-v23-polish` | `WO-043.md` | **v2.3.0 Detachable UI Hardening & Regression Audit Sweep** | `LayoutState.h` display-bounds clamping, `DetachablePanelWindow` teardown & hotkey forwarding, corruption-resilience smoke tests |

## Updated `AGENTS.md` Execution Rules (Mandatory for WO-040+)
1. **Dedicated Worktree Only:** Cut every phase branch in a dedicated `git worktree` from `main` (never commit directly on `main` or dirty the primary clone).
2. **PR + Squash-Merge Discipline:** Open a Pull Request for each phase against `main`. Squash-merge **only** when all CI checks are green (Windows, Linux, macOS) and the PR merge state is `CLEAN`.
3. **Prune After Confirming:** Tag the squash-merge commit on `main`, publish the release with the SHA-256-verified portable ZIP, and prune the worktree + local/remote feature branch **only after confirming** the release and `main` state.
4. **No Workflow File Edits:** Do **not** edit `.github/workflows/*` from the executor VM.
5. **Untracked Local Files Stay Untouched:** Keep `Muse.txt`, `docs/TO_HERMES.md`, and `docs/blueprints/wo_022b.md` excluded and hash-verified untouched.
6. **Non-Negotiable Local Gates (Every Phase):**
   - `0` MSVC compiler errors / `0` `warning C####` across `tcs_core_isolation` and `AIDAW`.
   - Zero heap allocations in any audio-thread `applyToBuffer()` / Oboe `onAudioReady()`.
   - Full Python `py_compile` + `python -B -m unittest discover -s mcp -p "test_*.py" -v` green.
   - `5/5` Release `--smoke-test` PASS + isolated `RelWithDebInfo` Windows ASAN `--smoke-test` `1/1` PASS (then remove `out/asan`).
   - Validated `dist\ToxicCreationzStudio-win64.zip` (CRC, file inventory, x64 PE, source-hash, SHA-256 match).
