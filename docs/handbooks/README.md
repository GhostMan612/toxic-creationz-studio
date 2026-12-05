# Windows Desktop Packaging Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `windows_desktop_packaging_complete_masterbook_11_1x8h.pdf` — Windows Desktop Packaging Complete 10-Pack Masterbook, all 10 packs, 21 pp (Packaging Formats & Strategy; MSVC/DLLs/Portable ZIPs; Inno Setup; MSIX & Microsoft Store; Code Signing & SmartScreen; Flutter/Python/Godot Windows; Paths/DPI/UAC/Defender; Auto-Updates & GH Releases; Windows CI/CD & WinGet; Master Index & Visual Gallery)

Fit here — all 10 packs, first and essentially alone. TCS already has most of Pack 1 (package-windows.ps1 + windows-build.yml: PE check, staging, ZIP validation, 5 headless smoke runs, 14-day artifact retention). Missing vs the book: VERSION.txt, LICENSE.txt, assets/, dumpbin gate, clean-PATH smoke, SHA256SUMS, signing, Inno, release.yml, GitHub Release publishing. Pack 9's release.yml is the direct answer to the audit gap (no release.yml, manual release, no signing config, no automated smoke check) — workflow-file changes are token-blocked for this VM: draft-from-here, Glenn applies it.

Corrections, verified in code: Pack 9's workflow pins windows-latest + Visual Studio 17 2022 — today's windows-latest is the VS 2026 image with no VS 2022 instance; TCS pins windows-2022 (copy the job shape, not the runner pin). The book's workflow examples are tag-pinned (actions/checkout@v4), not SHA-pinned — re-pin to full 40-char SHA per Glenn's recorded decision. Pack 5's signtool snippet has no certificate selector (/a, /f, /sha1) — as written it errors; the Azure action is the working path. LIVE GAP (decoder row 1): no CMAKE_MSVC_RUNTIME_LIBRARY / /MT anywhere, and package-windows.ps1 bundles no VC++ DLLs and runs no redist step — the packaged ZIP fails on a clean PC without the VC++ Redist installed. No ASAN CI job exists (option exists in CMakeLists.txt:14, tcs_core_isolation at :121, but no workflow enables it). Version mismatch: CMake says 0.1.0, the tag says v2.3.0. MSIX is wrong for TCS by the book's own rule (VST3 hosting + Python/Ollama subprocesses + shared sockets/paths → Inno, not MSIX). No repo targets the Microsoft Store.

Decisions for Glenn: D1 signing route (Azure Trusted Signing ~$10/mo vs SignPath free for OSS vs staying unsigned); D2 /MT vs /MD + redist; D3 Inno AppId GUID generation + release.yml adoption (SHA-pinned, windows-2022); D4/D5 are hub-side (see Pathfinder).

Working notes (tuned to this repo): `~/workspace/research_notes/windows-desktop-packaging-master-handbook-notes.md` (922 lines) on Phoenix's side.

# Android Audio / Oboe / Whisper Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `android_audio_oboe_whisper_complete_masterbook_12_1mxg.pdf` — Android Audio / Oboe / Whisper Complete 10-Pack Masterbook, all 10 packs, 21 pp (Android Audio Stack & APIs; Oboe C++ Shell & Prefab; Disconnects/Buffers/XRuns; Lock-Free JNI Audio Bridges; Mic/AudioFocus/Foreground; Voice DSP/Resampling/VAD; On-Device whisper.cpp; Playback/Media3/Metronomes; Audio Testing/Latency/CI; Master Index & Visual Gallery)

Fit here: Packs 2 + 4 + Prompt 1 are the WORK ORDER for the Android/Oboe APK shell (WO-040+ candidate, awaiting Glenn's pick — this book is the first handbook coverage for it; the book does not authorize it). The Oboe core boundary already exists — docs/ANDROID_OBOE_PORT.md (WO-020), CMakeLists.txt:25 (TCS_ANDROID_OBOE_DEFINITIONS, JUCE_USE_ANDROID_OBOE=1), PlatformConfig.h resolves the backend to "Oboe" — but the doc states "no first-party Android application sources exist yet": JNI bridge, manifest/Gradle, Oboe callback wiring, touch UI are next-phase work. The doc's 6-item touch-UI/Oboe checklist is the build order. Also Pack 1 (audio stack), Pack 3 (shell recovery + burst tuning), Pack 9 (tcs_core_isolation already exists; audio DSP tests go in it). The book's examples name MemoirForge, not TCS — guidance transfers, package names don't.

Corrections: Oboe pin 1.9.3 is stale — current is 1.11.2 (Nov 23, 2026; 1.11 requires C++17 to build from source). Pack 4's SPSC snippet is partial (push only, no pop, no drain loop) — do not copy verbatim. n_threads = 4 is wrong for the Dimensity 6300 (2x A76 + 6x A55).

Decision for Glenn (D5): Oboe pin 1.11.2 recommended. The shell itself remains his pick.

Working notes (tuned to this repo): `~/workspace/research_notes/android-audio-oboe-whisper-master-handbook-notes.md` (1,377 lines) on Phoenix's side.
