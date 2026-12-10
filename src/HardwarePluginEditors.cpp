#include "HardwarePluginEditors.h"

#include "HardwareRackPlugins.h"
#include "PluginPresetManager.h"
#include "SidechainCompressorPlugin.h"
#include "VocalChannelPlugin.h"
#include "VocalPitchTunerPlugins.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace
{
const juce::Colour chassis (0xff111317);
const juce::Colour bezel (0xff1a1e24);
const juce::Colour edge (0xff2b313c);
const juce::Colour emerald (0xff2dff8f);
const juce::Colour amber (0xffffb020);
const juce::Colour crimson (0xffff3b5c);
const juce::Colour silkscreen (0xffe6edf3);
const juce::Colour muted (0xff8b949e);
}

HardwareEditorBase::HardwareEditorBase (te::Plugin& targetPlugin, juce::String faceplateTitle,
                                        juce::Colour accent, int width, int height)
    : plugin (targetPlugin),
      title (std::move (faceplateTitle)),
      accentColour (accent),
      panelWidth (width), panelHeight (height)
{
    // N-02: upper-case once here; paint() draws the stored strings.
    titleUpper = title.toUpperCase();
    footerText = "TOXIC CREATIONZ STUDIO  /  " + titleUpper;
    setOpaque (true);
    titleLabel.setText (title, juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, accentColour);
    addAndMakeVisible (titleLabel);

    presetCombo.setTextWhenNothingSelected ("Presets...");
    for (const auto& name : PluginPresetManager::getFactoryPresetNames (plugin))
        presetCombo.addItem (name, presetCombo.getNumItems() + 1);
    for (const auto& userFile : PluginPresetManager::listUserPresetFiles (plugin))
        presetCombo.addItem ("User: " + userFile.getFileNameWithoutExtension(), presetCombo.getNumItems() + 1);
    presetCombo.onChange = [this]
    {
        const auto chosen = presetCombo.getText();
        if (chosen.startsWith ("User: "))
        {
            const auto name = chosen.fromFirstOccurrenceOf ("User: ", false, false);
            for (const auto& f : PluginPresetManager::listUserPresetFiles (plugin))
                if (f.getFileNameWithoutExtension() == name)
                {
                    PluginPresetManager::loadPresetFromFile (plugin, f);
                    break;
                }
        }
        else if (chosen.isNotEmpty())
        {
            PluginPresetManager::applyFactoryPreset (plugin, chosen);
        }
    };
    addAndMakeVisible (presetCombo);

    savePresetButton.onClick = [this]
    {
        const auto dir = PluginPresetManager::getUserPresetsDirectory (plugin.getPluginType());
        dir.createDirectory();
        presetChooser = std::make_unique<juce::FileChooser> ("Save Hardware Preset", dir.getNonexistentChildFile ("Preset", ".trkpreset", false), "*.trkpreset");
        auto safe = juce::Component::SafePointer<HardwareEditorBase> (this);
        presetChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
            [safe] (const juce::FileChooser& fc)
            {
                if (safe == nullptr) return;
                auto f = fc.getResult();
                if (f != juce::File())
                {
                    if (! f.hasFileExtension (".trkpreset"))
                        f = f.withFileExtension (".trkpreset");
                    if (PluginPresetManager::savePresetToFile (safe->plugin, f))
                        safe->presetCombo.addItem ("User: " + f.getFileNameWithoutExtension(),
                                                   safe->presetCombo.getNumItems() + 1);
                }
            });
    };
    addAndMakeVisible (savePresetButton);

    startTimerHz (30);
    setSize (width, height);
}

HardwareEditorBase::~HardwareEditorBase()
{
    stopTimer();
    presetCombo.onChange = nullptr;
    savePresetButton.onClick = nullptr;
    presetChooser.reset();
    for (auto& knob : knobs)
        if (knob.slider != nullptr) knob.slider->onValueChange = nullptr;
    for (auto& pad : pads)
        if (pad != nullptr) pad->onClick = nullptr;
}

void HardwareEditorBase::addKnob (const juce::String& paramId, const juce::String& caption,
                                  int x, int y, int size)
{
    auto p = plugin.getAutomatableParameterByID (paramId);
    if (p == nullptr)
        return;

    auto slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag,
                                                  juce::Slider::NoTextBox);
    const auto range = p->getValueRange();
    slider->setRange (range.getStart(), range.getEnd(),
                      juce::jmax (0.01, range.getLength() / 200.0));
    slider->setValue (p->getCurrentValue(), juce::dontSendNotification);
    slider->setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                 juce::MathConstants<float>::pi * 2.75f, true);
    slider->setColour (juce::Slider::trackColourId, accentColour);
    slider->setColour (juce::Slider::thumbColourId, silkscreen);
    slider->setBounds (x, y, size, size);
    slider->onValueChange = [s = slider.get(), param = p]()
    {
        param->setParameter (static_cast<float> (s->getValue()), juce::sendNotification);
    };
    addAndMakeVisible (slider.get());

    auto label = std::make_unique<juce::Label>();
    label->setText (caption, juce::dontSendNotification);
    label->setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
    label->setColour (juce::Label::textColourId, muted);
    label->setJustificationType (juce::Justification::centred);
    label->setBounds (x - 8, y + size + 2, size + 16, 18);
    addAndMakeVisible (label.get());

    knobs.push_back ({ std::move (slider), std::move (label), p });
}

