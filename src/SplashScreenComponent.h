#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstdint>

//==============================================================================
// JUCE startup splash screen (HuntingDog P6 template, JUCE equivalent).
//
// Problem it fixes: AIDAWApplication::initialise() used to construct
// MainWindow (and with it MainComponent, which does WASAPI init, plugin
// registration, loadCachedPlugins(), riff-pack provisioning and the IPC
// bind, all on the message thread) before any window existed, so launch
// showed nothing until all of that finished. The splash window is created
// and shown FIRST, the heavy MainWindow construction is deferred 50 ms so
// the splash paints one frame, and the splash stays up until the main
// window is ready.
//
// Dark-only: this app has no light theme (StudioLookAndFeel is dark
// chassis / emerald throughout), so the splash is dark-only by design.
// Colours below are copied from src/StudioLookAndFeel.h, not invented.
//
// NO LOGO ART EXISTS in this repo (no image assets outside third_party,
// no BinaryData). The splash is a JUCE-drawn wordmark only. The logo seam
// is SplashScreenComponent::drawLogoMark(): today it draws nothing; when
// a logo mark is designed (see the logo design task in the PR body), the
// art is drawn there and nothing else changes.
//
// Timing policy (tcs::splash::SplashTiming) is pure logic — no GUI deps
// beyond <cstdint> — so it is unit-tested headlessly in tests/TcsTests.cpp:
//   * MINIMUM_DISPLAY_MS (700): the splash never flashes away; it only
//     dismisses once init is complete AND 700 ms have elapsed.
//   * ANIMATION_MOTION_CAP_MS (5000): after 5 s the shimmer freezes to a
//     static frame (still showing "Loading…" + version). The animation
//     never runs indefinitely.
//   * The splash WINDOW lives until the main window is ready: it cannot
//     dismiss earlier without showing a blank window, so dismissal is
//     gated on init completion, not just on the clock.
//==============================================================================

namespace tcs::splash
{

// Minimum time the splash stays visible, even if init finishes instantly.
inline constexpr std::uint32_t MINIMUM_DISPLAY_MS = 700;

// After this long the shimmer freezes to a static frame; the splash itself
// stays up (with "Loading…" + version) until init completes.
inline constexpr std::uint32_t ANIMATION_MOTION_CAP_MS = 5000;

// Splash window size in pixels.
inline constexpr int SPLASH_WIDTH = 520;
inline constexpr int SPLASH_HEIGHT = 300;

// Headless-testable timing policy: dismiss/animate as a pure function of
// (elapsedMs, initComplete). No GUI, no clock, no state.
struct SplashTiming
{
    static constexpr bool shouldDismiss (std::uint32_t elapsedMs, bool initComplete) noexcept
    {
        return initComplete && elapsedMs >= MINIMUM_DISPLAY_MS;
    }

    static constexpr bool isAnimating (std::uint32_t elapsedMs) noexcept
    {
        return elapsedMs < ANIMATION_MOTION_CAP_MS;
    }
};

} // namespace tcs::splash

//==============================================================================
// The painted splash content: chassis-dark background, JUCE-drawn wordmark
// "TOXIC CREATIONZ STUDIO" (README title), subtitle "<app name> v<version>"
// from the strings passed in (AIDAWApplication passes
// JUCE_APPLICATION_NAME_STRING / JUCE_APPLICATION_VERSION_STRING, so the
// version is never hardcoded here), emerald progress shimmer on a timer.
//==============================================================================
class SplashScreenComponent : public juce::Component,
                              private juce::Timer
{
public:
    SplashScreenComponent (juce::String appName, juce::String appVersion);
    ~SplashScreenComponent() override;

    // Called by the application once the main window is constructed and
    // visible. Dismisses immediately if the minimum display has elapsed;
    // otherwise the timer dismisses as soon as it has.
    void markInitComplete();

    bool isInitComplete() const noexcept { return initComplete; }
    std::uint32_t getElapsedMs() const noexcept;
    bool shouldDismissNow() const noexcept;

    void paint (juce::Graphics& g) override;

private:
    void timerCallback() override;

    // Hides the splash window that owns this component. Hides, never
    // deletes: deleting the window from inside its own timer callback
    // would destroy this component mid-callback. The application frees
    // the window after dismissal (and in shutdown() as a backstop).
    void dismissSplashWindow();

    // LOGO SEAM: reserved logo-mark area, drawn above the wordmark.
    // Today this draws nothing — no logo art exists in the repo. When a
    // logo mark is designed, draw it here (dark-background variant) and
    // nowhere else; the wordmark/subtitle layout already leaves room.
    void drawLogoMark (juce::Graphics& g, juce::Rectangle<float> area);

    // Shimmer phase in [0, 1): sweeps while animating, frozen at the
    // motion-cap value once ANIMATION_MOTION_CAP_MS has elapsed.
    float getShimmerPhase() const noexcept;

    // StudioLookAndFeel palette (src/StudioLookAndFeel.h).
    static constexpr juce::uint32 chassisColour = 0xff111317;
    static constexpr juce::uint32 bezelColour   = 0xff1a1e24;
    static constexpr juce::uint32 panelEdgeColour = 0xff2b313c;
    static constexpr juce::uint32 emeraldColour = 0xff2dff8f;
    static constexpr juce::uint32 labelColour   = 0xffe6edf3;
    static constexpr juce::uint32 mutedColour   = 0xff8b949e;

    juce::String appName;
    juce::String appVersion;
    std::uint32_t startMs = 0;
    bool initComplete = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SplashScreenComponent)
};

//==============================================================================
// Borderless top-level splash window (TopLevelWindow, not DocumentWindow:
// a DocumentWindow would draw a JUCE title bar in the default — light —
// LookAndFeel before MainComponent installs StudioLookAndFeel, and this
// splash has no title bar, no buttons and no resize handle by design).
// Centred, 520x300, non-resizable, always-on-top while shown.
//==============================================================================
class SplashScreenWindow : public juce::TopLevelWindow
{
public:
    SplashScreenWindow (juce::String appName, juce::String appVersion);
    ~SplashScreenWindow() override;

    // Called by the application once the main window is constructed and
    // visible. Marks init complete on the content component, which then
    // dismisses per the timing policy (immediately if the minimum display
    // has elapsed, otherwise when it has).
    void notifyMainWindowReady();

    SplashScreenComponent* getSplashComponent() const noexcept { return splash; }

private:
    void resized() override;

    // Owned by this window (added as a child, not content-owned:
    // TopLevelWindow has no setContentOwned).
    SplashScreenComponent* splash = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SplashScreenWindow)
};
