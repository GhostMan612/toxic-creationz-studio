#include "TcsOboeEngine.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace
{
constexpr double kTwoPi = 6.283185307179586;
constexpr double kPi = 3.141592653589793;
}

//==============================================================================
TcsOboeEngine::TcsOboeEngine()
{
    for (auto& velocity : pendingVelocity)
        velocity.store (0.0f, std::memory_order_relaxed);
}

TcsOboeEngine::~TcsOboeEngine()
{
    stop();
}

bool TcsOboeEngine::start()
{
    const std::lock_guard<std::mutex> lock (streamMutex);

    if (stream != nullptr)
        return true;

    oboe::AudioStreamBuilder builder;
    builder.setDirection (oboe::Direction::Output)
        ->setPerformanceMode (oboe::PerformanceMode::LowLatency)
        ->setSharingMode (oboe::SharingMode::Exclusive)
        ->setFormat (oboe::AudioFormat::Float)
        ->setChannelCount (oboe::ChannelCount::Stereo)
        ->setSampleRate (48000)
        ->setDataCallback (this)
        ->setErrorCallback (this);

    const auto result = builder.openStream (stream);

    if (result != oboe::Result::OK || stream == nullptr)
    {
        stream.reset();
        return false;
    }

    sampleRate.store (static_cast<double> (stream->getSampleRate()), std::memory_order_relaxed);
    framesPerBurst.store (stream->getFramesPerBurst(), std::memory_order_relaxed);
    audioApi.store (stream->getAudioApi() == oboe::AudioApi::AAudio ? 1 : 2, std::memory_order_relaxed);

    if (stream->requestStart() != oboe::Result::OK)
    {
        stream->close();
        stream.reset();
        return false;
    }

    transportBeat = 0.0;
    running.store (true, std::memory_order_release);
    return true;
}

void TcsOboeEngine::stop()
{
    const std::lock_guard<std::mutex> lock (streamMutex);

    if (stream != nullptr)
    {
        stream->requestStop();
        stream->close();
        stream.reset();
    }

    running.store (false, std::memory_order_release);
}

std::string TcsOboeEngine::getAudioApiName() const
{
    switch (audioApi.load (std::memory_order_relaxed))
    {
        case 1:  return "AAudio";
        case 2:  return "OpenSLES";
        default: return "Unknown";
    }
}

//==============================================================================
void TcsOboeEngine::triggerVoice (int voiceIndex, float velocity) noexcept
{
    const int voice = std::clamp (voiceIndex, 0, kNumSynthVoices - 1);
    pendingVelocity[static_cast<std::size_t> (voice)].store (std::clamp (velocity, 0.0f, 1.0f),
                                                            std::memory_order_relaxed);
    pendingTriggerMask.fetch_or (1u << static_cast<unsigned> (voice), std::memory_order_release);
}

void TcsOboeEngine::setBpm (double newBpm) noexcept
{
    bpm.store (std::clamp (newBpm, 60.0, 200.0), std::memory_order_relaxed);
}

void TcsOboeEngine::setSwing (float swing) noexcept
{
    sequencer.setSwing (activeBank.load (std::memory_order_relaxed), swing);
}

void TcsOboeEngine::setSequencerPlaying (bool shouldPlay) noexcept
{
    sequencerPlaying.store (shouldPlay, std::memory_order_relaxed);
}

void TcsOboeEngine::toggleStep (int bank, int voice, int step) noexcept
{
    sequencer.toggleStep (bank, voice, step);
}

void TcsOboeEngine::applyEuclidean (int bank, int voice, int pulses) noexcept
{
    sequencer.applyEuclidean (bank, voice, pulses);
}

//==============================================================================
void TcsOboeEngine::trigger (int voiceIndex, float velocity) noexcept
{
    auto& voice = voices[static_cast<std::size_t> (voiceIndex)];
    voice = Voice {};
    rngSeed = rngSeed * 1664525u + 1013904223u;
    voice.noiseState = rngSeed != 0u ? rngSeed : 0x9e3779b9u;
    voice.env = std::clamp (static_cast<double> (velocity), 0.0, 1.0);
    voice.active = voice.env > 0.0;
}

void TcsOboeEngine::triggerNote (int midiNote, float velocity) noexcept
{
    int voice = -1;

    switch (midiNote)
    {
        case 36: voice = 0; break; // BD
        case 38: voice = 1; break; // SD
        case 41: voice = 2; break; // LT
        case 45: voice = 3; break; // MT
        case 48: voice = 4; break; // HT
        case 37: voice = 5; break; // RS
        case 39: voice = 6; break; // CP
        case 42:
        case 46: voice = 7; break; // CH / OH
        default: break;
    }

    if (voice >= 0)
        trigger (voice, velocity);
}

