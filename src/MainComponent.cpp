#include "MainComponent.h"
#include "RenderProgressWindow.h"

#include "ExportPathGuard.h"
#include "HardwareRackPlugins.h"
#include "SidechainCompressorPlugin.h"
#include "VocalPitchTunerPlugins.h"
#include "LanCompanionController.h"
#include "CommandPaletteComponent.h"

// B-M1: the CustomScanner type is not in the tracktion_engine umbrella
// header — it lives in plugins/tracktion_PluginScanHelpers.h (included by
// PluginManager.cpp, not by tracktion_engine.h). It must be included after
// tracktion_engine.h (via MainComponent.h above); the header itself has no
// includes and relies on the umbrella header.
#include <tracktion_engine/plugins/tracktion_PluginScanHelpers.h>

#include <juce_audio_utils/juce_audio_utils.h>
#include <cmath>
#include <iostream>

//==============================================================================
// Owned, Interruptible Background VST3 Scanner (Cooperative Cancellation)
//==============================================================================
// B-M1: the scan now runs through Tracktion's out-of-process path instead
// of a bespoke in-process juce::PluginDirectoryScanner. The thread, the
// generation guard, the cancel semantics and the never-publish-partial
// rule are unchanged — only what drives the scan changed:
//   - the thread-local list gets its own CustomScanner (the engine's list
//     already has one, installed by PluginManager::initialise(); the
//     thread-local list needs its own because the scan must not mutate
//     the engine's list from a worker thread). The CustomScanner reads the
//     engine list's types for keepUpdateTimesOfUnchangedPlugins — a read
//     only; the engine list is mutated on the message thread only at
//     publish time (after this thread has finished) and at startup.
//   - the scanner gets a real dead-man's-pedal file (was juce::File()):
//     JUCE writes the file being scanned into it and removes it on
//     success, so a leftover entry means the app died mid-scan.
//   - the thread-local list inherits the engine list's blacklist at scan
//     start (passed in from the message thread — no worker-thread read of
//     the engine list). A file the CustomScanner fails (child crash after
//     Tracktion's second-chance retry) lands in the thread-local list's
//     blacklist automatically (KnownPluginList::scanAndAddFile), is
//     serialised into the publish XML, and is skipped on the next scan
//     without re-launching a child (scanAndAddFile returns false early
//     for blacklisted files).
// Deviation from the audit plan's letter, not its intent: the plan says
// "replace Vst3ScanThread ... with knownPluginList.scan(...)". There is
// no KnownPluginList::scan() API at the pin — the scan is driven by
// PluginDirectoryScanner::scanNextFile -> list.scanAndAddFile -> the
// installed CustomScanner — and scanning directly into the engine's list
// from a worker thread would race the message thread. The thread stays;
// the scanner driving it is Tracktion's.
class MainComponent::Vst3ScanThread : public juce::Thread
{
public:
    explicit Vst3ScanThread (MainComponent& ownerComponent, int generationToUse,
                             juce::StringArray blacklistedFilesToInherit,
                             juce::File pedalFileToUse)
        : juce::Thread ("Vst3ScanThread"),
          safeOwner (&ownerComponent),
          generation (generationToUse),
          inheritedBlacklist (std::move (blacklistedFilesToInherit)),
          pedalFile (std::move (pedalFileToUse))
    {
    }

    void run() override
    {
        struct FinishGuard
        {
            explicit FinishGuard (std::atomic<bool>& f) : flag (f) { flag.store (false); }
            ~FinishGuard() { flag.store (true); }
            std::atomic<bool>& flag;
        } finishGuard (scanFinished);

        juce::VST3PluginFormat vst3Format;
        const juce::FileSearchPath searchPaths = vst3Format.getDefaultLocationsToSearch();

        // The thread is owned by the MainComponent, but the SafePointer
        // check is free insurance against a use-after-free of the engine.
        auto safeTarget = safeOwner;
        if (safeTarget == nullptr)
            return;

        juce::KnownPluginList threadLocalList;

        // B-M1: the OOP scan driver for this list, plus the leftover-pedal
        // adoption (a file the app died on is blacklisted before the scan
        // starts, so it is skipped, not retried).
        threadLocalList.setCustomScanner (
            std::make_unique<tracktion::PluginScanHelpers::CustomScanner> (safeTarget->engine));
        for (const auto& f : inheritedBlacklist)
            threadLocalList.addToBlacklist (f);
        juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (threadLocalList, pedalFile);

        juce::PluginDirectoryScanner scanner (
            threadLocalList,
            vst3Format,
            searchPaths,
            true,
            pedalFile);

        juce::String currentPlugin;
        int skippedBlacklisted = 0;

        while (! threadShouldExit())
        {
            // B-M1: a blacklisted file is skipped without ever handing it
            // to the scanner (no child process launched for it) and counts
            // toward the completion status note below.
            const auto nextFile = scanner.getNextPluginFileThatWillBeScanned();
            if (nextFile.isNotEmpty() && threadLocalList.getBlacklistedFiles().contains (nextFile))
            {
                ++skippedBlacklisted;
                if (! scanner.skipNextFile())
                    break;
                continue;
            }

            if (! scanner.scanNextFile (true, currentPlugin))
                break;

            const juce::String pluginNameCopy = currentPlugin;

            juce::MessageManager::callAsync ([safeTarget, pluginNameCopy]
            {
                if (safeTarget != nullptr)
                    safeTarget->statusLabel.setText ("Scanning: " + pluginNameCopy,
                                                     juce::dontSendNotification);
            });
        }

        // Cancelled: never publish a partial list or write the cache file.
        if (threadShouldExit())
            return;

        // B-M1: let the CustomScanner finish cleanly (resets its master
        // process so the child exits, fires scanCompletedCallback if set).
        threadLocalList.scanFinished();

        auto xmlSnapshot = threadLocalList.createXml();

        // Capture this scan's generation: a publish posted by a superseded scan
        // must not overwrite a newer scan's results or re-enable its button.
        juce::MessageManager::callAsync ([safeTarget, xml = std::move (xmlSnapshot), gen = generation,
                                          skipped = skippedBlacklisted]() mutable
        {
            if (safeTarget == nullptr || safeTarget->isScanAbortRequested()
                || gen != safeTarget->scanGeneration.load())
                return;

            auto& knownList = safeTarget->engine.getPluginManager().knownPluginList;
            knownList.clear();

            if (xml != nullptr)
                knownList.recreateFromXml (*xml);

            safeTarget->saveCachedPlugins();
            safeTarget->mixerComponent.rebuildStrips();
            safeTarget->modularRackComponent.refresh();

            safeTarget->scanPluginsButton.setEnabled (true);
            auto status = "VST3 Scan Complete. Found " + juce::String (knownList.getNumTypes()) + " plugins.";
            if (skipped > 0)
                status += " Skipped " + juce::String (skipped) + " blacklisted.";
            safeTarget->statusLabel.setText (status, juce::dontSendNotification);
        });
    }

    bool isFinished() const noexcept { return scanFinished.load(); }

private:
    juce::Component::SafePointer<MainComponent> safeOwner;
    const int generation;
    const juce::StringArray inheritedBlacklist;
    const juce::File pedalFile;
    std::atomic<bool> scanFinished { false };
};

//==============================================================================
// WO-039: Resizer bar and workspace switcher horizontal swipe detector
//==============================================================================
class MainComponent::SplitterBar : public juce::StretchableLayoutResizerBar,
                                   public juce::SettableTooltipClient
{
public:
    SplitterBar (juce::StretchableLayoutManager* layoutToUse, int itemIndexInLayout,
                 std::function<void()> onMovedCallback)
        : juce::StretchableLayoutResizerBar (layoutToUse, itemIndexInLayout, false),
          onMoved (std::move (onMovedCallback))
    {
        setTooltip ("Drag to resize studio panels");
    }

    ~SplitterBar() override
    {
        onMoved = nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1e2430));
        g.setColour (isMouseOverOrDragging() ? juce::Colour (0xff2dff8f) : juce::Colour (0xff3a4354));
        const float cx = static_cast<float> (getWidth()) * 0.5f;
        const float cy = static_cast<float> (getHeight()) * 0.5f;
        g.fillRoundedRectangle (cx - 24.0f, cy - 1.0f, 48.0f, 2.0f, 1.0f);
    }

    void hasBeenMoved() override
    {
        if (onMoved != nullptr)
            onMoved();
    }

private:
    std::function<void()> onMoved;
};

class MainComponent::WorkspaceSwipeListener : public juce::MouseListener
{
public:
    explicit WorkspaceSwipeListener (MainComponent& ownerComp) : owner (ownerComp) {}

    void mouseDown (const juce::MouseEvent& e) override
    {
        downScreenPos = e.getScreenPosition();
        tracking = true;
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const auto delta = e.getScreenPosition() - downScreenPos;
        if (tracking && std::abs (delta.x) >= 48
            && std::abs (delta.x) > static_cast<int> (std::abs (delta.y) * 1.5))
        {
            // Mouse listeners run after Button::mouseDrag. Clear its down state
            // so releasing a swipe cannot also click a workspace/dock toggle.
            if (auto* button = dynamic_cast<juce::Button*> (e.eventComponent))
                button->setState (juce::Button::buttonNormal);
        }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        if (std::abs (wheel.deltaX) <= std::abs (wheel.deltaY))
            return;
        const auto now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastWheelTime > 300.0)
        {
            wheelDelta = 0.0f;
            wheelLatched = false;
        }
        lastWheelTime = now;
        if (wheelLatched || wheel.isInertial)
            return;
        wheelDelta += wheel.deltaX;
        if (std::abs (wheelDelta) >= 0.25f)
        {
            owner.handleWorkspaceBarSwipe (wheelDelta < 0.0f ? -80 : 80);
            wheelLatched = true;
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! tracking)
            return;
        tracking = false;
        const auto delta = e.getScreenPosition() - downScreenPos;
        if (std::abs (delta.x) >= 48 && std::abs (delta.x) > static_cast<int> (std::abs (delta.y) * 1.5))
            owner.handleWorkspaceBarSwipe (delta.x);
    }

private:
    MainComponent& owner;
    juce::Point<int> downScreenPos;
    bool tracking = false;
    double lastWheelTime = 0.0;
    float wheelDelta = 0.0f;
    bool wheelLatched = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WorkspaceSwipeListener)
};

