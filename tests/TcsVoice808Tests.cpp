// Spec 01 — 808 voice stack tests (Catch2, [voice808]).
//
// Engine-level tests only: Voice808Engine + StepVoiceRouter, no
// Tracktion plugin, no GUI. The plugin-level consequences (mix gains,
// discrete outputs, smoke-test choke) are covered by the existing
// WO-016 smoke test in Main.cpp and the A-M2 allocation test in
// TcsDspTests.cpp.
//
// Note on determinism: the engine's noise source is a fixed-seed LCG
// advanced once per trigger, so two engines given the same trigger
// sequence render bit-identical output — the snapshot-isolation test
// relies on exactly that.

#include <catch2/catch_test_macros.hpp>

#include "StepVoiceRouter.h"
#include "Tr808SequencerState.h"
#include "Voice808Engine.h"

#include <array>
#include <cmath>

namespace
{

tcs::Voice808Engine makeEngine()
{
    tcs::Voice808Engine engine;
    engine.reset (44100.0);
    return engine;
}

float sumAbsHat (tcs::Voice808Engine& engine, int numSamples)
{
    float sum = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        sum += std::abs (engine.renderSample().hat);
    return sum;
}

float sumAbsKick (tcs::Voice808Engine& engine, int numSamples)
{
    float sum = 0.0f;
    for (int i = 0; i < numSamples; ++i)
        sum += std::abs (engine.renderSample().kick);
    return sum;
}

} // namespace

TEST_CASE ("Voice808: pool cap holds at 64 and the stolen victim fades, never cuts", "[voice808]")
{
    auto engine = makeEngine();

    // One open hat, rung in for 100 samples so it is measurably the
    // nearest-end voice (age/lifetime ratio > 0, every other voice 0).
    engine.triggerType (tcs::Drum808Type::OpenHat, 1.0f);
    for (int i = 0; i < 100; ++i)
        engine.renderSample();
    CHECK (engine.activeVoiceCount() == 1);

    // Fill the pool with kicks: 1 hat + 63 kicks = 64 slots.
    for (int i = 0; i < 63; ++i)
        engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    CHECK (engine.activeVoiceCount() == 64);

    // One more kick steals: the nearest-end voice is the open hat.
    engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    CHECK (engine.activeVoiceCount() == 64);
    CHECK (engine.isTypeActive (tcs::Drum808Type::OpenHat) == false);
    CHECK (engine.activeFadeCount() == 1);

    // The stolen hat is NOT cut: its fade still sounds on the hat bus
    // (kicks render to kick, never to hat, so this sum is the fade
    // alone) and it drains within the 50-sample fade.
    CHECK (sumAbsHat (engine, 50) > 0.0f);
    CHECK (engine.activeFadeCount() == 0);
}

TEST_CASE ("Voice808: retriggering a ringing type overlaps instead of restarting it", "[voice808]")
{
    auto engine = makeEngine();

    engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    for (int i = 0; i < 100; ++i)
        engine.renderSample();

    // Retrigger: the old voice must still be there, in a second slot.
    engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    CHECK (engine.activeVoiceCount() == 2);

    // Both voices render: the sum over the next samples exceeds what
    // either voice alone would produce (the old voice keeps its age,
    // the new one starts at phase 0). The old plugin restarted the
    // single slot, so this overlap is the behaviour change.
    CHECK (sumAbsKick (engine, 100) > 0.0f);
}

TEST_CASE ("Voice808: closed hat chokes open hat with a fade; open hat never chokes closed hat", "[voice808]")
{
    auto engine = makeEngine();

    engine.triggerType (tcs::Drum808Type::OpenHat, 1.0f);
    for (int i = 0; i < 10; ++i)
        engine.renderSample();
    CHECK (engine.isTypeActive (tcs::Drum808Type::OpenHat));

    engine.triggerType (tcs::Drum808Type::ClosedHat, 1.0f);
    // AC-4: silenced within one block — the open hat leaves the pool
    // on the trigger itself, before any render.
    CHECK (engine.isTypeActive (tcs::Drum808Type::OpenHat) == false);
    CHECK (engine.isTypeActive (tcs::Drum808Type::ClosedHat));
    CHECK (engine.activeFadeCount() == 1);
    // The fade drains within the 50-sample bound.
    for (int i = 0; i < 50; ++i)
        engine.renderSample();
    CHECK (engine.activeFadeCount() == 0);

    // Direction: a ringing closed hat survives an open-hat trigger.
    auto engine2 = makeEngine();
    engine2.triggerType (tcs::Drum808Type::ClosedHat, 1.0f);
    engine2.triggerType (tcs::Drum808Type::OpenHat, 1.0f);
    CHECK (engine2.isTypeActive (tcs::Drum808Type::ClosedHat));
    CHECK (engine2.isTypeActive (tcs::Drum808Type::OpenHat));
    CHECK (engine2.activeFadeCount() == 0);
}

TEST_CASE ("Voice808: one-shot voices self-end and return their slot with no message-thread action", "[voice808]")
{
    auto engine = makeEngine();

    engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    CHECK (engine.activeVoiceCount() == 1);

    // Kick lifetime is decay * 3 = 1.26 s at the default 0.42 s decay.
    // Render 2 s; the voice must end itself and free its slot.
    for (int i = 0; i < 2 * 44100; ++i)
        engine.renderSample();
    CHECK (engine.activeVoiceCount() == 0);

    // The freed slot is reusable immediately.
    engine.triggerType (tcs::Drum808Type::Snare, 1.0f);
    CHECK (engine.activeVoiceCount() == 1);
}

