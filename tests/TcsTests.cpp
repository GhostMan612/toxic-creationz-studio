// Seeded Catch2 tests + A-M1 suspend-protocol tests + ghost.ask down-Ollama
// test (recon-6 batch B-TESTS-A: QA-B C-06, QA-E A-03/A-04, QA-O C-02).
//
// Headless only: no GUI, no Documents folder, no session file. The only
// network touch in this file is the ghost.ask test, which connects to
// 127.0.0.1:11450 (loopback) and asserts it fails fast when nothing
// listens there — never the internet, never a 63 s sleep.

#include <catch2/catch_test_macros.hpp>

#include <tracktion_engine/tracktion_engine.h>

#include "GhostBrain.h"
#include "GhostKnowledge.h"
#include "HardwareRackPlugins.h"
#include "MusicTheoryEngine.h"
#include "RpgSoundboardPlugin.h"
#include "SfxForgeEngine.h"
#include "SplashScreenComponent.h"
#include "TcsTestSupport.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <numeric>
#include <thread>

//==============================================================================
// QA-B C-06 seeded tests: smoke-covered header-only logic, now under Catch2.
//==============================================================================

TEST_CASE ("MusicTheoryEngine::parseKey maps enharmonic pairs to the same pitch class", "[theory]")
{
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("C#") == 1);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("Db") == 1);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("D#") == 3);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("Eb") == 3);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("F#") == 6);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("Gb") == 6);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("G#") == 8);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("Ab") == 8);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("A#") == 10);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("Bb") == 10);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("C") == 0);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("D") == 2);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("B") == 11);
    // Unknown keys fall through to C, and input is trimmed + lower-cased.
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("H") == 0);
    CHECK (tcs::theory::MusicTheoryEngine::parseKey ("  db  ") == 1);
}

TEST_CASE ("MusicTheoryEngine::generateEuclideanPattern has the right length and pulse count", "[theory]")
{
    const auto p16 = tcs::theory::MusicTheoryEngine::generateEuclideanPattern (16, 4, 0);
    CHECK (p16.size() == 16u);
    CHECK (std::accumulate (p16.begin(), p16.end(), 0) == 4);

    const auto p8 = tcs::theory::MusicTheoryEngine::generateEuclideanPattern (8, 3, 2);
    CHECK (p8.size() == 8u);
    CHECK (std::accumulate (p8.begin(), p8.end(), 0) == 3);

    const auto pEmpty = tcs::theory::MusicTheoryEngine::generateEuclideanPattern (16, 0, 0);
    CHECK (pEmpty.size() == 16u);
    CHECK (std::accumulate (pEmpty.begin(), pEmpty.end(), 0) == 0);

    const auto pFull = tcs::theory::MusicTheoryEngine::generateEuclideanPattern (7, 7, 0);
    CHECK (std::accumulate (pFull.begin(), pFull.end(), 0) == 7);

    // Rotation moves the single pulse: (8, 1, 0) pulses on the last step,
    // rotated by 1 it lands on the first.
    const auto pRot = tcs::theory::MusicTheoryEngine::generateEuclideanPattern (8, 1, 1);
    CHECK (pRot[0] == 1);
    CHECK (std::accumulate (pRot.begin(), pRot.end(), 0) == 1);
}

TEST_CASE ("RpgSoundboardPlugin::parseBiome maps literal names to indices", "[soundboard]")
{
    CHECK (RpgSoundboardPlugin::parseBiome ("drowned_stars") == 0);
    CHECK (RpgSoundboardPlugin::parseBiome ("rainy_tavern") == 1);
    CHECK (RpgSoundboardPlugin::parseBiome ("haunted_crypt") == 2);
    CHECK (RpgSoundboardPlugin::parseBiome ("stormy_sea") == 3);
    CHECK (RpgSoundboardPlugin::parseBiome ("ancient_forest") == 4);
    CHECK (RpgSoundboardPlugin::parseBiome ("boss_altar") == 5);
    CHECK (RpgSoundboardPlugin::parseBiome ("Boss_Altar") == 5);
    CHECK (RpgSoundboardPlugin::parseBiome ("not_a_biome") == 0);
}

