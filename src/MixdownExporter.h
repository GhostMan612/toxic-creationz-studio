#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <tracktion_engine/tracktion_engine.h>

#include "LoudnessMeter.h"

#include <atomic>
#include <functional>

namespace te = tracktion::engine;

//==============================================================================
// Shared render-pool machinery (audit A-m3).
//
// Mixdown / stem / bounce renders used to run inline on the message thread
// (`while (task.runJob() == jobNeedsRunningAgain)`), freezing the whole UI
// for the render duration. Renders now run on a single shared
// `juce::ThreadPool` (one thread, so renders on the same Edit serialise)
// while the caller waits on the message thread with the message loop
// pumping (`runDispatchLoopUntil`), so repaints, timers and the progress
// window stay live. Bridges follow the handbook 3-thread map: progress and
// cancel cross the threads as atomics, UI updates go through the message
// thread only, and Tracktion `ValueTree` / `UndoManager` edits happen on the
// message thread after the pool job finishes.
//==============================================================================
class MixdownExporter
{
public:
    enum class ExportFormat
    {
        wav16,
        wav24,
        flac24,
        oggVorbis
    };

    /** Edit-generation epoch (A-02): a fingerprint of the Edit's undo state.
        Two readings are compared with movedSince(), not with ==: the
        comparison is DIRECTIONAL on purpose. JUCE's
        getNumActionsInCurrentTransaction() returns 0 while a new transaction
        is pending (pinned JUCE d60b7a7, juce_UndoManager.cpp:369-376 — the
        count is the current set's size only when !newTransaction), and
        Tracktion's Edit arms a 350 ms coalescing timer on every Edit change
        that calls a bare beginNewTransaction() with no following action
        (pinned Tracktion c629312, tracktion_Edit.cpp:40-60). A bare begin
        therefore flips the action count N -> 0 with the undo time unchanged
        — it is not an edit, and must not read as one.
        Round 5 (recon6, WO-008): a count that GREW by one with the undo
        time unchanged is not an edit either. The Windows run logged
        "undoTimeMs 1796583259542 -> 1796583259542, actions 23 -> 24" — and
        pinned JUCE perform() (juce_UndoManager.cpp:238-334) appends exactly
        one action to the OPEN set, time unchanged, when a deferred
        bookkeeping action lands during the pump; a bare begin would read
        as count 0, and a new transaction would move the time, so neither
        explains 23 -> 24. The +1 is Tracktion's own async bookkeeping
        (deferred status/proxy work armed by the clip insertion, delivered
        while the wait pumps) — not a user edit and not a change to the
        render's input. movedSince() is therefore UNDO-TIME-ONLY: a real
        discrete edit always creates a new transaction set (the 350 ms
        timer begins one after each gesture, so the next perform stamps a
        new time), and only that move counts. The action count is still
        captured and logged by the diagnostic line in waitForPoolJob — it
        is evidence, not a tripwire. The transaction name is deliberately
        NOT part of the epoch: with an empty undo history a bare begin also
        flips the name (JUCE returns the pending name when no set exists),
        so comparing it would re-introduce the same false positive.
        Residual hole (accepted, narrowed): an edit that appends to the
        ALREADY-OPEN transaction — a gesture continued from <350 ms before
        the render, with no timer fire in between — does not move the undo
        time and is missed. The bounce path closes this hole at commit time
        (WaveformEditorComponent::applyBounceToTakeDsp re-resolves the clip
        by ID and checks its source); the mixdown/stem paths carry it — a
        mid-render continuation would render the pre-edit snapshot, with
        no crash: the graph is built from the Edit and the output is
        written after the wait. Also accepted, as before: an edit that is
        undone again inside the same render restores the exact fingerprint
        — but it also restores the exact Edit state, so the render's input
        is unchanged in the end. */
    struct EditEpoch
    {
        juce::Time undoTime;
        int numActionsInCurrentTransaction = 0;

        /** True if an undoable Edit mutation landed between `earlier`
            (captured first) and this reading. Undo-time-only (round 5):
            a count that grew by one with the time unchanged is Tracktion's
            own async bookkeeping, not an edit (see the struct comment). */
        bool movedSince (const EditEpoch& earlier) const
        {
            return undoTime != earlier.undoTime;
        }
    };

    /** Captures the current EditEpoch for an Edit (undo time + open
        transaction action count). Cheap and message-thread-only. */
    static EditEpoch captureEditEpoch (te::Edit& edit);
    enum class RenderOutcome
    {
        succeeded,  ///< Job finished and the output is valid.
        failed,     ///< Job finished but the render itself failed.
        cancelled,  ///< Cancel was requested (progress callback or Cancel button).
        timedOut,   ///< The wait budget elapsed; the job was cancelled and awaited.
        busy,       ///< Another render or bounce is already running on this process.
        editedDuringRender ///< The Edit changed underneath the render (the epoch
                           ///< moved); the output was discarded, not trusted.
    };

    /** Options for a pooled render / bounce. All fields are optional. */
    struct RenderOptions
    {
        // NOTE: `timeoutMs` has NO default member initializer on purpose.
        // A default member initializer on a nested class cannot be used by
        // a default argument (`= {}`) of the enclosing class's member
        // functions — both GCC and Clang reject it ("default member
        // initializer ... required before the end of its enclosing class").
        // The explicit default constructor below carries the default
        // instead (0 = wait until the job finishes).
        RenderOptions() : timeoutMs (0) {}

        // Called on the message thread with render progress in [0, 1] while
        // the job runs. Return false to cancel the render. Called once with
        // 0.0 before the job has rendered a block, so a caller that cancels
        // immediately cancels deterministically.
        std::function<bool (float progress01)> onProgress;

