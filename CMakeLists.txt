cmake_minimum_required(VERSION 3.22)
project(AIDAW VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#===============================================================================
# WO-020: Platform options. Desktop defaults stay ON so the Windows build path
# (AIDAW.exe, package-windows.ps1, windows-2022 CI) is byte-for-byte unchanged.
#===============================================================================
option(TCS_ENABLE_DESKTOP_VST3 "Enable desktop VST3 plugin hosting" ON)
option(TCS_BUILD_DESKTOP_APP "Build desktop GUI DAW executable" ON)
option(TCS_BUILD_CORE_ISOLATION_CHECK "Build headless/no-VST3 core boundary verification library" ON)
option(TCS_ENABLE_ASAN "Instrument MSVC builds with AddressSanitizer" OFF)
option(TCS_BUILD_TESTS "Build the headless Catch2 test suite (tcs_tests)" ON)
option(TCS_ENABLE_TSAN "Instrument Clang test builds with ThreadSanitizer" OFF)
option(TCS_ENABLE_UBSAN "Instrument Clang test builds with UndefinedBehaviorSanitizer" OFF)

if(ANDROID)
    set(TCS_ENABLE_DESKTOP_VST3 OFF CACHE BOOL "Android uses Oboe, not desktop VST3" FORCE)
    set(TCS_BUILD_DESKTOP_APP OFF CACHE BOOL "Android builds tcs_core only" FORCE)

    # O-m3: 16 KB page-size floor. Play rejects native libs that are not
    # 16 KB-aligned on Android 15+ 16 KB-only devices, and only NDK r27+
    # emits them. Fail configure when the NDK version is known and too old;
    # when neither version variable is set the check is skipped (the CI job
    # asserts the NDK version instead — see docs/ANDROID_OBOE_PORT.md).
    set(_tcs_ndk_version "${CMAKE_ANDROID_NDK_VERSION}")
    if(_tcs_ndk_version STREQUAL "" AND DEFINED ANDROID_NDK_REVISION)
        set(_tcs_ndk_version "${ANDROID_NDK_REVISION}")
    endif()
    if(NOT _tcs_ndk_version STREQUAL "" AND _tcs_ndk_version VERSION_LESS "27")
        message(FATAL_ERROR "TCS Android builds require NDK r27 or later (16 KB page-size support); found ${_tcs_ndk_version}")
    endif()
    unset(_tcs_ndk_version)
endif()

# Oboe is a property of the platform-neutral core, not of the desktop app.
# Because ANDROID forces TCS_BUILD_DESKTOP_APP OFF, an AIDAW-scoped define can
# never fire on Android; apply it to tcs_core so the Oboe backend is real.
if(ANDROID)
    set(TCS_ANDROID_OBOE_DEFINITIONS JUCE_USE_ANDROID_OBOE=1 JUCE_PLUGINHOST_VST3=0)
else()
    set(TCS_ANDROID_OBOE_DEFINITIONS "")
endif()

#-------------------------------------------------------------------------------
# Compiler flags: MSVC-only switches stay inside if(MSVC); GCC/Clang get the
# equivalent warnings + PIC in the non-MSVC branch. Warnings are errors in
# TCS code on every compiler (audit D3): /WX for MSVC, -Werror for GCC/Clang
# (see TCS_OWN_CXX_SOURCES below). No warning class is suppressed in TCS
# code (audit D2): an unused-parameter warning is a build failure, not
# something to silence.
#
# SCOPE (audit D3, round-2 repair): -Werror is deliberately NOT target-wide
# on GCC/Clang. JUCE/Tracktion module sources compile INTO the consuming
# target, so they inherit the target's flags — and Linux GCC trips -Werror
# on vendored code TCS does not own and must not patch:
#   -Werror=ignored-qualifiers (tracktion_WaveNode.cpp),
#   -Werror=maybe-uninitialized (tracktion_LaunchHandle.cpp),
#   -Werror=unknown-pragmas (SoundTouch `#pragma omp parallel`, OpenMP off).
# So -Wall -Wextra stay target-wide (vendored warnings stay visible) while
# -Werror applies per-file to TCS's own translation units only, via
# TCS_OWN_CXX_SOURCES. The old C-only -Wno-error=maybe-uninitialized
# carve-out for vendored opusfile.c is gone with the target-wide -Werror —
# it has nothing to carve out from anymore. MSVC keeps /WX target-wide:
# Windows passed with it, and the vendored code is /W4-clean there.
# MAINTENANCE: a new TCS .cpp file must be added to TCS_OWN_CXX_SOURCES,
# or it silently escapes the warnings-as-errors gate.
#-------------------------------------------------------------------------------
if(MSVC)
    set(TCS_PLATFORM_COMPILE_OPTIONS /MP /bigobj /W4 /utf-8 /WX)
    if(TCS_ENABLE_ASAN)
        list(APPEND TCS_PLATFORM_COMPILE_OPTIONS /fsanitize=address)
    endif()
else()
    set(TCS_PLATFORM_COMPILE_OPTIONS -Wall -Wextra)
    if(UNIX)
        list(APPEND TCS_PLATFORM_COMPILE_OPTIONS -fPIC)
    endif()
endif()

#-------------------------------------------------------------------------------
# Host sanitizers for the test target (recon-6 QA-P / O-m4). TSan and UBSan
# are Clang-only; the MSVC ASan job is Windows-only — do not claim
# otherwise. TSan/UBSan are mutually exclusive with ASan: the runtimes
# cannot be combined in one link. The flags apply to the tcs_tests target
# only (see section 6): the 17 rack plugins are header-only, so their
# applyToBuffer() bodies compile into the test TU and ARE instrumented;
# tcs_core itself is not re-instrumented. The CI-run leg (a
# linux-sanitizers job in cross-platform-build.yml) is NOT added here —
# workflow files are outside this change; the options exist so the job can
# enable them when it lands.
#-------------------------------------------------------------------------------
set(TCS_TEST_SANITIZER_COMPILE_OPTIONS "")
set(TCS_TEST_SANITIZER_LINK_OPTIONS "")
if(TCS_ENABLE_TSAN OR TCS_ENABLE_UBSAN)
    if(MSVC)
        message(FATAL_ERROR "TCS_ENABLE_TSAN/TCS_ENABLE_UBSAN are Clang-only; use TCS_ENABLE_ASAN on MSVC")
    endif()
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "TCS_ENABLE_TSAN/TCS_ENABLE_UBSAN require Clang (got ${CMAKE_CXX_COMPILER_ID})")
    endif()
    if(TCS_ENABLE_ASAN)
        message(FATAL_ERROR "TCS_ENABLE_TSAN/TCS_ENABLE_UBSAN are mutually exclusive with TCS_ENABLE_ASAN")
    endif()
    if(TCS_ENABLE_TSAN)
        list(APPEND TCS_TEST_SANITIZER_COMPILE_OPTIONS -fsanitize=thread)
        list(APPEND TCS_TEST_SANITIZER_LINK_OPTIONS -fsanitize=thread)
    endif()
    if(TCS_ENABLE_UBSAN)
        list(APPEND TCS_TEST_SANITIZER_COMPILE_OPTIONS -fsanitize=undefined -fno-sanitize-recover=all)
        list(APPEND TCS_TEST_SANITIZER_LINK_OPTIONS -fsanitize=undefined -fno-sanitize-recover=all)
    endif()
