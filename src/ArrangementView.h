#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <tracktion_engine/tracktion_engine.h>

#include "RecordingManager.h"
#include "AutomationManager.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <set>

namespace te = tracktion::engine;

class ArrangementOverviewStrip;

class ArrangementView : public juce::Component,
                        public juce::FileDragAndDropTarget,
                        private juce::ScrollBar::Listener
{
public:
    ArrangementView();
    ~ArrangementView() override;

    // WO-039: scroll/zoom state exposed for the scrollbars, overview strip and smoke test.
    te::Edit* getEdit() const noexcept { return edit; }
    double getHorizontalScrollBeats() const noexcept { return horizontalScrollBeats; }
    void setHorizontalScrollBeats (double newScrollBeats);
    void setVerticalScrollOffsetPx (int newOffsetPx);
    double getTotalBeats() const;
    double getVisibleBeats() const;
    int getMaxVerticalScrollOffsetPx() const { return getMaxVerticalScrollPx(); }
    /** Zooms around a pixel x position inside the timeline (pinch / magnify gesture path). */
    void zoomAround (int xPixels, float scaleFactor);
    juce::ScrollBar& getHorizontalScrollBar() noexcept { return horizontalScrollBar; }
    juce::ScrollBar& getVerticalScrollBar() noexcept { return verticalScrollBar; }
    ArrangementOverviewStrip& getOverviewStrip() noexcept { return *overviewStrip; }
    void setPopOutButtonVisible (bool visible);
    void updateScrollBars() { syncScrollBars(); }
    std::function<void()> onPopOut;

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
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;

private:
    void scrollBarMoved (juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart) override;
    void syncScrollBars();

    static constexpr int headerWidth    = 190;
    static constexpr int overviewHeight = 16;
    static constexpr int rulerHeight    = 28;
    static constexpr int timelineTop    = overviewHeight + rulerHeight;
    static constexpr int trackHeight    = 56;
    static constexpr int scrollBarSize  = 12;

    int getTotalBars() const;
    int getTrackIndexAtY (int y) const;
    int getMaxVerticalScrollPx() const;
    void clampVerticalScroll();
    int getTrackTopY (int trackIdx) const noexcept { return timelineTop + trackIdx * trackHeight - verticalScrollOffsetPx; }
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

    // T-10: the cache key used to be path + mtime only, so a file
    // re-rendered at a different sample rate (or re-written with the same
    // size and a preserved mtime) served a stale waveform. The key is now
    // path + mtime + size, checked in requestWaveformSummary before a
    // rebuild is scheduled. The sample rate is stored in the summary too
    // (it is only known after the file is opened); the old post-open rate
    // comparison cannot move to the worker-thread buildWaveformSummary,
    // which must not read the message-thread cache. (te::SmartThumbnail
    // was evaluated as a replacement and deliberately NOT adopted: it is
    // a thumbnail renderer tied to the Edit's thumbnail cache, not a
    // drop-in for this path-keyed summary.)
    struct WaveformSummary
    {
        juce::int64 modTimeMs = 0;
        juce::int64 fileSizeBytes = 0;
        double sampleRate = 0.0;
        std::array<float, 96> peaks {};
    };

    // C-01: paint() must never decode audio. The waveform peaks are
    // built on the shared render pool (see requestWaveformSummary) and
    // swapped into the cache on the message thread; paint() only ever
    // does a cache lookup by path — no file open, no existsAsFile(), no
    // mod-time syscall. The mod time is checked at build time and stored
    // with the entry, as before; an in-session external edit to the same
    // path refreshes on the next setEdit().
    const WaveformSummary* getCachedWaveformSummary (const juce::File& file);
    void requestWaveformSummary (const juce::File& file);
    static bool buildWaveformSummary (const juce::File& file, WaveformSummary& summary);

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
    // C-01: paths with a render-pool build already in flight (paint
    // must not queue a second job for the same file), and the
    // generation that invalidates stale pool results on setEdit().
    std::set<juce::String> pendingWaveformBuilds;
    int waveformGeneration = 0;

    juce::ScrollBar horizontalScrollBar { false };
    juce::ScrollBar verticalScrollBar   { true };
    std::unique_ptr<ArrangementOverviewStrip> overviewStrip;
    juce::TextButton popOutButton { "Pop" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangementView)
};

//==============================================================================
// WO-039: whole-song overview ("minimap") above the arrangement ruler. Clicking
// or dragging scrolls the arrangement; it never mutates the Edit.
//==============================================================================
class ArrangementOverviewStrip : public juce::Component,
                                 public juce::SettableTooltipClient,
                                 private juce::Timer
{
public:
    explicit ArrangementOverviewStrip (ArrangementView& viewToControl);
    ~ArrangementOverviewStrip() override;

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

    /** Song beat represented by a strip-local x pixel. */
    double getBeatForX (int x) const;
    /** Centres the arrangement viewport on the song position under strip-local x. */
    void scrollToX (int x);

private:
    void timerCallback() override;
    double getStripBeats() const;

    ArrangementView& view;
    double dragOffsetBeats = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ArrangementOverviewStrip)
};
