#pragma once

// B-M1: TCS's EngineBehaviour. The single override that unblocks
// Tracktion's out-of-process plugin scan: the default EngineBehaviour
// returns false for canScanPluginsOutOfProcess() (Tracktion pin c629312,
// tracktion_EngineBehaviour.h:93), so even the Tracktion scan path would
// run in-process unless TCS overrides it. With this returning true,
// PluginManager::usesSeparateProcessForScanning() is true (subject to the
// useSeparateProcessForScanning property, which defaults to true), and the
// CustomScanner installed by PluginManager::initialise() scans each VST3
// in a child process — a crashing DLL kills the child, not the DAW.
// Passed to the te::Engine constructor in MainComponent.h (third argument,
// previously nullptr = default behaviour).
//
// Clean-room: this file contains no Zrythm code (Zrythm is AGPL; TCS has
// no licence) and no Tracktion code — it is a three-line subclass over the
// public Tracktion API.

#include <tracktion_engine/tracktion_engine.h>

class StudioEngineBehaviour : public te::EngineBehaviour
{
public:
    StudioEngineBehaviour() = default;

    bool canScanPluginsOutOfProcess() override { return true; }
};
