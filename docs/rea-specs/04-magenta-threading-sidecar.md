# REA Spec 04 — Magenta threading contract + Python sidecar shape

**Status:** spec only — clean-room behavioral spec distilled from REA pass 3 §2.1.
No code copied, no build started. **TCS has no license** — any copy of the
Magenta code below stays gated until Glenn names a license for TCS.

**Sources:** REA pass 3 report
(`docs/state/rea/rea-report-pass3-2026-12-08.md` — placed in goal files at
`~/workspace/goals/toxic-creationz-studio/files/rea-report-pass3-2026-12-08.md`),
§2.1; upstream repos read live 8 Dec 2026.

## Purpose

Give TCS's BGM generator / AI brain a code-backed reference for two things
pass 2 had only as behavioral specs: (a) how a real-time music-ML engine
keeps inference off the audio thread, and (b) how music-generation models
reach a DAW through a Python sidecar instead of inside the C++ process.
The spec also records the platform split that decides which half applies
to TCS at all.

## Upstream evidence

All cites are paraphrase with file:line references. No upstream source
text is reproduced in this spec.

### Classic Magenta — frozen, sidecar-shaped

- `magenta/magenta`, HEAD `c15687eb` (2026-01-06), archived. README:3 —
  the repo is inactive/read-only and serves as a supplement to papers;
  new work lives in individual repositories. LICENSE blob `e3db6000`
  (Apache-2.0, "Copyright 2016 The Magenta Team").
- The models directory still lists the full catalog (`magenta/models/`):
  `melody_rnn`, `music_vae`, `drums_rnn`, `performance_rnn`,
  `improv_rnn`, `polyphony_rnn`, `coconet`, `gansynth`, `nsynth`,
  `onsets_frames_transcription`, `piano_genie`, `pianoroll_rnn_nade`,
  `score2perf`, `rl_tuner`. The four models named in the pass-3 brief
  all exist in-tree.
- Dependency weight is a frozen 2022-era set: `setup.py`
  REQUIRED_PACKAGES pins `absl-py == 1.2.0`, `dm-sonnet == 2.0.0`,
  `librosa == 0.7.2`, `numpy == 1.21.6`, `note-seq == 0.0.3`,
  `python-rtmidi == 1.1.2`, TensorFlow 2.9.1. A full TensorFlow Python
  stack — sidecar-shaped for TCS's MCP server, never the C++ DAW, and
  the pins themselves are four years old.

### Magenta RealTime — the live project, and the platform split

- `magenta/magenta-realtime`, HEAD `adac8156` (2026-12-08,
  "Magenta RealTime 3.0.0"), LICENSE blob `d6456956` (Apache-2.0).
  README:8-9: MRT2 "is steered by text, audio prompts, and MIDI",
  MRT3 "generates an accompaniment for an input track". README:18:
  "Use this project to run inference, build a DAW plugin, or embed the
  model into new applications of your imagination."
- Models (README:41-45): `mrt2_small` 230M parameters — MIDI model,
  real-time on any Apple Silicon Mac; `mrt2_base` 2.4B — higher quality,
  requires a Pro/Max chip for real-time; `mrt3_base` 2.3B — A2A model,
  requires Pro/Max. Offline (non-real-time) inference runs on any
  Apple Silicon Mac or NVIDIA GPU via the Python library (README:61).
- `magentart::core` (`core/README.md`): "Portable C++ inference
  library… Static library, zero Objective-C coupling, ~180 KB of code
  that pulls in MLX, TFLite, and SentencePiece at link time" (:3-5);
  "any macOS AU/AUv3/VST3/JUCE/CLI host can consume this target" (:8)
  — a JUCE host is explicitly in scope.
- Threading model (:87-89): `RealtimeRunner` wraps `MLXEngine`, adding
  stereo ring buffers + an inference thread + volume/mute smoothing +
  a MIDI-gate envelope + prompt blending. `read_audio_stereo` "is
  lock-free and safe from an audio callback" — the audio-thread-safe
  wrapper TCS's A-M2 discipline would want. `ring_buffer.h` is a
  lock-free single-producer/single-consumer sample buffer (:20).
- Gotcha (:56): macOS downclocks an idle GPU, permanently increasing
  per-frame inference cost — `RealtimeRunner` runs tiny dummy GPU ops
  while waiting, to hold the power state.
- Requirements (:75): "macOS 14.0 or later (MLX has Linux support, but
  we haven't tested it; **support not expected for Windows**)."
  **For TCS — Windows/VS2022-targeted — the C++ engine has no path.**
  The bundled hosts are an AUv3 plugin and a standalone macOS app
  (`examples/mrt2/auv3/`, `examples/mrt2/standalone/`).
- Weights are CC-BY-4.0, not Apache: README:139-142 — "The code is
  licensed under Apache 2.0 (LICENSE) and the model weights under
  Creative Commons Attribution 4.0 International." MODEL-MRT2.md:17-26
  (Terms of Use) adds usage terms, including not generating content
  that infringes or violates the rights of others. Code and weights
  carry different licenses with different obligations — a copy would
  need both attributions plus the usage terms.

