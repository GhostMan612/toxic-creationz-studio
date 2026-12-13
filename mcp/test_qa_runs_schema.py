"""T5-01 / D15 schema gate: the QA run-record contract.

D15 (Glenn, 6 Dec 2026 — DECIDED, overrides the Wave 5 JSONL shape): one
JSON file per smoke run at docs/qa/runs/<date>_<sha>.json, status
pass | fail | flaky | quarantined. The writer is
scripts/test-windows-smoke.ps1 (PR #69) and the human-readable contract is
docs/qa/README.md (PR #69). This test is the gate future runs must satisfy:
it pins the record shape against a canonical example AND validates every
record file actually present under docs/qa/runs/ (filename rule, required
fields, types, status enum, 40-char git_sha). It does not depend on PR #69
being merged — the canonical example is embedded here, so the contract is
pinned even while docs/qa/ does not exist yet.
"""

from __future__ import annotations

import json
import re
import unittest
from datetime import datetime, timezone
from pathlib import Path

_MCP_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _MCP_DIR.parent
_RUNS_DIR = _REPO_ROOT / "docs" / "qa" / "runs"

_FILENAME_RE = re.compile(r"^(\d{4}-\d{2}-\d{2})_([0-9a-f]{40})\.json$")
_GIT_SHA_RE = re.compile(r"^[0-9a-f]{40}$")
_STATUSES = {"pass", "fail", "flaky", "quarantined"}
# docs/qa/README.md: desktop CI writes windows-smoke; a device run uses the
# suite it ran (the first is the WO-042 Android APK launch smoke).
_SUITE_NAMES = {"windows-smoke", "android-apk-device-smoke"}

# The exact shape scripts/test-windows-smoke.ps1 writes (PR #69, v1.2 QA-M15
# fields verbatim + schema_version). cold_start_ms / peak_rss_mb are null
# until A-01/A-07 measure them.
CANONICAL_RECORD = {
    "schema_version": 1,
    "timestamp_utc": "2026-12-08T14:32:10.1234567Z",
    "suite_name": "windows-smoke",
    "git_sha": "c96068d13ba98d12dded0b336bdbb96976821e58",
    "status": "pass",
    "runs": 5,
    "runs_passed": 5,
    "runner": "windows-2022",
    "cold_start_ms": None,
    "peak_rss_mb": None,
    "log_artifact": "windows-smoke-logs",
}


def validate_record(record: dict, *, source: str) -> None:
    """Assert one record satisfies the D15 contract. Raises AssertionError."""
    assert isinstance(record, dict), f"{source}: record is not a JSON object"
    assert record.get("schema_version") == 1, f"{source}: schema_version must be 1"
    timestamp = record.get("timestamp_utc")
    assert isinstance(timestamp, str), f"{source}: timestamp_utc must be a string"
    # ISO-8601 UTC ("o" format in PowerShell: ...T14:32:10.1234567Z).
    # The writer emits 7 fractional digits (.NET ticks), but
    # datetime.fromisoformat accepts at most 6 before Python 3.11
    # (ubuntu-22.04 ships 3.10) — truncate to microseconds first, and
    # report a bad timestamp as a contract failure, not a ValueError.
    normalized = re.sub(r"(\.\d{6})\d+", r"\1", timestamp.replace("Z", "+00:00"))
    try:
        datetime.fromisoformat(normalized)
    except ValueError:
        raise AssertionError(f"{source}: timestamp_utc is not valid ISO-8601 UTC") from None
    assert record.get("suite_name") in _SUITE_NAMES, (
        f"{source}: suite_name must be one of {sorted(_SUITE_NAMES)}"
    )
    git_sha = record.get("git_sha")
    assert isinstance(git_sha, str) and _GIT_SHA_RE.match(git_sha), (
        f"{source}: git_sha must be a 40-char lowercase hex SHA"
    )
    assert record.get("status") in _STATUSES, f"{source}: status must be one of {sorted(_STATUSES)}"
    runs = record.get("runs")
    runs_passed = record.get("runs_passed")
    assert isinstance(runs, int) and runs > 0, f"{source}: runs must be a positive int"
    assert isinstance(runs_passed, int) and 0 <= runs_passed <= runs, (
        f"{source}: runs_passed must be within [0, runs]"
    )
    if record["status"] == "pass":
        assert runs_passed == runs, f"{source}: a pass record must have runs_passed == runs"
    assert isinstance(record.get("runner"), str) and record["runner"], (
        f"{source}: runner must be a non-empty string"
    )
    for nullable in ("cold_start_ms", "peak_rss_mb"):
        value = record.get(nullable)
        assert value is None or isinstance(value, (int, float)), (
            f"{source}: {nullable} must be null or a number"
        )
    assert isinstance(record.get("log_artifact"), str) and record["log_artifact"], (
        f"{source}: log_artifact must be a non-empty string"
    )


class TestQaRunsSchema(unittest.TestCase):
    def test_canonical_record_satisfies_the_contract(self):
        validate_record(dict(CANONICAL_RECORD), source="canonical example")

    def test_status_enum_rejects_unknown_values(self):
        bad = dict(CANONICAL_RECORD, status="error")
        with self.assertRaises(AssertionError):
            validate_record(bad, source="bad status")

    def test_git_sha_must_be_40_hex_chars(self):
        for bad_sha in ("c96068d", "C96068D13BA98D12DDED0B336BDBB96976821E58", "zz" * 20):
            bad = dict(CANONICAL_RECORD, git_sha=bad_sha)
            with self.assertRaises(AssertionError, msg=f"sha={bad_sha}"):
                validate_record(bad, source="bad git_sha")

    def test_filename_rule(self):
        self.assertIsNotNone(_FILENAME_RE.match("2026-12-08_c96068d13ba98d12dded0b336bdbb96976821e58.json"))
        for bad_name in (
            "2026-12-08_c96068d.json",  # short sha
            "2026-12-08.json",  # no sha
            "2026-12-08_C96068D13BA98D12DDED0B336BDBB96976821E58.json",  # uppercase sha
            "08-12-2026_c96068d13ba98d12dded0b336bdbb96976821e58.json",  # wrong date order
            "2026-12-08_c96068d13ba98d12dded0b336bdbb96976821e58.jsonl",  # JSONL is the superseded shape
        ):
            self.assertIsNone(_FILENAME_RE.match(bad_name), msg=bad_name)

    def test_every_record_on_disk_satisfies_the_contract(self):
        # Zero files on disk (before PR #69 lands) is a pass with nothing to
        # check; every file present must satisfy the contract, and its
        # filename must agree with its git_sha.
        if not _RUNS_DIR.is_dir():
            self.skipTest("docs/qa/runs/ does not exist yet (PR #69 unmerged)")
        records = sorted(_RUNS_DIR.glob("*.json"))
        for path in records:
            match = _FILENAME_RE.match(path.name)
            self.assertIsNotNone(match, msg=f"bad record filename: {path.name}")
            record = json.loads(path.read_text(encoding="utf-8"))
            validate_record(record, source=str(path))
            self.assertEqual(record["git_sha"], match.group(2),
                             msg=f"{path.name}: filename sha disagrees with git_sha")

    def test_no_jsonl_records(self):
        # The Wave 5 JSONL shape is superseded by D15; no .jsonl may linger.
        if not _RUNS_DIR.is_dir():
            self.skipTest("docs/qa/runs/ does not exist yet (PR #69 unmerged)")
        self.assertEqual(list(_RUNS_DIR.glob("*.jsonl")), [])


if __name__ == "__main__":
    unittest.main()
