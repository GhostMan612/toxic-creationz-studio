#!/usr/bin/env bash
# tools/bisect-python.sh — bisect wrapper: 0 pass / 1 fail / 125 skip (unbuildable)
set -u
python3 -B -m py_compile mcp/*.py || exit 125   # cannot even compile: skip
python3 -B -m unittest discover -s mcp -p "test_*.py" >/dev/null 2>&1
exit $?
