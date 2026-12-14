#pragma once

// WP-02: owns session identity, dirty tracking (the Edit ValueTree listener),
// the saved-state snapshot and the periodic autosave. The file lifecycle
// (new/open/save dialogs) stays in MainComponent and talks to this controller.

#include <tracktion_engine/tracktion_engine.h>

#include <juce_core/juce_core.h>

#include "MixdownExporter.h"

class MainComponent;

class SessionController : private juce::ValueTree::Listener
{
public:
    explicit SessionController (MainComponent& ownerComponent);
    ~SessionController() override;

    void attachToEdit (te::Edit& editToWatch);
    void detachFromEdit (te::Edit& editToUnwatch);

    // Dirty tracking
    void markDirty();
    void snapshotSavedState();
    void refreshDirtyFromSavedState();
    bool hasUnsavedChanges() const noexcept { return sessionDirty; }
    void clearDirty() noexcept { sessionDirty = false; }
    void setSuppressDirtyTracking (bool shouldSuppress) noexcept { suppressDirtyTracking = shouldSuppress; }
    bool isSuppressingDirtyTracking() const noexcept { return suppressDirtyTracking; }

    static juce::ValueTree getContentState (const juce::ValueTree& state);
    static bool isTransientEditSubtree (juce::ValueTree tree);

    // Session file identity
    void setCurrentFile (const juce::File& file, bool untitled);
    const juce::File& getCurrentFile() const noexcept { return currentEditFile; }
    bool isUntitled() const noexcept { return sessionUntitled; }
    void setUntitled (bool untitled) noexcept { sessionUntitled = untitled; }
    void resetForNewEdit();
    void invalidateSavedStateAndMarkDirty();

    // Autosave / crash recovery
    static constexpr int autosaveIntervalSeconds = 60;
    juce::File getAutosaveFileFor (const juce::File& sessionFile) const;
    juce::File getAutosaveSidecarFor (const juce::File& sessionFile) const;
    void writeAutosave();
    void deleteAutosaveFor (const juce::File& sessionFile);
    void maybeOfferAutosaveRecovery();

    /** True when the autosave gates allow a recovery write on this timer tick. */
    bool shouldAutosaveNow (bool isRecording, bool isRenderInProgress) const;
    void noteAutosaveAttempt();

private:
    void removeListener();

    void valueTreePropertyChanged (juce::ValueTree& treeWhosePropertyHasChanged,
                                   const juce::Identifier& property) override;
    void valueTreeChildAdded (juce::ValueTree& parentTree,
                              juce::ValueTree& childWhichHasBeenAdded) override;
    void valueTreeChildRemoved (juce::ValueTree& parentTree,
                                juce::ValueTree& childWhichHasBeenRemoved,
                                int indexFromWhichChildWasRemoved) override;
    void valueTreeChildOrderChanged (juce::ValueTree& parentTreeWhoseChildrenHaveMoved,
                                     int oldIndex, int newIndex) override;
    void valueTreeParentChanged (juce::ValueTree& treeWhoseParentHasChanged) override;
    void valueTreeRedirected (juce::ValueTree& treeWhichHasBeenChanged) override;

    MainComponent& owner;
    juce::ValueTree listenedState;
    juce::File currentEditFile;
    bool sessionUntitled = false;
    bool sessionDirty = false;
    bool suppressDirtyTracking = false;
    juce::ValueTree savedEditState;
    juce::Time lastAutosaveAt;
    MixdownExporter::EditEpoch lastAutosaveEpoch;
    bool hasAutosaveEpoch = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SessionController)
};
