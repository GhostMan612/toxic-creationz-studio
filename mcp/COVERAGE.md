# Python Coverage Baseline (QA-K / C-05)

Measured 6 Dec 2026 on main `f60e30e` (114 tests, OK) with stdlib `trace
--count --missing` on a byte-identical scratch copy of the worktree
(evidence: the `cov/` output of that run, method in `tools/coverage-report.py`).
Re-measure with `python3 tools/coverage-report.py` — it is report-only and
never gates a build.

Line coverage, production code only (the test file is excluded). This is line
coverage, not branch coverage; the branch number is unknown.

| File | Executable lines | Covered | Line coverage | Floor |
| --- | --- | --- | --- | --- |
| `daw_mcp_server.py` | 1030 | 982 | 95.3% | 95.3% |
| `riff_remixer.py` | 69 | 64 | 92.8% | 92.8% |
| `vo_academy_worker.py` | 83 | 82 | 98.8% | 98.8% |
| `audio_identify_worker.py` | 161 | 142 | 88.2% | 88.2% |
| `llm_router.py` | 133 | 106 | 79.7% | 79.7% |
| `voice_clone_worker.py` | 160 | 124 | 77.5% | 77.5% |
| `ai_audio_worker.py` | 704 | 455 | 64.6% | 64.6% |
| **Production total** | **2340** | **1955** | **83.5%** | — |

## Floors (ratchet, not a day-one gate)

Per-file floors sit at the measured values above. Raise a floor per PR when
its coverage rises; never lower one. There is deliberately **no single
overall floor**: the book's `--cov-fail-under=80` would pass today (83.5%)
while `ai_audio_worker` sits at 64.6% — a floor must be per-file or it is
vacuous.

## Why the headline number misleads (Pack 9 §9.3)

The highest-risk code is the least covered. The real `send_daw_rpc` socket
code (the DAW bridge itself — `daw_mcp_server.py:68-100`) has **0%
execution**; every test mocks it. The 95.3% on its file is wrapper
forwarding, not transport. `ai_audio_worker.py` at 64.6% is the optional
backends: `_try_arioso_generate` (22 lines) + `_try_suno_generate` (15
lines) entirely unexecuted. `llm_router.py` at 79.7% misses
`load_config` / `save_config` / `_api_key` / `local_answer` branches;
`voice_clone_worker.py` at 77.5% misses `_read_duration` / `forget_voice`
branches. And all of it ran under the stub FastMCP/pydantic (neither package
is installed on this VM), so real-schema validation paths never execute.

## Workflow half (WORKFLOW-BLOCKED — not attempted)

Install `coverage`, run `coverage run --branch`, `coverage report
--show-missing`, `coverage xml`, upload the artifact `if: always()`. The
workflow change is DRAFT-FOR-GLENN (this VM's token cannot push workflow
files). Branch coverage (`--branch`) belongs to that second step, once this
line baseline is committed. C++ coverage was not measured anywhere.