//==============================================================================
// MainComponent
//==============================================================================
MainComponent::MainComponent()
    : headlessSmokeTest (juce::JUCEApplicationBase::getCommandLineParameters().contains ("--smoke-test"))
{
    setLookAndFeel (&studioLookAndFeel);
    setWantsKeyboardFocus (true);

    if (headlessSmokeTest)
    {
        ownedSmokeLayoutDirectory = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                        .getChildFile ("tcs_layout_" + juce::Uuid().toString());
        customLayoutFile = ownedSmokeLayoutDirectory.getChildFile ("layout.xml");
    }
    addAndMakeVisible (workspaceViewport);
    workspaceViewport.setViewedComponent (&dockedPanelContainer, false);
    workspaceViewport.setScrollBarsShown (true, false);
    workspaceViewport.setScrollBarThickness (12);

    // A live WASAPI real-time callback thread races the rapid headless
    // Edit/RackType teardown that --smoke-test performs, so don't open audio
    // devices on that path.
    if (! headlessSmokeTest)
    {
        engine.getDeviceManager().initialise (2, 2);
        engine.getDeviceManager().deviceManager.addAudioCallback (&studioMonitorCallback);
        monitorCallbackRegistered = true;
    }

    registerCvRackPlugins (engine);
    registerHardwareRackPlugins (engine);
    registerDynamicsPlugins (engine);
    registerGuitarPedalPlugins (engine);
    registerVocalPitchTunerPlugins (engine);
    loadCachedPlugins();

    // Provision the starter riff pack once for interactive sessions. The
    // headless smoke test provisions its own pack into a temp dir instead, so
    // CI never writes into the runner's Documents folder.
    if (! headlessSmokeTest)
    {
        const auto libraryDir = RiffLibrary::getDefaultLibraryDirectory();

        // O-M3: surface a failed seed instead of silently running with an
        // empty library (unwritable root under scoped storage on Android).
        if (! riffLibrary.ensureStarterPack (libraryDir))
            std::cerr << "[SESSION] WARNING: could not create starter pack directory "
                      << libraryDir.getFullPathName() << std::endl;
    }

    // Bind the AI co-producer bridge only for real sessions: --smoke-test binds
    // its own loopback port so parallel/CI runs never collide on 9450.
    if (! headlessSmokeTest)
        ipcServer.startListening (9450);

    ipcServer.onEditMutatedByRpc = [this] (const juce::String& summary)
    {
        if (edit != nullptr)
            bpmSlider.setValue (edit->tempoSequence.getTempo (0)->getBpm(), juce::dontSendNotification);

        arrangementView.repaint();
        pianoRoll.repaint();
        mixerComponent.rebuildStrips();
        modularRackComponent.syncFromEdit();
        waveformEditorComponent.syncFromEdit();
        midiKeyboardDock.syncFromEdit();
        scriptPrompter.syncFromEdit();
        syncTransportControlsFromEdit();
        statusLabel.setText (summary, juce::dontSendNotification);
    };

    // Audit C-01/C-02: ghost.ask / ghost.get_state share the panel's brain
    // instead of running a second Ollama client (or none at all).
    ipcServer.setGhostBrain (&ghostTutorComponent.getBrain());

    // Views
    addAndMakeVisible (arrangementView);
    addAndMakeVisible (pianoRoll);
    addAndMakeVisible (mixerComponent);
    addAndMakeVisible (modularRackComponent);
    addAndMakeVisible (bgmGeneratorComponent);
    addAndMakeVisible (waveformEditorComponent);
    waveformEditorComponent.setVisible (false);
    addAndMakeVisible (midiKeyboardDock);
    midiKeyboardDock.setVisible (false);
    addAndMakeVisible (scriptPrompter);
    scriptPrompter.setVisible (false);
    addAndMakeVisible (gameForgeComponent);
    gameForgeComponent.setVisible (false);
    addAndMakeVisible (rpgSoundboardComponent);
    rpgSoundboardComponent.setVisible (false);
    addAndMakeVisible (ghostTutorComponent);
    ghostTutorComponent.setVisible (false);

    mixerComponent.setRecordingManager (&recordingManager);
    arrangementView.setRecordingManager (&recordingManager);
    arrangementView.onTrackArmChanged = [this] { mixerComponent.rebuildStrips(); };
    arrangementView.onTimelineMutated = [this] (const juce::String& summary)
    {
        pianoRoll.setTarget (edit.get(), arrangementView.getSelectedClipID());
        waveformEditorComponent.setTarget (edit.get(), arrangementView.getSelectedClipID());
        mixerComponent.rebuildStrips();
        markSessionDirty();
        statusLabel.setText (summary, juce::dontSendNotification);
    };

    midiKeyboardDock.getStepBeatsCallback = [this]
    {
        return pianoRoll.getSnapDivision();
    };

    midiKeyboardDock.onLiveMidiMessage = [this] (const juce::MidiMessage& msg)
    {
        recordingManager.captureLiveMidiMessage (msg);
    };

    recordingManager.onRecordingStateChanged = [this] (const juce::String& status)
    {
        recordButton.setToggleState (recordingManager.isRecording(), juce::dontSendNotification);
        arrangementView.repaint();
        pianoRoll.repaint();
        mixerComponent.rebuildStrips();
        syncTransportControlsFromEdit();
        statusLabel.setText (status, juce::dontSendNotification);
    };

    midiKeyboardDock.onNotesRecorded = [this]
    {
        arrangementView.repaint();
        pianoRoll.repaint();
        updateTransportPositionReadout();
    };

    arrangementView.onClipSelected = [this] (tracktion::EditItemID clipID)
    {
        pianoRoll.setTarget (edit.get(), clipID);
        waveformEditorComponent.setTarget (edit.get(), clipID);
    };

    arrangementView.onLoopChanged = [this]
    {
        syncTransportControlsFromEdit();
    };

    waveformEditorComponent.getTakesDirectoryCallback = [this]
    {
        return WaveformEditorComponent::getDefaultTakesDirectory (currentEditFile);
    };

    // RPC bounces land in the same session Takes directory as UI bounces.
    ipcServer.getTakesDirectoryCallback = [this]
    {
        return WaveformEditorComponent::getDefaultTakesDirectory (currentEditFile);
    };

    // RPC exports must never overwrite the open project file (recon6
    // Q-02): the guard reads the live path through this callback, mirroring
    // the Takes-directory callback above.
    ipcServer.getProjectFileCallback = [this]
    {
        return currentEditFile;
    };

    // Q-09: the RPC audit log (ipc-audit.log) lives under the studio root
    // dir — the smoke scratch dir in --smoke-test, so smoke runs never
    // write into the user's real Documents folder.
    ipcServer.getAuditLogDirectoryCallback = [this]
    {
        return getStudioRootDir();
    };

    waveformEditorComponent.onWaveformBounced = [this] (const juce::String& msg)
    {
        arrangementView.repaint();
        statusLabel.setText (msg, juce::dontSendNotification);
    };

    waveformEditorComponent.onTranscribedToMidi = [this] (int /*trackIdx*/, tracktion::EditItemID clipID, int noteCount)
    {
        waveEditorToggleButton.setToggleState (false, juce::dontSendNotification);
        waveformEditorComponent.setVisible (false);
        pianoRoll.setVisible (true);

        arrangementView.setSelectedClipID (clipID);
        pianoRoll.setTarget (edit.get(), clipID);
        mixerComponent.rebuildStrips();
        midiKeyboardDock.syncFromEdit();
        markSessionDirty();
        resized();
        statusLabel.setText ("Transcribed " + juce::String (noteCount) + " MIDI notes",
                             juce::dontSendNotification);
    };

    waveformEditorComponent.onMatchFxRequested = [this] (tracktion::EditItemID clipID)
    {
        if (edit == nullptr || ! clipID.isValid())
            return;

        int trackIdx = -1;
        juce::File srcFile;
        auto tracks = te::getAudioTracks (*edit);
        for (int t = 0; t < tracks.size(); ++t)
        {
            for (auto* clip : tracks[t]->getClips())
            {
                if (clip->itemID == clipID)
                {
                    if (auto* wc = dynamic_cast<te::WaveAudioClip*> (clip))
                        srcFile = wc->getSourceFileReference().getFile();
                    trackIdx = t;
                    break;
                }
            }
            if (trackIdx >= 0) break;
        }
        if (trackIdx < 0 || ! srcFile.existsAsFile())
            return;

        const auto fx = tcs::FxFingerprintAnalyzer::analyzeWavFile (srcFile);
        if (! fx.valid)
            return;

        juce::Array<juce::var> chain;
        auto addStep = [&chain] (const juce::String& ptype, std::initializer_list<std::pair<const char*, double>> kvs)
        {
            auto* step = new juce::DynamicObject();
            step->setProperty ("plugin_type", ptype);
            auto* p = new juce::DynamicObject();
            for (const auto& kv : kvs) p->setProperty (kv.first, kv.second);
            step->setProperty ("params", juce::var (p));
            chain.add (juce::var (step));
        };
        if (fx.saturationIndex > 0.25f)
            addStep ("tcs_pedal_overdrive", { { "drive", std::min (18.0, 2.0 + fx.saturationIndex * 14.0) },
                                              { "tone", 1800.0 + fx.highEnergyRatio * 4500.0 }, { "level", 0.72 } });
        else if (fx.saturationIndex > 0.10f)
            addStep ("tcs_analog_tape", { { "drive", 1.5 + fx.saturationIndex * 8.0 }, { "mix", 0.85 } });
        if (fx.crestFactorDb < 9.0f)
            addStep ("tcs_sidechain_comp", { { "thresholdDb", std::max (-36.0, -12.0 - (9.0 - fx.crestFactorDb) * 2.5) },
                                             { "ratio", std::min (12.0, 3.0 + (9.0 - fx.crestFactorDb) * 0.8) }, { "mix", 1.0 } });
        if (fx.stereoWidth > 0.22f)
            addStep ("tcs_pedal_chorus", { { "rate", 1.1 }, { "depth", std::min (0.85, fx.stereoWidth * 1.4) }, { "mix", 0.45 } });
        if (fx.detectedDelayMs >= 80.0f && fx.delayConfidence > 0.35f)
            addStep ("tcs_pedal_delay", { { "timeMs", std::min (950.0, static_cast<double> (fx.detectedDelayMs)) },
                                          { "feedback", std::min (0.7, fx.delayConfidence * 0.65) }, { "mix", 0.32 } });
        if (fx.estimatedRt60Sec > 0.45f)
            addStep ("tcs_pedal_reverb", { { "roomSize", std::min (0.92, 0.25 + fx.estimatedRt60Sec * 0.25) },
                                           { "damping", 0.45 }, { "mix", std::min (0.65, 0.15 + fx.estimatedRt60Sec * 0.12) } });
        if (chain.isEmpty())
            addStep ("tcs_analog_tape", { { "drive", 2.0 }, { "mix", 0.5 } });

        auto* rpcParams = new juce::DynamicObject();
        rpcParams->setProperty ("track_index", trackIdx);
        rpcParams->setProperty ("chain", juce::var (chain));
        auto* req = new juce::DynamicObject();
        req->setProperty ("jsonrpc", "2.0");
        req->setProperty ("id", 341);
        req->setProperty ("method", "audio.replicate_fx_chain");
        req->setProperty ("params", juce::var (rpcParams));
        ipcServer.executeJsonRpcOnMessageThread (juce::JSON::toString (juce::var (req), true));
        mixerComponent.rebuildStrips();
    };

    pianoRoll.onSequenceChanged = [this]
    {
        arrangementView.repaint();
        markSessionDirty();
    };
    pianoRoll.onAuditionNote = [this] (int midiNote, bool noteOn)
    {
        if (edit == nullptr) return;
        auto* clip = arrangementView.resolveSelectedClip();
        te::AudioTrack* targetTrack = (clip != nullptr)
            ? dynamic_cast<te::AudioTrack*> (clip->getTrack())
            : nullptr;
        if (targetTrack == nullptr)
        {
            const auto tracks = te::getAudioTracks (*edit);
            if (! tracks.isEmpty())
                targetTrack = tracks.getFirst();
        }
        if (targetTrack == nullptr)
            return;

        const auto msg = noteOn
            ? juce::MidiMessage::noteOn (1, midiNote, 0.85f)
            : juce::MidiMessage::noteOff (1, midiNote);
        targetTrack->injectLiveMidiMessage (msg, te::MPESourceID{});
        recordingManager.captureLiveMidiMessage (msg);
    };

    // Toolbar
    addAndMakeVisible (newButton);
    addAndMakeVisible (openButton);
    addAndMakeVisible (saveButton);
    addAndMakeVisible (saveAsButton);
    exportWavButton.setButtonText ("Export...");
    addAndMakeVisible (exportWavButton);
    addAndMakeVisible (addTrackButton);
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);
    addAndMakeVisible (playButton);
    addAndMakeVisible (rtzButton);
    addAndMakeVisible (stopButton);
    addAndMakeVisible (recordButton);
    addAndMakeVisible (loopToggleButton);
    addAndMakeVisible (clickToggleButton);
    addAndMakeVisible (countInButton);
    addAndMakeVisible (autoToggleButton);
    addAndMakeVisible (scanPluginsButton);
    addAndMakeVisible (getMorePluginsButton);
    addAndMakeVisible (aiBrainButton);
    addAndMakeVisible (guitarTabToggleButton);
    addChildComponent (guitarTabRoll);
    addAndMakeVisible (mixCdToggleButton);
    addChildComponent (mixCdBlenderComponent);
    addAndMakeVisible (stepsToggleButton);
    addChildComponent (stepSequencerComponent);
    addAndMakeVisible (captureMidiButton);
    addAndMakeVisible (mixerToggleButton);
    addAndMakeVisible (rackToggleButton);
    addAndMakeVisible (keysToggleButton);
    addAndMakeVisible (bgmToggleButton);
    addAndMakeVisible (waveEditorToggleButton);
    addAndMakeVisible (audioSettingsButton);
    addAndMakeVisible (bpmSlider);
    addAndMakeVisible (transportPosLabel);
    addAndMakeVisible (statusLabel);

    transportPosLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
    transportPosLabel.setColour (juce::Label::textColourId, juce::Colour (0xff38bdf8));
    transportPosLabel.setJustificationType (juce::Justification::centred);

    bpmSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    bpmSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 48, 18);
    bpmSlider.setRange (40.0, 240.0, 1.0);
    bpmSlider.setValue (124.0, juce::dontSendNotification);

    // Session (after the views exist so attachEdit can bind them)
    const auto defaultFile = getDefaultProjectFile();

    if (defaultFile.existsAsFile())
    {
        juce::String error;

        if (loadSessionFromFileSafely (defaultFile, &error))
            statusLabel.setText ("Loaded: " + currentEditFile.getFileName(), juce::dontSendNotification);
    }

    if (edit == nullptr)
    {
        // The startup file exists but could not be read: preserve it on disk and
        // fall back to a fresh Untitled session rather than overwriting it.
        const bool startupFileUnreadable = defaultFile.existsAsFile();
        const auto target = startupFileUnreadable
                                ? getProjectsDir().getNonexistentChildFile ("Untitled", ".tracktionedit", false)
                                : defaultFile;

        createNewSession (target, true, false);
        saveSession();

        if (startupFileUnreadable)
            statusLabel.setText ("Startup file unreadable; created a new session (original preserved).",
                                 juce::dontSendNotification);
    }

    newButton.onClick = [this]
    {
        juce::Component::SafePointer<MainComponent> safeThis (this);

        guardUnsavedChanges ([safeThis] (bool proceed)
        {
            if (safeThis == nullptr || ! proceed)
                return;

            const auto target = safeThis->getProjectsDir()
                                    .getNonexistentChildFile ("Untitled", ".tracktionedit", false);

            safeThis->createNewSession (target, true, true);
            safeThis->statusLabel.setText ("New session: " + safeThis->currentEditFile.getFileName(),
                                           juce::dontSendNotification);
        });
    };

    openButton.onClick = [this]
    {
        juce::Component::SafePointer<MainComponent> safeThis (this);

        guardUnsavedChanges ([safeThis] (bool proceed)
        {
            if (safeThis == nullptr || ! proceed)
                return;

            safeThis->openSessionDialog();
        });
    };

    saveButton.onClick   = [this] { saveSession(); };
    saveAsButton.onClick = [this] { saveSessionAsDialog(); };
    exportWavButton.onClick = [this] { exportMixdownDialog(); };

    addTrackButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        const auto previouslySelectedClip = arrangementView.getSelectedClipID();

        edit->ensureNumberOfAudioTracks (te::getAudioTracks (*edit).size() + 1);
        auto tracks = te::getAudioTracks (*edit);
        tracks.getLast()->setName ("Track " + juce::String (tracks.size()));

        arrangementView.setEdit (edit.get());

        // setEdit() re-selects the first MIDI clip; restore the user's clip.
        if (previouslySelectedClip.isValid())
        {
            arrangementView.setSelectedClipID (previouslySelectedClip);

            if (arrangementView.resolveSelectedClip() == nullptr)
                arrangementView.setEdit (edit.get());
        }

        markSessionDirty();
        mixerComponent.rebuildStrips();
        midiKeyboardDock.syncFromEdit();
    };

    undoButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        // Guarded: a bare undo() on an empty stack is a silent no-op at best.
        auto& undoManager = edit->getUndoManager();

        if (! undoManager.canUndo())
            return;

        undoManager.undo();
        bpmSlider.setValue (edit->tempoSequence.getTempo (0)->getBpm(), juce::dontSendNotification);
        arrangementView.repaint();
        pianoRoll.repaint();
        mixerComponent.rebuildStrips();
        modularRackComponent.syncFromEdit();
        waveformEditorComponent.syncFromEdit();
        midiKeyboardDock.syncFromEdit();
        syncTransportControlsFromEdit();
        refreshDirtyFromSavedState();
    };

    redoButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        // Guarded so clicking Redo with an empty redo stack is a guaranteed
        // no-op (it must never fall through to an undo).
        auto& undoManager = edit->getUndoManager();

        if (! undoManager.canRedo())
            return;

        undoManager.redo();
        bpmSlider.setValue (edit->tempoSequence.getTempo (0)->getBpm(), juce::dontSendNotification);
        arrangementView.repaint();
        pianoRoll.repaint();
        mixerComponent.rebuildStrips();
        modularRackComponent.syncFromEdit();
        waveformEditorComponent.syncFromEdit();
        midiKeyboardDock.syncFromEdit();
        syncTransportControlsFromEdit();
        refreshDirtyFromSavedState();
    };

    playButton.onClick = [this]
    {
        if (edit != nullptr)
            edit->getTransport().play (false);
    };

    rtzButton.onClick = [this]
    {
        if (edit != nullptr)
        {
            edit->getTransport().setPosition (tracktion::TimePosition::fromSeconds (0.0));
            arrangementView.repaint();
        }
    };

    stopButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        if (recordingManager.isRecording())
            recordingManager.stopRecording();
        else
            edit->getTransport().stop (false, false);
    };

    recordButton.setClickingTogglesState (false);
    recordButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffdc2626));
    recordButton.setTooltip ("Start or stop live audio/MIDI recording");
    recordButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        if (recordingManager.isRecording())
            recordingManager.stopRecording();
        else
            recordingManager.startRecording();
    };

    loopToggleButton.setClickingTogglesState (true);
    loopToggleButton.setToggleState (false, juce::dontSendNotification);
    loopToggleButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        const bool enabled = loopToggleButton.getToggleState();
        auto& transport = edit->getTransport();

        if (enabled && transport.getLoopRange().isEmpty())
        {
            transport.setLoopRange ({
                tracktion::TimePosition::fromSeconds (0.0),
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (16.0))
            });
        }

        transport.looping = enabled;
        arrangementView.repaint();
        statusLabel.setText (enabled ? "Loop enabled" : "Loop disabled", juce::dontSendNotification);
    };

    clickToggleButton.setClickingTogglesState (true);
    clickToggleButton.setToggleState (false, juce::dontSendNotification);
    clickToggleButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        const bool enabled = clickToggleButton.getToggleState();
        edit->clickTrackGain = 0.7f;
        edit->clickTrackEmphasiseBars = true;
        edit->clickTrackEnabled = enabled;
        statusLabel.setText (enabled ? "Metronome Click: ON" : "Metronome Click: OFF", juce::dontSendNotification);
    };

    countInButton.setClickingTogglesState (true);
    countInButton.setToggleState (false, juce::dontSendNotification);
    countInButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff0284c7));
    countInButton.setTooltip ("Toggle 1-bar pre-roll count-in before recording");
    countInButton.onClick = [this]
    {
        if (edit == nullptr)
            return;

        const int bars = countInButton.getToggleState() ? 1 : 0;
        RecordingManager::setCountInBars (*edit, bars);
        statusLabel.setText (bars > 0 ? "Count-In: 1 Bar" : "Count-In: OFF", juce::dontSendNotification);
    };

    autoToggleButton.setClickingTogglesState (true);
    autoToggleButton.setToggleState (false, juce::dontSendNotification);
    autoToggleButton.setTooltip ("Show drawable track automation curves on timeline");
    autoToggleButton.onClick = [this]
    {
        const bool on = autoToggleButton.getToggleState();
        arrangementView.setAutomationOverlayEnabled (on);
        statusLabel.setText (on ? "Automation Overlay: ON" : "Automation Overlay: OFF", juce::dontSendNotification);
    };

    scanPluginsButton.onClick = [this] { startVst3Scan(); };
    getMorePluginsButton.onClick = [this]
    {
        auto panel = std::make_unique<PluginLinksComponent>();
        panel->onRescan = [this] { startVst3Scan(); };
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (panel.release());
        options.content->setSize (640, 490);
        options.dialogTitle = "Get More Plugins";
        options.dialogBackgroundColour = juce::Colour (0xff11151c);
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = false;
        options.resizable = false;
        options.launchAsync();
    };
    aiBrainButton.onClick = [this]
    {
        auto panel = std::make_unique<AiBrainSettingsComponent>();
        // WO-032 Phase B: the dialog is a separate top-level window, so it
        // does NOT inherit MainComponent's look-and-feel — style it explicitly.
        panel->setLookAndFeel (&studioLookAndFeel);
        juce::DialogWindow::LaunchOptions options;
        options.content.setOwned (panel.release());
        options.content->setSize (520, 320);
        options.dialogTitle = "AI Brain Settings";
        options.dialogBackgroundColour = juce::Colour (0xff11151c);
        options.escapeKeyTriggersCloseButton = true;
        options.useNativeTitleBar = false;
        options.resizable = false;
        options.launchAsync();
    };

    guitarTabToggleButton.setClickingTogglesState (true);
    guitarTabToggleButton.onClick = [this]
    {
        guitarTabRoll.setVisible (guitarTabToggleButton.getToggleState());
        resized();
    };
    guitarTabRoll.onSolve = [this] (const juce::String& tuning)
    {
        if (edit == nullptr)
            return;
        auto tracks = te::getAudioTracks (*edit);
        int selTrack = 0;
        const auto selectedClip = arrangementView.getSelectedClipID();
        if (selectedClip.isValid())
        {
            for (int ti = 0; ti < tracks.size(); ++ti)
                for (auto* clip : tracks[ti]->getClips())
                    if (clip->itemID == selectedClip)
                        selTrack = ti;
        }
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 331);
        request->setProperty ("method", "guitar.solve_tab");
        auto* params = new juce::DynamicObject();
        params->setProperty ("track_index", selTrack);
        params->setProperty ("tuning", tuning);
        request->setProperty ("params", juce::var (params));
        juce::var parsed;
        const auto response = ipcServer.executeJsonRpcOnMessageThread (
            juce::JSON::toString (juce::var (request), true));
        if (juce::JSON::parse (response, parsed).wasOk()
            && parsed.getProperty ("result", juce::var()).isObject())
        {
            const auto& result = parsed["result"];
            const auto solvedTuning = tcs::GuitarTabSolver::findTuningByName (tuning.toStdString());
            std::vector<tcs::TabNoteSolved> solvedNotes;
            if (const auto* arr = result.getProperty ("notes", juce::var()).getArray())
            {
                for (const auto& item : *arr)
                {
                    tcs::TabNoteSolved n;
                    n.stringIndex = static_cast<int> (item.getProperty ("string", 0));
                    n.fret = static_cast<int> (item.getProperty ("fret", 0));
                    n.midiNote = static_cast<int> (item.getProperty ("midi", 60));
                    n.startBeat = static_cast<double> (item.getProperty ("start_beat", 0.0));
                    n.durationBeats = static_cast<double> (item.getProperty ("duration_beats", 0.5));
                    solvedNotes.push_back (n);
                }
            }
            guitarTabRoll.setSolvedTab (solvedNotes, solvedTuning);
            guitarTabRoll.setAsciiTab (result.getProperty ("ascii_tab", "").toString());
        }
    };
    guitarTabRoll.onExport = [this] (const juce::String& text)
    {
        if (text.isEmpty())
            return;
        activeFileChooser = std::make_unique<juce::FileChooser> ("Export ASCII Tab", juce::File {}, "*.txt");
        juce::Component::SafePointer<MainComponent> safeThis (this);
        activeFileChooser->launchAsync (
            juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                | juce::FileBrowserComponent::warnAboutOverwriting,
            [safeThis, text] (const juce::FileChooser& chooser)
            {
                if (safeThis == nullptr) return;
                auto file = chooser.getResult();
                if (file != juce::File())
                {
                    if (! file.hasFileExtension (".txt"))
                        file = file.withFileExtension (".txt");
                    file.replaceWithText (text);
                    safeThis->statusLabel.setText ("Exported tab: " + file.getFileName(), juce::dontSendNotification);
                }
            });
    };

    mixerToggleButton.setClickingTogglesState (true);
    mixerToggleButton.setToggleState (true, juce::dontSendNotification);
    mixerToggleButton.onClick = [this]
    {
        setPanelVisible (DetachablePanel::mixer, mixerToggleButton.getToggleState());
        resized();
        saveLayoutState();
    };

    mixerComponent.onMixerChanged = [this] { arrangementView.repaint(); };

    rackToggleButton.setClickingTogglesState (true);
    rackToggleButton.setToggleState (true, juce::dontSendNotification);
    rackToggleButton.onClick = [this]
    {
        setPanelVisible (DetachablePanel::rack, rackToggleButton.getToggleState());
        resized();
        saveLayoutState();
    };

    bgmToggleButton.setClickingTogglesState (true);
    bgmToggleButton.setToggleState (true, juce::dontSendNotification);
    bgmToggleButton.onClick = [this]
    {
        bgmGeneratorComponent.setVisible (bgmToggleButton.getToggleState());
        resized();
        saveLayoutState();
    };

    bgmGeneratorComponent.onBgmGenerated = [this] (int clipsCreated)
    {
        arrangementView.repaint();
        mixerComponent.rebuildStrips();
        waveformEditorComponent.syncFromEdit();
        midiKeyboardDock.syncFromEdit();
        statusLabel.setText ("BGM Generated (" + juce::String (clipsCreated) + " riff clips)",
                             juce::dontSendNotification);
    };

    keysToggleButton.setClickingTogglesState (true);
    keysToggleButton.setToggleState (false, juce::dontSendNotification);
    keysToggleButton.onClick = [this]
    {
        const bool on = keysToggleButton.getToggleState();
        midiKeyboardDock.setVisible (on);
        resized();
        saveLayoutState();

        if (on && midiKeyboardDock.isShowing())
            midiKeyboardDock.focusKeyboard();
    };

    waveEditorToggleButton.setClickingTogglesState (true);
    waveEditorToggleButton.setToggleState (false, juce::dontSendNotification);
    waveEditorToggleButton.onClick = [this]
    {
        const bool on = waveEditorToggleButton.getToggleState();

        if (! isPanelDetached (DetachablePanel::waveEditor))
            waveformEditorComponent.setVisible (on);
        if (! isPanelDetached (DetachablePanel::pianoRoll))
            pianoRoll.setVisible (! on);

        if (on && edit != nullptr)
            waveformEditorComponent.setTarget (edit.get(), arrangementView.getSelectedClipID());

        resized();
        saveLayoutState();
    };

    voBoothToggleButton.setClickingTogglesState (true);
    voBoothToggleButton.setToggleState (false, juce::dontSendNotification);
    voBoothToggleButton.onClick = [this]
    {
        scriptPrompter.setVisible (voBoothToggleButton.getToggleState());
        if (edit != nullptr)
            scriptPrompter.setEdit (edit.get());
        rpgSoundboardComponent.setEdit (edit.get());
        ghostTutorComponent.setEdit (edit.get());
        resized();
        saveLayoutState();
    };

    addAndMakeVisible (voBoothToggleButton);
    for (auto* tab : { &studioWorkspaceButton, &rackWorkspaceButton, &voWorkspaceButton })
    {
        tab->setClickingTogglesState (true);
        addAndMakeVisible (tab);
    }
    gameForgeToggleButton.setClickingTogglesState (true);
    gameForgeToggleButton.setToggleState (false, juce::dontSendNotification);
    gameForgeToggleButton.onClick = [this]
    {
        gameForgeComponent.setVisible (gameForgeToggleButton.getToggleState());
        resized();
        saveLayoutState();
    };
    gameForgeComponent.onAction = [this] (const juce::String& method, const juce::String& paramsJson)
    {
        juce::var parsedParams;
        if (! juce::JSON::parse (paramsJson, parsedParams).wasOk())
        {
            gameForgeComponent.setStatus ("Invalid parameters");
            return;
        }
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 142);
        request->setProperty ("method", method);
        request->setProperty ("params", parsedParams);
        const auto response = ipcServer.executeJsonRpcOnMessageThread (
            juce::JSON::toString (juce::var (request), true));
        juce::var parsedResponse;
        const bool ok = juce::JSON::parse (response, parsedResponse).wasOk()
                     && ! parsedResponse.hasProperty ("error");
        gameForgeComponent.setStatus (ok ? "OK: " + method : "Failed: " + method);
    };
    gameForgeComponent.onUiSound = [this] (const juce::String& name)
    {
        uiSoundService.play (name);
    };
    bgmGeneratorComponent.onGenerateAdvanced = [this]
    {
        const auto req = bgmGeneratorComponent.getAdvancedRequest();
        auto* params = new juce::DynamicObject();
        params->setProperty ("genre", req.genre);
        params->setProperty ("key", req.key);
        params->setProperty ("scale", req.scale);
        params->setProperty ("bars", req.bars);
        params->setProperty ("bpm", 0.0);
        params->setProperty ("seed", req.seed);
        params->setProperty ("complexity", req.complexity);
        params->setProperty ("include_counter_melody", true);
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 143);
        request->setProperty ("method", "midi.generate_song_arrangement");
        request->setProperty ("params", juce::var (params));
        const auto response = ipcServer.executeJsonRpcOnMessageThread (
            juce::JSON::toString (juce::var (request), true));
        juce::var parsed;
        if (juce::JSON::parse (response, parsed).wasOk() && ! parsed.hasProperty ("error")
            && bgmGeneratorComponent.onBgmGenerated)
            bgmGeneratorComponent.onBgmGenerated (static_cast<int> (parsed["result"]["total_notes"]));
    };
    rpgBoardToggleButton.setClickingTogglesState (true);
    rpgBoardToggleButton.setToggleState (false, juce::dontSendNotification);
    rpgBoardToggleButton.onClick = [this]
    {
        rpgSoundboardComponent.setVisible (rpgBoardToggleButton.getToggleState());
        rpgSoundboardComponent.setEdit (edit.get());
        ghostTutorComponent.setEdit (edit.get());
        resized();
        saveLayoutState();
    };
    rpgSoundboardComponent.onAction = [this] (const juce::String& method, const juce::String& paramsJson)
    {
        juce::var parsedParams;
        if (! juce::JSON::parse (paramsJson, parsedParams).wasOk())
            return;
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 144);
        request->setProperty ("method", method);
        request->setProperty ("params", parsedParams);
        const auto response = ipcServer.executeJsonRpcOnMessageThread (
            juce::JSON::toString (juce::var (request), true));
        juce::var parsed;
        juce::JSON::parse (response, parsed);
    };
    rpgSoundboardComponent.onTriggerCustomPad = [this] (int slot, const juce::File& wavFile)
    {
        if (uiSoundService.loadCustomSlot (slot, wavFile))
            uiSoundService.playCustomSlot (slot);
    };
    addAndMakeVisible (gameForgeToggleButton);
    addAndMakeVisible (rpgBoardToggleButton);

    ghostToggleButton.setClickingTogglesState (true);
    ghostToggleButton.setToggleState (false, juce::dontSendNotification);
    ghostToggleButton.onClick = [this]
    {
        const bool open = ghostToggleButton.getToggleState();
        ghostTutorComponent.setVisible (open);
        resized();
        saveLayoutState();
    };

    mixCdToggleButton.setClickingTogglesState (true);
    mixCdToggleButton.setToggleState (false, juce::dontSendNotification);
    mixCdToggleButton.onClick = [this]
    {
        mixCdBlenderComponent.setVisible (mixCdToggleButton.getToggleState());
        resized();
        saveLayoutState();
    };
    mixCdBlenderComponent.onAction = [this] (const juce::String& method, const juce::String& paramsJson)
    {
        juce::var parsedParams;
        if (! juce::JSON::parse (paramsJson, parsedParams).wasOk())
            return;
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 351);
        request->setProperty ("method", method);
        request->setProperty ("params", parsedParams);
        ipcServer.executeJsonRpcOnMessageThread (juce::JSON::toString (juce::var (request), true));
    };

    ghostTutorComponent.onAction = [this] (const juce::String& method, const juce::String& paramsJson)
    {
        juce::var parsedParams;
        if (! juce::JSON::parse (paramsJson, parsedParams).wasOk())
            return;
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 145);
        request->setProperty ("method", method);
        request->setProperty ("params", parsedParams);
        ipcServer.executeJsonRpcOnMessageThread (juce::JSON::toString (juce::var (request), true));
    };

    stepsToggleButton.setClickingTogglesState (true);
    stepsToggleButton.onClick = [this]
    {
        stepSequencerComponent.setVisible (stepsToggleButton.getToggleState());
        stepSequencerComponent.setEdit (edit.get());
        resized();
        saveLayoutState();
    };
    stepSequencerComponent.onAction = [this] (const juce::String& method, const juce::String& paramsJson)
    {
        juce::var parsedParams;
        if (! juce::JSON::parse (paramsJson, parsedParams).wasOk())
            return;
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 371);
        request->setProperty ("method", method);
        request->setProperty ("params", parsedParams);
        ipcServer.executeJsonRpcOnMessageThread (juce::JSON::toString (juce::var (request), true));
    };
    captureMidiButton.onClick = [this]
    {
        if (edit == nullptr) return;
        const int n = recordingManager.commitRetrospectiveMidi (*edit, -1);
        arrangementView.repaint();
        pianoRoll.repaint();
        statusLabel.setText (n > 0 ? ("Captured " + juce::String (n) + " retrospective MIDI notes")
                                   : "No recent live MIDI notes to capture",
                             juce::dontSendNotification);
    };
    addAndMakeVisible (ghostToggleButton);

    studioWorkspaceButton.onClick = [this] { setWorkspaceMode (WorkspaceMode::studio); };
    rackWorkspaceButton.onClick   = [this] { setWorkspaceMode (WorkspaceMode::modularRack); };
    voWorkspaceButton.onClick     = [this] { setWorkspaceMode (WorkspaceMode::voBooth); };

    // WO-039: Workspace switcher swipe bar & tooltip
    const juce::String swipeTip = "Workspace Switcher - click or swipe horizontally to cycle Studio -> Modular Rack -> VO Booth";
    workspaceSwipeBar.setTooltip (swipeTip);
    addAndMakeVisible (workspaceSwipeBar);
    workspaceSwipeBar.toBack();
    workspaceSwipeListener = std::make_unique<WorkspaceSwipeListener> (*this);
    workspaceSwipeBar.addMouseListener (workspaceSwipeListener.get(), false);
    for (auto* wsBtn : { &studioWorkspaceButton, &rackWorkspaceButton, &voWorkspaceButton,
                         &gameForgeToggleButton, &rpgBoardToggleButton, &ghostToggleButton,
                         &guitarTabToggleButton, &mixCdToggleButton, &stepsToggleButton })
    {
        wsBtn->addMouseListener (workspaceSwipeListener.get(), false);
    }
    studioWorkspaceButton.setTooltip (swipeTip);
    rackWorkspaceButton.setTooltip (swipeTip);
    voWorkspaceButton.setTooltip (swipeTip);

    // WO-039: Fullscreen toggle button (F11 / Esc)
    fullscreenButton.setClickingTogglesState (true);
    fullscreenButton.setToggleState (false, juce::dontSendNotification);
    fullscreenButton.setTooltip ("Toggle Fullscreen (F11 to toggle, Esc to exit)");
    fullscreenButton.onClick = [this] { setFullScreenMode (fullscreenButton.getToggleState()); };
    addAndMakeVisible (fullscreenButton);

    // WO-039: Draggable splitters between docked middle panes
    for (size_t i = 0; i < splitterBars.size(); ++i)
    {
        splitterBars[i] = std::make_unique<SplitterBar> (
            &verticalLayoutManager, static_cast<int> (i * 2 + 1), [this] { handleSplitterMoved(); });
        dockedPanelContainer.addChildComponent (*splitterBars[i]);
    }

    // WO-039: Detachable panel pop-out hooks
    arrangementView.onPopOut         = [this] { detachPanel (DetachablePanel::arrangement); };
    pianoRoll.onPopOut               = [this] { detachPanel (DetachablePanel::pianoRoll); };
    waveformEditorComponent.onPopOut = [this] { detachPanel (DetachablePanel::waveEditor); };
    mixerComponent.onPopOut          = [this] { detachPanel (DetachablePanel::mixer); };
    modularRackComponent.onPopOut    = [this] { detachPanel (DetachablePanel::rack); };
    for (int p = 0; p < tcs::ui::LayoutState::numPanels; ++p)
        setPanelPopOutVisible (static_cast<DetachablePanel> (p), true);

    audioSettingsButton.onClick = [this]
    {
        struct SettingsDialogContent : public juce::Component
        {
            SettingsDialogContent (juce::Component::SafePointer<MainComponent> safeOwner,
                                   juce::AudioDeviceManager& dm, int currentScale, bool currentTouch)
                : owner (safeOwner),
                  deviceSelector (dm, 0, 2, 0, 2, true, false, true, false)
            {
                addAndMakeVisible (scaleLabel);
                scaleLabel.setText ("UI Scale:", juce::dontSendNotification);
                scaleLabel.setColour (juce::Label::textColourId, juce::Colours::white);

                addAndMakeVisible (scaleCombo);
                static constexpr int scales[] = { 100, 125, 150, 175, 200 };
                for (int i = 0; i < 5; ++i)
                    scaleCombo.addItem (juce::String (scales[i]) + "%", scales[i]);
                scaleCombo.setSelectedId (tcs::ui::LayoutState::sanitiseScalePercent (currentScale),
                                          juce::dontSendNotification);
                scaleCombo.onChange = [this]
                {
                    if (owner != nullptr)
                        owner->setUiScalePercent (scaleCombo.getSelectedId());
                };

                addAndMakeVisible (touchToggle);
                touchToggle.setButtonText ("Touch Mode (32px targets)");
                touchToggle.setToggleState (currentTouch, juce::dontSendNotification);
                touchToggle.onClick = [this]
                {
                    if (owner != nullptr)
                        owner->setTouchModeEnabled (touchToggle.getToggleState());
                };

                addAndMakeVisible (deviceSelector);
                setSize (540, 476);
            }

            ~SettingsDialogContent() override
            {
                scaleCombo.onChange = nullptr;
                touchToggle.onClick = nullptr;
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (8);
                auto top = area.removeFromTop (34);
                scaleLabel.setBounds (top.removeFromLeft (68));
                scaleCombo.setBounds (top.removeFromLeft (96).reduced (0, 3));
                top.removeFromLeft (14);
                touchToggle.setBounds (top);
                area.removeFromTop (6);
                deviceSelector.setBounds (area);
            }

            juce::Component::SafePointer<MainComponent> owner;
            juce::Label scaleLabel;
            juce::ComboBox scaleCombo;
            juce::ToggleButton touchToggle;
            juce::AudioDeviceSelectorComponent deviceSelector;
        };

        auto content = std::make_unique<SettingsDialogContent> (
            juce::Component::SafePointer<MainComponent> (this),
            engine.getDeviceManager().deviceManager,
            uiScalePercent,
            touchModeEnabled);

        juce::DialogWindow::LaunchOptions opts;
        opts.content.setOwned (content.release());
        opts.dialogTitle = "Studio & Audio Settings";
        opts.dialogBackgroundColour = juce::Colour (0xff1e2128);
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = true;
        opts.resizable = true;
        opts.launchAsync();
    };

    // WO-041: opt-in LAN companion. Headless smoke never spawns a listener.
    lanCompanion = std::make_unique<LanCompanionController> (
        getStudioRootDir().getChildFile ("companion_status.json"), 9460, headlessSmokeTest);
    addAndMakeVisible (lanCompanionButton);
    lanCompanionButton.onClick = [this]
    {
        auto* dialog = new LanCompanionDialog (*lanCompanion);

        juce::DialogWindow::LaunchOptions opts;
        opts.content.setOwned (dialog);
        opts.dialogTitle = "LAN Companion";
        opts.dialogBackgroundColour = juce::Colour (0xff1e2128);
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = true;
        opts.resizable = false;
        opts.launchAsync();
    };

    addAndMakeVisible (resetLayoutButton);
    resetLayoutButton.onClick = [this] { resetWindowLayout(); };

    // WP-01: reduced header. File / Command / Workspace plus the transport
    // cluster are the only persistent controls; every other action stays alive
    // as a button (same handlers, same smoke seams) but is reachable through
    // the command palette.
    for (auto* button : { &newButton, &openButton, &saveButton, &saveAsButton, &exportWavButton,
                          &addTrackButton, &undoButton, &redoButton, &clickToggleButton,
                          &countInButton, &autoToggleButton, &scanPluginsButton, &getMorePluginsButton,
                          &aiBrainButton, &guitarTabToggleButton, &mixerToggleButton, &rackToggleButton,
                          &keysToggleButton, &bgmToggleButton, &waveEditorToggleButton,
                          &voBoothToggleButton, &studioWorkspaceButton, &rackWorkspaceButton,
                          &voWorkspaceButton, &gameForgeToggleButton, &rpgBoardToggleButton,
                          &ghostToggleButton, &mixCdToggleButton, &stepsToggleButton,
                          &captureMidiButton, &audioSettingsButton, &fullscreenButton,
                          &lanCompanionButton, &resetLayoutButton })
        button->setVisible (false);

    addAndMakeVisible (fileButton);
    fileButton.onClick = [this] { showFileMenu(); };
    addAndMakeVisible (commandButton);
    commandButton.onClick = [this] { openCommandPalette(); };
    addAndMakeVisible (workspaceMenuButton);
    workspaceMenuButton.onClick = [this] { showWorkspaceMenu(); };

    commandPalette = std::make_unique<CommandPaletteComponent> (commandRegistry);
    addChildComponent (*commandPalette);
    registerCommands();

    bpmSlider.onValueChange = [this]
    {
        if (edit != nullptr)
            edit->tempoSequence.getTempo (0)->setBpm (bpmSlider.getValue());
    };

    for (auto* panel : std::vector<juce::Component*> {
             &arrangementView, &pianoRoll, &waveformEditorComponent, &mixerComponent,
             &modularRackComponent, &bgmGeneratorComponent, &midiKeyboardDock,
             &scriptPrompter, &guitarTabRoll, &mixCdBlenderComponent,
             &stepSequencerComponent, &gameForgeComponent, &rpgSoundboardComponent,
             &ghostTutorComponent })
        dockedPanelContainer.addChildComponent (panel);

    if (! loadLayoutState())
        loadWorkspaceMode();
    setSize (1280, 840);
    startTimerHz (30);
    updateWindowTitle();

    // T-02: the autosave clock starts now (not at epoch — an uninitialised
    // lastAutosaveAt would fire an autosave on the first timer tick), and a
    // recovery from a previous run is offered once the UI exists.
    lastAutosaveAt = juce::Time::getCurrentTime();
    maybeOfferAutosaveRecovery();
}

