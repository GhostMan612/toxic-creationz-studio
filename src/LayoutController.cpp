#include "LayoutController.h"

#include "MainComponent.h"

#include <algorithm>

class LayoutController::SplitterBar : public juce::StretchableLayoutResizerBar,
                                   public juce::SettableTooltipClient
{
public:
    SplitterBar (juce::StretchableLayoutManager* layoutToUse, int itemIndexInLayout,
                 std::function<void()> onMovedCallback)
        : juce::StretchableLayoutResizerBar (layoutToUse, itemIndexInLayout, false),
          onMoved (std::move (onMovedCallback))
    {
        setTooltip ("Drag to resize studio panels");
    }

    ~SplitterBar() override
    {
        onMoved = nullptr;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colour (0xff1e2430));
        g.setColour (isMouseOverOrDragging() ? juce::Colour (0xff2dff8f) : juce::Colour (0xff3a4354));
        const float cx = static_cast<float> (getWidth()) * 0.5f;
        const float cy = static_cast<float> (getHeight()) * 0.5f;
        g.fillRoundedRectangle (cx - 24.0f, cy - 1.0f, 48.0f, 2.0f, 1.0f);
    }

    void hasBeenMoved() override
    {
        if (onMoved != nullptr)
            onMoved();
    }

private:
    std::function<void()> onMoved;
};


//==============================================================================
LayoutController::LayoutController (MainComponent& ownerComponent)
    : owner (ownerComponent)
{
    for (size_t i = 0; i < splitterBars.size(); ++i)
    {
        splitterBars[i] = std::make_unique<SplitterBar> (
            &verticalLayoutManager, static_cast<int> (i * 2 + 1), [this] { handleSplitterMoved(); });
        owner.dockedPanelContainer.addChildComponent (*splitterBars[i]);
    }
}

LayoutController::~LayoutController()
{
    onFullScreenChange = nullptr;
}

//==============================================================================
juce::Component& LayoutController::getPanelComponent (DetachablePanel panel)
{
    switch (panel)
    {
        case DetachablePanel::arrangement: return owner.arrangementView;
        case DetachablePanel::pianoRoll:   return owner.pianoRoll;
        case DetachablePanel::waveEditor:  return owner.waveformEditorComponent;
        case DetachablePanel::mixer:       return owner.mixerComponent;
        case DetachablePanel::rack:        return owner.modularRackComponent;
    }
    return owner.arrangementView;
}

juce::String LayoutController::getPanelTitle (DetachablePanel panel) const
{
    switch (panel)
    {
        case DetachablePanel::arrangement: return "Toxic Creationz Studio - Arrangement";
        case DetachablePanel::pianoRoll:   return "Toxic Creationz Studio - Piano Roll";
        case DetachablePanel::waveEditor:  return "Toxic Creationz Studio - Waveform Editor";
        case DetachablePanel::mixer:       return "Toxic Creationz Studio - Mixer";
        case DetachablePanel::rack:        return "Toxic Creationz Studio - Modular Rack";
    }
    return "Toxic Creationz Studio";
}

void LayoutController::setPanelPopOutVisible (DetachablePanel panel, bool visible)
{
    switch (panel)
    {
        case DetachablePanel::arrangement: owner.arrangementView.setPopOutButtonVisible (visible); break;
        case DetachablePanel::pianoRoll:   owner.pianoRoll.setPopOutButtonVisible (visible); break;
        case DetachablePanel::waveEditor:  owner.waveformEditorComponent.setPopOutButtonVisible (visible); break;
        case DetachablePanel::mixer:       owner.mixerComponent.setPopOutButtonVisible (visible); break;
        case DetachablePanel::rack:        owner.modularRackComponent.setPopOutButtonVisible (visible); break;
    }
}

void LayoutController::setPanelVisible (DetachablePanel panel, bool visible)
{
    getPanelComponent (panel).setVisible (visible);
    if (auto* window = getDetachedPanelWindow (panel))
        window->setVisible (visible && ! owner.headlessSmokeTest);
}


void LayoutController::setFullScreenMode (bool shouldBeFullScreen)
{
    if (shouldBeFullScreen == fullScreenActive)
    {
        owner.fullscreenButton.setToggleState (fullScreenActive, juce::dontSendNotification);
        return;
    }

    fullScreenActive = shouldBeFullScreen;
    owner.fullscreenButton.setToggleState (fullScreenActive, juce::dontSendNotification);

    if (owner.headlessSmokeTest)
    {
        if (fullScreenActive)
            preFullScreenBounds = owner.getBounds ();
        else if (! preFullScreenBounds.isEmpty())
            owner.setBounds (preFullScreenBounds);
        return;
    }

    ++realFullScreenCallCount;
    if (onFullScreenChange != nullptr)
        onFullScreenChange (fullScreenActive, preFullScreenBounds);
}

