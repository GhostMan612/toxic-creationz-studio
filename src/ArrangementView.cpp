#include "ArrangementView.h"
#include "MixdownExporter.h"
#include "RenderProgressWindow.h"
#include "WaveformEditorComponent.h"

#include <algorithm>
#include <cmath>

ArrangementView::ArrangementView()
{
    setOpaque (true);
    setWantsKeyboardFocus (true);

    for (auto* bar : { &horizontalScrollBar, &verticalScrollBar })
    {
        bar->setAutoHide (true);
        bar->addListener (this);
        addAndMakeVisible (bar);
    }

    horizontalScrollBar.setSingleStepSize (1.0);
    verticalScrollBar.setSingleStepSize (static_cast<double> (trackHeight) * 0.5);

    overviewStrip = std::make_unique<ArrangementOverviewStrip> (*this);
    addAndMakeVisible (*overviewStrip);

    popOutButton.setTooltip ("Pop out Arrangement into a floating window");
    popOutButton.onClick = [this] { if (onPopOut) onPopOut(); };
    addChildComponent (popOutButton);
}

ArrangementView::~ArrangementView()
{
    popOutButton.onClick = nullptr;
    onPopOut = nullptr;
    overviewStrip.reset();
    horizontalScrollBar.removeListener (this);
    verticalScrollBar.removeListener (this);
}

void ArrangementView::setPopOutButtonVisible (bool visible)
{
    popOutButton.setVisible (visible);
    resized();
}

double ArrangementView::getTotalBeats() const
{
    return static_cast<double> (getTotalBars() * 4);
}

double ArrangementView::getVisibleBeats() const
{
    return static_cast<double> (std::max (0, getWidth() - headerWidth - scrollBarSize)) / static_cast<double> (pixelsPerBeat);
}

void ArrangementView::setHorizontalScrollBeats (double newScrollBeats)
{
    horizontalScrollBeats = juce::jlimit (0.0, getTotalBeats(), newScrollBeats);
    syncScrollBars();
    repaint();
}

void ArrangementView::setVerticalScrollOffsetPx (int newOffsetPx)
{
    verticalScrollOffsetPx = juce::jlimit (0, getMaxVerticalScrollPx(), newOffsetPx);
    syncScrollBars();
    repaint();
}

void ArrangementView::zoomAround (int xPixels, float scaleFactor)
{
    if (! std::isfinite (scaleFactor) || scaleFactor <= 0.0f)
        return;
    const int x = std::max (headerWidth, xPixels);
    const double anchorBeat = getBeatAtX (x);
    setPixelsPerBeat (pixelsPerBeat * juce::jlimit (0.5f, 2.0f, scaleFactor));
    setHorizontalScrollBeats (anchorBeat - static_cast<double> (x - headerWidth) / static_cast<double> (pixelsPerBeat));
}

void ArrangementView::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    if (e.x >= headerWidth)
        zoomAround (e.x, scaleFactor);
}

void ArrangementView::resized()
{
    if (overviewStrip != nullptr)
        overviewStrip->setBounds (headerWidth, 0, std::max (0, getWidth() - headerWidth), overviewHeight);
    if (popOutButton.isVisible())
        popOutButton.setBounds (headerWidth - 42, 1, 38, overviewHeight - 2);
    verticalScrollBar.setBounds (getWidth() - scrollBarSize, timelineTop, scrollBarSize,
                                 std::max (0, getHeight() - timelineTop - scrollBarSize));
    horizontalScrollBar.setBounds (headerWidth, getHeight() - scrollBarSize,
                                   std::max (0, getWidth() - headerWidth - scrollBarSize), scrollBarSize);
    syncScrollBars();
}

void ArrangementView::syncScrollBars()
{
    clampVerticalScroll();
    horizontalScrollBeats = juce::jlimit (0.0, getTotalBeats(), horizontalScrollBeats);
    const double visibleBeats = std::max (1.0, getVisibleBeats());
    horizontalScrollBar.setRangeLimits (0.0, getTotalBeats() + visibleBeats, juce::dontSendNotification);
    horizontalScrollBar.setCurrentRange (horizontalScrollBeats, visibleBeats, juce::dontSendNotification);

    const int viewportH = std::max (1, getHeight() - timelineTop - scrollBarSize);
    verticalScrollBar.setRangeLimits (0.0, static_cast<double> (getMaxVerticalScrollPx() + viewportH), juce::dontSendNotification);
    verticalScrollBar.setCurrentRange (static_cast<double> (verticalScrollOffsetPx), static_cast<double> (viewportH),
                                       juce::dontSendNotification);
}

void ArrangementView::scrollBarMoved (juce::ScrollBar* scrollBarThatHasMoved, double newRangeStart)
{
    if (scrollBarThatHasMoved == &horizontalScrollBar)
        horizontalScrollBeats = juce::jlimit (0.0, getTotalBeats(), newRangeStart);
    else if (scrollBarThatHasMoved == &verticalScrollBar)
        verticalScrollOffsetPx = juce::jlimit (0, getMaxVerticalScrollPx(), juce::roundToInt (newRangeStart));

    syncScrollBars();
    repaint();
}

//==============================================================================
// ArrangementOverviewStrip
//==============================================================================
ArrangementOverviewStrip::ArrangementOverviewStrip (ArrangementView& viewToControl)
    : view (viewToControl)
{
    setOpaque (true);
    setTooltip ("Song overview - click or drag to scroll the arrangement");
    startTimerHz (10);
}

ArrangementOverviewStrip::~ArrangementOverviewStrip()
{
    stopTimer();
}

void ArrangementOverviewStrip::timerCallback()
{
    if (isShowing())
        repaint();
}

double ArrangementOverviewStrip::getStripBeats() const
{
    return std::max (16.0, view.getTotalBeats());
}

double ArrangementOverviewStrip::getBeatForX (int x) const
{
    const double norm = static_cast<double> (x) / static_cast<double> (std::max (1, getWidth()));
    return juce::jlimit (0.0, getStripBeats(), norm * getStripBeats());
}

void ArrangementOverviewStrip::scrollToX (int x)
{
    view.setHorizontalScrollBeats (getBeatForX (x) - view.getVisibleBeats() * 0.5);
}

void ArrangementOverviewStrip::mouseDown (const juce::MouseEvent& e)
{
    const double beat = getBeatForX (e.x);
    const double start = view.getHorizontalScrollBeats();
    if (beat >= start && beat <= start + view.getVisibleBeats())
        dragOffsetBeats = beat - start;
    else
    {
        scrollToX (e.x);
        dragOffsetBeats = beat - view.getHorizontalScrollBeats();
    }
}

void ArrangementOverviewStrip::mouseDrag (const juce::MouseEvent& e)
{
    view.setHorizontalScrollBeats (getBeatForX (e.x) - dragOffsetBeats);
}

