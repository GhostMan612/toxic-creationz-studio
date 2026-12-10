#pragma once

// Desktop-only boutique hardware faceplates for the five signature native
// modules. NEVER include this header from tcs_core / tcs_core_isolation.

#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include "Tr808SequencerComponent.h"

#include <functional>
#include <memory>
#include <vector>

namespace te = tracktion::engine;

/** Returns a bespoke editor for the five native modules, or nullptr. */
std::unique_ptr<te::Plugin::EditorComponent> createCustomEditorForPlugin (te::Plugin& plugin);

class HardwareEditorBase : public te::Plugin::EditorComponent,
                           private juce::Timer
{
public:
    HardwareEditorBase (te::Plugin& targetPlugin, juce::String faceplateTitle,
                        juce::Colour accent, int width, int height);
    ~HardwareEditorBase() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool allowWindowResizing() override { return true; }
    juce::ComponentBoundsConstrainer* getBoundsConstrainer() override { return nullptr; }

    int countUnboundSliders() const noexcept;

protected:
    struct KnobControl
    {
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Label> label;
        te::AutomatableParameter::Ptr parameter;
    };

    void addKnob (const juce::String& paramId, const juce::String& caption,
                  int x, int y, int size);
    juce::TextButton& addPad (const juce::String& name, int x, int y, int w, int h,
                              juce::Colour colour, std::function<void()> action);
    void addMeterLabel (const juce::String& prefix, int x, int y, int w);
    void setSectionDividers (const std::vector<juce::Colour>& colours);

    void drawSilkscreen (juce::Graphics& g, const juce::String& text,
                         juce::Rectangle<float> area, juce::Colour colour) const;
    void drawSectionBlock (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour) const;
    void drawRackEars (juce::Graphics& g) const;
    void drawDummyCap (juce::Graphics& g, juce::Rectangle<float> area, const juce::String& label) const;
    void drawStepLed (juce::Graphics& g, juce::Rectangle<float> area, bool lit) const;

    virtual void updateMeters() {}
    virtual void syncPlayhead (double beats, bool isPlaying) { juce::ignoreUnused (beats, isPlaying); }

    // N-01: the 30 Hz base timer repaints only when a subclass reports a
    // visible change. Default is true (repaint every tick) so an editor
    // that does not track its displayed state keeps the old behaviour;
    // each faceplate below overrides this by comparing its displayed
    // values against the last-painted snapshot.
    virtual bool needsRepaint() { return true; }

    te::Plugin& plugin;
    juce::String title;
    // N-02: precomputed once in the ctor — paint() must never call
    // toUpperCase() or format strings per frame.
    juce::String titleUpper;
    juce::String footerText;
    juce::Colour accentColour;
    std::vector<KnobControl> knobs;
    std::vector<std::unique_ptr<juce::TextButton>> pads;
    std::vector<std::unique_ptr<juce::Label>> meterLabels;
    std::vector<juce::Colour> dividerColours;
    juce::Label titleLabel;
    juce::ComboBox presetCombo;
    juce::TextButton savePresetButton { "Save" };
    std::unique_ptr<juce::FileChooser> presetChooser;
    int panelWidth = 640, panelHeight = 320;

private:
    void timerCallback() override;
};

class Tr808Editor : public HardwareEditorBase
{
public:
    explicit Tr808Editor (te::Plugin& p);
    ~Tr808Editor() override;
    void resized() override;
    void syncFromPlayheadBeats (double beats, bool isPlaying);
    int getActiveStep() const noexcept { return activeStep; }
    Tr808SequencerComponent* getSequencerComponent() const noexcept { return sequencer.get(); }
private:
    void updateMeters() override;
    void syncPlayhead (double beats, bool isPlaying) override;
    void paint (juce::Graphics& g) override;
    bool needsRepaint() override;
    int activeStep = -1;
    int lastPaintedStep = -2;
    // N-02: upper-cased column labels, computed once in the ctor.
    juce::String columnsUpper[11];
    std::unique_ptr<Tr808SequencerComponent> sequencer;
};

class VintageSamplerEditor : public HardwareEditorBase
{
public:
    explicit VintageSamplerEditor (te::Plugin& p);
    ~VintageSamplerEditor() override;
    void paint (juce::Graphics& g) override;
private:
    void updateMeters() override;
    bool needsRepaint() override;
    juce::TextButton loadButton;
    juce::TextButton resetButton;
    juce::Label sampleLabel;
    std::unique_ptr<juce::FileChooser> chooser;
    // N-01: fingerprint of the preview buffer last painted (length +
    // two probe samples). A load/reset that changes the buffer repaints;
    // an idle editor does not.
    int lastPaintedNumSamples = -1;
    float lastPaintedProbe0 = 0.0f, lastPaintedProbeMid = 0.0f;
};

class AnalogTapeEditor : public HardwareEditorBase
{
public:
    explicit AnalogTapeEditor (te::Plugin& p);
    void paint (juce::Graphics& g) override;
    void syncFromPlayheadBeats (double beats, bool isPlaying);
    float getReelAngle() const noexcept { return reelAngle; }
private:
    void updateMeters() override;
    void syncPlayhead (double beats, bool isPlaying) override;
    bool needsRepaint() override;
    // M-02: UI-side one-pole smoothed needle values (corrected EMA
    // weights, 0.82/0.18 per 30 Hz tick, tau ~= 168 ms). The audio-thread
    // atomics are read raw and never written from the UI.
    float leftNeedle = -60.0f, rightNeedle = -60.0f;
    float lastPaintedLeftNeedle = -60.0f, lastPaintedRightNeedle = -60.0f;
    float reelAngle = 0.0f;
    float lastPaintedReelAngle = 0.0f;
};

class SidechainCompEditor : public HardwareEditorBase
{
public:
    explicit SidechainCompEditor (te::Plugin& p);
    void paint (juce::Graphics& g) override;
private:
    void updateMeters() override;
    bool needsRepaint() override;
    // M-02: UI-side one-pole smoothed GR (0.82/0.18 per 30 Hz tick).
    // The label shows the smoothed value, matching the bar.
    float reductionDb = 0.0f;
    float lastPaintedReductionDb = 0.0f;
};

class VocalChannelEditor : public HardwareEditorBase
{
public:
    explicit VocalChannelEditor (te::Plugin& p);
    void paint (juce::Graphics& g) override;
private:
    void updateMeters() override;
    bool needsRepaint() override;
    // M-02: UI-side one-pole smoothed limiter GR (0.82/0.18 per 30 Hz
    // tick). The label shows the smoothed value, matching the bar.
    float limiterGrDb = 0.0f;
    float lastPaintedLimiterGrDb = 0.0f;
};

class AutoPitchTunerEditor : public HardwareEditorBase
{
public:
    explicit AutoPitchTunerEditor (te::Plugin& p);
    void paint (juce::Graphics& g) override;
private:
    void updateMeters() override;
    bool needsRepaint() override;
    float detectedHz = 0.0f;
    int nearestMidi = 69;
    float centsError = 0.0f;
    // N-02: preformatted in updateMeters(); paint() only draws them.
    juce::String tunerNoteName { "--" };
    juce::String tunerReadout;
    float lastPaintedHz = -1.0f;
    int lastPaintedMidi = -1;
    float lastPaintedCents = 0.0f;
};