juce::File LayoutController::getLayoutFile() const
{
    if (customLayoutFile != juce::File())
        return customLayoutFile;

    return owner.getStudioRootDir ().getChildFile ("layout.xml");
}

void LayoutController::setPersistedWindowPlacement (juce::Rectangle<int> bounds, bool maximized)
{
    if (! bounds.isEmpty())
    {
        persistedWindowBounds = bounds;
        hasPersistedWindowBounds = true;
    }
    persistedWindowMaximized = maximized;
}

tcs::ui::LayoutState LayoutController::captureLayoutState() const
{
    tcs::ui::LayoutState st;
    st.hasWindow = hasPersistedWindowBounds;
    st.windowBounds = persistedWindowBounds;
    // Never persist F11 fullscreen state: app always launches windowed.
    // Native maximization is independent of the temporary F11 state.
    st.maximized = persistedWindowMaximized;
    st.workspaceMode = owner.workspaceMode == MainComponent::WorkspaceMode::modularRack ? 1
                     : owner.workspaceMode == MainComponent::WorkspaceMode::voBooth ? 2 : 0;
    st.scalePercent = uiScalePercent;
    st.touchMode = touchModeEnabled;
    st.splitUserAdjusted = splitUserAdjusted;
    st.splitWeights = splitWeights;

    st.panelVisible["mixer"]      = owner.mixerToggleButton.getToggleState();
    st.panelVisible["rack"]       = owner.rackToggleButton.getToggleState();
    st.panelVisible["bgm"]        = owner.bgmToggleButton.getToggleState();
    st.panelVisible["keys"]       = owner.keysToggleButton.getToggleState();
    st.panelVisible["waveEditor"] = owner.waveEditorToggleButton.getToggleState();
    st.panelVisible["voBooth"]    = owner.voBoothToggleButton.getToggleState();
    st.panelVisible["gameForge"]  = owner.gameForgeToggleButton.getToggleState();
    st.panelVisible["rpgBoard"]   = owner.rpgBoardToggleButton.getToggleState();
    st.panelVisible["ghost"]      = owner.ghostToggleButton.getToggleState();
    st.panelVisible["guitarTab"]  = owner.guitarTabToggleButton.getToggleState();
    st.panelVisible["mixCd"]      = owner.mixCdToggleButton.getToggleState();
    st.panelVisible["steps"]      = owner.stepsToggleButton.getToggleState();

    for (size_t i = 0; i < detachedWindows.size(); ++i)
    {
        st.detached[i] = (detachedWindows[i] != nullptr);
        st.detachedBounds[i] = (detachedWindows[i] != nullptr)
                                   ? detachedWindows[i]->getBounds()
                                   : detachedPanelBounds[i];
    }

    return st;
}

void LayoutController::applyLayoutState (const tcs::ui::LayoutState& state)
{
    const bool prevSuppress = suppressLayoutSaves;
    suppressLayoutSaves = true;

    for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
        if (isPanelDetached (static_cast<DetachablePanel> (i)))
            redockPanel (static_cast<DetachablePanel> (i));

    hasPersistedWindowBounds = state.hasWindow;
    if (state.hasWindow)
        persistedWindowBounds = state.windowBounds;
    persistedWindowMaximized = state.maximized;

    owner.workspaceMode = state.workspaceMode == 1 ? MainComponent::WorkspaceMode::modularRack
                  : state.workspaceMode == 2 ? MainComponent::WorkspaceMode::voBooth
                                             : MainComponent::WorkspaceMode::studio;
    owner.studioWorkspaceButton.setToggleState (owner.workspaceMode == MainComponent::WorkspaceMode::studio, juce::dontSendNotification);
    owner.rackWorkspaceButton.setToggleState (owner.workspaceMode == MainComponent::WorkspaceMode::modularRack, juce::dontSendNotification);
    owner.voWorkspaceButton.setToggleState (owner.workspaceMode == MainComponent::WorkspaceMode::voBooth, juce::dontSendNotification);

    splitUserAdjusted = state.splitUserAdjusted;
    splitWeights = state.splitWeights;
    touchModeEnabled = state.touchMode;
    setUiScalePercent (state.scalePercent);

    auto applyVis = [&] (const char* key, juce::TextButton& btn, juce::Component& comp)
    {
        auto it = state.panelVisible.find (key);
        if (it != state.panelVisible.end())
        {
            btn.setToggleState (it->second, juce::dontSendNotification);
            comp.setVisible (it->second);
        }
    };

    applyVis ("mixer", owner.mixerToggleButton, owner.mixerComponent);
    applyVis ("rack", owner.rackToggleButton, owner.modularRackComponent);
    applyVis ("bgm", owner.bgmToggleButton, owner.bgmGeneratorComponent);
    applyVis ("keys", owner.keysToggleButton, owner.midiKeyboardDock);
    if (auto it = state.panelVisible.find ("waveEditor"); it != state.panelVisible.end())
        owner.waveEditorToggleButton.setToggleState (it->second, juce::dontSendNotification);
    applyVis ("voBooth", owner.voBoothToggleButton, owner.scriptPrompter);
    applyVis ("gameForge", owner.gameForgeToggleButton, owner.gameForgeComponent);
    applyVis ("rpgBoard", owner.rpgBoardToggleButton, owner.rpgSoundboardComponent);
    applyVis ("ghost", owner.ghostToggleButton, owner.ghostTutorComponent);
    applyVis ("guitarTab", owner.guitarTabToggleButton, owner.guitarTabRoll);
    applyVis ("mixCd", owner.mixCdToggleButton, owner.mixCdBlenderComponent);
    applyVis ("steps", owner.stepsToggleButton, owner.stepSequencerComponent);

    for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
    {
        const auto panel = static_cast<DetachablePanel> (i);
        detachedPanelBounds[static_cast<size_t> (i)] = state.detachedBounds[static_cast<size_t> (i)];
        if (state.detached[static_cast<size_t> (i)])
            detachPanel (panel, state.detachedBounds[static_cast<size_t> (i)]);
        else if (isPanelDetached (panel))
            redockPanel (panel);
    }

    suppressLayoutSaves = prevSuppress;
    owner.resized ();
}