juce::TextButton& HardwareEditorBase::addPad (const juce::String& name, int x, int y,
                                              int w, int h, juce::Colour colour,
                                              std::function<void()> action)
{
    auto pad = std::make_unique<juce::TextButton> (name);
    pad->setBounds (x, y, w, h);
    pad->setColour (juce::TextButton::buttonColourId, colour.withAlpha (0.65f));
    pad->setColour (juce::TextButton::buttonOnColourId, colour);
    pad->setClickingTogglesState (false);
    pad->onClick = std::move (action);
    auto& ref = *pad;
    addAndMakeVisible (pad.get());
    pads.push_back (std::move (pad));
    return ref;
}

void HardwareEditorBase::addMeterLabel (const juce::String& prefix, int x, int y, int w)
{
    auto label = std::make_unique<juce::Label>();
    label->setText (prefix, juce::dontSendNotification);
    label->setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
    label->setColour (juce::Label::textColourId, emerald);
    label->setBounds (x, y, w, 20);
    addAndMakeVisible (label.get());
    meterLabels.push_back (std::move (label));
}

void HardwareEditorBase::setSectionDividers (const std::vector<juce::Colour>& colours)
{
    dividerColours = colours;
}

int HardwareEditorBase::countUnboundSliders() const noexcept
{
    int unbound = 0;
    for (const auto& knob : knobs)
        if (knob.slider == nullptr || knob.parameter == nullptr)
            ++unbound;
    return unbound;
}

void HardwareEditorBase::drawSilkscreen (juce::Graphics& g, const juce::String& text,
                                         juce::Rectangle<float> area, juce::Colour colour) const
{
    // N-02: no toUpperCase() here — callers pass already-upper-case text
    // (faceplate titles are upper-cased once in the ctor; the TR-808
    // column labels are cached upper-case in Tr808Editor).
    g.setColour (colour);
    g.setFont (juce::Font (juce::FontOptions (10.0f).withStyle ("Bold")));
    g.drawText (text, area, juce::Justification::centred, false);
}

void HardwareEditorBase::drawSectionBlock (juce::Graphics& g, juce::Rectangle<float> area,
                                           juce::Colour colour) const
{
    g.setColour (colour.withAlpha (0.45f));
    g.fillRoundedRectangle (area, 3.0f);
}

void HardwareEditorBase::drawRackEars (juce::Graphics& g) const
{
    for (float cx : { 12.0f, static_cast<float> (getWidth()) - 12.0f })
    {
        g.setColour (edge);
        g.fillEllipse (cx - 5.0f, 10.0f, 10.0f, 10.0f);
        g.setColour (chassis);
        g.fillEllipse (cx - 3.0f, 12.0f, 6.0f, 6.0f);
    }
}

void HardwareEditorBase::drawDummyCap (juce::Graphics& g, juce::Rectangle<float> area,
                                       const juce::String& label) const
{
    g.setColour (bezel);
    g.fillRoundedRectangle (area, 4.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (area, 4.0f, 1.0f);
    drawSilkscreen (g, label, area, muted);
}

void HardwareEditorBase::drawStepLed (juce::Graphics& g, juce::Rectangle<float> area, bool lit) const
{
    if (lit)
    {
        g.setColour (accentColour.withAlpha (0.30f));
        g.fillEllipse (area.expanded (4.0f));
    }
    g.setColour (lit ? accentColour : edge);
    g.fillEllipse (area);
}

void HardwareEditorBase::paint (juce::Graphics& g)
{
    g.fillAll (chassis);
    g.setColour (bezel);
    g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 6.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 6.0f, 1.0f);

    g.setColour (accentColour.withAlpha (0.18f));
    g.fillRect (0, 0, getWidth(), 2);

    int x = 0;
    for (const auto& colour : dividerColours)
    {
        const int width = juce::jmax (4, getWidth() / juce::jmax (1, static_cast<int> (dividerColours.size())));
        g.setColour (colour.withAlpha (0.8f));
        g.fillRect (x, 28, width, 3);
        x += width;
    }

    g.setColour (muted);
    g.setFont (juce::Font (juce::FontOptions (9.0f)));
    g.drawText (footerText,
                4, getHeight() - 16, getWidth() - 8, 12, juce::Justification::centredLeft, false);
}

