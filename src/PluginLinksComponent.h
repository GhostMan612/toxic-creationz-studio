#pragma once

// WO-031: desktop-only "Get More Plugins" panel. Curated links only; the app
// never downloads, runs installers or contacts the network on its own.

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

class PluginLinksComponent : public juce::Component
{
public:
    struct Entry
    {
        const char* name;
        const char* description;
        const char* license;
        const char* url;
        bool openSource;
    };

    PluginLinksComponent();
    ~PluginLinksComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool areAllButtonsVisible() const noexcept;

    static const std::array<Entry, 8>& getEntries();

    std::function<void()> onRescan;

private:
    juce::TextButton rescanButton { "Rescan VST3" };
    std::array<juce::TextButton, 8> getButtons;
    juce::Label footnote { {}, "Links open only on tap, in your own browser. No downloads, no installers, no tracking." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginLinksComponent)
};
