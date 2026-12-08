"""O-M1 link-closure tests: the core must link, not just compile.

Static libraries archive without resolving symbols, so a core TU calling a
function whose TU is not in tcs_core only fails at the Android shell's first
.so link — which does not exist yet. These tests pin the fix at the file
level: AutomationManager.cpp is in tcs_core, the link-check target compiles
every core TU, its anchor TU is in the -Werror list, and the port doc's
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


def _target_block(cmake_text: str, marker: str) -> str:
    # An add_library(...) block: from the marker line to the line that is
    # exactly ")". A naive index(")") would stop at the first ")" inside a
    # comment or a generator expression instead.
    lines = cmake_text.splitlines()
    start = next(i for i, line in enumerate(lines) if marker in line)
    end = next(i for i in range(start + 1, len(lines)) if lines[i].strip() == ")")
    return "\n".join(lines[start : end + 1])


def _link_check_block(cmake_text: str) -> str:
    # From the link-check target to the end of its section (the next
    # section header is the Desktop GUI app block).
    start = cmake_text.index("add_library(tcs_core_link_check SHARED")
    end = cmake_text.index("# 5. Desktop GUI app.", start)
    return cmake_text[start:end]


def _link_check_libraries(cmake_text: str) -> list[str]:
    # Every library named in tcs_core_link_check's target_link_libraries
    # calls (there is one main call plus the Linux-only atomic call).
    block = _link_check_block(cmake_text)
    entries: list[str] = []
    for call in re.findall(
        r"target_link_libraries\(tcs_core_link_check PRIVATE(.*?)\)",
        block,
        re.DOTALL,
    ):
        entries.extend(call.split())
    return entries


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

    def test_link_check_target_compiles_all_core_tus(self):
        # The check target compiles the core TUs DIRECTLY (same list as
        # tcs_core, plus the anchor): every core TU is in the link, so any
        # undefined symbol fails it. A TU in tcs_core but not here would
        # escape the proof.
        cmake_text = _read("CMakeLists.txt")
        core_tus = set(re.findall(r"src/\S+\.cpp", _tcs_core_block(cmake_text)))
        check_tus = set(
            re.findall(
                r"src/\S+\.cpp",
                _target_block(cmake_text, "add_library(tcs_core_link_check SHARED"),
            )
        )
        self.assertEqual(check_tus, core_tus | {"src/CoreLinkCheck.cpp"})
        # The modules are linked normally for their symbols + system libs.
        block = _link_check_block(cmake_text)
        self.assertIn("tracktion_engine", block)
        self.assertIn("juce::juce_core", block)
        self.assertIn("juce::juce_recommended_config_flags", block)

    def test_link_check_target_does_not_link_tcs_core(self):
        # Regression guard for the PR #72 LNK2005: tcs_core's members are
        # the same TUs the check target compiles, so any of them pulled in
        # here would duplicate this target's own object.
        cmake_text = _read("CMakeLists.txt")
        self.assertNotIn("tcs_core", _link_check_libraries(cmake_text))

    def test_link_check_target_uses_no_archive_forcing(self):
        # Both archive-forcing shapes failed on Windows in PR #72:
        # forcing tcs_core duplicated every JUCE/Tracktion module symbol
        # (LNK2005 x17894), and a TCS-objects-only archive could not
        # reproduce the module link interface by hand (C1189 "No global
        # header file was included!"). The check target compiles the TUs
        # itself; no forcing flag may come back.
        cmake_text = _read("CMakeLists.txt")
        self.assertNotIn("WHOLEARCHIVE", cmake_text)
        self.assertNotIn("--whole-archive", cmake_text)
        self.assertNotIn("force_load", cmake_text)
        self.assertNotIn("TARGET_FILE:tcs_core", cmake_text)

    def test_anchor_in_werror_list(self):
        cmake_text = _read("CMakeLists.txt")
        self.assertIn("src/CoreLinkCheck.cpp", _werror_sources(cmake_text))

    def test_anchor_references_the_dangling_symbol(self):
        anchor = _read("src/CoreLinkCheck.cpp")
        self.assertIn("getInsertIndexBeforeTerminalPlugins", anchor)
        # getCoreTypeIds() must NOT be CALLED here: its TU
        # (CoreIsolationCheck.cpp) is deliberately outside tcs_core, so
        # the call failed the very link this target exists to prove
        # (Windows LNK2019, PR #72). It is proven by the
        # tcs_core_isolation and AIDAW links instead. (The file's header
        # comment names it to explain why — check the code, not the prose.)
        body = anchor[anchor.index("int linkCheckAnchor()") :]
        self.assertNotIn("getCoreTypeIds", body)

    def test_doc_excluded_list_matches_link_set(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn("`AutomationManager.*` and `AudioToMidiTranscriber.*` are NOT excluded", doc)
        self.assertIn("tcs_core_link_check", doc)


if __name__ == "__main__":
    unittest.main()
