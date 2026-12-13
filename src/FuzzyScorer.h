#pragma once

// WP-01: FZF-style subsequence scorer for the command palette.
//
// Match requirement: every query character appears in order (case-insensitive).
// Ranking bonuses: consecutive runs, word boundaries, start of string,
// camelCase. Penalties: gaps between matches and leading junk.
//
// This is the audit-corrected version of the supplied draft: a valid match is
// never rejected for having a negative score, and the backtrace is explicit.

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <vector>

namespace tcs::fuzzy
{

struct FuzzyResult
{
    int score = 0;              // higher is better
    bool matched = false;
    std::vector<int> positions;  // matched character indices in the target
};

namespace detail
{
    constexpr int kMatchBase        = 10;
    constexpr int kBonusBoundary    = 20;
    constexpr int kBonusConsecutive = 12;
    constexpr int kBonusFirstChar   = 15;
    constexpr int kBonusCamel       = 10;
    constexpr int kPenaltyGap       = 5;
    constexpr int kPenaltyLeading   = 3;

    inline juce::juce_wchar lower (juce::juce_wchar c) noexcept
    {
        return juce::CharacterFunctions::toLowerCase (c);
    }

    inline bool isWordBoundary (juce::juce_wchar prev, juce::juce_wchar curr) noexcept
    {
        if (prev == 0)
            return true;

        const bool prevLower = juce::CharacterFunctions::isLowerCase (prev);
        const bool currUpper = juce::CharacterFunctions::isUpperCase (curr);
        const bool prevAlnum = juce::CharacterFunctions::isLetterOrDigit (prev);
        const bool currAlnum = juce::CharacterFunctions::isLetterOrDigit (curr);

        if (prevLower && currUpper) return true;       // camelCase
        if (! prevAlnum && currAlnum) return true;     // space / punctuation / _ / -
        if (prev == '_' || prev == '-' || prev == ' ' || prev == '.') return true;

        return false;
    }
} // namespace detail

inline FuzzyResult score (const juce::String& query, const juce::String& target)
{
    FuzzyResult result;

    if (query.isEmpty())
    {
        result.matched = true;
        return result;
    }

    if (target.isEmpty())
        return result;

    const int qLen = query.length();
    const int tLen = target.length();

    // Cheap subsequence precheck before the DP.
    {
        int q = 0;
        for (int t = 0; t < tLen && q < qLen; ++t)
            if (detail::lower (target[t]) == detail::lower (query[q]))
                ++q;

        if (q < qLen)
            return result;
    }

    if (query.equalsIgnoreCase (target))
    {
        result.matched = true;
        result.score = 10000 + qLen * 10;
        result.positions.resize (static_cast<std::size_t> (qLen));
        for (int i = 0; i < qLen; ++i)
            result.positions[static_cast<std::size_t> (i)] = i;
        return result;
    }

    constexpr int kNeg = std::numeric_limits<int>::min() / 4;

    struct Cell
    {
        Cell() noexcept : score (kNeg), prevT (-1), valid (false) {}

        int score;
        int prevT;   // previous matched target index for this path
        bool valid;
    };

    // qLen and tLen are tiny (a few hundred commands of short names), so the
    // full table is fine and keeps the backtrace exact.
    std::vector<std::vector<Cell>> dp (static_cast<std::size_t> (qLen + 1),
                                       std::vector<Cell> (static_cast<std::size_t> (tLen + 1)));

    for (int t = 0; t <= tLen; ++t)
    {
        dp[0][static_cast<std::size_t> (t)].score = 0;
        dp[0][static_cast<std::size_t> (t)].valid = true;
    }

    for (int q = 1; q <= qLen; ++q)
    {
        const auto qChar = detail::lower (query[q - 1]);

        for (int t = 1; t <= tLen; ++t)
        {
            Cell best = dp[static_cast<std::size_t> (q)][static_cast<std::size_t> (t - 1)]; // skip

            if (qChar == detail::lower (target[t - 1]))
            {
                const auto& previous = dp[static_cast<std::size_t> (q - 1)][static_cast<std::size_t> (t - 1)];

                if (previous.valid)
                {
                    Cell candidate = previous;
                    int s = candidate.score + detail::kMatchBase;

                    if (candidate.prevT == t - 2)
                        s += detail::kBonusConsecutive;

                    const auto prevChar = t >= 2 ? target[t - 2] : juce::juce_wchar (0);
                    if (detail::isWordBoundary (prevChar, target[t - 1]))
                        s += detail::kBonusBoundary;

                    if (t == 1)
                        s += detail::kBonusFirstChar;

                    if (juce::CharacterFunctions::isUpperCase (target[t - 1])
                        && t > 1
                        && juce::CharacterFunctions::isLowerCase (target[t - 2]))
                        s += detail::kBonusCamel;

                    if (candidate.prevT >= 0)
                    {
                        const int gap = (t - 1) - candidate.prevT - 1;
                        if (gap > 0)
                            s -= gap * detail::kPenaltyGap;
                    }
                    else
                    {
                        s -= (t - 1) * detail::kPenaltyLeading;
                    }

                    candidate.score = s;
                    candidate.prevT = t - 1;
                    candidate.valid = true;

                    if (candidate.score > best.score)
                        best = candidate;
                }
            }

            dp[static_cast<std::size_t> (q)][static_cast<std::size_t> (t)] = best;
        }
    }

    int bestT = -1;
    int bestScore = kNeg;

    for (int t = 0; t <= tLen; ++t)
    {
        const auto& cell = dp[static_cast<std::size_t> (qLen)][static_cast<std::size_t> (t)];
        if (cell.valid && cell.score > bestScore)
        {
            bestScore = cell.score;
            bestT = t;
        }
    }

    if (bestT < 0)
        return result; // no complete match (never rejected for a negative score)

    result.matched = true;
    result.score = bestScore;

    int q = qLen;
    int t = bestT;
    while (q > 0 && t > 0)
    {
        const auto& cell = dp[static_cast<std::size_t> (q)][static_cast<std::size_t> (t)];

        if (cell.prevT == t - 1)
        {
            result.positions.push_back (t - 1);
            --q;
            --t;
        }
        else
        {
            --t;
        }
    }
    std::reverse (result.positions.begin(), result.positions.end());

    return result;
}

inline bool isMatch (const juce::String& query, const juce::String& target)
{
    return score (query, target).matched;
}

} // namespace tcs::fuzzy
