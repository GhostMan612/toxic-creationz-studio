#include "TransportController.h"

#include "MainComponent.h"

TransportController::TransportController (MainComponent& ownerComponent)
    : owner (ownerComponent)
{
    bpmSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
    bpmSlider.setRange (40.0, 240.0, 1.0);
    bpmSlider.setValue (124.0, juce::dontSendNotification);
    bpmSlider.onValueChange = [this]
    {
        if (owner.edit != nullptr)
            owner.edit->tempoSequence.getTempo (0)->setBpm (bpmSlider.getValue());
    };

    transportPosLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    transportPosLabel.setColour (juce::Label::textColourId, juce::Colour (0xff38bdf8));
    transportPosLabel.setJustificationType (juce::Justification::centred);
}

TransportController::~TransportController()
{
    bpmSlider.onValueChange = nullptr;
}

void TransportController::syncFromEdit()
{
    if (owner.edit == nullptr)
        return;

    owner.clickToggleButton.setToggleState (owner.edit->clickTrackEnabled.get(), juce::dontSendNotification);
    owner.loopToggleButton.setToggleState (owner.edit->getTransport().looping.get(), juce::dontSendNotification);
    owner.countInButton.setToggleState (RecordingManager::getCountInBars (*owner.edit) > 0, juce::dontSendNotification);
    owner.recordButton.setToggleState (owner.recordingManager.isRecording(), juce::dontSendNotification);
    updatePositionReadout();
}

void TransportController::updatePositionReadout()
{
    if (owner.edit == nullptr)
        return;

    const auto bb = owner.edit->tempoSequence.toBarsAndBeats (owner.edit->getTransport().getPosition());
    const juce::String posText = "Bar " + juce::String (bb.bars + 1) + "." + juce::String (bb.getWholeBeats() + 1);

    if (transportPosLabel.getText() != posText)
        transportPosLabel.setText (posText, juce::dontSendNotification);
}