bool LayoutController::saveLayoutState() const
{
    if (suppressLayoutSaves)
        return true;

    return captureLayoutState().saveToFile (getLayoutFile());
}

bool LayoutController::loadLayoutState()
{
    tcs::ui::LayoutState loaded;
    if (! tcs::ui::LayoutState::loadFromFile (getLayoutFile(), loaded))
        return false;

    applyLayoutState (loaded);
    return true;
}

void LayoutController::setSplitterWeights (std::array<double, 4> weights)
{
    for (size_t i = 0; i < weights.size(); ++i)
        weights[i] = std::isfinite (weights[i]) ? juce::jlimit (0.05, 0.90, weights[i]) : splitWeights[i];
    splitWeights = weights;
    splitUserAdjusted = true;
    owner.resized ();
    saveLayoutState();
}

void LayoutController::handleSplitterMoved()
{
    if (activeDockedCount < 2)
        return;

    double total = 0.0;
    std::array<double, 4> heights {};
    for (int i = 0; i < activeDockedCount; ++i)
    {
        const int h = std::max (1, verticalLayoutManager.getItemCurrentAbsoluteSize (i * 2));
        heights[static_cast<size_t> (i)] = static_cast<double> (h);
        total += static_cast<double> (h);
    }

    if (total > 1.0)
    {
        for (int i = 0; i < activeDockedCount; ++i)
        {
            const int slot = activeDockedSlots[static_cast<size_t> (i)];
            if (slot >= 0 && slot < 4)
                splitWeights[static_cast<size_t> (slot)] = juce::jlimit (0.05, 0.90, heights[static_cast<size_t> (i)] / total);
        }
        splitUserAdjusted = true;
    }

    owner.resized ();
    saveLayoutState();
}

void LayoutController::resetWindowLayout()
{
    {
        // Suppress per-action saves while the panels come home.
        const juce::ScopedValueSetter<bool> guard (suppressLayoutSaves, true);

        for (int i = 0; i < tcs::ui::LayoutState::numPanels; ++i)
        {
            const auto panel = static_cast<DetachablePanel> (i);
            if (isPanelDetached (panel))
                redockPanel (panel);
            setPanelPopOutVisible (panel, true);
        }

        splitUserAdjusted = false;
        splitWeights = { 0.30, 0.32, 0.19, 0.19 };
        persistedWindowMaximized = false;
    }

    getLayoutFile().deleteFile();
    owner.resized ();
    saveLayoutState(); // rewrite a clean default layout
}


