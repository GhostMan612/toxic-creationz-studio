# Fuzzing Spec (B-08 / QA-N)

**Spec only — no harness is built by this document.** The implementation PR
(`TCS_ENABLE_FUZZER`, Clang-only, WAV-reader fuzzer + seeds) is
DECISION-GATED (spec-first vs direct — this spec is the spec-first half) and
its CI wiring is WORKFLOW-BLOCKED (this VM's token cannot push workflow
files). Do not bundle the fuzzer, the seed corpus, and CI wiring into one PR.

## Why fuzz here

Three concrete fuzz targets exist in the tree and zero harness does. The
fuzzing catch is the A-M1 class (use-after-free under hostile input), not
A-M2 (settled, not a fuzz target). Every target below takes user-supplied
files or bytes the app already opens today.

## Targets

### 1. Audio file readers — WAV / AIFF / FLAC / OGG (highest value)

JUCE `AudioFormatManager::createReaderFor` over untrusted files, plus direct
`juce::WavAudioFormat::createReaderFor`.

Verified call sites (main `f60e30e`):

- `src/DawIpcServer.cpp:1158,2033,3394` (any `audio.import_file` / stem import /
  transcription path that opens a user-supplied file)
- `src/ArrangementView.cpp:479,1468`
- `src/AudioToMidiTranscriber.cpp:236,305,478`
- `src/Main.cpp:972,1078,1186,1437,2002,2284,2630,3408` (direct
  `WavAudioFormat::createReaderFor`)

Harness shape: `LLVMFuzzerTestOneInput(const uint8_t*, size_t)` wrapping
`createReaderFor` over an in-memory stream + a full `read()` pass.

### 2. JSON-RPC framing — `DawIpcServer` byte loop

`juce::JSON::parse` on socket bytes + `handleClient` byte loop —
`src/DawIpcServer.cpp:340-375` (byte-at-a-time read, 4 MiB cap `:360-368`,
`maxJsonFrameBytes`, `src/DawIpcServer.h:100`), parse at `:410,461`.
Unauthenticated localhost TCP IPC — a malformed frame is one `nc` away.

Harness shape: feed the fuzz bytes to the `handleClient` frame loop as one
LF-terminated frame.

### 3. MIDI file reader — `juce::MidiFile`

`src/ArrangementView.cpp:1435` (MIDI import path). User-supplied `.mid` files.

Harness shape: `MidiFile::readFrom` over the fuzz bytes.

**Not present (verified by grep):** no KML parser, no EXIF/ID3 parser, no
hand-rolled binary codec in TCS — the Pack 4 "binary codecs, ID3/EXIF
parsers, network frames" row maps here to rows 1–3 above, not to a
Tagger/Vision-style parser.

## Corpus policy

- Seed the WAV-reader fuzzer with the repo's own WAVs: commit 3–5 small seed
  WAVs as the corpus (`tests/corpus/wav/*` in the implementation PR).
- A deliberately truncated WAV from the corpus must not crash the harness —
  that proves the harness exercises the parser, not just startup.
- Regression corpora are committed, never generated ad hoc: a crash found in
  the wild becomes a seed before the fix lands, so the fix is proven by the
  corpus, not by the absence of a crash.

## Nightly vs gate rule (Pack 4)

- Run **unseeded nightly**, not per-PR: fuzzing is unbounded by nature and
  must not block the merge queue.
- Run **seeded/pinned in PR gates only if a regression corpus exists** — the
  committed corpus runs as a fixed, fast regression check, not as an open
  fuzz run.
- A crash found by the nightly run is filed as a bug with the crashing input
  attached; the input joins the corpus when the fix lands.

## Blockers (verified)

1. **No C++ test target exists (D5)** — the fuzz harness needs the same CMake
   groundwork as S-5.
2. **ASan in this repo is MSVC-only**: `CMakeLists.txt:14`
   (`option(TCS_ENABLE_ASAN … OFF)`), `:56-57` (`/fsanitize=address` under
   MSVC) — libFuzzer needs Clang, so a new `TCS_ENABLE_FUZZER` CMake option
   (Clang-only, Linux leg of `cross-platform-build.yml`) is required, not a
   reuse of the ASan option.
3. **The Linux leg currently builds but never executes `AIDAW` (D5)**, so the
   fuzz job is the first executed-C++ job on that leg — prove the runner
   works before adding corpora.

## Implementation PR (sketch, not built here)

- `CMakeLists.txt`: `TCS_ENABLE_FUZZER` option, Clang-only.
- `tests/fuzz_wav_reader.cpp` (new): target 1 harness.
- `tests/corpus/wav/*` (new): 3–5 small committed WAVs.

Acceptance: `cmake -DTCS_ENABLE_FUZZER=ON` configures on the Linux leg with
Clang; the WAV-reader fuzzer runs 60 s with zero crashes on the seed corpus;
a deliberately truncated WAV from the corpus does not crash the harness.
CI wiring for the fuzz job is a separate **DRAFT-FOR-GLENN** workflow change
(token-blocked), not snuck into this PR.

Verification:

```bash
cmake -B build-fuzz -S . -DTCS_ENABLE_FUZZER=ON -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
  && cmake --build build-fuzz --config Release
./build-fuzz/fuzz_wav_reader tests/corpus/wav -max_total_time=60
```