void MainComponent::setWorkspaceMode (WorkspaceMode mode)
{
    workspaceMode = mode;
    studioWorkspaceButton.setToggleState (mode == WorkspaceMode::studio, juce::dontSendNotification);
    rackWorkspaceButton.setToggleState (mode == WorkspaceMode::modularRack, juce::dontSendNotification);
    voWorkspaceButton.setToggleState (mode == WorkspaceMode::voBooth, juce::dontSendNotification);

    const bool studio = mode == WorkspaceMode::studio;
    const bool vo = mode == WorkspaceMode::voBooth;

    mixerToggleButton.setToggleState (studio, juce::dontSendNotification);
    setPanelVisible (DetachablePanel::mixer, studio);
    rackToggleButton.setToggleState (! vo, juce::dontSendNotification);
    setPanelVisible (DetachablePanel::rack, ! vo);
    voBoothToggleButton.setToggleState (vo, juce::dontSendNotification);
    scriptPrompter.setVisible (vo);

    if (vo && edit != nullptr)
    {
        scriptPrompter.setEdit (edit.get());
        rpgSoundboardComponent.setEdit (edit.get());
        ghostTutorComponent.setEdit (edit.get());
    }

    saveWorkspaceMode();
    saveLayoutState();
    resized();
}

void MainComponent::loadWorkspaceMode()
{
    if (headlessSmokeTest)
        return;

    const juce::File file = getStudioRootDir().getChildFile ("workspace_mode.xml");
    if (! file.existsAsFile())
        return;

    if (auto xml = juce::XmlDocument::parse (file))
    {
        const int stored = xml->getIntAttribute ("mode", 0);
        const juce::ScopedValueSetter<bool> guard (suppressLayoutSaves, true);
        setWorkspaceMode (stored == 1 ? WorkspaceMode::modularRack
                        : stored == 2 ? WorkspaceMode::voBooth : WorkspaceMode::studio);
    }
}