void HardwareEditorBase::resized()
{
    titleLabel.setBounds (10, 4, juce::jmax (120, getWidth() - 280), 22);
    presetCombo.setBounds (getWidth() - 262, 4, 188, 20);
    savePresetButton.setBounds (getWidth() - 68, 4, 58, 20);
}

void HardwareEditorBase::timerCallback()
{
    for (auto& knob : knobs)
    {
        if (knob.slider == nullptr || knob.parameter == nullptr || knob.slider->isMouseButtonDown())
            continue;
        const double current = knob.parameter->getCurrentValue();
        if (std::abs (knob.slider->getValue() - current) > 1.0e-5)
            knob.slider->setValue (current, juce::dontSendNotification);
    }
    updateMeters();
    const auto& transport = plugin.edit.getTransport();
    const double beats = plugin.edit.tempoSequence.toBeats (transport.getPosition()).inBeats();
    syncPlayhead (beats, transport.isPlaying());
    // N-01: the base timer no longer repaints unconditionally. Each
    // faceplate reports whether a displayed value moved since the last
    // paint; an idle editor (transport stopped, meters at rest) issues
    // no repaint at all. Child controls (knobs, buttons, labels) repaint
    // themselves.
    if (needsRepaint())
        repaint();
}

//------------------------------------------------------------------------------
Tr808Editor::Tr808Editor (te::Plugin& p)
    : HardwareEditorBase (p, "TR-808 DRUM SYNTH", crimson, 880, 360)
{
    // N-02: upper-case the constant column labels once; paint() draws
    // the cached strings (drawSilkscreen no longer upper-cases).
    const char* columns[11] = {
        "AC", "BD", "SD", "LT/LC", "MT/MC", "HT/HC",
        "RS/CL", "CP/MA", "CB", "CY", "OH/CH"
    };
    for (int i = 0; i < 11; ++i)
        columnsUpper[i] = juce::String (columns[i]).toUpperCase();
    setSectionDividers ({ crimson, juce::Colour (0xffff8000), amber, juce::Colour (0xffd4d4d4), silkscreen });
    addKnob ("kickDecay", "KICK DEC", 20, 52, 66);
    addKnob ("kickTone", "KICK TONE", 96, 52, 66);
    addKnob ("snareSnappy", "SNARE", 172, 52, 66);
    addKnob ("hatDecay", "HAT DEC", 248, 52, 66);
    addKnob ("accent", "ACCENT", 324, 52, 66);
    addKnob ("kickLevel", "BD LEVEL", 20, 122, 66);
    addKnob ("snareLevel", "SD LEVEL", 96, 122, 66);
    addKnob ("lowTomLevel", "LT LEVEL", 172, 122, 66);
    addKnob ("midTomLevel", "MT LEVEL", 248, 122, 66);
    addKnob ("hatLevel", "CH/OH LEVEL", 324, 122, 66);

    // WO-040 voice order: BD, SD, LT, MT, HT, RS, CP, CH (OH stays MIDI 46).
    const int padNotes[8] = { 36, 38, 41, 45, 48, 37, 39, 42 };
    const char* names[8] = { "KICK", "SNARE", "LT", "MT", "HT", "RIM", "CLAP", "CH" };
    for (int i = 0; i < 8; ++i)
    {
        addPad (names[i], 20 + i * 102, 172, 92, 56,
                i < 2 ? crimson : (i < 5 ? amber : (i < 7 ? juce::Colour (0xffff8000) : silkscreen)),
                [this, note = padNotes[i]]()
                {
                    if (auto* drum = dynamic_cast<Tr808DrumPlugin*> (&plugin))
                        drum->triggerAudition (note);
                });
    }

    if (auto* drum = dynamic_cast<Tr808DrumPlugin*> (&plugin))
    {
        sequencer = std::make_unique<Tr808SequencerComponent> (*drum);
        addAndMakeVisible (*sequencer);
        panelHeight = 570;
        setSize (panelWidth, panelHeight);
    }
}

Tr808Editor::~Tr808Editor()
{
    sequencer.reset();
}

void Tr808Editor::resized()
{
    HardwareEditorBase::resized();

    if (sequencer != nullptr)
        sequencer->setBounds (20, 332, juce::jmax (320, getWidth() - 40),
                             juce::jmax (180, getHeight() - 344));
}

void Tr808Editor::updateMeters()
{
    // Trigger pads flash via their own button state; no meter telemetry needed.
}