void ArrangementOverviewStrip::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();
    g.fillAll (juce::Colour (0xff0f1218));
    g.setColour (juce::Colour (0xff2b3344));
    g.drawHorizontalLine (bounds.getBottom() - 1, 0.0f, static_cast<float> (bounds.getWidth()));

    auto* edit = view.getEdit();
    if (edit == nullptr || bounds.getWidth() < 8)
        return;

    const double stripBeats = getStripBeats();
    const float widthF = static_cast<float> (bounds.getWidth());
    const auto beatToX = [&] (double beat)
    {
        return static_cast<float> (beat / stripBeats) * widthF;
    };

    const auto tracks = te::getAudioTracks (*edit);
    const int laneCount = std::max (1, static_cast<int> (tracks.size()));
    const float laneH = std::max (1.0f, static_cast<float> (bounds.getHeight() - 4) / static_cast<float> (laneCount));

    for (int t = 0; t < tracks.size(); ++t)
    {
        for (auto* clip : tracks[t]->getClips())
        {
            const double s = edit->tempoSequence.toBeats (clip->getPosition().getStart()).inBeats();
            const double en = edit->tempoSequence.toBeats (clip->getPosition().getEnd()).inBeats();
            const float x1 = beatToX (s);
            const float x2 = std::max (x1 + 1.0f, beatToX (en));
            g.setColour (dynamic_cast<te::MidiClip*> (clip) != nullptr ? juce::Colour (0xff38bdf8).withAlpha (0.85f)
                                                                      : juce::Colour (0xff34d399).withAlpha (0.85f));
            g.fillRect (x1, 2.0f + static_cast<float> (t) * laneH, x2 - x1, std::max (1.0f, laneH - 1.0f));
        }
    }

    const auto loopRange = edit->getTransport().getLoopRange();
    if (edit->getTransport().looping.get() && ! loopRange.isEmpty())
    {
        const float lx1 = beatToX (edit->tempoSequence.toBeats (loopRange.getStart()).inBeats());
        const float lx2 = beatToX (edit->tempoSequence.toBeats (loopRange.getEnd()).inBeats());
        g.setColour (juce::Colour (0xff22d3ee).withAlpha (0.25f));
        g.fillRect (lx1, 0.0f, std::max (1.0f, lx2 - lx1), static_cast<float> (bounds.getHeight()));
    }

    const float playX = beatToX (edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats());
    g.setColour (juce::Colour (0xfff43f5e));
    g.drawVerticalLine (static_cast<int> (playX), 0.0f, static_cast<float> (bounds.getHeight()));

    const float vx1 = beatToX (view.getHorizontalScrollBeats());
    const float vx2 = beatToX (view.getHorizontalScrollBeats() + view.getVisibleBeats());
    const juce::Rectangle<float> viewRect (vx1, 0.5f, std::max (4.0f, vx2 - vx1), static_cast<float> (bounds.getHeight()) - 2.0f);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.fillRect (viewRect);
    g.setColour (juce::Colours::white.withAlpha (0.85f));
    g.drawRect (viewRect, 1.0f);
}

void ArrangementView::setEdit (te::Edit* newEdit)
{
    edit = newEdit;
    selectedClipID = {};
    horizontalScrollBeats = 0.0;
    verticalScrollOffsetPx = 0;
    waveformCache.clear();
    // C-01: drop in-flight pool builds for the old edit (their swap-in
    // is generation-checked and would no-op, but the pending set must
    // not keep the new edit's files marked as building).
    pendingWaveformBuilds.clear();
    ++waveformGeneration;

    // Auto-select the first available MIDI clip in the Edit.
    if (edit != nullptr)
    {
        for (auto* track : te::getAudioTracks (*edit))
        {
            for (auto* clip : track->getClips())
            {
                if (auto* mc = dynamic_cast<te::MidiClip*> (clip))
                {
                    selectedClipID = mc->itemID;
                    break;
                }
            }

            if (selectedClipID.isValid())
                break;
        }
    }

    syncScrollBars();
    repaint();

    if (onClipSelected != nullptr)
        onClipSelected (selectedClipID);
}

void ArrangementView::setRecordingManager (RecordingManager* manager)
{
    recordingManager = manager;
    repaint();
}

void ArrangementView::setPixelsPerBeat (float newPixelsPerBeat)
{
    pixelsPerBeat = juce::jlimit (16.0f, 96.0f, newPixelsPerBeat);
    syncScrollBars();
    repaint();
}

void ArrangementView::zoomIn()
{
    setPixelsPerBeat (pixelsPerBeat * 1.25f);
}

void ArrangementView::zoomOut()
{
    setPixelsPerBeat (pixelsPerBeat / 1.25f);
}

void ArrangementView::setAutomationOverlayEnabled (bool enabled)
{
    automationOverlayEnabled = enabled;
    draggingAutoTrackIdx = -1;
    draggingAutoPointIndex = -1;
    repaint();
}

void ArrangementView::setAutomationParamName (const juce::String& paramName)
{
    const auto trimmed = paramName.trim().toLowerCase();
    automationParamName = (trimmed == "pan") ? "pan" : "volume";
    repaint();
}

void ArrangementView::setSelectedClipID (tracktion::EditItemID clipID)
{
    const bool changed = (selectedClipID != clipID);
    selectedClipID = clipID;

    if (edit != nullptr && clipID.isValid())
    {
        auto tracks = te::getAudioTracks (*edit);

        for (int i = 0; i < tracks.size(); ++i)
        {
            for (auto* clip : tracks[i]->getClips())
            {
                if (clip->itemID == clipID)
                {
                    ensureTrackVisible (i);
                    break;
                }
            }
        }
    }

    repaint();

    if (changed && onClipSelected != nullptr)
        onClipSelected (selectedClipID);
}

void ArrangementView::scrollToTrack (int trackIndex)
{
    if (edit == nullptr)
        return;

    ensureTrackVisible (trackIndex);
    repaint();
}

int ArrangementView::getMaxVerticalScrollPx() const
{
    if (edit == nullptr)
        return 0;

    const int trackCount = static_cast<int> (te::getAudioTracks (*edit).size());
    const int contentHeight = trackCount * trackHeight;
    const int viewportHeight = std::max (1, getHeight() - timelineTop - scrollBarSize);
    return std::max (0, contentHeight - viewportHeight);
}

void ArrangementView::clampVerticalScroll()
{
    verticalScrollOffsetPx = juce::jlimit (0, getMaxVerticalScrollPx(), verticalScrollOffsetPx);
}

void ArrangementView::ensureTrackVisible (int trackIdx)
{
    if (edit == nullptr)
        return;

    auto tracks = te::getAudioTracks (*edit);

    if (tracks.isEmpty())
        return;

    const int safeIdx = juce::jlimit (0, tracks.size() - 1, trackIdx);
    const int viewportHeight = std::max (trackHeight, getHeight() - timelineTop - scrollBarSize);
    const int trackTop = safeIdx * trackHeight;
    const int trackBottom = trackTop + trackHeight;

    if (trackTop < verticalScrollOffsetPx)
        verticalScrollOffsetPx = trackTop;
    else if (trackBottom > verticalScrollOffsetPx + viewportHeight)
        verticalScrollOffsetPx = trackBottom - viewportHeight;

    clampVerticalScroll();
    syncScrollBars();
}

te::MidiClip* ArrangementView::resolveSelectedClip() const
{
    if (edit == nullptr || ! selectedClipID.isValid())
        return nullptr;

    for (auto* track : te::getAudioTracks (*edit))
        for (auto* clip : track->getClips())
            if (clip->itemID == selectedClipID)
                return dynamic_cast<te::MidiClip*> (clip);

    return nullptr;
}

int ArrangementView::getTotalBars() const
{
    int maxBar = 16;

    if (edit != nullptr)
    {
        for (auto* track : te::getAudioTracks (*edit))
        {
            for (auto* clip : track->getClips())
            {
                const double endBeat = edit->tempoSequence.toBeats (clip->getPosition().getEnd()).inBeats();
                const int endBar = static_cast<int> (std::ceil (endBeat / 4.0));
                maxBar = std::max (maxBar, endBar + 4);
            }
        }
    }

    return std::max (16, maxBar);
}

int ArrangementView::getTrackIndexAtY (int y) const
{
    if (y < timelineTop)
        return -1;

    return (y - timelineTop + verticalScrollOffsetPx) / trackHeight;
}

double ArrangementView::getBeatAtX (int x) const
{
    return std::max (0.0, horizontalScrollBeats + static_cast<double> (x - headerWidth) / pixelsPerBeat);
}

int ArrangementView::getXForBeat (double beat) const
{
    return headerWidth + static_cast<int> (std::round ((beat - horizontalScrollBeats) * pixelsPerBeat));
}

int ArrangementView::getYForAutomationValue (float domainValue, int trackIdx) const
{
    const int top = getTrackTopY (trackIdx);
    float norm = 0.5f;
    if (automationParamName == "pan")
        norm = juce::jlimit (0.0f, 1.0f, (domainValue + 1.0f) * 0.5f);
    else if (automationParamName.startsWith ("eq_"))
        norm = juce::jlimit (0.0f, 1.0f, (domainValue + 18.0f) / 36.0f);
    else
        norm = juce::jlimit (0.0f, 1.0f, (domainValue + 60.0f) / 66.0f);
    return (top + trackHeight - 5) - juce::roundToInt (norm * static_cast<float> (trackHeight - 10));
}