bool LayoutController::detachPanel (DetachablePanel panel, juce::Rectangle<int> bounds)
{
    const auto idx = static_cast<size_t> (panel);
    if (idx >= detachedWindows.size())
        return false;
    if (detachedWindows[idx] != nullptr)
        return true;

    auto& comp = getPanelComponent (panel);
    const bool wasVisible = comp.isVisible();
    setPanelPopOutVisible (panel, false);

    auto initialBounds = ! bounds.isEmpty() ? bounds : detachedPanelBounds[idx];
    if (initialBounds.isEmpty())
        initialBounds = { 100 + static_cast<int> (idx) * 28, 90 + static_cast<int> (idx) * 24, 920, 420 };
    if (! owner.headlessSmokeTest)
    {
        // WO-043: every connected display (not their enclosing rectangle, which
        // can include dead space), with the primary display as the fallback.
        const auto& displays = juce::Desktop::getInstance().getDisplays();
        std::vector<juce::Rectangle<int>> displayAreas;

        for (const auto& display : displays.displays)
            displayAreas.push_back (display.userBounds.toNearestInt());

        const auto primaryArea = displays.getPrimaryDisplay() != nullptr
                                     ? displays.getPrimaryDisplay()->userBounds.toNearestInt()
                                     : juce::Rectangle<int> (0, 0, 1920, 1080);

        initialBounds = tcs::ui::LayoutState::clampWindowBoundsToDisplays (
            initialBounds, displayAreas, primaryArea,
            DetachablePanelWindow::minWidth, DetachablePanelWindow::minHeight);
    }

    juce::Component::SafePointer<MainComponent> safeThis (&owner);
    detachedWindows[idx] = std::make_unique<DetachablePanelWindow> (
        getPanelTitle (panel),
        comp,
        [safeThis, panel]
        {
            if (safeThis != nullptr)
                safeThis->layoutController->redockPanel (panel);
        },
        ! owner.headlessSmokeTest,
        initialBounds);

    // WO-043: DAW shortcuts still work when a detached panel has focus.
    detachedWindows[idx]->onGlobalKeyPressed = [safeThis] (const juce::KeyPress& key)
    {
        return safeThis != nullptr && safeThis->keyPressed (key);
    };

    setPanelVisible (panel, wasVisible);

    owner.resized ();
    saveLayoutState();
    return true;
}

bool LayoutController::redockPanel (DetachablePanel panel)
{
    const auto idx = static_cast<size_t> (panel);
    if (idx >= detachedWindows.size() || detachedWindows[idx] == nullptr)
        return false;

    detachedPanelBounds[idx] = detachedWindows[idx]->getBounds();

    auto& comp = getPanelComponent (panel);
    owner.dockedPanelContainer.addChildComponent (comp);

    const bool showWave = owner.waveEditorToggleButton.getToggleState();
    switch (panel)
    {
        case DetachablePanel::arrangement: comp.setVisible (true); break;
        case DetachablePanel::pianoRoll:   comp.setVisible (! showWave); break;
        case DetachablePanel::waveEditor:  comp.setVisible (showWave); break;
        case DetachablePanel::mixer:       comp.setVisible (owner.mixerToggleButton.getToggleState()); break;
        case DetachablePanel::rack:        comp.setVisible (owner.rackToggleButton.getToggleState()); break;
    }
    setPanelPopOutVisible (panel, true);

    detachedWindows[idx].reset();
    owner.resized ();
    saveLayoutState();
    return true;
}

bool LayoutController::isPanelDetached (DetachablePanel panel) const noexcept
{
    const auto idx = static_cast<size_t> (panel);
    return idx < detachedWindows.size() && detachedWindows[idx] != nullptr;
}

DetachablePanelWindow* LayoutController::getDetachedPanelWindow (DetachablePanel panel) const noexcept
{
    const auto idx = static_cast<size_t> (panel);
    return idx < detachedWindows.size() ? detachedWindows[idx].get() : nullptr;
}


void LayoutController::setUiScalePercent (int percent)
{
    uiScalePercent = tcs::ui::LayoutState::sanitiseScalePercent (percent);
    if (! owner.headlessSmokeTest)
        juce::Desktop::getInstance().setGlobalScaleFactor (static_cast<float> (uiScalePercent) / 100.0f);
    owner.resized ();
    saveLayoutState();
}

void LayoutController::setTouchModeEnabled (bool enabled)
{
    touchModeEnabled = enabled;
    owner.resized ();
    saveLayoutState();
}

void LayoutController::setSplitterBarsVisible (bool visible)
{
    for (auto& bar : splitterBars)
        if (bar != nullptr)
            bar->setVisible (visible);
}

bool LayoutController::hasSplitterBar (int index) const noexcept
{
    return index >= 0 && index < static_cast<int> (splitterBars.size())
           && splitterBars[static_cast<size_t> (index)] != nullptr;
}

void LayoutController::setSplitterBarVisible (int index, bool visible)
{
    if (hasSplitterBar (index))
        splitterBars[static_cast<size_t> (index)]->setVisible (visible);
}

juce::Component* LayoutController::getSplitterBarComponent (int index) noexcept
{
    return hasSplitterBar (index) ? splitterBars[static_cast<size_t> (index)].get() : nullptr;
}