endif()

# TCS's own translation units — the complete union of the .cpp files listed
# in tcs_core, tcs_core_isolation and AIDAW below. -Werror applies to these
# files only (see the scope note above); keep this list in sync with the
# target source lists.
set(TCS_OWN_CXX_SOURCES
    src/ArrangementView.cpp
    src/AudioToMidiTranscriber.cpp
    src/AutomationManager.cpp
    src/BgmGeneratorComponent.cpp
    src/CoreIsolationCheck.cpp
    src/CoreLinkCheck.cpp
    src/DawIpcServer.cpp
    src/DetachablePanelWindow.cpp
    src/GameAssetExporter.cpp
    src/GameForgeComponent.cpp
    src/GhostBrain.cpp
    src/GhostKnowledge.cpp
    src/GhostTutorComponent.cpp
    src/HardwarePluginEditors.cpp
    src/Main.cpp
    src/MainComponent.cpp
    src/MidiKeyboardDock.cpp
    src/MixCdBlenderComponent.cpp
    src/MixdownExporter.cpp
    src/MixerComponent.cpp
    src/ModularRackComponent.cpp
    src/MusicTheoryEngine.cpp
    src/PianoRollComponent.cpp
    src/PluginLinksComponent.cpp
    src/PluginPresetManager.cpp
    src/RecordingManager.cpp
    src/RenderProgressWindow.cpp
    src/RiffLibrary.cpp
    src/RpgSoundboardComponent.cpp
    src/RpgSoundboardPlugin.cpp
    src/ScriptPrompterComponent.cpp
    src/SfxForgeEngine.cpp
    src/SplashScreenComponent.cpp
    src/StepSequencerComponent.cpp
    src/UiSoundService.cpp
    src/WaveformEditorComponent.cpp
)
if(NOT MSVC)
    set_source_files_properties(${TCS_OWN_CXX_SOURCES} PROPERTIES COMPILE_OPTIONS -Werror)
