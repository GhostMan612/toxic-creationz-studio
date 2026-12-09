#include "MixdownExporter.h"

#include "ExportPathGuard.h"
#include "LoudnessMeter.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <memory>

//==============================================================================
// Render-pool machinery (audit A-m3).
//
// The old code drove `te::Renderer::RenderTask` inline on the message thread
// (`while (task.runJob() == jobNeedsRunningAgain)`), freezing the UI for the
// whole render. Renders now run on one shared single-thread `juce::ThreadPool`
// while the message thread waits with the message loop pumping, so repaints
// and timers stay live and the render can report progress and be cancelled.
//
// Cancel semantics, verified against pinned Tracktion `c629312`
// (`tracktion_NodeRenderContext.cpp`): `renderNextBlock()` polls
// `RenderTask::shouldCancel()` once per block; on cancel it closes the
// writer, DELETES the destination file itself, sets
// `errorMessage = "Render cancelled"` and reports the job finished. So a
// cancelled render can never leave a partial file behind, and the
// `UndoManager` import step (which only runs after a successful wait) never
// runs for it.
//
// Atomic exports (recon6 Q-02/F-02): the RenderTask destination is now a
// `.tmp` sibling of the real output, so the delete above removes the `.tmp`,
// never the previous good file — and this file's own defensive deletes on
// any non-success outcome delete the `.tmp` only, for the case where cancel
// lands before the writer was even created. The finished `.tmp` is renamed
// into place (see ExportPathGuard.h) only after a successful wait.
//
// This file is compiled into tcs_core, which must stay GUI-free (audit D1
// isolation test), so there is no progress window here: desktop callers own
// the window (`RenderProgressWindow`) and drive it through
// `RenderOptions::onProgress`.
//==============================================================================
namespace
{
// One render or bounce at a time per process. The pool already serialises
// job execution, but a `RenderTask` graph is built on the message thread
// BEFORE the job is posted, so two overlapping renders could build graphs
// from the same Edit concurrently. The guard makes the second caller fail
// fast with `RenderOutcome::busy` instead.
std::atomic<bool> renderBusy { false };

struct RenderBusyGuard
{
    RenderBusyGuard() : claimed (! renderBusy.exchange (true, std::memory_order_acq_rel)) {}
    ~RenderBusyGuard() { if (claimed) renderBusy.store (false, std::memory_order_release); }
    bool claimed = false;
};

// Spec 06 (b): set while a render is actually running, so the autosave
// timer can skip snapshotting mid-render. Same RAII shape as
// RenderBusyGuard — constructed only after the busy guard is claimed, so
// validation failures that return before any render starts never set it,
// and every exit path after that point clears it via the destructor.
// exportSeamlessLoopWav delegates to renderEditToFile, so its render leg
// is covered; its post-render loop-folding does not touch the Edit, so
// the flag clearing on render return is correct there.
std::atomic<bool> renderInProgress { false };

struct RenderInProgressGuard
{
    RenderInProgressGuard() { renderInProgress.store (true, std::memory_order_release); }
    ~RenderInProgressGuard() { renderInProgress.store (false, std::memory_order_release); }
};

// F-06: the session rate is the device rate (which falls back to 44100
// when no device is open — Tracktion pin c629312,
// tracktion_DeviceManager.cpp:980-986). Export paths must render at the
// session rate, never a hardcoded 44100, or a 48 kHz device session gets
// a 44.1 kHz stem that drifts against the edit.
double sessionSampleRate (te::Edit& edit) noexcept
{
    return std::max (8000.0, edit.engine.getDeviceManager().getSampleRate());
}
} // namespace

//==============================================================================
MixdownExporter::LambdaJob::LambdaJob (const juce::String& name, std::function<JobStatus()> jobFn)
    : ThreadPoolJob (name), fn (std::move (jobFn))
{
}

