// Spec 01 — 808 voice stack: Voice808Engine implementation.
//
// Pool + stealing + choke-fade + per-note snapshots. No allocation, no
// strings, no locks on this path: every container is a fixed member
// array, every copy is a plain struct copy.

#include "Voice808Engine.h"

#include "StepVoiceRouter.h"

#include <algorithm>

namespace tcs
{

void Voice808Engine::reset (double sampleRate_) noexcept
{
    sampleRate = std::max (8000.0, sampleRate_);
    sampleInc = static_cast<float> (1.0 / sampleRate);
    pool.reset();
    fadeRing = {};
    blockParams = Voice808BlockParams {};
    rngSeed = 0x9e3779b9u;
    nextFadeOrder = 1;
}

Voice808Snapshot Voice808Engine::snapshotForType (Drum808Type type, float velocity) const noexcept
{
    // Per-type render parameters, copied from the plugin's old per-block
    // values at trigger time (Surge local-copy shape). A knob move after
    // the trigger cannot change this voice.
    const float tone = blockParams.tone;
    const float kDec = blockParams.kickDecay;
    const float hDec = blockParams.hatDecay;

    Voice808Snapshot snap {};
    snap.velocity = velocity;
    snap.snappy = blockParams.snappy;

    switch (type)
    {
        case Drum808Type::Kick:     snap.startHz = tone * 3.2f; snap.endHz = tone;        snap.decaySec = kDec;        break;
        case Drum808Type::LowTom:   snap.startHz = tone * 2.4f; snap.endHz = tone * 1.30f; snap.decaySec = kDec * 0.70f; break;
        case Drum808Type::MidTom:   snap.startHz = tone * 3.0f; snap.endHz = tone * 1.65f; snap.decaySec = kDec * 0.55f; break;
        case Drum808Type::HighTom:  snap.startHz = tone * 3.6f; snap.endHz = tone * 2.05f; snap.decaySec = kDec * 0.45f; break;
        case Drum808Type::Rim:      snap.startHz = tone * 38.0f; snap.endHz = tone * 26.0f; snap.decaySec = 0.035f;      break;
        case Drum808Type::Snare:    snap.decaySec = 0.42f; break;
        case Drum808Type::Clap:     snap.decaySec = 0.08f; break;
        case Drum808Type::ClosedHat: snap.decaySec = hDec;        break;
        case Drum808Type::OpenHat:  snap.decaySec = hDec * 3.0f;  break;
    }

    return snap;
}

void Voice808Engine::triggerNote (int midiNote, float velocity) noexcept
{
    Drum808Type type = Drum808Type::Kick;
    if (! StepVoiceRouter::noteToType (midiNote, type))
        return;
    triggerType (type, velocity);
}

void Voice808Engine::triggerType (Drum808Type type, float velocity) noexcept
{
    if (velocity <= 0.0f)
    {
        // Zero-velocity trigger: silence ringing voices of this type
        // without allocating a slot (the plugin's old behaviour was a
        // reset-to-inactive of the type's single slot).
        for (auto& slot : pool.slots)
        {
            if (slot.occupied && slot.voice.type == type)
            {
                slot.occupied = false;
                slot.voice = DrumVoice {};
            }
        }
        return;
    }

    // Directional choke: closed hat fades a ringing open hat. Open hat
    // never chokes closed hat.
    if (type == Drum808Type::ClosedHat)
        chokeOpenHat();

    int slotIndex = pool.findFreeSlot();

    if (slotIndex < 0)
    {
        // Pool full: pick a victim per policy, fade it out, reuse its
        // slot in place (Surge placement-new shape, no allocation).
        VoiceStealCandidate candidates[Voice808Pool::kPoolSize] {};
        int numCandidates = 0;
        for (int i = 0; i < Voice808Pool::kPoolSize; ++i)
        {
            const auto& slot = pool.slots[static_cast<std::size_t> (i)];
            if (! slot.occupied)
                continue;
            candidates[static_cast<std::size_t> (numCandidates)] = {
                slot.voice.ageLifetimeRatio(), slot.triggerOrder, i
            };
            ++numCandidates;
        }

        slotIndex = VoiceStealingPolicy::pickVictim (candidates, numCandidates);
        if (slotIndex < 0)
            return; // unreachable while the pool is full, but never crash

        movePoolSlotToFadeRing (slotIndex);
    }

    auto& slot = pool.slots[static_cast<std::size_t> (slotIndex)];
    rngSeed = rngSeed * 1664525u + 1013904223u;
    slot.voice.reset (type, snapshotForType (type, velocity), rngSeed);
    slot.occupied = slot.voice.isActive();
    slot.triggerOrder = pool.nextTriggerOrder++;
}

void Voice808Engine::chokeOpenHat() noexcept
{
    for (int i = 0; i < Voice808Pool::kPoolSize; ++i)
    {
        const auto& slot = pool.slots[static_cast<std::size_t> (i)];
        if (slot.occupied && slot.voice.type == Drum808Type::OpenHat && slot.voice.isActive())
            movePoolSlotToFadeRing (i);
    }
}

void Voice808Engine::movePoolSlotToFadeRing (int poolSlot) noexcept
{
    const auto& source = pool.slots[static_cast<std::size_t> (poolSlot)];
    if (! source.occupied)
        return;

    // Find a free fade slot; if the ring is full, drop the oldest fade
    // (smallest fadeOrder) — its fade is cut short. This is the only
    // cut left in the engine.
    int fadeIndex = -1;
    for (int i = 0; i < kFadeRingSize; ++i)
    {
        if (! fadeRing[static_cast<std::size_t> (i)].occupied)
        {
            fadeIndex = i;
            break;
        }
    }
    if (fadeIndex < 0)
    {
        fadeIndex = 0;
        for (int i = 1; i < kFadeRingSize; ++i)
        {
            if (fadeRing[static_cast<std::size_t> (i)].fadeOrder
                < fadeRing[static_cast<std::size_t> (fadeIndex)].fadeOrder)
                fadeIndex = i;
        }
    }

    auto& fade = fadeRing[static_cast<std::size_t> (fadeIndex)];
    fade.voice = source.voice; // copy DSP state + snapshot
    fade.voice.state = Voice808State::Released;
    fade.occupied = fade.voice.isActive();
    fade.fadePos = 0;
    fade.fadeOrder = nextFadeOrder++;

    pool.slots[static_cast<std::size_t> (poolSlot)].occupied = false;
    pool.slots[static_cast<std::size_t> (poolSlot)].voice = DrumVoice {};
}

void Voice808Engine::addToOutputs (Voice808Outputs& out, Drum808Type type, float sample) const noexcept
{
    switch (type)
    {
        case Drum808Type::Kick:      out.kick += sample; break;
        case Drum808Type::Snare:     out.snare += sample; break;
        case Drum808Type::ClosedHat:
        case Drum808Type::OpenHat:   out.hat += sample; break;
        case Drum808Type::LowTom:    out.lowTom += sample; break;
        case Drum808Type::MidTom:    out.midTom += sample; break;
        case Drum808Type::HighTom:   out.highTom += sample; break;
        case Drum808Type::Rim:       out.rim += sample; break;
        case Drum808Type::Clap:      out.clap += sample; break;
    }
}

Voice808Outputs Voice808Engine::renderSample() noexcept
{
    Voice808Outputs out {};

    for (auto& slot : pool.slots)
    {
        if (! slot.occupied)
            continue;
        const float sample = slot.voice.renderSample (sampleInc);
        // The sample that ends the voice is still mixed (the plugin's
        // old render calls wrote their output before advance() deactivated
        // the voice); the slot is freed only after it.
        const Drum808Type type = slot.voice.type;
        addToOutputs (out, type, sample);
        if (! slot.voice.isActive())
        {
            // One-shot self-end: the slot returns to the free set with
            // no message-thread action.
            slot.occupied = false;
            slot.voice = DrumVoice {};
        }
    }

    for (auto& fade : fadeRing)
    {
        if (! fade.occupied)
            continue;
        // Linear 50-sample fast fade (Bespoke shape): gain 1.0 on the
        // first faded sample, 0.0 after the 50th.
        const float gain = 1.0f - (static_cast<float> (fade.fadePos)
                                   / static_cast<float> (kFadeSamples));
        const float sample = fade.voice.renderSample (sampleInc) * gain;
        const Drum808Type type = fade.voice.type;
        addToOutputs (out, type, sample);
        ++fade.fadePos;
        if (fade.fadePos >= kFadeSamples || ! fade.voice.isActive())
        {
            fade.occupied = false;
            fade.voice = DrumVoice {};
        }
    }

    return out;
}

int Voice808Engine::activeFadeCount() const noexcept
{
    int count = 0;
    for (const auto& fade : fadeRing)
        if (fade.occupied)
            ++count;
    return count;
}

} // namespace tcs
