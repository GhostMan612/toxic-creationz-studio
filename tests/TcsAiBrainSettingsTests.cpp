// WO-032 Phase B — AI Brain settings dialog persistence.
//
// The dialog shares one config file with the Python router
// (mcp/llm_router.py): ~/Documents/Toxic Creationz Studio/ai_brain_config.json
// with keys routing_mode / provider / base_url / model / uvr5_models_dir.
// These tests pin that contract from the C++ side, using only temp dirs:
// the round-trip, the merge-preserve of MCP-owned keys (uvr5_default_model,
// uvr5_ensembles), the one-time legacy migration (plaintext api_key never
// copied, legacy file deleted), the fallback for unknown values, and the
// dialog construct / layout / control-echo path.
//
// What is NOT tested here: the OS-keyring alternative for API keys is
// Glenn's open Q-08 call (env-only is the recorded default); no keyring
// backend is built or asserted. The default UVR5 ensemble composition
// depends on Glenn's installed models and is not decided here either.

#include <catch2/catch_test_macros.hpp>

#include "AiBrainSettingsComponent.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace
{

struct TempAiBrainDir
{
    TempAiBrainDir()
        : dir (juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("tcs_aibrain_" + juce::Uuid().toString()))
    {
        dir.createDirectory();
    }

    ~TempAiBrainDir() { dir.deleteRecursively(); }

    TempAiBrainDir (const TempAiBrainDir&) = delete;
    TempAiBrainDir& operator= (const TempAiBrainDir&) = delete;

    juce::File dir;
};

struct SettingsFileOverrideGuard
{
    explicit SettingsFileOverrideGuard (const juce::File& file)
    {
        AiBrainSettingsComponent::setSettingsFileOverrideForTesting (file);
    }

    ~SettingsFileOverrideGuard()
    {
        AiBrainSettingsComponent::clearSettingsFileOverrideForTesting();
    }

    SettingsFileOverrideGuard (const SettingsFileOverrideGuard&) = delete;
    SettingsFileOverrideGuard& operator= (const SettingsFileOverrideGuard&) = delete;
};

AiBrainSettingsComponent::Settings sentinelSettings (const juce::String& uvrDir)
{
    AiBrainSettingsComponent::Settings s;
    s.routing = "cloud_primary";
    s.provider = "custom";
    s.baseUrl = "https://example.invalid/v1";
    s.model = "sentinel-model";
    s.uvrDir = uvrDir;
    return s;
}

bool fileTextHasNoKeyMaterial (const juce::File& file)
{
    const auto text = file.loadFileAsString();
    return ! text.containsIgnoreCase ("api_key")
        && ! text.containsIgnoreCase ("OPENROUTER_API_KEY")
        && ! text.containsIgnoreCase ("OPENCODE_API_KEY")
        && ! text.containsIgnoreCase ("TCS_CUSTOM_LLM_API_KEY")
        && ! text.contains ("SENTINEL-KEY-DO-NOT-USE");
}

} // namespace

TEST_CASE ("wo-032 phase B: dialog settings round-trip through ai_brain_config.json", "[aibrain]")
{
    TempAiBrainDir tmp;
    const auto configFile = tmp.dir.getChildFile ("ai_brain_config.json");
    const auto sentinel = sentinelSettings (tmp.dir.getFullPathName());

    REQUIRE (AiBrainSettingsComponent::saveSettingsToFile (sentinel, configFile));
    REQUIRE (configFile.existsAsFile());

    const auto reloaded = AiBrainSettingsComponent::loadSettingsFromFile (configFile);
    CHECK (reloaded.routing == "cloud_primary");
    CHECK (reloaded.provider == "custom");
    CHECK (reloaded.baseUrl == "https://example.invalid/v1");
    CHECK (reloaded.model == "sentinel-model");
    CHECK (reloaded.uvrDir == tmp.dir.getFullPathName());

    // The file speaks the router's key names (routing_mode, uvr5_models_dir)
    // and carries zero key material.
    juce::var parsed;
    REQUIRE (juce::JSON::parse (configFile.loadFileAsString(), parsed).wasOk());
    REQUIRE (parsed.isObject());
    CHECK (parsed.getProperty ("routing_mode", "").toString() == "cloud_primary");
    CHECK (parsed.getProperty ("uvr5_models_dir", "").toString() == tmp.dir.getFullPathName());
    CHECK (fileTextHasNoKeyMaterial (configFile));
}