juce::ThreadPoolJob::JobStatus MixdownExporter::LambdaJob::runJob()
{
    // The pool drops a job whose runJob() throws (and asserts), which would
    // leave `finished` unset and the message-thread wait spinning forever,
    // so every exit path here sets it.
    JobStatus status = jobHasFinished;

    try
    {
        status = fn != nullptr ? fn() : jobHasFinished;
    }
    catch (...)
    {
        status = jobHasFinished;
    }

    if (status == jobHasFinished)
        finished.store (true, std::memory_order_release);

    return status;
}

juce::ThreadPool& MixdownExporter::getRenderThreadPool()
{
    static juce::ThreadPool pool (1);
    return pool;
}

bool MixdownExporter::isRenderInProgress() noexcept
{
    return renderInProgress.load (std::memory_order_acquire);
}

MixdownExporter::EditEpoch MixdownExporter::captureEditEpoch (te::Edit& edit)
{
    auto& um = edit.getUndoManager();
    return { um.getTimeOfUndoTransaction(),
             um.getNumActionsInCurrentTransaction() };
}

MixdownExporter::RenderOutcome MixdownExporter::waitForPoolJob (LambdaJob& job,
                                                                const RenderOptions& options,
                                                                const std::atomic<float>& progress,
                                                                std::atomic<bool>& cancelRequested)
{
    jassert (juce::MessageManager::getInstance()->isThisTheMessageThread());

    // A-02: edit-generation epoch, captured before the job is posted. A
    // moved undo time while the pool job runs means a discrete edit landed
    // (a new transaction set was created), so the render's input changed
    // under it. On a move the job is cancelled through the same
    // `cancelRequested` channel as a timeout, and the wait keeps pumping
    // until the pool releases the stack-owned job; the outcome below then
    // refuses the output instead of trusting a render of a half-changed
    // Edit. (Round 5: the epoch is undo-time-only — a bare count growth
    // is Tracktion's async bookkeeping, not an edit; see EditEpoch.)
    const bool hasEpoch = options.getEditEpoch != nullptr;
    const EditEpoch epochBefore = hasEpoch ? options.getEditEpoch() : EditEpoch {};
    bool editChanged = false;

    auto& pool = getRenderThreadPool();
    pool.addJob (&job, false);

    const auto started = std::chrono::steady_clock::now();
    bool timedOut = false;

    // Polls progress (message thread only) and turns a progress-callback
    // refusal into a cancel request. The `hasFinished()` guard matters:
    // a job that already finished must never be reported cancelled just
    // because the callback would refuse a stale poll.
    auto pollProgress = [&]() -> bool
    {
        if (job.hasFinished())
            return true;

        if (options.onProgress != nullptr
            && ! options.onProgress (progress.load (std::memory_order_relaxed)))
        {
            cancelRequested.store (true, std::memory_order_relaxed);
            return false;
        }

        return true;
    };

    // Poll once before pumping: a render that would finish inside the first
    // slice can still be cancelled deterministically, and a caller that
    // cancels immediately never renders a block. (A RenderTask cannot have
    // finished yet: its first block needs the message thread for the
    // `callBlocking` graph setup, which only happens once we pump.)
    pollProgress();

    // NOTE on cancel: the job is NEVER told to exit via
    // `signalJobShouldExit()`. The pool removes a signalled job after its
    // current runJob() returns jobNeedsRunningAgain WITHOUT calling runJob()
    // again (verified in pinned JUCE d60b7a7, juce_ThreadPool.cpp
    // runNextJob/pickNextJobToRun), so signalling would drop the job while
    // `finished` is still false. The only cancel channel is `cancelRequested`,
    // which the RenderTask reads via its `setCancellationCheck` predicate
    // (once per render block) and the bounce worker polls directly — both
    // then return jobHasFinished cleanly.
    //
    // A-03: that same removal is why the loop MUST NOT fall through to
    // `succeeded` when it exits with `hasFinished()` false. The pool also
    // removes a job that was signalled before it ever ran, so
    // `contains() == false` on exit means "job gone", not "job done" — a
    // job that never ran would otherwise be reported `succeeded` and its
    // (missing) output trusted. The `contains()` half of the condition is
    // belt-and-braces: the pool only removes a job after runJob() returned
    // (or before it ever ran), so it can never fire while the job is still
    // executing.
    while (! job.hasFinished() && pool.contains (&job))
    {
        // Pump the message loop in short slices so repaints, timers and
        // async callbacks (including the render's own `callBlocking` hops)
        // keep running while the pool thread renders.
        juce::MessageManager::getInstance()->runDispatchLoopUntil (20);

        pollProgress();

        // A-02: an edit landing during this slice invalidates the render.
        // movedSince() is undo-time-only (round 5): a count that moved
        // either way is the Tracktion coalescing timer or its async
        // bookkeeping, not an edit (see EditEpoch in MixdownExporter.h).
        if (hasEpoch && ! editChanged && options.getEditEpoch().movedSince (epochBefore))
        {
            editChanged = true;
            cancelRequested.store (true, std::memory_order_relaxed);
        }

        if (options.timeoutMs > 0 && ! timedOut
            && std::chrono::duration_cast<std::chrono::milliseconds> (
                   std::chrono::steady_clock::now() - started).count() > options.timeoutMs)
        {
            timedOut = true;
            cancelRequested.store (true, std::memory_order_relaxed);
        }
    }

    if (timedOut)
        return RenderOutcome::timedOut;

    // A-02: a mutation landing in the final pump slice (after the last
    // in-loop check, or as the job finished) still invalidates the output,
    // and takes precedence over `cancelled` — an edit move means the output
    // is stale no matter why the wait stopped.
    if (hasEpoch && (editChanged || options.getEditEpoch().movedSince (epochBefore)))
    {
        // Diagnostic (recon6 round 3): WO-008 still fails on Windows CI
        // after the movedSince() fix — log the epoch values so the next run
        // shows HOW it moved (undo time? action count?) instead of just
        // that it did. Keep this line: a refused render is rare and the
        // values are the only way to tell a real edit from a fingerprint
        // artefact without re-running CI.
        // Round 4: the line MUST contain the literal word "epoch".
        // Round 3's wording ("edit moved during render") has no "epoch"
        // token, so `grep epoch` on the Windows run found nothing even
        // though this line sits in the same block as the only
        // editedDuringRender return and runs on every outcome-5 refusal
        // (same std::cerr mechanism as the outcome line that did print).
        const auto epochAfter = options.getEditEpoch();
        std::cerr << "[MixdownExporter] render refused: edit epoch moved during render (undoTimeMs "
                  << epochBefore.undoTime.toMilliseconds() << " -> " << epochAfter.undoTime.toMilliseconds()
                  << ", actions " << epochBefore.numActionsInCurrentTransaction << " -> "
                  << epochAfter.numActionsInCurrentTransaction << ", editChanged=" << (editChanged ? "true" : "false")
                  << ")" << std::endl;
        return RenderOutcome::editedDuringRender;
    }

    if (cancelRequested.load (std::memory_order_relaxed))
        return RenderOutcome::cancelled;

    // A-03: the loop can exit with the job gone but never run (the pool
    // removes a signalled job without running it). That is a failure, not
    // a success — never report `succeeded` for a job that never finished.
    if (! job.hasFinished())
    {
        std::cerr << "[MixdownExporter] render failed: pool job gone without finishing" << std::endl;
        return RenderOutcome::failed;
    }

    return RenderOutcome::succeeded;
}

