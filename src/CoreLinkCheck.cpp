#include "AutomationManager.h"
#include "CoreIsolationCheck.h"

//==============================================================================
// Link-closure anchor (O-M1).
//
// tcs_core is a STATIC library: archiving never resolves symbols, so a core
// TU can call a function whose TU is not in the core and the failure only
// surfaces at the Android shell's first .so link — which does not exist yet.
// That is exactly what happened: AudioToMidiTranscriber.cpp calls
// AutomationManager::getInsertIndexBeforeTerminalPlugins(), and
// AutomationManager.cpp was not in tcs_core.
//
// This TU exists only so the tcs_core_link_check SHARED target has something
// to link: that target whole-archive-links tcs_core, so every core object is
// pulled in and any undefined TCS symbol fails the link HERE, in CI, instead
// of at the shell. The anchor itself references the one symbol that used to
// dangle, plus the core type ids, as belt-and-braces.
//==============================================================================
namespace tcs
{
namespace core
{
    int linkCheckAnchor()
    {
        const auto* insertIndexFn = &AutomationManager::getInsertIndexBeforeTerminalPlugins;
        const auto ids = getCoreTypeIds();
        return (insertIndexFn != nullptr && ids.complete()) ? 1 : 0;
    }
}
}
