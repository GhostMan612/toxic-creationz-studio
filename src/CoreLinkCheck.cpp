#include "AutomationManager.h"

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
// to link: that target whole-archive-links tcs_core_own (the TCS-owned core
// objects ONLY — see CMakeLists.txt section 3b), so every core object is
// pulled in and any undefined TCS symbol fails the link HERE, in CI, instead
// of at the shell. The anchor itself references the one symbol that used to
// dangle.
//
// NOTE: the anchor must reference ONLY symbols defined in tcs_core_own (or
// in a JUCE/Tracktion module). It used to call tcs::core::getCoreTypeIds()
// too, but that function's TU (src/CoreIsolationCheck.cpp) is deliberately
// NOT in the core — it lives in tcs_core_isolation and AIDAW — so the call
// failed the very link this target exists to prove (Windows LNK2019,
// PR #72). getCoreTypeIds() is already proven by the tcs_core_isolation
// and AIDAW links; it has no place in this anchor.
//==============================================================================
namespace tcs
{
namespace core
{
    int linkCheckAnchor()
    {
        const auto* insertIndexFn = &AutomationManager::getInsertIndexBeforeTerminalPlugins;
        return (insertIndexFn != nullptr) ? 1 : 0;
    }
}
}
