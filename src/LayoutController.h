#pragma once

// WP-02: owns the persisted FL-style layout - window placement, splitter
// proportions, detached-panel windows, UI scale, touch mode and fullscreen -
// plus the layout.xml file. MainComponent keeps the UI containers and applies
// the state; this controller records and restores it.

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>

#include "DetachablePanelWindow.h"
#include "LayoutState.h"

class MainComponent;

class LayoutController
{
public:
    enum class DetachablePanel
    {
        arrangement = 0,
        pianoRoll   = 1,
        waveEditor  = 2,
        mixer       = 3,
        rack        = 4
    };

    explicit LayoutController (MainComponent& ownerComponent);
    ~LayoutController();

    // Fullscreen (F11 / Esc).
    void setFullScreenMode (bool shouldBeFullScreen);
    void toggleFullScreenMode() { setFullScreenMode (! fullScreenActive); }
    bool isFullScreenMode() const noexcept { return fullScreenActive; }
    int getRealFullScreenCallCountForSmokeTest() const noexcept { return realFullScreenCallCount; }
    std::function<void (bool /*enter*/, juce::Rectangle<int>& /*savedBoundsInOut*/)> onFullScreenChange;

    // Persistence.
    void setLayoutFileForTesting (const juce::File& file) { customLayoutFile = file; }
    juce::File getLayoutFile() const;
    tcs::ui::LayoutState captureLayoutState() const;
    void applyLayoutState (const tcs::ui::LayoutState& state);
    bool saveLayoutState() const;
    bool loadLayoutState();

    // Window placement.
    void setPersistedWindowPlacement (juce::Rectangle<int> bounds, bool maximized);
    juce::Rectangle<int> getPersistedWindowBounds() const noexcept { return persistedWindowBounds; }
    bool isPersistedWindowMaximized() const noexcept { return persistedWindowMaximized; }
    bool hasSavedWindowPlacement() const noexcept { return hasPersistedWindowBounds; }

    // Splitters.
    void setSplitterWeights (std::array<double, 4> weights);
    std::array<double, 4> getSplitterWeights() const noexcept { return splitWeights; }
    void handleSplitterMoved();

    // Panels.
    bool detachPanel (DetachablePanel panel, juce::Rectangle<int> bounds = {});
    bool redockPanel (DetachablePanel panel);
    bool isPanelDetached (DetachablePanel panel) const noexcept;
    DetachablePanelWindow* getDetachedPanelWindow (DetachablePanel panel) const noexcept;
    juce::Component& getPanelComponent (DetachablePanel panel);
    juce::String getPanelTitle (DetachablePanel panel) const;
    void setPanelPopOutVisible (DetachablePanel panel, bool visible);
    void setPanelVisible (DetachablePanel panel, bool visible);
    void resetWindowLayout();

    // UI scale and touch mode.
    void setUiScalePercent (int percent);
    int getUiScalePercent() const noexcept { return uiScalePercent; }
    void setTouchModeEnabled (bool enabled);
    bool isTouchModeEnabled() const noexcept { return touchModeEnabled; }

    // Shared with MainComponent::resized().
    juce::StretchableLayoutManager verticalLayoutManager;
    std::array<int, 4> activeDockedSlots { -1, -1, -1, -1 };
    int activeDockedCount = 0;

    bool isSplitUserAdjusted() const noexcept { return splitUserAdjusted; }
    const std::array<double, 4>& getSplitWeightsRef() const noexcept { return splitWeights; }
    bool isSuppressingSaves() const noexcept { return suppressLayoutSaves; }
    void setSuppressLayoutSaves (bool shouldSuppress) noexcept { suppressLayoutSaves = shouldSuppress; }
    void clearSplitUserAdjusted() noexcept { splitUserAdjusted = false; }
    void resetSplitWeights() noexcept { splitWeights = { 0.30, 0.32, 0.19, 0.19 }; }

    // Splitter bars (the bar type is private to the controller's implementation).
    void setSplitterBarsVisible (bool visible);
    bool hasSplitterBar (int index) const noexcept;
    void setSplitterBarVisible (int index, bool visible);
    juce::Component* getSplitterBarComponent (int index) noexcept;

private:
    friend class MainComponent;

    class SplitterBar;

    MainComponent& owner;

    bool fullScreenActive = false;
    juce::Rectangle<int> preFullScreenBounds { 0, 0, 1280, 840 };
    int realFullScreenCallCount = 0;

    juce::File customLayoutFile;
    juce::File ownedSmokeLayoutDirectory;
    bool hasPersistedWindowBounds = false;
    juce::Rectangle<int> persistedWindowBounds { 0, 0, 1280, 840 };
    bool persistedWindowMaximized = false;
    int uiScalePercent = 100;
    bool touchModeEnabled = false;
    bool suppressLayoutSaves = false;

    bool splitUserAdjusted = false;
    std::array<double, 4> splitWeights { 0.30, 0.32, 0.19, 0.19 };
    std::array<std::unique_ptr<SplitterBar>, 3> splitterBars;

    std::array<std::unique_ptr<DetachablePanelWindow>, tcs::ui::LayoutState::numPanels> detachedWindows;
    std::array<juce::Rectangle<int>, tcs::ui::LayoutState::numPanels> detachedPanelBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LayoutController)
};
