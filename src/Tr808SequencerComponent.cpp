#include "Tr808SequencerComponent.h"

#include <algorithm>

namespace
{
const juce::Colour panelBg       (0xff13161c);
const juce::Colour panelEdge     (0xff2b313c);
const juce::Colour emerald       (0xff2dff8f);
const juce::Colour mutedText     (0xff8b949e);
const juce::Colour stepRed       (0xffd93829);
const juce::Colour stepOrange    (0xffe87a24);
const juce::Colour stepYellow    (0xffe5c138);
const juce::Colour stepWhite     (0xffe8e4d8);

bool isHeadless()
{
    return juce::JUCEApplicationBase::getCommandLineParameters().contains ("--smoke-test");
}

juce::Colour colourForStep (int step)
{
    if (step < 4)  return stepRed;
    if (step < 8)  return stepOrange;
    if (step < 12) return stepYellow;
    return stepWhite;
}
}

//==============================================================================
// Step pad: one of the 16 illuminated steps for the selected voice.
//==============================================================================
class Tr808SequencerComponent::StepPad : public juce::Component,
                                         public juce::SettableTooltipClient
{
public:
    explicit StepPad (int index) : stepIndex (index)
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Left: toggle step | Shift: accent | Right: cycle velocity");
    }

    ~StepPad() override { onClick = nullptr; }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced (2.0f);
        const auto base = colourForStep (stepIndex);
        const auto body = bounds.withTrimmedTop (11.0f);

        g.setColour (step.active ? base.darker (0.15f) : juce::Colour (0xff1e232c));
        g.fillRoundedRectangle (body, 3.0f);
        g.setColour (step.active ? base : panelEdge);
        g.drawRoundedRectangle (body, 3.0f, 1.0f);

        g.setColour (step.active ? base.brighter (0.25f) : base.withAlpha (0.28f));
        g.fillEllipse (bounds.getCentreX() - 4.0f, 1.0f, 8.0f, 8.0f);

        g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)));
        g.setColour (step.active ? juce::Colours::black.withAlpha (0.85f) : mutedText);
        g.drawText (juce::String (static_cast<int> (step.velocity)),
                    body.reduced (3.0f).removeFromBottom (13.0f),
                    juce::Justification::centred);

        if (step.accent)
        {
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (9.0f, juce::Font::bold)));
            g.drawText ("A", body.reduced (3.0f).removeFromTop (13.0f), juce::Justification::centredLeft);
        }

        if (isPlayhead)
        {
            g.setColour (emerald);
            g.drawRoundedRectangle (bounds, 4.0f, 2.0f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onClick != nullptr)
            onClick (stepIndex, e.mods);
    }

    void setState (const tcs::Tr808Step& newStep)
    {
        step = newStep;
        repaint();
    }

    void setPlayhead (bool playhead)
    {
        if (isPlayhead == playhead)
            return;
        isPlayhead = playhead;
        repaint();
    }

    std::function<void (int, juce::ModifierKeys)> onClick;

private:
    const int stepIndex;
    tcs::Tr808Step step;
    bool isPlayhead = false;
};

//==============================================================================
// Voice pad: selects the edited voice; Shift/right-click toggles its mute.
//==============================================================================
class Tr808SequencerComponent::VoicePad : public juce::Component,
                                          public juce::SettableTooltipClient
{
public:
    VoicePad (int index, juce::String voiceName)
        : voiceIndex (index), name (std::move (voiceName))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Click: select + audition | Shift/right-click: mute");
    }

    ~VoicePad() override { onPress = nullptr; }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (selected ? juce::Colour (0xff2b3344) : juce::Colour (0xff1a1e24));
        g.fillRoundedRectangle (bounds, 3.0f);
        g.setColour (muted ? juce::Colour (0xffef4444) : (selected ? emerald : panelEdge));
        g.drawRoundedRectangle (bounds, 3.0f, selected ? 2.0f : 1.0f);

        g.setColour (muted ? juce::Colour (0xffef4444) : juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        g.drawText (name, bounds.reduced (4.0f), juce::Justification::centred);

        if (muted)
        {
            g.setColour (juce::Colour (0xffef4444));
            g.setFont (juce::Font (juce::FontOptions (8.0f, juce::Font::bold)));
            g.drawText ("M", bounds.reduced (3.0f), juce::Justification::topRight);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (onPress != nullptr)
            onPress (voiceIndex, e.mods);
    }

    void setState (bool isSelected, bool isMuted)
    {
        if (selected == isSelected && muted == isMuted)
            return;
        selected = isSelected;
        muted = isMuted;
        repaint();
    }

    std::function<void (int, juce::ModifierKeys)> onPress;

private:
    const int voiceIndex;
    const juce::String name;
    bool selected = false;
    bool muted = false;
};

