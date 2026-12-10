#pragma once

// WO-040: desktop TR-808 16-step hardware sequencer faceplate.
// Desktop-only (AIDAW target); it hosts the interactive step strip, voice
// pads and pattern utilities for Tr808DrumPlugin. It is safe to embed in the
// plugin editor and to float via WO-039's DetachablePanelWindow.

#include <juce_gui_basics/juce_gui_basics.h>

#include "HardwareRackPlugins.h"
#include "DetachablePanelWindow.h"

#include <array>
#include <functional>
#include <memory>

class Tr808SequencerComponent : public juce::Component,
                                private juce::Timer
{
public:
    explicit Tr808SequencerComponent (Tr808DrumPlugin& pluginToControl);
    ~Tr808SequencerComponent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;

    // Introspection for --smoke-test (headless-safe).
    int getSelectedVoice() const noexcept { return selectedVoice; }
    int getSelectedBank() const noexcept { return selectedBank; }
    bool isDetached() const noexcept { return floatingWindow != nullptr; }
    void detachPanel();
    void redockPanel();
    void refreshFromPlugin();

    std::function<void()> onDetachedChanged;

private:
    class StepPad;
    class VoicePad;

    void timerCallback() override;
    void selectVoice (int voice);
    void selectBank (int bank);
    void pushPatternToPlugin();
    void updateTransportButtons();
    void updateStatus (const juce::String& message);

    Tr808DrumPlugin& plugin;
    int selectedVoice = 0;
    int selectedBank = 0;
    int lastPlayheadStep = -2;

    std::array<std::unique_ptr<StepPad>, tcs::Tr808SequencerState::kNumSteps> stepPads;
    std::array<std::unique_ptr<VoicePad>, tcs::Tr808SequencerState::kNumVoices> voicePads;

    juce::TextButton seqToggleButton { "SEQ OFF" };
    std::array<std::unique_ptr<juce::TextButton>, tcs::Tr808SequencerState::kNumBanks> bankButtons;
    juce::Label swingLabel;
    juce::Slider swingSlider;
    juce::ComboBox presetCombo;
    juce::ComboBox pulsesCombo;
    juce::TextButton euclidButton { "EUCLID FILL" };
    juce::TextButton clearVoiceButton { "CLEAR VOICE" };
    juce::TextButton bakeButton { "BAKE TO MIDI" };
    juce::TextButton detachButton { "DETACH" };
    juce::Label statusLabel;

    std::unique_ptr<DetachablePanelWindow> floatingWindow;
    juce::Component::SafePointer<juce::Component> editorParent;
    juce::Rectangle<int> dockedBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tr808SequencerComponent)
};
