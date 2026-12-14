#include "StudioMonitorService.h"

#include "AdrCueGenerator.h"

#include <algorithm>
#include <cmath>

StudioMonitorService::StudioMonitorService (tcs::ui::UiSoundService& soundsToUse,
                                            ScriptPrompterComponent& prompterToUse)
    : sounds (soundsToUse),
      prompter (prompterToUse)
{
}

StudioMonitorService::~StudioMonitorService()
{
    unregister();
}

void StudioMonitorService::registerWith (juce::AudioDeviceManager& manager)
{
    if (registered)
        return;

    deviceManager = &manager;
    deviceManager->addAudioCallback (this);
    registered = true;
}

void StudioMonitorService::unregister()
{
    if (registered && deviceManager != nullptr)
        deviceManager->removeAudioCallback (this);

    registered = false;
    deviceManager = nullptr;
}

void StudioMonitorService::setTransport (double positionSeconds, bool isPlaying) noexcept
{
    transportSec.store (positionSeconds, std::memory_order_relaxed);
    transportPlaying.store (isPlaying, std::memory_order_release);
}

void StudioMonitorService::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    if (device != nullptr && device->getCurrentSampleRate() > 0.0)
        sampleRate = device->getCurrentSampleRate();
}

void StudioMonitorService::audioDeviceStopped() {}

void StudioMonitorService::audioDeviceIOCallbackWithContext (const float* const*, int,
                                                             float* const* outputs, int numOutputs,
                                                             int numSamples,
                                                             const juce::AudioIODeviceCallbackContext&)
{
    sounds.renderCallbackBlock (outputs, numOutputs, numSamples);

    ScriptPrompterComponent::MonitorSnapshot snapshot;
    prompter.getMonitorSnapshot (snapshot);

    if (! snapshot.enabled
        || ! transportPlaying.load (std::memory_order_acquire)
        || numOutputs <= 0
        || outputs == nullptr
        || numSamples <= 0)
        return;

    const double startCursorSec = transportSec.load (std::memory_order_relaxed);
    const double dt = 1.0 / std::max (8000.0, sampleRate);

    for (int i = 0; i < numSamples; ++i)
    {
        const float beep = tcs::vo::AdrCueGenerator::getMonitorSample (
            startCursorSec + static_cast<double> (i) * dt, snapshot.lineStartSec, snapshot.config);

        // Exact-zero test would trip -Wfloat-equal; a 1e-6f epsilon is
        // inaudible here and keeps the "cue is silent" meaning.
        if (std::abs (beep) > 1e-6f)
            for (int ch = 0; ch < numOutputs; ++ch)
                if (outputs[ch] != nullptr)
                    outputs[ch][i] += beep;
    }
}