endif()

# 1. Add JUCE
add_subdirectory(third_party/JUCE)

# 2. Register Tracktion Engine modules
juce_add_modules(
    third_party/tracktion_engine/modules/tracktion_core
    third_party/tracktion_engine/modules/tracktion_graph
    third_party/tracktion_engine/modules/tracktion_engine
)

#-------------------------------------------------------------------------------
# 3. Platform-neutral core library. No TCS UI code, no StudioPluginWindow, no
#    VST3 host: this is the layer an Android/Oboe client links against.
#    Audit D1: the "no desktop UI" half is a SOURCE-LEVEL boundary, not a
#    link-level one. tcs_core links tracktion_engine PUBLIC, and Tracktion's
#    own module dependencies transitively pull juce_gui_extra ->
#    juce_gui_basics onto this target's link line, so a GUI #include in core
#    code would still compile and link. The boundary is enforced by the
#    include scan in mcp/test_mcp_server.py
#    (test_core_isolation_no_gui_includes_or_gui_links), which runs in CI on
#    every push/PR to `main`; keep it green.
#-------------------------------------------------------------------------------
add_library(tcs_core STATIC
    src/RiffLibrary.cpp
    src/RecordingManager.cpp
    src/MixdownExporter.cpp
    src/PluginPresetManager.cpp
    src/AudioToMidiTranscriber.cpp
    # O-M1: AutomationManager.cpp was missing from tcs_core even though
    # AudioToMidiTranscriber.cpp calls
    # AutomationManager::getInsertIndexBeforeTerminalPlugins(). Static libs
    # archive without resolving symbols, so the failure would only surface
    # at the Android shell's first .so link.
    src/AutomationManager.cpp
    src/SfxForgeEngine.cpp
    src/GameAssetExporter.cpp
    src/MusicTheoryEngine.cpp
    src/RpgSoundboardPlugin.cpp
    src/GuitarTabSolver.h
    src/GuitarPedalPlugins.h
    src/FxFingerprintAnalyzer.h
    src/MixCdBlender.h
    src/VocalPitchTunerPlugins.h
    src/LoudnessMeter.h
    src/TcsStorageRoot.h
)
target_include_directories(tcs_core PUBLIC src)
target_compile_options(tcs_core PRIVATE ${TCS_PLATFORM_COMPILE_OPTIONS})
target_compile_definitions(tcs_core PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=0
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
    TCS_ENABLE_DESKTOP_VST3=0
    # Audit A-m3: the pooled render wait pumps the message loop with
    # MessageManager::runDispatchLoopUntil(), which JUCE 9 only declares
    # when JUCE_MODAL_LOOPS_PERMITTED is 1 (it defaults to 0). This flag
    # must stay 1 in EVERY target that includes JUCE headers — the
    # MessageManager class definition differs with it, so a mismatch
    # would be an ODR violation.
    JUCE_MODAL_LOOPS_PERMITTED=1
    ${TCS_ANDROID_OBOE_DEFINITIONS}
)
target_link_libraries(tcs_core PUBLIC
    tracktion_core
    tracktion_graph
    tracktion_engine
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_recommended_config_flags
)
if(UNIX AND NOT APPLE AND NOT ANDROID)
    # GCC on Linux needs libatomic for 64-bit atomics emitted by tracktion/JUCE.
    target_link_libraries(tcs_core PUBLIC atomic)
endif()

if(ANDROID)
    # O-m3: 16 KB page-size alignment for the shell's .so. INTERFACE (not
    # PRIVATE): tcs_core is STATIC, so the option has no link step of its
    # own — it propagates to whatever links tcs_core, i.e. the shell .so.
    target_link_options(tcs_core INTERFACE "-Wl,-z,max-page-size=16384")
