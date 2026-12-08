#pragma once

// Platform-neutral real-time YIN pitch detector & Hann dual-tap retuner for the
// Toxic Creationz Studio core boundary. Zero desktop UI / VST3 headers and
// zero heap allocations inside applyToBuffer().

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <tracktion_engine/tracktion_engine.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace te = tracktion::engine;

class AutoPitchPlugin : public te::Plugin
{
public:
    explicit AutoPitchPlugin (te::PluginCreationInfo info) : te::Plugin (info)
    {
        keyValue.referTo         (state, juce::Identifier ("key"),         nullptr, 0.0f);
        scaleValue.referTo       (state, juce::Identifier ("scale"),       nullptr, 0.0f);
        retuneSpeedValue.referTo (state, juce::Identifier ("retuneSpeed"), nullptr, 0.75f);
        humanizeValue.referTo    (state, juce::Identifier ("humanize"),    nullptr, 0.15f);
        mixValue.referTo         (state, juce::Identifier ("mix"),         nullptr, 1.0f);

        keyParam         = addParam ("key",         TRANS("Key"),          { 0.0f, 11.0f });
        scaleParam       = addParam ("scale",       TRANS("Scale"),        { 0.0f, 2.0f });
        retuneSpeedParam = addParam ("retuneSpeed", TRANS("Retune Speed"), { 0.0f, 1.0f });
        humanizeParam    = addParam ("humanize",    TRANS("Humanize"),     { 0.0f, 1.0f });
        mixParam         = addParam ("mix",         TRANS("Mix"),          { 0.0f, 1.0f });

        keyParam->attachToCurrentValue         (keyValue);
        scaleParam->attachToCurrentValue       (scaleValue);
        retuneSpeedParam->attachToCurrentValue (retuneSpeedValue);
        humanizeParam->attachToCurrentValue    (humanizeValue);
        mixParam->attachToCurrentValue         (mixValue);
    }

    ~AutoPitchPlugin() override
    {
        for (auto p : { keyParam, scaleParam, retuneSpeedParam, humanizeParam, mixParam })
            if (p != nullptr) p->detachFromCurrentValue();
        notifyListenersOfDeletion();
    }

