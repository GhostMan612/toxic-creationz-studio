#pragma once

// WO-032: lightweight AI Brain settings dialog. Non-secret settings are shown
// here; the API key is masked and NEVER copied into te::Edit, RPC state or logs.

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>
#include <memory>

class AiBrainSettingsComponent : public juce::Component
{
public:
    struct Settings
    {
        juce::String routing { "hybrid" };
        juce::String provider { "openrouter" };
        juce::String baseUrl;
        juce::String model { "qwen2.5:3b" };
        juce::String uvrDir;
        juce::String apiKey;
    };

    static juce::File getSettingsFile()
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            .getChildFile ("Toxic Creationz Studio")
            .getChildFile ("ai_brain.json");
    }

    static Settings loadFromDisk()
    {
        Settings s;
        const auto file = getSettingsFile();
        if (! file.existsAsFile())
            return s;
        juce::var parsed;
        if (juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && parsed.isObject())
        {
            s.routing  = parsed.getProperty ("routing", s.routing).toString();
            s.provider = parsed.getProperty ("provider", s.provider).toString();
            s.baseUrl  = parsed.getProperty ("base_url", "").toString();
            s.model    = parsed.getProperty ("model", s.model).toString();
            s.uvrDir   = parsed.getProperty ("uvr_dir", "").toString();
            s.apiKey   = parsed.getProperty ("api_key", "").toString();
        }
        return s;
    }

    bool saveToDisk() const
    {
        const auto file = getSettingsFile();
        file.getParentDirectory().createDirectory();
        auto* obj = new juce::DynamicObject();
        obj->setProperty ("routing", routingCombo.getText());
        obj->setProperty ("provider", providerCombo.getText());
        obj->setProperty ("base_url", baseUrl.getText().trim());
        obj->setProperty ("model", model.getText().trim());
        obj->setProperty ("uvr_dir", uvrDir.getText().trim());
        obj->setProperty ("api_key", apiKey.getText());
        return file.replaceWithText (juce::JSON::toString (juce::var (obj), true));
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

        const auto saved = loadFromDisk();
        routingCombo.setText (saved.routing, juce::dontSendNotification);
        if (routingCombo.getSelectedId() == 0) routingCombo.setSelectedId (1, juce::dontSendNotification);
        providerCombo.setText (saved.provider, juce::dontSendNotification);
        if (providerCombo.getSelectedId() == 0) providerCombo.setSelectedId (2, juce::dontSendNotification);
        baseUrl.setText (saved.baseUrl, juce::dontSendNotification);
        model.setText (saved.model, juce::dontSendNotification);
        uvrDir.setText (saved.uvrDir, juce::dontSendNotification);
        apiKey.setPasswordCharacter ('*');
        apiKey.setText (saved.apiKey, juce::dontSendNotification);

        for (auto* label : { &routingLabel, &providerLabel, &baseUrlLabel,
                             &modelLabel, &uvrLabel, &keyLabel })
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
        addAndMakeVisible (apiKey);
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

        note.setText ("API key is stored only in local OS user config. Never saved in sessions, logs or RPC responses.",
                      juce::dontSendNotification);
        note.setFont (juce::Font (juce::FontOptions (11.0f)));
        addAndMakeVisible (note);
    }

    ~AiBrainSettingsComponent() override
    {
        apiKey.setText (juce::String(), juce::dontSendNotification);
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
        addField (keyLabel, apiKey);
        auto footer = area.removeFromTop (28);
        saveButton.setBounds (footer.removeFromRight (110).reduced (0, 1));
        footer.removeFromRight (8);
        note.setBounds (footer);
    }

    std::function<void()> onApply;

private:
    juce::Label title { {}, "AI Brain Settings" };
    juce::Label routingLabel { {}, "Routing" };
    juce::Label providerLabel { {}, "Provider" };
    juce::Label baseUrlLabel { {}, "Base URL" };
    juce::Label modelLabel { {}, "Model ID" };
    juce::Label uvrLabel { {}, "UVR5 Models" };
    juce::Label keyLabel { {}, "API Key" };
    juce::ComboBox routingCombo, providerCombo;
    juce::TextEditor baseUrl, model, uvrDir, apiKey;
    juce::TextButton browseButton { "..." };
    juce::TextButton saveButton { "Save Settings" };
    std::unique_ptr<juce::FileChooser> dirChooser;
    juce::Label note;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AiBrainSettingsComponent)
};
