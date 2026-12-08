#include "SplashScreenComponent.h"

// Splash screen implementation. See the header for the design: the timing
// policy is pure logic (tcs::splash::SplashTiming, headless-tested), this
// file is only painting, the timer, and the borderless window.

SplashScreenComponent::SplashScreenComponent (juce::String appNameIn, juce::String appVersionIn)
    : appName (std::move (appNameIn)), appVersion (std::move (appVersionIn)),
      startMs (juce::Time::getMillisecondCounter())
{
    setOpaque (true);
    startTimerHz (30);
}

SplashScreenComponent::~SplashScreenComponent()
{
    stopTimer();
}

std::uint32_t SplashScreenComponent::getElapsedMs() const noexcept
{
    // Unsigned subtraction is wrap-safe across the 49-day counter rollover.
    return juce::Time::getMillisecondCounter() - startMs;
}

bool SplashScreenComponent::shouldDismissNow() const noexcept
{
    return tcs::splash::SplashTiming::shouldDismiss (getElapsedMs(), initComplete);
}

void SplashScreenComponent::markInitComplete()
{
    initComplete = true;

    if (shouldDismissNow())
    {
        stopTimer();
        dismissSplashWindow();
    }
}

void SplashScreenComponent::timerCallback()
{
    if (shouldDismissNow())
    {
        stopTimer();
        dismissSplashWindow();
        return;
    }

    if (! tcs::splash::SplashTiming::isAnimating (getElapsedMs()))
    {
        // Motion cap reached and init not yet complete: freeze on a static
        // frame (still "Loading…" + version) instead of animating forever.
        stopTimer();
        repaint();
        return;
    }

    repaint();
}

void SplashScreenComponent::dismissSplashWindow()
{
    if (auto* window = findParentComponentOfClass<SplashScreenWindow>())
        window->setVisible (false);
}

float SplashScreenComponent::getShimmerPhase() const noexcept
{
    // One sweep every 1500 ms while animating; frozen at the motion-cap
    // value once the cap has elapsed, so the static frame is deterministic.
    const auto elapsed = tcs::splash::SplashTiming::isAnimating (getElapsedMs())
                             ? getElapsedMs()
                             : tcs::splash::ANIMATION_MOTION_CAP_MS;
    return static_cast<float> (elapsed % 1500) / 1500.0f;
}

void SplashScreenComponent::drawLogoMark (juce::Graphics&, juce::Rectangle<float>)
{
    // LOGO SEAM — intentionally empty: no logo art exists in the repo.
    // When a logo mark is designed, draw it in this area (dark-background
    // variant) and nowhere else.
}

void SplashScreenComponent::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    g.fillAll (juce::Colour (chassisColour));

    // Emerald top rule + bezel frame.
    g.setColour (juce::Colour (emeraldColour));
    g.fillRect (bounds.removeFromTop (3.0f));
    g.setColour (juce::Colour (panelEdgeColour));
    g.drawRect (getLocalBounds(), 1);

    // LOGO SEAM: reserved area above the wordmark (see drawLogoMark).
    drawLogoMark (g, juce::Rectangle<float> (0.0f, 28.0f, static_cast<float> (getWidth()), 72.0f));

    // Wordmark: README title, upper-cased. No logo image exists, so the
    // JUCE-drawn wordmark IS the splash identity for now.
    g.setColour (juce::Colour (labelColour));
    g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
    g.drawText ("TOXIC CREATIONZ STUDIO",
                juce::Rectangle<int> (0, 104, getWidth(), 36),
                juce::Justification::centred, false);

    // Subtitle: product name + version from the application strings
    // (JUCE_APPLICATION_NAME_STRING / JUCE_APPLICATION_VERSION_STRING) —
    // never hardcoded here.
    g.setColour (juce::Colour (mutedColour));
    g.setFont (juce::Font (juce::FontOptions (13.0f)));
    g.drawText (appName + "  v" + appVersion,
                juce::Rectangle<int> (0, 142, getWidth(), 20),
                juce::Justification::centred, false);

    // Status line: "Loading…" while animating AND on the frozen frame.
    g.setFont (juce::Font (juce::FontOptions (12.0f)));
    g.drawText ("Loading…",
                juce::Rectangle<int> (0, 196, getWidth(), 18),
                juce::Justification::centred, false);

    // Emerald progress shimmer: a band sweeping the track while animating,
    // frozen in place after the 5 s motion cap.
    const auto track = juce::Rectangle<float> (86.0f, 228.0f,
                                               static_cast<float> (getWidth()) - 172.0f, 6.0f);
    g.setColour (juce::Colour (bezelColour));
    g.fillRect (track);
    const float bandWidth = 90.0f;
    const float bandX = track.getX() + getShimmerPhase() * (track.getWidth() - bandWidth);
    g.setColour (juce::Colour (emeraldColour));
    g.fillRect (juce::Rectangle<float> (bandX, track.getY(), bandWidth, track.getHeight()));
}

//==============================================================================

SplashScreenWindow::SplashScreenWindow (juce::String appName, juce::String appVersion)
    : TopLevelWindow (appName + " — Loading", true)
{
    splash = new SplashScreenComponent (std::move (appName), std::move (appVersion));
    addAndMakeVisible (splash);

    centreWithSize (tcs::splash::SPLASH_WIDTH, tcs::splash::SPLASH_HEIGHT);
    setAlwaysOnTop (true);
    setDropShadowEnabled (true);
}

SplashScreenWindow::~SplashScreenWindow() = default;

void SplashScreenWindow::resized()
{
    if (splash != nullptr)
        splash->setBounds (getLocalBounds());
}

void SplashScreenWindow::notifyMainWindowReady()
{
    if (splash != nullptr)
        splash->markInitComplete();
}