float ArrangementView::getAutomationValueAtY (int y, int trackIdx) const
{
    const int top = getTrackTopY (trackIdx);
    const float norm = juce::jlimit (0.0f, 1.0f,
                                     static_cast<float> ((top + trackHeight - 5) - y)
                                         / static_cast<float> (trackHeight - 10));

    if (automationParamName == "pan")
        return norm * 2.0f - 1.0f;
    if (automationParamName.startsWith ("eq_"))
        return -18.0f + norm * 36.0f;

    return -60.0f + norm * 66.0f;
}

// C-01: cache-only lookup for paint() — a pure map find by full path.
// No file open, no existsAsFile(), no mod-time syscall. A miss draws
// nothing this frame; the caller kicks off requestWaveformSummary().
const ArrangementView::WaveformSummary* ArrangementView::getCachedWaveformSummary (const juce::File& file)
{
    auto it = waveformCache.find (file.getFullPathName());
    return it == waveformCache.end() ? nullptr : &it->second;
}

// C-01: worker-thread half — the old getOrBuildWaveformSummary body,
// minus the cache insert (that happens on the message thread in the
// callAsync swap-in below). Checks existence + mod time at build time
// and stores the mod time with the entry.
bool ArrangementView::buildWaveformSummary (const juce::File& file, WaveformSummary& summary)
{
    if (! file.existsAsFile())
        return false;

    const auto mod = file.getLastModificationTime().toMilliseconds();
    const auto size = file.getSize();

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;

    summary.modTimeMs = mod;
    summary.fileSizeBytes = size;
    summary.sampleRate = reader->sampleRate;
    constexpr int numBuckets = 96;
    const juce::int64 total = reader->lengthInSamples;
    const int block = static_cast<int> (std::max<juce::int64> (1, std::min<juce::int64> (512, total / numBuckets + 1)));
    juce::AudioBuffer<float> tmp (1, block);

    for (int b = 0; b < numBuckets; ++b)
    {
        const int64_t startSample = (static_cast<juce::int64> (b) * total) / numBuckets;
        const int readN = static_cast<int> (std::min<juce::int64> (block, total - startSample));
        if (readN > 0 && reader->read (&tmp, 0, readN, startSample, true, false))
            summary.peaks[static_cast<size_t> (b)] = juce::jlimit (0.0f, 1.0f, tmp.getMagnitude (0, 0, readN));
    }

    return true;
}

// C-01: schedules a render-pool build for one file. Coalesced by path
// (a second paint while the job is in flight does not queue another),
// SafePointer-guarded and generation-checked exactly like
// WaveformEditorComponent::reloadWaveformSummary, so a stale job (edit
// reloaded) is dropped and a destroyed view is never touched.
void ArrangementView::requestWaveformSummary (const juce::File& file)
{
    const auto key = file.getFullPathName();
    // F-14: a cached summary is only fresh when the file still has the
    // mod time AND size it was built from — a stale entry is rebuilt
    // below instead of kept. (The sample rate is recorded on the
    // summary by buildWaveformSummary but is only known after opening
    // the file, so it is not part of this pre-open check; the old
    // post-open rate check cannot move to the worker-thread build,
    // which must not read the message-thread cache.)
    const auto cached = waveformCache.find (key);
    if (cached != waveformCache.end()
        && cached->second.modTimeMs == file.getLastModificationTime().toMilliseconds()
        && cached->second.fileSizeBytes == file.getSize())
        return;
    if (pendingWaveformBuilds.find (key) != pendingWaveformBuilds.end())
        return;

    pendingWaveformBuilds.insert (key);
    const int generation = waveformGeneration;
    juce::Component::SafePointer<ArrangementView> safeThis (this);

    auto* job = new MixdownExporter::LambdaJob ("Timeline waveform summary",
        [file, key, safeThis, generation]
        {
            WaveformSummary summary;
            const bool built = buildWaveformSummary (file, summary);

            juce::MessageManager::callAsync ([safeThis, generation, key, summary, built]
            {
                if (safeThis == nullptr || safeThis->waveformGeneration != generation)
                    return;

                safeThis->pendingWaveformBuilds.erase (key);
                if (built)
                    safeThis->waveformCache.insert_or_assign (key, summary);
                safeThis->repaint();
            });

            return juce::ThreadPoolJob::jobHasFinished;
        });

    MixdownExporter::getRenderThreadPool().addJob (job, true);
}

