#include "RenderProgressWindow.h"

class RenderProgressContent : public juce::Component
{
public:
    explicit RenderProgressContent (RenderProgressWindow& ownerWindow) : owner (ownerWindow)
    {
        addAndMakeVisible (statusLabel);
        statusLabel.setText ("Rendering audio...", juce::dontSendNotification);
        statusLabel.setFont (juce::Font (juce::FontOptions (13.0f)));

        addAndMakeVisible (progressBar);

        addAndMakeVisible (cancelButton);
        cancelButton.onClick = [this] { owner.requestCancel(); };
    }

    void setProgress (double progress01)
    {
        progressValue = juce::jlimit (0.0, 1.0, progress01);
        progressBar.repaint();
    }

    void showCancelling()
    {
        statusLabel.setText ("Cancelling...", juce::dontSendNotification);
        cancelButton.setEnabled (false);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16, 12);
        statusLabel.setBounds (area.removeFromTop (22));
        area.removeFromTop (8);
        progressBar.setBounds (area.removeFromTop (22));
        area.removeFromTop (10);
        cancelButton.setBounds (area.removeFromRight (90).removeFromTop (26));
    }

private:
    RenderProgressWindow& owner;
    double progressValue = 0.0;

    juce::Label statusLabel;
    juce::ProgressBar progressBar { progressValue };
    juce::TextButton cancelButton { "Cancel" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RenderProgressContent)
};

RenderProgressWindow::RenderProgressWindow (const juce::String& title)
    : DocumentWindow (title, juce::Colour (0xff181a1f), DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setResizable (false, false);
    setContentOwned (new RenderProgressContent (*this), true);
    centreWithSize (420, 120);
}

RenderProgressWindow::~RenderProgressWindow() = default;

void RenderProgressWindow::setProgress (double progress01)
{
    // The content component is owned by the window; it is alive whenever
    // this window is.
    if (auto* c = dynamic_cast<RenderProgressContent*> (getContentComponent()))
        c->setProgress (progress01);
}

std::function<bool (float)> RenderProgressWindow::makeProgressCallback()
{
    return [this] (float progress01)
    {
        setProgress (static_cast<double> (progress01));
        return ! wasCancelled();
    };
}

void RenderProgressWindow::showModal()
{
    // The DocumentWindow constructor already added this window to the
    // desktop; just show it and take modal state.
    setVisible (true);
    enterModalState (true);
    toFront (true);
}

void RenderProgressWindow::dismiss()
{
    exitModalState (0);
    setVisible (false);
}

void RenderProgressWindow::userTriedToCloseWindow()
{
    requestCancel();
}

void RenderProgressWindow::requestCancel()
{
    cancelRequested.store (true, std::memory_order_relaxed);

    if (auto* c = dynamic_cast<RenderProgressContent*> (getContentComponent()))
        c->showCancelling();
}

void RenderProgressWindow::resized()
{
    DocumentWindow::resized();
}