//==============================================================================
tracktion::TimeRange MixdownExporter::getDefaultExportRange (te::Edit& edit)
{
    auto maxEnd = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (16.0)); // 4-bar minimum

    for (auto* track : te::getAudioTracks (edit))
        for (auto* clip : track->getClips())
            if (clip->getPosition().getEnd() > maxEnd)
                maxEnd = clip->getPosition().getEnd();

    return { tracktion::TimePosition::fromSeconds (0.0), maxEnd };
}

MixdownExporter::RenderOutcome MixdownExporter::renderEditToFile (te::Edit& edit,
                                                                  const juce::File& outputFile,
                                                                  tracktion::TimeRange range,
                                                                  ExportFormat format,
                                                                  double sampleRate,
                                                                  const RenderOptions& options)
{
    if (range.isEmpty() || range.getLength().inSeconds() <= 0.0)
        return RenderOutcome::failed;

    if (outputFile == juce::File() || outputFile.isDirectory())
        return RenderOutcome::failed;

    // Recon6 Q-02: never render over the open project file itself.
    if (options.protectedFile != juce::File()
        && tcs::sameCanonicalFile (outputFile, options.protectedFile))
        return RenderOutcome::failed;

    if (sampleRate <= 7000.0)
        return RenderOutcome::failed;

    RenderBusyGuard busyGuard;
    if (! busyGuard.claimed)
        return RenderOutcome::busy;

    // Spec 06 (b): the autosave gate's render signal — cleared on every
    // exit path below by RAII.
    RenderInProgressGuard inProgressGuard;

    outputFile.getParentDirectory().createDirectory();

    // Atomic export (recon6 Q-02/F-02): render into a `.tmp` sibling and
    // rename it into place only on success. The destination is NEVER
    // deleted first, so a failed or cancelled render leaves the previous
    // good file byte-identical. A stale `.tmp` from a crashed render is
    // ours to remove.
    const auto tmpFile = tcs::tempSiblingFor (outputFile);
    tmpFile.deleteFile();

    juce::BigInteger tracksToDo;
    int firstAudioTrackBit = -1;
    const auto allTracks = te::getAllTracks (edit);

    for (int i = 0; i < allTracks.size(); ++i)
    {
        if (auto* at = dynamic_cast<te::AudioTrack*> (allTracks[i]))
        {
            if (firstAudioTrackBit < 0)
                firstAudioTrackBit = i;

            if (! at->isMuted (false))
                tracksToDo.setBit (i);
        }
    }

    if (tracksToDo.isZero())
    {
        if (firstAudioTrackBit < 0)
            return RenderOutcome::failed;

        tracksToDo.setBit (firstAudioTrackBit);
    }

    auto& afm = edit.engine.getAudioFileFormatManager();
    juce::AudioFormat* targetFormat = afm.getWavFormat();
    int bitDepth = 16;
    if (format == ExportFormat::wav24)
    {
        targetFormat = afm.getWavFormat();
        bitDepth = 24;
    }
    else if (format == ExportFormat::flac24)
    {
        targetFormat = afm.getFlacFormat();
        bitDepth = 24;
    }
    else if (format == ExportFormat::oggVorbis)
    {
        targetFormat = afm.getOggFormat();
        bitDepth = 16;
    }

    if (targetFormat == nullptr)
        return RenderOutcome::failed;

    bool hasMissingWaveClip = false;
    juce::Array<te::Clip*> validClips;

    for (int i = 0; i < allTracks.size(); ++i)
    {
        if (! tracksToDo[i])
            continue;

        if (auto* at = dynamic_cast<te::AudioTrack*> (allTracks[i]))
        {
            for (auto* clip : at->getClips())
            {
                if (auto* wc = dynamic_cast<te::WaveAudioClip*> (clip))
                {
                    const auto resolvedFile = wc->getSourceFileReference().getFile();

                    if (! resolvedFile.existsAsFile())
                    {
                        hasMissingWaveClip = true;

                        if (resolvedFile != juce::File())
                            edit.engine.getAudioFileManager().forceFileUpdate (te::AudioFile (edit.engine, resolvedFile));

                        const auto playFile = wc->getPlaybackFile();

                        if (! playFile.isNull() && ! playFile.getFile().existsAsFile())
                            edit.engine.getAudioFileManager().forceFileUpdate (playFile);
                    }
                    else
                    {
                        validClips.add (wc);
                    }
                }
                else
                {
                    validClips.add (clip);
                }
            }
        }
    }

    te::Renderer::Parameters params (edit);
    params.destFile           = tmpFile;
    params.audioFormat        = targetFormat;
    params.bitDepth           = bitDepth;
    params.sampleRateForAudio = sampleRate;
    params.blockSizeForAudio  = 512;
    params.time               = range;
    params.tracksToDo         = tracksToDo;
    if (hasMissingWaveClip && ! validClips.isEmpty())
        params.allowedClips   = validClips;
    params.canRenderInMono    = false;
    params.usePlugins         = true;
    params.useMasterPlugins   = true;
    params.realTimeRender     = false;

    const te::Edit::ScopedRenderStatus scopedRenderStatus (edit, true);
    te::TransportControl::stopAllTransports (edit.engine, false, true);

    // The task is built on the message thread (its constructor builds the
    // render graph via `callBlocking`, exactly as the old inline code did)
    // and then driven by the pool. The progress atomic is the bridge the
    // wait loop polls; the cancel atomic is what `shouldCancel()` reads
    // (via the custom check below) once per render block.
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> cancelRequested { false };

    te::Renderer::RenderTask task ("Master Mixdown", params, &progress, nullptr);
    task.setCancellationCheck ([&cancelRequested]
    {
        return cancelRequested.load (std::memory_order_relaxed);
    });

    LambdaJob job ("Master Mixdown", [&task] { return task.runJob(); });

    // A-02: arm the epoch guard — the Edit must not change under the pool
    // job (the wait pumps the message loop, so IPC/desktop edits can land
    // mid-render). The undo-state fingerprint changes on every undoable
    // mutation, undo and redo.
    RenderOptions waitOptions = options;
    waitOptions.getEditEpoch = [&edit] { return captureEditEpoch (edit); };

    const auto waitOutcome = waitForPoolJob (job, waitOptions, progress, cancelRequested);

    // The pool job has finished by now, so reading `task` here (message
    // thread) is safe, and destroying it below tears the render context
    // down on the message thread, as Tracktion requires.
    if (waitOutcome != RenderOutcome::succeeded)
    {
        tmpFile.deleteFile();
        return waitOutcome;
    }

    if (task.errorMessage.isNotEmpty())
    {
        tmpFile.deleteFile();
        return RenderOutcome::failed;
    }

    if (! (tmpFile.existsAsFile() && tmpFile.getSize() > 32))
    {
        tmpFile.deleteFile();
        return RenderOutcome::failed;
    }

    // Only a complete render replaces the previous good file, atomically.
    if (! tcs::atomicReplaceFile (tmpFile, outputFile))
    {
        tmpFile.deleteFile();
        return RenderOutcome::failed;
    }

    return RenderOutcome::succeeded;
}

