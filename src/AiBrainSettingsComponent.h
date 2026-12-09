#pragma once

// WO-032 Phase B: lightweight AI Brain settings dialog.
//
// The dialog edits exactly the non-secret settings the Python router reads
// (mcp/llm_router.py DEFAULT_CONFIG) and persists them to the SAME file the
// router reads — ~/Documents/Toxic Creationz Studio/ai_brain_config.json —
// with the SAME key names (routing_mode, provider, base_url, model,
// uvr5_models_dir). The pre-recon6 dialog wrote a different file
// (AppData ai_brain.json, keys routing/uvr_dir) that nothing ever read, so
// the settings UI never actually configured the brain; that is fixed here.
//
// Secret hygiene (recon6 Q-08, live contract in mcp/llm_router.py):
// API keys are environment-only. This dialog has NO key field and NEVER
// writes key material anywhere — no plaintext JSON secrets file (do NOT
// reintroduce one), never into te::Edit, logs, or RPC state. The OS-keyring
// alternative is Glenn's open Q-08 call, not decided here. A pre-recon6
// AppData ai_brain.json (which could hold a plaintext api_key) is migrated
// one-time: its non-secret settings move to ai_brain_config.json and the
// legacy file is deleted; the key itself is never copied.
//
// A save preserves every key the dialog does not own (uvr5_default_model,
// uvr5_ensembles, ...) so saving from the UI never wipes the MCP-managed
// ensemble state. A blank Model ID means "provider preset default"
// (llm_router._endpoint falls back to the preset model).

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>

class AiBrainSettingsComponent : public juce::Component
{
public:
    struct Settings
    {
        // Defaults mirror mcp/llm_router.py DEFAULT_CONFIG exactly.
        juce::String routing { "hybrid" };
        juce::String provider { "ollama" };
        juce::String baseUrl;
        juce::String model;
        juce::String uvrDir;
    };

    static juce::File getSettingsFile()
    {
        if (settingsFileOverrideForTesting().has_value())
            return *settingsFileOverrideForTesting();
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Toxic Creationz Studio")
            .getChildFile ("ai_brain_config.json");
    }

