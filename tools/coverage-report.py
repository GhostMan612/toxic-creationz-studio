#!/usr/bin/env python3
"""coverage-report.py -- report-only Python line-coverage measurement (QA-K, code half).

    python3 tools/coverage-report.py [--root DIR]

Runs the unittest suite under stdlib `trace --count` (no third-party
`coverage.py` needed — it is not installed on this VM and no workflow
installs it) and prints a per-file line-coverage table with the floors from
mcp/COVERAGE.md. REPORT-ONLY: exit code is always 0, so this script never
gates a build. A floor regression is reported in the table, not as a failure.

Method note: `trace --count` writes one `.cover` file per module into a
temporary coverdir; a line prefixed `>>>>>>` never executed. Branch coverage
is NOT measured here (the branch number is unknown; `--branch` belongs to the
workflow half, which is WORKFLOW-BLOCKED). C++ coverage is not measured
anywhere. The suite is run in place (with `-B`, no bytecode writes); the
tests are read-only against the repo, so `git status` stays clean.
"""

import argparse
import dis
import os
import subprocess
import sys
import tempfile

# Per-file floors at the measured baseline (mcp/COVERAGE.md). Raise per PR;
# never lower. There is deliberately no single overall floor: an 80% overall
# floor would pass while ai_audio_worker sits at 64.6% — a floor must be
# per-file or it is vacuous.
FLOORS = {
    "daw_mcp_server.py": 95.3,
    "riff_remixer.py": 92.8,
    "vo_academy_worker.py": 98.8,
    "audio_identify_worker.py": 88.2,
    "llm_router.py": 79.7,
    "voice_clone_worker.py": 77.5,
    "ai_audio_worker.py": 64.6,
}

PRODUCTION_FILES = tuple(FLOORS)


def executable_lines(path):
    """Executable source lines, from the code objects' line tables.

    A .cover file marks a never-executed line `>>>>>>` only with --missing;
    without it, missed lines are indistinguishable from blanks. The line
    table is the ground truth either way (and is what trace itself uses).
    """
    src = open(path, encoding="utf-8").read()
    code = compile(src, path, "exec")
    lines = set()
    stack = [code]
    while stack:
        c = stack.pop()
        for _, lineno in dis.findlinestarts(c):
            if lineno > 0:
                lines.add(lineno)
        stack.extend(k for k in c.co_consts if hasattr(k, "co_code"))
    return lines


def parse_cover(path, source_path):
    """(executable lines, missed lines) from one .cover file."""
    exe = executable_lines(source_path)
    covered = set()
    with open(path, encoding="utf-8", errors="replace") as fh:
        for n, line in enumerate(fh, 1):
            if line.split(":", 1)[0].strip().isdigit():
                covered.add(n)
    return len(exe), len(exe - covered)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Report-only Python line-coverage table (stdlib trace).")
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    args = ap.parse_args(argv)
    # TemporaryDirectory under ~/workspace, not /tmp: /tmp has been wiped
    # mid-task on this VM before, and a 5-minute trace run must not lose its
    # coverdir halfway through. Auto-deleted on exit either way.
    with tempfile.TemporaryDirectory(prefix="tcs-coverage-",
                                     dir=os.path.expanduser("~/workspace")) as coverdir:
        cmd = [sys.executable, "-B", "-m", "trace", "--count", "--missing",
               "--coverdir=" + coverdir, "--module", "unittest",
               "discover", "-s", "mcp", "-p", "test_*.py"]
        proc = subprocess.run(cmd, cwd=args.root, capture_output=True,
                              text=True, encoding="utf-8", errors="replace")
        # unittest's runner writes to stderr, not stdout.
        tail = (proc.stderr.strip().splitlines() or ["(no suite output)"])[-3:]
        print("suite: " + " | ".join(tail))
        print()
        print("%-28s %6s %6s %7s %7s  %s" % ("file", "lines", "covered", "pct", "floor", "vs floor"))
        total_lines = total_covered = 0
        regressions = []
        for name in PRODUCTION_FILES:
            cover = os.path.join(coverdir, name[:-3] + ".cover")
            if not os.path.exists(cover):
                print("%-28s %6s %6s %7s %7.1f  %s" % (name, "?", "?", "?", FLOORS[name], "NO DATA"))
                continue
            lines, missed = parse_cover(cover, os.path.join(args.root, "mcp", name))
            covered = lines - missed
            pct = 100.0 * covered / lines if lines else 0.0
            # Floors are 1-decimal values (the committed table); compare rounded,
            # or 92.75% would read as "below" a 92.8% floor it actually meets.
            pct = round(pct, 1)
            floor = FLOORS[name]
            verdict = "ok" if pct >= floor else "BELOW FLOOR"
            if pct < floor:
                regressions.append(name)
            print("%-28s %6d %6d %6.1f%% %6.1f%%  %s" % (name, lines, covered, pct, floor, verdict))
            total_lines += lines
            total_covered += covered
        overall = 100.0 * total_covered / total_lines if total_lines else 0.0
        print("%-28s %6d %6d %6.1f%%" % ("TOTAL (production)", total_lines, total_covered, overall))
        print()
        if regressions:
            print("report-only: below floor: %s (no gate — raise the floor or the coverage, then re-measure)"
                  % ", ".join(regressions))
        else:
            print("report-only: all per-file floors met (floors are a baseline, not a gate)")
        print("note: line coverage only; branch coverage unknown; send_daw_rpc body never")
        print("      executes (every test mocks it) — see mcp/COVERAGE.md for the caveats.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
