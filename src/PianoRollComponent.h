#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include <functional>
#include <vector>

namespace te = tracktion::engine;

class PianoRollComponent : public juce::Component
{
public:
    PianoRollComponent();
    ~PianoRollComponent() override;

    void setTarget (te::Edit* targetEdit, tracktion::EditItemID clipID);
    void setSnapDivision (double beatsPerStep); // 0.25 == 1/16th note
    double getSnapDivision() const noexcept { return snapBeats; }

    void setPixelsPerBeat (float newPixelsPerBeat);
    float getPixelsPerBeat() const noexcept { return pixelsPerBeat; }
    void zoomIn();
    void zoomOut();
    /** Zooms around a pixel x position (pinch / magnify gesture path). */
    void zoomAround (int xPixels, float scaleFactor);
    double getHorizontalScrollBeats() const noexcept { return horizontalScrollBeats; }
    bool handleKeyPress (const juce::KeyPress& key);

    std::function<void()> onSequenceChanged;
    std::function<void (int /*midiNote*/, bool /*noteOn*/)> onAuditionNote;
    std::function<void()> onPopOut;
    void setPopOutButtonVisible (bool visible);

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;

private:
    enum class DragMode
    {
        none,
        moveNote,
        resizeNote,
        lasso,
        editVelocity
    };

    te::MidiClip* resolveClip() const;
    te::MidiNote* resolveActiveNote (te::MidiList& seq) const;
    bool isNoteSelected (const juce::ValueTree& state) const;
    double snapBeat (double rawBeat) const;
    int getPitchAtY (int y) const;
    double getBeatAtX (int x) const;
    juce::Rectangle<int> getNoteRect (const te::MidiNote& note) const;
    static bool isBlackKey (int midiPitch);
    static juce::String getNoteLabel (int midiPitch);
    static std::vector<int> getChordIntervals (int chordId);

    static constexpr int topBarHeight       = 30;
    static constexpr int velocityLaneHeight = 42;
    static constexpr int pianoKeyWidth      = 58;
    static constexpr int minPitch           = 24;  // C1
    static constexpr int maxPitch           = 96;  // C7
    static constexpr int visibleRowCount    = 36;  // 3 octaves visible with vertical scroll

    int getHighestVisiblePitch() const noexcept
    {
        return std::min (maxPitch, lowestVisiblePitch + visibleRowCount - 1);
    }

    int lowestVisiblePitch = 42; // F#2..F6 default window

    te::Edit* edit = nullptr;
    tracktion::EditItemID targetClipID;

    float pixelsPerBeat = 76.0f;
    double horizontalScrollBeats = 0.0;

    double snapBeats = 0.25;          // 1/16th default
    double lastNoteLengthBeats = 0.5; // FL-style remembered note length

    DragMode dragMode = DragMode::none;
    // MidiNote has no EditItemID; its ValueTree identity is stable across the
    // lazy startBeat re-sort, so it is used as the drag token.
    juce::ValueTree activeNoteState;
    std::vector<juce::ValueTree> selectedNoteStates;
    juce::Point<int> lassoAnchor;
    juce::Rectangle<int> lassoRect;
    int auditioningPitch = -1;
    double dragStartBeatOffset = 0.0;
    double initialNoteStartBeat = 0.0;
    double initialNoteLengthBeats = 0.5;

    juce::ComboBox snapSelector;
    juce::ComboBox chordSelector;
    juce::ToggleButton ghostToggle { "Ghost" };
    juce::Label headerLabel;
    juce::TextButton popOutButton { "Pop" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PianoRollComponent)
};
