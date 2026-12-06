// Headless test runner for tcs_tests (recon-6 batch B-TESTS-A).
//
// Own main instead of Catch2WithMain so JUCE is initialised before any
// test runs: Tracktion's Engine/Edit machinery assumes a JUCE initialiser
// has run, exactly as the --smoke-test path runs inside a JUCEApplication.
// The GUI initialiser is used (not the non-GUI one) because the test
// target links juce_gui_basics — GhostBrain.cpp includes it — and
// Tracktion Engine is a GUI-framework engine. No window is ever created.
//
// Caveat: on a Linux host with no X display this initialiser is untested
// here — the cross-platform CI legs build tcs_tests but do not run it yet
// (no ctest step; workflow change needed), so this only matters for local
// developer runs.

#include <catch2/catch_session.hpp>

#include <juce_gui_basics/juce_gui_basics.h>

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI juceInitialiser;
    Catch::Session session;
    return session.run (argc, argv);
}
