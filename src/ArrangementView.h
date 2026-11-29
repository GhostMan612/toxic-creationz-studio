#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include "RecordingManager.h"
#include "AutomationManager.h"

#include <array>
#include <functional>
#include <map>

namespace te = tracktion::engine;

class ArrangementView : public juce::Component,
                        public juce::FileDragAndDropTarget
{
public:
    ArrangementView();

    void setEdit (te::Edit* newEdit);
    void setRecordingManager (RecordingManager* manager);
    void setSelectedClipID (tracktion::EditItemID clipID);
    tracktion::EditItemID getSelectedClipID() const noexcept { return selectedClipID; }
    bool handleKeyPress (const juce::KeyPress& key);
    bool splitSelectedClipAtPlayhead();
    bool duplicateSelectedClip();
    bool deleteSelectedClip();

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void scrollToTrack (int trackIndex);
    int getVerticalScrollOffsetPx() const noexcept { return verticalScrollOffsetPx; }

    void setPixelsPerBeat (float newPixelsPerBeat);
    float getPixelsPerBeat() const noexcept { return pixelsPerBeat; }
    void zoomIn();
    void zoomOut();

    void setAutomationOverlayEnabled (bool enabled);
    bool isAutomationOverlayEnabled() const noexcept { return automationOverlayEnabled; }
    void setAutomationParamName (const juce::String& paramName);
    juce::String getAutomationParamName() const { return automationParamName; }

    te::MidiClip* resolveSelectedClip() const;

    std::function<void (tracktion::EditItemID)> onClipSelected;
    std::function<void()> onLoopChanged;
    std::function<void()> onTrackArmChanged;
    std::function<void (const juce::String& /*status*/)> onTimelineMutated;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

private:
    static constexpr int headerWidth    = 190;
    static constexpr int rulerHeight    = 28;
    static constexpr int trackHeight    = 56;

    int getTotalBars() const;
    int getTrackIndexAtY (int y) const;
    int getMaxVerticalScrollPx() const;
    void clampVerticalScroll();
    int getTrackTopY (int trackIdx) const noexcept { return rulerHeight + trackIdx * trackHeight - verticalScrollOffsetPx; }
    void ensureTrackVisible (int trackIdx);
    double getBeatAtX (int x) const;
    int getXForBeat (double beat) const;
    int getYForAutomationValue (float domainValue, int trackIdx) const;
    float getAutomationValueAtY (int y, int trackIdx) const;

    enum class ClipDragMode
    {
        none,
        moveClip,
        trimLeft,
        trimRight,
        fadeIn,
        fadeOut
    };

    struct WaveformSummary
    {
        juce::int64 modTimeMs = 0;
        std::array<float, 96> peaks {};
    };

    const WaveformSummary* getOrBuildWaveformSummary (const juce::File& file);

    te::Edit* edit = nullptr;
    RecordingManager* recordingManager = nullptr;
    tracktion::EditItemID selectedClipID;

    float pixelsPerBeat = 34.0f;
    double horizontalScrollBeats = 0.0;
    int verticalScrollOffsetPx = 0;
    bool automationOverlayEnabled = false;
    juce::String automationParamName { "volume" };

    int draggingAutoTrackIdx = -1;
    int draggingAutoPointIndex = -1;

    ClipDragMode clipDragMode = ClipDragMode::none;
    tracktion::EditItemID draggingClipID;
    double dragAnchorBeat = 0.0;
    double origClipStartBeat = 0.0;
    double origClipEndBeat = 0.0;
    std::map<juce::String, WaveformSummary> waveformCache;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangementView)
};
