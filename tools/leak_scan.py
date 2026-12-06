#!/usr/bin/env python3
"""leak_scan.py -- counts-only gate against secrets and absolute paths entering git.

    python tools/leak_scan.py [--staged | --worktree] [--untracked | --no-untracked] [--root DIR] [--json]

Ported from the Sovereign Mantle scanner (META-1 A6) with TCS adaptations
(Git/CI-CD audit A-M1, plan P-A1):
  - family-name rules dropped (no private-name data in this repo);
  - third_party/ skipped (JUCE / Tracktion Engine submodules, not TCS-authored);
  - absolute-path rule scoped to user-profile paths, with `C:\\Toxic Creationz Studio`
    allowlisted (it is the app's own install/documents folder name, used by
    scripts/watch-remote.ps1 as a default and by docs as prose);
  - forbidden paths added: ai_brain_secrets.json, ai_brain_config.json,
    *.keystore, *.pem, *.key, *.p12, .env*.

What is scanned (added lines only -- a line you did not touch is not your leak):
  --staged     the index against HEAD. What the pre-commit hook uses: it is what is about to be committed.
  --worktree   the working tree against HEAD (staged and unstaged tracked changes).
  --untracked  files git does not track and does not ignore, whole.
  default      --staged plus untracked files. File paths are scanned too (a file named
               after a secret is a leak, and a forbidden path is a hit by name alone).
  Binary files and untracked files over 1 MB are skipped and counted.

What counts as a hit (9 content patterns + absolute path + forbidden path):
  sk- openai-ish / ghp_ / github_pat_ / AKIA aws / AIza google / xoxb slack
  api_key / client_secret / access_token assignment with a quoted value
  password / passwd / pwd assignment with a quoted value
  -----BEGIN ... PRIVATE KEY----- block header
  keystore-file reference (a filename ending in the keystore suffix)
  absolute user-profile path (a drive-letter path into a user profile, a Unix
  user-home path, or a Git Bash drive-mount path -- the app's own Toxic
  Creationz Studio folder excepted)
  forbidden path (see FORBIDDEN_PATHS below)

The real strings are NEVER printed. Output is counts plus file:line locations.
A deliberately synthetic example line can carry `leak-scan: allow` in a comment
to silence the pattern categories on that line; a forbidden path cannot be silenced.

Exit 0: clean. Exit 1: at least one hit (block the commit). Exit 2: the scan itself
could not run -- the pre-commit hook treats that as a block too, because a gate
that fails open is not a gate (bypass: git commit --no-verify).
"""

import argparse
import fnmatch
import os
import re
import subprocess
import sys
from collections import defaultdict

MAX_UNTRACKED_BYTES = 1_000_000
MAX_LOCATIONS = 6
ALLOW = re.compile(r"leak-scan:\s*allow", re.I)

# Third-party submodule contents are not TCS-authored and are never scanned.
SKIP_DIRS = ("third_party/",)

# Basename patterns that must never be committed, whatever directory they sit in.
FORBIDDEN_PATHS = (
    "ai_brain_secrets.json",
    "ai_brain_config.json",
    "*.keystore",
    "*.pem",
    "*.key",
    "*.p12",
    ".env*",
)

# The app's own install/documents folder. A drive-letter path that starts here
# (either separator style) is the product name, not a leaked user profile path.
ALLOWLISTED_PATH_PREFIXES = (
    "c:\\toxic creationz studio",
    "c:/toxic creationz studio",
)

PATTERNS = {
    "sk- openai-ish": re.compile(r"sk-[A-Za-z0-9]{16,}"),
    "ghp_/github_pat": re.compile(r"(ghp_|github_pat_)[A-Za-z0-9_]{10,}"),
    "AKIA aws": re.compile(r"AKIA[0-9A-Z]{16}"),
    "api_key assignment": re.compile(
        r"""(?i)(api[_-]?key|apikey|client[_-]?secret|access[_-]?token)\s*[:=]\s*['"][^'"]{8,}['"]"""),
    "BEGIN PRIVATE KEY": re.compile(r"-----BEGIN (RSA |EC |OPENSSH |PGP )?PRIVATE KEY-----"),
    "password assignment": re.compile(
        r"""(?i)(password|passwd|pwd)\s*[:=]\s*['"][^'"]{6,}['"]"""),
    "xoxb slack": re.compile(r"xox[baprs]-[A-Za-z0-9-]{10,}"),
    "AIza google": re.compile(r"AIza[0-9A-Za-z_-]{20,}"),
    "keystore ref": re.compile(r"""(?i)[\w/\\'"]\.keystore\b"""),  # leak-scan: allow (pattern definition, not a reference)
    "absolute path": re.compile(
        r"(?<![\w\\])[A-Za-z]:[\\/]{1,2}(?:Users|Program Files|ProgramData|AppData)[\\/]"  # drive-letter user profile
        r"|(?<![\w.])/(?:Users|home)/[\w.-]+/"                                             # macOS / Linux user home
        r"|(?<![\w.])/[a-z]/(?:Users|home)/[\w.-]+/"),                                     # Git Bash drive mount
}
CATEGORIES = ("forbidden path",) + tuple(PATTERNS)


def _is_allowlisted_path(text, start):
    """True when the absolute-path match at `start` is the app's own folder name."""
    # Collapse doubled backslashes first: a source-code string spells the path
    # as "C:\\Toxic Creationz Studio", which is the same path, not a leak.
    rest = text[start:].lower().replace("\\\\", "\\")
    return any(rest.startswith(prefix) for prefix in ALLOWLISTED_PATH_PREFIXES)


def _is_skipped(path):
    return path.startswith(SKIP_DIRS)


