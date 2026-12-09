// Spec 02 — loudness apply rules (wire 02): the factored gain law
// (computeLimitedGain), the Limited flag, and the meter buffer
// pre-allocation (reserveForFrames).
//
// The gain math is factored into tcs::loudness::computeLimitedGain
// (src/LoudnessMeter.h) precisely so these tests exercise the exact
// function both export paths call — the loop normalize in
// MixdownExporter::exportSeamlessLoopWav and the VOX bark normalize in
// GameAssetExporter::processVoxBarkBatch — rather than duplicating the
// law here.
//
// What is NOT tested here: the Audacity dual-mono rule (mult /= 2.0
// then sqrt) was verified against live Audacity source at c1126b12
// and NOT built — TCS has no per-channel-independent normalize path
// for it to apply to (see the joint-stereo test below). No LUFS target
// or ceiling value is asserted beyond the -1.0 dBFS sample-peak
// ceiling the code already uses: the dBTP pin, the -16 LUFS default
// question, and the true-peak estimator are all Glenn's call and are
// untouched by this change.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "LoudnessMeter.h"

#include <cmath>

namespace
{

using Catch::Approx;
using tcs::loudness::computeLimitedGain;
using tcs::loudness::KWeightedLoudnessMeter;

// A 1 kHz sine at the given amplitude, fed frame by frame.
void feedSine (KWeightedLoudnessMeter& meter, double sampleRate, double seconds,
               float amplitude, bool stereoIdentical)
{
    const int frames = static_cast<int> (sampleRate * seconds);
    const double phaseStep = 2.0 * 3.14159265358979323846 * 1000.0 / sampleRate;
    double phase = 0.0;
    for (int i = 0; i < frames; ++i)
    {
        const auto v = static_cast<float> (amplitude * std::sin (phase));
        phase += phaseStep;
        meter.processFrame (v, stereoIdentical ? v : 0.0f);
    }
}

} // namespace

TEST_CASE ("spec-02: computeLimitedGain hits the target when the ceiling does not bind",
           "[loudness][spec-02]")
{
    // Measured -20 LUFS, peak 0.1, target -14 LUFS, -1.0 dBFS ceiling:
    // the unclamped gain (~1.995) would put the peak at ~0.20, well
    // under the 0.891 ceiling, so nothing binds.
    const auto result = computeLimitedGain (-20.0, 0.1, -14.0, -1.0);
    CHECK_FALSE (result.limited);
    CHECK (result.gain == Approx (std::pow (10.0, 6.0 / 20.0)));
    CHECK (result.achievedLufs == Approx (-14.0));
    CHECK (result.targetLufs == Approx (-14.0));
}

TEST_CASE ("spec-02: computeLimitedGain limits when the sample-peak ceiling binds",
           "[loudness][spec-02]")
{
    // Measured -20 LUFS, peak 0.9, target -14 LUFS, -1.0 dBFS ceiling:
    // the unclamped gain (~1.995) would put the peak at ~1.80, over
    // the 0.891 ceiling, so the gain is reduced to ceiling / peak and
    // the achieved LUFS falls short of the target.
    const auto result = computeLimitedGain (-20.0, 0.9, -14.0, -1.0);
    CHECK (result.limited);
    CHECK (result.gain == Approx (std::pow (10.0, -1.0 / 20.0) / 0.9));
    CHECK (result.achievedLufs < -14.0);
    CHECK (result.achievedLufs
           == Approx (-20.0 + 20.0 * std::log10 (std::pow (10.0, -1.0 / 20.0) / 0.9)));
    CHECK (result.targetLufs == Approx (-14.0));
}

TEST_CASE ("spec-02: computeLimitedGain does not limit on a silent peak",
           "[loudness][spec-02]")
{
    // Peak at (or below) the 1e-6 guard: no ceiling check runs, however
    // large the gain the LUFS gap would need. Silence stays unlimited.
    const auto silent = computeLimitedGain (-70.0, 0.0, -14.0, -1.0);
    CHECK_FALSE (silent.limited);
    CHECK (silent.achievedLufs == Approx (-14.0));

    const auto nearSilent = computeLimitedGain (-70.0, 1.0e-7, -14.0, -1.0);
    CHECK_FALSE (nearSilent.limited);
}

TEST_CASE ("spec-02: computeLimitedGain does not limit just under the ceiling",
           "[loudness][spec-02]")
{
    // Peak 0.44 with the same -20 -> -14 gain (~1.995) puts the peak at
    // ~0.878, just under the 0.891 ceiling: no bind, target hit.
    const auto result = computeLimitedGain (-20.0, 0.44, -14.0, -1.0);
    CHECK_FALSE (result.limited);
    CHECK (result.achievedLufs == Approx (-14.0));
}

TEST_CASE ("spec-02: meter reserve does not change the measurement",
           "[loudness][spec-02]")
{
    // Two meters, same 2 s 1 kHz sine at 0.5 amplitude, one pre-allocated
    // for the exact frame count: identical measurement. The sine's
    // mean square is 0.125, so the LUFS lands near -0.691 + 10*log10
    // (0.125) = -9.72 (K-weighting at 1 kHz is ~flat; 1 dB margin).
    KWeightedLoudnessMeter reserved (48000.0, 1);
    reserved.reserveForFrames (96000);
    feedSine (reserved, 48000.0, 2.0, 0.5f, false);

    KWeightedLoudnessMeter plain (48000.0, 1);
    feedSine (plain, 48000.0, 2.0, 0.5f, false);

    CHECK (reserved.getLoudnessLufs() == plain.getLoudnessLufs());
    CHECK (reserved.getLoudnessLufs() == Approx (-9.72).margin (1.0));

    // A zero/negative reserve is a no-op, not a crash.
    KWeightedLoudnessMeter guarded (48000.0, 1);
    guarded.reserveForFrames (0);
    guarded.reserveForFrames (-100);
    feedSine (guarded, 48000.0, 2.0, 0.5f, false);
    CHECK (guarded.getLoudnessLufs() == plain.getLoudnessLufs());
}

TEST_CASE ("spec-02: joint stereo measurement sums channel energy, so no dual-mono halving applies",
           "[loudness][spec-02]")
{
    // The TCS meter sums per-channel mean squares, so a dual-mono
    // signal (identical L/R) measures 10*log10(2) = 3.01 dB hotter
    // than the same signal as mono — and the gain is then applied to
    // both channels jointly. That is Audacity's joint-stereo case,
    // where its per-channel dual-mono halving (mult /= 2.0, only when
    // a single channel is measured/applied independently) does not
    // apply. This test pins the convention: halving the gain here
    // would wrongly cut every stereo export by 3 dB.
    KWeightedLoudnessMeter stereo (48000.0, 2);
    feedSine (stereo, 48000.0, 2.0, 0.5f, true);

    KWeightedLoudnessMeter mono (48000.0, 1);
    feedSine (mono, 48000.0, 2.0, 0.5f, false);

    CHECK (stereo.getLoudnessLufs() - mono.getLoudnessLufs()
           == Approx (10.0 * std::log10 (2.0)).margin (0.05));
}
