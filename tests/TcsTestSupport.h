#pragma once

// Shared headless fixture for tcs_tests (recon-6 batch B-TESTS-A).
//
// A default Tracktion Engine (no audio devices opened beyond what Engine
// itself auto-initialises — the same construction the --smoke-test path
// relies on in CI), the five TCS plugin-type registrations, and one
// in-memory single-track Edit. No GUI, no network, no Documents folder,
// no session file: the Edit is never saved.
//
// Lifetime: one fixture per TEST_CASE. The Engine is created and destroyed
// inside the case; ~Engine() does synchronous cleanup when
// prepareForShutdown() was not called, so sequential fixtures are safe.
// The fixture owns the created plugins and releases them before the Edit
// is destroyed.

#include <tracktion_engine/tracktion_engine.h>

#include "CvRackPlugins.h"
#include "GuitarPedalPlugins.h"
#include "HardwareRackPlugins.h"
#include "RpgSoundboardPlugin.h"
#include "SidechainCompressorPlugin.h"
#include "VocalChannelPlugin.h"
#include "VocalPitchTunerPlugins.h"

#include <memory>
#include <vector>

namespace tcs::test
{

struct HeadlessTestEdit
{
    HeadlessTestEdit()
    {
        registerCvRackPlugins (engine);
        registerHardwareRackPlugins (engine);
        registerDynamicsPlugins (engine);
        registerGuitarPedalPlugins (engine);
        registerVocalPitchTunerPlugins (engine);
        edit = te::Edit::createSingleTrackEdit (engine);
    }

    ~HeadlessTestEdit()
    {
        plugins.clear();
        edit.reset();
    }

    HeadlessTestEdit (const HeadlessTestEdit&) = delete;
    HeadlessTestEdit& operator= (const HeadlessTestEdit&) = delete;
    HeadlessTestEdit (HeadlessTestEdit&&) = delete;
    HeadlessTestEdit& operator= (HeadlessTestEdit&&) = delete;

    // Creates a plugin through the Edit's PluginCache — the same path
    // rack.add_machine uses in production. Returns null when the type
    // is not registered.
    [[nodiscard]] te::Plugin::Ptr createPlugin (const juce::String& type)
    {
        auto plugin = edit->getPluginCache().createNewPlugin (type, {});
        if (plugin != nullptr)
            plugins.push_back (plugin);
        return plugin;
    }

    te::Engine engine { "TCS Tests" };
    std::unique_ptr<te::Edit> edit;
    std::vector<te::Plugin::Ptr> plugins;
};

} // namespace tcs::test
