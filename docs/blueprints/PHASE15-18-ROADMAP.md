# Toxic Creationz Studio — Phases 15–18 Master Expansion Map (Hybrid Cloud/Local, Guitar Suite, FX Reverse-Engineer & Mix-CD/VO Academy)

Designed for the **Dell Latitude 5400 (Intel i5)** hybrid workflow: zero-latency C++20 real-time DSP and local UVR5 model reuse on-device, with heavy reasoning and remix/coaching tasks offloaded to OpenRouter / OpenCode / UnoRouter `:free` APIs (falling back cleanly to local Ollama on `127.0.0.1:11450` and deterministic local solvers).

| Phase | Branch | Work Order | Suite & Core Deliverables | Core C++ / Python Modules |
| :--- | :--- | :--- | :--- | :--- |
| **Phase 15** | `dev/v1.8-hybrid-uvr5` | `WO-032.md` | **Hybrid Cloud/Local LLM Router, UVR5 Model Reuse & Song-to-MIDI Deconstructor** | `mcp/llm_router.py`, `mcp/ai_audio_worker.py` (`discover_uvr5_models`, `audio-separator` reuse), `deconstruct_song_to_midi` |
| **Phase 16** | `dev/v1.9-guitar-suite` | `WO-033.md` | **Guitar Tablature Roll (6-String Viterbi Solver) & Modular Digital Pedalboard** | `src/GuitarTabSolver.h`, `src/GuitarPedalPlugins.h` (5 native stompboxes), `GuitarTabRollComponent`, `PedalboardComponent` |
| **Phase 17** | `dev/v2.0-fx-remixer` | `WO-034.md` | **Studio FX Chain Reverse-Engineer & Riff-to-Song Remixer** | `src/FxFingerprintAnalyzer.h` (RT60, delay taps, THD, EQ tilt, crest factor, stereo width), `mcp/riff_remixer.py` |
| **Phase 18** | `dev/v2.1-mixcd-vo-academy` | `WO-035.md` | **Seamless Mix-CD / DJ Blend Deck & Voice Acting Career Academy** | `src/MixCdBlender.h` (Camelot wheel + EQ-swap/equal-power crossfade bounce), `mcp/vo_academy_worker.py`, `MixCdBlenderComponent` |

## Shared Execution Rules
- Execute sequentially after `v1.7.0` lands on `main`, merging each phase `--no-ff` to `main` and tagging `v1.8.0` → `v2.1.0` before branching the next phase.
- Every Work Order requires `0` compiler errors / `0` warning C, `tcs_core_isolation` green, full Python `py_compile` + `unittest` OK, `5/5` Release `--smoke-test` PASS, isolated `RelWithDebInfo` ASAN `--smoke-test` exit `0`, validated `dist\ToxicCreationzStudio-win64.zip`, and zero PRs.