float TcsOboeEngine::nextNoise (Voice& v) noexcept
{
    v.noiseState ^= v.noiseState << 13;
    v.noiseState ^= v.noiseState >> 17;
    v.noiseState ^= v.noiseState << 5;
    return static_cast<float> (static_cast<std::int32_t> (v.noiseState)) / 2147483648.0f;
}

void TcsOboeEngine::renderDampedSine (Voice& v, float& out, float startHz, float endHz,
                                     float decaySec, float sampleInc) noexcept
{
    if (! v.active)
        return;

    const float ratio = std::exp (-static_cast<float> (v.age) * 40.0f);
    const float hz = endHz + (startHz - endHz) * ratio;
    v.phase += static_cast<double> (hz * sampleInc);

    if (v.phase >= kTwoPi)
        v.phase -= kTwoPi;

    const float env = static_cast<float> (std::exp (-3.0 * v.age / std::max (0.01, static_cast<double> (decaySec))));
    out += static_cast<float> (std::sin (v.phase)) * env * static_cast<float> (v.env);

    v.age += sampleInc;
    if (v.age > static_cast<double> (decaySec) * 3.0 || v.env < 0.0001)
        v.active = false;
}

void TcsOboeEngine::renderSnare (Voice& v, float& out, float sampleInc) noexcept
{
    if (! v.active)
        return;

    v.phase += kTwoPi * (180.0 * sampleInc);
    if (v.phase >= kTwoPi)
        v.phase -= kTwoPi;

    const float body = static_cast<float> (std::sin (v.phase)) * 0.65f
                     + static_cast<float> (std::sin (v.phase * 1.8333)) * 0.35f;
    v.noiseLp += 0.04 * (static_cast<double> (nextNoise (v)) - v.noiseLp);
    const float noise = nextNoise (v) - static_cast<float> (v.noiseLp);
    out += (body * 0.65f + noise * 0.85f) * static_cast<float> (std::exp (-14.0 * v.age)) * static_cast<float> (v.env);

    v.age += sampleInc;
    if (v.age > 1.2)
        v.active = false;
}