void ArrangementView::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff14161b));

    const auto bounds = getLocalBounds();

    // Overview left header badge
    g.setColour (juce::Colour (0xff0f1218));
    g.fillRect (0, 0, headerWidth, overviewHeight);
    g.setColour (juce::Colour (0xff64748b));
    g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
    g.drawText ("OVERVIEW", 10, 0, headerWidth - 56, overviewHeight, juce::Justification::centredLeft);
    g.setColour (juce::Colour (0xff2b3344));
    g.drawHorizontalLine (overviewHeight - 1, 0.0f, static_cast<float> (bounds.getWidth()));

    // Top ruler bar (directly below overview minimap)
    g.setColour (juce::Colour (0xff1e2128));
    g.fillRect (0, overviewHeight, bounds.getWidth(), rulerHeight);
    g.setColour (juce::Colour (0xff2d323d));
    g.drawHorizontalLine (timelineTop - 1, 0.0f, static_cast<float> (bounds.getWidth()));

    g.setColour (juce::Colours::lightgrey);
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.drawText ("ARRANGEMENT",
                10, overviewHeight, automationOverlayEnabled ? headerWidth - 78 : headerWidth - 20, rulerHeight,
                juce::Justification::centredLeft);

    if (automationOverlayEnabled)
    {
        const juce::Rectangle<int> autoParamRect (headerWidth - 70, overviewHeight + 5, 62, 18);
        g.setColour (automationParamName == "pan" ? juce::Colour (0xff0e7490)
                     : automationParamName.startsWith ("eq_") ? juce::Colour (0xff7c3aed)
                     : juce::Colour (0xffb45309));
        g.fillRoundedRectangle (autoParamRect.toFloat(), 3.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
        const char* labelText = automationParamName == "pan" ? "Auto:Pan"
                              : automationParamName == "eq_low" ? "Auto:Lo"
                              : automationParamName == "eq_mid" ? "Auto:Mid"
                              : automationParamName == "eq_high" ? "Auto:Hi" : "Auto:Vol";
        g.drawText (labelText, autoParamRect.toFloat(), juce::Justification::centred);
    }

    const int totalBeats = getTotalBars() * 4;

    {
        juce::Graphics::ScopedSaveState timelineClip (g);
        g.reduceClipRegion (headerWidth, overviewHeight, bounds.getWidth() - headerWidth,
                            std::max (0, bounds.getHeight() - overviewHeight));

        const int firstBeat = std::max (0, static_cast<int> (std::floor (horizontalScrollBeats)));
        const int lastBeat = std::min (totalBeats, static_cast<int> (std::ceil (horizontalScrollBeats + getVisibleBeats())) + 1);
        for (int beat = firstBeat; beat <= lastBeat; ++beat)
        {
            const int x = getXForBeat (static_cast<double> (beat));
            if (x > bounds.getWidth())
                break;
            if (x + 60 < headerWidth)
                continue;

            const bool isBar = (beat % 4 == 0);
            g.setColour (isBar ? juce::Colour (0xff3a404e) : juce::Colour (0xff232731));
            g.drawVerticalLine (x, static_cast<float> (timelineTop),
                                static_cast<float> (bounds.getHeight()));

            if (isBar)
            {
                g.setColour (juce::Colour (0xff9aa3b2));
                g.drawText ("Bar " + juce::String (beat / 4 + 1),
                            x + 4, overviewHeight + 2, 54, rulerHeight - 4,
                            juce::Justification::centredLeft);
            }
        }
    }

    if (edit == nullptr)
        return;

    clampVerticalScroll();
    auto tracks = te::getAudioTracks (*edit);

    {
        juce::Graphics::ScopedSaveState tracksClip (g);
        g.reduceClipRegion (0, timelineTop, bounds.getWidth(), std::max (0, bounds.getHeight() - timelineTop));

        for (int i = 0; i < tracks.size(); ++i)
        {
            auto* track = tracks[i];
            const int top = getTrackTopY (i);

            if (top + trackHeight <= timelineTop)
                continue;

            if (top > bounds.getHeight())
                break;

        // Track lane + header
        const bool armed = RecordingManager::isTrackArmed (*track);
        const bool isActivelyRecording = (recordingManager != nullptr && recordingManager->isRecording() && armed);

        g.setColour (i % 2 == 0 ? juce::Colour (0xff181b22) : juce::Colour (0xff1b1e26));
        g.fillRect (headerWidth, top, bounds.getWidth() - headerWidth, trackHeight);

        g.setColour (juce::Colour (0xff222630));
        g.fillRect (0, top, headerWidth, trackHeight);

        if (isActivelyRecording)
        {
            g.setColour (juce::Colour (0x22dc2626));
            g.fillRect (0, top, headerWidth, trackHeight);
            g.setColour (juce::Colour (0xffef4444));
            g.fillRect (0, top, 4, trackHeight);
        }

        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawText (juce::String (i + 1) + ". " + track->getName(),
                    10, top + 6, headerWidth - 20, 20,
                    juce::Justification::centredLeft, true);

        const bool muted = track->isMuted (false);
        const bool solo  = track->isSolo (false);
        const float db   = track->getVolumePlugin() != nullptr ? track->getVolumePlugin()->getVolumeDb() : 0.0f;

        juce::Rectangle<int> muteRect (10, top + 30, 24, 18);
        juce::Rectangle<int> soloRect (38, top + 30, 24, 18);
        juce::Rectangle<int> armRect  (66, top + 30, 24, 18);

        g.setColour (muted ? juce::Colour (0xffd9534f) : juce::Colour (0xff313644));
        g.fillRoundedRectangle (muteRect.toFloat(), 3.0f);
        g.setColour (juce::Colours::white);
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("M", muteRect.toFloat(), juce::Justification::centred);

        g.setColour (solo ? juce::Colour (0xfff0ad4e) : juce::Colour (0xff313644));
        g.fillRoundedRectangle (soloRect.toFloat(), 3.0f);
        g.setColour (solo ? juce::Colours::black : juce::Colours::white);
        g.drawText ("S", soloRect.toFloat(), juce::Justification::centred);

        g.setColour (armed ? juce::Colour (0xffdc2626) : juce::Colour (0xff313644));
        g.fillRoundedRectangle (armRect.toFloat(), 3.0f);
        g.setColour (juce::Colours::white);
        g.drawText ("R", armRect.toFloat(), juce::Justification::centred);

        const auto takes = RecordingManager::getTrackTakes (*track);
        int activeTake = -1;
        for (int t = 0; t < takes.size(); ++t)
            if (takes[t].active)
                activeTake = t;

        juce::Rectangle<int> takeRect (94, top + 30, 58, 18);
        if (takes.size() >= 2)
        {
            g.setColour (juce::Colour (0xff2b6f6f));
            g.fillRoundedRectangle (takeRect.toFloat(), 3.0f);
            g.setColour (juce::Colours::white);
            g.setFont (juce::Font (juce::FontOptions (9.0f)));
            g.drawText ("Take " + juce::String (activeTake + 1) + "/" + juce::String (takes.size()),
                        takeRect.toFloat(), juce::Justification::centred);
        }

        g.setColour (juce::Colour (0xff9aa3b2));
        g.drawText (juce::String (db, 1) + " dB", 154, top + 30, 30, 18, juce::Justification::centredRight);

        g.setColour (juce::Colour (0xff2b303c));
        g.drawHorizontalLine (top + trackHeight - 1, 0.0f, static_cast<float> (bounds.getWidth()));

        // Clips on this track (clipped to timeline pane so scrolled clips never bleed onto headers)
        {
            juce::Graphics::ScopedSaveState clipGuard (g);
            g.reduceClipRegion (headerWidth, top, bounds.getWidth() - headerWidth, trackHeight);

            for (auto* clip : track->getClips())
            {
                const auto pos = clip->getPosition();
                const double startBeat = edit->tempoSequence.toBeats (pos.getStart()).inBeats();
                const double endBeat   = edit->tempoSequence.toBeats (pos.getEnd()).inBeats();

                const int clipX = getXForBeat (startBeat);
                const int clipW = std::max (12, getXForBeat (endBeat) - clipX);
                juce::Rectangle<int> clipRect (clipX + 1, top + 5, clipW - 2, trackHeight - 10);

                const bool isSelected = (clip->itemID == selectedClipID);
                const auto* midiClip  = dynamic_cast<te::MidiClip*> (clip);

                g.setColour (midiClip != nullptr
                                 ? (isSelected ? juce::Colour (0xff3b82f6) : juce::Colour (0xff2563eb))
                                 : juce::Colour (0xff10b981));
                g.fillRoundedRectangle (clipRect.toFloat(), 5.0f);

                g.setColour (isSelected ? juce::Colours::white : juce::Colour (0xff93c5fd));
                g.drawRoundedRectangle (clipRect.toFloat(), 5.0f, isSelected ? 2.0f : 1.0f);

                g.setColour (juce::Colours::white);
                g.setFont (juce::Font (juce::FontOptions (11.5f)));
                g.drawText (clip->getName(),
                            clipRect.reduced (6, 3).removeFromTop (16).toFloat(),
                            juce::Justification::centredLeft, true);

                // Mini MIDI note preview inside the clip block
                if (midiClip != nullptr && clipW > 20)
                {
                    const double clipLenBeats = std::max (0.25, endBeat - startBeat);
                    g.setColour (juce::Colours::white.withAlpha (0.75f));

                    for (auto* note : midiClip->getSequence().getNotes())
                    {
                        const double relStart = note->getStartBeat().inBeats() / clipLenBeats;
                        const double relLen   = note->getLengthBeats().inBeats() / clipLenBeats;
                        const float normPitch = juce::jlimit (0.0f, 1.0f, static_cast<float> (note->getNoteNumber() - 36) / 48.0f);

                        const int nx = clipRect.getX() + 4 + static_cast<int> (relStart * (clipRect.getWidth() - 8));
                        const int nw = std::max (2, static_cast<int> (relLen * (clipRect.getWidth() - 8)));
                        const int ny = clipRect.getBottom() - 6 - static_cast<int> (normPitch * static_cast<float> (clipRect.getHeight() - 24));
                        g.fillRect (nx, ny, nw, 2);
                    }
                }
                else if (auto* waveClip = dynamic_cast<te::WaveAudioClip*> (clip))
                {
                    if (clipW > 24)
                    {
                        // C-01: cache-only read inside paint(). On a miss
                        // the peaks build on the render pool and this
                        // frame draws nothing for the clip; the swap-in
                        // repaints when the summary lands.
                        const juce::File clipFile = waveClip->getSourceFileReference().getFile();
                        if (const auto* summary = getCachedWaveformSummary (clipFile))
                        {
                            const int bodyY = clipRect.getY() + 18;
                            const int bodyH = std::max (8, clipRect.getHeight() - 22);
                            const float midY = static_cast<float> (bodyY) + static_cast<float> (bodyH) * 0.5f;
                            const int availW = std::max (4, clipRect.getWidth() - 8);
                            g.setColour (juce::Colours::white.withAlpha (0.72f));
                            for (int px = 0; px < availW; ++px)
                            {
                                const size_t b = static_cast<size_t> ((px * 96) / availW);
                                const float amp = summary->peaks[std::min<size_t> (b, 95)] * static_cast<float> (bodyH) * 0.48f;
                                g.drawVerticalLine (clipRect.getX() + 4 + px, midY - amp, midY + amp + 1.0f);
                            }
                        }
                        else
                        {
                            // C-01: cache miss — queue the pool build.
                            // The summary swaps in (and repaints) later;
                            // this frame draws no peaks for the clip.
                            requestWaveformSummary (clipFile);
                        }

                        // Fade ramps + Clip gain badge
                        const float gainDb = waveClip->getGainDB();
                        if (std::abs (gainDb) > 0.1f)
                        {
                            g.setColour (juce::Colours::black.withAlpha (0.55f));
                            g.fillRoundedRectangle (static_cast<float> (clipRect.getRight() - 42),
                                                    static_cast<float> (clipRect.getY() + 2), 38.0f, 13.0f, 2.5f);
                            g.setColour (juce::Colours::white);
                            g.setFont (juce::Font (juce::FontOptions (9.0f)));
                            g.drawText (juce::String (gainDb, 1) + "dB",
                                        clipRect.getRight() - 42, clipRect.getY() + 2, 38, 13, juce::Justification::centred);
                        }
                        const double fadeInBeat = edit->tempoSequence.toBeats (
                            tracktion::TimePosition::fromSeconds (waveClip->getFadeIn().inSeconds())).inBeats();
                        if (fadeInBeat > 0.02)
                        {
                            const int fw = juce::jlimit (6, clipRect.getWidth() / 2, static_cast<int> (fadeInBeat * pixelsPerBeat));
                            juce::Path fp;
                            fp.startNewSubPath (static_cast<float> (clipRect.getX()), static_cast<float> (clipRect.getY()));
                            fp.lineTo (static_cast<float> (clipRect.getX() + fw), static_cast<float> (clipRect.getY()));
                            fp.lineTo (static_cast<float> (clipRect.getX()), static_cast<float> (clipRect.getBottom()));
                            fp.closeSubPath();
                            g.setColour (juce::Colours::black.withAlpha (0.35f));
                            g.fillPath (fp);
                        }
                        const double fadeOutBeat = edit->tempoSequence.toBeats (
                            tracktion::TimePosition::fromSeconds (waveClip->getFadeOut().inSeconds())).inBeats();
                        if (fadeOutBeat > 0.02)
                        {
                            const int fw = juce::jlimit (6, clipRect.getWidth() / 2, static_cast<int> (fadeOutBeat * pixelsPerBeat));
                            juce::Path fp;
                            fp.startNewSubPath (static_cast<float> (clipRect.getRight()), static_cast<float> (clipRect.getY()));
                            fp.lineTo (static_cast<float> (clipRect.getRight() - fw), static_cast<float> (clipRect.getY()));
                            fp.lineTo (static_cast<float> (clipRect.getRight()), static_cast<float> (clipRect.getBottom()));
                            fp.closeSubPath();
                            g.setColour (juce::Colours::black.withAlpha (0.35f));
                            g.fillPath (fp);
                        }
                    }
                }
            }

            if (automationOverlayEnabled)
            {
                const auto pts = AutomationManager::getAutomationPoints (*edit, *track, automationParamName);
                const juce::Colour curveCol = (automationParamName == "pan")
                                                  ? juce::Colour (0xff22d3ee)
                                                  : juce::Colour (0xfffbbf24);

                if (! pts.empty())
                {
                    juce::Path path;

                    for (size_t idx = 0; idx < pts.size(); ++idx)
                    {
                        const float px = static_cast<float> (getXForBeat (pts[idx].beat));
                        const float py = static_cast<float> (getYForAutomationValue (pts[idx].value, i));

                        if (idx == 0)
                            path.startNewSubPath (px, py);
                        else
                            path.lineTo (px, py);
                    }

                    g.setColour (curveCol.withAlpha (0.9f));
                    g.strokePath (path, juce::PathStrokeType (2.0f));

                    for (const auto& pt : pts)
                    {
                        const float px = static_cast<float> (getXForBeat (pt.beat));
                        const float py = static_cast<float> (getYForAutomationValue (pt.value, i));

                        g.setColour (juce::Colour (0xff0f172a));
                        g.fillEllipse (px - 5.0f, py - 5.0f, 10.0f, 10.0f);
                        g.setColour (curveCol);
                        g.fillEllipse (px - 3.5f, py - 3.5f, 7.0f, 7.0f);
                    }
                }
            }
        }
        }
    }

    syncScrollBars();

    // Header / timeline divider
    g.setColour (juce::Colour (0xff363c4a));
    g.drawVerticalLine (headerWidth, 0.0f, static_cast<float> (bounds.getHeight()));

    // Loop range highlight & playhead clipped to timeline area
    juce::Graphics::ScopedSaveState timelineOverlayClip (g);
    g.reduceClipRegion (headerWidth, 0, bounds.getWidth() - headerWidth, bounds.getHeight());

    if (edit->getTransport().looping.get())
    {
        const auto loopRange = edit->getTransport().getLoopRange();

        if (! loopRange.isEmpty())
        {
            const double startBeat = edit->tempoSequence.toBeats (loopRange.getStart()).inBeats();
            const double endBeat   = edit->tempoSequence.toBeats (loopRange.getEnd()).inBeats();

            const int x1 = juce::jlimit (headerWidth, bounds.getWidth(), getXForBeat (startBeat));
            const int x2 = juce::jlimit (headerWidth, bounds.getWidth(), getXForBeat (endBeat));

            if (x2 > x1)
            {
                const juce::Colour loopCyan (0xff22d3ee);
                g.setColour (loopCyan.withAlpha (0.28f));
                g.fillRect (x1, overviewHeight, x2 - x1, rulerHeight - 1);
                g.setColour (loopCyan);
                g.fillRect (x1, overviewHeight, x2 - x1, 2);
                g.fillRect (x1, timelineTop - 3, x2 - x1, 2);
            }
        }
    }

    // Timeline markers along top ruler
    for (auto* m : edit->getMarkerManager().getMarkers())
    {
        if (m == nullptr) continue;
        const double mb = edit->tempoSequence.toBeats (m->getPosition().getStart()).inBeats();
        const int mx = getXForBeat (mb);
        if (mx >= headerWidth && mx <= bounds.getWidth())
        {
            g.setColour (juce::Colour (0xfffbbf24));
            g.fillRect (mx - 3, overviewHeight + 2, 6, 10);
            g.drawText (m->getName(), mx + 4, overviewHeight + 1, 80, 14, juce::Justification::centredLeft, true);
        }
    }

    // Transport playhead
    const double playheadBeat = edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats();
    const int playheadX = getXForBeat (playheadBeat);

    if (playheadX >= headerWidth && playheadX <= bounds.getWidth())
    {
        g.setColour (juce::Colour (0xfff43f5e));
        g.drawVerticalLine (playheadX, static_cast<float> (overviewHeight), static_cast<float> (bounds.getHeight()));
    }
}