//==============================================================================
Tr808SequencerComponent::Tr808SequencerComponent (Tr808DrumPlugin& pluginToControl)
    : plugin (pluginToControl)
{
    setOpaque (true);

    for (int step = 0; step < tcs::Tr808SequencerState::kNumSteps; ++step)
    {
        auto pad = std::make_unique<StepPad> (step);
        pad->onClick = [this] (int stepIndex, juce::ModifierKeys mods)
        {
            auto& state = plugin.getSequencerState();

            if (mods.isShiftDown())
                state.toggleAccent (selectedBank, selectedVoice, stepIndex);
            else if (mods.isPopupMenu())
                state.cycleVelocity (selectedBank, selectedVoice, stepIndex);
            else
                state.toggleStep (selectedBank, selectedVoice, stepIndex);

            pushPatternToPlugin();
            refreshFromPlugin();
        };
        addAndMakeVisible (*pad);
        stepPads[static_cast<size_t> (step)] = std::move (pad);
    }

    for (int voice = 0; voice < tcs::Tr808SequencerState::kNumVoices; ++voice)
    {
        auto pad = std::make_unique<VoicePad> (voice, tcs::Tr808SequencerState::getVoiceName (voice));
        pad->onPress = [this] (int voiceIndex, juce::ModifierKeys mods)
        {
            auto& state = plugin.getSequencerState();

            if (mods.isShiftDown() || mods.isPopupMenu())
            {
                state.setVoiceMuted (selectedBank, voiceIndex, ! state.isVoiceMuted (selectedBank, voiceIndex));
                pushPatternToPlugin();
            }
            else
            {
                selectVoice (voiceIndex);
                plugin.triggerAudition (static_cast<int> (
                    tcs::Tr808SequencerState::kMidiNotes[static_cast<size_t> (voiceIndex)]));
            }

            refreshFromPlugin();
        };
        addAndMakeVisible (*pad);
        voicePads[static_cast<size_t> (voice)] = std::move (pad);
    }

    for (int bank = 0; bank < tcs::Tr808SequencerState::kNumBanks; ++bank)
    {
        auto button = std::make_unique<juce::TextButton> (juce::String::charToString (
            static_cast<juce::juce_wchar> ('A' + bank)));
        button->setClickingTogglesState (false);
        button->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2dff8f));
        button->onClick = [this, bank] { selectBank (bank); };
        addAndMakeVisible (*button);
        bankButtons[static_cast<size_t> (bank)] = std::move (button);
    }

    addAndMakeVisible (seqToggleButton);
    seqToggleButton.onClick = [this]
    {
        plugin.setInternalSequencerEnabled (! plugin.isInternalSequencerEnabled());
        updateTransportButtons();
    };

    addAndMakeVisible (swingLabel);
    swingLabel.setText ("SWING", juce::dontSendNotification);
    swingLabel.setJustificationType (juce::Justification::centredRight);
    swingLabel.setColour (juce::Label::textColourId, mutedText);

    addAndMakeVisible (swingSlider);
    swingSlider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    swingSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 18);
    swingSlider.setRange (0.50, 0.75, 0.01);
    swingSlider.setValue (plugin.getSequencerState().getSwing (selectedBank), juce::dontSendNotification);
    swingSlider.onValueChange = [this]
    {
        plugin.getSequencerState().setSwing (selectedBank, static_cast<float> (swingSlider.getValue()));
        pushPatternToPlugin();
    };

    addAndMakeVisible (presetCombo);
    presetCombo.setTextWhenNothingSelected ("Preset...");
    for (int i = 0; i < tcs::Tr808SequencerState::kNumFactoryPresets; ++i)
        presetCombo.addItem (tcs::Tr808SequencerState::getFactoryPresetName (i), i + 1);
    presetCombo.onChange = [this]
    {
        const int index = presetCombo.getSelectedId() - 1;
        if (index < 0)
            return;
        plugin.getSequencerState().loadFactoryPreset (selectedBank, index);
        pushPatternToPlugin();
        refreshFromPlugin();
    };

    addAndMakeVisible (pulsesCombo);
    for (int pulses = 3; pulses <= 13; ++pulses)
        pulsesCombo.addItem (juce::String (pulses) + " pulses", pulses);
    pulsesCombo.setSelectedId (5, juce::dontSendNotification);

    addAndMakeVisible (euclidButton);
    euclidButton.onClick = [this]
    {
        plugin.getSequencerState().applyEuclidean (selectedBank, selectedVoice, pulsesCombo.getSelectedId());
        pushPatternToPlugin();
        refreshFromPlugin();
    };

    addAndMakeVisible (clearVoiceButton);
    clearVoiceButton.onClick = [this]
    {
        plugin.getSequencerState().clearVoice (selectedBank, selectedVoice);
        pushPatternToPlugin();
        refreshFromPlugin();
    };

    addAndMakeVisible (bakeButton);
    bakeButton.onClick = [this]
    {
        if (auto* track = dynamic_cast<te::AudioTrack*> (plugin.getOwnerTrack()))
        {
            const int notes = plugin.bakeBankToMidiClip (*track, selectedBank, 4);
            updateStatus (notes > 0 ? ("Baked " + juce::String (notes) + " notes")
                                   : juce::String ("Bake failed"));
        }
        else
        {
            updateStatus ("Bake needs the plugin on an audio track");
        }
    };

    addAndMakeVisible (detachButton);
    detachButton.onClick = [this]
    {
        juce::Component::SafePointer<Tr808SequencerComponent> safeThis (this);
        juce::MessageManager::callAsync ([safeThis]
        {
            if (safeThis != nullptr)
                safeThis->detachPanel();
        });
    };

    addAndMakeVisible (statusLabel);
    statusLabel.setColour (juce::Label::textColourId, mutedText);
    statusLabel.setJustificationType (juce::Justification::centredLeft);

    refreshFromPlugin();
    startTimerHz (30);
}

