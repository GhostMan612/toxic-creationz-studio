#pragma once

// WO-039: floating window that hosts a re-parented MainComponent panel.
// Detach is re-parenting only: it never touches te::Edit, the undo stack, or
// the session. Desktop-only; never include from tcs_core.

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

class DetachablePanelWindow : public juce::DocumentWindow
{
public:
    static constexpr int minWidth  = 320;
    static constexpr int minHeight = 240;

    /** @param addToDesktop false keeps the window peer-less (headless smoke test). */
    DetachablePanelWindow (const juce::String& title,
                           juce::Component& panelToHost,
                           std::function<void()> onRedockRequested,
                           bool addToDesktop,
                           juce::Rectangle<int> initialBounds);
    ~DetachablePanelWindow() override;

    void closeButtonPressed() override;

    juce::Component& getPanel() const noexcept { return panel; }
    bool isHostingPanel() const noexcept;

    /** Posts the re-dock request asynchronously (safe to call from inside this window's own buttons). */
    void requestRedock();

    /** WO-043: forwards unhandled DAW shortcuts (space, R, undo/redo/save) to the
        main window. Never called while a TextEditor has focus. */
    std::function<bool (const juce::KeyPress&)> onGlobalKeyPressed;

    bool keyPressed (const juce::KeyPress& key) override;

private:
    class Host;

    juce::Component& panel;
    std::function<void()> redockCallback;
    bool redockPending = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DetachablePanelWindow)
};