    juce::String getSelectableDescription() override { return getName(); }
    bool takesAudioInput() override { return true; }
    bool canBeAddedToRack() override { return true; }

    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr)  { ins->add ("Audio In L");  ins->add ("Audio In R"); }
        if (outs != nullptr) { outs->add ("Audio Out L"); outs->add ("Audio Out R"); }
    }

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (te::ChannelConfiguration::discreteChannels (2),
                                                   te::ChannelConfiguration::stereo());
    }

    int getNumOutputChannelsGivenInputs (int) override { return 2; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        lastSampleRate = std::max (8000.0, info.sampleRate);

        analysisBuffer.assign (analysisCapacity, 0.0f);
        yinDiff.assign (yinMaxTau + 1, 0.0f);
        analysisWritePos = 0;
        analysisFilled = 0;
        analysisHopCounter = 0;
        analysisHopInterval = 256;

        for (auto& dl : delayLines)
            dl.assign (delayCapacity, 0.0f);
        delayWritePos = 0;
        grainPhase = 0.0f;
        smoothedRatio = 1.0f;
        targetRatio = 1.0f;

        detectedHz.store (0.0f);
        nearestMidi.store (69);
        centsError.store (0.0f);
        isPrepared = true;
    }

    void deinitialise() override
    {
        isPrepared = false;
    }

    void reset() override
    {
        std::fill (analysisBuffer.begin(), analysisBuffer.end(), 0.0f);
        std::fill (yinDiff.begin(), yinDiff.end(), 0.0f);
        for (auto& dl : delayLines)
            std::fill (dl.begin(), dl.end(), 0.0f);
        analysisWritePos = 0;
        analysisFilled = 0;
        analysisHopCounter = 0;
        analysisHopInterval = 256;
        delayWritePos = 0;
        grainPhase = 0.0f;
        smoothedRatio = 1.0f;
        targetRatio = 1.0f;
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // P-09: callee-side denormal guard for calls outside Tracktion's
        // device callback (smoke tests, offline renderer). Whether the
        // offline renderer itself disables denormals is unverified —
        // this guard is what covers those calls, not the renderer.
        juce::ScopedNoDenormals noDenormals;
        auto* buf = fc.destBuffer;
        if (buf == nullptr || ! isPrepared)
            return;

        const int numCh = buf->getNumChannels();
        if (numCh <= 0 || fc.bufferNumSamples <= 0)
            return;

        const int start = juce::jlimit (0, buf->getNumSamples(), fc.bufferStartSample);
        const int end = juce::jlimit (start, buf->getNumSamples(), fc.bufferStartSample + fc.bufferNumSamples);
        if (end <= start)
            return;

        // A-m1: read the parameters via the atomic getCurrentValue() path —
        // CachedValue::get() is an unsynchronised plain-member read on the
        // audio thread (JUCE 9 juce_CachedValue.h), while the params below
        // are attached to the same values and read atomically.
        const int rootPc = juce::jlimit (0, 11, static_cast<int> (std::lround (keyParam->getCurrentValue())));
        const int scaleIdx = juce::jlimit (0, 2, static_cast<int> (std::lround (scaleParam->getCurrentValue())));
        const float speed = juce::jlimit (0.0f, 1.0f, retuneSpeedParam->getCurrentValue());
        const float humanize = juce::jlimit (0.0f, 1.0f, humanizeParam->getCurrentValue());
        const float mix = juce::jlimit (0.0f, 1.0f, mixParam->getCurrentValue());

        // Smoothing coefficient per sample from retuneSpeed (0 = ~250ms, 1 = ~3ms).
        const float smoothMs = 3.0f + (1.0f - speed) * 240.0f;
        const float alpha = 1.0f - std::exp (-1.0f / (0.001f * smoothMs * static_cast<float> (lastSampleRate)));
        const float grainPeriod = std::max (256.0f, static_cast<float> (lastSampleRate) * 0.028f); // 28 ms Hann window

        for (int pos = start; pos < end; ++pos)
        {
            const float inL = buf->getSample (0, pos);
            const float inR = (numCh > 1) ? buf->getSample (1, pos) : inL;
            const float mono = 0.5f * (inL + inR);

            // Feed YIN analysis ring buffer.
            analysisBuffer[static_cast<size_t> (analysisWritePos)] = mono;
            analysisWritePos = (analysisWritePos + 1) & (analysisCapacity - 1);
            if (analysisFilled < analysisCapacity)
                ++analysisFilled;

            if (++analysisHopCounter >= analysisHopInterval && analysisFilled >= yinWindow + yinMaxTau)
            {
                analysisHopCounter = 0;
                // P-01 stage 1b: hop-skipping — a hop that finds no pitch
                // (silence, noise, out-of-range) doubles the interval up to
                // 1024 samples; a found pitch resets it to 256. On sustained
                // pitched input every hop finds a pitch, so the interval
                // stays 256 and the tuner behaviour is unchanged.
                const bool foundPitch = updatePitchEstimate (rootPc, scaleIdx, humanize);
                analysisHopInterval = foundPitch ? 256 : std::min (1024, analysisHopInterval * 2);
            }

            // Smooth pitch ratio toward snapped target.
            smoothedRatio += alpha * (targetRatio - smoothedRatio);
            const float clampedRatio = juce::jlimit (0.5f, 2.0f, smoothedRatio);

            // Write dry samples into delay ring buffers.
            delayLines[0][static_cast<size_t> (delayWritePos)] = inL;
            delayLines[1][static_cast<size_t> (delayWritePos)] = inR;

            // Dual-tap Hann crossfaded granular pitch shifter (zero allocation).
            const float phaseA = grainPhase;
            const float phaseB = std::fmod (grainPhase + 0.5f, 1.0f);
            const float tapRate = (1.0f - clampedRatio) * grainPeriod;
            const float baseOffset = 64.0f;

            const float delayA = juce::jlimit (2.0f, static_cast<float> (delayCapacity - 4),
                                               baseOffset + std::max (0.0f, tapRate * phaseA)
                                               + (tapRate < 0.0f ? (-tapRate) * (1.0f - phaseA) : 0.0f));
            const float delayB = juce::jlimit (2.0f, static_cast<float> (delayCapacity - 4),
                                               baseOffset + std::max (0.0f, tapRate * phaseB)
                                               + (tapRate < 0.0f ? (-tapRate) * (1.0f - phaseB) : 0.0f));

            const float wA = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * phaseA));
            const float wB = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * phaseB));

            const float wetL = wA * readDelayCubic (0, delayA) + wB * readDelayCubic (0, delayB);
            const float wetR = wA * readDelayCubic (1, delayA) + wB * readDelayCubic (1, delayB);

            const float outL = inL * (1.0f - mix) + wetL * mix;
            const float outR = inR * (1.0f - mix) + wetR * mix;

            buf->setSample (0, pos, outL);
            if (numCh > 1)
                buf->setSample (1, pos, outR);

            delayWritePos = (delayWritePos + 1) & (delayCapacity - 1);
            grainPhase += 1.0f / grainPeriod;
            if (grainPhase >= 1.0f)
                grainPhase -= 1.0f;
        }
    }

    void restorePluginStateFromValueTree (const juce::ValueTree& v) override
    {
        te::copyPropertiesToCachedValues (v, keyValue, scaleValue, retuneSpeedValue,
                                          humanizeValue, mixValue);
        for (auto* p : getAutomatableParameters())
            p->updateFromAttachedValue();
    }

    static inline const char* xmlTypeName = "tcs_auto_pitch";
    juce::String getName() const override { return "Auto-Pitch Tuner"; }
    juce::String getPluginType() override { return xmlTypeName; }

    /** Live tuner readout updated by YIN analysis on the audio thread. */
    std::atomic<float> detectedHz { 0.0f };
    std::atomic<int> nearestMidi  { 69 };
    std::atomic<float> centsError { 0.0f };