endif()

#-------------------------------------------------------------------------------
# 3b. TCS-owned core objects ONLY (O-M1 Windows fix, PR #72 follow-up).
#
#    A target that links a JUCE/Tracktion module compiles that module's .cpp
#    into itself (JUCE CMake: module sources ride the link interface), so
#    tcs_core always contains the module objects — and whole-archiving it
#    into a target that also links the modules duplicates every module
#    symbol. Windows proved it: 17,894x LNK2005 (juce_core, juce_osc,
#    tracktion_engine_*, ...) in tcs_core_link_check, job 147392495560.
#    This archive holds ONLY the TCS TUs, compiled against the module
#    headers via explicit include dirs (no module link), so the link-check
#    target can whole-archive it while linking the modules normally for
#    their symbols. The TU list MUST stay identical to tcs_core's .cpp list
#    (pinned by mcp/test_core_link_closure.py); the compile definitions MUST
#    stay identical to tcs_core's (same headers, same ODR view).
#-------------------------------------------------------------------------------
add_library(tcs_core_own STATIC
    src/RiffLibrary.cpp
    src/RecordingManager.cpp
    src/MixdownExporter.cpp
    src/PluginPresetManager.cpp
    src/AudioToMidiTranscriber.cpp
    src/AutomationManager.cpp
    src/SfxForgeEngine.cpp
    src/GameAssetExporter.cpp
    src/MusicTheoryEngine.cpp
    src/RpgSoundboardPlugin.cpp
)
target_include_directories(tcs_core_own PUBLIC
    src
    third_party/JUCE/modules
    third_party/tracktion_engine/modules
)
target_compile_options(tcs_core_own PRIVATE ${TCS_PLATFORM_COMPILE_OPTIONS})
target_compile_definitions(tcs_core_own PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=0
    TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
    TCS_ENABLE_DESKTOP_VST3=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    ${TCS_ANDROID_OBOE_DEFINITIONS}
)

if(ANDROID)
    # O-m3, mirrored from tcs_core: the link-check .so gets the same 16 KB
    # alignment as the shell .so (see docs/ANDROID_OBOE_PORT.md).
    target_link_options(tcs_core_own INTERFACE "-Wl,-z,max-page-size=16384")
endif()