void Tr808Editor::syncFromPlayheadBeats (double beats, bool isPlaying)
{
    syncPlayhead (beats, isPlaying);
}

void Tr808Editor::syncPlayhead (double beats, bool isPlaying)
{
    const int next = isPlaying ? (static_cast<int> (beats * 4.0) % 16 + 16) % 16 : -1;
    if (next != activeStep)
        activeStep = next;
    // N-01: no repaint() here — the base timer repaints when
    // needsRepaint() sees the step change.
}

bool Tr808Editor::needsRepaint()
{
    if (activeStep == lastPaintedStep)
        return false;
    lastPaintedStep = activeStep;
    return true;
}

void Tr808Editor::paint (juce::Graphics& g)
{
    HardwareEditorBase::paint (g);
    drawRackEars (g);
    const float columnWidth = static_cast<float> (getWidth() - 40) / 11.0f;
    for (int i = 0; i < 11; ++i)
    {
        const auto area = juce::Rectangle<float> (20.0f + columnWidth * static_cast<float> (i),
                                                  28.0f, columnWidth - 4.0f, 20.0f);
        const bool active = i == 1 || i == 2 || i == 3 || i == 4 || i == 10;
        if (active)
            drawSectionBlock (g, area, i < 4 ? crimson : amber);
        else
            drawDummyCap (g, area, columnsUpper[i]);
        drawSilkscreen (g, columnsUpper[i], area, active ? juce::Colour (0xffffffff) : muted);
    }

    const float stepWidth = static_cast<float> (getWidth() - 40) / 16.0f;
    for (int step = 0; step < 16; ++step)
    {
        const auto colour = step < 4 ? crimson : step < 8 ? juce::Colour (0xffff8000)
                          : step < 12 ? amber : juce::Colour (0xffd4d4d4);
        const auto area = juce::Rectangle<float> (
            20.0f + stepWidth * static_cast<float> (step), 252.0f, stepWidth - 3.0f, 18.0f);
        drawSectionBlock (g, area, colour);
        drawStepLed (g, area.withSizeKeepingCentre (10.0f, 10.0f), step == activeStep);
    }
}

//------------------------------------------------------------------------------
VintageSamplerEditor::VintageSamplerEditor (te::Plugin& p)
    : HardwareEditorBase (p, "SP-1200 VINTAGE SAMPLER", amber, 720, 400)
{
    setSectionDividers ({ amber, silkscreen, muted });
    addKnob ("bitDepth", "BIT DEPTH", 20, 52, 68);
    addKnob ("targetRate", "SAMPLE RATE", 104, 52, 68);
    addKnob ("filterCutoff", "RECON LPF", 188, 52, 68);
    addKnob ("cvPitchDepth", "CV PITCH", 272, 52, 68);
    addKnob ("gain", "GAIN", 356, 52, 68);

    addAndMakeVisible (loadButton);
    loadButton.setButtonText ("+ Load WAV...");
    loadButton.setBounds (460, 56, 160, 30);
    loadButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff3a3220));
    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Load sampler WAV", juce::File {}, "*.wav");
        auto safe = juce::Component::SafePointer<VintageSamplerEditor> (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode
                              | juce::FileBrowserComponent::canSelectFiles,
                              [safe] (const juce::FileChooser& c)
        {
            if (safe == nullptr) return;
            const auto file = c.getResult();
            if (file.existsAsFile())
                if (auto* sampler = dynamic_cast<VintageSamplerPlugin*> (&safe->plugin))
                    sampler->loadSampleFromFile (file);
        });
    };

    addAndMakeVisible (resetButton);
    resetButton.setButtonText ("Reset Chord Stab");
    resetButton.setBounds (460, 92, 160, 30);
    resetButton.onClick = [this]
    {
        if (auto* sampler = dynamic_cast<VintageSamplerPlugin*> (&plugin))
            sampler->resetToStarterStab();
    };

    addAndMakeVisible (sampleLabel);
    sampleLabel.setBounds (460, 130, 160, 36);
    sampleLabel.setFont (juce::Font (juce::FontOptions (10.0f)));
    sampleLabel.setColour (juce::Label::textColourId, silkscreen);

    for (int i = 0; i < 16; ++i)
    {
        const int note = 48 + i;
        juce::String label = juce::String (note);
        addPad (label, 20 + (i % 4) * 110, 172 + (i / 4) * 44, 100, 36,
                amber.withAlpha (i % 5 == 0 ? 0.75f : 0.45f),
                [this, note]()
                {
                    if (auto* sampler = dynamic_cast<VintageSamplerPlugin*> (&plugin))
                        sampler->triggerAudition (note);
                });
    }
}

