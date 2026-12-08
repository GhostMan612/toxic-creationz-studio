#pragma once

#include <juce_core/juce_core.h>

//==============================================================================
// Injectable studio storage root (O-M3).
//
// Desktop default is unchanged: <Documents>/Toxic Creationz Studio, the tree
// RiffLibrary, PluginPresetManager and the RecordingManager take directory
// already used. The Android shell sets the root ONCE at startup, before any
// library / preset / take path is resolved, from getExternalFilesDir() or a
// SAF tree — JUCE's userDocumentsDirectory resolves on Android to shared
// public Documents, which a normal Play app cannot write under scoped
// storage (API 30+), and every failure there was silent.
//
// The GGUF model store is a SEPARATE root and is never the storage root:
// Documents/.Sovereign_GGUFs is the canonical GGUF path (Glenn 6 Dec ~22:13
// CST, re-confirmed 7 Dec) for MODELS only. Presets, takes and riff
// libraries live under the studio root, not under .Sovereign_GGUFs.
//
// Directory creation is never fire-and-forget: callers use
// tcs::ensureDirectory() and check the result. A false return means the
// path is unusable — surface it, do not proceed as if the files landed.
//==============================================================================
namespace tcs
{
namespace detail
{
    // Single shared override slot: the setter and the getter both go through
    // this one function-local static (an inline function's static is one
    // object program-wide), so a set in one TU is visible in every other.
    inline juce::File& studioRootOverride()
    {
        static juce::File overrideRoot;
        return overrideRoot;
    }
}

    /** Shell override for the studio storage root. Call once at startup,
        before any library / preset / take path is resolved. */
    inline void setStudioRoot (const juce::File& root)
    {
        detail::studioRootOverride() = root;
    }

    /** True once the shell has set an override root. */
    inline bool hasStudioRootOverride()
    {
        return detail::studioRootOverride() != juce::File();
    }

    /** Studio storage root: the shell override when set, otherwise
        <Documents>/Toxic Creationz Studio (unchanged desktop behaviour). */
    inline juce::File getStudioRoot()
    {
        const auto& overrideRoot = detail::studioRootOverride();

        if (overrideRoot != juce::File())
            return overrideRoot;

        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                 .getChildFile ("Toxic Creationz Studio");
    }

    /** Creates the directory (including parents) and reports success.
        JUCE File::createDirectory() returns true when the directory already
        exists or was created; false means the path is unusable. */
    inline bool ensureDirectory (const juce::File& dir)
    {
        return dir.createDirectory();
    }
}
