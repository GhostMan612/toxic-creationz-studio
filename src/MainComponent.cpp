#include "MainComponent.h"

#include "HardwareRackPlugins.h"
#include "SidechainCompressorPlugin.h"
#include "VocalPitchTunerPlugins.h"

#include <juce_audio_utils/juce_audio_utils.h>

//==============================================================================
// Owned, Interruptible Background VST3 Scanner (Cooperative Cancellation)
//==============================================================================
class MainComponent::Vst3ScanThread : public juce::Thread
{
public:
    explicit Vst3ScanThread (MainComponent& ownerComponent, int generationToUse)
        : juce::Thread ("Vst3ScanThread"),
          safeOwner (&ownerComponent),
          generation (generationToUse)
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

        juce::KnownPluginList threadLocalList;

        juce::PluginDirectoryScanner scanner (
            threadLocalList,
            vst3Format,
            searchPaths,
            true,
            juce::File());

        juce::String currentPlugin;

        while (! threadShouldExit() && scanner.scanNextFile (true, currentPlugin))
        {
            auto safeTarget = safeOwner;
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

        auto xmlSnapshot = threadLocalList.createXml();
        auto safeTarget = safeOwner;

        // Capture this scan's generation: a publish posted by a superseded scan
        // must not overwrite a newer scan's results or re-enable its button.
        juce::MessageManager::callAsync ([safeTarget, xml = std::move (xmlSnapshot), gen = generation]() mutable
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
            safeTarget->statusLabel.setText (
                "VST3 Scan Complete. Found " + juce::String (knownList.getNumTypes()) + " plugins.",
                juce::dontSendNotification);
        });
    }

    bool isFinished() const noexcept { return scanFinished.load(); }

private:
    juce::Component::SafePointer<MainComponent> safeOwner;
    const int generation;
    std::atomic<bool> scanFinished { false };
};