void ArrangementView::mouseDown (const juce::MouseEvent& e)
{
    if (edit == nullptr)
        return;

    if (automationOverlayEnabled && e.y >= overviewHeight && e.y < timelineTop && e.x < headerWidth)
    {
        const juce::Rectangle<int> autoParamRect (headerWidth - 70, overviewHeight + 5, 62, 18);
        if (autoParamRect.contains (e.getPosition()))
        {
            const juce::String next = (automationParamName == "volume") ? "pan"
                                    : (automationParamName == "pan") ? "eq_low"
                                    : (automationParamName == "eq_low") ? "eq_mid"
                                    : (automationParamName == "eq_mid") ? "eq_high"
                                    : "volume";
            setAutomationParamName (next);
            return;
        }
    }

    // Ruler click -> Right-click creates marker; Shift+Click sets loop end; plain click seeks playhead
    if (e.y >= overviewHeight && e.y < timelineTop && e.x >= headerWidth)
    {
        const double rawBeat = getBeatAtX (e.x);

        if (e.mods.isRightButtonDown())
        {
            const double snappedBeat = std::max (0.0, std::floor (rawBeat * 4.0 + 0.5) / 4.0);
            auto& mm = edit->getMarkerManager();
            const auto pos = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (snappedBeat));
            if (auto marker = mm.createMarker (mm.getNextUniqueID(), pos, {}, nullptr))
                marker->setName ("M" + juce::String (mm.getMarkers().size()));
            repaint();
            return;
        }

        if (e.mods.isShiftDown())
        {
            const auto curLoop = edit->getTransport().getLoopRange();
            const double loopStartBeat = curLoop.isEmpty()
                                             ? 0.0
                                             : std::max (0.0, edit->tempoSequence.toBeats (curLoop.getStart()).inBeats());
            const double snappedEndBeat = std::max (loopStartBeat + 4.0,
                                                    std::ceil (std::max (0.25, rawBeat) / 4.0) * 4.0);

            edit->getTransport().setLoopRange ({
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (loopStartBeat)),
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (snappedEndBeat))
            });
            edit->getTransport().looping = true;

            if (onLoopChanged != nullptr)
                onLoopChanged();

            repaint();
            return;
        }

        const double clickedBeat = std::floor (rawBeat * 4.0) / 4.0;
        const auto targetTime = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (clickedBeat));
        edit->getTransport().setPosition (targetTime);
        repaint();
        return;
    }

    const int trackIdx = getTrackIndexAtY (e.y);
    auto tracks = te::getAudioTracks (*edit);

    if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
        return;

    auto* track = tracks[trackIdx];
    const int top = getTrackTopY (trackIdx);

    // Header click -> Mute / Solo / Record Arm toggles
    if (e.x < headerWidth)
    {
        juce::Rectangle<int> muteRect (10, top + 30, 24, 18);
        juce::Rectangle<int> soloRect (38, top + 30, 24, 18);
        juce::Rectangle<int> armRect  (66, top + 30, 24, 18);

        if (muteRect.contains (e.getPosition()))
        {
            track->setMute (! track->isMuted (false));
            repaint();
        }
        else if (soloRect.contains (e.getPosition()))
        {
            track->setSolo (! track->isSolo (false));
            repaint();
        }
        else if (armRect.contains (e.getPosition()))
        {
            const bool nextArmed = ! RecordingManager::isTrackArmed (*track);
            RecordingManager::setTrackArmed (*edit, *track, nextArmed);
            repaint();

            if (onTrackArmChanged != nullptr)
                onTrackArmChanged();
        }

        juce::Rectangle<int> takeRect (94, top + 30, 58, 18);
        if (takeRect.contains (e.getPosition()))
        {
            const auto takes = RecordingManager::getTrackTakes (*track);
            if (takes.size() >= 2)
            {
                if (e.mods.isRightButtonDown())
                {
                    juce::PopupMenu menu;
                    menu.addSectionHeader ("Punch & Roll");
                    menu.addItem (1, "3 s pre-roll / 15 ms crossfade");
                    menu.addItem (2, "1 s pre-roll / 5 ms crossfade");
                    menu.addItem (3, "10 s pre-roll / 100 ms crossfade");
                    menu.addSeparator();
                    menu.addSectionHeader ("Slate Active Take");
                    menu.addItem (10, "Take A - Intense");
                    menu.addItem (11, "Take B - Dry");
                    menu.addItem (12, "Take C - Alternate");

                    juce::Component::SafePointer<ArrangementView> safeThis (this);
                    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                        [safeThis, track, takes] (int chosenId)
                    {
                        if (safeThis == nullptr || safeThis->edit == nullptr || track == nullptr)
                            return;

                        if (chosenId == 1)      RecordingManager::configurePunchAndRoll (3.0, 15.0);
                        else if (chosenId == 2) RecordingManager::configurePunchAndRoll (1.0, 5.0);
                        else if (chosenId == 3) RecordingManager::configurePunchAndRoll (10.0, 100.0);
                        else if (chosenId >= 10 && chosenId <= 12)
                        {
                            int active = 0;
                            for (int t = 0; t < takes.size(); ++t)
                                if (takes[t].active)
                                    active = t;
                            const char* labels[] { "Take A - Intense", "Take B - Dry", "Take C - Alternate" };
                            RecordingManager::tagTakeSlate (*safeThis->edit, *track, active, labels[chosenId - 10]);
                        }
                        safeThis->repaint();
                    });
                }
                else if (e.mods.isShiftDown())
                {
                    RecordingManager::flattenCompToClip (
                        *edit, *track, takes[0].startBeat, takes[0].endBeat, 10.0);
                }
                else
                {
                    int active = 0;
                    for (int t = 0; t < takes.size(); ++t)
                        if (takes[t].active)
                            active = t;
                    RecordingManager::selectActiveTake (*edit, *track, 0, (active + 1) % takes.size());
                }
                repaint();
            }
            return;
        }

        if (e.mods.isRightButtonDown())
        {
            juce::PopupMenu tm;
            tm.addSectionHeader (track->getName());
            tm.addItem (1, "Rename Track (+ Suffix)");
            tm.addItem (2, "Bounce Track to Stem...");
            tm.addItem (3, "Delete Track", tracks.size() > 1);
            juce::Component::SafePointer<ArrangementView> safeThis (this);
            tm.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                [safeThis, trackIdx] (int choice)
                {
                    if (safeThis == nullptr || safeThis->edit == nullptr) return;
                    auto tlist = te::getAudioTracks (*safeThis->edit);
                    if (! juce::isPositiveAndBelow (trackIdx, tlist.size())) return;
                    auto* tr = tlist[trackIdx];
                    bool mutated = true;
                    if (choice == 1)
                    {
                        safeThis->edit->getUndoManager().beginNewTransaction ("Rename Track");
                        static const char* roles[] = { "Lead", "Drums", "Bass", "Guitar", "Vox", "FX" };
                        tr->setName (juce::String (roles[(trackIdx + tr->getName().length()) % 6]) + " " + juce::String (trackIdx + 1));
                    }
                    else if (choice == 2)
                    {
                        const auto outStem = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                                 .getNonexistentChildFile (tr->getName() + "_stem", ".wav", false);

                        // Audit A-m3: the stem renders on the shared pool
                        // with a modal progress window, so the UI stays live
                        // and the user can cancel; a cancelled bounce adds
                        // no track and no undo entry.
                        RenderProgressWindow progressWindow ("Bouncing Track to Stem...");
                        progressWindow.showModal();

                        MixdownExporter::RenderOptions options;
                        options.onProgress = progressWindow.makeProgressCallback();

                        const auto outcome = MixdownExporter::renderTrackStem (*safeThis->edit, trackIdx,
                                                                               outStem, true, options);
                        progressWindow.dismiss();

                        mutated = (outcome == MixdownExporter::RenderOutcome::succeeded);
                    }
                    else if (choice == 3 && tlist.size() > 1)
                    {
                        safeThis->edit->getUndoManager().beginNewTransaction ("Delete Track");
                        safeThis->edit->deleteTrack (tr);
                    }
                    if (mutated && safeThis->onTimelineMutated)
                        safeThis->onTimelineMutated ("Track updated");
                    safeThis->repaint();
                });
        }

        return;
    }

    // Automation overlay editing inside track lane
    if (automationOverlayEnabled && e.y >= timelineTop && e.x >= headerWidth)
    {
        const auto pts = AutomationManager::getAutomationPoints (*edit, *track, automationParamName);
        int hitIdx = -1;

        for (int idx = 0; idx < static_cast<int> (pts.size()); ++idx)
        {
            const float px = static_cast<float> (getXForBeat (pts[static_cast<size_t> (idx)].beat));
            const float py = static_cast<float> (getYForAutomationValue (pts[static_cast<size_t> (idx)].value, trackIdx));

            if (e.position.getDistanceFrom ({ px, py }) <= 9.0f)
            {
                hitIdx = idx;
                break;
            }
        }

        if (e.mods.isRightButtonDown())
        {
            if (hitIdx >= 0)
            {
                AutomationManager::removeAutomationPointAtIndex (*edit, *track, automationParamName, hitIdx);
                repaint();
            }
            return;
        }

        if (e.mods.isLeftButtonDown())
        {
            if (hitIdx >= 0)
            {
                edit->getUndoManager().beginNewTransaction ("Move Automation Point");
                draggingAutoTrackIdx = trackIdx;
                draggingAutoPointIndex = hitIdx;
                return;
            }

            const double snappedBeat = std::max (0.0, std::floor (getBeatAtX (e.x) * 4.0 + 0.5) / 4.0);
            const float domainVal = getAutomationValueAtY (e.y, trackIdx);
            AutomationManager::setAutomationPoints (*edit, *track, automationParamName,
                                                    { { snappedBeat, domainVal, 0.0f } }, false);
            repaint();
            return;
        }
    }

    // Timeline click -> Smart clip selection, context menu, move, trim & fades
    const double beat = getBeatAtX (e.x);
    const auto timeAtClick = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat));

    for (auto* clip : track->getClips())
    {
        if (clip->getPosition().time.contains (timeAtClick))
        {
            setSelectedClipID (clip->itemID);
            const auto pos = clip->getPosition();
            const double startBeat = edit->tempoSequence.toBeats (pos.getStart()).inBeats();
            const double endBeat   = edit->tempoSequence.toBeats (pos.getEnd()).inBeats();
            const int clipX = getXForBeat (startBeat);
            const int clipW = std::max (12, getXForBeat (endBeat) - clipX);
            const int clipRight = clipX + clipW;

            if (e.mods.isRightButtonDown())
            {
                juce::PopupMenu cm;
                cm.addItem (1, "Split Clip at Playhead (S)");
                cm.addItem (2, "Duplicate Clip (Ctrl+D)");
                cm.addItem (3, "Delete Clip (Del)");
                if (dynamic_cast<te::AudioClipBase*> (clip) != nullptr)
                {
                    cm.addSeparator();
                    cm.addItem (10, "Clip Gain: -6 dB");
                    cm.addItem (11, "Clip Gain: 0 dB");
                    cm.addItem (12, "Clip Gain: +3 dB");
                    cm.addItem (13, "Normalize Clip");
                }
                const auto cid = clip->itemID;
                juce::Component::SafePointer<ArrangementView> safeThis (this);
                cm.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
                    [safeThis, cid] (int chosen)
                    {
                        if (safeThis == nullptr || safeThis->edit == nullptr) return;
                        safeThis->setSelectedClipID (cid);
                        if (chosen == 1)      safeThis->splitSelectedClipAtPlayhead();
                        else if (chosen == 2) safeThis->duplicateSelectedClip();
                        else if (chosen == 3) safeThis->deleteSelectedClip();
                        else if (chosen >= 10 && chosen <= 13)
                        {
                            bool mutated = true;
                            for (auto* tr : te::getAudioTracks (*safeThis->edit))
                                for (auto* c : tr->getClips())
                                    if (c->itemID == cid)
                                        if (auto* ac = dynamic_cast<te::AudioClipBase*> (c))
                                        {
                                            if (chosen == 10) ac->setGainDB (-6.0f);
                                            else if (chosen == 11) ac->setGainDB (0.0f);
                                            else if (chosen == 12) ac->setGainDB (3.0f);
                                            else if (chosen == 13)
                                            {
                                                // Audit A-m3: the normalize
                                                // bounce runs on the shared
                                                // pool with a modal progress
                                                // window; a cancelled bounce
                                                // changes nothing.
                                                RenderProgressWindow progressWindow ("Normalizing Clip...");
                                                progressWindow.showModal();

                                                MixdownExporter::RenderOptions options;
                                                options.onProgress = progressWindow.makeProgressCallback();

                                                mutated = WaveformEditorComponent::applyBounceToTakeDsp (
                                                    *safeThis->edit, cid, WaveformEditorComponent::DspOperation::normalize,
                                                    0.0, 1.0, WaveformEditorComponent::getDefaultTakesDirectory ({}),
                                                    nullptr, options);
                                                progressWindow.dismiss();
                                            }
                                        }
                            if (mutated && safeThis->onTimelineMutated)
                                safeThis->onTimelineMutated ("Updated audio clip");
                            safeThis->repaint();
                        }
                    });
                return;
            }

            if (e.mods.isLeftButtonDown())
            {
                edit->getUndoManager().beginNewTransaction ("Edit Clip");
                draggingClipID = clip->itemID;
                dragAnchorBeat = beat;
                origClipStartBeat = startBeat;
                origClipEndBeat = endBeat;
                const bool isAudio = (dynamic_cast<te::AudioClipBase*> (clip) != nullptr);
                if (isAudio && e.y <= top + 14 && std::abs (e.x - clipX) <= 10)
                    clipDragMode = ClipDragMode::fadeIn;
                else if (isAudio && e.y <= top + 14 && std::abs (e.x - clipRight) <= 10)
                    clipDragMode = ClipDragMode::fadeOut;
                else if (std::abs (e.x - clipX) <= 6)
                    clipDragMode = ClipDragMode::trimLeft;
                else if (std::abs (e.x - clipRight) <= 6)
                    clipDragMode = ClipDragMode::trimRight;
                else
                    clipDragMode = ClipDragMode::moveClip;
            }
            return;
        }
    }
}