Tr808SequencerComponent::~Tr808SequencerComponent()
{
    stopTimer();
    seqToggleButton.onClick = nullptr;
    euclidButton.onClick = nullptr;
    clearVoiceButton.onClick = nullptr;
    bakeButton.onClick = nullptr;
    detachButton.onClick = nullptr;
    presetCombo.onChange = nullptr;
    swingSlider.onValueChange = nullptr;

    for (auto& button : bankButtons)
        if (button != nullptr)
            button->onClick = nullptr;

    // Tear the floating host down before this component's children die.
    floatingWindow.reset();
    onDetachedChanged = nullptr;
}

void Tr808SequencerComponent::paint (juce::Graphics& g)
{
    g.fillAll (panelBg);

    g.setColour (panelEdge);
    g.drawHorizontalLine (0, 0.0f, static_cast<float> (getWidth()));
    g.setColour (juce::Colour (0xffcbd5e1));
    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    g.drawText ("TR-808 16-STEP SEQUENCER",
                8, 2, getWidth() - 16, 14, juce::Justification::centredLeft);
}

void Tr808SequencerComponent::resized()
{
    auto area = getLocalBounds().reduced (8);
    area.removeFromTop (16);

    auto row1 = area.removeFromTop (26);
    seqToggleButton.setBounds (row1.removeFromLeft (74));
    row1.removeFromLeft (6);

    for (auto& button : bankButtons)
    {
        if (button != nullptr)
        {
            button->setBounds (row1.removeFromLeft (26));
            row1.removeFromLeft (3);
        }
    }

    row1.removeFromLeft (6);
    swingLabel.setBounds (row1.removeFromLeft (44));
    swingSlider.setBounds (row1.removeFromLeft (120));
    row1.removeFromLeft (6);
    presetCombo.setBounds (row1.removeFromLeft (170));
    row1.removeFromLeft (6);
    detachButton.setBounds (row1.removeFromRight (74));

    area.removeFromTop (4);
    auto row2 = area.removeFromTop (26);
    pulsesCombo.setBounds (row2.removeFromLeft (74));
    row2.removeFromLeft (4);
    euclidButton.setBounds (row2.removeFromLeft (96));
    row2.removeFromLeft (4);
    clearVoiceButton.setBounds (row2.removeFromLeft (96));
    row2.removeFromLeft (4);
    bakeButton.setBounds (row2.removeFromLeft (108));
    row2.removeFromLeft (6);
    statusLabel.setBounds (row2);

    area.removeFromTop (6);
    auto voiceRow = area.removeFromTop (30);
    const int voiceGap = 3;
    const int voiceWidth = std::max (24, (voiceRow.getWidth() - voiceGap * 7) / 8);

    for (auto& pad : voicePads)
    {
        if (pad != nullptr)
        {
            pad->setBounds (voiceRow.removeFromLeft (voiceWidth));
            voiceRow.removeFromLeft (voiceGap);
        }
    }

    area.removeFromTop (6);
    auto stepRow = area.removeFromTop (std::max (40, area.getHeight()));
    const int stepGap = 2;
    const int stepWidth = std::max (16, (stepRow.getWidth() - stepGap * 15) / 16);

    for (auto& pad : stepPads)
    {
        if (pad != nullptr)
        {
            pad->setBounds (stepRow.removeFromLeft (stepWidth));
            stepRow.removeFromLeft (stepGap);
        }
    }
}