VintageSamplerEditor::~VintageSamplerEditor()
{
    loadButton.onClick = nullptr;
    resetButton.onClick = nullptr;
    chooser.reset();
}

void VintageSamplerEditor::paint (juce::Graphics& g)
{
    HardwareEditorBase::paint (g);
    auto* sampler = dynamic_cast<VintageSamplerPlugin*> (&plugin);
    if (sampler == nullptr)
        return;

    const auto bounds = juce::Rectangle<float> (460.0f, 168.0f, 160.0f, 92.0f);
    g.setColour (juce::Colour (0xff0b0e13));
    g.fillRoundedRectangle (bounds, 3.0f);

    // A-M1: paint() runs on the message thread, as do the Load WAV / Reset
    // paths, so they serialize naturally — the plain buffer reference is
    // safe here; only the audio thread needs the suspend protocol.
    const auto& buffer = sampler->getSampleBufferForPreview();
    if (buffer.getNumSamples() <= 0)
        return;

    g.setColour (emerald.withAlpha (0.85f));
    const float midY = bounds.getCentreY();
    const int step = juce::jmax (1, buffer.getNumSamples() / 160);
    for (int x = 0; x < 160; ++x)
    {
        const int sampleIndex = juce::jmin (buffer.getNumSamples() - 1, x * step);
        const float v = buffer.getSample (0, sampleIndex);
        const float y = midY - v * 36.0f;
        g.drawLine (bounds.getX() + static_cast<float> (x), midY,
                    bounds.getX() + static_cast<float> (x), y, 1.0f);
    }
}

void VintageSamplerEditor::updateMeters()
{
    if (auto* sampler = dynamic_cast<VintageSamplerPlugin*> (&plugin))
        sampleLabel.setText (sampler->getLoadedSampleName(), juce::dontSendNotification);
}

bool VintageSamplerEditor::needsRepaint()
{
    // N-01: the waveform preview only changes when the sample buffer
    // does (Load / Reset). Compare a cheap fingerprint; idle editors
    // do not repaint.
    auto* sampler = dynamic_cast<VintageSamplerPlugin*> (&plugin);
    if (sampler == nullptr)
        return false;
    const auto& buffer = sampler->getSampleBufferForPreview();
    const int numSamples = buffer.getNumSamples();
    const float probe0 = numSamples > 0 ? buffer.getSample (0, 0) : 0.0f;
    const float probeMid = numSamples > 0 ? buffer.getSample (0, numSamples / 2) : 0.0f;
    // N-01: compare probe bit patterns, not floats — -Werror=float-equal
    // (GCC/Clang) forbids == on floats. Bit-identical means unchanged;
    // the only divergence from == is -0.0f vs 0.0f, which costs at most
    // one extra repaint, never a missed one.
    if (numSamples == lastPaintedNumSamples
        && std::bit_cast<std::uint32_t> (probe0) == std::bit_cast<std::uint32_t> (lastPaintedProbe0)
        && std::bit_cast<std::uint32_t> (probeMid) == std::bit_cast<std::uint32_t> (lastPaintedProbeMid))
        return false;
    lastPaintedNumSamples = numSamples;
    lastPaintedProbe0 = probe0;
    lastPaintedProbeMid = probeMid;
    return true;
}

//------------------------------------------------------------------------------
AnalogTapeEditor::AnalogTapeEditor (te::Plugin& p)
    : HardwareEditorBase (p, "ANALOG TAPE DECK", amber, 640, 320)
{
    setSectionDividers ({ amber, amber.brighter (0.3f), muted });
    addKnob ("drive", "DRIVE", 20, 52, 74);
    addKnob ("wow", "WOW", 110, 52, 74);
    addKnob ("flutter", "FLUTTER", 200, 52, 74);
    addKnob ("bias", "BIAS", 290, 52, 74);
    addKnob ("mix", "MIX", 380, 52, 74);
    addMeterLabel ("VU", 478, 56, 140);
}

