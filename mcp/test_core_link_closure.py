"""O-M1 link-closure tests: the core must link, not just compile.

Static libraries archive without resolving symbols, so a core TU calling a
function whose TU is not in tcs_core only fails at the Android shell's first
.so link — which does not exist yet. These tests pin the fix at the file
level: AutomationManager.cpp is in tcs_core, the whole-archive link-check
target exists, its anchor TU is in the -Werror list, and the port doc's
excluded list matches the link set. The actual link proof is CI building
tcs_core_link_check.
"""

from __future__ import annotations

import re
import unittest
from pathlib import Path

_MCP_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _MCP_DIR.parent


def _read(rel: str) -> str:
    return (_REPO_ROOT / rel).read_text(encoding="utf-8")


def _tcs_core_block(cmake_text: str) -> str:
    # The block ends at a line that is exactly ")"; a naive index(")") would
    # stop at the first ")" inside a comment instead.
    lines = cmake_text.splitlines()
    start = next(i for i, line in enumerate(lines) if "add_library(tcs_core STATIC" in line)
    end = next(i for i in range(start + 1, len(lines)) if lines[i].strip() == ")")
    return "\n".join(lines[start : end + 1])


def _werror_sources(cmake_text: str) -> list[str]:
    start = cmake_text.index("set(TCS_OWN_CXX_SOURCES")
    end = cmake_text.index(")", start)
    block = cmake_text[start:end]
    return re.findall(r"src/\S+\.cpp", block)


class TestCoreLinkClosure(unittest.TestCase):
    def test_automation_manager_in_tcs_core(self):
        cmake_text = _read("CMakeLists.txt")
        block = _tcs_core_block(cmake_text)
        self.assertIn("src/AutomationManager.cpp", block)

    def test_caller_and_callee_share_the_core(self):
        # The O-M1 call: AudioToMidiTranscriber.cpp calls
        # AutomationManager::getInsertIndexBeforeTerminalPlugins(). Both TUs
        # must be in tcs_core or the reference dangles at .so link time.
        cmake_text = _read("CMakeLists.txt")
        block = _tcs_core_block(cmake_text)
        self.assertIn("src/AudioToMidiTranscriber.cpp", block)
        self.assertIn("src/AutomationManager.cpp", block)
        caller = _read("src/AudioToMidiTranscriber.cpp")
        self.assertIn("getInsertIndexBeforeTerminalPlugins", caller)

    def test_link_check_target_whole_archives_tcs_core(self):
        cmake_text = _read("CMakeLists.txt")
        self.assertIn("add_library(tcs_core_link_check SHARED", cmake_text)
        self.assertIn("target_link_libraries(tcs_core_link_check PRIVATE tcs_core)", cmake_text)
        # All three platform spellings are in the file (one branch each).
        self.assertIn("/WHOLEARCHIVE:$<TARGET_FILE:tcs_core>", cmake_text)
        self.assertIn("-Wl,-force_load,$<TARGET_FILE:tcs_core>", cmake_text)
        self.assertIn('"-Wl,--whole-archive"', cmake_text)
        self.assertIn('"$<TARGET_FILE:tcs_core>"', cmake_text)
        self.assertIn('"-Wl,--no-whole-archive"', cmake_text)

    def test_anchor_in_werror_list(self):
        cmake_text = _read("CMakeLists.txt")
        self.assertIn("src/CoreLinkCheck.cpp", _werror_sources(cmake_text))

    def test_anchor_references_the_dangling_symbol(self):
        anchor = _read("src/CoreLinkCheck.cpp")
        self.assertIn("getInsertIndexBeforeTerminalPlugins", anchor)
        self.assertIn("getCoreTypeIds", anchor)

    def test_doc_excluded_list_matches_link_set(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn("`AutomationManager.*` and `AudioToMidiTranscriber.*` are NOT excluded", doc)
        self.assertIn("tcs_core_link_check", doc)


if __name__ == "__main__":
    unittest.main()