void ArrangementView::mouseDrag (const juce::MouseEvent& e)
{
    if (edit == nullptr)
        return;

    if (clipDragMode != ClipDragMode::none && draggingClipID.isValid())
    {
        te::Clip* target = nullptr;
        for (auto* tr : te::getAudioTracks (*edit))
            for (auto* c : tr->getClips())
                if (c->itemID == draggingClipID)
                    target = c;
        if (target == nullptr)
            return;

        const double deltaBeats = getBeatAtX (e.x) - dragAnchorBeat;
        const double snappedDelta = e.mods.isAltDown()
            ? deltaBeats
            : std::round (deltaBeats * 4.0) / 4.0;

        if (clipDragMode == ClipDragMode::moveClip)
        {
            const double newStart = std::max (0.0, origClipStartBeat + snappedDelta);
            target->setStart (edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (newStart)), false, true);
        }
        else if (clipDragMode == ClipDragMode::trimLeft)
        {
            const double newStart = juce::jlimit (0.0, std::max (0.0, origClipEndBeat - 0.25), origClipStartBeat + snappedDelta);
            target->setStart (edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (newStart)), true, false);
        }
        else if (clipDragMode == ClipDragMode::trimRight)
        {
            const double newEnd = std::max (origClipStartBeat + 0.25, origClipEndBeat + snappedDelta);
            target->setEnd (edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (newEnd)), true);
        }
        else if (auto* ac = dynamic_cast<te::AudioClipBase*> (target))
        {
            const double curBeat = getBeatAtX (e.x);
            if (clipDragMode == ClipDragMode::fadeIn)
            {
                const double fadeBeats = juce::jlimit (0.0, (origClipEndBeat - origClipStartBeat) * 0.5, curBeat - origClipStartBeat);
                const double fadeSec = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (fadeBeats)).inSeconds();
                ac->setFadeIn (tracktion::TimeDuration::fromSeconds (fadeSec));
            }
            else if (clipDragMode == ClipDragMode::fadeOut)
            {
                const double fadeBeats = juce::jlimit (0.0, (origClipEndBeat - origClipStartBeat) * 0.5, origClipEndBeat - curBeat);
                const double fadeSec = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (fadeBeats)).inSeconds();
                ac->setFadeOut (tracktion::TimeDuration::fromSeconds (fadeSec));
            }
        }
        repaint();
        return;
    }

    if (! automationOverlayEnabled || draggingAutoTrackIdx < 0 || draggingAutoPointIndex < 0)
        return;

    auto tracks = te::getAudioTracks (*edit);
    if (! juce::isPositiveAndBelow (draggingAutoTrackIdx, tracks.size()))
        return;

    const double newBeat = std::max (0.0, std::floor (getBeatAtX (e.x) * 4.0 + 0.5) / 4.0);
    const float newVal = getAutomationValueAtY (e.y, draggingAutoTrackIdx);
    AutomationManager::moveAutomationPointAtIndex (*edit, *tracks[draggingAutoTrackIdx], automationParamName,
                                                  draggingAutoPointIndex, newBeat, newVal, &draggingAutoPointIndex);
    repaint();
}