void Tr808SequencerComponent::timerCallback()
{
    const int playhead = plugin.getCurrentPlayheadStep();

    if (playhead != lastPlayheadStep)
    {
        lastPlayheadStep = playhead;

        for (int step = 0; step < tcs::Tr808SequencerState::kNumSteps; ++step)
            if (stepPads[static_cast<size_t> (step)] != nullptr)
                stepPads[static_cast<size_t> (step)]->setPlayhead (step == playhead);
    }
}

void Tr808SequencerComponent::selectVoice (int voice)
{
    selectedVoice = juce::jlimit (0, tcs::Tr808SequencerState::kNumVoices - 1, voice);
    refreshFromPlugin();
}

void Tr808SequencerComponent::selectBank (int bank)
{
    selectedBank = juce::jlimit (0, tcs::Tr808SequencerState::kNumBanks - 1, bank);
    plugin.setActiveBank (selectedBank);
    refreshFromPlugin();
}

void Tr808SequencerComponent::pushPatternToPlugin()
{
    plugin.persistSequencerState();
}

void Tr808SequencerComponent::refreshFromPlugin()
{
    const auto& state = plugin.getSequencerState();
    selectedBank = juce::jlimit (0, tcs::Tr808SequencerState::kNumBanks - 1, selectedBank);
    selectedVoice = juce::jlimit (0, tcs::Tr808SequencerState::kNumVoices - 1, selectedVoice);

    for (int step = 0; step < tcs::Tr808SequencerState::kNumSteps; ++step)
        if (stepPads[static_cast<size_t> (step)] != nullptr)
            stepPads[static_cast<size_t> (step)]->setState (
                state.getStep (selectedBank, selectedVoice, step));

    for (int voice = 0; voice < tcs::Tr808SequencerState::kNumVoices; ++voice)
        if (voicePads[static_cast<size_t> (voice)] != nullptr)
            voicePads[static_cast<size_t> (voice)]->setState (
                voice == selectedVoice, state.isVoiceMuted (selectedBank, voice));

    swingSlider.setValue (static_cast<double> (state.getSwing (selectedBank)),
                          juce::dontSendNotification);
    updateTransportButtons();
}

void Tr808SequencerComponent::updateTransportButtons()
{
    seqToggleButton.setButtonText (plugin.isInternalSequencerEnabled() ? "SEQ ON" : "SEQ OFF");
    seqToggleButton.setColour (juce::TextButton::buttonColourId,
                               plugin.isInternalSequencerEnabled() ? juce::Colour (0xff14532d)
                                                                   : juce::Colour (0xff1f2937));

    for (int bank = 0; bank < tcs::Tr808SequencerState::kNumBanks; ++bank)
        if (bankButtons[static_cast<size_t> (bank)] != nullptr)
            bankButtons[static_cast<size_t> (bank)]->setColour (
                juce::TextButton::buttonColourId,
                bank == selectedBank ? juce::Colour (0xff1e3a5f) : juce::Colour (0xff1f2937));
}

void Tr808SequencerComponent::updateStatus (const juce::String& message)
{
    statusLabel.setText (message, juce::dontSendNotification);
}

void Tr808SequencerComponent::detachPanel()
{
    if (floatingWindow != nullptr)
        return;

    auto* parent = getParentComponent();
    if (parent == nullptr)
        return;

    editorParent = parent;
    dockedBounds = getBounds();

    floatingWindow = std::make_unique<DetachablePanelWindow> (
        "TR-808 16-Step Sequencer",
        *this,
        [this] { redockPanel(); },
        ! isHeadless(),
        juce::Rectangle<int> (140, 140, 900, 220));

    if (onDetachedChanged != nullptr)
        onDetachedChanged();
}

void Tr808SequencerComponent::redockPanel()
{
    if (floatingWindow == nullptr)
        return;

    if (editorParent != nullptr)
    {
        editorParent->addAndMakeVisible (*this);
        setBounds (dockedBounds);
    }

    floatingWindow.reset();

    if (onDetachedChanged != nullptr)
        onDetachedChanged();
}
