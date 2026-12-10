// Spec 01 — 808 voice stack: DrumVoice render implementation.
//
// DSP moved verbatim from Tr808DrumPlugin::renderDampedSine /
// renderSnare / renderHat / renderClap / nextNoise / highPass / advance
// (src/HardwareRackPlugins.h, main 787290e), re-keyed from block-shared
// parameters to the voice's per-note snapshot. Coefficients, mix-relevant
// gains and lifetimes are unchanged; the only behavioural difference is
// that a voice now renders from the values copied at its trigger instead
// of the live knob values.

#include "DrumVoice.h"

#include <algorithm>

namespace tcs
{

namespace
{
constexpr double kTwoPi = 6.283185307179586476925286766559;
} // namespace

void DrumVoice::reset (Drum808Type newType, const Voice808Snapshot& newSnapshot,
                       std::uint32_t noiseSeed) noexcept
{
    type = newType;
    snapshot = newSnapshot;
    state = Voice808State::Active;
    phase = 0.0;
    age = 0.0;
    env = static_cast<double> (newSnapshot.velocity);
    noiseLp = 0.0;
    for (auto& p : oscPhase)
        p = 0.0;
    noiseState = (noiseSeed != 0u) ? noiseSeed : 0x9e3779b9u;
    active = env > 0.0;
    if (! active)
        state = Voice808State::Free;
}

float DrumVoice::ageLifetimeRatio() const noexcept
{
    const double lifetime = std::max (0.02, static_cast<double> (snapshot.decaySec) * 3.0);
    return static_cast<float> (age / lifetime);
}

float DrumVoice::renderSample (float sampleInc) noexcept
{
    if (! active)
        return 0.0f;

    switch (type)
    {
        case Drum808Type::Kick:
        case Drum808Type::LowTom:
        case Drum808Type::MidTom:
        case Drum808Type::HighTom:
        case Drum808Type::Rim:
            return renderDampedSine (snapshot.startHz, snapshot.endHz,
                                     snapshot.decaySec, sampleInc);
        case Drum808Type::Snare:
            return renderSnare (snapshot.snappy, sampleInc);
        case Drum808Type::ClosedHat:
        case Drum808Type::OpenHat:
            return renderHat (snapshot.decaySec, sampleInc);
        case Drum808Type::Clap:
            return renderClap (sampleInc);
    }

    return 0.0f;
}

float DrumVoice::nextNoise (DrumVoice& v) noexcept
{
    v.noiseState ^= v.noiseState << 13;
    v.noiseState ^= v.noiseState >> 17;
    v.noiseState ^= v.noiseState << 5;
    return static_cast<float> (static_cast<std::int32_t> (v.noiseState)) / 2147483648.0f;
}

float DrumVoice::highPass (DrumVoice& v, float x, float coeff) noexcept
{
    v.noiseLp += static_cast<double> (coeff) * (static_cast<double> (x) - v.noiseLp);
    return x - static_cast<float> (v.noiseLp);
}

float DrumVoice::renderDampedSine (float startHz, float endHz, float decaySec,
                                   float sampleInc) noexcept
{
    // Bridged-T damped sine sweep: kick + three toms (+ rim).
    const float ratio = std::exp (-static_cast<float> (age) * 40.0f);
    const float hz = endHz + (startHz - endHz) * ratio;
    phase += static_cast<double> (hz * sampleInc);
    if (phase >= kTwoPi)
        phase -= kTwoPi;

    const float envOut = static_cast<float> (
        std::exp (-3.0 * age / std::max (0.01, static_cast<double> (decaySec))));
    const float out = static_cast<float> (std::sin (phase)) * envOut * static_cast<float> (env);
    advance (*this, decaySec, sampleInc);
    return out;
}

float DrumVoice::renderSnare (float snappy, float sampleInc) noexcept
{
    // Snare: dual-tone body + 1-pole HP white noise.
    phase += kTwoPi * (180.0 * sampleInc);
    if (phase >= kTwoPi)
        phase -= kTwoPi;

    const float body = static_cast<float> (std::sin (phase)) * 0.65f
                     + static_cast<float> (std::sin (phase * 1.8333)) * 0.35f;
    const float noise = highPass (*this, nextNoise (*this), 0.04f);
    const float envOut = static_cast<float> (std::exp (-14.0 * age));
    const float out = (body * (1.0f - 0.35f * snappy) + noise * snappy * 0.85f)
                    * envOut * static_cast<float> (env);
    advance (*this, 0.42f, sampleInc);
    return out;
}

float DrumVoice::renderHat (float decaySec, float sampleInc) noexcept
{
    // Hats: 6 inharmonic squares + HP + tanh diode clipping.
    static constexpr float oscHz[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };

    float sum = 0.0f;

    for (int k = 0; k < 6; ++k)
    {
        oscPhase[static_cast<std::size_t> (k)] +=
            kTwoPi * (static_cast<double> (oscHz[static_cast<std::size_t> (k)]) * sampleInc);
        if (oscPhase[static_cast<std::size_t> (k)] >= kTwoPi)
            oscPhase[static_cast<std::size_t> (k)] -= kTwoPi;
        sum += oscPhase[static_cast<std::size_t> (k)] < (kTwoPi / 2.0) ? 1.0f : -1.0f;
    }

    const float hp = highPass (*this, sum * (1.0f / 6.0f), 0.28f);
    const float envOut = static_cast<float> (
        std::exp (-3.0 * age / std::max (0.01, static_cast<double> (decaySec))));
    const float out = std::tanh (2.6f * hp) * 0.72f * envOut * static_cast<float> (env);
    advance (*this, decaySec, sampleInc);
    return out;
}

float DrumVoice::renderClap (float sampleInc) noexcept
{
    // Hand clap: three decaying noise bursts.
    const float noise = highPass (*this, nextNoise (*this), 0.55f);
    const float t = static_cast<float> (age);
    const float burst = std::exp (-t * 90.0f)
                      + 0.70f * std::exp (-std::max (0.0f, t - 0.012f) * 120.0f)
                      + 0.50f * std::exp (-std::max (0.0f, t - 0.024f) * 140.0f);
    const float out = noise * burst * static_cast<float> (env) * 0.8f;
    advance (*this, 0.08f, sampleInc);
    return out;
}

void DrumVoice::advance (DrumVoice& v, float decaySec, float sampleInc) noexcept
{
    v.age += sampleInc;
    const double lifetime = std::max (0.02, static_cast<double> (decaySec) * 3.0);
    if (v.age > lifetime || v.env < 0.0001)
    {
        v.active = false;
        v.state = Voice808State::Free;
    }
}

} // namespace tcs
