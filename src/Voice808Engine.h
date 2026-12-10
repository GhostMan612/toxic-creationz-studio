#pragma once

// Spec 01 — 808 voice stack: the voice engine.
//
// Owns the fixed 64-slot pool (Voice808Pool) + an 8-slot fade ring
// (Bespoke 50-sample-fade shape, linear fade, fixed array, no
// allocation). Owns no UI, no Tracktion/JUCE GUI types: juce_core +
// std only, so it compiles in tcs_core and tcs_core_isolation — the
// plugin shell (Tr808DrumPlugin) does the Tracktion bridging.
//
// Per-block flow (plugin): setBlockParams() once per block with the
// clamped knob values (plain struct, copied, no allocation), then one
// triggerNote() per event and one renderSample() per sample.
// renderSample() returns per-type outputs (kick/snare/hat/lowTom/
// midTom/highTom/rim/clap); the plugin keeps its exact channel mixing,
// CV accent and 5 discrete outputs on top of these.
//
// Steal path: no free pool slot -> the policy picks a victim -> the
// victim's DSP state + snapshot are copied into a free fade-ring slot
// (if the fade ring is full, the oldest fade slot is dropped — the
// fade it was carrying is cut short, recorded here because it is the
// only cut left in the engine) -> the victim's pool slot is reused
// immediately for the new voice. No `new`, no container growth, no
// strings, no locks anywhere in the engine.
//
// Choke (Hydrogen mute-group / sfizz off_by shape, directional):
// a closed-hat trigger fades every ringing open hat through the fade
// ring; an open-hat trigger never touches a ringing closed hat.

#include "DrumVoice.h"
#include "Voice808Pool.h"
#include "VoiceStealingPolicy.h"

#include <array>
#include <cstdint>

namespace tcs
{

// Block parameters, copied once per block (Surge local-copy shape).
// Levels are carried here with the tone/decay values so the snapshot
// source is one struct; the plugin still applies the levels in its own
// channel mixing, exactly as before.
struct Voice808BlockParams
{
    float tone = 52.0f;       // kick tone (Hz), plugin default
    float kickDecay = 0.42f;  // kick decay (s), plugin default
    float snappy = 0.65f;     // snare snappy, plugin default
    float hatDecay = 0.14f;   // hat decay (s), plugin default
    float kickLevel = 1.0f;
    float snareLevel = 1.0f;
    float lowTomLevel = 1.0f;
    float midTomLevel = 1.0f;
    float hatLevel = 1.0f;
};

// Per-type render outputs for one sample. Hat is the sum of all
// ringing hat voices (closed + open + fading); every other field is
// the sum of all ringing voices of that type. For the single-voice-
// per-type case the sums are exactly the plugin's old per-type values.
struct Voice808Outputs
{
    float kick = 0.0f;
    float snare = 0.0f;
    float hat = 0.0f;
    float lowTom = 0.0f;
    float midTom = 0.0f;
    float highTom = 0.0f;
    float rim = 0.0f;
    float clap = 0.0f;
};

class Voice808Engine
{
public:
    static constexpr int kFadeSamples = 50; // Bespoke 50-sample fade
    static constexpr int kFadeRingSize = 8;

    void reset (double sampleRate) noexcept;

    void setBlockParams (const Voice808BlockParams& params) noexcept
    {
        blockParams = params;
    }

    [[nodiscard]] const Voice808BlockParams& getBlockParams() const noexcept
    {
        return blockParams;
    }

    // MIDI note -> type (note table lives in StepVoiceRouter) -> trigger.
    // Unknown notes are ignored. A zero-velocity trigger silences any
    // ringing voice of that type without allocating a slot (the plugin's
    // old reset-to-inactive behaviour for that type).
    void triggerNote (int midiNote, float velocity) noexcept;
    void triggerType (Drum808Type type, float velocity) noexcept;

    // Render one sample: pool voices + fading voices, per-type sums.
    // (No [[nodiscard]]: advancing time without reading the output —
    // e.g. letting a voice self-end — legitimately discards it.)
    Voice808Outputs renderSample() noexcept;

    [[nodiscard]] bool isTypeActive (Drum808Type type) const noexcept
    {
        return pool.isTypeActive (type);
    }

    [[nodiscard]] int activeVoiceCount() const noexcept { return pool.activeCount(); }
    [[nodiscard]] int activeFadeCount() const noexcept;
    [[nodiscard]] int getPoolSize() const noexcept { return Voice808Pool::kPoolSize; }

private:
    struct FadeSlot
    {
        DrumVoice voice {};
        bool occupied = false;
        int fadePos = 0; // samples rendered since the fade started
        std::uint64_t fadeOrder = 0; // lower == faded earlier == older
    };

    [[nodiscard]] Voice808Snapshot snapshotForType (Drum808Type type, float velocity) const noexcept;
    void chokeOpenHat() noexcept;
    void movePoolSlotToFadeRing (int poolSlot) noexcept;
    void addToOutputs (Voice808Outputs& out, Drum808Type type, float sample) const noexcept;

    Voice808Pool pool {};
    std::array<FadeSlot, kFadeRingSize> fadeRing {};
    Voice808BlockParams blockParams {};
    double sampleRate = 44100.0;
    float sampleInc = 1.0f / 44100.0f;
    std::uint32_t rngSeed = 0x9e3779b9u;
    std::uint64_t nextFadeOrder = 1;
};

} // namespace tcs
