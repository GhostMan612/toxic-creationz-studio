#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <tracktion_engine/tracktion_engine.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace te = tracktion::engine;

class PedalOverdrivePlugin : public te::Plugin
{
public:
    explicit PedalOverdrivePlugin (te::PluginCreationInfo info) : te::Plugin (info)
    {
        driveParam = addParam ("drive", "Drive", { 1.0f, 18.0f });
        toneParam  = addParam ("tone",  "Tone (Hz)", { 600.0f, 7500.0f });
        levelParam = addParam ("level", "Level", { 0.0f, 1.5f });

        driveValue.referTo (state, juce::Identifier ("drive"), nullptr, 6.0f);
        toneValue.referTo  (state, juce::Identifier ("tone"),  nullptr, 3200.0f);
        levelValue.referTo (state, juce::Identifier ("level"), nullptr, 0.75f);

        driveParam->attachToCurrentValue (driveValue);
        toneParam->attachToCurrentValue  (toneValue);
        levelParam->attachToCurrentValue (levelValue);
    }

    ~PedalOverdrivePlugin() override
    {
        if (driveParam != nullptr) driveParam->detachFromCurrentValue();
        if (toneParam != nullptr)  toneParam->detachFromCurrentValue();
        if (levelParam != nullptr) levelParam->detachFromCurrentValue();
        notifyListenersOfDeletion();
    }

    static const char* getPluginName() { return "Pedal: Tube Overdrive"; }
    static inline const char* xmlTypeName = "tcs_pedal_overdrive";

    juce::String getName() const override               { return getPluginName(); }
    juce::String getPluginType() override               { return xmlTypeName; }
    juce::String getSelectableDescription() override    { return getName(); }
    bool takesAudioInput() override                     { return true; }
    bool producesAudioWhenNoAudioInput() override       { return false; }
    bool canBeAddedToRack() override                    { return true; }

    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr)  { ins->add ("Audio In L"); ins->add ("Audio In R"); }
        if (outs != nullptr) { outs->add ("Audio Out L"); outs->add ("Audio Out R"); }
    }

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (te::ChannelConfiguration::stereo(),
                                                   te::ChannelConfiguration::stereo());
    }

    int getNumOutputChannelsGivenInputs (int) override  { return 2; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        clampedSampleRate = std::max (8000.0, info.sampleRate);
        lpfL = lpfR = 0.0f;
        isReady = true;
    }

    void deinitialise() override { isReady = false; lpfL = lpfR = 0.0f; }
    void reset() override { lpfL = lpfR = 0.0f; }

    void restorePluginStateFromValueTree (const juce::ValueTree& v) override
    {
        if (v.hasProperty ("drive")) driveValue = static_cast<float> (v.getProperty ("drive"));
        if (v.hasProperty ("tone"))  toneValue  = static_cast<float> (v.getProperty ("tone"));
        if (v.hasProperty ("level")) levelValue = static_cast<float> (v.getProperty ("level"));
        if (driveParam != nullptr) driveParam->updateFromAttachedValue();
        if (toneParam != nullptr)  toneParam->updateFromAttachedValue();
        if (levelParam != nullptr) levelParam->updateFromAttachedValue();
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // P-09: callee-side denormal guard for calls outside Tracktion's
        // device callback (smoke tests, offline renderer). Whether the
        // offline renderer itself disables denormals is unverified —
        // this guard is what covers those calls, not the renderer.
        juce::ScopedNoDenormals noDenormals;
        if (! isReady || fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() < 1 || fc.bufferNumSamples <= 0
            || fc.bufferStartSample < 0 || fc.bufferStartSample + fc.bufferNumSamples > fc.destBuffer->getNumSamples())
            return;

        const float drv = driveParam->getCurrentValue();
        const float hz  = juce::jlimit (400.0f, 12000.0f, toneParam->getCurrentValue());
        const float lvl = levelParam->getCurrentValue();
        const float alpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * static_cast<double> (hz) / clampedSampleRate));

        // P-03: the bias constant tanh(0.08f) is the same every sample —
        // hoist it out of the loop (bit-identical: same float value).
        const float tanhBias = std::tanh (0.08f);

        float* chL = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
        float* chR = (fc.destBuffer->getNumChannels() >= 2) ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr;

        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            const float sL = std::tanh (chL[i] * drv + 0.08f) - tanhBias;
            lpfL += alpha * (sL - lpfL);
            chL[i] = lpfL * lvl;

            if (chR != nullptr)
            {
                const float sR = std::tanh (chR[i] * drv + 0.08f) - tanhBias;
                lpfR += alpha * (sR - lpfR);
                chR[i] = lpfR * lvl;
            }
        }
    }

    te::AutomatableParameter::Ptr driveParam, toneParam, levelParam;
    juce::CachedValue<float> driveValue, toneValue, levelValue;

