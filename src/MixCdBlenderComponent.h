#pragma once

// WO-035: Lightweight desktop dock for queuing WAV tracks and triggering a
// seamless Camelot-ordered Mix-CD crossfade blend via JSON-RPC.

#include <juce_gui_basics/juce_gui_basics.h>
#include "MixCdBlender.h"

#include <functional>
#include <memory>
#include <vector>

class MixCdBlenderComponent : public juce::Component
{
public:
    MixCdBlenderComponent();
    ~MixCdBlenderComponent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    void setStatus (const juce::String& text) { statusLabel.setText (text, juce::dontSendNotification); }

    std::function<void (const juce::String& /*method*/, const juce::String& /*paramsJson*/)> onAction;

private:
    struct QueuedTrack
    {
        juce::File file;
        double bpm = 124.0;
        juce::String keyName { "C" };
        bool isMajor = false;
    };

    void updateTrackListDisplay();

    std::vector<QueuedTrack> playlist;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::Label titleLabel { {}, "SEAMLESS MIX-CD BLEND DECK" };
    juce::TextButton addWavsButton { "+ Add WAVs..." };
    juce::TextButton clearButton { "Clear" };
    juce::ToggleButton harmonicToggle { "Harmonic Auto-Order" };
    juce::Label crossfadeLabel { {}, "Crossfade (s)" };
    juce::Slider crossfadeSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::TextButton renderButton { "Render Seamless Mix CD..." };
    juce::TextEditor trackListView;
    juce::Label statusLabel { {}, "Queue 2+ WAV tracks to blend seamlessly with Camelot ordering." };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixCdBlenderComponent)
};