void ArrangementView::mouseUp (const juce::MouseEvent&)
{
    if (clipDragMode != ClipDragMode::none && onTimelineMutated)
        onTimelineMutated ("Clip edited");
    clipDragMode = ClipDragMode::none;
    draggingClipID = {};
    draggingAutoTrackIdx = -1;
    draggingAutoPointIndex = -1;
}

bool ArrangementView::splitSelectedClipAtPlayhead()
{
    if (edit == nullptr || ! selectedClipID.isValid())
        return false;
    const auto splitTime = edit->getTransport().getPosition();
    for (auto* tr : te::getAudioTracks (*edit))
    {
        for (auto* c : tr->getClips())
        {
            if (c->itemID == selectedClipID && c->getPosition().time.contains (splitTime))
            {
                edit->getUndoManager().beginNewTransaction ("Split Clip");
                tr->splitClip (*c, splitTime);
                if (onTimelineMutated) onTimelineMutated ("Split clip at playhead");
                repaint();
                return true;
            }
        }
    }
    return false;
}

bool ArrangementView::deleteSelectedClip()
{
    if (edit == nullptr || ! selectedClipID.isValid())
        return false;
    for (auto* tr : te::getAudioTracks (*edit))
    {
        for (auto* c : tr->getClips())
        {
            if (c->itemID == selectedClipID)
            {
                edit->getUndoManager().beginNewTransaction ("Delete Clip");
                c->removeFromParent();
                selectedClipID = {};
                if (onTimelineMutated) onTimelineMutated ("Deleted clip");
                repaint();
                return true;
            }
        }
    }
    return false;
}