private:
    double clampedSampleRate = 44100.0;
    float lpfL = 0.0f, lpfR = 0.0f;
    bool isReady = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalOverdrivePlugin)
};

class PedalChorusPlugin : public te::Plugin
{
public:
    explicit PedalChorusPlugin (te::PluginCreationInfo info) : te::Plugin (info)
    {
        rateParam  = addParam ("rate",  "Rate (Hz)", { 0.1f, 5.0f });
        depthParam = addParam ("depth", "Depth",     { 0.0f, 1.0f });
        mixParam   = addParam ("mix",   "Mix",       { 0.0f, 1.0f });

        rateValue.referTo  (state, juce::Identifier ("rate"),  nullptr, 1.2f);
        depthValue.referTo (state, juce::Identifier ("depth"), nullptr, 0.45f);
        mixValue.referTo   (state, juce::Identifier ("mix"),   nullptr, 0.50f);

        rateParam->attachToCurrentValue  (rateValue);
        depthParam->attachToCurrentValue (depthValue);
        mixParam->attachToCurrentValue   (mixValue);
    }

    ~PedalChorusPlugin() override
    {
        if (rateParam != nullptr)  rateParam->detachFromCurrentValue();
        if (depthParam != nullptr) depthParam->detachFromCurrentValue();
        if (mixParam != nullptr)   mixParam->detachFromCurrentValue();
        notifyListenersOfDeletion();
    }

    static const char* getPluginName() { return "Pedal: Analog Chorus"; }
    static inline const char* xmlTypeName = "tcs_pedal_chorus";

