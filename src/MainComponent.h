#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <tracktion_engine/tracktion_engine.h>

#include "ArrangementView.h"
#include "PianoRollComponent.h"
#include "MixerComponent.h"
#include "ModularRackComponent.h"
#include "BgmGeneratorComponent.h"
#include "DawIpcServer.h"
#include "WaveformEditorComponent.h"
#include "FxFingerprintAnalyzer.h"
#include "MixCdBlenderComponent.h"
#include "MixdownExporter.h"
#include "MidiKeyboardDock.h"
#include "RecordingManager.h"
#include "GameForgeComponent.h"
#include "RpgSoundboardComponent.h"
#include "GhostTutorComponent.h"
#include "UiSoundService.h"
#include "PluginLinksComponent.h"
#include "AiBrainSettingsComponent.h"
#include "GuitarPedalPlugins.h"
#include "GuitarTabRollComponent.h"
#include "StepSequencerComponent.h"
#include "ScriptPrompterComponent.h"
#include "AdrCueGenerator.h"
#include "StudioLookAndFeel.h"
#include "StudioPluginWindow.h"
#include "CommandRegistry.h"
#include "StudioEngineBehaviour.h"
#include "LayoutState.h"
#include "DetachablePanelWindow.h"
#include "LayoutController.h"

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

namespace te = tracktion::engine;

class LanCompanionController;
class CommandPaletteComponent;
class StudioMonitorService;
class PluginScanController;
class SessionController;

class MainComponent : public juce::Component,
                      private juce::Timer
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

    bool hasUnsavedChanges() const noexcept;
    bool isVst3ScanRunning() const;
    bool isScanAbortRequested() const noexcept;

    // Smoke-test seams (A-07): the scan button's enabled state and the
    // current scan generation. The button is the user-visible half of the
    // scan lifecycle (it must re-enable when no scan is running); the
    // generation proves a superseding start actually bumped the guard.
    bool isScanButtonEnabled() const { return scanPluginsButton.isEnabled(); }
    int getScanGeneration() const noexcept;

    // Headless regression harness, invoked by AI DAW.exe --smoke-test.
    static int runHeadlessSmokeTest();

    void guardUnsavedChanges (std::function<void (bool)> onProceed);

    // WO-022B workspace suite switcher.
    enum class WorkspaceMode { studio, modularRack, voBooth };
    void setWorkspaceMode (WorkspaceMode mode);
    WorkspaceMode getWorkspaceMode() const noexcept { return workspaceMode; }

    // Window-level layout host (MainWindow) needs the layout API without
    // becoming a friend of every controller detail.
    LayoutController& getLayoutController() noexcept { return *layoutController; }

    // WO-039: FL-Studio-style interface (fullscreen, layout persistence, splitters,
    // detachable panels, UI scaling, touch targets, workspace swipe).
    // Owned by LayoutController; the alias keeps MainComponent::DetachablePanel
    // valid at every existing call site.
    using DetachablePanel = LayoutController::DetachablePanel;

    // WO-039 layout API (fullscreen, layout.xml, splitters, detach, scale,
    // touch) is exposed by LayoutController: see src/LayoutController.h.
    void cycleWorkspaceMode (int delta);
    void handleWorkspaceBarSwipe (int deltaX);

