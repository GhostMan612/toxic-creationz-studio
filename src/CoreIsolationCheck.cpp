#include "CoreIsolationCheck.h"

#include "PlatformConfig.h"

// Platform-neutral headers only. No StudioPluginWindow / MainComponent /
// MixerComponent / ModularRackComponent / ArrangementView / PianoRollComponent.
#include "AudioToMidiTranscriber.h"
#include "HardwareRackPlugins.h"
#include "SidechainCompressorPlugin.h"
#include "GameAssetExporter.h"
#include "MusicTheoryEngine.h"
#include "RpgSoundboardPlugin.h"
#include "SfxForgeEngine.h"
#include "GuitarTabSolver.h"
#include "GuitarPedalPlugins.h"
#include "VocalChannelPlugin.h"
#include "FxFingerprintAnalyzer.h"
#include "MixCdBlender.h"
#include "VocalPitchTunerPlugins.h"
#include "Tr808SequencerState.h"

static_assert (tcs::Tr808SequencerState::kNumVoices == 8
               && tcs::Tr808SequencerState::kNumSteps == 16
               && tcs::Tr808SequencerState::kNumBanks == 4,
               "WO-040 sequencer state must stay GUI-free and fixed-size in tcs_core_isolation");

namespace tcs
{
namespace core
{
    CoreTypeIds getCoreTypeIds()
    {
        CoreTypeIds ids;
        ids.tr808      = Tr808DrumPlugin::xmlTypeName;
        ids.sampler    = VintageSamplerPlugin::xmlTypeName;
        ids.tape       = AnalogTapePlugin::xmlTypeName;
        ids.sidechain  = SidechainCompressorPlugin::xmlTypeName;
        ids.vocal      = VocalChannelPlugin::xmlTypeName;
        ids.transcriber = "AudioToMidiTranscriber";
        ids.guitarTab    = "GuitarTabSolver";
        ids.pedalOverdrive = PedalOverdrivePlugin::xmlTypeName;
        ids.pedalChorus    = PedalChorusPlugin::xmlTypeName;
        ids.pedalDelay     = PedalDelayPlugin::xmlTypeName;
        ids.pedalReverb    = PedalReverbPlugin::xmlTypeName;
        ids.pedalCabSim    = PedalCabSimPlugin::xmlTypeName;
        ids.fxAnalyzer     = "FxFingerprintAnalyzer";
        ids.mixCdBlender   = "MixCdBlender";
        ids.autoPitch      = AutoPitchPlugin::xmlTypeName;
        return ids;
    }

    juce::String getAudioBackendName()
    {
        return juce::String (TCS_AUDIO_BACKEND_NAME);
    }
}
}