void AnalogTapeEditor::paint (juce::Graphics& g)
{
    HardwareEditorBase::paint (g);
    const auto drawNeedle = [&] (juce::Rectangle<float> area, float db, const char* label)
    {
        g.setColour (juce::Colour (0xff0b0e13));
        g.fillRoundedRectangle (area, 3.0f);
        g.setColour (muted);
        g.setFont (juce::Font (juce::FontOptions (9.0f)));
        g.drawText (label, area, juce::Justification::centredTop, false);
        const float norm = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        const float angle = juce::MathConstants<float>::pi * (0.75f + 1.5f * norm);
        const auto centre = area.getCentre();
        g.setColour (amber);
        g.drawLine (centre.x, centre.y,
                    centre.x + std::cos (angle) * area.getWidth() * 0.42f,
                    centre.y + std::sin (angle) * area.getHeight() * 0.72f, 2.0f);
    };
    drawNeedle (juce::Rectangle<float> (470.0f, 96.0f, 150.0f, 84.0f), leftNeedle, "L");
    drawNeedle (juce::Rectangle<float> (470.0f, 190.0f, 150.0f, 84.0f), rightNeedle, "R");

    for (float cx : { 90.0f, 280.0f })
    {
        const auto hub = juce::Rectangle<float> (cx - 52.0f, 150.0f, 104.0f, 104.0f);
        g.setColour (bezel);
        g.fillEllipse (hub);
        g.setColour (edge);
        g.drawEllipse (hub, 2.0f);
        for (int spoke = 0; spoke < 3; ++spoke)
        {
            const float angle = reelAngle + static_cast<float> (spoke)
                              * juce::MathConstants<float>::twoPi / 3.0f;
            g.drawLine (hub.getCentreX(), hub.getCentreY(),
                        hub.getCentreX() + std::cos (angle) * 44.0f,
                        hub.getCentreY() + std::sin (angle) * 44.0f, 3.0f);
        }
    }
}

void AnalogTapeEditor::syncFromPlayheadBeats (double beats, bool isPlaying)
{
    syncPlayhead (beats, isPlaying);
}

void AnalogTapeEditor::syncPlayhead (double beats, bool isPlaying)
{
    if (isPlaying)
    {
        const float twoPi = juce::MathConstants<float>::twoPi;
        reelAngle = std::fmod (static_cast<float> (beats) * 0.35f, twoPi);
    }
    // N-01: no repaint() here — the base timer repaints when
    // needsRepaint() sees a needle or reel move.
}

bool AnalogTapeEditor::needsRepaint()
{
    // 0.05 dB needle epsilon and ~0.06 deg reel epsilon: below the
    // smallest visible needle step at this faceplate size.
    const bool changed = std::abs (leftNeedle - lastPaintedLeftNeedle) > 0.05f
                      || std::abs (rightNeedle - lastPaintedRightNeedle) > 0.05f
                      || std::abs (reelAngle - lastPaintedReelAngle) > 0.001f;
    if (! changed)
        return false;
    lastPaintedLeftNeedle = leftNeedle;
    lastPaintedRightNeedle = rightNeedle;
    lastPaintedReelAngle = reelAngle;
    return true;
}

void AnalogTapeEditor::updateMeters()
{
    if (auto* tape = dynamic_cast<AnalogTapePlugin*> (&plugin))
    {
        // M-02 + M-03: one-pole EMA (0.82/0.18 per 30 Hz tick) applied
        // UI-side to each channel's own atomic — the fake-stereo
        // "R = L - 0.5 dB" is gone. The label shows the smoothed value,
        // matching the needles.
        constexpr float keep = 0.82f;
        constexpr float take = 0.18f;
        leftNeedle  = keep * leftNeedle  + take * tape->currentLevelDbL.load();
        rightNeedle = keep * rightNeedle + take * tape->currentLevelDbR.load();
        if (! meterLabels.empty())
            meterLabels[0]->setText ("VU " + juce::String (leftNeedle, 1) + " dB",
                                     juce::dontSendNotification);
    }
}

//------------------------------------------------------------------------------
SidechainCompEditor::SidechainCompEditor (te::Plugin& p)
    : HardwareEditorBase (p, "SIDECHAIN BUS COMPRESSOR", emerald, 640, 320)
{
    setSectionDividers ({ emerald, amber, crimson });
    addKnob ("thresholdDb", "THRESH", 20, 52, 74);
    addKnob ("ratio", "RATIO", 110, 52, 74);
    addKnob ("attackMs", "ATTACK", 200, 52, 74);
    addKnob ("releaseMs", "RELEASE", 290, 52, 74);
    addKnob ("makeupDb", "MAKEUP", 380, 52, 74);
    addKnob ("mix", "MIX", 470, 52, 74);
    addMeterLabel ("GR", 20, 172, 200);
}

void SidechainCompEditor::paint (juce::Graphics& g)
{
    HardwareEditorBase::paint (g);
    const auto bar = juce::Rectangle<float> (20.0f, 200.0f, 500.0f, 26.0f);
    g.setColour (juce::Colour (0xff0b0e13));
    g.fillRoundedRectangle (bar, 3.0f);
    const float norm = juce::jlimit (0.0f, 1.0f, std::abs (reductionDb) / 24.0f);
    for (int led = 0; led < 20; ++led)
    {
        const auto r = juce::Rectangle<float> (bar.getX() + 3.0f + static_cast<float> (led) * 24.0f,
                                               bar.getY() + 4.0f, 20.0f, bar.getHeight() - 8.0f);
        const bool lit = static_cast<float> (led) / 20.0f < norm;
        g.setColour (lit ? (led > 16 ? crimson : (led > 12 ? amber : emerald))
                         : juce::Colour (0xff26303a));
        g.fillRoundedRectangle (r, 2.0f);
    }
}