    juce::String getName() const override               { return getPluginName(); }
    juce::String getPluginType() override               { return xmlTypeName; }
    juce::String getSelectableDescription() override    { return getName(); }
    bool takesAudioInput() override                     { return true; }
    bool producesAudioWhenNoAudioInput() override       { return false; }
    bool canBeAddedToRack() override                    { return true; }

    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr)  { ins->add ("Audio In L"); ins->add ("Audio In R"); }
        if (outs != nullptr) { outs->add ("Audio Out L"); outs->add ("Audio Out R"); }
    }

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (te::ChannelConfiguration::stereo(),
                                                   te::ChannelConfiguration::stereo());
    }

    int getNumOutputChannelsGivenInputs (int) override  { return 2; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        clampedSampleRate = std::max (8000.0, info.sampleRate);
        ringSize = static_cast<size_t> (std::max (128, static_cast<int> (clampedSampleRate * 0.05) + 16));
        ringL.assign (ringSize, 0.0f);
        ringR.assign (ringSize, 0.0f);
        writePos = 0;
        lfoPhase = 0.0;
    }

    void deinitialise() override { ringL.clear(); ringR.clear(); ringSize = 0; writePos = 0; }
    void reset() override { std::fill (ringL.begin(), ringL.end(), 0.0f); std::fill (ringR.begin(), ringR.end(), 0.0f); writePos = 0; lfoPhase = 0.0; }

    void restorePluginStateFromValueTree (const juce::ValueTree& v) override
    {
        if (v.hasProperty ("rate"))  rateValue  = static_cast<float> (v.getProperty ("rate"));
        if (v.hasProperty ("depth")) depthValue = static_cast<float> (v.getProperty ("depth"));
        if (v.hasProperty ("mix"))   mixValue   = static_cast<float> (v.getProperty ("mix"));
        if (rateParam != nullptr)  rateParam->updateFromAttachedValue();
        if (depthParam != nullptr) depthParam->updateFromAttachedValue();
        if (mixParam != nullptr)   mixParam->updateFromAttachedValue();
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // P-09: callee-side denormal guard for calls outside Tracktion's
        // device callback (smoke tests, offline renderer). Whether the
        // offline renderer itself disables denormals is unverified —
        // this guard is what covers those calls, not the renderer.
        juce::ScopedNoDenormals noDenormals;
        if (ringSize < 16 || ringL.size() < ringSize || ringR.size() < ringSize
            || fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() < 1 || fc.bufferNumSamples <= 0
            || fc.bufferStartSample < 0 || fc.bufferStartSample + fc.bufferNumSamples > fc.destBuffer->getNumSamples())
            return;

        const double rateHz = static_cast<double> (rateParam->getCurrentValue());
        const double depthMs = 0.008 * static_cast<double> (depthParam->getCurrentValue());
        const float wet = juce::jlimit (0.0f, 1.0f, mixParam->getCurrentValue());
        const float dry = 1.0f - wet;

        float* chL = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
        float* chR = (fc.destBuffer->getNumChannels() >= 2) ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr;

        // P-03: the read tap is hoisted out of the sample loop and the
        // `% ringSize` divisions are gone. The ring is NOT power-of-two
        // (ringSize = max(128, sampleRate * 0.05 + 16)), so the wrap is a
        // conditional instead: `pos` is provably in [0, ringSize) after the
        // existing clamp + conditional add, so i0 needs no modulo at all
        // and only i1 (i0 + 1) needs the conditional wrap. Bit-identical
        // output: same indices, same interpolation.
        auto readTap = [this] (const std::vector<float>& buf, double delaySamp) -> float
        {
            const double clamped = juce::jlimit (1.0, static_cast<double> (ringSize - 3), delaySamp);
            double pos = static_cast<double> (writePos) - clamped;
            if (pos < 0.0) pos += static_cast<double> (ringSize);
            const size_t i0 = static_cast<size_t> (pos);
            const size_t i1 = (i0 + 1 < ringSize) ? i0 + 1 : 0;
            const float frac = static_cast<float> (pos - std::floor (pos));
            return buf[i0] + frac * (buf[i1] - buf[i0]);
        };

        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            const float inL = chL[i];
            const float inR = (chR != nullptr) ? chR[i] : inL;
            ringL[writePos] = inL;
            ringR[writePos] = inR;

            lfoPhase += rateHz / clampedSampleRate;
            if (lfoPhase >= 1.0) lfoPhase -= 1.0;

            const double delL = clampedSampleRate * (0.012 + depthMs * std::sin (lfoPhase * juce::MathConstants<double>::twoPi));
            const double delR = clampedSampleRate * (0.012 + depthMs * std::cos (lfoPhase * juce::MathConstants<double>::twoPi));

            chL[i] = dry * inL + wet * readTap (ringL, delL);
            if (chR != nullptr)
                chR[i] = dry * inR + wet * readTap (ringR, delR);

            writePos = (writePos + 1) % ringSize;
        }
    }

    te::AutomatableParameter::Ptr rateParam, depthParam, mixParam;
    juce::CachedValue<float> rateValue, depthValue, mixValue;

private:
    double clampedSampleRate = 44100.0;
    std::vector<float> ringL, ringR;
    size_t ringSize = 0, writePos = 0;
    double lfoPhase = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalChorusPlugin)
};

class PedalDelayPlugin : public te::Plugin
{
public:
    explicit PedalDelayPlugin (te::PluginCreationInfo info) : te::Plugin (info)
    {
        timeMsParam   = addParam ("timeMs",   "Time (ms)", { 40.0f, 950.0f });
        feedbackParam = addParam ("feedback", "Feedback",  { 0.0f,  0.88f });
        mixParam      = addParam ("mix",      "Mix",       { 0.0f,  1.0f });

        timeMsValue.referTo   (state, juce::Identifier ("timeMs"),   nullptr, 320.0f);
        feedbackValue.referTo (state, juce::Identifier ("feedback"), nullptr, 0.38f);
        mixValue.referTo      (state, juce::Identifier ("mix"),      nullptr, 0.35f);

        timeMsParam->attachToCurrentValue   (timeMsValue);
        feedbackParam->attachToCurrentValue (feedbackValue);
        mixParam->attachToCurrentValue      (mixValue);
    }

