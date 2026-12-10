// Spec 01 — 808 voice stack: StepVoiceRouter implementation.

#include "StepVoiceRouter.h"

namespace tcs
{

bool StepVoiceRouter::noteToType (int midiNote, Drum808Type& typeOut) noexcept
{
    switch (midiNote)
    {
        case 36: typeOut = Drum808Type::Kick;      return true;
        case 38: typeOut = Drum808Type::Snare;     return true;
        case 41: typeOut = Drum808Type::LowTom;    return true;
        case 45: typeOut = Drum808Type::MidTom;    return true;
        case 48: typeOut = Drum808Type::HighTom;   return true;
        case 37: typeOut = Drum808Type::Rim;       return true;
        case 39: typeOut = Drum808Type::Clap;      return true;
        case 42: typeOut = Drum808Type::ClosedHat; return true;
        case 46: typeOut = Drum808Type::OpenHat;   return true;
        default: return false;
    }
}

int StepVoiceRouter::dispatchDue (const Tr808TriggerEvent* events, int numEvents,
                                  int& nextIndex, int sampleIndex,
                                  Voice808Engine& engine) const noexcept
{
    if (events == nullptr || numEvents <= 0)
        return 0;

    int dispatched = 0;
    while (nextIndex < numEvents
           && events[static_cast<std::size_t> (nextIndex)].sampleOffset <= sampleIndex)
    {
        const auto& ev = events[static_cast<std::size_t> (nextIndex)];
        engine.triggerNote (static_cast<int> (ev.midiNote),
                            static_cast<float> (ev.velocity) / 127.0f);
        ++nextIndex;
        ++dispatched;
    }
    return dispatched;
}

int StepVoiceRouter::dispatchAll (const Tr808TriggerEvent* events, int numEvents,
                                  Voice808Engine& engine) const noexcept
{
    if (events == nullptr || numEvents <= 0)
        return 0;

    int dispatched = 0;
    for (int i = 0; i < numEvents; ++i)
    {
        const auto& ev = events[static_cast<std::size_t> (i)];
        engine.triggerNote (static_cast<int> (ev.midiNote),
                            static_cast<float> (ev.velocity) / 127.0f);
        ++dispatched;
    }
    return dispatched;
}

} // namespace tcs
