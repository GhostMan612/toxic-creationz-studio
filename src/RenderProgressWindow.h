#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <functional>

//==============================================================================
// Modal render progress window (audit A-m3).
//
// Desktop-only: the render pool itself lives in tcs_core, which must stay
// GUI-free (audit D1 isolation test), so the window is owned by the desktop
// caller and driven through `MixdownExporter::RenderOptions::onProgress`.
//
// The window is modal (input to the rest of the app is blocked while a
// render runs, so the user cannot mutate the Edit under it) but the message
// loop keeps pumping during the pooled wait, so timers and repaints stay
// live. Cancel (button or window close) only sets an atomic flag; the pool
// job polls it and stops at the next block boundary.
//==============================================================================
class RenderProgressWindow : public juce::DocumentWindow
{
public:
    explicit RenderProgressWindow (const juce::String& title);
    ~RenderProgressWindow() override;

    void setProgress (double progress01);
    bool wasCancelled() const noexcept { return cancelRequested.load (std::memory_order_relaxed); }

    // An `onProgress` callback that updates this window and cancels the
    // render when Cancel was pressed (or the window was closed).
    std::function<bool (float)> makeProgressCallback();

    void showModal();
    void dismiss();

    void userTriedToCloseWindow() override;

    // Deliberate cancel entry point (audit A-m3): the content component's
    // Cancel button calls this through its owner reference, so it must be
    // public — RenderProgressContent is a separate class, not a member.
    void requestCancel();

private:
    void resized() override;

    std::atomic<bool> cancelRequested { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RenderProgressWindow)
};
