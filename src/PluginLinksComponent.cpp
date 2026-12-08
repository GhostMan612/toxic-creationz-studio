#include "PluginLinksComponent.h"

#include "StudioLookAndFeel.h"

namespace
{
// Links only — no plugin binaries are bundled or distributed by TCS.
// Licence labels are SPDX ids, kept in sync with docs/PLUGIN_LINKS.md
// and the README.md Free Plugins table (see mcp/test_plugin_links_parity.py).
const std::array<PluginLinksComponent::Entry, 8> entries { {
    { "Surge XT 1.3.4", "Full hybrid synth, 2,800+ patches", "GPL-3.0-only",
      "https://surge-synthesizer.github.io/", true },
    { "Vital", "Modern wavetable synth, spectral warping", "GPL-3.0-only",
      "https://vital.audio/", true },
    { "Dexed", "Yamaha DX7 FM emulation, loads DX7 sysex", "GPL-3.0-only",
      "https://asb2m10.github.io/dexed/", true },
    { "OB-Xd", "Oberheim-style analog poly synth", "GPL-3.0-only",
      "https://www.discodsp.com/obxd/", true },
    { "Helm", "Clean poly synth, light on CPU", "GPL-3.0-only",
      "https://tytel.org/helm/", true },
    { "Odin 2", "24-voice wavetable/FM/subtractive", "GPL-3.0-only",
      "https://www.thewavewarden.com/odin2", true },
    { "ChowKick", "Open-source kick synth (ChowDSP family)", "BSD-3-Clause",
      "https://github.com/Chowdhury-DSP/ChowKick", true },
    { "TAL-NoiseMaker", "Free workhorse synth", "Freeware (not open source)",
      "https://tal-software.com/products/tal-noisemaker", false }
} };

constexpr int rowHeight = 40;
constexpr int listTop = 26;
}

const std::array<PluginLinksComponent::Entry, 8>& PluginLinksComponent::getEntries()
{
    return entries;
}

PluginLinksComponent::PluginLinksComponent()
{
    for (size_t i = 0; i < getButtons.size(); ++i)
    {
        auto& button = getButtons[i];
        button.setButtonText ("Get it");
        button.onClick = [i]
        {
            juce::URL (entries[i].url).launchInDefaultBrowser();
        };
        addAndMakeVisible (button);
    }
    rescanButton.onClick = [this] { if (onRescan) onRescan(); };
    addAndMakeVisible (rescanButton);
    footnote.setFont (juce::Font (juce::FontOptions (11.0f)));
    footnote.setColour (juce::Label::textColourId, juce::Colour (0xff8a94a6));
    addAndMakeVisible (footnote);
}

PluginLinksComponent::~PluginLinksComponent()
{
    for (auto& button : getButtons)
        button.onClick = nullptr;
    rescanButton.onClick = nullptr;
    onRescan = nullptr;
}

void PluginLinksComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff11151c));
    g.setColour (juce::Colour (0xff202936));
    g.fillRect (0, 0, getWidth(), 30);
    g.setFont (juce::Font (juce::FontOptions (15.0f).withStyle ("Bold")));
    g.setColour (juce::Colour (0xffe8edf5));
    g.drawText ("Get More Plugins", 12, 4, getWidth() - 24, 22, juce::Justification::left);
    g.setFont (juce::Font (juce::FontOptions (11.0f)));
    g.setColour (juce::Colour (0xff8a94a6));
    g.drawText ("Curated free & open-source VST3 links", 12, 30, getWidth() - 24, 18,
                juce::Justification::left);

    for (size_t i = 0; i < entries.size(); ++i)
    {
        const int y = listTop + 22 + static_cast<int> (i) * rowHeight;
        if (i % 2 == 0)
        {
            g.setColour (juce::Colour (0xff171d26));
            g.fillRect (8, y, getWidth() - 16, rowHeight - 2);
        }
        g.setColour (juce::Colour (0xffe8edf5));
        g.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
        g.drawText (entries[i].name, 16, y + 3, 150, 18, juce::Justification::left);
        g.setColour (juce::Colour (0xffa6b2c4));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText (entries[i].description, 16, y + 22, 320, 16, juce::Justification::left);

        g.setColour (entries[i].openSource ? juce::Colour (0xff2f8f6b) : juce::Colour (0xff9a6a2f));
        g.fillRoundedRectangle (static_cast<float> (getWidth() - 328), static_cast<float> (y + 5),
                                170.0f, 18.0f, 4.0f);
        g.setColour (juce::Colours::white);
        g.drawText (entries[i].license, getWidth() - 328, y + 5, 170, 18,
                    juce::Justification::centred);
    }
}

void PluginLinksComponent::resized()
{
    const int bottom = getHeight() - 44;
    for (size_t i = 0; i < getButtons.size(); ++i)
    {
        const int y = listTop + 22 + static_cast<int> (i) * rowHeight + 6;
        if (y + 26 <= bottom)
            getButtons[i].setBounds (getWidth() - 148, y, 130, 26);
        else
            getButtons[i].setBounds (0, 0, 0, 0);
    }
    rescanButton.setBounds (12, getHeight() - 38, 130, 28);
    footnote.setBounds (150, getHeight() - 38, getWidth() - 160, 28);
}

bool PluginLinksComponent::areAllButtonsVisible() const noexcept
{
    for (const auto& button : getButtons)
        if (button.getWidth() <= 0 || button.getHeight() <= 0)
            return false;
    return true;
}
