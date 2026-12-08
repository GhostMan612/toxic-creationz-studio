#pragma once

#include <juce_core/juce_core.h>

namespace tcs
{
namespace core
{
    struct CoreTypeIds
    {
        juce::String tr808;
        juce::String sampler;
        juce::String tape;
        juce::String sidechain;
        juce::String vocal;
        juce::String transcriber;
        juce::String guitarTab;
        juce::String pedalOverdrive;
        juce::String pedalChorus;
        juce::String pedalDelay;
        juce::String pedalReverb;
        juce::String pedalCabSim;
        juce::String fxAnalyzer;
        juce::String mixCdBlender;
        juce::String autoPitch;

        bool complete() const noexcept
        {
            return tr808.isNotEmpty() && sampler.isNotEmpty() && tape.isNotEmpty()
                && sidechain.isNotEmpty() && vocal.isNotEmpty() && transcriber.isNotEmpty()
                && guitarTab.isNotEmpty() && pedalOverdrive.isNotEmpty()
                && pedalChorus.isNotEmpty() && pedalDelay.isNotEmpty()
                && pedalReverb.isNotEmpty() && pedalCabSim.isNotEmpty()
                && fxAnalyzer.isNotEmpty() && mixCdBlender.isNotEmpty()
                && autoPitch.isNotEmpty();
        }
    };

    /** Stable, VST3-free identity of the platform-neutral DSP/engine boundary. */
    CoreTypeIds getCoreTypeIds();

    /** Audio backend name for this build (O-m6): "WASAPI" / "CoreAudio" /
        "Oboe" / "ALSA/JACK" from PlatformConfig.h. Core-side so the Android
        shell can read it without a desktop-only TU — the macro's only
        consumer used to be the WO-020 smoke block in Main.cpp. */
    juce::String getAudioBackendName();
}
}