def git(root, *args):
    return subprocess.run(["git", "-C", root, "-c", "core.quotepath=off", *args],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")


def parse_added(diff_text):
    """(path, line number, text) for every added line of a `git diff -U0` listing."""
    added, path, lineno, in_header = [], None, 0, True
    for line in diff_text.splitlines():
        if line.startswith("diff --git "):
            in_header = True
            path = None
        elif in_header and line.startswith("+++ "):
            name = line[4:].split("\t")[0]
            path = None if name == "/dev/null" else (name[2:] if name.startswith("b/") else name)
        elif line.startswith("@@"):
            in_header = False
            m = re.search(r"\+(\d+)", line)
            lineno = int(m.group(1)) - 1 if m else 0
        elif not in_header and line.startswith("+") and path:
            lineno += 1
            added.append((path, lineno, line[1:]))
    return added


def collect(root, staged, worktree, untracked):
    """The added lines to scan, plus what was skipped."""
    added, stats = [], {"files": 0, "untracked_files": 0, "binary": 0, "oversize": 0}
    base = ["diff", "-U0", "--no-color", "--no-ext-diff", "-M", "--diff-filter=ACMR"]
    if staged or worktree:
        done = git(root, *base, *(["HEAD"] if worktree else ["--cached"]))
        if done.returncode not in (0, 1):
            raise RuntimeError("git diff failed")
        added += parse_added(done.stdout)
        listing = git(root, "diff", "--name-only", "--diff-filter=ACMR", "-M",
                      *(["HEAD"] if worktree else ["--cached"]))
        for p in listing.stdout.splitlines():
            if _is_skipped(p):
                continue
            stats["files"] += 1
            added.append((p, 0, p))  # the path itself is scanned for a forbidden name
    if untracked:
        listing = git(root, "ls-files", "--others", "--exclude-standard", "-z")
        for rel in [p for p in listing.stdout.split("\0") if p]:
            if _is_skipped(rel):
                continue
            full = os.path.join(root, rel)
            try:
                size = os.path.getsize(full)
                if size > MAX_UNTRACKED_BYTES:
                    stats["oversize"] += 1
                    continue
                with open(full, "rb") as fh:
                    raw = fh.read()
            except OSError:
                continue
            if b"\0" in raw[:8000]:
                stats["binary"] += 1
                continue
            stats["untracked_files"] += 1
            added.append((rel, 0, rel))
            for n, text in enumerate(raw.decode("utf-8", "replace").splitlines(), 1):
                added.append((rel, n, text))
    return added, stats


def is_forbidden_path(path):
    base = os.path.basename(path)
    return any(fnmatch.fnmatchcase(base, pat) for pat in FORBIDDEN_PATHS)


def scan(added):
    """{category: [(path, line), ...]} for the lines in `added`."""
    hits = defaultdict(set)
    for path, n, text in added:
        if _is_skipped(path):
            continue
        if is_forbidden_path(path):
            hits["forbidden path"].add((path, n))
        if n == 0:
            continue  # path-only line: only the forbidden-path check applies
        if ALLOW.search(text):
            continue
        for label, rx in PATTERNS.items():
            for m in rx.finditer(text):
                if label == "absolute path" and _is_allowlisted_path(text, m.start()):
                    continue
                hits[label].add((path, n))
                break
    return {label: sorted(places) for label, places in hits.items() if places}


def render(hits, stats, scope):
    lines = ["leak_scan: scope=%s" % scope]
    lines.append("  scanned: %d staged file(s), %d untracked file(s); skipped %d binary, %d over 1 MB"
                 % (stats["files"], stats["untracked_files"], stats["binary"], stats["oversize"]))
    lines.append("  third_party/ skipped (submodule contents, not TCS-authored)")
    total = 0
    for label in CATEGORIES:
        places = hits.get(label, [])
        total += len(places)
        where = ("   at " + ", ".join("%s:%d" % p if p[1] else p[0]
                                      for p in places[:MAX_LOCATIONS])) if places else ""
        more = " (+%d more)" % (len(places) - MAX_LOCATIONS) if len(places) > MAX_LOCATIONS else ""
        lines.append("  %-22s %3d%s%s" % (label, len(places), where, more))
    lines.append("result: %d hit location(s) -- %s" % (total, "BLOCK" if total else "clean"))
    if total:
        lines.append("  fix the lines; a deliberate synthetic example may carry `leak-scan: allow` "
                     "(never for a forbidden path)")
    return lines, total


def main(argv=None):
    ap = argparse.ArgumentParser(
        description="Counts-only scan for secrets and absolute paths in what is about to be committed.")
    ap.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--staged", action="store_true", help="only the staged diff (the pre-commit hook)")
    mode.add_argument("--worktree", action="store_true", help="the working tree against HEAD instead of the index")
    ap.add_argument("--untracked", dest="untracked", action="store_true", default=None,
                    help="also scan untracked files")
    ap.add_argument("--no-untracked", dest="untracked", action="store_false")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(encoding="utf-8", errors="replace")
    staged_only = args.staged
    untracked = (not staged_only) if args.untracked is None else args.untracked
    use_staged = not args.worktree
    try:
        added, stats = collect(args.root, use_staged, args.worktree, untracked)
        hits = scan(added)
    except (RuntimeError, OSError, subprocess.SubprocessError) as exc:
        print("leak_scan: could not run (%s)" % type(exc).__name__, file=sys.stderr)
        return 2
    scope = ("worktree" if args.worktree else "staged") + ("+untracked" if untracked else "")
    lines, total = render(hits, stats, scope)
    if args.json:
        import json
        print(json.dumps({"scope": scope, "stats": stats, "total": total,
                          "hits": {k: ["%s:%d" % p for p in v] for k, v in hits.items()}},
                         indent=2, sort_keys=True))
    else:
        print("\n".join(lines))
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