#-------------------------------------------------------------------------------
# 4. Headless core-boundary build. VST3 off; no TCS UI code (source-level, see
#    section 3 above). This target proves the core compiles headless and
#    VST3-free — it does NOT prove GUI modules are absent from its link line:
#    juce_gui_extra / juce_gui_basics still arrive transitively via
#    tracktion_engine's module dependencies (audit D1).
#-------------------------------------------------------------------------------
if(TCS_BUILD_CORE_ISOLATION_CHECK)
    add_library(tcs_core_isolation STATIC src/CoreIsolationCheck.cpp)
    target_include_directories(tcs_core_isolation PUBLIC src)
    target_compile_options(tcs_core_isolation PRIVATE ${TCS_PLATFORM_COMPILE_OPTIONS})
    target_compile_definitions(tcs_core_isolation PRIVATE
        TCS_ENABLE_DESKTOP_VST3=0
        TCS_CORE_ISOLATION=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=0
        # Must match tcs_core/AIDAW (see the note there): the
        # MessageManager class definition differs with this flag.
        JUCE_MODAL_LOOPS_PERMITTED=1
    )
    target_link_libraries(tcs_core_isolation PUBLIC tcs_core)

    # O-M1 link closure: a SHARED target that whole-archive-links
    # tcs_core_own (the TCS-owned core objects ONLY — see section 3b), so a
    # core TU referencing a symbol outside the core fails the link HERE
    # (in CI) instead of at the Android shell's first .so link. The anchor
    # TU (src/CoreLinkCheck.cpp) references the one symbol that used to
    # dangle; --whole-archive / -force_load / /WHOLEARCHIVE pulls in every
    # other core object too, so any undefined symbol in any core TU trips it.
    # It whole-archives tcs_core_own, NOT tcs_core: whole-archiving tcs_core
    # duplicated every JUCE/Tracktion module symbol (Windows LNK2005 x17894,
    # PR #72) because the module .cpp files compile into every consumer.
    add_library(tcs_core_link_check SHARED src/CoreLinkCheck.cpp)
    target_include_directories(tcs_core_link_check PUBLIC src)
    target_compile_options(tcs_core_link_check PRIVATE ${TCS_PLATFORM_COMPILE_OPTIONS})
    # Same JUCE class-definition flags as tcs_core_isolation (see its note):
    # this TU includes Tracktion headers, so the definitions must match.
    # TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1 matches tcs_core for the
    # same reason (see the note there).
    target_compile_definitions(tcs_core_link_check PRIVATE
        TCS_ENABLE_DESKTOP_VST3=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=0
        TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
        JUCE_MODAL_LOOPS_PERMITTED=1
    )
    if(MSVC)
        target_link_options(tcs_core_link_check PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:tcs_core_own>")
    elseif(APPLE)
        target_link_options(tcs_core_link_check PRIVATE "-Wl,-force_load,$<TARGET_FILE:tcs_core_own>")
    else()
        target_link_options(tcs_core_link_check PRIVATE "-Wl,--whole-archive" "$<TARGET_FILE:tcs_core_own>" "-Wl,--no-whole-archive")
    endif()
    # The modules are linked NORMALLY (their objects compile into this
    # target once, and their system libs arrive on the link line). This
    # target must NOT link tcs_core itself: tcs_core's members are the same
    # TUs as tcs_core_own's, so any of them pulled in here would duplicate
    # the whole-archived object (Windows LNK2005, PR #72).
    target_link_libraries(tcs_core_link_check PRIVATE
        tcs_core_own
        tracktion_core
        tracktion_graph
        tracktion_engine
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_recommended_config_flags
    )
    if(UNIX AND NOT APPLE AND NOT ANDROID)
        # Mirrored from tcs_core: libatomic for 64-bit atomics (Linux only).
        target_link_libraries(tcs_core_link_check PRIVATE atomic)
    endif()
endif()

#-------------------------------------------------------------------------------
# 5. Desktop GUI app. Skipped entirely on Android / when TCS_BUILD_DESKTOP_APP=OFF.
#-------------------------------------------------------------------------------
if(TCS_BUILD_DESKTOP_APP)
    juce_add_gui_app(AIDAW
        PRODUCT_NAME "AI DAW"
        COMPANY_NAME "Toxic Creationz Studio"
        BUNDLE_ID "com.toxiccreationz.aidaw"
    )

    target_sources(AIDAW PRIVATE
        src/Main.cpp
        src/MainComponent.h
        src/MainComponent.cpp
        src/ArrangementView.h
        src/ArrangementView.cpp
        src/PianoRollComponent.h
        src/PianoRollComponent.cpp
        src/StepSequencerComponent.h
        src/StepSequencerComponent.cpp
        src/SplashScreenComponent.h
        src/SplashScreenComponent.cpp
        src/MixerComponent.h
        src/MixerComponent.cpp
        src/CvRackPlugins.h
        src/HardwareRackPlugins.h
        src/SidechainCompressorPlugin.h
        src/VocalChannelPlugin.h
        src/VocalPitchTunerPlugins.h
        src/ModularRackComponent.h
        src/ModularRackComponent.cpp
        src/RiffLibrary.h
        src/RiffLibrary.cpp
        src/BgmGeneratorComponent.h
        src/BgmGeneratorComponent.cpp
        src/DawIpcServer.h
        src/DawIpcServer.cpp
        src/WaveformEditorComponent.h
        src/WaveformEditorComponent.cpp
        src/MixCdBlenderComponent.h
        src/MixCdBlenderComponent.cpp
        src/MixdownExporter.h
        src/MixdownExporter.cpp
        src/RenderProgressWindow.h
        src/RenderProgressWindow.cpp
        src/SfxForgeEngine.h
        src/GameAssetExporter.h
        src/GameForgeComponent.h
        src/GameForgeComponent.cpp
        src/MusicTheoryEngine.h
        src/RpgSoundboardPlugin.h
        src/RpgSoundboardComponent.h
        src/RpgSoundboardComponent.cpp
        src/GhostKnowledge.h
        src/GhostKnowledge.cpp
        src/GhostBrain.h
        src/GhostBrain.cpp
        src/GhostWalkthroughs.h
        src/GhostTutorComponent.h
        src/GhostTutorComponent.cpp
        src/GuitarTabRollComponent.h
        src/UiSoundService.h
        src/UiSoundService.cpp
        src/PluginLinksComponent.h
        src/PluginLinksComponent.cpp
        src/AiBrainSettingsComponent.h
        src/MidiKeyboardDock.h
        src/MidiKeyboardDock.cpp
        src/ScriptPrompterComponent.h
        src/ScriptPrompterComponent.cpp
        src/RecordingManager.h
        src/RecordingManager.cpp
        src/StudioLookAndFeel.h
        src/StudioPluginWindow.h
        src/LayoutState.h
        src/DetachablePanelWindow.h
        src/DetachablePanelWindow.cpp
        src/HardwarePluginEditors.h
        src/HardwarePluginEditors.cpp
        src/PluginPresetManager.h
        src/PluginPresetManager.cpp
        src/AutomationManager.h
        src/AutomationManager.cpp
        src/AudioToMidiTranscriber.h
        src/AudioToMidiTranscriber.cpp
        src/PlatformConfig.h
        src/CoreIsolationCheck.h
        # CoreIsolationCheck.cpp stays listed here (audit D10 correction):
        # Main.cpp calls tcs::core::getCoreTypeIds(), whose definition lives
        # in this file, and AIDAW does not link tcs_core_isolation. Removing
        # it broke the Windows link (LNK2001). Compiling it into both
        # tcs_core_isolation and AIDAW is intentional: they are separate
        # link units, so there is no duplicate-symbol problem.
        src/CoreIsolationCheck.cpp
        # Header-only utilities, listed so IDEs / CMake targets track them
        # (audit D10): included by AIDAW sources but previously unlisted.
        src/AdrCueGenerator.h
        src/LoudnessMeter.h
        src/VocalSpecAnalyzer.h
    )

    target_compile_options(AIDAW PRIVATE ${TCS_PLATFORM_COMPILE_OPTIONS})
    if(MSVC AND TCS_ENABLE_ASAN)
        # ASAN metadata cannot be linked incrementally (otherwise LNK4300).
        target_link_options(AIDAW PRIVATE /INCREMENTAL:NO)
    endif()

    target_compile_definitions(AIDAW PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:AIDAW,JUCE_PRODUCT_NAME>"
        JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:AIDAW,JUCE_VERSION>"
        JUCE_PLUGINHOST_VST3=$<BOOL:${TCS_ENABLE_DESKTOP_VST3}>
        JUCE_PLUGINHOST_VST=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
        TCS_ENABLE_DESKTOP_VST3=$<BOOL:${TCS_ENABLE_DESKTOP_VST3}>
        # Must match tcs_core (see the note there): the MessageManager
        # class definition differs with this flag.
        JUCE_MODAL_LOOPS_PERMITTED=1
    )

    #--- Platform audio backends -------------------------------------------------
    if(WIN32)
        target_compile_definitions(AIDAW PRIVATE JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
    elseif(APPLE AND NOT IOS)
        if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
            set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "macOS deployment target")
        endif()
        target_compile_definitions(AIDAW PRIVATE JUCE_COREAUDIO=1)
    elseif(UNIX AND NOT APPLE AND NOT ANDROID)
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(TCS_LINUX_DEPS QUIET IMPORTED_TARGET
                alsa freetype2 x11 xrandr xinerama xcursor gl)
        endif()
        target_compile_definitions(AIDAW PRIVATE JUCE_ALSA=1 JUCE_JACK=1)
        target_link_libraries(AIDAW PRIVATE atomic)
    endif()

    target_link_libraries(AIDAW PRIVATE
        tcs_core

        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
    )

    if(TCS_LINUX_DEPS_FOUND)
        target_link_libraries(AIDAW PRIVATE PkgConfig::TCS_LINUX_DEPS)
    endif()
endif()

#-------------------------------------------------------------------------------
# 6. Headless Catch2 test suite (recon-6 batch B-TESTS-A: QA-B C-06, QA-E
#    A-03/A-04, A-M2 D-N2/A-02, QA-O C-02, QA-P O-m4).
#
#    LAYOUT DECISION (item 1 vs item 5): ONE target, tcs_tests, hosts both
#    halves. The Catch2 seeded tests and the DSP/alloc/suspend tests share
#    the same heavy fixture (headless Engine + Edit + 17 plugin
#    registrations) and the same tcs_core/tracktion link; a second target
#    would duplicate both the fixture and that link. The DSP half lives in
#    tests/TcsDspTests.cpp inside this one binary.
#
#    FRAMEWORK CHOICE (QA §7 #2, Glenn's decision): Catch2, per spec S-5.
#    If Glenn picks another framework, the target wiring below changes but
#    the test content does not.
#
#    CI STATUS: the windows-build.yml job builds every target, so it
#    compiles tcs_tests — but NO workflow runs it yet (no ctest step, and
#    cross-platform-build.yml builds only tcs_core_isolation + AIDAW).
#    Execution in CI needs a workflow change, which is outside this batch.
#    FetchContent below runs at configure time on ALL THREE CI legs, even
#    the ones that never build tcs_tests: this repo had no FetchContent
#    usage before, so this adds a network fetch to every CI configure.
#-------------------------------------------------------------------------------
if(TCS_BUILD_TESTS AND NOT ANDROID)
    if(NOT TCS_BUILD_CORE_ISOLATION_CHECK)
        message(FATAL_ERROR "TCS_BUILD_TESTS requires TCS_BUILD_CORE_ISOLATION_CHECK (tcs_tests links tcs_core_isolation)")
    endif()

    include(FetchContent)

    # Catch2 via FetchContent, pinned to the exact commit — not the tag
    # name — so a moved tag cannot change what CI builds. Verified live
    # 6 Dec 2026 (GitHub API + `git ls-remote` cross-check):
    #   tag v3.9.1, tag object dfc2dff8d70d083c60c1c6986030e5389a867a93,
    #   commit 644821ce28cb25d7992a4d0375b1d83214392592, signature valid.
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG 644821ce28cb25d7992a4d0375b1d83214392592 # Catch2 v3.9.1
    )
    FetchContent_MakeAvailable(Catch2)

    enable_testing()

    add_executable(tcs_tests
        tests/TcsTestMain.cpp
        tests/TcsTests.cpp
        tests/TcsDspTests.cpp
        # GhostBrain/GhostKnowledge are desktop-only sources (AIDAW
        # target); compiling them into this target too is intentional —
        # same as CoreIsolationCheck.cpp in tcs_core_isolation and AIDAW.
        # They are already in TCS_OWN_CXX_SOURCES via AIDAW, so the sync
        # test in mcp/test_mcp_server.py is unaffected.
        src/GhostBrain.cpp
        src/GhostKnowledge.cpp
    )

    # Test sources live in tests/, not src/, so they never enter
    # TCS_OWN_CXX_SOURCES and never trip the sync test — but they still
    # get the repo's warnings-as-errors treatment (see below).
    target_include_directories(tcs_tests PRIVATE src)
    target_compile_options(tcs_tests PRIVATE
        ${TCS_PLATFORM_COMPILE_OPTIONS}
        ${TCS_TEST_SANITIZER_COMPILE_OPTIONS}
    )
    target_link_options(tcs_tests PRIVATE ${TCS_TEST_SANITIZER_LINK_OPTIONS})

    # Compile definitions must match tcs_core (section 3): JUCE classes
    # whose definitions depend on these macros (notably MessageManager
    # via JUCE_MODAL_LOOPS_PERMITTED) would otherwise be ODR violations
    # across the tcs_core / tcs_tests boundary.
    target_compile_definitions(tcs_tests PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_PLUGINHOST_VST3=0
        TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1
        TCS_ENABLE_DESKTOP_VST3=0
        JUCE_MODAL_LOOPS_PERMITTED=1
        ${TCS_ANDROID_OBOE_DEFINITIONS}
    )

    target_link_libraries(tcs_tests PRIVATE
        tcs_core_isolation
        Catch2::Catch2
        juce::juce_gui_basics
    )

    # Warnings are errors in the test TUs too, mirroring the
    # TCS_OWN_CXX_SOURCES rule (MSVC gets /WX target-wide via
    # TCS_PLATFORM_COMPILE_OPTIONS; GCC/Clang get -Werror per file).
    if(NOT MSVC)
        set_source_files_properties(
            tests/TcsTestMain.cpp tests/TcsTests.cpp tests/TcsDspTests.cpp
            PROPERTIES COMPILE_OPTIONS -Werror)
    endif()

    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
    include(Catch)
    catch_discover_tests(tcs_tests)
endif()
