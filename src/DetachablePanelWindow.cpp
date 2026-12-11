#include "DetachablePanelWindow.h"

#include <algorithm>

class DetachablePanelWindow::Host : public juce::Component
{
public:
    Host (juce::Component& hostedPanel, std::function<void()> onRedock)
        : panel (hostedPanel)
    {
        redockButton.setTooltip ("Return this panel to the main window");
        redockButton.onClick = std::move (onRedock);
        addAndMakeVisible (redockButton);
        addAndMakeVisible (panel);
    }

    ~Host() override
    {
        redockButton.onClick = nullptr;
        if (panel.getParentComponent() == this)
            removeChildComponent (&panel);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff13161c));
    }

    void resized() override
    {
        auto area = getLocalBounds();
        auto strip = area.removeFromTop (stripHeight);
        redockButton.setBounds (strip.removeFromRight (92).reduced (2));
        panel.setBounds (area);
    }

    static constexpr int stripHeight = 26;

private:
    juce::Component& panel;
    juce::TextButton redockButton { "Re-dock" };
};

DetachablePanelWindow::DetachablePanelWindow (const juce::String& title,
                                              juce::Component& panelToHost,
                                              std::function<void()> onRedockRequested,
                                              bool addToDesktop,
                                              juce::Rectangle<int> initialBounds)
    : juce::DocumentWindow (title, juce::Colour (0xff181a1f), juce::DocumentWindow::allButtons, addToDesktop),
      panel (panelToHost),
      redockCallback (std::move (onRedockRequested))
{
    setUsingNativeTitleBar (addToDesktop);
    setContentOwned (new Host (panelToHost, [this] { requestRedock(); }), false);
    setResizable (true, true);
    setResizeLimits (minWidth, minHeight, 8192, 8192);

    auto bounds = initialBounds;
    if (bounds.isEmpty())
        bounds = { 80, 80, 900, 420 };
    bounds.setSize (std::max (minWidth, bounds.getWidth()), std::max (minHeight, bounds.getHeight()));
    setBounds (bounds);

    if (addToDesktop)
        setVisible (true);
}

DetachablePanelWindow::~DetachablePanelWindow()
{
    onGlobalKeyPressed = nullptr;
    redockCallback = nullptr;
    // Owned Host is destroyed with the window; its destructor removes (never
    // deletes) the hosted panel, which MainComponent has already re-parented.
}

void DetachablePanelWindow::closeButtonPressed()
{
    requestRedock();
}

bool DetachablePanelWindow::isHostingPanel() const noexcept
{
    auto* content = getContentComponent();
    return content != nullptr && panel.getParentComponent() == content;
}

bool DetachablePanelWindow::keyPressed (const juce::KeyPress& key)
{
    // Typing in a track name, teleprompter or AI prompt must never be
    // intercepted by the transport shortcuts.
    if (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr)
        return false;

    if (key == juce::KeyPress::escapeKey)
    {
        requestRedock();
        return true;
    }

    if (onGlobalKeyPressed != nullptr && onGlobalKeyPressed (key))
        return true;

    return false;
}

void DetachablePanelWindow::requestRedock()
{
    if (redockPending)
        return;
    redockPending = true;
    juce::Component::SafePointer<DetachablePanelWindow> safeThis (this);
    juce::MessageManager::callAsync ([safeThis]
    {
        if (safeThis == nullptr)
            return;
        const auto callback = safeThis->redockCallback;
        if (callback != nullptr)
            callback(); // May destroy this window. Never dereference it afterwards.
    });
}
