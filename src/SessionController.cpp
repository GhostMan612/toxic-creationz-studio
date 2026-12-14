#include "SessionController.h"

#include "MainComponent.h"

#include <algorithm>

//==============================================================================
SessionController::SessionController (MainComponent& ownerComponent)
    : owner (ownerComponent)
{
    // The autosave clock starts now, not at the epoch (an epoch clock would
    // fire an autosave on the first timer tick of a dirty session).
    lastAutosaveAt = juce::Time::getCurrentTime();
}

SessionController::~SessionController()
{
    removeListener();
}

void SessionController::attachToEdit (te::Edit& editToWatch)
{
    removeListener();
    listenedState = editToWatch.state;

    if (listenedState.isValid())
        listenedState.addListener (this);
}

void SessionController::detachFromEdit (te::Edit&)
{
    removeListener();
}

void SessionController::removeListener()
{
    if (listenedState.isValid())
        listenedState.removeListener (this);

    listenedState = {};
}

//==============================================================================
// Dirty tracking
//==============================================================================
bool SessionController::isTransientEditSubtree (juce::ValueTree tree)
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

void SessionController::valueTreePropertyChanged (juce::ValueTree& treeWhosePropertyHasChanged,
                                                 const juce::Identifier&)
{
    // Transport/view-state churn (playhead, zoom, selection) is not a content edit.
    if (! suppressDirtyTracking && ! isTransientEditSubtree (treeWhosePropertyHasChanged))
        markDirty();
}

void SessionController::valueTreeChildAdded (juce::ValueTree& parentTree, juce::ValueTree&)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (parentTree))
        markDirty();
}

void SessionController::valueTreeChildRemoved (juce::ValueTree& parentTree, juce::ValueTree&, int)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (parentTree))
        markDirty();
}

void SessionController::valueTreeChildOrderChanged (juce::ValueTree& parentTree, int, int)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (parentTree))
        markDirty();
}

void SessionController::valueTreeParentChanged (juce::ValueTree& treeWhoseParentHasChanged)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (treeWhoseParentHasChanged))
        markDirty();
}

void SessionController::valueTreeRedirected (juce::ValueTree& treeWhichHasBeenChanged)
{
    if (! suppressDirtyTracking && ! isTransientEditSubtree (treeWhichHasBeenChanged))
        markDirty();
}

void SessionController::markDirty()
{
    if (suppressDirtyTracking || sessionDirty)
        return;

    sessionDirty = true;
    owner.updateWindowTitle();
}

void SessionController::snapshotSavedState()
{
    savedEditState = (owner.edit != nullptr) ? getContentState (owner.edit->state) : juce::ValueTree();
}

void SessionController::refreshDirtyFromSavedState()
{
    if (suppressDirtyTracking || owner.edit == nullptr)
        return;

    // Undo/redo can return the Edit to exactly its saved content; compare
    // against the snapshot instead of unconditionally flagging dirty.
    const bool clean = savedEditState.isValid()
                       && getContentState (owner.edit->state).isEquivalentTo (savedEditState);

    if (sessionDirty == ! clean)
        return;

    sessionDirty = ! clean;
    owner.updateWindowTitle();
}

// The saved-state comparison covers content only: TRANSPORT (playhead) and
// VIEWSTATE (selection/zoom) churn constantly at runtime and must never make
// an otherwise-untouched session look dirty.
juce::ValueTree SessionController::getContentState (const juce::ValueTree& state)
{
    auto copy = state.createCopy();

    for (auto type : { juce::Identifier ("TRANSPORT"), juce::Identifier ("VIEWSTATE") })
        if (auto child = copy.getChildWithName (type); child.isValid())
            copy.removeChild (child, nullptr);

    return copy;
}

void SessionController::setCurrentFile (const juce::File& file, bool untitled)
{
    currentEditFile = file;
    sessionUntitled = untitled;
}

void SessionController::resetForNewEdit()
{
    sessionDirty = false;
    hasAutosaveEpoch = false; // spec 06 (c): the epoch belongs to one Edit
}

void SessionController::invalidateSavedStateAndMarkDirty()
{
    savedEditState = juce::ValueTree();
    sessionDirty = true;
    owner.updateWindowTitle();
}

//==============================================================================
// T-02: periodic autosave + crash recovery
//==============================================================================
juce::File SessionController::getAutosaveFileFor (const juce::File& sessionFile) const
{
    // The parent-path hash keeps two same-named sessions in different
    // folders from sharing (and silently overwriting) one recovery file.
    const auto tag = sessionFile.getFileNameWithoutExtension() + "_"
                     + juce::String::toHexString (sessionFile.getParentDirectory().getFullPathName().hashCode());
    return owner.getProjectsDir().getChildFile (".autosave")
        .getChildFile (tag + ".recovery.tracktionedit");
}

juce::File SessionController::getAutosaveSidecarFor (const juce::File& sessionFile) const
{
    const auto tag = sessionFile.getFileNameWithoutExtension() + "_"
                     + juce::String::toHexString (sessionFile.getParentDirectory().getFullPathName().hashCode());
    return owner.getProjectsDir().getChildFile (".autosave")
        .getChildFile (tag + ".recovery.txt");
}

