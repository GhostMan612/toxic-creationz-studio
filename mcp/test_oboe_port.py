"""Android / Oboe port tests (B-OBOE): storage root, 16 KB flag, backend
name, file-path commit, dropped-plugin report, streamed-capture doc.

File-level tests in the same style as the core-isolation scan: they pin the
shapes the C++ code and the port doc must have. The behavioural proof is CI
(the smoke blocks in src/Main.cpp) and the Android shell when it exists.
"""

from __future__ import annotations

import unittest
from pathlib import Path

_MCP_DIR = Path(__file__).resolve().parent
_REPO_ROOT = _MCP_DIR.parent


def _read(rel: str) -> str:
    return (_REPO_ROOT / rel).read_text(encoding="utf-8")


class TestStorageRoot(unittest.TestCase):
    """O-M3: one injectable root, checked directory creation."""

    def test_storage_root_header_exists_with_setter_getter_ensure(self):
        header = _read("src/TcsStorageRoot.h")
        self.assertIn("setStudioRoot", header)
        self.assertIn("getStudioRoot", header)
        self.assertIn("ensureDirectory", header)
        self.assertIn("Toxic Creationz Studio", header)

    def test_library_and_preset_roots_come_from_the_injectable_root(self):
        self.assertIn("tcs::getStudioRoot()", _read("src/RiffLibrary.cpp"))
        self.assertIn("tcs::getStudioRoot()", _read("src/PluginPresetManager.cpp"))

    def test_no_direct_documents_lookup_outside_the_root(self):
        # userDocumentsDirectory resolves to shared public Documents on
        # Android (unwritable under scoped storage). Only the root itself
        # may resolve it, as the desktop default.
        self.assertNotIn("userDocumentsDirectory", _read("src/RiffLibrary.cpp"))
        self.assertNotIn("userDocumentsDirectory", _read("src/PluginPresetManager.cpp"))
        self.assertIn("userDocumentsDirectory", _read("src/TcsStorageRoot.h"))

    def test_starter_pack_failure_is_surfaced(self):
        self.assertIn("bool ensureStarterPack", _read("src/RiffLibrary.h"))
        self.assertIn("ensureDirectory (targetDirectory)", _read("src/RiffLibrary.cpp"))

    def test_take_directory_creation_is_checked(self):
        self.assertIn("if (! takesDirectory.createDirectory())", _read("src/RecordingManager.cpp"))

    def test_doc_states_gguf_store_is_a_separate_root(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn(".Sovereign_GGUFs", doc)
        self.assertIn("SEPARATE root", doc)


class TestSixteenKbFlag(unittest.TestCase):
    """O-m3: 16 KB page-size alignment + NDK r27 floor."""

    def test_max_page_size_link_option(self):
        cmake_text = _read("CMakeLists.txt")
        self.assertIn('"-Wl,-z,max-page-size=16384"', cmake_text)
        self.assertIn("target_link_options(tcs_core INTERFACE", cmake_text)

    def test_ndk_r27_floor(self):
        cmake_text = _read("CMakeLists.txt")
        self.assertIn('VERSION_LESS "27"', cmake_text)
        self.assertIn("NDK r27 or later", cmake_text)


class TestAudioBackendName(unittest.TestCase):
    """O-m6: the backend name is readable core-side."""

    def test_core_getter_declared_defined_and_used(self):
        self.assertIn("getAudioBackendName", _read("src/CoreIsolationCheck.h"))
        core_cpp = _read("src/CoreIsolationCheck.cpp")
        self.assertIn("getAudioBackendName", core_cpp)
        self.assertIn("TCS_AUDIO_BACKEND_NAME", core_cpp)
        self.assertIn("tcs::core::getAudioBackendName()", _read("src/Main.cpp"))

    def test_doc_names_the_core_getter(self):
        self.assertIn("getAudioBackendName", _read("docs/ANDROID_OBOE_PORT.md"))


class TestFilePathCommit(unittest.TestCase):
    """O-M5: file-path commit overload + RAM cap."""

    def test_file_overload_declared_and_defined(self):
        self.assertIn("commitRecordedAudioTakeFromFile", _read("src/RecordingManager.h"))
        self.assertIn("commitRecordedAudioTakeFromFile", _read("src/RecordingManager.cpp"))

    def test_file_overload_reads_only_the_header(self):
        cpp = _read("src/RecordingManager.cpp")
        start = cpp.index("commitRecordedAudioTakeFromFile (te::Edit& targetEdit,")
        body = cpp[start:start + 1500]
        self.assertIn("createReaderFor", body)
        self.assertNotIn("writeFromAudioSampleBuffer", body)

    def test_ram_cap_is_documented_on_the_buffer_overload(self):
        header = _read("src/RecordingManager.h")
        self.assertIn("4096", header)
        self.assertIn("commitRecordedAudioTakeFromFile", header)


class TestDroppedPluginReport(unittest.TestCase):
    """O-M8: loud report when a session load skips a plugin type."""

    def test_report_function_declared_and_defined(self):
        self.assertIn("findDroppedPluginTypes", _read("src/PluginPresetManager.h"))
        self.assertIn("findDroppedPluginTypes", _read("src/PluginPresetManager.cpp"))

    def test_session_load_calls_the_report(self):
        main_component = _read("src/MainComponent.cpp")
        self.assertIn("findDroppedPluginTypes", main_component)
        self.assertIn("[SESSION_LOAD] WARNING", main_component)

    def test_smoke_block_covers_both_outcomes(self):
        main_cpp = _read("src/Main.cpp")
        self.assertIn("VST3-FAKE-PLUGIN-THAT-CANNOT-LOAD", main_cpp)
        self.assertIn("findDroppedPluginTypes", main_cpp)

    def test_doc_records_the_report(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn("findDroppedPluginTypes", doc)
        self.assertIn("SESSION_LOAD", doc)


class TestStreamedCaptureAndDoc(unittest.TestCase):
    """O-M4: streamed-capture test + port-doc fixes (O-m2, O-m7, O-m10)."""

    def test_smoke_block_drives_the_file_path_commit(self):
        main_cpp = _read("src/Main.cpp")
        self.assertIn("commitRecordedAudioTakeFromFile", main_cpp)
        self.assertIn("StreamedTake", main_cpp)

    def test_doc_configure_command_is_complete(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn("ANDROID_STL=c++_shared", doc)
        self.assertIn("armeabi-v7a", doc)
        self.assertIn("NDK r27 or later", doc)
        self.assertIn("tcs_core_link_check", doc)

    def test_doc_checklist_item_2_names_the_real_work(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn("commitRecordedAudioTakeFromFile", doc)
        self.assertIn("SPSC", doc)
        self.assertIn("startRecording", doc)

    def test_doc_marshal_note_is_shell_side(self):
        doc = _read("docs/ANDROID_OBOE_PORT.md")
        self.assertIn("non-blocking try-pop", doc)
        self.assertIn("aliveFlag", doc)


if __name__ == "__main__":
    unittest.main()
