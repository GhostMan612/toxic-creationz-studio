#pragma once

// WP-02: owns the transport display controls (BPM slider + bar/beat readout)
// and the message-thread sync from the Edit transport.

#include <juce_gui_basics/juce_gui_basics.h>

class MainComponent;

class TransportController
{
public:
    explicit TransportController (MainComponent& ownerComponent);
    ~TransportController();

    juce::Slider& getBpmSlider() noexcept { return bpmSlider; }
    juce::Label& getPositionLabel() noexcept { return transportPosLabel; }

    /** Mirrors click/loop/count-in/record toggle state and the position readout. */
    void syncFromEdit();
    void updatePositionReadout();

    void setDisplayedBpm (double bpm) { bpmSlider.setValue (bpm, juce::dontSendNotification); }
    double getDisplayedBpm() const noexcept { return bpmSlider.getValue(); }

private:
    MainComponent& owner;
    juce::Slider bpmSlider;
    juce::Label transportPosLabel { {}, "Bar 1.1" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TransportController)
};
