# Performance Profiling Complete 10-Pack Masterbook (Dec 2026)

Reference set handed over by Glenn, 4 Dec 2026. Keep in repo so any agent working the DAW can read the same source.

- `performance_profiling_complete_masterbook_7_mxry.pdf` — Performance Profiling Complete 10-Pack Masterbook, all 10 packs, 21 pp (Profiling Mindset/Metrics/Flamegraphs; Android Perfetto/Trace/Frame Jank; Android Startup & Baseline Profiles; Memory/GC/Native Heaps/Leaks; Real-Time C++ & Audio DSP/JUCE; Python/FastAPI/Async I/O; SQLite/Room/sqlite-vec; GPU/Compose/Shaders/Thermals; Benchmarks/Load Tests/CI Gates; Visual Gallery/Decoder/Index)

Fit here, first and essentially alone: Pack 5 Real-Time C++ & Audio DSP (2.67 ms audio budget, lock-free SPSC, Tracy/perf, SIMD cache locality, ScopedNoDenormals — Tracy is new tooling here; A-M1 is ASAN-catchable, A-M2 is not). Also Pack 4 (ASAN/LSAN) and Pack 9 (Google Benchmark DSP kernels). Caveats: Valgrind is Linux-only (no use on the Windows builds); perf is Linux-host, simpleperf on Android; the book's figures are unsourced ranges — guidance, not measurements for this DAW.

Working notes (tuned to this repo): `~/workspace/research_notes/performance-profiling-master-handbook-notes.md` on Phoenix's side.