//==============================================================================
// MainComponent
//==============================================================================
MainComponent::MainComponent()
{
    setLookAndFeel (&studioLookAndFeel);
    setWantsKeyboardFocus (true);

    // A live WASAPI real-time callback thread races the rapid headless
    // Edit/RackType teardown that --smoke-test performs, so don't open audio
    // devices on that path.
    const bool headlessSmokeTest =
        juce::JUCEApplicationBase::getCommandLineParameters().contains ("--smoke-test");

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
        riffLibrary.ensureStarterPack (RiffLibrary::getDefaultLibraryDirectory());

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
    aiBrainButton.onClick = []
    {
        auto panel = std::make_unique<AiBrainSettingsComponent>();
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
        mixerComponent.setVisible (mixerToggleButton.getToggleState());
        resized();
    };

    mixerComponent.onMixerChanged = [this] { arrangementView.repaint(); };

    rackToggleButton.setClickingTogglesState (true);
    rackToggleButton.setToggleState (true, juce::dontSendNotification);
    rackToggleButton.onClick = [this]
    {
        modularRackComponent.setVisible (rackToggleButton.getToggleState());
        resized();
    };

    bgmToggleButton.setClickingTogglesState (true);
    bgmToggleButton.setToggleState (true, juce::dontSendNotification);
    bgmToggleButton.onClick = [this]
    {
        bgmGeneratorComponent.setVisible (bgmToggleButton.getToggleState());
        resized();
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

        if (on && midiKeyboardDock.isShowing())
            midiKeyboardDock.focusKeyboard();
    };

    waveEditorToggleButton.setClickingTogglesState (true);
    waveEditorToggleButton.setToggleState (false, juce::dontSendNotification);
    waveEditorToggleButton.onClick = [this]
    {
        const bool on = waveEditorToggleButton.getToggleState();

        waveformEditorComponent.setVisible (on);
        pianoRoll.setVisible (! on);

        if (on && edit != nullptr)
            waveformEditorComponent.setTarget (edit.get(), arrangementView.getSelectedClipID());

        resized();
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
    };

    addAndMakeVisible (voBoothToggleButton);
    for (auto* tab : { &studioWorkspaceButton, &rackWorkspaceButton, &voWorkspaceButton })
    {
        tab->setClickingTogglesState (true);
        addAndMakeVisible (tab);
    }
    gameForgePlaceholder.setClickingTogglesState (true);
    gameForgePlaceholder.setToggleState (false, juce::dontSendNotification);
    gameForgePlaceholder.onClick = [this]
    {
        gameForgeComponent.setVisible (gameForgePlaceholder.getToggleState());
        resized();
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
    rpgBoardPlaceholder.setClickingTogglesState (true);
    rpgBoardPlaceholder.setToggleState (false, juce::dontSendNotification);
    rpgBoardPlaceholder.onClick = [this]
    {
        rpgSoundboardComponent.setVisible (rpgBoardPlaceholder.getToggleState());
        rpgSoundboardComponent.setEdit (edit.get());
        ghostTutorComponent.setEdit (edit.get());
        resized();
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
    addAndMakeVisible (gameForgePlaceholder);
    addAndMakeVisible (rpgBoardPlaceholder);

    ghostToggleButton.setClickingTogglesState (true);
    ghostToggleButton.setToggleState (false, juce::dontSendNotification);
    ghostToggleButton.onClick = [this]
    {
        const bool open = ghostToggleButton.getToggleState();
        ghostTutorComponent.setVisible (open);
        ghostTutorComponent.setEdit (edit.get());
        if (edit != nullptr)
            edit->state.getOrCreateChildWithName ("GHOST_TUTOR", nullptr)
                .setProperty ("panel_open", open, nullptr);
        resized();
    };

    mixCdToggleButton.setClickingTogglesState (true);
    mixCdToggleButton.setToggleState (false, juce::dontSendNotification);
    mixCdToggleButton.onClick = [this]
    {
        mixCdBlenderComponent.setVisible (mixCdToggleButton.getToggleState());
        resized();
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

    stepsToggleButton.setClickingTogglesState (true);
    stepsToggleButton.onClick = [this]
    {
        stepSequencerComponent.setVisible (stepsToggleButton.getToggleState());
        stepSequencerComponent.setEdit (edit.get());
        resized();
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

    audioSettingsButton.onClick = [this]
    {
        auto selector = std::make_unique<juce::AudioDeviceSelectorComponent> (
            engine.getDeviceManager().deviceManager,
            0, 2, 0, 2, true, false, true, false);
        selector->setSize (520, 420);

        juce::DialogWindow::LaunchOptions opts;
        opts.content.setOwned (selector.release());
        opts.dialogTitle = "Audio & MIDI Device Settings";
        opts.dialogBackgroundColour = juce::Colour (0xff1e2128);
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar = true;
        opts.resizable = true;
        opts.launchAsync();
    };

    bpmSlider.onValueChange = [this]
    {
        if (edit != nullptr)
            edit->tempoSequence.getTempo (0)->setBpm (bpmSlider.getValue());
    };

    loadWorkspaceMode();
    setSize (1280, 840);
    startTimerHz (30);
    updateWindowTitle();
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
    mixerComponent.setVisible (studio);
    rackToggleButton.setToggleState (! vo, juce::dontSendNotification);
    modularRackComponent.setVisible (! vo);
    voBoothToggleButton.setToggleState (vo, juce::dontSendNotification);
    scriptPrompter.setVisible (vo);

    if (vo && edit != nullptr)
    {
        scriptPrompter.setEdit (edit.get());
        rpgSoundboardComponent.setEdit (edit.get());
        ghostTutorComponent.setEdit (edit.get());
    }

    saveWorkspaceMode();
    resized();
}

void MainComponent::loadWorkspaceMode()
{
    const juce::File file = getStudioRootDir().getChildFile ("workspace_mode.xml");
    if (! file.existsAsFile())
        return;

    if (auto xml = juce::XmlDocument::parse (file))
    {
        const int stored = xml->getIntAttribute ("mode", 0);
        workspaceMode = stored == 1 ? WorkspaceMode::modularRack
                      : stored == 2 ? WorkspaceMode::voBooth
                                    : WorkspaceMode::studio;
    }
}

void MainComponent::saveWorkspaceMode() const
{
    juce::XmlElement xml ("WORKSPACE");
    const int stored = workspaceMode == WorkspaceMode::modularRack ? 1
                     : workspaceMode == WorkspaceMode::voBooth ? 2 : 0;
    xml.setAttribute ("mode", stored);
    const juce::File file = getStudioRootDir().getChildFile ("workspace_mode.xml");
    file.getParentDirectory().createDirectory();
    xml.writeTo (file);
}

MainComponent::~MainComponent()
{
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

void MainComponent::loadCachedPlugins()
{
    const auto cacheFile = getPluginCacheFile();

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

    scanThread = std::make_unique<Vst3ScanThread> (*this, generation);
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

    bool saved = false;
    if (auto xml = edit->state.createXml())
        saved = xml->writeTo (currentEditFile);

    suppressDirtyTracking = false;

    if (saved)
    {
        edit->resetChangedStatus();
        sessionDirty = false;
        snapshotSavedState();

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
            const bool ok = MixdownExporter::exportEditToFile (*safeThis->edit, target, range, format);

            safeThis->statusLabel.setText (
                ok ? ("Exported: " + target.getFileName())
                   : ("Export failed: " + target.getFileName()),
                juce::dontSendNotification);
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
        statusLabel.setText (
            (recordingManager.isRecording() ? "Recording: " : "Playing: ") + juce::String (posSec, 2) + "s",
            juce::dontSendNotification);
        arrangementView.repaint();
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff12151c));
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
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

    if (key.getModifiers().isCommandDown())
    {
        const int code = juce::CharacterFunctions::toLowerCase (static_cast<juce::juce_wchar> (key.getKeyCode()));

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
    auto area = getLocalBounds().reduced (12);
    auto row1 = area.removeFromTop (30);
    area.removeFromTop (4);
    auto row2 = area.removeFromTop (30);
    area.removeFromTop (6);

    auto addRowItem = [] (juce::Rectangle<int>& row, juce::Component& comp, int width, int gap = 4)
    {
        comp.setBounds (row.removeFromLeft (width));
        row.removeFromLeft (gap);
    };

    // Row 1 Left: Session, Export, Scanner & Device Settings
    addRowItem (row1, newButton, 52);
    addRowItem (row1, openButton, 64);
    addRowItem (row1, saveButton, 54);
    addRowItem (row1, saveAsButton, 74);
    addRowItem (row1, exportWavButton, 84);
    row1.removeFromLeft (8);
    addRowItem (row1, scanPluginsButton, 84);
    addRowItem (row1, getMorePluginsButton, 118);
    addRowItem (row1, aiBrainButton, 70);
    addRowItem (row1, audioSettingsButton, 106);

    // Row 1 Right (left-to-right visual order: BGM Gen, Wave Edit, Keys, Rack, Mixer)
    mixerToggleButton.setBounds (row1.removeFromRight (56));
    row1.removeFromRight (4);
    rackToggleButton.setBounds (row1.removeFromRight (52));
    row1.removeFromRight (4);
    keysToggleButton.setBounds (row1.removeFromRight (52));
    row1.removeFromRight (4);
    waveEditorToggleButton.setBounds (row1.removeFromRight (78));
    row1.removeFromRight (4);
    bgmToggleButton.setBounds (row1.removeFromRight (74));
    row1.removeFromRight (4);
    voBoothToggleButton.setBounds (row1.removeFromRight (70));

    // WO-022B: workspace suite switcher bar directly beneath the transport header.
    auto workspaceRow = area.removeFromTop (28);
    area.removeFromTop (4);
    addRowItem (workspaceRow, studioWorkspaceButton, 70);
    addRowItem (workspaceRow, rackWorkspaceButton, 104);
    addRowItem (workspaceRow, voWorkspaceButton, 112);
    addRowItem (workspaceRow, gameForgePlaceholder, 118);
    addRowItem (workspaceRow, rpgBoardPlaceholder, 104);
    addRowItem (workspaceRow, ghostToggleButton, 52);
    addRowItem (workspaceRow, guitarTabToggleButton, 86);
    addRowItem (workspaceRow, mixCdToggleButton, 62);
    addRowItem (workspaceRow, stepsToggleButton, 58);

    // Row 2: Transport, Record, Loop/Click/Count-In, Edit actions, BPM, Bar:Beat & Status
    addRowItem (row2, rtzButton, 28);
    addRowItem (row2, playButton, 46);
    addRowItem (row2, stopButton, 46);
    addRowItem (row2, recordButton, 44);
    addRowItem (row2, loopToggleButton, 46);
    addRowItem (row2, clickToggleButton, 46);
    addRowItem (row2, countInButton, 64);
    addRowItem (row2, autoToggleButton, 44);
    addRowItem (row2, captureMidiButton, 64);
    row2.removeFromLeft (4);
    addRowItem (row2, addTrackButton, 58);
    addRowItem (row2, undoButton, 46);
    addRowItem (row2, redoButton, 46);
    row2.removeFromLeft (4);
    bpmSlider.setBounds (row2.removeFromLeft (120));
    row2.removeFromLeft (4);
    transportPosLabel.setBounds (row2.removeFromLeft (78));
    row2.removeFromLeft (6);
    statusLabel.setBounds (row2);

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

    const bool showMixer = mixerComponent.isVisible();
    const bool showRack   = modularRackComponent.isVisible();

    // Middle pane: the waveform editor replaces the piano roll while Wave Edit
    // is enabled.
    const bool showWaveEditor = waveEditorToggleButton.getToggleState();
    waveformEditorComponent.setVisible (showWaveEditor);
    pianoRoll.setVisible (! showWaveEditor);

    juce::Component* const middlePane = showWaveEditor
                                          ? static_cast<juce::Component*> (&waveformEditorComponent)
                                          : static_cast<juce::Component*> (&pianoRoll);

    if (showMixer || showRack)
    {
        const int available = area.getHeight();
        const int arrangementHeight = juce::roundToInt (available * 0.30f);
        const int pianoHeight       = juce::roundToInt (available * 0.32f);

        arrangementView.setBounds (area.removeFromTop (arrangementHeight));
        area.removeFromTop (4);
        middlePane->setBounds (area.removeFromTop (pianoHeight));
        area.removeFromTop (4);

        const int panelCount = (showMixer ? 1 : 0) + (showRack ? 1 : 0);
        const int gap = 4;
        const int panelHeight = juce::jmax (20, (area.getHeight() - gap * (panelCount - 1)) / panelCount);

        if (showMixer)
        {
            mixerComponent.setBounds (area.removeFromTop (panelHeight));
            if (showRack) area.removeFromTop (gap);
        }
        if (showRack)
            modularRackComponent.setBounds (area);
    }
    else
    {
        const int arrangementHeight = juce::roundToInt (area.getHeight() * 0.44f);
        arrangementView.setBounds (area.removeFromTop (arrangementHeight));
        area.removeFromTop (4);
        middlePane->setBounds (area);
    }
}