TEST_CASE ("SfxForgeEngine::renderSfx is deterministic for the same seed", "[sfx]")
{
    const tcs::game::SfxRenderParams params { 0.5, 42, -1.0, false, "concrete" };
    const auto first = tcs::game::SfxForgeEngine::renderSfx (tcs::game::SfxCategory::uiClick, params);
    const auto second = tcs::game::SfxForgeEngine::renderSfx (tcs::game::SfxCategory::uiClick, params);

    REQUIRE (first.getNumSamples() == second.getNumSamples());
    REQUIRE (first.getNumChannels() == second.getNumChannels());
    bool identical = true;
    for (int i = 0; i < first.getNumSamples(); ++i)
    {
        if (std::bit_cast<std::uint32_t> (first.getSample (0, i))
            != std::bit_cast<std::uint32_t> (second.getSample (0, i)))
        {
            identical = false;
            break;
        }
    }
    CHECK (identical);

    // The test is not vacuous: a different seed renders different audio.
    const tcs::game::SfxRenderParams otherParams { 0.5, 7, -1.0, false, "concrete" };
    const auto other = tcs::game::SfxForgeEngine::renderSfx (tcs::game::SfxCategory::uiClick, otherParams);
    bool differs = false;
    for (int i = 0; i < first.getNumSamples(); ++i)
    {
        if (std::bit_cast<std::uint32_t> (first.getSample (0, i))
            != std::bit_cast<std::uint32_t> (other.getSample (0, i)))
        {
            differs = true;
            break;
        }
    }
    CHECK (differs);
}

TEST_CASE ("GhostKnowledge::topSectionIds ranks the right section first (Recall@1)", "[ghost]")
{
    // Three queries, each with one unambiguous top section.
    const auto record = GhostKnowledge::topSectionIds ("record arm take", 2);
    REQUIRE (record.size() >= 1);
    CHECK (record[0] == "record-arming");

    const auto mixer = GhostKnowledge::topSectionIds ("mixer fader balance lufs", 2);
    REQUIRE (mixer.size() >= 1);
    CHECK (mixer[0] == "mixer-eq-meters");

    const auto game = GhostKnowledge::topSectionIds ("game sfx forge godot", 2);
    REQUIRE (game.size() >= 1);
    CHECK (game[0] == "game-audio-forge");
}

//==============================================================================
// QA-E A-03/A-04: the A-M1 suspend protocol under two threads.
//
// The real SampleEditSuspension and its atomics are PRIVATE to
// VintageSamplerPlugin, so no test can construct the guard or read the
// counter directly. The first test below drives the REAL protocol through
// the public API (resetToStarterStab() swaps the live buffer under a
// SampleEditSuspension while a render thread is running). The ordering
// invariant itself — flag store BEFORE counter capture — is exercised on a
// deterministic instrumented replica of the handshake, because only a
// replica lets the test control the exact interleaving.
//==============================================================================

namespace
{

// Verbatim copy of the wait loop inside
// VintageSamplerPlugin::SampleEditSuspension (HardwareRackPlugins.h): the
// caller has already stored the flag and captured `observed`.
void suspensionWaitLoop (const std::atomic<std::uint64_t>& counter, std::uint64_t observed)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds (100);
    while (counter.load (std::memory_order_acquire) == observed
           && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
    }
}

// Deterministic stand-in for one render block's half of the handshake,
// mirroring applyToBuffer's order: count FIRST, then honour the flag. The
// test gates the block's start and finish so the interleaving with the
// message thread is exact, not timing-dependent.
struct InstrumentedBlock
{
    std::atomic<bool> suspended { false };
    std::atomic<std::uint64_t> counter { 0 };
    std::atomic<bool> startGate { false };
    std::atomic<bool> started { false };
    std::atomic<bool> releaseGate { false };
    std::atomic<bool> finished { false };

    void renderOneBlock()
    {
        while (! startGate.load (std::memory_order_acquire))
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        counter.fetch_add (1, std::memory_order_acq_rel);
        started.store (true, std::memory_order_release);
        while (! releaseGate.load (std::memory_order_acquire))
            std::this_thread::sleep_for (std::chrono::milliseconds (1));
        finished.store (true, std::memory_order_release);
    }
};