    ~PedalDelayPlugin() override
    {
        if (timeMsParam != nullptr)   timeMsParam->detachFromCurrentValue();
        if (feedbackParam != nullptr) feedbackParam->detachFromCurrentValue();
        if (mixParam != nullptr)      mixParam->detachFromCurrentValue();
        notifyListenersOfDeletion();
    }

    static const char* getPluginName() { return "Pedal: Stereo Delay"; }
    static inline const char* xmlTypeName = "tcs_pedal_delay";

    juce::String getName() const override               { return getPluginName(); }
    juce::String getPluginType() override               { return xmlTypeName; }
    juce::String getSelectableDescription() override    { return getName(); }
    bool takesAudioInput() override                     { return true; }
    bool producesAudioWhenNoAudioInput() override       { return false; }
    bool canBeAddedToRack() override                    { return true; }

    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr)  { ins->add ("Audio In L"); ins->add ("Audio In R"); }
        if (outs != nullptr) { outs->add ("Audio Out L"); outs->add ("Audio Out R"); }
    }

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (te::ChannelConfiguration::stereo(),
                                                   te::ChannelConfiguration::stereo());
    }

    int getNumOutputChannelsGivenInputs (int) override  { return 2; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        clampedSampleRate = std::max (8000.0, info.sampleRate);
        ringSize = static_cast<size_t> (std::max (256, static_cast<int> (clampedSampleRate * 1.1) + 16));
        ringL.assign (ringSize, 0.0f);
        ringR.assign (ringSize, 0.0f);
        writePos = 0;
    }

    void deinitialise() override { ringL.clear(); ringR.clear(); ringSize = 0; writePos = 0; }
    void reset() override { std::fill (ringL.begin(), ringL.end(), 0.0f); std::fill (ringR.begin(), ringR.end(), 0.0f); writePos = 0; }

    void restorePluginStateFromValueTree (const juce::ValueTree& v) override
    {
        if (v.hasProperty ("timeMs"))   timeMsValue   = static_cast<float> (v.getProperty ("timeMs"));
        if (v.hasProperty ("feedback")) feedbackValue = static_cast<float> (v.getProperty ("feedback"));
        if (v.hasProperty ("mix"))      mixValue      = static_cast<float> (v.getProperty ("mix"));
        if (timeMsParam != nullptr)   timeMsParam->updateFromAttachedValue();
        if (feedbackParam != nullptr) feedbackParam->updateFromAttachedValue();
        if (mixParam != nullptr)      mixParam->updateFromAttachedValue();
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // P-09: callee-side denormal guard for calls outside Tracktion's
        // device callback (smoke tests, offline renderer). Whether the
        // offline renderer itself disables denormals is unverified —
        // this guard is what covers those calls, not the renderer.
        juce::ScopedNoDenormals noDenormals;
        if (ringSize < 32 || ringL.size() < ringSize || ringR.size() < ringSize
            || fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() < 1 || fc.bufferNumSamples <= 0
            || fc.bufferStartSample < 0 || fc.bufferStartSample + fc.bufferNumSamples > fc.destBuffer->getNumSamples())
            return;

        const size_t delaySamp = static_cast<size_t> (juce::jlimit (
            1, static_cast<int> (ringSize - 2),
            static_cast<int> (static_cast<double> (timeMsParam->getCurrentValue()) * 0.001 * clampedSampleRate)));
        const float fb  = juce::jlimit (0.0f, 0.88f, feedbackParam->getCurrentValue());
        const float wet = juce::jlimit (0.0f, 1.0f, mixParam->getCurrentValue());
        const float dry = 1.0f - wet;

        float* chL = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
        float* chR = (fc.destBuffer->getNumChannels() >= 2) ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr;

        // P-03: the ring is NOT power-of-two (ringSize = max(256,
        // sampleRate * 1.1 + 16)), so the per-sample `% ringSize` is
        // replaced with an incrementing read pointer + conditional wrap.
        // readPos is computed once per block from the same identity the
        // modulo expressed: (writePos + ringSize - delaySamp) % ringSize.
        // Both pointers advance in lock-step, so the delay stays constant.
        size_t readPos = (writePos >= delaySamp)
            ? writePos - delaySamp
            : writePos + ringSize - delaySamp;

        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            const float tapL = ringL[readPos];
            const float tapR = ringR[readPos];
            const float inL = chL[i];
            const float inR = (chR != nullptr) ? chR[i] : inL;

            ringL[writePos] = std::tanh (inL + tapR * fb);
            ringR[writePos] = std::tanh (inR + tapL * fb);

            chL[i] = dry * inL + wet * tapL;
            if (chR != nullptr)
                chR[i] = dry * inR + wet * tapR;

            ++writePos;
            if (writePos >= ringSize) writePos = 0;
            ++readPos;
            if (readPos >= ringSize) readPos = 0;
        }
    }

    te::AutomatableParameter::Ptr timeMsParam, feedbackParam, mixParam;
    juce::CachedValue<float> timeMsValue, feedbackValue, mixValue;