private:
    friend class PluginScanController;
    friend class SessionController;
    friend class LayoutController;

    class WorkspaceSwipeListener;

    // WP-01: command palette + reduced information architecture.
    void openCommandPalette();
    void registerCommands();
    void importLatestGeneratedToArrangement();
    void showFileMenu();
    void showWorkspaceMenu();

    tcs::ui::CommandRegistry commandRegistry;
    std::unique_ptr<CommandPaletteComponent> commandPalette;

    void timerCallback() override;
    void loadWorkspaceMode();
    void saveWorkspaceMode() const;

    juce::File getStudioRootDir() const;
    juce::File getProjectsDir() const;
    juce::File getDefaultProjectFile() const;
    juce::File getPluginCacheFile() const;

    // B-M1 scan lifecycle (pedal file, cache, start/stop/reap) is owned by
    // PluginScanController; see src/PluginScanController.h.

    void installEditFilePathResolver (te::Edit& targetEdit);
    void attachEdit (te::Edit& editToAttach);
    void syncTransportControlsFromEdit();
    void updateTransportPositionReadout();

    void createNewSession (const juce::File& targetFile, bool seedDefaultContent, bool untitled);
    bool loadSessionFromFileSafely (const juce::File& fileToLoad, juce::String* errorOut = nullptr);
    void openSessionDialog();
    void saveSession (std::function<void (bool)> completion = nullptr);
    void saveSessionAsDialog (std::function<void (bool)> completion = nullptr);
    void exportMixdownDialog();
    void updateWindowTitle();

    // T-02 autosave/recovery lives in SessionController (see SessionController.h).

    StudioLookAndFeel studioLookAndFeel;
    // B-M1: the EngineBehaviour override (canScanPluginsOutOfProcess ->
    // true) is what unblocks Tracktion's out-of-process VST3 scan; the
    // third argument was nullptr (default behaviour = in-process scan).
    te::Engine engine { "AI DAW", std::make_unique<StudioUIBehaviour>(), std::make_unique<StudioEngineBehaviour>() };
    std::unique_ptr<te::Edit> edit;
    RecordingManager recordingManager { engine };
    MixerComponent mixerComponent { engine };
    ModularRackComponent modularRackComponent { engine };
    RiffLibrary riffLibrary;
    BgmGeneratorComponent bgmGeneratorComponent { riffLibrary };
    DawIpcServer ipcServer { riffLibrary, recordingManager };

    WaveformEditorComponent waveformEditorComponent;
    MidiKeyboardDock midiKeyboardDock;
    ScriptPrompterComponent scriptPrompter;
    tcs::game::GameForgeComponent gameForgeComponent;
    RpgSoundboardComponent rpgSoundboardComponent;
    GhostTutorComponent ghostTutorComponent;
    GuitarTabRollComponent guitarTabRoll;
    MixCdBlenderComponent mixCdBlenderComponent;
    StepSequencerComponent stepSequencerComponent;
    tcs::ui::UiSoundService uiSoundService;

    // WP-02: the monitor callback lives in its own service.
    std::unique_ptr<StudioMonitorService> monitorService;

    // P-07: edge latch for the >50% CPU log line in timerCallback — the
    // line fires once per crossing, not every 30 Hz tick.
    bool cpuOver50Logged = false;

    std::unique_ptr<PluginScanController> scanController;
    std::unique_ptr<SessionController> session;
    std::unique_ptr<juce::FileChooser> activeFileChooser;
    juce::ScopedMessageBox alertBox;

    ArrangementView arrangementView;
    PianoRollComponent pianoRoll;

    juce::TextButton newButton         { "New" };
    juce::TextButton openButton        { "Open..." };
    juce::TextButton saveButton        { "Save" };
    juce::TextButton saveAsButton      { "Save As..." };
    juce::TextButton exportWavButton   { "Export WAV" };
    juce::TextButton addTrackButton    { "+ Track" };
    juce::TextButton undoButton        { "Undo" };
    juce::TextButton redoButton        { "Redo" };
    juce::TextButton playButton        { "Play" };
    juce::TextButton rtzButton         { "|<" };
    juce::TextButton stopButton        { "Stop" };
    juce::TextButton recordButton      { "Rec" };
    juce::TextButton loopToggleButton  { "Loop" };
    juce::TextButton clickToggleButton { "Click" };
    juce::TextButton countInButton     { "Count-In" };
    juce::TextButton autoToggleButton  { "Auto" };
    juce::TextButton scanPluginsButton { "Scan VST3" };
    juce::TextButton getMorePluginsButton { "Get More Plugins" };
    juce::TextButton aiBrainButton { "AI Brain" };
    juce::TextButton guitarTabToggleButton { "Guitar Tab" };
    juce::TextButton mixerToggleButton   { "Mixer" };
    juce::TextButton rackToggleButton     { "Rack" };
    juce::TextButton keysToggleButton     { "Keys" };
    juce::TextButton bgmToggleButton       { "BGM Gen" };
    juce::TextButton waveEditorToggleButton { "Wave Edit" };
    juce::TextButton voBoothToggleButton   { "VO Booth" };
    juce::TextButton studioWorkspaceButton { "Studio" };
    juce::TextButton rackWorkspaceButton   { "Modular Rack" };
    juce::TextButton voWorkspaceButton     { "VO Booth Suite" };
    juce::TextButton gameForgeToggleButton  { "Game Forge" };
    juce::TextButton rpgBoardToggleButton   { "RPG Board" };
    juce::TextButton ghostToggleButton     { "GHOST" };
    juce::TextButton mixCdToggleButton     { "MixCD" };
    juce::TextButton stepsToggleButton     { "Steps" };
    juce::TextButton lanCompanionButton     { "LAN Companion" };
    juce::TextButton resetLayoutButton      { "Reset Layout" };
    juce::TextButton fileButton             { "File" };
    juce::TextButton commandButton          { "Command" };
    juce::TextButton workspaceMenuButton    { "Workspace" };
    juce::TextButton captureMidiButton     { "Cap MIDI" };
    WorkspaceMode workspaceMode = WorkspaceMode::studio;
    juce::TextButton audioSettingsButton { "Audio Settings" };
    juce::TextButton fullscreenButton    { "Fullscreen" };
    juce::Slider bpmSlider;
    juce::Label transportPosLabel      { {}, "Bar 1.1" };
    juce::Label statusLabel            { {}, "Ready" };

    // WO-039 layout & gesture state (strictly outside te::Edit / UndoManager).
    const bool headlessSmokeTest;
    std::unique_ptr<LayoutController> layoutController;

    // Keep the pane minima and fixed dock heights even on small/scaled displays.
    // Overflow scrolls here instead of shrinking panes to unusable/zero heights.
    juce::Viewport workspaceViewport;
    juce::Component dockedPanelContainer;

    struct WorkspaceSwipeBar : public juce::Component, public juce::SettableTooltipClient {};
    WorkspaceSwipeBar workspaceSwipeBar;
    std::unique_ptr<WorkspaceSwipeListener> workspaceSwipeListener;

    // WO-041: opt-in Python LAN companion (desktop-only; never in tcs_core).
    std::unique_ptr<LanCompanionController> lanCompanion;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