void MainComponent::saveWorkspaceMode() const
{
    if (headlessSmokeTest)
        return;

    juce::XmlElement xml ("WORKSPACE");
    const int stored = workspaceMode == WorkspaceMode::modularRack ? 1
                     : workspaceMode == WorkspaceMode::voBooth ? 2 : 0;
    xml.setAttribute ("mode", stored);
    const juce::File file = getStudioRootDir().getChildFile ("workspace_mode.xml");
    file.getParentDirectory().createDirectory();
    xml.writeTo (file);
}

//==============================================================================
// WO-039: Fullscreen, layout persistence, splitters, detachable panels, scaling
//==============================================================================
juce::Component& MainComponent::getPanelComponent (DetachablePanel panel)
{
    switch (panel)
    {
        case DetachablePanel::arrangement: return arrangementView;
        case DetachablePanel::pianoRoll:   return pianoRoll;
        case DetachablePanel::waveEditor:  return waveformEditorComponent;
        case DetachablePanel::mixer:       return mixerComponent;
        case DetachablePanel::rack:        return modularRackComponent;
    }
    return arrangementView;
}

juce::String MainComponent::getPanelTitle (DetachablePanel panel) const
{
    switch (panel)
    {
        case DetachablePanel::arrangement: return "Toxic Creationz Studio - Arrangement";
        case DetachablePanel::pianoRoll:   return "Toxic Creationz Studio - Piano Roll";
        case DetachablePanel::waveEditor:  return "Toxic Creationz Studio - Waveform Editor";
        case DetachablePanel::mixer:       return "Toxic Creationz Studio - Mixer";
        case DetachablePanel::rack:        return "Toxic Creationz Studio - Modular Rack";
    }
    return "Toxic Creationz Studio";
}

void MainComponent::setPanelPopOutVisible (DetachablePanel panel, bool visible)
{
    switch (panel)
    {
        case DetachablePanel::arrangement: arrangementView.setPopOutButtonVisible (visible); break;
        case DetachablePanel::pianoRoll:   pianoRoll.setPopOutButtonVisible (visible); break;
        case DetachablePanel::waveEditor:  waveformEditorComponent.setPopOutButtonVisible (visible); break;
        case DetachablePanel::mixer:       mixerComponent.setPopOutButtonVisible (visible); break;
        case DetachablePanel::rack:        modularRackComponent.setPopOutButtonVisible (visible); break;
    }
}

void MainComponent::setPanelVisible (DetachablePanel panel, bool visible)
{
    getPanelComponent (panel).setVisible (visible);
    if (auto* window = getDetachedPanelWindow (panel))
        window->setVisible (visible && ! headlessSmokeTest);
}

void MainComponent::setFullScreenMode (bool shouldBeFullScreen)
{
    if (shouldBeFullScreen == fullScreenActive)
    {
        fullscreenButton.setToggleState (fullScreenActive, juce::dontSendNotification);
        return;
    }

    fullScreenActive = shouldBeFullScreen;
    fullscreenButton.setToggleState (fullScreenActive, juce::dontSendNotification);

    if (headlessSmokeTest)
    {
        if (fullScreenActive)
            preFullScreenBounds = getBounds();
        else if (! preFullScreenBounds.isEmpty())
            setBounds (preFullScreenBounds);
        return;
    }

    ++realFullScreenCallCount;
    if (onFullScreenChange != nullptr)
        onFullScreenChange (fullScreenActive, preFullScreenBounds);
}

void MainComponent::setLayoutFileForTesting (const juce::File& file)
{
    customLayoutFile = file;
}

juce::File MainComponent::getLayoutFile() const
{
    if (customLayoutFile != juce::File())
        return customLayoutFile;

    return getStudioRootDir().getChildFile ("layout.xml");
}

void MainComponent::setPersistedWindowPlacement (juce::Rectangle<int> bounds, bool maximized)
{
    if (! bounds.isEmpty())
    {
        persistedWindowBounds = bounds;
        hasPersistedWindowBounds = true;
    }
    persistedWindowMaximized = maximized;
}

tcs::ui::LayoutState MainComponent::captureLayoutState() const
{
    tcs::ui::LayoutState st;
    st.hasWindow = hasPersistedWindowBounds;
    st.windowBounds = persistedWindowBounds;
    // Never persist F11 fullscreen state: app always launches windowed.
    // Native maximization is independent of the temporary F11 state.
    st.maximized = persistedWindowMaximized;
    st.workspaceMode = workspaceMode == WorkspaceMode::modularRack ? 1
                     : workspaceMode == WorkspaceMode::voBooth ? 2 : 0;
    st.scalePercent = uiScalePercent;
    st.touchMode = touchModeEnabled;
    st.splitUserAdjusted = splitUserAdjusted;
    st.splitWeights = splitWeights;

    st.panelVisible["mixer"]      = mixerToggleButton.getToggleState();
    st.panelVisible["rack"]       = rackToggleButton.getToggleState();
    st.panelVisible["bgm"]        = bgmToggleButton.getToggleState();
    st.panelVisible["keys"]       = keysToggleButton.getToggleState();
    st.panelVisible["waveEditor"] = waveEditorToggleButton.getToggleState();
    st.panelVisible["voBooth"]    = voBoothToggleButton.getToggleState();
    st.panelVisible["gameForge"]  = gameForgeToggleButton.getToggleState();
    st.panelVisible["rpgBoard"]   = rpgBoardToggleButton.getToggleState();
    st.panelVisible["ghost"]      = ghostToggleButton.getToggleState();
    st.panelVisible["guitarTab"]  = guitarTabToggleButton.getToggleState();
    st.panelVisible["mixCd"]      = mixCdToggleButton.getToggleState();
    st.panelVisible["steps"]      = stepsToggleButton.getToggleState();

    for (size_t i = 0; i < detachedWindows.size(); ++i)
    {
        st.detached[i] = (detachedWindows[i] != nullptr);
        st.detachedBounds[i] = (detachedWindows[i] != nullptr)
                                   ? detachedWindows[i]->getBounds()
                                   : detachedPanelBounds[i];
    }

    return st;
}

void MainComponent::applyLayoutState (const tcs::ui::LayoutState& state)
{
    const bool prevSuppress = suppressLayoutSaves;
    suppressLayoutSaves = true;

    for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
        if (isPanelDetached (static_cast<DetachablePanel> (i)))
            redockPanel (static_cast<DetachablePanel> (i));

    hasPersistedWindowBounds = state.hasWindow;
    if (state.hasWindow)
        persistedWindowBounds = state.windowBounds;
    persistedWindowMaximized = state.maximized;

    workspaceMode = state.workspaceMode == 1 ? WorkspaceMode::modularRack
                  : state.workspaceMode == 2 ? WorkspaceMode::voBooth
                                             : WorkspaceMode::studio;
    studioWorkspaceButton.setToggleState (workspaceMode == WorkspaceMode::studio, juce::dontSendNotification);
    rackWorkspaceButton.setToggleState (workspaceMode == WorkspaceMode::modularRack, juce::dontSendNotification);
    voWorkspaceButton.setToggleState (workspaceMode == WorkspaceMode::voBooth, juce::dontSendNotification);

    splitUserAdjusted = state.splitUserAdjusted;
    splitWeights = state.splitWeights;
    touchModeEnabled = state.touchMode;
    setUiScalePercent (state.scalePercent);

    auto applyVis = [&] (const char* key, juce::TextButton& btn, juce::Component& comp)
    {
        auto it = state.panelVisible.find (key);
        if (it != state.panelVisible.end())
        {
            btn.setToggleState (it->second, juce::dontSendNotification);
            comp.setVisible (it->second);
        }
    };

    applyVis ("mixer", mixerToggleButton, mixerComponent);
    applyVis ("rack", rackToggleButton, modularRackComponent);
    applyVis ("bgm", bgmToggleButton, bgmGeneratorComponent);
    applyVis ("keys", keysToggleButton, midiKeyboardDock);
    if (auto it = state.panelVisible.find ("waveEditor"); it != state.panelVisible.end())
        waveEditorToggleButton.setToggleState (it->second, juce::dontSendNotification);
    applyVis ("voBooth", voBoothToggleButton, scriptPrompter);
    applyVis ("gameForge", gameForgeToggleButton, gameForgeComponent);
    applyVis ("rpgBoard", rpgBoardToggleButton, rpgSoundboardComponent);
    applyVis ("ghost", ghostToggleButton, ghostTutorComponent);
    applyVis ("guitarTab", guitarTabToggleButton, guitarTabRoll);
    applyVis ("mixCd", mixCdToggleButton, mixCdBlenderComponent);
    applyVis ("steps", stepsToggleButton, stepSequencerComponent);

    for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
    {
        const auto panel = static_cast<DetachablePanel> (i);
        detachedPanelBounds[static_cast<size_t> (i)] = state.detachedBounds[static_cast<size_t> (i)];
        if (state.detached[static_cast<size_t> (i)])
            detachPanel (panel, state.detachedBounds[static_cast<size_t> (i)]);
        else if (isPanelDetached (panel))
            redockPanel (panel);
    }

    suppressLayoutSaves = prevSuppress;
    resized();
}

bool MainComponent::saveLayoutState() const
{
    if (suppressLayoutSaves)
        return true;

    return captureLayoutState().saveToFile (getLayoutFile());
}

bool MainComponent::loadLayoutState()
{
    tcs::ui::LayoutState loaded;
    if (! tcs::ui::LayoutState::loadFromFile (getLayoutFile(), loaded))
        return false;

    applyLayoutState (loaded);
    return true;
}

void MainComponent::setSplitterWeights (std::array<double, 4> weights)
{
    for (size_t i = 0; i < weights.size(); ++i)
        weights[i] = std::isfinite (weights[i]) ? juce::jlimit (0.05, 0.90, weights[i]) : splitWeights[i];
    splitWeights = weights;
    splitUserAdjusted = true;
    resized();
    saveLayoutState();
}

void MainComponent::handleSplitterMoved()
{
    if (activeDockedCount < 2)
        return;

    double total = 0.0;
    std::array<double, 4> heights {};
    for (int i = 0; i < activeDockedCount; ++i)
    {
        const int h = std::max (1, verticalLayoutManager.getItemCurrentAbsoluteSize (i * 2));
        heights[static_cast<size_t> (i)] = static_cast<double> (h);
        total += static_cast<double> (h);
    }

    if (total > 1.0)
    {
        for (int i = 0; i < activeDockedCount; ++i)
        {
            const int slot = activeDockedSlots[static_cast<size_t> (i)];
            if (slot >= 0 && slot < 4)
                splitWeights[static_cast<size_t> (slot)] = juce::jlimit (0.05, 0.90, heights[static_cast<size_t> (i)] / total);
        }
        splitUserAdjusted = true;
    }

    resized();
    saveLayoutState();
}

void MainComponent::resetWindowLayout()
{
    {
        // Suppress per-action saves while the panels come home.
        const juce::ScopedValueSetter<bool> guard (suppressLayoutSaves, true);

        for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
        {
            const auto panel = static_cast<DetachablePanel> (i);
            if (isPanelDetached (panel))
                redockPanel (panel);
            setPanelPopOutVisible (panel, true);
        }

        splitUserAdjusted = false;
        splitWeights = { 0.30, 0.32, 0.19, 0.19 };
        persistedWindowMaximized = false;
    }

    getLayoutFile().deleteFile();
    resized();
    saveLayoutState(); // rewrite a clean default layout
}

void MainComponent::openCommandPalette()
{
    if (commandPalette == nullptr)
        return;

    const auto workspace = workspaceMode == WorkspaceMode::modularRack
                               ? tcs::ui::CommandWorkspace::modularRack
                               : (workspaceMode == WorkspaceMode::voBooth
                                      ? tcs::ui::CommandWorkspace::voBooth
                                      : tcs::ui::CommandWorkspace::studio);

    commandPalette->setCurrentWorkspace (workspace);
    commandPalette->setBounds (getLocalBounds());
    commandPalette->open();
}

void MainComponent::showFileMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "New Session");
    menu.addItem (2, "Open...");
    menu.addItem (3, "Save", edit != nullptr);
    menu.addItem (4, "Save As...", edit != nullptr);
    menu.addSeparator();
    menu.addItem (5, "Export WAV...", edit != nullptr);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fileButton),
                        [safeThis = juce::Component::SafePointer<MainComponent> (this)] (int result)
                        {
                            if (safeThis == nullptr || result == 0)
                                return;

                            switch (result)
                            {
                                case 1: safeThis->newButton.triggerClick(); break;
                                case 2: safeThis->openButton.triggerClick(); break;
                                case 3: safeThis->saveButton.triggerClick(); break;
                                case 4: safeThis->saveAsButton.triggerClick(); break;
                                case 5: safeThis->exportWavButton.triggerClick(); break;
                                default: break;
                            }
                        });
}

void MainComponent::showWorkspaceMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Studio", true, workspaceMode == WorkspaceMode::studio);
    menu.addItem (2, "Modular Rack", true, workspaceMode == WorkspaceMode::modularRack);
    menu.addItem (3, "VO Booth", true, workspaceMode == WorkspaceMode::voBooth);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (workspaceMenuButton),
                        [safeThis = juce::Component::SafePointer<MainComponent> (this)] (int result)
                        {
                            if (safeThis == nullptr || result == 0)
                                return;

                            safeThis->setWorkspaceMode (result == 2 ? WorkspaceMode::modularRack
                                                     : result == 3 ? WorkspaceMode::voBooth
                                                                   : WorkspaceMode::studio);
                        });
}