void SidechainCompEditor::updateMeters()
{
    if (auto* comp = dynamic_cast<SidechainCompressorPlugin*> (&plugin))
    {
        // M-02: one-pole EMA (0.82/0.18 per 30 Hz tick) applied UI-side;
        // the audio-thread atomic is read raw and never written here.
        // The label shows the smoothed value, matching the bar.
        reductionDb = 0.82f * reductionDb + 0.18f * comp->currentGainReductionDb.load();
        if (! meterLabels.empty())
            meterLabels[0]->setText ("GR " + juce::String (reductionDb, 1) + " dB",
                                     juce::dontSendNotification);
    }
}

bool SidechainCompEditor::needsRepaint()
{
    if (std::abs (reductionDb - lastPaintedReductionDb) <= 0.05f)
        return false;
    lastPaintedReductionDb = reductionDb;
    return true;
}

//------------------------------------------------------------------------------
VocalChannelEditor::VocalChannelEditor (te::Plugin& p)
    : HardwareEditorBase (p, "VOICE BOOTH STRIP", emerald, 640, 320)
{
    setSectionDividers ({ emerald, amber, crimson, silkscreen });
    addKnob ("hpfHz", "HPF", 20, 52, 68);
    addKnob ("gateThresholdDb", "GATE", 104, 52, 68);
    addKnob ("breathFloorDb", "BREATH", 188, 52, 68);
    addKnob ("deEssFreqHz", "DE-ESS FREQ", 272, 52, 68);
    addKnob ("deEssAmount", "DE-ESS AMT", 356, 52, 68);
    addKnob ("ceilingDb", "CEILING", 440, 52, 68);
    addKnob ("outputGainDb", "OUTPUT", 524, 52, 68);
    addMeterLabel ("LIMITER GR", 20, 168, 280);
}

void VocalChannelEditor::paint (juce::Graphics& g)
{
    HardwareEditorBase::paint (g);
    auto bar = juce::Rectangle<float> (300.0f, 198.0f, 320.0f, 22.0f);
    g.setColour (juce::Colour (0xff0b0e13));
    g.fillRoundedRectangle (bar, 3.0f);
    const float norm = juce::jlimit (0.0f, 1.0f, limiterGrDb / 12.0f);
    g.setColour (norm > 0.7f ? crimson : (norm > 0.3f ? amber : emerald));
    g.fillRoundedRectangle (bar.removeFromLeft (bar.getWidth() * norm), 3.0f);
}

void VocalChannelEditor::updateMeters()
{
    if (auto* vocal = dynamic_cast<VocalChannelPlugin*> (&plugin))
    {
        // M-02: one-pole EMA (0.82/0.18 per 30 Hz tick) applied UI-side.
        // The label shows the smoothed value, matching the bar.
        limiterGrDb = 0.82f * limiterGrDb + 0.18f * vocal->currentLimiterGrDb.load();
        if (! meterLabels.empty())
            meterLabels[0]->setText ("LIMITER GR " + juce::String (limiterGrDb, 1) + " dB",
                                     juce::dontSendNotification);
    }
}

bool VocalChannelEditor::needsRepaint()
{
    if (std::abs (limiterGrDb - lastPaintedLimiterGrDb) <= 0.05f)
        return false;
    lastPaintedLimiterGrDb = limiterGrDb;
    return true;
}

//------------------------------------------------------------------------------
AutoPitchTunerEditor::AutoPitchTunerEditor (te::Plugin& p)
    : HardwareEditorBase (p, "AUTO-PITCH TUNER", emerald, 640, 320)
{
    setSectionDividers ({ emerald, amber, silkscreen });
    addKnob ("key",         "KEY",    20, 52, 74);
    addKnob ("scale",       "SCALE", 112, 52, 74);
    addKnob ("retuneSpeed", "SPEED", 204, 52, 74);
    addKnob ("humanize",    "HUMAN", 296, 52, 74);
    addKnob ("mix",         "MIX",   388, 52, 74);
    addMeterLabel ("PITCH", 20, 170, 360);
}

