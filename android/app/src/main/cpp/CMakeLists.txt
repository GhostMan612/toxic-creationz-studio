cmake_minimum_required(VERSION 3.22)
project(tcs_android_audio C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# android/app/src/main/cpp -> repo root is five levels up.
set(TCS_REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../..")

# TCS_MOBILE_CORE_ONLY keeps the shared tcs_core headers JUCE-free: no JUCE
# checkout, no juceaide host tool, no GUI, no Tracktion, no VST3.
add_library(tcs_android_audio SHARED
    TcsOboeEngine.cpp
    jni_bridge.cpp
)

target_include_directories(tcs_android_audio PRIVATE "${TCS_REPO_ROOT}/src")
target_compile_definitions(tcs_android_audio PRIVATE TCS_MOBILE_CORE_ONLY=1)

# Warnings-as-errors for TCS sources only; vendored JUCE keeps its own policy.
set_source_files_properties(TcsOboeEngine.cpp jni_bridge.cpp PROPERTIES COMPILE_OPTIONS "-Werror")

find_package(oboe REQUIRED CONFIG)

target_link_libraries(tcs_android_audio PRIVATE
    oboe::oboe
    android
    log
)

# Android 15+ / Play Store requirement: 16 KB ELF page alignment.
target_link_options(tcs_android_audio PRIVATE "-Wl,-z,max-page-size=16384")