private:
    double clampedSampleRate = 44100.0;
    std::vector<float> ringL, ringR;
    size_t ringSize = 0, writePos = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalDelayPlugin)
};

class PedalReverbPlugin : public te::Plugin
{
public:
    explicit PedalReverbPlugin (te::PluginCreationInfo info) : te::Plugin (info)
    {
        roomSizeParam = addParam ("roomSize", "Room Size", { 0.1f, 0.95f });
        dampingParam  = addParam ("damping",  "Damping",   { 0.0f, 1.0f });
        mixParam      = addParam ("mix",      "Mix",       { 0.0f, 1.0f });

        roomSizeValue.referTo (state, juce::Identifier ("roomSize"), nullptr, 0.55f);
        dampingValue.referTo  (state, juce::Identifier ("damping"),  nullptr, 0.45f);
        mixValue.referTo      (state, juce::Identifier ("mix"),      nullptr, 0.30f);

        roomSizeParam->attachToCurrentValue (roomSizeValue);
        dampingParam->attachToCurrentValue  (dampingValue);
        mixParam->attachToCurrentValue      (mixValue);
    }

    ~PedalReverbPlugin() override
    {
        if (roomSizeParam != nullptr) roomSizeParam->detachFromCurrentValue();
        if (dampingParam != nullptr)  dampingParam->detachFromCurrentValue();
        if (mixParam != nullptr)      mixParam->detachFromCurrentValue();
        notifyListenersOfDeletion();
    }

    static const char* getPluginName() { return "Pedal: Spring Reverb"; }
    static inline const char* xmlTypeName = "tcs_pedal_reverb";