void waitFor (const std::atomic<bool>& flag)
{
    while (! flag.load (std::memory_order_acquire))
        std::this_thread::sleep_for (std::chrono::milliseconds (1));
}

} // namespace

TEST_CASE ("A-M1 suspend: buffer swaps under a live render thread are bounded and audio resumes", "[suspend][a-m1]")
{
    tcs::test::HeadlessTestEdit fixture;
    auto* sampler = dynamic_cast<VintageSamplerPlugin*> (
        fixture.createPlugin (VintageSamplerPlugin::xmlTypeName).get());
    REQUIRE (sampler != nullptr);

    sampler->initialise (te::PluginInitialisationInfo {
        tracktion::TimePosition::fromSeconds (0.0), 44100.0, 128 });
    sampler->resetToStarterStab(); // in-memory synthesis, no file
    REQUIRE (sampler->getSampleBufferForPreview().getNumSamples()
             == static_cast<int> (0.65 * 44100.0));

    juce::AudioBuffer<float> buffer (2, 128);
    buffer.clear();
    te::MidiMessageArray midi;
    std::atomic<bool> stopRender { false };
    std::thread renderThread ([&]
    {
        while (! stopRender.load (std::memory_order_acquire))
        {
            sampler->applyToBuffer (te::PluginRenderContext (
                &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));
        }
    });

    // Message thread: swap the live buffer five times under the real
    // suspension (each resetToStarterStab() rebuilds the stab and swaps it
    // under a SampleEditSuspension). Each swap must complete well inside
    // the ~100 ms bounded wait — A-04's < 500 ms wall budget.
    for (int i = 0; i < 5; ++i)
    {
        const auto start = std::chrono::steady_clock::now();
        sampler->resetToStarterStab();
        CHECK (std::chrono::steady_clock::now() - start < std::chrono::milliseconds (500));
    }

    stopRender.store (true, std::memory_order_release);
    renderThread.join();

    // A-04: after the swaps the flag is clear (the suspension's destructor
    // always clears it) and the next render is non-silent.
    sampler->triggerAudition (60);
    buffer.clear();
    sampler->applyToBuffer (te::PluginRenderContext (
        &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));
    CHECK (buffer.getRMSLevel (0, 0, 128) > 1e-3f);

    sampler->deinitialise();
}

TEST_CASE ("A-M1 ordering: flag-then-capture does not exit early while a block is in flight", "[suspend]")
{
    InstrumentedBlock block;
    std::thread render ([&] { block.renderOneBlock(); });

    // The block increments first, then holds: its increment predates the
    // capture below, so the wait must run out the full ~100 ms timeout
    // instead of exiting early.
    block.startGate.store (true, std::memory_order_release);
    waitFor (block.started);

    // CORRECT order (SampleEditSuspension): flag first, then capture.
    block.suspended.store (true, std::memory_order_release);
    const auto observed = block.counter.load (std::memory_order_acquire);

    const auto start = std::chrono::steady_clock::now();
    suspensionWaitLoop (block.counter, observed);
    const auto elapsed = std::chrono::steady_clock::now() - start;

    CHECK (elapsed >= std::chrono::milliseconds (50));
    CHECK (elapsed < std::chrono::milliseconds (500));

    block.suspended.store (false, std::memory_order_release);
    block.releaseGate.store (true, std::memory_order_release);
    render.join();
}

TEST_CASE ("A-M1 sabotage: capture-before-flag exits while a block is still rendering", "[!shouldfail][suspend]")
{
    // Negative control for the ordering invariant. This test MUST fail: it
    // proves the harness can detect the swapped order. If it ever passes,
    // either the wait loop or the test orchestration regressed — do not
    // "fix" it by changing the order back; the correct-order case above is
    // the passing counterpart.
    InstrumentedBlock block;
    std::thread render ([&] { block.renderOneBlock(); });

    // SABOTAGED order: capture the counter BEFORE the flag is set — and
    // before the block increments.
    const auto observed = block.counter.load (std::memory_order_acquire);
    block.startGate.store (true, std::memory_order_release);
    waitFor (block.started); // counter is now 1; the block is still rendering

    block.suspended.store (true, std::memory_order_release);

    const auto start = std::chrono::steady_clock::now();
    suspensionWaitLoop (block.counter, observed); // 1 != 0: exits at once
    const auto elapsed = std::chrono::steady_clock::now() - start;

    // The hazard, documented: the wait exited while a pre-suspend block
    // was still reading the sample buffer.
    CHECK (block.finished.load (std::memory_order_acquire) == false);
    // ... so the wait must NOT have completed in bounded time. It did.
    CHECK (elapsed >= std::chrono::milliseconds (50));

    block.suspended.store (false, std::memory_order_release);
    block.releaseGate.store (true, std::memory_order_release);
    render.join();
}