bool MixdownExporter::exportEditToFile (te::Edit& edit,
                                        const juce::File& outputFile,
                                        tracktion::TimeRange range,
                                        ExportFormat format,
                                        double sampleRate,
                                        const RenderOptions& options)
{
    return renderEditToFile (edit, outputFile, range, format, sampleRate, options)
           == RenderOutcome::succeeded;
}

bool MixdownExporter::exportEditToWav (te::Edit& edit,
                                       const juce::File& outputWavFile,
                                       tracktion::TimeRange range,
                                       double sampleRate,
                                       int bitDepth,
                                       const RenderOptions& options)
{
    const auto fmt = (bitDepth >= 24) ? ExportFormat::wav24 : ExportFormat::wav16;
    return exportEditToFile (edit, outputWavFile, range, fmt, sampleRate, options);
}

MixdownExporter::RenderOutcome MixdownExporter::renderTrackStem (te::Edit& edit,
                                                                 int trackIndex,
                                                                 const juce::File& outputWavFile,
                                                                 bool importOntoNewTrack,
                                                                 const RenderOptions& options)
{
    auto tracks = te::getAudioTracks (edit);
    if (! juce::isPositiveAndBelow (trackIndex, tracks.size()) || outputWavFile == juce::File())
        return RenderOutcome::failed;

    // Recon6 Q-02: never bounce over the open project file itself.
    if (options.protectedFile != juce::File()
        && tcs::sameCanonicalFile (outputWavFile, options.protectedFile))
        return RenderOutcome::failed;

    auto* sourceTrack = tracks[trackIndex];
    const auto allTracks = te::getAllTracks (edit);
    const int allIdx = allTracks.indexOf (sourceTrack);
    if (allIdx < 0)
        return RenderOutcome::failed;

    const auto range = getDefaultExportRange (edit);
    if (range.isEmpty() || range.getLength().inSeconds() <= 0.0)
        return RenderOutcome::failed;

    RenderBusyGuard busyGuard;
    if (! busyGuard.claimed)
        return RenderOutcome::busy;

    // Spec 06 (b): the autosave gate's render signal — cleared on every
    // exit path below by RAII.
    RenderInProgressGuard inProgressGuard;

    outputWavFile.getParentDirectory().createDirectory();

    // Atomic bounce (recon6 Q-02/F-02): see renderEditToFile above — the
    // RenderTask writes a `.tmp` sibling and the previous good stem is only
    // replaced by an atomic rename after a successful wait. A cancel lets
    // Tracktion delete the `.tmp` itself (see the file header comment).
    const auto tmpFile = tcs::tempSiblingFor (outputWavFile);
    tmpFile.deleteFile();

    auto* wavFormat = edit.engine.getAudioFileFormatManager().getWavFormat();
    if (wavFormat == nullptr)
        return RenderOutcome::failed;

    juce::BigInteger tracksToDo;
    tracksToDo.setBit (allIdx);

    te::Renderer::Parameters params (edit);
    params.destFile           = tmpFile;
    params.audioFormat        = wavFormat;
    params.bitDepth           = 24;
    params.sampleRateForAudio = sessionSampleRate (edit); // F-06: was a 44100.0 literal
    params.blockSizeForAudio  = 512;
    params.time               = range;
    params.tracksToDo         = tracksToDo;
    params.canRenderInMono    = false;
    params.usePlugins         = true;
    params.useMasterPlugins   = false;
    params.realTimeRender     = false;

    RenderOutcome waitOutcome = RenderOutcome::failed;
    juce::String renderError;

    {
        const te::Edit::ScopedRenderStatus scopedRenderStatus (edit, true);
        te::TransportControl::stopAllTransports (edit.engine, false, true);

        std::atomic<float> progress { 0.0f };
        std::atomic<bool> cancelRequested { false };

        te::Renderer::RenderTask task ("Track Stem Bounce", params, &progress, nullptr);
        task.setCancellationCheck ([&cancelRequested]
        {
            return cancelRequested.load (std::memory_order_relaxed);
        });

        LambdaJob job ("Track Stem Bounce", [&task] { return task.runJob(); });

        // A-02: arm the epoch guard — see renderEditToFile.
        RenderOptions waitOptions = options;
        waitOptions.getEditEpoch = [&edit] { return captureEditEpoch (edit); };

        waitOutcome = waitForPoolJob (job, waitOptions, progress, cancelRequested);
        renderError = task.errorMessage;
    }

    if (waitOutcome != RenderOutcome::succeeded)
    {
        tmpFile.deleteFile();
        return waitOutcome;
    }

    if (renderError.isNotEmpty())
    {
        tmpFile.deleteFile();
        return RenderOutcome::failed;
    }

    if (! tmpFile.existsAsFile() || tmpFile.getSize() <= 44)
    {
        tmpFile.deleteFile();
        return RenderOutcome::failed;
    }

    // Only a complete bounce replaces the previous good stem, atomically.
    if (! tcs::atomicReplaceFile (tmpFile, outputWavFile))
    {
        tmpFile.deleteFile();
        return RenderOutcome::failed;
    }

    // Only a successful render reaches the UndoManager: a cancelled or
    // failed bounce leaves the session untouched (no new track, no undo
    // entry) and no partial file behind.
    if (importOntoNewTrack)
    {
        auto& um = edit.getUndoManager();
        um.beginNewTransaction ("Bounce Track to Stem");
        const int newCount = te::getAudioTracks (edit).size() + 1;
        edit.ensureNumberOfAudioTracks (newCount);
        auto updatedTracks = te::getAudioTracks (edit);
        if (auto* stemTrack = updatedTracks.getLast())
        {
            stemTrack->setName (sourceTrack->getName() + " [Stem]");
            const te::ClipPosition pos { range, tracktion::TimeDuration::fromSeconds (0.0) };
            if (auto clip = stemTrack->insertWaveClip (outputWavFile.getFileNameWithoutExtension(), outputWavFile, pos, false))
                clip->getSourceFileReference().setToFile (
                    outputWavFile, te::SourceFileReference::PathStyle::alwaysAbsolute, false);
        }
    }

    return RenderOutcome::succeeded;
}