    juce::String getName() const override               { return getPluginName(); }
    juce::String getPluginType() override               { return xmlTypeName; }
    juce::String getSelectableDescription() override    { return getName(); }
    bool takesAudioInput() override                     { return true; }
    bool producesAudioWhenNoAudioInput() override       { return false; }
    bool canBeAddedToRack() override                    { return true; }

    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr)  { ins->add ("Audio In L"); ins->add ("Audio In R"); }
        if (outs != nullptr) { outs->add ("Audio Out L"); outs->add ("Audio Out R"); }
    }

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (te::ChannelConfiguration::stereo(),
                                                   te::ChannelConfiguration::stereo());
    }

    int getNumOutputChannelsGivenInputs (int) override  { return 2; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        reverb.setSampleRate (std::max (8000.0, info.sampleRate));
        reverb.reset();
        isReady = true;
    }

    void deinitialise() override { isReady = false; reverb.reset(); }
    void reset() override { reverb.reset(); }

    void restorePluginStateFromValueTree (const juce::ValueTree& v) override
    {
        if (v.hasProperty ("roomSize")) roomSizeValue = static_cast<float> (v.getProperty ("roomSize"));
        if (v.hasProperty ("damping"))  dampingValue  = static_cast<float> (v.getProperty ("damping"));
        if (v.hasProperty ("mix"))      mixValue      = static_cast<float> (v.getProperty ("mix"));
        if (roomSizeParam != nullptr) roomSizeParam->updateFromAttachedValue();
        if (dampingParam != nullptr)  dampingParam->updateFromAttachedValue();
        if (mixParam != nullptr)      mixParam->updateFromAttachedValue();
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // P-09: callee-side denormal guard for calls outside Tracktion's
        // device callback (smoke tests, offline renderer). Whether the
        // offline renderer itself disables denormals is unverified —
        // this guard is what covers those calls, not the renderer.
        juce::ScopedNoDenormals noDenormals;
        if (! isReady || fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() < 1 || fc.bufferNumSamples <= 0
            || fc.bufferStartSample < 0 || fc.bufferStartSample + fc.bufferNumSamples > fc.destBuffer->getNumSamples())
            return;

        juce::Reverb::Parameters p;
        p.roomSize = juce::jlimit (0.1f, 0.95f, roomSizeParam->getCurrentValue());
        p.damping  = juce::jlimit (0.0f, 1.0f, dampingParam->getCurrentValue());
        p.wetLevel = juce::jlimit (0.0f, 1.0f, mixParam->getCurrentValue());
        p.dryLevel = 1.0f - p.wetLevel;
        p.width    = 0.85f;
        reverb.setParameters (p);

        float* chL = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
        if (fc.destBuffer->getNumChannels() >= 2)
            reverb.processStereo (chL, fc.destBuffer->getWritePointer (1, fc.bufferStartSample), fc.bufferNumSamples);
        else
            reverb.processMono (chL, fc.bufferNumSamples);
    }

    te::AutomatableParameter::Ptr roomSizeParam, dampingParam, mixParam;
    juce::CachedValue<float> roomSizeValue, dampingValue, mixValue;

private:
    juce::Reverb reverb;
    bool isReady = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalReverbPlugin)
};

class PedalCabSimPlugin : public te::Plugin
{
public:
    explicit PedalCabSimPlugin (te::PluginCreationInfo info) : te::Plugin (info)
    {
        lowCutParam  = addParam ("lowCut",  "Cab Low Cut (Hz)",  { 60.0f, 220.0f });
        highCutParam = addParam ("highCut", "Cab High Cut (Hz)", { 2400.0f, 6500.0f });
        presenceParam = addParam ("presence", "Presence",        { 0.0f, 1.0f });

        lowCutValue.referTo   (state, juce::Identifier ("lowCut"),   nullptr, 95.0f);
        highCutValue.referTo  (state, juce::Identifier ("highCut"),  nullptr, 4600.0f);
        presenceValue.referTo (state, juce::Identifier ("presence"), nullptr, 0.50f);

        lowCutParam->attachToCurrentValue   (lowCutValue);
        highCutParam->attachToCurrentValue  (highCutValue);
        presenceParam->attachToCurrentValue (presenceValue);
    }

    ~PedalCabSimPlugin() override
    {
        if (lowCutParam != nullptr)   lowCutParam->detachFromCurrentValue();
        if (highCutParam != nullptr)  highCutParam->detachFromCurrentValue();
        if (presenceParam != nullptr) presenceParam->detachFromCurrentValue();
        notifyListenersOfDeletion();
    }

    static const char* getPluginName() { return "Pedal: 4x12 Cab Sim"; }
    static inline const char* xmlTypeName = "tcs_pedal_cabsim";

    juce::String getName() const override               { return getPluginName(); }
    juce::String getPluginType() override               { return xmlTypeName; }
    juce::String getSelectableDescription() override    { return getName(); }
    bool takesAudioInput() override                     { return true; }
    bool producesAudioWhenNoAudioInput() override       { return false; }
    bool canBeAddedToRack() override                    { return true; }