void TcsOboeEngine::renderHat (Voice& v, float& out, float sampleInc) noexcept
{
    if (! v.active)
        return;

    static constexpr float oscHz[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
    float sum = 0.0f;

    for (int k = 0; k < 6; ++k)
    {
        v.oscPhase[k] += kTwoPi * (static_cast<double> (oscHz[k]) * sampleInc);
        if (v.oscPhase[k] >= kTwoPi)
            v.oscPhase[k] -= kTwoPi;
        sum += v.oscPhase[k] < kPi ? 1.0f : -1.0f;
    }

    v.noiseLp += 0.28 * (static_cast<double> (sum * (1.0f / 6.0f)) - v.noiseLp);
    const float hp = sum * (1.0f / 6.0f) - static_cast<float> (v.noiseLp);
    out += std::tanh (2.6f * hp) * 0.72f
         * static_cast<float> (std::exp (-3.0 * v.age / 0.14)) * static_cast<float> (v.env);

    v.age += sampleInc;
    if (v.age > 0.42)
        v.active = false;
}

void TcsOboeEngine::renderClap (Voice& v, float& out, float sampleInc) noexcept
{
    if (! v.active)
        return;

    v.noiseLp += 0.55 * (static_cast<double> (nextNoise (v)) - v.noiseLp);
    const float noise = nextNoise (v) - static_cast<float> (v.noiseLp);
    const float t = static_cast<float> (v.age);
    const float burst = std::exp (-t * 90.0f)
                      + 0.70f * std::exp (-std::max (0.0f, t - 0.012f) * 120.0f)
                      + 0.50f * std::exp (-std::max (0.0f, t - 0.024f) * 140.0f);
    out += noise * burst * static_cast<float> (v.env) * 0.8f;

    v.age += sampleInc;
    if (v.age > 0.3)
        v.active = false;
}

//==============================================================================
oboe::DataCallbackResult TcsOboeEngine::onAudioReady (oboe::AudioStream*, void* audioData,
                                                     int32_t numFrames)
{
    auto* out = static_cast<float*> (audioData);
    const int n = static_cast<int> (numFrames);

    if (out == nullptr || n <= 0)
        return oboe::DataCallbackResult::Continue;

    std::fill (out, out + static_cast<std::size_t> (n) * 2u, 0.0f);

    const double sr = sampleRate.load (std::memory_order_relaxed);
    const double currentBpm = bpm.load (std::memory_order_relaxed);
    const float sampleInc = sr > 0.0 ? static_cast<float> (1.0 / sr) : 0.0f;

    const std::uint32_t padMask = pendingTriggerMask.exchange (0u, std::memory_order_acq_rel);
    for (int voice = 0; voice < kNumSynthVoices; ++voice)
        if ((padMask & (1u << static_cast<unsigned> (voice))) != 0u)
            trigger (voice, pendingVelocity[static_cast<std::size_t> (voice)].load (std::memory_order_relaxed));

    std::array<tcs::Tr808TriggerEvent, tcs::Tr808SequencerState::kMaxEvents> events {};
    int numEvents = 0;

    if (sequencerPlaying.load (std::memory_order_relaxed) && sr > 0.0)
    {
        const double startBeat = transportBeat;
        const double endBeat = startBeat + static_cast<double> (n) * currentBpm / (60.0 * sr);
        numEvents = sequencer.evaluateBlock (startBeat, endBeat, currentBpm, sr, n,
                                             activeBank.load (std::memory_order_relaxed), events);
        currentStep.store (sequencer.getPlayheadStep(), std::memory_order_relaxed);
        transportBeat = std::fmod (endBeat, 16.0);
    }

    int eventIndex = 0;
    float peak = 0.0f;

    for (int i = 0; i < n; ++i)
    {
        while (eventIndex < numEvents
               && events[static_cast<std::size_t> (eventIndex)].sampleOffset <= i)
        {
            const auto& event = events[static_cast<std::size_t> (eventIndex)];
            triggerNote (static_cast<int> (event.midiNote), static_cast<float> (event.velocity) / 127.0f);
            ++eventIndex;
        }

        float kick = 0.0f, snare = 0.0f, lowTom = 0.0f, midTom = 0.0f, highTom = 0.0f;
        float rim = 0.0f, clap = 0.0f, hat = 0.0f;

        renderDampedSine (voices[0], kick,    160.0f, 50.0f,  0.35f,  sampleInc);
        renderDampedSine (voices[2], lowTom,  150.0f, 95.0f,  0.25f,  sampleInc);
        renderDampedSine (voices[3], midTom,  190.0f, 130.0f, 0.20f,  sampleInc);
        renderDampedSine (voices[4], highTom, 230.0f, 165.0f, 0.16f,  sampleInc);
        renderDampedSine (voices[5], rim,     1800.0f, 1200.0f, 0.035f, sampleInc);
        renderSnare (voices[1], snare, sampleInc);
        renderClap (voices[6], clap, sampleInc);
        renderHat (voices[7], hat, sampleInc);

        const float mix = kick * 0.95f + snare * 0.62f + hat * 0.40f
                        + (lowTom + midTom + highTom) * 0.55f + rim * 0.40f + clap * 0.50f;

        out[i * 2] = mix;
        out[i * 2 + 1] = mix;
        peak = std::max (peak, std::abs (mix));
    }

    peakDb.store (peak > 1.0e-6f ? 20.0f * std::log10 (peak) : -120.0f, std::memory_order_relaxed);
    return oboe::DataCallbackResult::Continue;
}

void TcsOboeEngine::onErrorAfterClose (oboe::AudioStream*, oboe::Result error)
{
    // Oboe documents this callback as running on a non-audio thread, so it is
    // safe to reopen here after a route change (headphones, Bluetooth, ...).
    if (error == oboe::Result::ErrorDisconnected)
    {
        running.store (false, std::memory_order_release);
        restartRequested.store (true, std::memory_order_relaxed);

        if (start())
            restartRequested.store (false, std::memory_order_relaxed);
    }
}

std::string TcsOboeEngine::getTelemetryJson() const
{
    std::ostringstream out;
    out << "{\"running\":" << (isRunning() ? "true" : "false")
        << ",\"sampleRate\":" << static_cast<int> (getSampleRate())
        << ",\"framesPerBurst\":" << getFramesPerBurst()
        << ",\"audioApi\":\"" << getAudioApiName() << "\""
        << ",\"currentStep\":" << getCurrentStep()
        << ",\"peakDb\":" << getPeakLevelDb()
        << ",\"bpm\":" << bpm.load (std::memory_order_relaxed)
        << ",\"sequencerPlaying\":" << (sequencerPlaying.load (std::memory_order_relaxed) ? "true" : "false")
        << "}";
    return out.str();
}
