# Attribution — Magenta classic models

Source: https://github.com/magenta/magenta (archived), commit
`c15687ebd1c1cc12658cd468c737d3c24c02b918` (short `c15687eb`).

License: Apache License 2.0 — full text in `LICENSE` in this directory.

Files copied verbatim (45) from `magenta/models/{melody_rnn,music_vae,drums_rnn,performance_rnn}/` at that commit. No modifications. Per-file Apache headers retained.

Status: copy only. NOT wired as MCP tools — wiring deferred. The models
need TensorFlow 2.9.1 / numpy 1.21.6 / note-seq 0.0.3 (pins do not resolve
on Python 3.12) and support modules outside the copy scope
(`magenta.pipelines`, `magenta.models.shared`, `magenta.contrib`,
`magenta.common`, `note_seq`). See the PR body for the resume plan.

Not copied: `magenta-realtime` C++ engine (macOS-only), `ddsp`
(research direction), any model weights (CC-BY-4.0, never bundled),
any GPL/AGPL code.
