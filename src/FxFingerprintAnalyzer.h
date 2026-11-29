#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace tcs
{

struct FxFingerprintResult
{
    bool valid = false;
    double sampleRate = 44100.0;
    double durationSec = 0.0;
    float rmsDb = -100.0f;
    float peakDb = -100.0f;
    float crestFactorDb = 0.0f;
    float stereoWidth = 0.0f;
    float lowEnergyRatio = 0.0f;
    float midEnergyRatio = 0.0f;
    float highEnergyRatio = 0.0f;
    float saturationIndex = 0.0f;
    float estimatedRt60Sec = 0.0f;
    float detectedDelayMs = 0.0f;
    float delayConfidence = 0.0f;
    std::vector<std::string> suggestedPlugins;
};

class FxFingerprintAnalyzer
{
public:
    static FxFingerprintResult analyzeWavFile (const juce::File& file)
    {
        FxFingerprintResult res;
        if (! file.existsAsFile())
            return res;

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return res;

        const int numSamples = static_cast<int> (std::min<juce::int64> (reader->lengthInSamples, static_cast<juce::int64> (reader->sampleRate * 30.0)));
        const int numCh = std::max (1, static_cast<int> (reader->numChannels));
        juce::AudioBuffer<float> buf (numCh, numSamples);
        reader->read (&buf, 0, numSamples, 0, true, true);

        return analyzeBuffer (buf, reader->sampleRate);
    }

    static FxFingerprintResult analyzeBuffer (const juce::AudioBuffer<float>& buf, double sampleRate)
    {
        FxFingerprintResult res;
        const int n = buf.getNumSamples();
        const int ch = buf.getNumChannels();
        if (n <= 64 || ch < 1 || sampleRate <= 0.0)
            return res;

        res.valid = true;
        res.sampleRate = sampleRate;
        res.durationSec = static_cast<double> (n) / sampleRate;

        const float* L = buf.getReadPointer (0);
        const float* R = (ch >= 2) ? buf.getReadPointer (1) : L;

        double sumSq = 0.0;
        double midSq = 0.0;
        double sideSq = 0.0;
        float peak = 0.0f;
        int nearClipCount = 0;

        float lp250 = 0.0f, lp3000 = 0.0f;
        const float a250  = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 250.0 / sampleRate));
        const float a3000 = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * 3000.0 / sampleRate));
        double eLow = 0.0, eMid = 0.0, eHigh = 0.0;

        for (int i = 0; i < n; ++i)
        {
            const float mono = 0.5f * (L[i] + R[i]);
            const float side = 0.5f * (L[i] - R[i]);
            peak = std::max (peak, std::max (std::abs (L[i]), std::abs (R[i])));
            sumSq += static_cast<double> (mono) * static_cast<double> (mono);
            midSq += static_cast<double> (mono) * static_cast<double> (mono);
            sideSq += static_cast<double> (side) * static_cast<double> (side);

            lp250  += a250  * (mono - lp250);
            lp3000 += a3000 * (mono - lp3000);
            const float low  = lp250;
            const float mid  = lp3000 - lp250;
            const float high = mono - lp3000;
            eLow  += static_cast<double> (low) * low;
            eMid  += static_cast<double> (mid) * mid;
            eHigh += static_cast<double> (high) * high;
        }

        const float rms = static_cast<float> (std::sqrt (sumSq / static_cast<double> (n)));
        res.rmsDb  = juce::Decibels::gainToDecibels (std::max (1e-6f, rms));
        res.peakDb = juce::Decibels::gainToDecibels (std::max (1e-6f, peak));
        res.crestFactorDb = std::max (0.0f, res.peakDb - res.rmsDb);

        if (peak > 1e-4f)
        {
            const float clipThresh = peak * 0.85f;
            for (int i = 0; i < n; ++i)
                if (std::max (std::abs (L[i]), std::abs (R[i])) >= clipThresh)
                    ++nearClipCount;
            res.saturationIndex = juce::jlimit (0.0f, 1.0f, static_cast<float> (nearClipCount) / (static_cast<float> (n) * 0.15f));
        }

        res.stereoWidth = (midSq + sideSq > 1e-9)
                              ? static_cast<float> (std::sqrt (sideSq / (midSq + sideSq)))
                              : 0.0f;

        const double totalE = std::max (1e-12, eLow + eMid + eHigh);
        res.lowEnergyRatio  = static_cast<float> (eLow / totalE);
        res.midEnergyRatio  = static_cast<float> (eMid / totalE);
        res.highEnergyRatio = static_cast<float> (eHigh / totalE);

        const int envHop = std::max (1, static_cast<int> (sampleRate * 0.01));
        std::vector<float> env;
        env.reserve (static_cast<size_t> (n / envHop + 1));
        for (int start = 0; start < n; start += envHop)
        {
            const int end = std::min (n, start + envHop);
            double acc = 0.0;
            for (int i = start; i < end; ++i)
            {
                const float m = 0.5f * (L[i] + R[i]);
                acc += static_cast<double> (m) * m;
            }
            env.push_back (static_cast<float> (std::sqrt (acc / static_cast<double> (std::max (1, end - start)))));
        }

        if (env.size() >= 20)
        {
            size_t peakIdx = 0;
            for (size_t i = 1; i < env.size(); ++i)
                if (env[i] > env[peakIdx])
                    peakIdx = i;

            const float peakEnv = env[peakIdx];
            if (peakEnv > 1e-4f)
            {
                size_t dropIdx = env.size() - 1;
                for (size_t i = peakIdx + 1; i < env.size(); ++i)
                {
                    if (env[i] < peakEnv * 0.1f)
                    {
                        dropIdx = i;
                        break;
                    }
                }
                const float t20Sec = static_cast<float> (dropIdx - peakIdx) * 0.01f;
                res.estimatedRt60Sec = juce::jlimit (0.05f, 6.0f, t20Sec * 3.0f);
            }

            const size_t minLag = 8;
            const size_t maxLag = std::min<size_t> (85, env.size() / 2);
            double norm0 = 0.0;
            for (float v : env) norm0 += static_cast<double> (v) * v;

            float bestCorr = 0.0f;
            size_t bestLag = 0;
            if (norm0 > 1e-9 && maxLag > minLag)
            {
                for (size_t lag = minLag; lag < maxLag; ++lag)
                {
                    double num = 0.0;
                    for (size_t i = 0; i + lag < env.size(); ++i)
                        num += static_cast<double> (env[i]) * static_cast<double> (env[i + lag]);
                    const float corr = static_cast<float> (num / norm0);
                    if (corr > bestCorr)
                    {
                        bestCorr = corr;
                        bestLag = lag;
                    }
                }
            }
            if (bestCorr > 0.35f)
            {
                res.detectedDelayMs = static_cast<float> (bestLag * 10);
                res.delayConfidence = bestCorr;
            }
        }

        if (res.saturationIndex > 0.25f)
            res.suggestedPlugins.push_back ("tcs_pedal_overdrive");
        if (res.crestFactorDb < 8.5f)
            res.suggestedPlugins.push_back ("tcs_sidechain_comp");
        if (res.stereoWidth > 0.22f)
            res.suggestedPlugins.push_back ("tcs_pedal_chorus");
        if (res.detectedDelayMs >= 80.0f && res.delayConfidence > 0.35f)
            res.suggestedPlugins.push_back ("tcs_pedal_delay");
        if (res.estimatedRt60Sec > 0.45f)
            res.suggestedPlugins.push_back ("tcs_pedal_reverb");
        if (res.suggestedPlugins.empty())
            res.suggestedPlugins.push_back ("tcs_analog_tape");

        return res;
    }
};

} // namespace tcs
