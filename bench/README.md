# tcs_dsp_bench — P-08 DSP benchmark harness

Dependency-free chrono harness (no Google Benchmark — see the deviation
note at the top of `dsp_bench.cpp`). One binary, no network, no GUI.

## Build

```sh
cmake -B build -DTCS_BUILD_TESTS=ON -DTCS_BUILD_CORE_ISOLATION_CHECK=ON
cmake --build build --target tcs_dsp_bench --config Release
```

Always build **Release** (`-O3` / `/O2` + `-DNDEBUG`): a Debug build
measures the compiler, not the DSP. Never benchmark with ASAN enabled
(TCS ASAN is MSVC-only; the benchmark must run on a separate non-ASAN
Release build).

## Run

```sh
./tcs_dsp_bench                          # all kernels, 200 timed calls each
./tcs_dsp_bench --filter FullChain       # only the full-chain kernel
./tcs_dsp_bench --filter AutoPitch       # the three AutoPitch kernels
./tcs_dsp_bench --iterations 50          # fewer timed calls per kernel
./tcs_dsp_bench --list                   # kernel names only
```

## Kernels

All at 128 samples @ 48 kHz on a fixed sine + noise mix (fixed seed),
after 50 warm-up blocks. Voice kernels re-send their note-ons every
block (RPG pads 36–43, sampler notes 60–67, 808 notes 36/38/42/46/45/48)
so the measurement is the sounding steady state, not an idle path.

| Kernel | What it isolates |
| --- | --- |
| `AutoPitch_Block_Pitched` | AutoPitch on pitched input (hop amortised: one hop per 2 blocks) |
| `AutoPitch_YINHop` | One hop per call (256-sample blocks) — the P-01 kernel |
| `AutoPitch_Block_Silence` | Energy-gate path |
| `RpgSoundboard_Block_8Voices`, `VintageSampler_Block_8Voices`, `Tr808_Block_6Voices` | Voice plugins sounding |
| `Pedal*_Block` (5), `Cv*_Block` (5), `SidechainCompressor_Block`, `VocalChannel_Block`, `AnalogTape_Block` | The other 12 rack plugins |
| `FullChain_128` | All 17 in series — the closest proxy for the 2.67 ms budget |
| `UiSound_RenderCallback_8Voices` | UI monitor callback, 8 voices |
| `LoudnessMeter_Frame` | 128-frame batch (divide the printed number by 128 for ns/frame) |

## Reading the numbers

Each kernel prints median / p95 / max ns per block. `FullChain_128`
also prints its p95 as a percentage of the 2.67 ms budget — as an
**informational line, NOT a gate**. Wall-clock on shared CI runners
varies ±10–15%, so PRs are never failed on these numbers. The
deterministic gate is the A-M2 allocation test in
`tests/TcsDspTests.cpp` (0 allocations per block).

Use this harness for before/after comparisons in DSP PRs (P-01/P-03/
P-04/P-05): run the same kernel on the same machine before and after,
and report both numbers in the PR body. Three runs of
`--filter FullChain` on one machine give the spread to quote.
