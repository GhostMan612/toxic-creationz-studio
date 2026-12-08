# Third-Party Notices

Software this repo reuses at runtime — no code from these projects is
vendored into this repository, and no model weights are bundled. Each item
below is an optional runtime dependency the user installs themselves; the
bridge in `mcp/ai_audio_worker.py` only calls it when it is present.

## Ultimate Vocal Remover 5 (UVR5) — MIT

- Upstream: https://github.com/Anjok07/ultimatevocalremovergui (v5.6)
- License: MIT.
- What TCS uses: the user's own UVR5 model files (`.pth` / `.onnx` /
  `.ckpt` / Demucs `.yaml`), installed in the user's own UVR5 models
  directory. TCS never downloads, copies, or redistributes UVR5 models.
  The reuse bridge (WO-032, extended by UVR5 Phase A) only reads the
  model directory, runs separation through the `audio-separator` library
  below, and imports the resulting stems.
- Credit, as the UVR project asks of third-party developers using its
  models: **UVR5 — Ultimate Vocal Remover, by Anjok07 and contributors.**
  Thank you to the UVR developers for the models and the tooling that
  makes this reuse possible.

## audio-separator — MIT

- Upstream: https://github.com/karaokenerds/python-audio-separator
  (PyPI: `audio-separator`)
- License: MIT.
- What TCS uses: the `Separator` class, invoked only when the package is
  installed on the machine running the MCP bridge (`importlib.util.find_spec`
  check — never a hard import, never a bundled copy). The library is the
  only component that runs the UVR5 models; TCS adds model selection,
  per-model parameters, ensembles, a secondary cleanup pass, and batching
  around it.
- No FFmpeg binary, no Rubber Band, and no UVR5 GUI code are involved:
  TCS has zero FFmpeg in `src/` and already uses SoundTouch (LGPL-2.1)
  for time-stretching.

## A note on licensing

Toxic Creationz Studio itself currently carries no repo license (see the
open D7 licensing decision). Until one is named, nothing is copied or
vendored from any third-party project into this repo — the UVR5 /
audio-separator integration is reuse-through-the-user's-own-install only,
which is also why Phase A ships no model weights and no library code.
