#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <tracktion_engine/tracktion_engine.h>

#include "CvRackPlugins.h"
#include "GuitarPedalPlugins.h"
#include "HardwareRackPlugins.h"
#include "SidechainCompressorPlugin.h"
#include "VocalChannelPlugin.h"
#include "VocalPitchTunerPlugins.h"

namespace te = tracktion::engine;

//==============================================================================
// Factory sound preset bank, portable .trkpreset XML serializer/loader, and
// starter multi-sample kit builder for built-in Tracktion & CV plugins.
//==============================================================================
class PluginPresetManager
{
public:
    static juce::File getStudioPresetsRootDir();
    static juce::File getUserPresetsDirectory (const juce::String& pluginType);
    static juce::File getDefaultSamplerKitDirectory();

    static juce::StringArray getFactoryPresetNames (te::Plugin& plugin);
    static bool applyFactoryPreset (te::Plugin& plugin, const juce::String& presetName);

    /** Four ready-to-patch multi-plugin Character FX macros (WO-022). */
    static juce::StringArray getCharacterFxMacroNames();
    static bool applyCharacterFxMacro (te::Edit& edit, te::RackType& rack, const juce::String& macroName);

    static juce::Array<juce::File> listUserPresetFiles (te::Plugin& plugin);
    static bool savePresetToFile (te::Plugin& plugin, const juce::File& targetFile);
    static bool loadPresetFromFile (te::Plugin& plugin, const juce::File& sourceFile);

    static bool seedStarterSamplerKit (te::SamplerPlugin& sampler, const juce::File& kitDir = {});
    static bool addSampleFileToSampler (te::SamplerPlugin& sampler,
                                        const juce::File& audioFile,
                                        int rootNote = 60,
                                        int minNote = 0,
                                        int maxNote = 127,
                                        bool openEnded = false);

    /** Dropped-plugin report (O-M8): the plugin type names named in an Edit
        file's saved state that are NOT present in the loaded Edit — i.e. the
        plugins the load silently dropped. On Android that is every VST3 type
        (JUCE_PLUGINHOST_VST3=0); on desktop it is any plugin type this
        build cannot instantiate. Empty means nothing was lost. The caller
        reports the result once per session load. Coverage: audio-track
        plugin lists + rack plugin lists; the master track's plugins are
        enumerated through the audio tracks when getAudioTracks yields them.
        editState is the file's parsed ValueTree (juce::ValueTree::fromXml),
        NOT the loaded Edit's state — the loaded state has already lost the
        dropped plugins, so it cannot tell you about them. loadedEdit is a
        non-const reference only because te::getAudioTracks / getRackList
        have no const overloads; the function only reads. */
    static juce::StringArray findDroppedPluginTypes (const juce::ValueTree& editState,
                                                     te::Edit& loadedEdit);
};
