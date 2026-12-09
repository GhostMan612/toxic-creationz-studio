# Attribution — Magenta support modules

Source: https://github.com/magenta/magenta (archived), commit
`c15687ebd1c1cc12658cd468c737d3c24c02b918` (short `c15687eb`).

License: Apache License 2.0 — full text in `mcp/magenta_models/LICENSE`.

Files copied verbatim (35) from `magenta/` at that commit. No modifications.
Per-file Apache headers retained.

- `magenta/version.py`, `magenta/models/__init__.py`
- `magenta/__init__.py` is intentionally NOT vendored: upstream's
  `__init__` eagerly imports the whole pipelines/common surface (and
  through it TensorFlow and note-seq), and `unittest discover -s mcp`
  imports every package directory under `mcp/` — with that file present
  the suite fails at collection time on a machine without TF. Without
  it, `mcp/magenta/` is a namespace package (PEP 420) and plain `import
  magenta` is cheap; every submodule import still works.
- `magenta/pipelines/` — `__init__.py`, `chord_pipelines.py`,
  `dag_pipeline.py`, `drum_pipelines.py`, `event_sequence_pipeline.py`,
  `lead_sheet_pipelines.py`, `melody_pipelines.py`,
  `note_sequence_pipelines.py`, `performance_pipeline.py`,
  `pianoroll_pipeline.py`, `pipeline.py`, `pipelines_common.py`,
  `statistics.py`
- `magenta/models/shared/` — `__init__.py`, `events_rnn_graph.py`,
  `events_rnn_model.py`, `events_rnn_train.py`, `model.py`,
  `sequence_generator.py`, `sequence_generator_bundle.py`
- `magenta/contrib/` — `__init__.py`, `cudnn_rnn.py`, `rnn.py`,
  `seq2seq.py`, `training.py`
- `magenta/common/` — `__init__.py`, `beam_search.py`, `concurrency.py`,
  `nade.py`, `sequence_example_lib.py`, `state_util.py`, `testing_lib.py`,
  `tf_utils.py`

Purpose: the support modules the four copied model families in
`mcp/magenta_models/` import (`magenta.pipelines`,
`magenta.models.shared`, `magenta.contrib`, `magenta.common`). Test files
(`*_test.py`) were NOT copied. `note_seq` is a separate package
(magenta/note-seq) and is NOT vendored here; it comes from pip, pinned
in `mcp/requirements-magenta.txt`.

Status: wired as MCP tools via `mcp/magenta_worker.py` (generation-only,
offline, lazy import). See the wiring PR body for the import-path
mechanism (`magenta.models.__path__` extension) and the re-pinned
dependency versions.