//==============================================================================
// QA-O C-02 (down-Ollama half): ghost.ask fails fast when Ollama is down.
//
// DEPENDENCY: the TIMEOUT CODE CHANGE (adding ghost.ask to the 30 s list in
// DawIpcServer.cpp:405-428) is owned by another batch and has NOT landed
// here — this test covers only the askSync fast-fail half, at the
// GhostBrain level, not the RPC-handler wait. When Ollama is down,
// attemptLlm() fails on connect (2 attempts x 1.5 s connect timeout, and
// a refused loopback connect returns at once), so this must return in
// seconds — never the ~63 s worst case, and never via a sleep. Assumes
// nothing listens on 127.0.0.1:11450; a developer running Ollama locally
// will see this fail, correctly for its name.
//==============================================================================

TEST_CASE ("ghost.ask fails fast when Ollama is down", "[ghost]")
{
    GhostBrain::setHeadless (false);
    GhostBrain brain;

    const auto start = std::chrono::steady_clock::now();
    const auto reply = brain.askSync ("How do I record my first take?", "test prompt", true);
    const auto elapsed = std::chrono::steady_clock::now() - start;

    CHECK_FALSE (reply.fromOllama);
    CHECK (reply.text.startsWith ("Ollama is down"));
    CHECK (elapsed < std::chrono::seconds (10));
}

//==============================================================================
// Splash-screen timing policy (tcs::splash::SplashTiming): pure logic, no
// windows — the GUI half (paint / window) is verified by CI compile +
// laptop cold-start, never by a headless test.
//==============================================================================

TEST_CASE ("SplashTiming: no dismiss before minimum display even if init completes instantly", "[splash]")
{
    using tcs::splash::SplashTiming;
    CHECK_FALSE (SplashTiming::shouldDismiss (0, true));
    CHECK_FALSE (SplashTiming::shouldDismiss (tcs::splash::MINIMUM_DISPLAY_MS - 1, true));
}

TEST_CASE ("SplashTiming: dismiss at/after minimum once init completes", "[splash]")
{
    using tcs::splash::SplashTiming;
    CHECK (SplashTiming::shouldDismiss (tcs::splash::MINIMUM_DISPLAY_MS, true));
    CHECK (SplashTiming::shouldDismiss (tcs::splash::MINIMUM_DISPLAY_MS + 5000, true));
    // And never before init completes, however long the splash has shown.
    CHECK_FALSE (SplashTiming::shouldDismiss (tcs::splash::MINIMUM_DISPLAY_MS + 60000, false));
}

TEST_CASE ("SplashTiming: animation frozen (not animating) after the 5 s motion cap", "[splash]")
{
    using tcs::splash::SplashTiming;
    CHECK (SplashTiming::isAnimating (0));
    CHECK (SplashTiming::isAnimating (tcs::splash::ANIMATION_MOTION_CAP_MS - 1));
    CHECK_FALSE (SplashTiming::isAnimating (tcs::splash::ANIMATION_MOTION_CAP_MS));
    CHECK_FALSE (SplashTiming::isAnimating (tcs::splash::ANIMATION_MOTION_CAP_MS + 60000));
}

TEST_CASE ("SplashTiming: init completing late still dismisses immediately", "[splash]")
{
    using tcs::splash::SplashTiming;
    // Init finishing after both the minimum display and the motion cap:
    // the splash must go at once, not wait for anything else.
    CHECK (SplashTiming::shouldDismiss (tcs::splash::ANIMATION_MOTION_CAP_MS + 30000, true));
    CHECK_FALSE (SplashTiming::isAnimating (tcs::splash::ANIMATION_MOTION_CAP_MS + 30000));
}
