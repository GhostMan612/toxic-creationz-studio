# QA run records (D15)

One JSON file per smoke run, written by `scripts/test-windows-smoke.ps1`
(D15 — Glenn, 6 Dec 2026, DECIDED; overrides the Wave 5 JSONL shape).

## Location and naming

```
docs/qa/runs/<date>_<sha>.json
```

- `<date>` is the UTC date of the run (`yyyy-MM-dd`).
- `<sha>` is the full 40-character commit SHA the run tested
  (`$env:GITHUB_SHA` in CI).
- One file per run: concurrent PR runs never write the same file, so no
  merge conflicts across branches. A re-run of the same SHA on the same
  day overwrites the earlier file for that day/SHA.

## Record shape (v1.2 QA-M15 fields verbatim)

```json
{
  "schema_version": 1,
  "timestamp_utc": "2026-12-08T14:32:10.1234567Z",
  "suite_name": "windows-smoke",
  "git_sha": "<40-char SHA>",
  "status": "pass",
  "runs": 5,
  "runs_passed": 5,
  "runner": "windows-2022",
  "cold_start_ms": null,
  "peak_rss_mb": null,
  "log_artifact": "windows-smoke-logs"
}
```

| Field | Meaning |
|---|---|
| `schema_version` | Record format version (1). The book has none; an evolving record needs one. |
| `timestamp_utc` | ISO-8601 UTC timestamp of the run. |
| `suite_name` | `windows-smoke`. |
| `git_sha` | Full 40-char SHA of the commit tested. |
| `status` | `pass` \| `fail` \| `flaky` \| `quarantined`. The script writes `pass` or `fail` only; `flaky`/`quarantined` are for manual reclassification (see below). |
| `runs` / `runs_passed` | The 5× batch counts. |
| `runner` | CI runner image (`windows-2022`, matching `windows-build.yml` `runs-on`). The desktop analogue of the book's `device_model`. |
| `cold_start_ms` / `peak_rss_mb` | `null` until A-01/A-07 measure them. |
| `log_artifact` | Name of the uploaded smoke-logs artifact (`windows-smoke-logs`, 90-day default retention). |

## When the record is written

- **CI only.** The script writes the file only when `$env:GITHUB_ACTIONS`
  is `true`. A local `.\scripts\test-windows-smoke.ps1 -Runs 1` run does
  **not** modify `docs/qa/runs/` (T5-01 acceptance (2)).
- **Both pass and fail.** A failing run writes a `"status": "fail"` record
  and still fails the job — the write runs in a `finally` block, so it
  cannot swallow the failure (T5-01 acceptance (3)).

## Persistence (commit-back)

The file is written into the runner's ephemeral checkout. It only becomes
a versioned record if the workflow commits it back to the PR branch — the
W2-7 commit-back step (`.github/workflows/windows-build.yml`, after the
smoke-logs upload). That step is **DRAFT-FOR-GLENN**: the token on this VM
lacks `workflow` scope, so the workflow edit cannot be placed from here.
Until Glenn approves the commit-back (option (a)) or picks another sink
((b) record outside the repo, (c) PR author appends locally), the record
dies with the runner and T2-01's acceptance (1) cannot pass literally —
`git show <head>:docs/qa/runs/<date>_<sha>.json` will not see it.

## Flaky / quarantined

The script never writes `flaky` or `quarantined` itself. If a run is a
known flake, reclassify by editing that run's file on its branch and
committing it, per the 24-hour quarantine rule (Pack 3 §3.2 / QA-M15
callout: fix or quarantine flakes within 24 h). Do not rewrite history
for a `pass`/`fail` record — append a new file only by re-running.

## Device runs

A device-side run writes the same shape at the same path, with `runner`
set to the device model and `suite_name` set to the suite run (the schema
test accepts `windows-smoke` and `android-apk-device-smoke`). The W2-7
commit-back covers CI runs only; a device run's author commits its record.
