#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include "MixdownExporter.h"

#include <functional>
#include <vector>

namespace te = tracktion::engine;

//==============================================================================
// Audacity-style non-destructive waveform editor.
//
// Tracktion plays WaveAudioClips through memory-mapped, time-stretched reads,
// so DSP here never touches the source file: the processed buffer is written to
// a brand-new take .wav and the clip's SourceFileReference is swapped inside an
// UndoManager transaction. Only an EditItemID is retained, never a clip
// pointer, so a reload can never leave this component holding a dead clip.
//==============================================================================
class WaveformEditorComponent : public juce::Component
{
public:
    enum class DspOperation
    {
        normalize,
        reverse,
        fadeIn,
        fadeOut,
        silence,
        denoise
    };

    WaveformEditorComponent();
    ~WaveformEditorComponent() override;

    void setTarget (te::Edit* targetEdit, tracktion::EditItemID clipID);
    void syncFromEdit();

    tracktion::EditItemID getTargetClipID() const noexcept { return targetClipID; }

    // Non-destructive bounce-to-take processor, shared by the UI buttons,
    // DawIpcServer and --smoke-test. The DSP runs on the shared render pool
    // (audit A-m3); `options` carries the progress / cancel / timeout
    // contract, and the clip source swap + UndoManager transaction happen on
    // the message thread only after the pool job succeeds, so a cancelled
    // bounce leaves no partial take and no undo entry. `outErrorMessage`
    // (when non-null) receives a human-readable failure reason for the
    // status path — currently only the C-06 oversize rejection sets it.
    static bool applyBounceToTakeDsp (te::Edit& edit,
                                      tracktion::EditItemID clipID,
                                      DspOperation op,
                                      double normStart,
                                      double normEnd,
                                      const juce::File& takesDirectory,
                                      juce::File* outBouncedFile = nullptr,
                                      const MixdownExporter::RenderOptions& options = {},
                                      juce::String* outErrorMessage = nullptr);

    static juce::File getDefaultTakesDirectory (const juce::File& currentEditFile);

    std::function<void (const juce::String& /*statusMessage*/)> onWaveformBounced;
    std::function<void (int /*trackIndex*/, tracktion::EditItemID /*clipID*/, int /*noteCount*/)> onTranscribedToMidi;
    std::function<void (tracktion::EditItemID /*clipID*/)> onMatchFxRequested;
    std::function<void()> onPopOut;
    void setPopOutButtonVisible (bool visible);
    std::function<juce::File()> getTakesDirectoryCallback;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;
    /** Zooms the visible span around a pixel x position (pinch / magnify gesture path). */
    void zoomAround (int xPixels, float scaleFactor);
    double getViewSpanNorm() const noexcept { return viewEndNorm - viewStartNorm; }

private:
    te::WaveAudioClip* resolveWaveClip() const;
    void reloadWaveformSummary();
    // C-02: rebuilds the footer line from the cached summary fields.
    // Runs on the message thread (callAsync swap-in / clear path);
    // paint() only draws the stored string.
    void rebuildMetaText();
    void triggerOperation (DspOperation op);
    juce::Rectangle<int> getWaveformBounds() const;
    double xToNorm (int x) const;
    int normToX (double norm, const juce::Rectangle<int>& wb) const;

    static constexpr int topBarHeight = 32;

    te::Edit* edit = nullptr;
    tracktion::EditItemID targetClipID;

    juce::File cachedFile;
    double cachedSampleRate = 44100.0;
    juce::int64 cachedTotalSamples = 0;
    int cachedChannels = 0;
    // C-02: footer line, precomputed by rebuildMetaText() — paint()
    // must not build Strings per frame.
    juce::String metaText;

    std::vector<float> peakMinL, peakMaxL;
    std::vector<float> peakMinR, peakMaxR;
    juce::Image spectrogramImage;

    // Generation counter for async waveform summaries (audit A-m3): each
    // `reloadWaveformSummary()` bumps it, and a pool job's result is only
    // swapped in if its generation is still current.
    int summaryGeneration = 0;

    double viewStartNorm = 0.0;
    double viewEndNorm   = 1.0;
    double selStartNorm  = 0.0;
    double selEndNorm    = 1.0;
    double dragAnchorNorm = 0.0;

    juce::Label titleLabel;
    juce::TextButton spectrogramToggle { "Spec" };
    juce::TextButton normalizeButton { "Norm" };
    juce::TextButton reverseButton   { "Rev" };
    juce::TextButton fadeInButton    { "Fade In" };
    juce::TextButton fadeOutButton   { "Fade Out" };
    juce::TextButton silenceButton   { "Silence" };
    juce::TextButton denoiseButton   { "Denoise" };
    juce::TextButton selectAllButton { "All" };
    juce::TextButton toMidiButton    { "To MIDI" };
    juce::TextButton matchFxButton   { "Match FX" };
    juce::TextButton popOutButton    { "Pop" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformEditorComponent)
};