TEST_CASE ("wo-032 phase B: dialog save preserves router keys it does not own", "[aibrain]")
{
    TempAiBrainDir tmp;
    const auto configFile = tmp.dir.getChildFile ("ai_brain_config.json");

    // Seed a full router config, including the MCP-managed ensemble state.
    auto* seed = new juce::DynamicObject();
    seed->setProperty ("routing_mode", "hybrid");
    seed->setProperty ("provider", "ollama");
    seed->setProperty ("base_url", "");
    seed->setProperty ("model", "");
    seed->setProperty ("uvr5_models_dir", "");
    seed->setProperty ("uvr5_default_model", "htdemucs_6s");
    auto* ensembles = new juce::DynamicObject();
    ensembles->setProperty ("vocals", "htdemucs_6s");
    seed->setProperty ("uvr5_ensembles", juce::var (ensembles));
    REQUIRE (configFile.replaceWithText (juce::JSON::toString (juce::var (seed), true)));

    REQUIRE (AiBrainSettingsComponent::saveSettingsToFile (sentinelSettings (tmp.dir.getFullPathName()), configFile));

    juce::var parsed;
    REQUIRE (juce::JSON::parse (configFile.loadFileAsString(), parsed).wasOk());
    REQUIRE (parsed.isObject());
    CHECK (parsed.getProperty ("routing_mode", "").toString() == "cloud_primary");
    CHECK (parsed.getProperty ("uvr5_default_model", "").toString() == "htdemucs_6s");
    const auto ensemblesAfter = parsed.getProperty ("uvr5_ensembles", juce::var());
    REQUIRE (ensemblesAfter.isObject());
    CHECK (ensemblesAfter.getProperty ("vocals", "").toString() == "htdemucs_6s");
    CHECK (fileTextHasNoKeyMaterial (configFile));
}

TEST_CASE ("wo-032 phase B: legacy ai_brain.json migrates without its api_key", "[aibrain]")
{
    TempAiBrainDir tmp;
    const auto legacyFile = tmp.dir.getChildFile ("ai_brain.json");
    const auto configFile = tmp.dir.getChildFile ("ai_brain_config.json");

    auto* legacy = new juce::DynamicObject();
    legacy->setProperty ("routing", "local_only");
    legacy->setProperty ("provider", "openrouter");
    legacy->setProperty ("base_url", "");
    legacy->setProperty ("model", "openrouter/free");
    legacy->setProperty ("uvr_dir", tmp.dir.getFullPathName());
    legacy->setProperty ("api_key", "SENTINEL-KEY-DO-NOT-USE");
    REQUIRE (legacyFile.replaceWithText (juce::JSON::toString (juce::var (legacy), true)));

    REQUIRE (AiBrainSettingsComponent::migrateLegacySettingsFile (legacyFile, configFile));
    CHECK_FALSE (legacyFile.existsAsFile());

    const auto migrated = AiBrainSettingsComponent::loadSettingsFromFile (configFile);
    CHECK (migrated.routing == "local_only");
    CHECK (migrated.provider == "openrouter");
    CHECK (migrated.model == "openrouter/free");
    CHECK (migrated.uvrDir == tmp.dir.getFullPathName());
    CHECK (fileTextHasNoKeyMaterial (configFile));

    // A second migration is a no-op once the target exists.
    CHECK_FALSE (AiBrainSettingsComponent::migrateLegacySettingsFile (legacyFile, configFile));
}

TEST_CASE ("wo-032 phase B: unknown routing/provider fall back to router defaults", "[aibrain]")
{
    TempAiBrainDir tmp;
    const auto configFile = tmp.dir.getChildFile ("ai_brain_config.json");

    auto* bad = new juce::DynamicObject();
    bad->setProperty ("routing_mode", "bogus");
    bad->setProperty ("provider", "bogus");
    bad->setProperty ("model", "kept-model");
    REQUIRE (configFile.replaceWithText (juce::JSON::toString (juce::var (bad), true)));

    const auto loaded = AiBrainSettingsComponent::loadSettingsFromFile (configFile);
    CHECK (loaded.routing == "hybrid");
    CHECK (loaded.provider == "ollama");
    CHECK (loaded.model == "kept-model");
}

TEST_CASE ("wo-032 phase B: dialog constructs, lays out and echoes settings", "[aibrain]")
{
    TempAiBrainDir tmp;
    const auto configFile = tmp.dir.getChildFile ("ai_brain_config.json");
    const SettingsFileOverrideGuard guard (configFile);

    AiBrainSettingsComponent panel;
    panel.setSize (520, 300);
    bool allChildrenLaidOut = panel.getNumChildComponents() > 0;
    for (int i = 0; i < panel.getNumChildComponents(); ++i)
    {
        const auto* child = panel.getChildComponent (i);
        if (child == nullptr || child->getBounds().isEmpty() || ! child->isVisible())
            allChildrenLaidOut = false;
    }
    CHECK (allChildrenLaidOut);

    const auto sentinel = sentinelSettings (tmp.dir.getFullPathName());
    panel.setSettings (sentinel);
    const auto echoed = panel.getSettings();
    CHECK (echoed.routing == sentinel.routing);
    CHECK (echoed.provider == sentinel.provider);
    CHECK (echoed.baseUrl == sentinel.baseUrl);
    CHECK (echoed.model == sentinel.model);
    CHECK (echoed.uvrDir == sentinel.uvrDir);

    REQUIRE (panel.saveToDisk());
    const auto reloaded = AiBrainSettingsComponent::loadFromDisk();
    CHECK (reloaded.routing == sentinel.routing);
    CHECK (reloaded.provider == sentinel.provider);
    CHECK (reloaded.model == sentinel.model);
    CHECK (fileTextHasNoKeyMaterial (configFile));
}