        // Maximum time to wait for the job, in milliseconds; 0 waits until
        // it finishes. On timeout the job is cancelled and the wait continues
        // (still pumping) until the job actually stops, so the stack-owned
        // job object is never destroyed while the pool still runs it.
        int timeoutMs;

        // The currently-open project/edit file, when the caller knows it.
        // A render aimed at this file is refused outright (recon6 Q-02):
        // the file holds the session itself and must never be overwritten
        // with rendered audio. Empty means "no project context" (smoke
        // test, direct API use) and disables the check. DawIpcServer and
        // MainComponent both set this; see ExportPathGuard.h.
        juce::File protectedFile;

        // Optional edit-generation epoch source (A-02 guard, option (a)):
        // normally a lambda returning captureEditEpoch() for the Edit being
        // rendered. When set, waitForPoolJob() captures it before posting
        // the job and cancels / refuses the render if it moves while the
        // pool job runs. Option (a) was chosen over (b) a modal block — the
        // IPC render path has no window and a modal window cannot block
        // non-UI IPC edits anyway — and (c) refusing loads during a render,
        // which only covers loads, not edits landing mid-render. When unset,
        // no epoch check runs.
        std::function<EditEpoch()> getEditEpoch;

        // NOTE: no progress-window field lives here on purpose. This header
        // is compiled into tcs_core, which must stay GUI-free (audit D1
        // isolation test), so any progress UI is owned by the desktop
        // caller and driven through `onProgress` (see RenderProgressWindow).
    };

    // A `juce::ThreadPoolJob` that runs a lambda and reports completion via
    // an atomic flag. The flag is what lets a message-thread wait loop tell
    // "finished" apart from "not started yet" (`ThreadPoolJob::isRunning()`
    // can still read false in the window between `addJob()` and the pool
    // thread picking the job up).
    class LambdaJob : public juce::ThreadPoolJob
    {
    public:
        LambdaJob (const juce::String& name, std::function<JobStatus()> jobFn);
        JobStatus runJob() override;
        bool hasFinished() const noexcept { return finished.load (std::memory_order_acquire); }

    private:
        std::function<JobStatus()> fn;
        std::atomic<bool> finished { false };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LambdaJob)
    };

    // The single shared render pool (one thread). All renders and clip
    // bounces funnel through it, so work on one Edit never runs concurrently
    // with other render work.
    static juce::ThreadPool& getRenderThreadPool();

    // Spec 06 (b) — autosave gate only: true while a mixdown/stem render
    // is running (set on entry to renderEditToFile / renderTrackStem once
    // the busy guard is claimed, cleared on every exit path by RAII).
    // This is the autosave timer's "do not snapshot mid-render" signal,
    // NOT the spec-08 handover guard: no RenderQueue, RenderTailRule,
    // RenderHandoverGuard or LufsNormalizeStep lives here.
    static bool isRenderInProgress() noexcept;

    // Posts `job` to the shared pool and waits for it on the message thread
    // while pumping the message loop. `progress` is polled on the message
    // thread for the `onProgress` callback; `cancelRequested` is the shared
    // cancel flag (set by the progress callback returning false, or a
    // timeout) and is also what the job itself must poll. The job must stay
    // alive until this returns. Must be called on the message thread.
    static RenderOutcome waitForPoolJob (LambdaJob& job,
                                         const RenderOptions& options,
                                         const std::atomic<float>& progress,
                                         std::atomic<bool>& cancelRequested);

    static tracktion::TimeRange getDefaultExportRange (te::Edit& edit);

    static bool exportEditToFile (te::Edit& edit,
                                  const juce::File& outputFile,
                                  tracktion::TimeRange range,
                                  ExportFormat format = ExportFormat::wav16,
                                  double sampleRate = 44100.0,
                                  const RenderOptions& options = {});

    static RenderOutcome renderEditToFile (te::Edit& edit,
                                           const juce::File& outputFile,
                                           tracktion::TimeRange range,
                                           ExportFormat format,
                                           double sampleRate,
                                           const RenderOptions& options);

    static bool exportEditToWav (te::Edit& edit,
                                 const juce::File& outputWavFile,
                                 tracktion::TimeRange range,
                                 double sampleRate = 44100.0,
                                 int bitDepth = 16,
                                 const RenderOptions& options = {});

    static bool bounceTrackToStem (te::Edit& edit,
                                   int trackIndex,
                                   const juce::File& outputWavFile,
                                   bool importOntoNewTrack = true,
                                   const RenderOptions& options = {});

    static RenderOutcome renderTrackStem (te::Edit& edit,
                                          int trackIndex,
                                          const juce::File& outputWavFile,
                                          bool importOntoNewTrack,
                                          const RenderOptions& options);

    /** Render a beat range with an overhang tail folded back for a click-free loop.
        `sampleRate` <= 0 renders at the session (device) rate; `format`
        "opus" writes `.opus` (lossy, opt-in — the caller supplies the
        extension), anything else writes WAV. When `outApply` is non-null
        it receives the loudness-apply record for this render: `limited`
        is true only when the sample-peak ceiling bound and reduced the
        gain, with `achievedLufs` the LUFS actually reached vs the
        target (spec 02, rule 4). The bool return is unchanged — true
        means the file was written, limited or not. */
    static bool exportSeamlessLoopWav (te::Edit& edit, double startBeat, double endBeat,
                                       const juce::File& outputWavFile,
                                       double targetLufs = -14.0,
                                       double tailSeconds = 2.0,
                                       const RenderOptions& options = {},
                                       double sampleRate = 0.0,
                                       const juce::String& format = "wav",
                                       tcs::loudness::LoudnessApplyResult* outApply = nullptr);
};
