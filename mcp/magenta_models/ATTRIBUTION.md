# Attribution — Magenta classic models

Source: https://github.com/magenta/magenta (archived), commit
`c15687ebd1c1cc12658cd468c737d3c24c02b918` (short `c15687eb`).

License: Apache License 2.0 — full text in `LICENSE` in this directory.

Files copied verbatim (45) from `magenta/models/{melody_rnn,music_vae,drums_rnn,performance_rnn}/` at that commit. No modifications. Per-file Apache headers retained.

Status: WIRED as MCP tools via `mcp/magenta_worker.py` (generation-only,
offline, lazy import) — `list_magenta_models`,
`generate_magenta_melody`, `generate_magenta_drums`,
`generate_magenta_performance`, `generate_magenta_music_vae`. Support
modules vendored alongside in `mcp/magenta/` (see its ATTRIBUTION.md).
Runtime deps re-pinned for Python 3.12 in
`mcp/requirements-magenta.txt` (TF 2.22.0 / note-seq 0.0.5 / numpy
2.5.5); the upstream pins (TF 2.9.1 / numpy 1.21.6 / note-seq 0.0.3)
do not resolve on Python 3.12. Checkpoints / .mag bundles are
caller-supplied local files; nothing is downloaded.

Not copied: `magenta-realtime` C++ engine (macOS-only), `ddsp`
(research direction), any model weights (CC-BY-4.0, never bundled),
any GPL/AGPL code.