void AutoPitchTunerEditor::paint (juce::Graphics& g)
{
    HardwareEditorBase::paint (g);

    const auto tunerRect = juce::Rectangle<float> (478.0f, 54.0f, 142.0f, 166.0f);
    g.setColour (juce::Colour (0xff0b0e13));
    g.fillRoundedRectangle (tunerRect, 6.0f);
    g.setColour (edge);
    g.drawRoundedRectangle (tunerRect, 6.0f, 1.2f);

    // Note badge + Hz readout (N-02: preformatted in updateMeters();
    // paint() only draws the stored strings).
    g.setColour (std::abs (centsError) < 10.0f ? emerald : amber);
    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText (detectedHz > 20.0f ? tunerNoteName : "--",
                tunerRect.withHeight (52.0f).translated (0.0f, 8.0f).toNearestInt(),
                juce::Justification::centred);

    g.setColour (muted);
    g.setFont (juce::Font (juce::FontOptions (11.5f)));
    g.drawText (detectedHz > 20.0f ? tunerReadout : "Waiting for pitch...",
                tunerRect.withTrimmedTop (56.0f).withHeight (22.0f).toNearestInt(),
                juce::Justification::centred);

    // Pivot needle arc (-50 .. +50 cents)
    const auto cx = tunerRect.getCentreX();
    const auto cy = tunerRect.getBottom() - 18.0f;
    const float r = 46.0f;
    g.setColour (juce::Colour (0xff26303a));
    for (int t = -2; t <= 2; ++t)
    {
        const float a = static_cast<float> (t) * 0.38f - juce::MathConstants<float>::halfPi;
        g.drawLine (cx + std::cos (a) * (r - 8.0f), cy + std::sin (a) * (r - 8.0f),
                    cx + std::cos (a) * r, cy + std::sin (a) * r, 1.4f);
    }
    const float normCents = juce::jlimit (-1.0f, 1.0f, centsError / 50.0f);
    const float needleAngle = normCents * 0.76f - juce::MathConstants<float>::halfPi;
    g.setColour (std::abs (centsError) < 8.0f ? emerald : crimson);
    g.drawLine (cx, cy, cx + std::cos (needleAngle) * (r - 2.0f), cy + std::sin (needleAngle) * (r - 2.0f), 2.4f);
    g.fillEllipse (cx - 4.0f, cy - 4.0f, 8.0f, 8.0f);
}

void AutoPitchTunerEditor::updateMeters()
{
    if (auto* tuner = dynamic_cast<AutoPitchPlugin*> (&plugin))
    {
        detectedHz = tuner->detectedHz.load();
        nearestMidi = tuner->nearestMidi.load();
        centsError = tuner->centsError.load();
        // N-02: format once here, on the timer side; paint() draws the
        // stored strings. The tuner is excluded from M-02 smoothing —
        // smoothing Hz/cents would misreport pitch.
        tunerNoteName = juce::MidiMessage::getMidiNoteName (nearestMidi, true, true, 4);
        tunerReadout = juce::String (detectedHz, 1) + " Hz ("
                     + (centsError >= 0.0f ? "+" : "") + juce::String (centsError, 1) + " ct)";
        if (! meterLabels.empty())
        {
            meterLabels[0]->setText (detectedHz > 20.0f
                                         ? ("PITCH " + tunerNoteName + " | " + tunerReadout)
                                         : "PITCH --",
                                     juce::dontSendNotification);
        }
        // N-01: no repaint() here — the base timer repaints when
        // needsRepaint() sees a pitch change.
    }
}

bool AutoPitchTunerEditor::needsRepaint()
{
    const bool changed = std::abs (detectedHz - lastPaintedHz) > 0.05f
                      || nearestMidi != lastPaintedMidi
                      || std::abs (centsError - lastPaintedCents) > 0.05f;
    if (! changed)
        return false;
    lastPaintedHz = detectedHz;
    lastPaintedMidi = nearestMidi;
    lastPaintedCents = centsError;
    return true;
}

//------------------------------------------------------------------------------
std::unique_ptr<te::Plugin::EditorComponent> createCustomEditorForPlugin (te::Plugin& plugin)
{
    if (dynamic_cast<Tr808DrumPlugin*> (&plugin) != nullptr)
        return std::make_unique<Tr808Editor> (plugin);
    if (dynamic_cast<VintageSamplerPlugin*> (&plugin) != nullptr)
        return std::make_unique<VintageSamplerEditor> (plugin);
    if (dynamic_cast<AnalogTapePlugin*> (&plugin) != nullptr)
        return std::make_unique<AnalogTapeEditor> (plugin);
    if (dynamic_cast<SidechainCompressorPlugin*> (&plugin) != nullptr)
        return std::make_unique<SidechainCompEditor> (plugin);
    if (dynamic_cast<VocalChannelPlugin*> (&plugin) != nullptr)
        return std::make_unique<VocalChannelEditor> (plugin);
    if (dynamic_cast<AutoPitchPlugin*> (&plugin) != nullptr)
        return std::make_unique<AutoPitchTunerEditor> (plugin);
    return {};
}