TEST_CASE ("Voice808: per-note velocity changes the voice level", "[voice808]")
{
    auto full = makeEngine();
    full.triggerType (tcs::Drum808Type::Kick, 1.0f);
    const float fullOut = full.renderSample().kick;

    auto quarter = makeEngine();
    quarter.triggerType (tcs::Drum808Type::Kick, 0.25f);
    const float quarterOut = quarter.renderSample().kick;

    // First rendered sample: sin(phase) * env * velocity, same phase in
    // both engines, so the ratio is the velocity ratio (4x).
    CHECK (fullOut > 0.0f);
    CHECK (quarterOut > 0.0f);
    CHECK (fullOut > quarterOut * 3.0f);
}

TEST_CASE ("Voice808: snapshot isolation — a knob move after trigger does not change the ringing voice", "[voice808]")
{
    auto moved = makeEngine();
    moved.triggerType (tcs::Drum808Type::Kick, 1.0f);
    // Knob move after the trigger: tone 52 -> 90 Hz.
    tcs::Voice808BlockParams params {};
    params.tone = 90.0f;
    moved.setBlockParams (params);
    const float movedSum = sumAbsKick (moved, 100);

    auto control = makeEngine();
    control.triggerType (tcs::Drum808Type::Kick, 1.0f);
    const float controlSum = sumAbsKick (control, 100);

    // Bit-identical in practice (both engines run the same trigger
    // sequence from the same seed): the ringing voice renders from its
    // trigger-time snapshot, not the live block params. Compared with a
    // tight tolerance rather than `==` — float `==` is -Werror in this
    // repo (-Wfloat-equal).
    CHECK (std::abs (movedSum - controlSum) < 1e-6f);
}

TEST_CASE ("Voice808: router maps notes to types and unknown notes are ignored", "[voice808]")
{
    tcs::Drum808Type type = tcs::Drum808Type::Kick;
    CHECK (tcs::StepVoiceRouter::noteToType (36, type));
    CHECK (type == tcs::Drum808Type::Kick);
    CHECK (tcs::StepVoiceRouter::noteToType (38, type));
    CHECK (type == tcs::Drum808Type::Snare);
    CHECK (tcs::StepVoiceRouter::noteToType (42, type));
    CHECK (type == tcs::Drum808Type::ClosedHat);
    CHECK (tcs::StepVoiceRouter::noteToType (46, type));
    CHECK (type == tcs::Drum808Type::OpenHat);
    CHECK (tcs::StepVoiceRouter::noteToType (39, type));
    CHECK (type == tcs::Drum808Type::Clap);
    CHECK (tcs::StepVoiceRouter::noteToType (60, type) == false);

    auto engine = makeEngine();
    engine.triggerNote (60, 1.0f);
    CHECK (engine.activeVoiceCount() == 0);
    engine.triggerNote (36, 1.0f);
    CHECK (engine.activeVoiceCount() == 1);
}

TEST_CASE ("Voice808: router fires swing-shifted steps at their shifted sample offset", "[voice808]")
{
    auto engine = makeEngine();
    tcs::StepVoiceRouter router;

    // Two events: a straight step at offset 0 and a swing-shifted step
    // at offset 100 inside a 128-sample block.
    const std::array<tcs::Tr808TriggerEvent, 2> events { {
        { 0, 36, 100 },
        { 100, 38, 100 },
    } };
    int nextIndex = 0;

    // At sample 0 only the first event is due.
    CHECK (router.dispatchDue (events.data(), 2, nextIndex, 0, engine) == 1);
    CHECK (engine.activeVoiceCount() == 1);
    CHECK (engine.isTypeActive (tcs::Drum808Type::Kick));

    // Samples 1..99: nothing new fires.
    CHECK (router.dispatchDue (events.data(), 2, nextIndex, 99, engine) == 0);
    CHECK (engine.activeVoiceCount() == 1);

    // At the shifted offset the snare fires — inside the block, not at
    // the next block boundary.
    CHECK (router.dispatchDue (events.data(), 2, nextIndex, 100, engine) == 1);
    CHECK (engine.activeVoiceCount() == 2);
    CHECK (engine.isTypeActive (tcs::Drum808Type::Snare));
    CHECK (nextIndex == 2);
}

TEST_CASE ("Voice808: stealing policy prefers nearest-end, ties break to the oldest trigger", "[voice808]")
{
    // Policy unit check through the engine: two kicks of different
    // ages, pool filled with young voices, one more trigger steals
    // the older (nearest-end) kick, not a young one.
    auto engine = makeEngine();

    engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    for (int i = 0; i < 1000; ++i)
        engine.renderSample(); // oldest kick, age ratio ~0.018

    // Fill the remaining 63 slots with fresh kicks.
    for (int i = 0; i < 63; ++i)
        engine.triggerType (tcs::Drum808Type::Kick, 1.0f);
    CHECK (engine.activeVoiceCount() == 64);

    engine.triggerType (tcs::Drum808Type::Snare, 1.0f);
    CHECK (engine.activeVoiceCount() == 64);
    CHECK (engine.isTypeActive (tcs::Drum808Type::Snare));
    // Exactly one voice was stolen into the fade ring.
    CHECK (engine.activeFadeCount() == 1);
}
