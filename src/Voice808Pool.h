#pragma once

// Spec 01 — 808 voice stack: the fixed voice pool (Surge/Vital shape).
//
// Pre-allocated, fixed-size, no audio-thread allocation: 64 slots
// (recorded default, Glenn's call to change), each holding one
// DrumVoice plus its trigger order. Free/active tracking is a plain
// `occupied` flag per slot — the pool never grows, never shrinks, and
// never allocates. A voice that self-ends clears its slot's flag during
// render, so the slot returns to the free set with no message-thread
// action (one-shot self-end, AC-5).
//
// Header-only: the pool is plain data + small inline scans, compiled
// into the engine TU.

#include "DrumVoice.h"

#include <array>
#include <cstdint>

namespace tcs
{

struct Voice808PoolSlot
{
    DrumVoice voice {};
    bool occupied = false;
    std::uint64_t triggerOrder = 0; // lower == triggered earlier
};

class Voice808Pool
{
public:
    static constexpr int kPoolSize = 64; // recorded default

    [[nodiscard]] int findFreeSlot() const noexcept
    {
        for (int i = 0; i < kPoolSize; ++i)
            if (! slots[static_cast<std::size_t> (i)].occupied)
                return i;
        return -1;
    }

    [[nodiscard]] int activeCount() const noexcept
    {
        int count = 0;
        for (const auto& slot : slots)
            if (slot.occupied)
                ++count;
        return count;
    }

    [[nodiscard]] bool isTypeActive (Drum808Type type) const noexcept
    {
        for (const auto& slot : slots)
            if (slot.occupied && slot.voice.type == type && slot.voice.isActive())
                return true;
        return false;
    }

    void reset() noexcept
    {
        slots = {};
        nextTriggerOrder = 1;
    }

    std::array<Voice808PoolSlot, kPoolSize> slots {};
    std::uint64_t nextTriggerOrder = 1;
};

} // namespace tcs
