#pragma once

// WO-037: FL-style 6-row x 16-step hardware drum sequencer dock writing cleanly
// into te::MidiClip sequences through midi.write_step_pattern.

#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include <array>
#include <functional>

namespace te = tracktion::engine;

class StepSequencerComponent : public juce::Component
{
public:
    static constexpr int numRows = 6;
    static constexpr int numSteps = 16;

    StepSequencerComponent();
    ~StepSequencerComponent() override;

    void setEdit (te::Edit* newEdit);
    void syncFromEdit();

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;

    std::function<void (const juce::String& /*method*/, const juce::String& /*paramsJson*/)> onAction;

private:
    static inline const int kRowPitches[numRows] { 36, 38, 42, 46, 45, 48 };
    static inline const char* kRowNames[numRows] { "Kick", "Snare", "CHat", "OHat", "LoTom", "MidTom" };

    juce::Rectangle<int> getCellBounds (int row, int step) const;

    te::Edit* edit = nullptr;
    std::array<std::array<int, numSteps>, numRows> velocities {};

    juce::Label titleLabel { {}, "16-STEP SEQUENCER" };
    juce::ComboBox trackCombo;
    juce::Label swingLabel { {}, "Swing" };
    juce::Slider swingSlider { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::TextButton clearButton { "Clear" };
    juce::TextButton writeButton { "Write to Clip" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StepSequencerComponent)
};
