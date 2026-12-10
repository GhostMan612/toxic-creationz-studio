#pragma once

// Spec 01 — 808 voice stack: stealing policy as a separate knob
// (sfizz/Vital shape).
//
// Recorded default (Glenn's call to change): oldest first, nearest-end
// preferred. The victim is the active voice nearest the end of its
// lifetime — largest age/lifetime ratio, the one-shot analog of Surge's
// "release-stage preferred" — with ties broken by lowest trigger order
// (the oldest trigger). A stolen voice is never cut: the engine moves
// it into the fade ring for a 50-sample fast fade (Surge uber_release /
// Bespoke 50-sample-fade shape).
//
// The policy is deliberately decoupled from the pool: it ranks plain
// candidate records, so it is unit-testable without the engine and
// replaceable without touching the pool or the render path. No
// allocation, no strings, no locks.

#include <cstdint>

namespace tcs
{

struct VoiceStealCandidate
{
    float ageLifetimeRatio = 0.0f; // age / lifetime; 1.0 == at its end
    std::uint64_t triggerOrder = 0; // lower == triggered earlier == older
    int slotIndex = -1;
};

class VoiceStealingPolicy
{
public:
    // Returns the slotIndex of the victim, or -1 when there is no
    // candidate. Highest age/lifetime ratio wins; on an exact tie the
    // lowest trigger order (oldest trigger) wins.
    [[nodiscard]] static int pickVictim (const VoiceStealCandidate* candidates,
                                         int numCandidates) noexcept
    {
        if (candidates == nullptr || numCandidates <= 0)
            return -1;

        int best = -1;
        for (int i = 0; i < numCandidates; ++i)
        {
            if (candidates[static_cast<std::size_t> (i)].slotIndex < 0)
                continue;

            if (best < 0)
            {
                best = i;
                continue;
            }

            const auto& cand = candidates[static_cast<std::size_t> (i)];
            const auto& cur = candidates[static_cast<std::size_t> (best)];

            // No `==` on floats here (-Wfloat-equal is -Werror in this
            // repo): "tied" is neither-greater-nor-less, which is exact
            // equality for the tie-break's purpose.
            const bool nearerEnd = cand.ageLifetimeRatio > cur.ageLifetimeRatio;
            const bool tied = ! (cand.ageLifetimeRatio > cur.ageLifetimeRatio)
                           && ! (cand.ageLifetimeRatio < cur.ageLifetimeRatio);

            if (nearerEnd || (tied && cand.triggerOrder < cur.triggerOrder))
            {
                best = i;
            }
        }

        return best < 0 ? -1 : candidates[static_cast<std::size_t> (best)].slotIndex;
    }
};

} // namespace tcs