bool MixdownExporter::bounceTrackToStem (te::Edit& edit,
                                        int trackIndex,
                                        const juce::File& outputWavFile,
                                        bool importOntoNewTrack,
                                        const RenderOptions& options)
{
    return renderTrackStem (edit, trackIndex, outputWavFile, importOntoNewTrack, options)
           == RenderOutcome::succeeded;
}

bool MixdownExporter::exportSeamlessLoopWav (te::Edit& edit, double startBeat, double endBeat,
                                             const juce::File& outputWavFile,
                                             double targetLufs, double tailSeconds,
                                             const RenderOptions& options,
                                             double sampleRate, const juce::String& format,
                                             tcs::loudness::LoudnessApplyResult* outApply)
{
    if (! std::isfinite (startBeat) || ! std::isfinite (endBeat) || endBeat <= startBeat
        || outputWavFile == juce::File() || outputWavFile.isDirectory())
        return false;

    // F-06: the render rate is the caller's rate, or the session (device)
    // rate when 0 is passed — never a hardcoded 44100.0. O-m16: callers
    // that render a sibling file (the silent adaptive stem) must use this
    // same rate; see GameAssetExporter::exportAdaptiveBgmStems.
    // P5-02: `format` "opus" writes `.opus` (lossy, opt-in); anything else
    // writes WAV. The caller is responsible for the file extension.
    const double sr = sampleRate > 0.0 ? std::max (8000.0, sampleRate) : sessionSampleRate (edit);
    const bool wantOpus = format.trim().toLowerCase() == "opus";
    // Recon6 Q-02: never render a loop over the open project file itself.
    if (options.protectedFile != juce::File()
        && tcs::sameCanonicalFile (outputWavFile, options.protectedFile))
        return false;

    // P-09: the K-weighted meter below runs two recursive IIR filters per
    // frame (state decaying toward zero — the classic denormal generator).
    // The 17 rack plugins guard themselves callee-side; this offline loop
    // has no plugin, so the guard lives here. LoudnessMeter.h itself is
    // unchanged: it is a header-only DSP primitive also used by the
    // Android/Oboe client, and a denormal guard belongs at the call site
    // that owns the thread, not inside the primitive.
    juce::ScopedNoDenormals noDenormals;

    const double tail = juce::jlimit (0.1, 5.0, tailSeconds);
    const auto start = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat));
    const auto end = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (endBeat));
    const auto overhangEnd = tracktion::TimePosition::fromSeconds (end.inSeconds() + tail);

    outputWavFile.getParentDirectory().createDirectory();
    const auto rawFile = outputWavFile.getSiblingFile (outputWavFile.getFileNameWithoutExtension() + ".loop_raw.wav");
    if (! exportEditToWav (edit, rawFile, { start, overhangEnd }, sr, 16, options))
        return false;

    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (rawFile));
    if (reader == nullptr || reader->lengthInSamples <= 0)
    {
        rawFile.deleteFile();
        return false;
    }

    const int numCh = juce::jlimit (1, 2, static_cast<int> (reader->numChannels));
    const int totalFrames = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> raw (numCh, totalFrames);
    raw.clear();
    reader->read (&raw, 0, totalFrames, 0, true, numCh > 1);
    rawFile.deleteFile();

    const int loopFrames = juce::jlimit (64, totalFrames,
        static_cast<int> (std::lround ((end.inSeconds() - start.inSeconds()) * sr)));
    const int tailFrames = juce::jmin (totalFrames - loopFrames,
                                       static_cast<int> (std::lround (tail * sr)));
    const int fadeFrames = juce::jmax (16, static_cast<int> (std::lround (0.005 * sr)));

    juce::AudioBuffer<float> loop (numCh, loopFrames);
    loop.clear();
    for (int ch = 0; ch < numCh; ++ch)
    {
        for (int i = 0; i < loopFrames; ++i)
            loop.setSample (ch, i, raw.getSample (ch, i));
        for (int i = 0; i < tailFrames; ++i)
            loop.addSample (ch, i, raw.getSample (ch, loopFrames + i));

        // Fold the tail into the head with a 5 ms boundary micro-fade.
        const float last = loop.getSample (ch, loopFrames - 1);
        const int fade = juce::jmin (fadeFrames, loopFrames / 2);
        for (int i = 0; i < fade; ++i)
        {
            const float t = static_cast<float> (i) / static_cast<float> (fade);
            loop.setSample (ch, i, loop.getSample (ch, i) * t + last * (1.0f - t));
        }
    }

    tcs::loudness::KWeightedLoudnessMeter meter (sr, numCh);
    meter.reserveForFrames (loopFrames);
    for (int i = 0; i < loopFrames; ++i)
        meter.processFrame (loop.getSample (0, i), numCh > 1 ? loop.getSample (1, i) : 0.0f);

    const double lufs = meter.getLoudnessLufs();
    const float peak = loop.getMagnitude (0, loopFrames);
    const double target = juce::jlimit (-40.0, -3.0, targetLufs);
    // F-04: this is a SAMPLE-peak ceiling (-1 dBFS), NOT a true-peak
    // ceiling — see docs/LOUDNESS_TARGETS.md. True peak is unmeasured
    // here; the pinned target is -1.0 dBTP for streaming masters.
    // Spec 02, rule 4: the gain comes from the factored
    // computeLimitedGain, which records whether the sample-peak ceiling
    // bound and the LUFS actually achieved — a limited export reports
    // limited, never silent success at the target.
    const auto apply = tcs::loudness::computeLimitedGain (
        lufs, static_cast<double> (peak), target, -1.0);
    const double gain = apply.gain;
    if (outApply != nullptr)
        *outApply = apply;

    for (int ch = 0; ch < numCh; ++ch)
        for (int i = 0; i < loopFrames; ++i)
            loop.setSample (ch, i, juce::jlimit (-1.0f, 1.0f,
                static_cast<float> (static_cast<double> (loop.getSample (ch, i)) * gain)));

    // Atomic final write (recon6 Q-02/F-02): the loop buffer goes to a
    // `.tmp` sibling and is renamed into place, never truncated in place.
    // P5-02: Opus is opt-in (see the `format` parameter above).
    if (wantOpus)
        return tcs::writeOpusAtomic (loop, outputWavFile, sr, numCh);
    return tcs::writeWavAtomic (loop, outputWavFile, sr, numCh);
}
