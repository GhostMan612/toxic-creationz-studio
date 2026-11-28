#pragma once

// WO-032: lightweight AI Brain settings dialog. Non-secret settings are shown
// here; the API key is masked and NEVER copied into te::Edit, RPC state or logs.

#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <functional>

class AiBrainSettingsComponent : public juce::Component
{
public:
    AiBrainSettingsComponent()
    {
        title.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
        addAndMakeVisible (title);

        routingCombo.addItem ("hybrid", 1);
        routingCombo.addItem ("cloud_primary", 2);
        routingCombo.addItem ("local_only", 3);
        routingCombo.setSelectedId (1);
        providerCombo.addItem ("ollama", 1);
        providerCombo.addItem ("openrouter", 2);
        providerCombo.addItem ("opencode", 3);
        providerCombo.addItem ("custom", 4);
        providerCombo.setSelectedId (2);
        routingLabel.setText ("Routing", juce::dontSendNotification);
        providerLabel.setText ("Provider", juce::dontSendNotification);
        baseUrlLabel.setText ("Base URL", juce::dontSendNotification);
        modelLabel.setText ("Model ID", juce::dontSendNotification);
        uvrLabel.setText ("UVR5 Models", juce::dontSendNotification);
        keyLabel.setText ("API Key", juce::dontSendNotification);
        apiKey.setPasswordCharacter ('*');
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
        addAndMakeVisible (apiKey);
        note.setText ("API key is stored only in local OS user config. Never saved in sessions, logs or RPC responses.",
                      juce::dontSendNotification);
        note.setFont (juce::Font (juce::FontOptions (11.0f)));
        addAndMakeVisible (note);
    }

    ~AiBrainSettingsComponent() override
    {
        apiKey.setText (juce::String(), juce::dontSendNotification);
        onApply = nullptr;
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (12);
        title.setBounds (area.removeFromTop (26));
        area.removeFromTop (6);
        const auto addField = [this, &area] (juce::Label& label, juce::Component& control)
        {
            label.setBounds (area.removeFromLeft (86));
            control.setBounds (area.removeFromLeft (std::max (80, area.getWidth() - 40)).reduced (0, 2));
            area.removeFromTop (34);
        };
        addField (routingLabel, routingCombo);
        addField (providerLabel, providerCombo);
        addField (baseUrlLabel, baseUrl);
        addField (modelLabel, model);
        addField (uvrLabel, uvrDir);
        addField (keyLabel, apiKey);
        note.setBounds (area.removeFromTop (30));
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
    juce::Label note;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AiBrainSettingsComponent)
};