void MainComponent::registerCommands()
{
    auto add = [this] (juce::String id, juce::String name, juce::String category,
                       juce::StringArray keywords, std::function<void()> execute,
                       tcs::ui::CommandWorkspace affinity = tcs::ui::CommandWorkspace::any,
                       std::function<bool()> enabled = {},
                       std::optional<juce::KeyPress> shortcut = std::nullopt)
    {
        tcs::ui::Command command;
        command.id = std::move (id);
        command.name = std::move (name);
        command.category = std::move (category);
        command.keywords = std::move (keywords);
        command.shortcut = shortcut;
        command.execute = std::move (execute);
        command.affinity = affinity;
        command.isEnabled = std::move (enabled);
        commandRegistry.add (std::move (command));
    };

    const auto hasEdit = [this] { return edit != nullptr; };

    // Session
    add ("session.new", "New Session", "Session", { "new", "create" }, [this] { newButton.triggerClick(); });
    add ("session.open", "Open Session", "Session", { "open", "load" }, [this] { openButton.triggerClick(); });
    add ("session.save", "Save Session", "Session", { "save", "write" }, [this] { saveButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, hasEdit, juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0));
    add ("session.saveAs", "Save Session As", "Session", { "save", "as", "export" }, [this] { saveAsButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, hasEdit);
    add ("session.exportWav", "Export WAV", "Session", { "export", "wav", "render", "mixdown" },
         [this] { exportWavButton.triggerClick(); }, tcs::ui::CommandWorkspace::any, hasEdit);

    // Transport
    add ("transport.play", "Play", "Transport", { "start", "transport" }, [this] { playButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, {}, juce::KeyPress (juce::KeyPress::spaceKey));
    add ("transport.stop", "Stop", "Transport", { "halt", "transport" }, [this] { stopButton.triggerClick(); });
    add ("transport.record", "Toggle Record", "Transport", { "record", "capture" }, [this] { recordButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, {}, juce::KeyPress ('r'));
    add ("transport.rtz", "Return to Zero", "Transport", { "home", "start", "rewind" }, [this] { rtzButton.triggerClick(); });
    add ("transport.loop", "Toggle Loop", "Transport", { "loop", "cycle" }, [this] { loopToggleButton.triggerClick(); });
    add ("transport.click", "Toggle Metronome", "Transport", { "click", "metronome" }, [this] { clickToggleButton.triggerClick(); });
    add ("transport.countIn", "Toggle Count-In", "Transport", { "count", "in", "precount" }, [this] { countInButton.triggerClick(); });
    add ("transport.auto", "Toggle Automation", "Transport", { "automation", "auto" }, [this] { autoToggleButton.triggerClick(); });
    add ("transport.captureMidi", "Capture Retrospective MIDI", "Transport", { "midi", "capture", "retro" },
         [this] { captureMidiButton.triggerClick(); });
    add ("edit.addTrack", "Add Track", "Session", { "track", "add", "new" }, [this] { addTrackButton.triggerClick(); });
    add ("edit.undo", "Undo", "Session", { "undo", "back" }, [this] { undoButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, hasEdit, juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
    add ("edit.redo", "Redo", "Session", { "redo", "forward" }, [this] { redoButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, hasEdit, juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0));

    // Panels
    add ("panel.mixer", "Toggle Mixer", "Panels", { "mixer", "mixing" }, [this] { mixerToggleButton.triggerClick(); });
    add ("panel.rack", "Toggle Modular Rack", "Panels", { "rack", "modular", "cv" }, [this] { rackToggleButton.triggerClick(); });
    add ("panel.keys", "Toggle Keys", "Panels", { "keyboard", "keys", "midi" }, [this] { keysToggleButton.triggerClick(); });
    add ("panel.bgm", "Toggle BGM Generator", "Panels", { "bgm", "generator", "riffs" }, [this] { bgmToggleButton.triggerClick(); });
    add ("panel.waveEditor", "Toggle Waveform Editor", "Panels", { "wave", "editor", "audio" }, [this] { waveEditorToggleButton.triggerClick(); });
    add ("panel.voBooth", "Toggle VO Booth", "Panels", { "voice", "booth", "vo", "acting" }, [this] { voBoothToggleButton.triggerClick(); });
    add ("panel.guitarTab", "Toggle Guitar Tab", "Panels", { "guitar", "tab", "pedals" }, [this] { guitarTabToggleButton.triggerClick(); });
    add ("panel.mixCd", "Toggle Mix-CD Blender", "Panels", { "mixcd", "blend", "cd" }, [this] { mixCdToggleButton.triggerClick(); });
    add ("panel.steps", "Toggle Step Sequencer", "Panels", { "steps", "sequencer", "drums" }, [this] { stepsToggleButton.triggerClick(); });
    add ("panel.ghost", "Toggle Ghost Tutor", "Panels", { "ghost", "tutor", "help" }, [this] { ghostToggleButton.triggerClick(); });
    add ("panel.gameForge", "Toggle Game Forge", "Panels", { "game", "forge", "sfx" }, [this] { gameForgeToggleButton.triggerClick(); });
    add ("panel.rpgBoard", "Toggle RPG Board", "Panels", { "rpg", "soundboard", "tabletop" }, [this] { rpgBoardToggleButton.triggerClick(); });
    add ("panel.lanCompanion", "LAN Companion...", "Settings", { "lan", "companion", "remote", "phone" }, [this] { lanCompanionButton.triggerClick(); });
    add ("layout.reset", "Reset Window Layout", "Settings", { "reset", "layout", "windows", "workspace" }, [this] { resetLayoutButton.triggerClick(); });

    // Workspace
    add ("workspace.studio", "Switch to Studio Workspace", "Workspace", { "studio", "workspace" }, [this] { studioWorkspaceButton.triggerClick(); });
    add ("workspace.modularRack", "Switch to Modular Rack Workspace", "Workspace", { "rack", "modular", "workspace" }, [this] { rackWorkspaceButton.triggerClick(); });
    add ("workspace.voBooth", "Switch to VO Booth Workspace", "Workspace", { "voice", "booth", "workspace" }, [this] { voWorkspaceButton.triggerClick(); });

    // Settings & tools
    add ("settings.audio", "Audio & MIDI Settings...", "Settings", { "audio", "device", "midi", "settings" }, [this] { audioSettingsButton.triggerClick(); });
    add ("settings.fullscreen", "Toggle Fullscreen", "Settings", { "fullscreen", "maximize", "screen" }, [this] { fullscreenButton.triggerClick(); },
         tcs::ui::CommandWorkspace::any, {}, juce::KeyPress (juce::KeyPress::F11Key));
    add ("settings.scanPlugins", "Scan VST3 Plugins", "Settings", { "scan", "vst", "plugin" }, [this] { scanPluginsButton.triggerClick(); });
    add ("settings.getMorePlugins", "Get More Plugins", "Settings", { "plugins", "free", "download" }, [this] { getMorePluginsButton.triggerClick(); });
    add ("settings.aiBrain", "AI Brain Settings...", "Settings", { "ai", "brain", "llm", "model" }, [this] { aiBrainButton.triggerClick(); });

    add ("tools.commandPalette", "Show Command Palette", "Tools", { "command", "palette", "search" }, [this] { openCommandPalette(); },
         tcs::ui::CommandWorkspace::any, {}, juce::KeyPress ('k', juce::ModifierKeys::commandModifier, 0));

    add ("tools.importLatestGenerated", "Import Latest Generated to Arrangement", "Tools",
         { "import", "generated", "magenta", "stems", "sfx", "loop", "arrangement" },
         [this] { importLatestGeneratedToArrangement(); },
         tcs::ui::CommandWorkspace::any, [this] { return edit != nullptr; });
}

void MainComponent::importLatestGeneratedToArrangement()
{
    if (edit == nullptr)
        return;

    // WP-04: the newest generated artifact under the studio root's
    // GeneratedStems directory. Importing never moves or deletes it; the
    // existing scratch prune policy still owns the file.
    const auto generatedRoot = getStudioRootDir().getChildFile ("GeneratedStems");
    juce::Array<juce::File> files;

    if (generatedRoot.isDirectory())
    {
        for (const auto& entry : juce::RangedDirectoryIterator (
                 generatedRoot, true, "*", juce::File::findFiles))
        {
            const auto extension = entry.getFile().getFileExtension().toLowerCase();

            if (extension == ".wav" || extension == ".flac" || extension == ".ogg"
                || extension == ".opus" || extension == ".mid" || extension == ".midi")
                files.add (entry.getFile());
        }
    }

    if (files.isEmpty())
    {
        statusLabel.setText ("No generated files to import", juce::dontSendNotification);
        return;
    }

    juce::File file;
    for (const auto& candidate : files)
        if (file == juce::File()
            || candidate.getLastModificationTime() > file.getLastModificationTime())
            file = candidate;
    const auto extension = file.getFileExtension().toLowerCase();
    const bool isMidi = extension == ".mid" || extension == ".midi";
    const double startBeat = edit->tempoSequence.toBeats (edit->getTransport().getPosition()).inBeats();

    auto callRpc = [this] (const juce::String& method, const juce::var& params) -> juce::var
    {
        auto* request = new juce::DynamicObject();
        request->setProperty ("jsonrpc", "2.0");
        request->setProperty ("id", 9200);
        request->setProperty ("method", method);
        request->setProperty ("params", params);
        return juce::JSON::parse (ipcServer.executeJsonRpcOnMessageThread (
            juce::JSON::toString (juce::var (request), true)));
    };

    auto* createParams = new juce::DynamicObject();
    createParams->setProperty ("name", file.getFileNameWithoutExtension());
    createParams->setProperty ("plugin_type", "none");
    const auto createResult = callRpc ("track.create", juce::var (createParams));
    const int trackIndex = static_cast<int> (createResult["result"]["track_index"]);

    if (trackIndex < 0)
    {
        statusLabel.setText ("Import failed: could not create a track", juce::dontSendNotification);
        return;
    }

    auto* importParams = new juce::DynamicObject();
    importParams->setProperty ("track_index", trackIndex);
    importParams->setProperty ("file_path", file.getFullPathName());
    importParams->setProperty ("start_beat", startBeat);
    importParams->setProperty ("clip_name", file.getFileNameWithoutExtension());
    const auto importResult = callRpc (isMidi ? "midi.import_clip" : "audio.import_file",
                                       juce::var (importParams));

    if (importResult.hasProperty ("error"))
        statusLabel.setText ("Import failed: " + importResult["error"]["message"].toString(),
                             juce::dontSendNotification);
    else
        statusLabel.setText ("Imported " + file.getFileName() + " at beat "
                                 + juce::String (startBeat, 1),
                             juce::dontSendNotification);

    resized();
}

bool MainComponent::detachPanel (DetachablePanel panel, juce::Rectangle<int> bounds)
{
    const auto idx = static_cast<size_t> (panel);
    if (idx >= detachedWindows.size())
        return false;
    if (detachedWindows[idx] != nullptr)
        return true;

    auto& comp = getPanelComponent (panel);
    const bool wasVisible = comp.isVisible();
    setPanelPopOutVisible (panel, false);

    auto initialBounds = ! bounds.isEmpty() ? bounds : detachedPanelBounds[idx];
    if (initialBounds.isEmpty())
        initialBounds = { 100 + static_cast<int> (idx) * 28, 90 + static_cast<int> (idx) * 24, 920, 420 };
    if (! headlessSmokeTest)
    {
        // WO-043: every connected display (not their enclosing rectangle, which
        // can include dead space), with the primary display as the fallback.
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        std::vector<juce::Rectangle<int>> displayAreas;

        for (const auto& display : displays.displays)
            displayAreas.push_back (display.userBounds.toNearestInt());

        const auto primaryArea = displays.getPrimaryDisplay() != nullptr
                                     ? displays.getPrimaryDisplay()->userBounds.toNearestInt()
                                     : juce::Rectangle<int> (0, 0, 1920, 1080);

        initialBounds = tcs::ui::LayoutState::clampWindowBoundsToDisplays (
            initialBounds, displayAreas, primaryArea,
            DetachablePanelWindow::minWidth, DetachablePanelWindow::minHeight);
    }

    juce::Component::SafePointer<MainComponent> safeThis (this);
    detachedWindows[idx] = std::make_unique<DetachablePanelWindow> (
        getPanelTitle (panel),
        comp,
        [safeThis, panel]
        {
            if (safeThis != nullptr)
                safeThis->redockPanel (panel);
        },
        ! headlessSmokeTest,
        initialBounds);

    // WO-043: DAW shortcuts still work when a detached panel has focus.
    detachedWindows[idx]->onGlobalKeyPressed = [safeThis] (const juce::KeyPress& key)
    {
        return safeThis != nullptr && safeThis->keyPressed (key);
    };

    setPanelVisible (panel, wasVisible);

    resized();
    saveLayoutState();
    return true;
}

bool MainComponent::redockPanel (DetachablePanel panel)
{
    const auto idx = static_cast<size_t> (panel);
    if (idx >= detachedWindows.size() || detachedWindows[idx] == nullptr)
        return false;

    detachedPanelBounds[idx] = detachedWindows[idx]->getBounds();

    auto& comp = getPanelComponent (panel);
    dockedPanelContainer.addChildComponent (comp);

    const bool showWave = waveEditorToggleButton.getToggleState();
    switch (panel)
    {
        case DetachablePanel::arrangement: comp.setVisible (true); break;
        case DetachablePanel::pianoRoll:   comp.setVisible (! showWave); break;
        case DetachablePanel::waveEditor:  comp.setVisible (showWave); break;
        case DetachablePanel::mixer:       comp.setVisible (mixerToggleButton.getToggleState()); break;
        case DetachablePanel::rack:        comp.setVisible (rackToggleButton.getToggleState()); break;
    }
    setPanelPopOutVisible (panel, true);

    detachedWindows[idx].reset();
    resized();
    saveLayoutState();
    return true;
}

bool MainComponent::isPanelDetached (DetachablePanel panel) const noexcept
{
    const auto idx = static_cast<size_t> (panel);
    return idx < detachedWindows.size() && detachedWindows[idx] != nullptr;
}

DetachablePanelWindow* MainComponent::getDetachedPanelWindow (DetachablePanel panel) const noexcept
{
    const auto idx = static_cast<size_t> (panel);
    return idx < detachedWindows.size() ? detachedWindows[idx].get() : nullptr;
}

void MainComponent::setUiScalePercent (int percent)
{
    uiScalePercent = tcs::ui::LayoutState::sanitiseScalePercent (percent);
    if (! headlessSmokeTest)
        juce::Desktop::getInstance().setGlobalScaleFactor (static_cast<float> (uiScalePercent) / 100.0f);
    resized();
    saveLayoutState();
}

void MainComponent::setTouchModeEnabled (bool enabled)
{
    touchModeEnabled = enabled;
    resized();
    saveLayoutState();
}

void MainComponent::cycleWorkspaceMode (int delta)
{
    const int cur = workspaceMode == WorkspaceMode::modularRack ? 1
                  : workspaceMode == WorkspaceMode::voBooth ? 2 : 0;
    const int next = ((cur + delta) % 3 + 3) % 3;
    setWorkspaceMode (next == 1 ? WorkspaceMode::modularRack
                    : next == 2 ? WorkspaceMode::voBooth
                                : WorkspaceMode::studio);
}

void MainComponent::handleWorkspaceBarSwipe (int deltaX)
{
    if (deltaX <= -48)
        cycleWorkspaceMode (1);
    else if (deltaX >= 48)
        cycleWorkspaceMode (-1);
}

MainComponent::~MainComponent()
{
    saveLayoutState();
    suppressLayoutSaves = true;
    fullscreenButton.onClick = nullptr;
    newButton.onClick = nullptr;
    openButton.onClick = nullptr;
    saveButton.onClick = nullptr;
    saveAsButton.onClick = nullptr;
    exportWavButton.onClick = nullptr;
    addTrackButton.onClick = nullptr;
    undoButton.onClick = nullptr;
    redoButton.onClick = nullptr;
    playButton.onClick = nullptr;
    rtzButton.onClick = nullptr;
    stopButton.onClick = nullptr;
    recordButton.onClick = nullptr;
    loopToggleButton.onClick = nullptr;
    clickToggleButton.onClick = nullptr;
    countInButton.onClick = nullptr;
    autoToggleButton.onClick = nullptr;
    scanPluginsButton.onClick = nullptr;
    getMorePluginsButton.onClick = nullptr;
    aiBrainButton.onClick = nullptr;
    guitarTabToggleButton.onClick = nullptr;
    mixerToggleButton.onClick = nullptr;
    rackToggleButton.onClick = nullptr;
    bgmToggleButton.onClick = nullptr;
    keysToggleButton.onClick = nullptr;
    waveEditorToggleButton.onClick = nullptr;
    voBoothToggleButton.onClick = nullptr;
    gameForgeToggleButton.onClick = nullptr;
    rpgBoardToggleButton.onClick = nullptr;
    ghostToggleButton.onClick = nullptr;
    mixCdToggleButton.onClick = nullptr;
    stepsToggleButton.onClick = nullptr;
    captureMidiButton.onClick = nullptr;
    studioWorkspaceButton.onClick = nullptr;
    rackWorkspaceButton.onClick = nullptr;
    voWorkspaceButton.onClick = nullptr;
    audioSettingsButton.onClick = nullptr;
    lanCompanionButton.onClick = nullptr;
    resetLayoutButton.onClick = nullptr;
    bpmSlider.onValueChange = nullptr;
    onFullScreenChange = nullptr;

    if (lanCompanion != nullptr)
    {
        lanCompanion->stop();
        lanCompanion.reset();
    }

    fileButton.onClick = nullptr;
    commandButton.onClick = nullptr;
    workspaceMenuButton.onClick = nullptr;
    commandPalette.reset();

    arrangementView.onPopOut = nullptr;
    pianoRoll.onPopOut = nullptr;
    waveformEditorComponent.onPopOut = nullptr;
    mixerComponent.onPopOut = nullptr;
    modularRackComponent.onPopOut = nullptr;

    if (workspaceSwipeListener != nullptr)
    {
        workspaceSwipeBar.removeMouseListener (workspaceSwipeListener.get());
        for (auto* wsBtn : { &studioWorkspaceButton, &rackWorkspaceButton, &voWorkspaceButton,
                             &gameForgeToggleButton, &rpgBoardToggleButton, &ghostToggleButton,
                             &guitarTabToggleButton, &mixCdToggleButton, &stepsToggleButton })
        {
            wsBtn->removeMouseListener (workspaceSwipeListener.get());
        }
    }

    for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
    {
        if (detachedWindows[static_cast<size_t> (i)] != nullptr)
        {
            dockedPanelContainer.addChildComponent (getPanelComponent (static_cast<DetachablePanel> (i)));
            detachedWindows[static_cast<size_t> (i)].reset();
        }
    }
    workspaceViewport.setViewedComponent (nullptr, false);

    if (monitorCallbackRegistered)
    {
        engine.getDeviceManager().deviceManager.removeAudioCallback (&studioMonitorCallback);
        monitorCallbackRegistered = false;
    }
    setLookAndFeel (nullptr);
    stopTimer();
    stopVst3Scan (3000);
    reapRetiredScanThreads();

    // Stop accepting RPC connections before the Edit (and its listener) goes away.
    ipcServer.stopListening();

    // Release any still-hung vendor DLL thread instead of triggering ~Thread().
    for (auto& retired : retiredScanThreads)
    {
        retired->signalThreadShouldExit();

        if (! retired->stopThread (500))
            retired.release();
    }
    retiredScanThreads.clear();

    activeFileChooser.reset();
    alertBox.close();

    if (edit != nullptr)
    {
        // Detach every child view (and their ValueTree listeners) BEFORE the
        // Edit is destroyed: ~Edit() fires tree teardown callbacks synchronously.
        recordingManager.onRecordingStateChanged = nullptr;
        recordingManager.setEdit (nullptr);
        arrangementView.setEdit (nullptr);
        pianoRoll.setTarget (nullptr, {});
        mixerComponent.setEdit (nullptr);
        modularRackComponent.setEdit (nullptr);
        bgmGeneratorComponent.setEdit (nullptr);
        ipcServer.setEdit (nullptr);
        waveformEditorComponent.setTarget (nullptr, {});
        midiKeyboardDock.setEdit (nullptr);
        scriptPrompter.setEdit (nullptr);
        rpgSoundboardComponent.setEdit (nullptr);
        ghostTutorComponent.setEdit (nullptr);

        edit->getTransport().stop (false, false);
        te::PluginWindowState::hideAllWindowsTemporarily (*edit);
        detachStateListener (*edit);
        edit->filePathResolver = nullptr;
        edit.reset();
    }
    if (ownedSmokeLayoutDirectory != juce::File())
    {
        ownedSmokeLayoutDirectory.deleteRecursively(); // Unique directory created by this smoke instance only.
    }
}

//==============================================================================
// Dirty-state tracking
//==============================================================================
bool MainComponent::isTransientEditSubtree (juce::ValueTree tree)
{
    while (tree.isValid())
    {
        const auto type = tree.getType();

        if (type == juce::Identifier ("TRANSPORT") || type == juce::Identifier ("VIEWSTATE"))
            return true;

        tree = tree.getParent();
    }

    return false;
}

void MainComponent::valueTreePropertyChanged (juce::ValueTree& treeWhosePropertyHasChanged,
                                             const juce::Identifier&)
{
    // Transport/view-state churn (playhead, zoom, selection) is not a content edit.
    if (! suppressDirtyTracking && ! isTransientEditSubtree (treeWhosePropertyHasChanged))
        markSessionDirty();
}

void MainComponent::valueTreeChildAdded (juce::ValueTree& parentTree, juce::ValueTree&)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (parentTree))
        markSessionDirty();
}

void MainComponent::valueTreeChildRemoved (juce::ValueTree& parentTree, juce::ValueTree&, int)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (parentTree))
        markSessionDirty();
}

void MainComponent::valueTreeChildOrderChanged (juce::ValueTree& parentTree, int, int)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (parentTree))
        markSessionDirty();
}