    // Pre-recon6 location (WO-032 original). May hold a plaintext api_key;
    // migrateLegacySettingsFile() moves only the non-secret settings out
    // of it and then deletes it. Never written to by this dialog.
    static juce::File getLegacySettingsFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("Toxic Creationz Studio")
            .getChildFile ("ai_brain.json");
    }

    // Smoke-test / Catch2 seam: redirect the settings file into a temp dir
    // so --smoke-test never touches the real ~/Documents config (isolation
    // invariant). While an override is set, loadFromDisk() also skips the
    // legacy migration, so a smoke run can never read or delete the real
    // legacy file either.
    static void setSettingsFileOverrideForTesting (const juce::File& file)
    {
        settingsFileOverrideForTesting() = file;
    }

    static void clearSettingsFileOverrideForTesting()
    {
        settingsFileOverrideForTesting().reset();
    }

    static bool isKnownRouting (const juce::String& value)
    {
        return value == "hybrid" || value == "cloud_primary" || value == "local_only";
    }

    static bool isKnownProvider (const juce::String& value)
    {
        return value == "ollama" || value == "openrouter" || value == "opencode" || value == "custom";
    }

    static Settings loadSettingsFromFile (const juce::File& file)
    {
        Settings s;
        if (! file.existsAsFile())
            return s;
        juce::var parsed;
        if (juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && parsed.isObject())
        {
            const auto routing = parsed.getProperty ("routing_mode", s.routing).toString();
            if (isKnownRouting (routing))
                s.routing = routing;
            const auto provider = parsed.getProperty ("provider", s.provider).toString();
            if (isKnownProvider (provider))
                s.provider = provider;
            s.baseUrl = parsed.getProperty ("base_url", "").toString();
            s.model   = parsed.getProperty ("model", "").toString();
            s.uvrDir  = parsed.getProperty ("uvr5_models_dir", "").toString();
        }
        return s;
    }

    // Merge-preserving write: keys the dialog does not own
    // (uvr5_default_model, uvr5_ensembles, ...) survive a UI save.
    // Never writes any api_key property.
    static bool saveSettingsToFile (const Settings& settings, const juce::File& file)
    {
        file.getParentDirectory().createDirectory();
        juce::DynamicObject* obj = nullptr;
        juce::var parsed;
        if (file.existsAsFile()
            && juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && parsed.isObject())
        {
            obj = parsed.getDynamicObject();
        }
        if (obj == nullptr)
            obj = new juce::DynamicObject();
        obj->setProperty ("routing_mode", settings.routing);
        obj->setProperty ("provider", settings.provider);
        obj->setProperty ("base_url", settings.baseUrl.trim());
        obj->setProperty ("model", settings.model.trim());
        obj->setProperty ("uvr5_models_dir", settings.uvrDir.trim());
        return file.replaceWithText (juce::JSON::toString (juce::var (obj), true));
    }

    // One-time migration from the pre-recon6 AppData ai_brain.json.
    // Returns false (and leaves the legacy file in place) when there is
    // nothing to migrate, the target already exists, or the legacy file
    // cannot be parsed / the target cannot be written. The legacy api_key
    // is NEVER copied; the legacy file is deleted only after the new file
    // has been written successfully.
    static bool migrateLegacySettingsFile (const juce::File& legacyFile, const juce::File& targetFile)
    {
        if (targetFile.existsAsFile() || ! legacyFile.existsAsFile())
            return false;
        juce::var parsed;
        if (! juce::JSON::parse (legacyFile.loadFileAsString(), parsed).wasOk() || ! parsed.isObject())
            return false;
        Settings s;
        const auto routing = parsed.getProperty ("routing", s.routing).toString();
        if (isKnownRouting (routing))
            s.routing = routing;
        const auto provider = parsed.getProperty ("provider", s.provider).toString();
        if (isKnownProvider (provider))
            s.provider = provider;
        s.baseUrl = parsed.getProperty ("base_url", "").toString();
        s.model   = parsed.getProperty ("model", "").toString();
        s.uvrDir  = parsed.getProperty ("uvr_dir", "").toString();
        if (! saveSettingsToFile (s, targetFile))
            return false;
        return legacyFile.deleteFile();
    }

    static Settings loadFromDisk()
    {
        if (! settingsFileOverrideForTesting().has_value())
            migrateLegacySettingsFile (getLegacySettingsFile(), getSettingsFile());
        return loadSettingsFromFile (getSettingsFile());
    }

    bool saveToDisk() const
    {
        return saveSettingsToFile (getSettings(), getSettingsFile());
    }

    Settings getSettings() const
    {
        Settings s;
        s.routing  = routingCombo.getText();
        s.provider = providerCombo.getText();
        s.baseUrl  = baseUrl.getText().trim();
        s.model    = model.getText().trim();
        s.uvrDir   = uvrDir.getText().trim();
        return s;
    }

    void setSettings (const Settings& settings)
    {
        routingCombo.setText (settings.routing, juce::dontSendNotification);
        if (routingCombo.getSelectedId() == 0) routingCombo.setSelectedId (1, juce::dontSendNotification);
        providerCombo.setText (settings.provider, juce::dontSendNotification);
        if (providerCombo.getSelectedId() == 0) providerCombo.setSelectedId (1, juce::dontSendNotification);
        baseUrl.setText (settings.baseUrl, juce::dontSendNotification);
        model.setText (settings.model, juce::dontSendNotification);
        uvrDir.setText (settings.uvrDir, juce::dontSendNotification);
    }

    AiBrainSettingsComponent()
    {
        title.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
        addAndMakeVisible (title);

        routingCombo.addItem ("hybrid", 1);
        routingCombo.addItem ("cloud_primary", 2);
        routingCombo.addItem ("local_only", 3);
        providerCombo.addItem ("ollama", 1);
        providerCombo.addItem ("openrouter", 2);
        providerCombo.addItem ("opencode", 3);
        providerCombo.addItem ("custom", 4);

        setSettings (loadFromDisk());

        for (auto* label : { &routingLabel, &providerLabel, &baseUrlLabel,
                             &modelLabel, &uvrLabel })
        {
            label->setFont (juce::Font (juce::FontOptions (12.0f)));
            addAndMakeVisible (label);
        }
        addAndMakeVisible (routingCombo);
        addAndMakeVisible (providerCombo);
        addAndMakeVisible (baseUrl);
        addAndMakeVisible (model);
        addAndMakeVisible (uvrDir);
        addAndMakeVisible (browseButton);
        addAndMakeVisible (saveButton);

        browseButton.onClick = [this]
        {
            dirChooser = std::make_unique<juce::FileChooser> ("Select UVR5 Models Directory", juce::File (uvrDir.getText()));
            auto safe = juce::Component::SafePointer<AiBrainSettingsComponent> (this);
            dirChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                [safe] (const juce::FileChooser& chooser)
                {
                    if (safe == nullptr) return;
                    const auto chosen = chooser.getResult();
                    if (chosen.isDirectory())
                        safe->uvrDir.setText (chosen.getFullPathName(), juce::dontSendNotification);
                });
        };

        saveButton.onClick = [this]
        {
            const bool ok = saveToDisk();
            note.setText (ok ? "Settings saved locally to OS app config." : "Failed to write settings file.",
                          juce::dontSendNotification);
            if (onApply)
                onApply();
        };

        note.setText ("API keys are environment-only (Q-08): set OPENROUTER_API_KEY, OPENCODE_API_KEY or TCS_CUSTOM_LLM_API_KEY in the MCP server environment. No key is stored on disk; blank Model ID uses the provider preset default.",
                      juce::dontSendNotification);
        note.setFont (juce::Font (juce::FontOptions (11.0f)));
        addAndMakeVisible (note);
    }

    ~AiBrainSettingsComponent() override
    {
        browseButton.onClick = nullptr;
        saveButton.onClick = nullptr;
        dirChooser.reset();
        onApply = nullptr;
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        title.setBounds (area.removeFromTop (24));
        area.removeFromTop (6);
        const auto addField = [&area] (juce::Label& label, juce::Component& control, juce::Component* trailing = nullptr)
        {
            auto row = area.removeFromTop (28);
            label.setBounds (row.removeFromLeft (90));
            if (trailing != nullptr)
            {
                trailing->setBounds (row.removeFromRight (44).reduced (2, 2));
                row.removeFromRight (4);
            }
            control.setBounds (row.reduced (0, 2));
            area.removeFromTop (4);
        };
        addField (routingLabel, routingCombo);
        addField (providerLabel, providerCombo);
        addField (baseUrlLabel, baseUrl);
        addField (modelLabel, model);
        addField (uvrLabel, uvrDir, &browseButton);
        auto footer = area.removeFromTop (28);
        saveButton.setBounds (footer.removeFromRight (110).reduced (0, 1));
        footer.removeFromRight (8);
        note.setBounds (footer);
    }

    std::function<void()> onApply;

private:
    static std::optional<juce::File>& settingsFileOverrideForTesting()
    {
        static std::optional<juce::File> override;
        return override;
    }

    juce::Label title { {}, "AI Brain Settings" };
    juce::Label routingLabel { {}, "Routing" };
    juce::Label providerLabel { {}, "Provider" };
    juce::Label baseUrlLabel { {}, "Base URL" };
    juce::Label modelLabel { {}, "Model ID" };
    juce::Label uvrLabel { {}, "UVR5 Models" };
    juce::ComboBox routingCombo, providerCombo;
    juce::TextEditor baseUrl, model, uvrDir;
    juce::TextButton browseButton { "..." };
    juce::TextButton saveButton { "Save Settings" };
    std::unique_ptr<juce::FileChooser> dirChooser;
    juce::Label note;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AiBrainSettingsComponent)
};