    void getChannelNames (juce::StringArray* ins, juce::StringArray* outs) override
    {
        if (ins != nullptr)  { ins->add ("Audio In L"); ins->add ("Audio In R"); }
        if (outs != nullptr) { outs->add ("Audio Out L"); outs->add ("Audio Out R"); }
    }

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (te::ChannelConfiguration::stereo(),
                                                   te::ChannelConfiguration::stereo());
    }

    int getNumOutputChannelsGivenInputs (int) override  { return 2; }

    void initialise (const te::PluginInitialisationInfo& info) override
    {
        clampedSampleRate = std::max (8000.0, info.sampleRate);
        hpL = hpR = lpL = lpR = 0.0f;
        isReady = true;
    }

    void deinitialise() override { isReady = false; hpL = hpR = lpL = lpR = 0.0f; }
    void reset() override { hpL = hpR = lpL = lpR = 0.0f; }

    void restorePluginStateFromValueTree (const juce::ValueTree& v) override
    {
        if (v.hasProperty ("lowCut"))   lowCutValue   = static_cast<float> (v.getProperty ("lowCut"));
        if (v.hasProperty ("highCut"))  highCutValue  = static_cast<float> (v.getProperty ("highCut"));
        if (v.hasProperty ("presence")) presenceValue = static_cast<float> (v.getProperty ("presence"));
        if (lowCutParam != nullptr)   lowCutParam->updateFromAttachedValue();
        if (highCutParam != nullptr)  highCutParam->updateFromAttachedValue();
        if (presenceParam != nullptr) presenceParam->updateFromAttachedValue();
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // P-09: callee-side denormal guard for calls outside Tracktion's
        // device callback (smoke tests, offline renderer). Whether the
        // offline renderer itself disables denormals is unverified —
        // this guard is what covers those calls, not the renderer.
        juce::ScopedNoDenormals noDenormals;
        if (! isReady || fc.destBuffer == nullptr || fc.destBuffer->getNumChannels() < 1 || fc.bufferNumSamples <= 0
            || fc.bufferStartSample < 0 || fc.bufferStartSample + fc.bufferNumSamples > fc.destBuffer->getNumSamples())
            return;

        const float hpAlpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * static_cast<double> (lowCutParam->getCurrentValue()) / clampedSampleRate));
        const float lpAlpha = static_cast<float> (1.0 - std::exp (-juce::MathConstants<double>::twoPi * static_cast<double> (highCutParam->getCurrentValue()) / clampedSampleRate));
        const float pres = 1.0f + 0.35f * presenceParam->getCurrentValue();

        float* chL = fc.destBuffer->getWritePointer (0, fc.bufferStartSample);
        float* chR = (fc.destBuffer->getNumChannels() >= 2) ? fc.destBuffer->getWritePointer (1, fc.bufferStartSample) : nullptr;

        for (int i = 0; i < fc.bufferNumSamples; ++i)
        {
            hpL += hpAlpha * (chL[i] - hpL);
            const float hOutL = chL[i] - hpL;
            lpL += lpAlpha * (hOutL - lpL);
            chL[i] = std::tanh (lpL * pres);

            if (chR != nullptr)
            {
                hpR += hpAlpha * (chR[i] - hpR);
                const float hOutR = chR[i] - hpR;
                lpR += lpAlpha * (hOutR - lpR);
                chR[i] = std::tanh (lpR * pres);
            }
        }
    }

    te::AutomatableParameter::Ptr lowCutParam, highCutParam, presenceParam;
    juce::CachedValue<float> lowCutValue, highCutValue, presenceValue;

private:
    double clampedSampleRate = 44100.0;
    float hpL = 0.0f, hpR = 0.0f, lpL = 0.0f, lpR = 0.0f;
    bool isReady = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PedalCabSimPlugin)
};

inline void registerGuitarPedalPlugins (te::Engine& engine)
{
    auto& pm = engine.getPluginManager();
    pm.createBuiltInType<PedalOverdrivePlugin>();
    pm.createBuiltInType<PedalChorusPlugin>();
    pm.createBuiltInType<PedalDelayPlugin>();
    pm.createBuiltInType<PedalReverbPlugin>();
    pm.createBuiltInType<PedalCabSimPlugin>();
}