bool ArrangementView::duplicateSelectedClip()
{
    if (edit == nullptr || ! selectedClipID.isValid())
        return false;
    for (auto* tr : te::getAudioTracks (*edit))
    {
        for (auto* c : tr->getClips())
        {
            if (c->itemID == selectedClipID)
            {
                const auto pos = c->getPosition();
                const double lenSec = pos.getLength().inSeconds();
                const tracktion::TimeRange destRange { pos.getEnd(), pos.getEnd() + tracktion::TimeDuration::fromSeconds (lenSec) };
                edit->getUndoManager().beginNewTransaction ("Duplicate Clip");
                if (auto* mc = dynamic_cast<te::MidiClip*> (c))
                {
                    if (auto* copy = dynamic_cast<te::MidiClip*> (tr->insertNewClip (te::TrackItem::Type::midi, mc->getName(), destRange, nullptr)))
                    {
                        for (auto* n : mc->getSequence().getNotes())
                            copy->getSequence().addNote (n->getNoteNumber(), n->getStartBeat(), n->getLengthBeats(),
                                                         n->getVelocity(), n->getColour(), &edit->getUndoManager());
                        setSelectedClipID (copy->itemID);
                    }
                }
                else if (auto* wc = dynamic_cast<te::WaveAudioClip*> (c))
                {
                    const auto f = wc->getSourceFileReference().getFile();
                    if (f.existsAsFile())
                    {
                        if (auto copy = tr->insertWaveClip (wc->getName(), f, { destRange, tracktion::TimeDuration::fromSeconds (0.0) }, false))
                            setSelectedClipID (copy->itemID);
                    }
                }
                if (onTimelineMutated) onTimelineMutated ("Duplicated clip");
                repaint();
                return true;
            }
        }
    }
    return false;
}

bool ArrangementView::handleKeyPress (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        return deleteSelectedClip();
    if (key.getKeyCode() == 'S' || key.getKeyCode() == 's')
        return splitSelectedClipAtPlayhead();
    if (key.getModifiers().isCommandDown() && (key.getKeyCode() == 'D' || key.getKeyCode() == 'd'))
        return duplicateSelectedClip();
    return false;
}

bool ArrangementView::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const auto ext = juce::File (f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".flac" || ext == ".ogg" || ext == ".aiff" || ext == ".mp3" || ext == ".mid" || ext == ".midi")
            return true;
    }
    return false;
}

void ArrangementView::filesDropped (const juce::StringArray& files, int x, int y)
{
    if (edit == nullptr || files.isEmpty())
        return;

    int trackIdx = getTrackIndexAtY (y);
    auto tracks = te::getAudioTracks (*edit);
    if (trackIdx < 0)
        trackIdx = juce::jmax (0, tracks.size() - 1);
    if (trackIdx >= tracks.size())
    {
        edit->ensureNumberOfAudioTracks (trackIdx + 1);
        tracks = te::getAudioTracks (*edit);
    }
    if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
        return;

    auto* targetTrack = tracks[trackIdx];
    double cursorBeat = std::max (0.0, std::floor (getBeatAtX (x) * 4.0 + 0.5) / 4.0);
    auto& um = edit->getUndoManager();
    um.beginNewTransaction ("Drop Audio/MIDI Files");

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();

    for (const auto& path : files)
    {
        const juce::File file (path);
        if (! file.existsAsFile()) continue;
        const auto ext = file.getFileExtension().toLowerCase();
        if (ext == ".mid" || ext == ".midi")
        {
            juce::FileInputStream fis (file);
            juce::MidiFile mf;
            if (fis.openedOk() && mf.readFrom (fis))
            {
                mf.convertTimestampTicksToSeconds();
                const auto startTime = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (cursorBeat));
                const auto endTime = startTime + tracktion::TimeDuration::fromSeconds (std::max (2.0, mf.getLastTimestamp() + 0.5));
                if (auto* mc = dynamic_cast<te::MidiClip*> (targetTrack->insertNewClip (
                        te::TrackItem::Type::midi, file.getFileNameWithoutExtension(), { startTime, endTime }, nullptr)))
                {
                    for (int t = 0; t < mf.getNumTracks(); ++t)
                    {
                        const auto* seq = mf.getTrack (t);
                        for (int i = 0; i < seq->getNumEvents(); ++i)
                        {
                            const auto* ev = seq->getEventPointer (i);
                            if (ev->message.isNoteOn() && ev->noteOffObject != nullptr)
                            {
                                const double b0 = edit->tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (ev->message.getTimeStamp())).inBeats();
                                const double b1 = edit->tempoSequence.toBeats (tracktion::TimePosition::fromSeconds (ev->noteOffObject->message.getTimeStamp())).inBeats();
                                mc->getSequence().addNote (ev->message.getNoteNumber(),
                                    tracktion::BeatPosition::fromBeats (std::max (0.0, b0)),
                                    tracktion::BeatDuration::fromBeats (std::max (0.125, b1 - b0)),
                                    ev->message.getVelocity(), 0, &um);
                            }
                        }
                    }
                    setSelectedClipID (mc->itemID);
                }
            }
        }
        else
        {
            double lenSec = 4.0;
            if (auto reader = std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (file)))
                if (reader->sampleRate > 0.0 && reader->lengthInSamples > 0)
                    lenSec = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;
            const auto startTime = edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (cursorBeat));
            const auto endTime = startTime + tracktion::TimeDuration::fromSeconds (lenSec);
            if (auto clip = targetTrack->insertWaveClip (file.getFileNameWithoutExtension(), file,
                                                         { { startTime, endTime }, tracktion::TimeDuration::fromSeconds (0.0) }, false))
            {
                clip->getSourceFileReference().setToFile (file, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
                setSelectedClipID (clip->itemID);
            }
        }
        cursorBeat += 4.0;
    }

    if (onTimelineMutated) onTimelineMutated ("Imported dropped file(s)");
    repaint();
}

void ArrangementView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (e.mods.isCtrlDown())
    {
        if (wheel.deltaY > 0.0f) zoomAround (e.x, 1.25f);
        else if (wheel.deltaY < 0.0f) zoomAround (e.x, 1.0f / 1.25f);
        return;
    }

    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > 0.0f)
    {
        const double delta = (std::abs (wheel.deltaX) > 0.0f) ? -wheel.deltaX : -wheel.deltaY;
        setHorizontalScrollBeats (horizontalScrollBeats + delta * 2.0);
        return;
    }

    if (std::abs (wheel.deltaY) > 0.0f)
    {
        const int maxScroll = getMaxVerticalScrollPx();
        if (maxScroll > 0)
        {
            const int stepPx = juce::roundToInt (-wheel.deltaY * 120.0f);
            setVerticalScrollOffsetPx (verticalScrollOffsetPx + stepPx);
        }
    }
}

void ArrangementView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (edit == nullptr || e.x < headerWidth || e.y < timelineTop)
        return;

    const int trackIdx = getTrackIndexAtY (e.y);
    auto tracks = te::getAudioTracks (*edit);

    if (! juce::isPositiveAndBelow (trackIdx, tracks.size()))
        return;

    auto* track = tracks[trackIdx];
    const double clickedBeat = getBeatAtX (e.x);
    const double barStartBeat = std::floor (clickedBeat / 4.0) * 4.0;

    const tracktion::TimeRange newRange {
        edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (barStartBeat)),
        edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (barStartBeat + 4.0))
    };

    // Only create if nothing already occupies this range
    for (auto* existing : track->getClips())
        if (existing->getPosition().time.overlaps (newRange))
            return;

    if (auto* newClip = dynamic_cast<te::MidiClip*> (
            track->insertNewClip (te::TrackItem::Type::midi,
                                  "Pattern " + juce::String (track->getClips().size() + 1),
                                  newRange,
                                  nullptr)))
    {
        setSelectedClipID (newClip->itemID);
    }
}
