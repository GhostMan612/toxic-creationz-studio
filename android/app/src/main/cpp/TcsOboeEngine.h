#pragma once

// WO-042: Android/Oboe audio engine for the Toxic Creationz Studio shell.
//
// Real-time rules: onAudioReady() never allocates, locks or blocks. UI edits
// arrive through atomics; the 16-step clock is the same platform-neutral
// tcs::Tr808SequencerState used by the desktop build.

#include <oboe/Oboe.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "Tr808SequencerState.h"

class TcsOboeEngine : public oboe::AudioStreamDataCallback,
                      public oboe::AudioStreamErrorCallback
{
public:
    TcsOboeEngine();
    ~TcsOboeEngine() override;

    bool start();
    void stop();
    bool isRunning() const noexcept { return running.load (std::memory_order_acquire); }

    void triggerVoice (int voiceIndex, float velocity) noexcept;
    void setBpm (double newBpm) noexcept;
    void setSwing (float swing) noexcept;
    void setSequencerPlaying (bool shouldPlay) noexcept;
    void toggleStep (int bank, int voice, int step) noexcept;
    void applyEuclidean (int bank, int voice, int pulses) noexcept;

    double getSampleRate() const noexcept { return sampleRate.load (std::memory_order_relaxed); }
    int getFramesPerBurst() const noexcept { return framesPerBurst.load (std::memory_order_relaxed); }
    std::string getAudioApiName() const;
    int getCurrentStep() const noexcept { return currentStep.load (std::memory_order_relaxed); }
    float getPeakLevelDb() const noexcept { return peakDb.load (std::memory_order_relaxed); }
    std::string getTelemetryJson() const;

    oboe::DataCallbackResult onAudioReady (oboe::AudioStream* stream, void* audioData,
                                           int32_t numFrames) override;
    void onErrorAfterClose (oboe::AudioStream* stream, oboe::Result error) override;

    tcs::Tr808SequencerState& getSequencer() noexcept { return sequencer; }

private:
    static constexpr int kNumSynthVoices = 8;

    struct Voice
    {
        double phase = 0.0;
        double age = 0.0;
        double env = 0.0;
        double noiseLp = 0.0;
        double oscPhase[6] {};
        std::uint32_t noiseState = 0x9e3779b9u;
        bool active = false;
    };

    void trigger (int voiceIndex, float velocity) noexcept;
    void triggerNote (int midiNote, float velocity) noexcept;
    void renderDampedSine (Voice& v, float& out, float startHz, float endHz,
                           float decaySec, float sampleInc) noexcept;
    void renderSnare (Voice& v, float& out, float sampleInc) noexcept;
    void renderHat (Voice& v, float& out, float sampleInc) noexcept;
    void renderClap (Voice& v, float& out, float sampleInc) noexcept;
    static float nextNoise (Voice& v) noexcept;

    std::shared_ptr<oboe::AudioStream> stream;
    mutable std::mutex streamMutex;
    std::atomic<bool> running { false };
    std::atomic<bool> restartRequested { false };
    std::atomic<double> sampleRate { 48000.0 };
    std::atomic<int> framesPerBurst { 0 };
    std::atomic<int> audioApi { 0 }; // 0 unknown, 1 AAudio, 2 OpenSL ES
    std::atomic<int> currentStep { -1 };
    std::atomic<float> peakDb { -120.0f };

    std::atomic<double> bpm { 120.0 };
    std::atomic<bool> sequencerPlaying { false };
    std::atomic<int> activeBank { 0 };

    std::array<std::atomic<float>, kNumSynthVoices> pendingVelocity {};
    std::atomic<std::uint32_t> pendingTriggerMask { 0 };

    tcs::Tr808SequencerState sequencer;

    std::array<Voice, kNumSynthVoices> voices {};
    double transportBeat = 0.0;
    std::uint32_t rngSeed = 0x9e3779b9u;

    TcsOboeEngine (const TcsOboeEngine&) = delete;
    TcsOboeEngine& operator= (const TcsOboeEngine&) = delete;
};