private:
    static constexpr int analysisCapacity = 2048;
    static constexpr int yinWindow = 768;
    static constexpr int yinMaxTau = 640;
    static constexpr int delayCapacity = 4096;

    float readDelayCubic (int ch, float delaySamples) const noexcept
    {
        const float readPosF = static_cast<float> (delayWritePos) - delaySamples;
        int idx0 = static_cast<int> (std::floor (readPosF));
        const float frac = readPosF - static_cast<float> (idx0);
        idx0 &= (delayCapacity - 1);
        const int idx1 = (idx0 + 1) & (delayCapacity - 1);
        const auto& line = delayLines[static_cast<size_t> (ch)];
        const float s0 = line[static_cast<size_t> (idx0)];
        const float s1 = line[static_cast<size_t> (idx1)];
        return s0 + frac * (s1 - s0);
    }

    static bool isNoteInScale (int midiNote, int rootPc, int scaleIdx) noexcept
    {
        if (scaleIdx == 0)
            return true; // Chromatic
        const int pc = ((midiNote % 12) + 12 - rootPc) % 12;
        if (scaleIdx == 1) // Major
            return pc == 0 || pc == 2 || pc == 4 || pc == 5 || pc == 7 || pc == 9 || pc == 11;
        // Minor (natural)
        return pc == 0 || pc == 2 || pc == 3 || pc == 5 || pc == 7 || pc == 8 || pc == 10;
    }

    // P-01 stage 1: returns true when this hop found a usable pitch (the
    // caller uses it for hop-skipping); false on the energy gate, the
    // no-minimum case and the out-of-range case.
    bool updatePitchEstimate (int rootPc, int scaleIdx, float humanize) noexcept
    {
        const int startIdx = (analysisWritePos - (yinWindow + yinMaxTau) + analysisCapacity)
                           & (analysisCapacity - 1);

        // Quick RMS gate so silence doesn't thrash pitch telemetry.
        float energy = 0.0f;
        for (int i = 0; i < yinWindow; ++i)
        {
            const float s = analysisBuffer[static_cast<size_t> ((startIdx + i) & (analysisCapacity - 1))];
            energy += s * s;
        }
        if (energy < 1.0e-5f * static_cast<float> (yinWindow))
        {
            targetRatio = 1.0f;
            return false;
        }

        yinDiff[0] = 1.0f;
        const int minTau = std::max (8, static_cast<int> (lastSampleRate / 1200.0));
        const int maxTau = std::min (yinMaxTau - 1, static_cast<int> (lastSampleRate / 70.0));

        // P-01 stage 1a: two passes. Pass 1 computes the raw d[tau] only —
        // a plain reduction per tau with no cross-tau dependency, so the
        // inner loop is vectorisable. Pass 2 applies the cumulative
        // normalisation. Same float operations in the same order as the
        // fused loop, so the results are bit-identical.
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            float d = 0.0f;
            for (int i = 0; i < yinWindow; ++i)
            {
                const float a = analysisBuffer[static_cast<size_t> ((startIdx + i) & (analysisCapacity - 1))];
                const float b = analysisBuffer[static_cast<size_t> ((startIdx + i + tau) & (analysisCapacity - 1))];
                const float diff = a - b;
                d += diff * diff;
            }
            yinDiff[static_cast<size_t> (tau)] = d;
        }

        float runningSum = 0.0f;
        for (int tau = 1; tau <= maxTau; ++tau)
        {
            runningSum += yinDiff[static_cast<size_t> (tau)];
            yinDiff[static_cast<size_t> (tau)] = (runningSum > 1.0e-12f)
                ? (yinDiff[static_cast<size_t> (tau)] * static_cast<float> (tau) / runningSum)
                : 1.0f;
        }

        int bestTau = -1;
        for (int tau = minTau; tau < maxTau; ++tau)
        {
            if (yinDiff[static_cast<size_t> (tau)] < 0.15f)
            {
                while (tau + 1 <= maxTau
                       && yinDiff[static_cast<size_t> (tau + 1)] < yinDiff[static_cast<size_t> (tau)])
                    ++tau;
                bestTau = tau;
                break;
            }
        }

        if (bestTau < 0)
        {
            float minVal = 1.0f;
            for (int tau = minTau; tau <= maxTau; ++tau)
            {
                if (yinDiff[static_cast<size_t> (tau)] < minVal)
                {
                    minVal = yinDiff[static_cast<size_t> (tau)];
                    bestTau = tau;
                }
            }
            if (minVal > 0.45f)
            {
                targetRatio = 1.0f;
                return false;
            }
        }

        // Parabolic refinement around bestTau.
        float exactTau = static_cast<float> (bestTau);
        if (bestTau > minTau && bestTau < maxTau)
        {
            const float s0 = yinDiff[static_cast<size_t> (bestTau - 1)];
            const float s1 = yinDiff[static_cast<size_t> (bestTau)];
            const float s2 = yinDiff[static_cast<size_t> (bestTau + 1)];
            const float denom = 2.0f * (2.0f * s1 - s2 - s0);
            if (std::abs (denom) > 1.0e-9f)
                exactTau += juce::jlimit (-0.5f, 0.5f, (s2 - s0) / denom);
        }

        const float hz = static_cast<float> (lastSampleRate) / std::max (2.0f, exactTau);
        if (hz < 50.0f || hz > 1400.0f)
            return false;

        const float midiF = 69.0f + 12.0f * std::log2 (hz / 440.0f);
        const int roundedMidi = static_cast<int> (std::lround (midiF));

        // Find nearest allowed MIDI note in the chosen scale.
        int snappedMidi = roundedMidi;
        int bestDist = 99;
        for (int candidate = roundedMidi - 6; candidate <= roundedMidi + 6; ++candidate)
        {
            if (isNoteInScale (candidate, rootPc, scaleIdx))
            {
                const int d = std::abs (candidate - roundedMidi);
                if (d < bestDist)
                {
                    bestDist = d;
                    snappedMidi = candidate;
                }
            }
        }

        const float snappedHz = 440.0f * std::pow (2.0f, static_cast<float> (snappedMidi - 69) / 12.0f);
        const float errCents = (midiF - static_cast<float> (snappedMidi)) * 100.0f;

        detectedHz.store (hz);
        nearestMidi.store (snappedMidi);
        centsError.store (errCents);

        // Preserve gentle vibrato when humanize > 0 and already close to target.
        const float rawRatio = snappedHz / hz;
        targetRatio = 1.0f + (rawRatio - 1.0f) * (1.0f - humanize * 0.45f);
        return true;
    }

    juce::CachedValue<float> keyValue, scaleValue, retuneSpeedValue, humanizeValue, mixValue;
    te::AutomatableParameter::Ptr keyParam, scaleParam, retuneSpeedParam, humanizeParam, mixParam;

    std::vector<float> analysisBuffer;
    std::vector<float> yinDiff;
    std::array<std::vector<float>, 2> delayLines;
    int analysisWritePos = 0;
    int analysisFilled = 0;
    int analysisHopCounter = 0;
    int analysisHopInterval = 256;
    int delayWritePos = 0;
    float grainPhase = 0.0f;
    float smoothedRatio = 1.0f;
    float targetRatio = 1.0f;
    double lastSampleRate = 44100.0;
    bool isPrepared = false;
};

inline void registerVocalPitchTunerPlugins (te::Engine& engine)
{
    engine.getPluginManager().createBuiltInType<AutoPitchPlugin>();
}