void MainComponent::valueTreeParentChanged (juce::ValueTree& treeWhoseParentHasChanged)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (treeWhoseParentHasChanged))
        markSessionDirty();
}

void MainComponent::valueTreeRedirected (juce::ValueTree& treeWhichHasBeenChanged)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (treeWhichHasBeenChanged))
        markSessionDirty();
}

void MainComponent::markSessionDirty()
{
    if (suppressDirtyTracking || sessionDirty)
        return;

    sessionDirty = true;
    updateWindowTitle();
}

void MainComponent::snapshotSavedState()
{
    savedEditState = (edit != nullptr) ? getContentState (edit->state) : juce::ValueTree();
}

void MainComponent::refreshDirtyFromSavedState()
{
    if (suppressDirtyTracking || edit == nullptr)
        return;

    // Undo/redo can return the Edit to exactly its saved content; compare
    // against the snapshot instead of unconditionally flagging dirty.
    // Note: this JUCE's isEquivalentTo is order-sensitive, which is safe here
    // — the note list re-sorts by start beat in memory only, the ValueTree
    // children stay in insertion order, and undo restores a removed child at
    // its recorded index.
    const bool clean = savedEditState.isValid()
                       && getContentState (edit->state).isEquivalentTo (savedEditState);

    if (sessionDirty == ! clean)
        return;

    sessionDirty = ! clean;
    updateWindowTitle();
}

// The saved-state comparison covers content only: TRANSPORT (playhead) and
// VIEWSTATE (selection/zoom) churn constantly at runtime and must never make
// an otherwise-untouched session look dirty.
juce::ValueTree MainComponent::getContentState (const juce::ValueTree& state)
{
    auto copy = state.createCopy();

    for (auto type : { juce::Identifier ("TRANSPORT"), juce::Identifier ("VIEWSTATE") })
        if (auto child = copy.getChildWithName (type); child.isValid())
            copy.removeChild (child, nullptr);

    return copy;
}

void MainComponent::attachStateListener (te::Edit& editToWatch)
{
    editToWatch.state.addListener (this);
}

void MainComponent::detachStateListener (te::Edit& editToUnwatch)
{
    editToUnwatch.state.removeListener (this);
}

//==============================================================================
// Paths & plugin cache
//==============================================================================
juce::File MainComponent::getStudioRootDir() const
{
    if (headlessSmokeTest && ownedSmokeLayoutDirectory != juce::File())
    {
        ownedSmokeLayoutDirectory.createDirectory();
        return ownedSmokeLayoutDirectory;
    }
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                   .getChildFile ("Toxic Creationz Studio");

    dir.createDirectory();
    return dir;
}

juce::File MainComponent::getProjectsDir() const
{
    auto dir = getStudioRootDir().getChildFile ("Projects");
    dir.createDirectory();
    return dir;
}

juce::File MainComponent::getDefaultProjectFile() const
{
    return getProjectsDir().getChildFile ("autosave_session.tracktionedit");
}

juce::File MainComponent::getPluginCacheFile() const
{
    return getStudioRootDir().getChildFile ("known_vst3_plugins.xml");
}

// B-M1: JUCE's dead-man's-pedal file, next to the plugin cache. The
// PluginDirectoryScanner writes the file currently being scanned into it
// and removes it on success; a leftover entry means the app died mid-scan.
juce::File MainComponent::getPluginScanPedalFile() const
{
    return getStudioRootDir().getChildFile ("known_vst3_scan_in_progress.txt");
}

// B-M1: adopt a leftover pedal entry into the engine list's blacklist.
// A file the previous run died on is blacklisted, not retried: the next
// scan inherits the engine list's blacklist into its thread-local list
// (see startVst3Scan) and skips it without launching a child process.
// The pedal file is deleted after adoption so a stale entry cannot be
// applied twice. No-op when the pedal file does not exist.
void MainComponent::adoptLeftoverScanPedal()
{
    const auto pedalFile = getPluginScanPedalFile();

    if (! pedalFile.existsAsFile())
        return;

    juce::PluginDirectoryScanner::applyBlacklistingsFromDeadMansPedal (
        engine.getPluginManager().knownPluginList, pedalFile);
    pedalFile.deleteFile();
}

void MainComponent::loadCachedPlugins()
{
    const auto cacheFile = getPluginCacheFile();

    // B-M1: adopt any leftover scan pedal before the cached list is
    // loaded, so a plugin the previous run died on is blacklisted from
    // the first scan of this session. (KnownPluginList::clear() below
    // clears types only, not the blacklist, so the adoption survives.)
    adoptLeftoverScanPedal();

    if (! cacheFile.existsAsFile())
        return;

    if (auto xml = juce::XmlDocument::parse (cacheFile))
    {
        auto& knownList = engine.getPluginManager().knownPluginList;
        knownList.clear();
        knownList.recreateFromXml (*xml);

        statusLabel.setText ("Loaded " + juce::String (knownList.getNumTypes()) + " cached VST3 plugins.",
                             juce::dontSendNotification);
    }
}

void MainComponent::saveCachedPlugins()
{
    if (auto xml = engine.getPluginManager().knownPluginList.createXml())
        xml->writeTo (getPluginCacheFile());
}

//==============================================================================
// VST3 scanner lifecycle
//==============================================================================
void MainComponent::startVst3Scan()
{
    stopVst3Scan();

    scanAbortRequested.store (false);
    const int generation = ++scanGeneration;
    scanPluginsButton.setEnabled (false);
    statusLabel.setText ("Scanning VST3 directories...", juce::dontSendNotification);

    // B-M1: adopt any leftover pedal (a file a previous run died on) and
    // hand the engine list's blacklist to the scan thread on the message
    // thread — the worker must not read the engine list itself. The scan
    // thread inherits the blacklist into its thread-local list, so a
    // blacklisted plugin is skipped without launching a child process.
    adoptLeftoverScanPedal();
    const juce::StringArray blacklistToInherit =
        engine.getPluginManager().knownPluginList.getBlacklistedFiles();

    scanThread = std::make_unique<Vst3ScanThread> (*this, generation,
                                                    blacklistToInherit,
                                                    getPluginScanPedalFile());
    scanThread->startThread();
}

void MainComponent::stopVst3Scan (int timeoutMs)
{
    if (scanThread == nullptr)
        return;

    scanAbortRequested.store (true);
    scanThread->signalThreadShouldExit();
    const bool joined = scanThread->stopThread (timeoutMs);

    if (joined)
    {
        scanThread.reset();
    }
    else
    {
        // Never destroy a thread that may still be running: quarantine and reap later.
        retiredScanThreads.push_back (std::move (scanThread));
    }

    // A-07: cancelling a scan used to leave the Scan button disabled
    // forever — only the completion publish lambda re-enabled it, and a
    // cancelled scan never publishes. Re-enable here, on both the joined
    // and the quarantined paths: a new scan is always startable (its own
    // startVst3Scan disables the button again), and the superseded
    // generation's publish lambda still drops itself via the gen check.
    scanPluginsButton.setEnabled (true);
}

void MainComponent::reapRetiredScanThreads()
{
    for (auto it = retiredScanThreads.begin(); it != retiredScanThreads.end(); )
    {
        auto& retired = *it;

        if (retired->isFinished() && retired->stopThread (0))
            it = retiredScanThreads.erase (it);
        else
            ++it;
    }
}

bool MainComponent::isVst3ScanRunning() const
{
    return scanThread != nullptr || ! retiredScanThreads.empty();
}

//==============================================================================
// Session management
//==============================================================================
void MainComponent::installEditFilePathResolver (te::Edit& targetEdit)
{
    juce::Component::SafePointer<MainComponent> safeThis (this);

    targetEdit.filePathResolver = [safeThis] (const juce::String& path) -> juce::File
    {
        if (path.isEmpty())
            return {};

        if (juce::File::isAbsolutePath (path))
            return juce::File (path);

        if (safeThis != nullptr)
        {
            const auto editDir = safeThis->currentEditFile.getParentDirectory();

            if (editDir.isDirectory())
            {
                const auto relativeToEdit = editDir.getChildFile (path);

                if (relativeToEdit.existsAsFile())
                    return relativeToEdit;
            }

            const auto takesDir = WaveformEditorComponent::getDefaultTakesDirectory (safeThis->currentEditFile);
            const auto relativeToTakes = takesDir.getChildFile (path);

            if (relativeToTakes.existsAsFile())
                return relativeToTakes;

            const auto relativeToRiffs = RiffLibrary::getDefaultLibraryDirectory().getChildFile (path);

            if (relativeToRiffs.existsAsFile())
                return relativeToRiffs;

            if (editDir.isDirectory())
                return editDir.getChildFile (path);
        }

        return juce::File::getCurrentWorkingDirectory().getChildFile (path);
    };
}

void MainComponent::attachEdit (te::Edit& editToAttach)
{
    installEditFilePathResolver (editToAttach);
    recordingManager.setEdit (&editToAttach);
    arrangementView.setEdit (&editToAttach);
    pianoRoll.setTarget (&editToAttach, arrangementView.getSelectedClipID());
    mixerComponent.setEdit (&editToAttach);
    modularRackComponent.setEdit (&editToAttach);
    bgmGeneratorComponent.setEdit (&editToAttach);
    ipcServer.setEdit (&editToAttach);
    waveformEditorComponent.setTarget (&editToAttach, arrangementView.getSelectedClipID());
    midiKeyboardDock.setEdit (&editToAttach);
    scriptPrompter.setEdit (&editToAttach);
    rpgSoundboardComponent.setEdit (&editToAttach);
    ghostTutorComponent.setEdit (&editToAttach);
    bpmSlider.setValue (editToAttach.tempoSequence.getTempo (0)->getBpm(), juce::dontSendNotification);
    syncTransportControlsFromEdit();
}

void MainComponent::syncTransportControlsFromEdit()
{
    if (edit == nullptr)
        return;

    clickToggleButton.setToggleState (edit->clickTrackEnabled.get(), juce::dontSendNotification);
    loopToggleButton.setToggleState (edit->getTransport().looping.get(), juce::dontSendNotification);
    countInButton.setToggleState (RecordingManager::getCountInBars (*edit) > 0, juce::dontSendNotification);
    recordButton.setToggleState (recordingManager.isRecording(), juce::dontSendNotification);
    updateTransportPositionReadout();
}

void MainComponent::updateTransportPositionReadout()
{
    if (edit == nullptr)
        return;

    const auto bb = edit->tempoSequence.toBarsAndBeats (edit->getTransport().getPosition());
    const juce::String posText = "Bar " + juce::String (bb.bars + 1) + "." + juce::String (bb.getWholeBeats() + 1);

    if (transportPosLabel.getText() != posText)
        transportPosLabel.setText (posText, juce::dontSendNotification);
}

void MainComponent::guardUnsavedChanges (std::function<void (bool)> onProceed)
{
    if (onProceed == nullptr)
        return;

    if (! hasUnsavedChanges())
    {
        onProceed (true);
        return;
    }

    juce::Component::SafePointer<MainComponent> safeThis (this);

    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::WarningIcon)
                       .withTitle ("Unsaved Changes")
                       .withMessage ("The current session has unsaved changes. Save before continuing?")
                       .withButton (juce::MessageBoxButtonOptions ("Save", 1).withPreferredAction())
                       .withButton (juce::MessageBoxButtonOptions ("Discard", 2)
                                        .withRole (juce::MessageBoxButtonRole::destroy))
                       .withButton (juce::MessageBoxButtonOptions ("Cancel", 0)
                                        .withRole (juce::MessageBoxButtonRole::cancel))
                       .withAssociatedComponent (this);

    alertBox = juce::AlertWindow::showScopedAsync (options,
        [safeThis, onProceed] (int result)
        {
            if (safeThis == nullptr)
                return;

            if (result == 1)  // Save
            {
                safeThis->saveSession ([safeThis, onProceed] (bool saved)
                {
                    if (safeThis != nullptr && saved)
                        onProceed (true);
                });
            }
            else if (result == 2)  // Discard
            {
                // Discarding throws the unsaved work away — its autosave
                // goes with it, or the next launch would offer to restore
                // work the user explicitly discarded.
                safeThis->deleteAutosaveFor (safeThis->currentEditFile);
                onProceed (true);
            }
            // 0 == Cancel: abort the pending action.
        });
}

void MainComponent::createNewSession (const juce::File& targetFile, bool seedDefaultContent, bool untitled)
{
    if (edit != nullptr)
    {
        // Detach views/listeners before ~Edit() runs its synchronous teardown.
        recordingManager.setEdit (nullptr);
        arrangementView.setEdit (nullptr);
        pianoRoll.setTarget (nullptr, {});
        mixerComponent.setEdit (nullptr);
        modularRackComponent.setEdit (nullptr);
        bgmGeneratorComponent.setEdit (nullptr);
        ipcServer.setEdit (nullptr);
        waveformEditorComponent.setTarget (nullptr, {});
        midiKeyboardDock.setEdit (nullptr);
        scriptPrompter.setEdit (nullptr);
        rpgSoundboardComponent.setEdit (nullptr);
        ghostTutorComponent.setEdit (nullptr);

        edit->getTransport().stop (false, false);
        te::PluginWindowState::hideAllWindowsTemporarily (*edit);
        detachStateListener (*edit);
        edit->filePathResolver = nullptr;
        edit.reset();
    }

    currentEditFile = targetFile;
    sessionUntitled = untitled;

    // Non-destructive: never delete targetFile here.
    edit = te::createEmptyEdit (engine, currentEditFile);
    edit->ensureNumberOfAudioTracks (4);
    edit->tempoSequence.getTempo (0)->setBpm (124.0);

    if (seedDefaultContent)
    {
        auto tracks = te::getAudioTracks (*edit);

        if (! tracks.isEmpty())
        {
            auto* track1 = tracks[0];
            track1->setName ("Lead Synth");

            if (auto synth = edit->getPluginCache().createNewPlugin (te::FourOscPlugin::xmlTypeName, {}))
                track1->pluginList.insertPlugin (synth, 0, nullptr);

            const tracktion::TimeRange barOne {
                tracktion::TimePosition::fromSeconds (0.0),
                edit->tempoSequence.toTime (tracktion::BeatPosition::fromBeats (4.0))
            };

            if (auto* clip = dynamic_cast<te::MidiClip*> (
                    track1->insertNewClip (te::TrackItem::Type::midi, "Intro Riff", barOne, nullptr)))
            {
                auto& seq = clip->getSequence();
                auto& um = edit->getUndoManager();

                seq.addNote (60, tracktion::BeatPosition::fromBeats (0.0), tracktion::BeatDuration::fromBeats (1.0), 110, 0, &um);
                seq.addNote (63, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (1.0), 105, 0, &um);
                seq.addNote (67, tracktion::BeatPosition::fromBeats (2.0), tracktion::BeatDuration::fromBeats (1.0), 115, 0, &um);
                seq.addNote (70, tracktion::BeatPosition::fromBeats (3.0), tracktion::BeatDuration::fromBeats (1.0), 120, 0, &um);
            }
        }
    }

    suppressDirtyTracking = true;
    attachStateListener (*edit);
    attachEdit (*edit);
    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();
    sessionDirty = false;
    hasAutosaveEpoch = false; // spec 06 (c): the epoch belongs to this Edit
    snapshotSavedState();
    suppressDirtyTracking = false;

    updateWindowTitle();
}

bool MainComponent::loadSessionFromFileSafely (const juce::File& fileToLoad, juce::String* errorOut)
{
    if (errorOut != nullptr)
        errorOut->clear();

    auto fail = [errorOut] (const juce::String& message)
    {
        if (errorOut != nullptr)
            *errorOut = message;

        return false;
    };

    if (fileToLoad == juce::File() || ! fileToLoad.existsAsFile())
        return fail ("File not found: " + fileToLoad.getFullPathName());

    if (fileToLoad.getSize() == 0)
        return fail ("File is empty: " + fileToLoad.getFileName());

    auto xml = juce::XmlDocument::parse (fileToLoad);

    if (xml == nullptr || ! xml->hasTagName ("EDIT"))
        return fail ("Not a valid Tracktion edit: " + fileToLoad.getFileName());

    auto candidateEdit = te::loadEditFromFile (engine, fileToLoad);

    if (candidateEdit == nullptr)
        return fail ("Failed to load: " + fileToLoad.getFileName());

    // O-M8: a session that names a plugin type this build cannot instantiate
    // (every VST3 type on Android, JUCE_PLUGINHOST_VST3=0) loads with that
    // plugin silently gone. Report exactly which types were dropped, once
    // per session load. Nothing is printed when nothing was lost, so
    // desktop / smoke behaviour is unchanged for clean sessions.
    if (const auto dropped = PluginPresetManager::findDroppedPluginTypes (juce::ValueTree::fromXml (*xml), *candidateEdit);
        ! dropped.isEmpty())
    {
        std::cerr << "[SESSION_LOAD] WARNING: session '" << fileToLoad.getFileName()
                  << "' dropped " << dropped.size()
                  << " unsupported plugin type(s) on load (not available in this build): "
                  << dropped.joinIntoString (", ") << std::endl;
    }

    if (edit != nullptr)
    {
        // Detach views/listeners before ~Edit() runs its synchronous teardown.
        recordingManager.setEdit (nullptr);
        arrangementView.setEdit (nullptr);
        pianoRoll.setTarget (nullptr, {});
        mixerComponent.setEdit (nullptr);
        modularRackComponent.setEdit (nullptr);
        bgmGeneratorComponent.setEdit (nullptr);
        ipcServer.setEdit (nullptr);
        waveformEditorComponent.setTarget (nullptr, {});
        midiKeyboardDock.setEdit (nullptr);
        scriptPrompter.setEdit (nullptr);
        rpgSoundboardComponent.setEdit (nullptr);
        ghostTutorComponent.setEdit (nullptr);

        edit->getTransport().stop (false, false);
        te::PluginWindowState::hideAllWindowsTemporarily (*edit);
        detachStateListener (*edit);
        edit->filePathResolver = nullptr;
        edit.reset();
    }

    edit = std::move (candidateEdit);
    currentEditFile = fileToLoad;
    sessionUntitled = false;

    suppressDirtyTracking = true;
    attachStateListener (*edit);
    attachEdit (*edit);
    edit->getUndoManager().clearUndoHistory();
    edit->resetChangedStatus();
    sessionDirty = false;
    hasAutosaveEpoch = false; // spec 06 (c): the epoch belongs to this Edit
    snapshotSavedState();
    suppressDirtyTracking = false;

    updateWindowTitle();
    return true;
}

