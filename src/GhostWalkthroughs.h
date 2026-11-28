#pragma once

#include <juce_core/juce_core.h>

namespace ghost
{
struct WalkthroughStep
{
    const char* label;
    const char* method;
    const char* paramsJson;
};

struct Walkthrough
{
    const char* id;
    const char* title;
    const WalkthroughStep* steps;
    int stepCount;
};

inline const WalkthroughStep recordSteps[] = {
    { "Arm track 1", "recording.arm_track", "{\"track_index\":0,\"armed\":true}" },
    { "Enable a 1-bar count-in", "recording.set_count_in", "{\"enabled\":true,\"bars\":1}" },
    { "Start recording", "recording.start", "{}" },
    { "Export A/B/C audition", "recording.export_audition", "{\"track_index\":0}" }
};

inline const WalkthroughStep beatSteps[] = {
    { "Add a TR-808 module", "rack.add_module", "{\"rack_index\":0,\"module_type\":\"tr808\"}" },
    { "Generate 4-bar progression", "midi.generate_progression", "{\"track_index\":0,\"key\":\"C\",\"scale\":\"minor\",\"progression\":[\"i\",\"VI\",\"III\",\"VII\"]}" }
};

inline const WalkthroughStep vocalSteps[] = {
    { "Open the VO Booth", "vo.set_prompter_script", "{\"text\":\"Welcome to the booth.\"}" },
    { "Arm the vocal track", "recording.arm_track", "{\"track_index\":0,\"armed\":true}" },
    { "Punch and roll the take", "recording.punch_and_roll", "{\"track_index\":0,\"pre_roll_seconds\":2.0}" }
};

inline const WalkthroughStep exportSteps[] = {
    { "Export the stereo mixdown", "audio.export_mix", "{}" },
    { "Confirm the file in the Takes directory", "", "" }
};

inline const Walkthrough* allWalkthroughs()
{
    static const Walkthrough all[] = {
        { "record-first-take", "Record your first take", recordSteps, 4 },
        { "make-808-beat", "Make a beat with the 808 rack", beatSteps, 2 },
        { "mix-vocal-booth", "Mix a vocal with the booth", vocalSteps, 3 },
        { "export-first-mixdown", "Export your first mixdown", exportSteps, 2 }
    };
    return all;
}

inline constexpr int allWalkthroughCount() { return 4; }

inline const Walkthrough& walkthroughFor (const juce::String& question)
{
    const auto* all = allWalkthroughs();
    const auto q = question.toLowerCase();
    if (q.contains ("808") || q.contains ("beat"))      return all[1];
    if (q.contains ("vocal") || q.contains ("booth"))   return all[2];
    if (q.contains ("export") || q.contains ("mixdown")) return all[3];
    return all[0];
}
}