### DDSP — neural-timbre research direction

- `magenta/ddsp`, HEAD `676aa9d8` (2026-10-19), LICENSE blob
  `85a98a45` (Apache-2.0). README:16: "DDSP is a library of
  differentiable versions of common DSP functions (such as
  synthesizers, waveshapers, and filters). This allows these
  interpretable elements to be used as part of a deep learning model,
  especially as the output layers for audio generation."
  `ddsp.synths.Harmonic()` takes neural-network outputs (amplitudes,
  harmonic distribution, f0) and renders audio; demos include timbre
  transfer (voice → violin) and autoencoder training. TensorFlow-based.
  For TCS this is a research direction for neural voice/timbre design,
  not a drop-in — it needs a trained model and a TF runtime, same
  sidecar shape as classic Magenta.

## Exact TCS mapping

Verified against live main `b2ecea0c` via the repo record (UVR5 Phase A
merged as #62 touched the `mcp/` files; the `src/` AI files are
long-standing on main):

| Spec element | TCS location | Notes |
|---|---|---|
| Offline BGM / melody generation (classic models) | `mcp/ai_audio_worker.py` (`separate_stems`, `discover_uvr5_models` pattern), `mcp/daw_mcp_server.py` (MCP tools) | New MCP tool(s) in the sidecar; models run in Python, never in the C++ process. Follows the UVR5 sidecar precedent (WO-032 bridge). |
| Interactive steering shape (MRT2/MRT3) | `mcp/llm_router.py`, `src/GhostBrain.cpp` / `src/GhostBrain.h` | Steering inputs (text / audio prompt / MIDI) map onto the brain's existing Ollama bridge; no C++ engine is adopted — the engine is Mac-only. |
| Threading contract (clean-room spec) | `src/GhostBrain.cpp` / `src/GhostBrain.h`, any future inference path | Lock-free SPSC ring between the inference thread and the audio callback; audio-callback-safe read; inference thread separated from the audio thread. Adopt the contract, not the code. |
| In-DAW AI surface | `src/AiBrainSettingsComponent.h` | Settings surface for model selection / sidecar configuration; no new C++ stem or inference UI in this spec. |
| Transport | Ollama on `127.0.0.1:11450` | Port `11434` appears nowhere in TCS code. |

## Acceptance criteria

1. Any future BGM-generation MCP tool runs its model in the Python
   sidecar only. No TensorFlow/JAX dependency is added to any C++
   target, and no model inference runs on the audio thread.
2. Any future inference path into the DAW follows the threading
   contract: a lock-free single-producer/single-consumer ring between
   the inference thread and the audio callback; the audio callback
   performs a lock-free read only; inference results are blended in
   on the inference thread, never computed in the callback.
3. The platform split is respected in code and docs: no build target
   assumes `magentart::core` (or any MLX dependency) on Windows. A
   Windows build must not reference the engine.
4. Classic-model use (if ever built) is offline generation in the
   sidecar with the frozen 2022-era pins recorded as a risk: the pins
   are four years old and were not tested to resolve on a current
   Python in pass 3.
5. DDSP is documented as a research direction only — no build, no
   dependency, no model weights bundled.
6. No Magenta code, model weights, or preset is copied into the repo
   under this spec. The license gate (see below) is the only path to a
   copy.

## Verification commands

```sh
# Python suite still green after any sidecar change (baseline 173 OK
# on the #62 tree; re-verify the count on main first)
python -B -m unittest discover -s mcp -p "test_*.py"

# No TF/JAX/MLX dependency in any C++ target
grep -riE "tensorflow|jax|mlx|magentart" CMakeLists.txt src/ --include=*.txt --include=*.cpp --include=*.h || echo "no C++ ML dependency"

# No audio-thread inference: any new inference call site must be
# reachable only from a worker/sidecar path, never from a render callback
# (manual review gate; the A-M2 detection test in tcs_tests is the
# enforcement — see spec 07)

# Sidecar shape check (spot): model code lives under mcp/ only
git grep -l "melody_rnn\|music_vae\|drums_rnn\|performance_rnn" -- mcp/ || echo "no model code in sidecar yet"
```

Windows runtime runs (real model inference, GPU/CPU timing) are
laptop-gated — the VM has no live `audio-separator`/TF install and no
Windows runtime.

## Decisions still Glenn's

- **TCS's own license** — upstream of any copy. Magenta code is
  Apache-2.0 and the weights are CC-BY-4.0 with separate usage terms;
  both attributions plus the usage terms would be required, and no
  copy happens until Glenn names a TCS license.
- **Whether to build the sidecar shape at all** — this spec is
  research/planning, not authorization to modify code. The BGM
  generator build, the steering inputs, and any model choice are
  Glenn's call.
- **DDSP** — research direction only; any move from research to build
  is a separate decision.
- **WO-040+ pick** — untouched by this spec; the 808 voice-stack build
  (spec 01) is gated on it separately.
