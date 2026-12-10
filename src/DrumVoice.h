#pragma once

// Spec 01 — 808 voice stack: one drum voice.
//
// Clean-room paraphrase of the behaviours distilled in
// docs/rea-specs/01-808-voice-stack.md (LMMS kick shape, Hydrogen minimal
// voice, Surge local parameter copy, sfizz one-shot, Vital five-state key
// machine). No upstream source text appears here: the DSP below is the
// TR-808 plugin's own render code, moved verbatim out of
// Tr808DrumPlugin (src/HardwareRackPlugins.h) into this file, re-keyed
// from block-shared parameters to a per-note snapshot.
//
// A voice is one-shot (LMMS self-noteOff / sfizz one_shot shape): its
// decay ends it; there is no note-off. Lifecycle mapping to Vital's
// five-state key machine, recorded here because drums collapse it:
//   Free     == kDead      (slot empty, renders nothing)
//   Active   == kTriggering + kHeld + kSustained collapsed into one state
//              (a drum has no hold/sustain distinction — it sounds from
//              trigger until its decay ends it)
//   Released == kReleased  (fast-fade state: the voice lives in the
//              engine's fade ring, not the pool, and dies after the
//              50-sample fade)
// There is no gated/sustained drum voice in this build, so no state
// beyond these three exists.
//
// Threading / allocation: this header + DrumVoice.cpp use juce_core-free
// standard C++ only (plus <cmath>). No allocation, no strings, no locks:
// a voice is plain data, rendered in place.
//
// Per-note snapshot (Surge local-copy shape): trigger() copies the
// parameters the voice needs (start/end Hz, decay, snappy, velocity)
// into `snapshot`. Later knob moves write only the engine's block
// params; a ringing voice keeps sounding with the values it was
// triggered with.

#include <array>
#include <cmath>
#include <cstdint>

namespace tcs
{

// Drum type, in the TR-808 sequencer's voice order where it overlaps:
// BD, SD, LT, MT, HT, RS, CP, CH (+ OH, emitted by accented CH).
enum class Drum808Type
{
    Kick,
    Snare,
    ClosedHat,
    OpenHat,
    LowTom,
    MidTom,
    HighTom,
    Rim,
    Clap
};

// Vital key-machine states, collapsed for one-shot drums (see header
// comment): Free / Active / Released.
enum class Voice808State
{
    Free,
    Active,
    Released
};

// Per-note parameter snapshot, copied at trigger time (Surge shape).
// startHz/endHz/decaySec drive the damped-sine voices (kick, toms, rim);
// snappy drives the snare; decaySec drives the hats and is also the
// lifetime input for advance() (snare 0.42 s, clap 0.08 s — the fixed
// values the plugin used). velocity is the trigger velocity 0..1 and
// becomes the voice envelope scale.
struct Voice808Snapshot
{
    float startHz = 0.0f;
    float endHz = 0.0f;
    float decaySec = 0.10f;
    float snappy = 0.0f;
    float velocity = 0.0f;
};

// One drum voice: DSP state moved verbatim from Tr808DrumPlugin's
// nested DrumVoice, plus type / state / snapshot.
struct DrumVoice
{
    Drum808Type type = Drum808Type::Kick;
    Voice808State state = Voice808State::Free;
    Voice808Snapshot snapshot {};

    double phase = 0.0;
    double age = 0.0;
    double env = 0.0;
    double noiseLp = 0.0;
    double oscPhase[6] {};
    std::uint32_t noiseState = 0x9e3779b9u;
    bool active = false;

    // (Re)trigger: reset all DSP state, install the snapshot, seed the
    // noise generator. A zero-velocity trigger leaves the voice inactive
    // (the plugin's old `v.active = v.env > 0.0f`).
    void reset (Drum808Type newType, const Voice808Snapshot& newSnapshot,
                std::uint32_t noiseSeed) noexcept;

    // Render one sample from the snapshot; 0.0f when inactive. Advances
    // phase/age and self-ends past the voice lifetime (one-shot).
    [[nodiscard]] float renderSample (float sampleInc) noexcept;

    // Age as a fraction of lifetime, for stealing: the one-shot analog
    // of Surge's "release-stage preferred" — the nearest-end voice is
    // the preferred victim. Lifetime is max(0.02, decaySec * 3.0), the
    // same bound advance() uses.
    [[nodiscard]] float ageLifetimeRatio() const noexcept;

    [[nodiscard]] bool isActive() const noexcept { return active; }

private:
    static float nextNoise (DrumVoice& v) noexcept;
    static float highPass (DrumVoice& v, float x, float coeff) noexcept;
    static void advance (DrumVoice& v, float decaySec, float sampleInc) noexcept;

    float renderDampedSine (float startHz, float endHz, float decaySec,
                             float sampleInc) noexcept;
    float renderSnare (float snappy, float sampleInc) noexcept;
    float renderHat (float decaySec, float sampleInc) noexcept;
    float renderClap (float sampleInc) noexcept;
};

} // namespace tcs
