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

if(ANDROID)
    set(TCS_ENABLE_DESKTOP_VST3 OFF CACHE BOOL "Android uses Oboe, not desktop VST3" FORCE)
    set(TCS_BUILD_DESKTOP_APP OFF CACHE BOOL "Android builds tcs_core only" FORCE)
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
