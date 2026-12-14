#pragma once

// WP-02: owns the desktop monitor callback (UI one-shot sounds + the
// monitor-only ADR 3-beep cue). The audio callback is allocation-free; UI and
// transport state arrive through atomics, never through direct cross-thread reads.

#include <juce_audio_devices/juce_audio_devices.h>

#include <atomic>

#include "ScriptPrompterComponent.h"
#include "UiSoundService.h"

class StudioMonitorService : public juce::AudioIODeviceCallback
{
public:
    StudioMonitorService (tcs::ui::UiSoundService& soundsToUse,
                          ScriptPrompterComponent& prompterToUse);
    ~StudioMonitorService() override;

    void registerWith (juce::AudioDeviceManager& deviceManager);
    void unregister();

    /** Called from the message thread (timer): publishes the transport cursor. */
    void setTransport (double positionSeconds, bool isPlaying) noexcept;

    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                          int numInputChannels,
                                          float* const* outputs,
                                          int numOutputs,
                                          int numSamples,
                                          const juce::AudioIODeviceCallbackContext& context) override;

private:
    tcs::ui::UiSoundService& sounds;
    ScriptPrompterComponent& prompter;
    juce::AudioDeviceManager* deviceManager = nullptr;
    std::atomic<double> transportSec { 0.0 };
    std::atomic<bool> transportPlaying { false };
    double sampleRate { 44100.0 };
    bool registered = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StudioMonitorService)
};