void MainComponent::saveSession (std::function<void (bool)> completion)
{
    if (edit == nullptr)
    {
        if (completion != nullptr)
            completion (false);
        return;
    }

    if (sessionUntitled)
    {
        saveSessionAsDialog (completion);
        return;
    }

    if (currentEditFile == juce::File())
        currentEditFile = getDefaultProjectFile();

    currentEditFile.getParentDirectory().createDirectory();

    // Suppress first: flushState() stamps appVersion/modifiedBy properties,
    // which would otherwise trip the listener and flip dirty momentarily.
    suppressDirtyTracking = true;
    edit->flushState();

    // Atomic save (recon6 T-11): the XML is written to a `.tmp` sibling and
    // renamed into place, and the previous good save is kept as a
    // one-generation `.bak` first — so a failed or interrupted save can
    // never truncate the live project file, and the last good save always
    // survives next to it. The `.bak` copy is best-effort: if it fails the
    // save still proceeds (the live file is untouched until the rename).
    bool saved = false;
    if (auto xml = edit->state.createXml())
    {
        const auto tmpFile = tcs::tempSiblingFor (currentEditFile);
        const auto bakFile = currentEditFile.withFileExtension (".bak");
        tmpFile.deleteFile(); // stale .tmp from a crashed save is ours to remove

        if (xml->writeTo (tmpFile))
        {
            if (currentEditFile.existsAsFile())
                currentEditFile.copyFileTo (bakFile);

            saved = tcs::atomicReplaceFile (tmpFile, currentEditFile);
            if (! saved)
                tmpFile.deleteFile();
        }
    }

    suppressDirtyTracking = false;

    if (saved)
    {
        edit->resetChangedStatus();
        sessionDirty = false;
        snapshotSavedState();

        // T-02: a real save supersedes any autosave of this session.
        deleteAutosaveFor (currentEditFile);

        statusLabel.setText ("Saved: " + currentEditFile.getFileName(), juce::dontSendNotification);
        updateWindowTitle();
    }
    else
    {
        statusLabel.setText ("Save failed: " + currentEditFile.getFullPathName(), juce::dontSendNotification);
    }

    if (completion != nullptr)
        completion (saved);
}

void MainComponent::saveSessionAsDialog (std::function<void (bool)> completion)
{
    if (edit == nullptr)
    {
        if (completion != nullptr)
            completion (false);
        return;
    }

    const auto suggested = currentEditFile.existsAsFile()
                               ? currentEditFile
                               : getProjectsDir().getChildFile ("untitled.tracktionedit");

    activeFileChooser = std::make_unique<juce::FileChooser> (
        "Save Tracktion Edit As", suggested, "*.tracktionedit");

    juce::Component::SafePointer<MainComponent> safeThis (this);

    activeFileChooser->launchAsync (
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis, completion] (const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr)
            {
                if (completion != nullptr)
                    completion (false);
                return;
            }

            auto target = chooser.getResult();

            if (target == juce::File())
            {
                if (completion != nullptr)
                    completion (false);
                return;
            }

            if (! target.hasFileExtension (".tracktionedit"))
                target = target.withFileExtension (".tracktionedit");

            safeThis->currentEditFile = target;
            safeThis->sessionUntitled = false;
            if (safeThis->edit != nullptr)
                safeThis->installEditFilePathResolver (*safeThis->edit);
            safeThis->saveSession (completion);
        });
}

//==============================================================================
// T-02: periodic autosave + crash recovery
//==============================================================================
juce::File MainComponent::getAutosaveFileFor (const juce::File& sessionFile) const
{
    // The parent-path hash keeps two same-named sessions in different
    // folders from sharing (and silently overwriting) one recovery file.
    const auto tag = sessionFile.getFileNameWithoutExtension() + "_"
                     + juce::String::toHexString (sessionFile.getParentDirectory().getFullPathName().hashCode());
    return getProjectsDir().getChildFile (".autosave")
        .getChildFile (tag + ".recovery.tracktionedit");
}

juce::File MainComponent::getAutosaveSidecarFor (const juce::File& sessionFile) const
{
    const auto tag = sessionFile.getFileNameWithoutExtension() + "_"
                     + juce::String::toHexString (sessionFile.getParentDirectory().getFullPathName().hashCode());
    return getProjectsDir().getChildFile (".autosave")
        .getChildFile (tag + ".recovery.txt");
}

void MainComponent::writeAutosave()
{
    if (edit == nullptr || currentEditFile == juce::File())
        return;

    const auto recoveryFile = getAutosaveFileFor (currentEditFile);
    recoveryFile.getParentDirectory().createDirectory();

    // Same snapshot as saveSession (flushState stamps version metadata),
    // but a recovery copy only: dirty state, the saved snapshot and the
    // status line are all untouched, and a failed write is silent — the
    // next interval retries and the real session file is never at risk.
    // Spec 06, criterion 2: the recovery write is atomic — the XML goes
    // to a `.tmp` sibling (tcs::tempSiblingFor) and is renamed into place
    // (tcs::atomicReplaceFile), so a crash mid-write leaves either the old
    // recovery or the new one, never a half-file. Only the temp-sibling +
    // atomic-replace primitives are reused here, NOT the guard's
    // audio-extension validators: the recovery file is .tracktionedit.
    // This does not touch T-11, which owns atomic saves for the REAL
    // session file; making the recovery write atomic is a separate path.
    // On failure only the `.tmp` is deleted, never the destination, so a
    // failed write leaves the previous good recovery intact.
    suppressDirtyTracking = true;
    edit->flushState();

    bool written = false;
    const auto tmpFile = tcs::tempSiblingFor (recoveryFile);
    tmpFile.deleteFile(); // stale .tmp from a crashed write is ours to remove
    if (auto xml = edit->state.createXml())
        written = xml->writeTo (tmpFile);

    suppressDirtyTracking = false;

    if (written && tcs::atomicReplaceFile (tmpFile, recoveryFile))
    {
        // One-line sidecar: the session file this recovery was taken from.
        getAutosaveSidecarFor (currentEditFile).replaceWithText (currentEditFile.getFullPathName());
        // Spec 06 (c): remember the edit epoch at this write, so the
        // timer can skip the next interval when nothing changed since.
        lastAutosaveEpoch = MixdownExporter::captureEditEpoch (*edit);
        hasAutosaveEpoch = true;
    }
    else
    {
        tmpFile.deleteFile();
    }
}

void MainComponent::deleteAutosaveFor (const juce::File& sessionFile)
{
    if (sessionFile == juce::File())
        return;

    getAutosaveFileFor (sessionFile).deleteFile();
    getAutosaveSidecarFor (sessionFile).deleteFile();
}

void MainComponent::maybeOfferAutosaveRecovery()
{
    if (headlessSmokeTest)
        return;

    const auto recoveryDir = getProjectsDir().getChildFile (".autosave");
    if (! recoveryDir.isDirectory())
        return;

    // Offer the newest recovery only; an older one for another project
    // stays on disk for a later launch.
    juce::File newestRecovery;
    juce::Time newestTime;
    for (const auto& candidate : recoveryDir.findChildFiles (juce::File::findFiles, false, "*.recovery.tracktionedit"))
    {
        const auto modified = candidate.getLastModificationTime();
        if (newestRecovery == juce::File() || modified > newestTime)
        {
            newestRecovery = candidate;
            newestTime = modified;
        }
    }

    if (newestRecovery == juce::File())
        return;

    // The sidecar names the session this recovery was taken from. A
    // recovery without one is unattributable — it could belong to any
    // same-named session — so it is skipped rather than risk restoring the
    // wrong project. (writeAutosave always writes the sidecar alongside.)
    // NOTE: the recovery file is <tag>.recovery.tracktionedit, so the sidecar
    // is <tag>.recovery.txt — strip the ".recovery" segment too, not just
    // the last extension (getFileNameWithoutExtension() alone would give
    // "<tag>.recovery.recovery.txt", which never exists).
    const auto sidecar = newestRecovery.getSiblingFile (
        newestRecovery.getFileNameWithoutExtension().upToLastOccurrenceOf (".recovery", false, false)
        + ".recovery.txt");
    if (! sidecar.existsAsFile())
        return;

    const auto recorded = sidecar.loadFileAsString().trim();
    if (recorded.isEmpty())
        return;

    const juce::File sessionFile (recorded);

    // A recovery older than its session file is superseded: the session was
    // saved after the autosave was taken, so it already contains everything
    // the recovery has. Drop it silently instead of offering a stale restore.
    if (sessionFile.existsAsFile() && sessionFile.getLastModificationTime() >= newestTime)
    {
        newestRecovery.deleteFile();
        sidecar.deleteFile();
        return;
    }

    juce::Component::SafePointer<MainComponent> safeThis (this);

    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::QuestionIcon)
                       .withTitle ("Recover Autosave?")
                       .withMessage ("An autosave of \"" + sessionFile.getFileName()
                                     + "\" from " + newestTime.toString (true, true)
                                     + " is newer than the last save. Restore it?")
                       .withButton (juce::MessageBoxButtonOptions ("Restore", 1).withPreferredAction())
                       .withButton (juce::MessageBoxButtonOptions ("Discard", 2)
                                        .withRole (juce::MessageBoxButtonRole::destroy))
                       .withAssociatedComponent (this);

    alertBox = juce::AlertWindow::showScopedAsync (options,
        [safeThis, newestRecovery, sessionFile] (int result)
        {
            if (safeThis == nullptr)
                return;

            if (result == 2)  // Discard
            {
                newestRecovery.deleteFile();
                safeThis->deleteAutosaveFor (sessionFile);
                return;
            }

            if (result != 1)  // dismissed: keep the recovery for next launch
                return;

            // The startup session is freshly loaded and clean, but the user
            // may have started editing before answering — route through the
            // same guard as every other session switch.
            safeThis->guardUnsavedChanges ([safeThis, newestRecovery, sessionFile] (bool proceed)
            {
                if (safeThis == nullptr || ! proceed)
                    return;

                juce::String error;
                if (! safeThis->loadSessionFromFileSafely (newestRecovery, &error))
                {
                    safeThis->statusLabel.setText (error, juce::dontSendNotification);
                    return;
                }

                // The recovery is the session's content, not its file: keep
                // saving to the real session file. The saved snapshot is
                // invalidated (not re-pointed at the recovery) so undo/redo
                // can never mistake restored content for saved content —
                // refreshDirtyFromSavedState() treats an invalid snapshot
                // as dirty, which is exactly right until the next save.
                safeThis->currentEditFile = sessionFile;
                safeThis->sessionUntitled = false;
                safeThis->installEditFilePathResolver (*safeThis->edit);
                safeThis->savedEditState = juce::ValueTree();
                safeThis->sessionDirty = true;
                safeThis->updateWindowTitle();
                safeThis->statusLabel.setText ("Recovered autosave: " + sessionFile.getFileName(),
                                              juce::dontSendNotification);
            });
        });
}

void MainComponent::openSessionDialog()
{
    activeFileChooser = std::make_unique<juce::FileChooser> (
        "Open Tracktion Edit", getProjectsDir(), "*.tracktionedit");

    juce::Component::SafePointer<MainComponent> safeThis (this);

    activeFileChooser->launchAsync (
        juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis] (const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr)
                return;

            const auto chosen = chooser.getResult();

            if (chosen == juce::File())
                return;

            juce::String error;

            if (! safeThis->loadSessionFromFileSafely (chosen, &error))
            {
                safeThis->statusLabel.setText (error, juce::dontSendNotification);
                return;
            }

            safeThis->statusLabel.setText ("Opened: " + chosen.getFileName(), juce::dontSendNotification);
        });
}

void MainComponent::exportMixdownDialog()
{
    if (edit == nullptr)
        return;

    const auto startDir = currentEditFile.getParentDirectory().isDirectory()
                              ? currentEditFile.getParentDirectory()
                              : getProjectsDir();

    activeFileChooser = std::make_unique<juce::FileChooser> (
        "Export Master Mixdown (WAV / FLAC / OGG)...",
        startDir.getChildFile ("MasterMixdown.wav"),
        "*.wav;*.flac;*.ogg");

    juce::Component::SafePointer<MainComponent> safeThis (this);

    activeFileChooser->launchAsync (
        juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
            | juce::FileBrowserComponent::warnAboutOverwriting,
        [safeThis] (const juce::FileChooser& chooser)
        {
            if (safeThis == nullptr || safeThis->edit == nullptr)
                return;

            auto target = chooser.getResult();

            if (target == juce::File())
                return;

            const auto ext = target.getFileExtension().toLowerCase();
            auto format = MixdownExporter::ExportFormat::wav24;
            if (ext == ".flac")
                format = MixdownExporter::ExportFormat::flac24;
            else if (ext == ".ogg")
                format = MixdownExporter::ExportFormat::oggVorbis;
            else if (ext.isEmpty())
            {
                target = target.withFileExtension (".wav");
                format = MixdownExporter::ExportFormat::wav24;
            }

            const auto range = MixdownExporter::getDefaultExportRange (*safeThis->edit);

            // Recon6 Q-02: the GUI pick goes through the same choke point
            // as the RPC export — the open project file is never a valid
            // target, and only audio extensions are allowed. No location
            // confinement here: the user chose this file in the dialog.
            // (The render itself also refuses `protectedFile`, below.)
            const auto safeTarget = tcs::resolveSafeExportPath (
                target, safeThis->currentEditFile, {});
            if (! safeTarget.ok)
            {
                safeThis->statusLabel.setText ("Export refused: " + safeTarget.error,
                                               juce::dontSendNotification);
                return;
            }
            target = safeTarget.file;

            // Audit A-m3: the mixdown renders on the shared pool with a
            // modal progress window, so the UI stays live and the user can
            // cancel; a cancelled export leaves no partial file behind.
            RenderProgressWindow progressWindow ("Exporting Master Mixdown...");
            progressWindow.showModal();

            MixdownExporter::RenderOptions options;
            options.onProgress = progressWindow.makeProgressCallback();
            options.protectedFile = safeThis->currentEditFile;

            const auto outcome = MixdownExporter::renderEditToFile (*safeThis->edit, target, range,
                                                                    format, 44100.0, options);
            progressWindow.dismiss();

            juce::String status;
            if (outcome == MixdownExporter::RenderOutcome::succeeded)
                status = "Exported: " + target.getFileName();
            else if (outcome == MixdownExporter::RenderOutcome::cancelled)
                status = "Export cancelled: " + target.getFileName();
            else if (outcome == MixdownExporter::RenderOutcome::timedOut)
                status = "Export timed out: " + target.getFileName();
            else if (outcome == MixdownExporter::RenderOutcome::editedDuringRender)
                status = "Export failed: the session changed during the render — try again";
            else if (outcome == MixdownExporter::RenderOutcome::busy)
                status = "Export failed: another render is already running";
            else
                status = "Export failed: " + target.getFileName();

            safeThis->statusLabel.setText (status, juce::dontSendNotification);
        });
}

void MainComponent::updateWindowTitle()
{
    if (auto* topWindow = findParentComponentOfClass<juce::DocumentWindow>())
    {
        const auto suffix = currentEditFile.exists() ? (" — " + currentEditFile.getFileName())
                                                     : juce::String();

        topWindow->setName (JUCE_APPLICATION_NAME_STRING + suffix + (sessionDirty ? " •" : ""));
    }
}