bool SessionController::shouldAutosaveNow (bool isRecording, bool isRenderInProgress) const
{
    if (owner.headlessSmokeTest || owner.edit == nullptr || ! sessionDirty || isRecording)
        return false;

    if (juce::Time::getCurrentTime() <= lastAutosaveAt + juce::RelativeTime::seconds (autosaveIntervalSeconds))
        return false;

    if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0)
        return false;

    if (isRenderInProgress)
        return false;

    if (hasAutosaveEpoch && ! MixdownExporter::captureEditEpoch (*owner.edit).movedSince (lastAutosaveEpoch))
        return false;

    return true;
}

void SessionController::noteAutosaveAttempt()
{
    lastAutosaveAt = juce::Time::getCurrentTime();
}

void SessionController::writeAutosave()
{
    if (owner.edit == nullptr || currentEditFile == juce::File())
        return;

    const auto recoveryFile = getAutosaveFileFor (currentEditFile);
    recoveryFile.getParentDirectory().createDirectory();

    // Same snapshot as saveSession (flushState stamps version metadata), but a
    // recovery copy only: dirty state, the saved snapshot and the status line
    // are untouched, and a failed write is silent. The write is atomic: the
    // XML goes to a `.tmp` sibling and is renamed into place, so a crash
    // mid-write leaves either the old recovery or the new one.
    suppressDirtyTracking = true;
    owner.edit->flushState();

    bool written = false;
    const auto tmpFile = tcs::tempSiblingFor (recoveryFile);
    tmpFile.deleteFile(); // stale .tmp from a crashed write is ours to remove

    if (auto xml = owner.edit->state.createXml())
        written = xml->writeTo (tmpFile);

    suppressDirtyTracking = false;

    if (written && tcs::atomicReplaceFile (tmpFile, recoveryFile))
    {
        // One-line sidecar: the session file this recovery was taken from.
        getAutosaveSidecarFor (currentEditFile).replaceWithText (currentEditFile.getFullPathName());
        // Spec 06 (c): remember the edit epoch at this write, so the timer can
        // skip the next interval when nothing changed since.
        lastAutosaveEpoch = MixdownExporter::captureEditEpoch (*owner.edit);
        hasAutosaveEpoch = true;
    }
    else
    {
        tmpFile.deleteFile();
    }
}

void SessionController::deleteAutosaveFor (const juce::File& sessionFile)
{
    if (sessionFile == juce::File())
        return;

    getAutosaveFileFor (sessionFile).deleteFile();
    getAutosaveSidecarFor (sessionFile).deleteFile();
}

void SessionController::maybeOfferAutosaveRecovery()
{
    if (owner.headlessSmokeTest)
        return;

    const auto recoveryDir = owner.getProjectsDir().getChildFile (".autosave");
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

    // The sidecar names the session this recovery was taken from. A recovery
    // without one is unattributable, so it is skipped rather than risk
    // restoring the wrong project.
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
    // saved after the autosave was taken.
    if (sessionFile.existsAsFile() && sessionFile.getLastModificationTime() >= newestTime)
    {
        newestRecovery.deleteFile();
        sidecar.deleteFile();
        return;
    }

    juce::Component::SafePointer<MainComponent> safeThis (&owner);

    auto options = juce::MessageBoxOptions()
                       .withIconType (juce::MessageBoxIconType::QuestionIcon)
                       .withTitle ("Recover Autosave?")
                       .withMessage ("An autosave of \"" + sessionFile.getFileName()
                                     + "\" from " + newestTime.toString (true, true)
                                     + " is newer than the last save. Restore it?")
                       .withButton (juce::MessageBoxButtonOptions ("Restore", 1).withPreferredAction())
                       .withButton (juce::MessageBoxButtonOptions ("Discard", 2)
                                        .withRole (juce::MessageBoxButtonRole::destroy))
                       .withAssociatedComponent (&owner);

    owner.alertBox = juce::AlertWindow::showScopedAsync (options,
        [safeThis, newestRecovery, sessionFile] (int result)
        {
            if (safeThis == nullptr)
                return;

            if (result == 2)  // Discard
            {
                newestRecovery.deleteFile();
                safeThis->session->deleteAutosaveFor (sessionFile);
                return;
            }

            if (result != 1)  // dismissed: keep the recovery for next launch
                return;

            // The startup session is freshly loaded and clean, but the user
            // may have started editing before answering: route through the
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
                // invalidated so undo/redo can never mistake restored content
                // for saved content.
                safeThis->session->setCurrentFile (sessionFile, false);
                safeThis->installEditFilePathResolver (*safeThis->edit);
                safeThis->session->invalidateSavedStateAndMarkDirty();
                safeThis->statusLabel.setText ("Recovered autosave: " + sessionFile.getFileName(),
                                              juce::dontSendNotification);
            });
        });
}
