#include "StepSequencerComponent.h"

StepSequencerComponent::StepSequencerComponent()
{
    setOpaque (true);
    titleLabel.setFont (juce::Font (juce::FontOptions (12.0f).withStyle ("Bold")));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xfffbbf24));
    addAndMakeVisible (titleLabel);

    addAndMakeVisible (trackCombo);
    swingLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
    addAndMakeVisible (swingLabel);
    swingSlider.setRange (0.0, 0.65, 0.05);
    swingSlider.setValue (0.15, juce::dontSendNotification);
    addAndMakeVisible (swingSlider);

    // Classic 4-on-floor + offbeat hats starter pattern
    for (int s = 0; s < numSteps; ++s)
    {
        if (s % 4 == 0) velocities[0][static_cast<size_t> (s)] = 112;
        if (s == 4 || s == 12) velocities[1][static_cast<size_t> (s)] = 104;
        if (s % 2 == 0) velocities[2][static_cast<size_t> (s)] = 88;
        if (s == 14) velocities[3][static_cast<size_t> (s)] = 92;
    }

    clearButton.onClick = [this]
    {
        for (auto& r : velocities)
            r.fill (0);
        repaint();
    };
    addAndMakeVisible (clearButton);

    writeButton.onClick = [this]
    {
        if (onAction == nullptr)
            return;
        auto* params = new juce::DynamicObject();
        params->setProperty ("track_index", std::max (0, trackCombo.getSelectedItemIndex()));
        params->setProperty ("swing", swingSlider.getValue());
        params->setProperty ("bars", 1);

        juce::Array<juce::var> rowsArr;
        for (int r = 0; r < numRows; ++r)
        {
            auto* rowObj = new juce::DynamicObject();
            rowObj->setProperty ("pitch", kRowPitches[r]);
            juce::Array<juce::var> stepArr;
            for (int s = 0; s < numSteps; ++s)
                stepArr.add (velocities[static_cast<size_t> (r)][static_cast<size_t> (s)]);
            rowObj->setProperty ("steps", juce::var (stepArr));
            rowsArr.add (juce::var (rowObj));
        }
        params->setProperty ("rows", juce::var (rowsArr));
        onAction ("midi.write_step_pattern", juce::JSON::toString (juce::var (params), true));
    };
    addAndMakeVisible (writeButton);
}

StepSequencerComponent::~StepSequencerComponent()
{
    clearButton.onClick = nullptr;
    writeButton.onClick = nullptr;
    onAction = nullptr;
}

void StepSequencerComponent::setEdit (te::Edit* newEdit)
{
    edit = newEdit;
    syncFromEdit();
}

void StepSequencerComponent::syncFromEdit()
{
    trackCombo.clear (juce::dontSendNotification);
    if (edit == nullptr)
        return;
    auto tracks = te::getAudioTracks (*edit);
    for (int i = 0; i < tracks.size(); ++i)
        trackCombo.addItem (juce::String (i + 1) + ". " + tracks[i]->getName(), i + 1);
    if (! tracks.isEmpty())
        trackCombo.setSelectedId (1, juce::dontSendNotification);
}

juce::Rectangle<int> StepSequencerComponent::getCellBounds (int row, int step) const
{
    const int topY = 34;
    const int labelW = 64;
    const int gridW = std::max (160, getWidth() - labelW - 14);
    const int gridH = std::max (72, getHeight() - topY - 8);
    const int cw = std::max (12, gridW / numSteps);
    const int ch = std::max (12, gridH / numRows);
    return { labelW + step * cw + 2, topY + row * ch + 2, cw - 4, ch - 4 };
}

void StepSequencerComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff12151c));
    g.setColour (juce::Colour (0xff243041));
    g.drawRect (getLocalBounds(), 1);

    const int topY = 34;
    const int gridH = std::max (72, getHeight() - topY - 8);
    const int ch = std::max (12, gridH / numRows);

    g.setFont (juce::Font (juce::FontOptions (11.0f).withStyle ("Bold")));
    for (int r = 0; r < numRows; ++r)
    {
        g.setColour (juce::Colour (0xffcbd5e1));
        g.drawText (kRowNames[r], 6, topY + r * ch, 54, ch, juce::Justification::centredRight);

        for (int s = 0; s < numSteps; ++s)
        {
            const auto cell = getCellBounds (r, s);
            const int vel = velocities[static_cast<size_t> (r)][static_cast<size_t> (s)];
            const bool groupA = ((s / 4) % 2 == 0);
            if (vel > 0)
                g.setColour (vel >= 115 ? juce::Colour (0xfff43f5e) : juce::Colour (0xfffbbf24));
            else
                g.setColour (groupA ? juce::Colour (0xff202634) : juce::Colour (0xff2a3242));
            g.fillRoundedRectangle (cell.toFloat(), 3.0f);
            g.setColour (juce::Colour (0xff0f172a));
            g.drawRoundedRectangle (cell.toFloat(), 3.0f, 1.0f);
        }
    }
}

void StepSequencerComponent::resized()
{
    auto topBar = getLocalBounds().reduced (6).removeFromTop (24);
    titleLabel.setBounds (topBar.removeFromLeft (136));
    trackCombo.setBounds (topBar.removeFromLeft (140));
    topBar.removeFromLeft (6);
    swingLabel.setBounds (topBar.removeFromLeft (44));
    swingSlider.setBounds (topBar.removeFromLeft (120));
    topBar.removeFromLeft (6);
    clearButton.setBounds (topBar.removeFromLeft (56));
    topBar.removeFromLeft (6);
    writeButton.setBounds (topBar.removeFromLeft (96));
}

void StepSequencerComponent::mouseDown (const juce::MouseEvent& e)
{
    for (int r = 0; r < numRows; ++r)
    {
        for (int s = 0; s < numSteps; ++s)
        {
            if (getCellBounds (r, s).contains (e.getPosition()))
            {
                auto& v = velocities[static_cast<size_t> (r)][static_cast<size_t> (s)];
                if (v > 0)
                    v = 0;
                else
                    v = e.mods.isShiftDown() ? 122 : 98;
                repaint();
                return;
            }
        }
    }
}