void MainComponent::timerCallback()
{
    reapRetiredScanThreads();
    updateTransportPositionReadout();
    mixerComponent.refreshMeters();

    if (edit != nullptr)
    {
        const auto& t = edit->getTransport();
        studioMonitorCallback.transportSec.store (t.getPosition().inSeconds(), std::memory_order_relaxed);
        studioMonitorCallback.transportPlaying.store (t.isPlaying(), std::memory_order_release);
    }
    else
    {
        studioMonitorCallback.transportPlaying.store (false, std::memory_order_release);
    }

    if (edit != nullptr && (edit->getTransport().isPlaying() || recordingManager.isRecording()))
    {
        const double posSec = edit->getTransport().getPosition().inSeconds();

        // P-07: the engine already measures per-block CPU — Tracktion's
        // DeviceManager wraps every device block in a
        // ScopedPerformanceMeasurement (pinned tracktion_engine c629312,
        // tracktion_DeviceManager.cpp) — but nothing in TCS ever read it.
        // Polled here on the message thread only (no audio-thread work):
        // getCpuUsage() is the 0..1 fraction of CPU time in the audio
        // callback, and getCPUStatistics().meanSeconds is the mean block
        // wall time. The 50% line is the Pack 5 rule of thumb, labelled
        // as such — it is not a TCS requirement. The log line fires once
        // per crossing (not every tick) so a hot session does not spam.
        const float cpuUsage = engine.getDeviceManager().getCpuUsage();
        const double meanBlockMs = engine.getDeviceManager().getCPUStatistics().meanSeconds * 1000.0;
        const juce::String cpuText = " CPU " + juce::String (cpuUsage * 100.0f, 0) + "% (block "
                                   + juce::String (meanBlockMs, 2) + " ms)";
        if (cpuUsage > 0.5f && ! cpuOver50Logged)
        {
            cpuOver50Logged = true;
            std::cerr << "[P-07] audio CPU above 50% (Pack 5 rule of thumb): "
                      << (cpuUsage * 100.0f) << "%, mean block "
                      << meanBlockMs << " ms" << std::endl;
        }
        else if (cpuUsage <= 0.5f)
        {
            cpuOver50Logged = false;
        }

        statusLabel.setText (
            (recordingManager.isRecording() ? "Recording: " : "Playing: ") + juce::String (posSec, 2) + "s" + cpuText,
            juce::dontSendNotification);
        arrangementView.repaint();
    }

    // T-02: periodic autosave — best-effort crash recovery, never a save.
    // Fires on the existing 30 Hz timer when the session is dirty and the
    // interval has elapsed. Skipped while recording (never snapshot a live
    // take) and in headless smoke-test runs. The dirty flag, the saved
    // snapshot and the status line are untouched: only a manual save clears
    // them, so an autosave can never masquerade as a save.
    // Spec 06, criterion 5 — further safety gates. A blocked gate leaves
    // lastAutosaveAt untouched, so the write fires on the next tick once
    // the gate clears instead of waiting out another full interval:
    // (a) a modal dialog is open (JUCE ModalComponentManager); (b) a
    // mixdown/stem render is in progress (MixdownExporter flag — the
    // render wait pumps the message loop, so the timer can fire
    // mid-render); (c) nothing changed since the last autosave (edit
    // epoch, undo-time only). NOT gated: mid-action — no clean
    // UndoManager signal exists for "a user gesture is open" (see the
    // PR body); the epoch gate is the closest available signal.
    if (! headlessSmokeTest && edit != nullptr && sessionDirty
        && ! recordingManager.isRecording()
        && juce::Time::getCurrentTime() > lastAutosaveAt + juce::RelativeTime::seconds (autosaveIntervalSeconds)
        && juce::ModalComponentManager::getInstance()->getNumModalComponents() == 0
        && ! MixdownExporter::isRenderInProgress()
        && (! hasAutosaveEpoch || MixdownExporter::captureEditEpoch (*edit).movedSince (lastAutosaveEpoch)))
    {
        lastAutosaveAt = juce::Time::getCurrentTime();
        writeAutosave();
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff12151c));
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::F11Key)
    {
        toggleFullScreenMode();
        return true;
    }

    if (key == juce::KeyPress::escapeKey && commandPalette != nullptr && commandPalette->isOpen())
    {
        commandPalette->close();
        return true;
    }

    if (key == juce::KeyPress::escapeKey && fullScreenActive)
    {
        setFullScreenMode (false);
        return true;
    }

    if (key == juce::KeyPress::homeKey)
    {
        if (edit != nullptr)
        {
            edit->getTransport().setPosition (tracktion::TimePosition::fromSeconds (0.0));
            arrangementView.repaint();
        }
        return true;
    }

    if (juce::Component::getCurrentlyFocusedComponent() == nullptr
        || dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
    {
        if (pianoRoll.isVisible() && pianoRoll.handleKeyPress (key))
            return true;
        if (arrangementView.handleKeyPress (key))
            return true;
    }

    if (key == juce::KeyPress::spaceKey)
    {
        if (edit != nullptr)
        {
            if (recordingManager.isRecording())
                recordingManager.stopRecording();
            else if (edit->getTransport().isPlaying())
                edit->getTransport().stop (false, false);
            else
                edit->getTransport().play (false);
        }

        return true;
    }

    if (! key.getModifiers().isCommandDown()
        && (key.getTextCharacter() == 'r' || key.getTextCharacter() == 'R'))
    {
        if (juce::Component::getCurrentlyFocusedComponent() == nullptr
            || dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
        {
            recordButton.triggerClick();
            return true;
        }
    }

    if (key.getModifiers().isCommandDown())
    {
        const int code = juce::CharacterFunctions::toLowerCase (static_cast<juce::juce_wchar> (key.getKeyCode()));

        if (code == 'k')
        {
            openCommandPalette();
            return true;
        }

        if (code == '1')
        {
            setWorkspaceMode (WorkspaceMode::studio);
            return true;
        }
        if (code == '2')
        {
            setWorkspaceMode (WorkspaceMode::modularRack);
            return true;
        }
        if (code == '3')
        {
            setWorkspaceMode (WorkspaceMode::voBooth);
            return true;
        }

        if (code == 'z' && ! key.getModifiers().isShiftDown())
        {
            undoButton.triggerClick();
            return true;
        }

        if (code == 'y' || (code == 'z' && key.getModifiers().isShiftDown()))
        {
            redoButton.triggerClick();
            return true;
        }

        if (code == 's')
        {
            saveSession();
            return true;
        }

        const auto ch = key.getTextCharacter();
        if (ch == '=' || ch == '+' || code == '=')
        {
            arrangementView.zoomIn();
            pianoRoll.zoomIn();
            return true;
        }

        if (ch == '-' || code == '-')
        {
            arrangementView.zoomOut();
            pianoRoll.zoomOut();
            return true;
        }
    }

    return false;
}

void MainComponent::resized()
{
    if (commandPalette != nullptr)
        commandPalette->setBounds (getLocalBounds());

    auto area = getLocalBounds().reduced (12);
    const bool useDefaultFixedHeader = (uiScalePercent == 100 && ! touchModeEnabled && area.getWidth() >= 1240);

    if (useDefaultFixedHeader)
    {
        auto row1 = area.removeFromTop (30);
        area.removeFromTop (4);

        auto addRowItem = [] (juce::Rectangle<int>& row, juce::Component& comp, int width, int gap = 4)
        {
            comp.setBounds (row.removeFromLeft (width));
            row.removeFromLeft (gap);
        };

        // WP-01: exactly eight persistent buttons - transport cluster
        // (RTZ/play/stop/record/loop) + File + Command + Workspace.
        addRowItem (row1, rtzButton, 28);
        addRowItem (row1, playButton, 46);
        addRowItem (row1, stopButton, 46);
        addRowItem (row1, recordButton, 44);
        addRowItem (row1, loopToggleButton, 46);
        row1.removeFromLeft (6);
        bpmSlider.setBounds (row1.removeFromLeft (120));
        row1.removeFromLeft (4);
        transportPosLabel.setBounds (row1.removeFromLeft (78));
        row1.removeFromLeft (6);
        addRowItem (row1, fileButton, 56);
        addRowItem (row1, commandButton, 84);
        statusLabel.setBounds (row1);

        // The swipe bar stays full-width; the workspace menu replaces the
        // three visible workspace tabs.
        auto workspaceRow = area.removeFromTop (28);
        workspaceSwipeBar.setBounds (workspaceRow);
        workspaceMenuButton.setBounds (workspaceRow.removeFromLeft (110));
        area.removeFromTop (6);
    }
    else
    {
        // WO-039: Scaled / Touch / Narrow wrapping header (zero clipping or overlap up to 200%).
        // Desktop's global scale already converts logical pixels to physical
        // pixels. Do not multiply the controls a second time.
        constexpr float layoutScale = 1.0f;
        const int btnH = std::max ((touchModeEnabled || uiScalePercent > 100) ? 32 : 30,
                                   juce::roundToInt (30.0f * layoutScale));
        const int gap = std::max (4, juce::roundToInt (4.0f * layoutScale));
        const int maxRowW = std::max (200, area.getWidth());

        struct HeaderItem { juce::Component* comp; int baseW; };
        auto layoutFlowGroup = [&] (const std::vector<HeaderItem>& items, juce::Component* trailingFill = nullptr)
        {
            juce::Rectangle<int> groupBounds;
            auto row = area.removeFromTop (btnH);
            groupBounds = row;
            int x = row.getX();

            for (const auto& it : items)
            {
                const int w = juce::jlimit (24, maxRowW, juce::roundToInt (static_cast<float> (it.baseW) * layoutScale));
                if (x > row.getX() && x + w > row.getRight())
                {
                    area.removeFromTop (gap);
                    row = area.removeFromTop (btnH);
                    groupBounds = groupBounds.getUnion (row);
                    x = row.getX();
                }
                it.comp->setBounds (x, row.getY(), w, btnH);
                x += w + gap;
            }

            if (trailingFill != nullptr)
            {
                const int rem = row.getRight() - x;
                if (rem >= std::min (180, maxRowW))
                {
                    trailingFill->setBounds (x, row.getY(), rem, btnH);
                }
                else
                {
                    area.removeFromTop (gap);
                    row = area.removeFromTop (btnH);
                    groupBounds = groupBounds.getUnion (row);
                    trailingFill->setBounds (row);
                }
            }

            area.removeFromTop (gap);
            return groupBounds;
        };

        // WP-01: same eight persistent controls, wrapped when narrow.
        layoutFlowGroup ({
            { &rtzButton, 32 }, { &playButton, 46 }, { &stopButton, 46 }, { &recordButton, 44 },
            { &loopToggleButton, 46 }, { &bpmSlider, 120 }, { &transportPosLabel, 78 },
            { &fileButton, 56 }, { &commandButton, 84 }
        }, &statusLabel);

        const auto wsBounds = layoutFlowGroup ({ { &workspaceMenuButton, 110 } });
        workspaceSwipeBar.setBounds (wsBounds);
    }

    int minWorkspaceHeight = 0;
    int numDockedPanes = 0;
    auto includePane = [&] (bool included, int minimumHeight)
    {
        if (included)
        {
            minWorkspaceHeight += minimumHeight;
            ++numDockedPanes;
        }
    };
    includePane (! isPanelDetached (DetachablePanel::arrangement), 120);
    includePane (! isPanelDetached (waveEditorToggleButton.getToggleState()
                                       ? DetachablePanel::waveEditor : DetachablePanel::pianoRoll), 120);
    includePane (mixerComponent.isVisible() && ! isPanelDetached (DetachablePanel::mixer), 80);
    includePane (modularRackComponent.isVisible() && ! isPanelDetached (DetachablePanel::rack), 80);
    minWorkspaceHeight += std::max (0, numDockedPanes - 1) * 4;

    auto includeDock = [&] (const juce::Component& dock, int height)
    {
        if (dock.isVisible())
            minWorkspaceHeight += height + 4;
    };
    includeDock (bgmGeneratorComponent, 34);
    includeDock (midiKeyboardDock, 74);
    includeDock (scriptPrompter, 170);
    includeDock (guitarTabRoll, 176);
    includeDock (mixCdBlenderComponent, 172);
    includeDock (stepSequencerComponent, 164);
    includeDock (gameForgeComponent, 196);
    includeDock (rpgSoundboardComponent, 190);
    includeDock (ghostTutorComponent, 220);

    workspaceViewport.setBounds (area);
    const bool needsScroll = minWorkspaceHeight > area.getHeight();
    dockedPanelContainer.setSize (std::max (1, area.getWidth() - (needsScroll ? 12 : 0)),
                                 std::max (area.getHeight(), minWorkspaceHeight));
    area = dockedPanelContainer.getLocalBounds();

    if (bgmGeneratorComponent.isVisible())
    {
        bgmGeneratorComponent.setBounds (area.removeFromTop (34));
        area.removeFromTop (4);
    }

    if (midiKeyboardDock.isVisible())
    {
        midiKeyboardDock.setBounds (area.removeFromBottom (74));
        area.removeFromBottom (4);
    }

    if (scriptPrompter.isVisible())
    {
        scriptPrompter.setBounds (area.removeFromBottom (170));
        area.removeFromBottom (4);
    }

    if (guitarTabRoll.isVisible())
    {
        guitarTabRoll.setBounds (area.removeFromBottom (176));
        area.removeFromBottom (4);
    }

    if (mixCdBlenderComponent.isVisible())
    {
        mixCdBlenderComponent.setBounds (area.removeFromBottom (172));
        area.removeFromBottom (4);
    }

    if (stepSequencerComponent.isVisible())
    {
        stepSequencerComponent.setBounds (area.removeFromBottom (164));
        area.removeFromBottom (4);
    }

    if (gameForgeComponent.isVisible())
    {
        gameForgeComponent.setBounds (area.removeFromBottom (196));
        area.removeFromBottom (4);
    }

    if (rpgSoundboardComponent.isVisible())
    {
        rpgSoundboardComponent.setBounds (area.removeFromBottom (190));
        area.removeFromBottom (4);
    }

    if (ghostTutorComponent.isVisible())
    {
        ghostTutorComponent.setBounds (area.removeFromBottom (220));
        area.removeFromBottom (4);
    }

    // Middle pane: the waveform editor replaces the piano roll while Wave Edit is enabled.
    const bool showWaveEditor = waveEditorToggleButton.getToggleState();
    if (! isPanelDetached (DetachablePanel::waveEditor))
        waveformEditorComponent.setVisible (showWaveEditor);
    if (! isPanelDetached (DetachablePanel::pianoRoll))
        pianoRoll.setVisible (! showWaveEditor);

    const bool showMixer = mixerComponent.isVisible() && ! isPanelDetached (DetachablePanel::mixer);
    const bool showRack  = modularRackComponent.isVisible() && ! isPanelDetached (DetachablePanel::rack);
    const bool showArr   = ! isPanelDetached (DetachablePanel::arrangement);
    const DetachablePanel activeMiddleId = showWaveEditor ? DetachablePanel::waveEditor : DetachablePanel::pianoRoll;
    const bool showMiddle = ! isPanelDetached (activeMiddleId);

    juce::Component* const middlePane = showWaveEditor
                                          ? static_cast<juce::Component*> (&waveformEditorComponent)
                                          : static_cast<juce::Component*> (&pianoRoll);

    std::array<juce::Component*, 4> dockedPanes {};
    std::array<double, 4> dockedMinH {};
    std::array<double, 4> dockedPrefW {};
    activeDockedSlots = { -1, -1, -1, -1 };
    activeDockedCount = 0;

    auto pushDocked = [&] (int slot, juce::Component* comp, double minH, double prefW)
    {
        dockedPanes[static_cast<size_t> (activeDockedCount)] = comp;
        dockedMinH[static_cast<size_t> (activeDockedCount)] = minH;
        dockedPrefW[static_cast<size_t> (activeDockedCount)] = prefW;
        activeDockedSlots[static_cast<size_t> (activeDockedCount)] = slot;
        ++activeDockedCount;
    };

    const bool anyLower = showMixer || showRack;
    const double defArr  = anyLower ? 0.30 : 0.44;
    const double defMid  = anyLower ? 0.32 : 0.56;
    const double defLow  = (showMixer && showRack) ? 0.19 : 0.38;

    if (showArr)    pushDocked (0, &arrangementView,       120.0, splitUserAdjusted ? splitWeights[0] : defArr);
    if (showMiddle) pushDocked (1, middlePane,             120.0, splitUserAdjusted ? splitWeights[1] : defMid);
    if (showMixer)  pushDocked (2, &mixerComponent,         80.0, splitUserAdjusted ? splitWeights[2] : defLow);
    if (showRack)   pushDocked (3, &modularRackComponent,   80.0, splitUserAdjusted ? splitWeights[3] : defLow);

    for (auto& bar : splitterBars)
        if (bar != nullptr)
            bar->setVisible (false);

    if (activeDockedCount == 1)
    {
        dockedPanes[0]->setBounds (area);
    }
    else if (activeDockedCount >= 2 && area.getHeight() > 0 && area.getWidth() > 0)
    {
        constexpr int barThickness = 4;
        const int numBars = activeDockedCount - 1;
        const int numItems = activeDockedCount + numBars;

        double sumWeights = 0.0;
        for (int i = 0; i < activeDockedCount; ++i)
        {
            sumWeights += std::max (0.05, dockedPrefW[static_cast<size_t> (i)]);
        }

        const double availForPanes = static_cast<double> (std::max (1, area.getHeight() - numBars * barThickness));
        std::array<double, 4> preferredHeights {};
        for (int i = 0; i < activeDockedCount; ++i)
            preferredHeights[static_cast<size_t> (i)] =
                std::max (0.05, dockedPrefW[static_cast<size_t> (i)]) / std::max (0.01, sumWeights) * availForPanes;

        // Exactly preserve the original 30/32/rest (or 44/rest) pixel split
        // until the user moves a splitter. The bars replace the existing 4px gaps.
        if (! splitUserAdjusted && showArr && showMiddle)
        {
            const int available = area.getHeight();
            const int arrangementHeight = juce::roundToInt (static_cast<float> (available) * (anyLower ? 0.30f : 0.44f));
            preferredHeights[0] = static_cast<double> (arrangementHeight);
            if (anyLower)
            {
                const int middleHeight = juce::roundToInt (static_cast<float> (available) * 0.32f);
                preferredHeights[1] = static_cast<double> (middleHeight);
                const int lowerCount = activeDockedCount - 2;
                const int remainder = available - arrangementHeight - middleHeight - numBars * barThickness;
                const int lowerHeight = remainder / lowerCount;
                for (int i = 2; i < activeDockedCount; ++i)
                    preferredHeights[static_cast<size_t> (i)] = static_cast<double> (
                        i == activeDockedCount - 1 ? remainder - lowerHeight * (lowerCount - 1) : lowerHeight);
            }
            else
            {
                preferredHeights[1] = static_cast<double> (available - arrangementHeight - barThickness);
            }
        }

        verticalLayoutManager.clearAllItems();
        std::array<juce::Component*, 7> layoutComps {};

        for (int i = 0; i < activeDockedCount; ++i)
        {
            verticalLayoutManager.setItemLayout (i * 2,
                                                 dockedMinH[static_cast<size_t> (i)],
                                                 -1.0,
                                                 preferredHeights[static_cast<size_t> (i)]);
            layoutComps[static_cast<size_t> (i * 2)] = dockedPanes[static_cast<size_t> (i)];

            if (i < numBars && splitterBars[static_cast<size_t> (i)] != nullptr)
            {
                verticalLayoutManager.setItemLayout (i * 2 + 1,
                                                     static_cast<double> (barThickness),
                                                     static_cast<double> (barThickness),
                                                     static_cast<double> (barThickness));
                splitterBars[static_cast<size_t> (i)]->setVisible (true);
                layoutComps[static_cast<size_t> (i * 2 + 1)] = splitterBars[static_cast<size_t> (i)].get();
            }
        }

        verticalLayoutManager.layOutComponents (layoutComps.data(), numItems,
                                                area.getX(), area.getY(),
                                                area.getWidth(), area.getHeight(),
                                                true, true);
    }
}
