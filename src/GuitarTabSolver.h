#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace tcs
{

struct GuitarTuning
{
    std::string name;
    std::array<int, 6> openMidi;
};

struct TabNoteInput
{
    int midiNote = 60;
    double startBeat = 0.0;
    double durationBeats = 0.5;
    int velocity = 96;
};

struct TabNoteSolved
{
    int stringIndex = 0;
    int fret = 0;
    int midiNote = 60;
    double startBeat = 0.0;
    double durationBeats = 0.5;
    int velocity = 96;
};

class GuitarTabSolver
{
public:
    static std::vector<GuitarTuning> getBuiltInTunings()
    {
        return {
            { "Standard E",     { 40, 45, 50, 55, 59, 64 } },
            { "Drop D",         { 38, 45, 50, 55, 59, 64 } },
            { "Eb Standard",    { 39, 44, 49, 54, 58, 63 } },
            { "Drop C",         { 36, 43, 48, 53, 57, 62 } },
            { "Open G",         { 38, 43, 50, 55, 59, 62 } },
            { "DADGAD",         { 38, 45, 50, 55, 57, 62 } }
        };
    }

    static GuitarTuning findTuningByName (const std::string& name)
    {
        const auto all = getBuiltInTunings();
        for (const auto& t : all)
            if (t.name == name)
                return t;
        return all.front();
    }

    static std::vector<TabNoteSolved> solveMidiToTab (
        const std::vector<TabNoteInput>& notes,
        const GuitarTuning& tuning,
        int maxFret = 22)
    {
        if (notes.empty())
            return {};

        std::vector<TabNoteInput> sorted = notes;
        std::sort (sorted.begin(), sorted.end(), [] (const TabNoteInput& a, const TabNoteInput& b)
        {
            if (std::abs (a.startBeat - b.startBeat) > 1e-4)
                return a.startBeat < b.startBeat;
            return a.midiNote < b.midiNote;
        });

        struct Candidate { int strIdx; int fret; };
        const int clampedMaxFret = std::clamp (maxFret, 12, 24);
        std::vector<std::vector<Candidate>> cands (sorted.size());

        for (size_t i = 0; i < sorted.size(); ++i)
        {
            int pitch = sorted[i].midiNote;
            while (pitch < tuning.openMidi[0])
                pitch += 12;
            while (pitch > tuning.openMidi[5] + clampedMaxFret)
                pitch -= 12;

            for (int s = 0; s < 6; ++s)
            {
                const int f = pitch - tuning.openMidi[static_cast<size_t> (s)];
                if (f >= 0 && f <= clampedMaxFret)
                    cands[i].push_back ({ s, f });
            }
            if (cands[i].empty())
                cands[i].push_back ({ 0, 0 });
        }

        const size_t n = sorted.size();
        constexpr float kInf = std::numeric_limits<float>::max() * 0.25f;
        std::vector<std::vector<float>> dp (n);
        std::vector<std::vector<int>> back (n);

        dp[0].resize (cands[0].size(), 0.0f);
        back[0].resize (cands[0].size(), -1);
        for (size_t c = 0; c < cands[0].size(); ++c)
            dp[0][c] = static_cast<float> (cands[0][c].fret) * 0.15f;

        for (size_t i = 1; i < n; ++i)
        {
            const bool isChordStep = std::abs (sorted[i].startBeat - sorted[i - 1].startBeat) < 0.04;
            dp[i].assign (cands[i].size(), kInf);
            back[i].assign (cands[i].size(), 0);

            for (size_t cur = 0; cur < cands[i].size(); ++cur)
            {
                const auto& cc = cands[i][cur];
                for (size_t prev = 0; prev < cands[i - 1].size(); ++prev)
                {
                    const auto& pc = cands[i - 1][prev];
                    float cost = dp[i - 1][prev];

                    if (isChordStep && cc.strIdx == pc.strIdx)
                        cost += 100.0f;

                    const int fretDist = (cc.fret == 0 || pc.fret == 0)
                                             ? 0
                                             : std::abs (cc.fret - pc.fret);
                    const int strDist  = std::abs (cc.strIdx - pc.strIdx);

                    cost += static_cast<float> (fretDist) * (isChordStep ? 1.8f : 1.0f);
                    if (fretDist > 4)
                        cost += static_cast<float> (fretDist - 4) * 3.5f;
                    cost += static_cast<float> (strDist) * 0.25f;
                    cost += static_cast<float> (cc.fret) * 0.08f;

                    if (cost < dp[i][cur])
                    {
                        dp[i][cur] = cost;
                        back[i][cur] = static_cast<int> (prev);
                    }
                }
            }
        }

        int bestIdx = 0;
        for (size_t c = 1; c < dp[n - 1].size(); ++c)
            if (dp[n - 1][c] < dp[n - 1][static_cast<size_t> (bestIdx)])
                bestIdx = static_cast<int> (c);

        std::vector<TabNoteSolved> out (n);
        for (int i = static_cast<int> (n) - 1; i >= 0; --i)
        {
            const size_t ui = static_cast<size_t> (i);
            const auto& chosen = cands[ui][static_cast<size_t> (bestIdx)];
            out[ui] = {
                chosen.strIdx,
                chosen.fret,
                tuning.openMidi[static_cast<size_t> (chosen.strIdx)] + chosen.fret,
                sorted[ui].startBeat,
                sorted[ui].durationBeats,
                sorted[ui].velocity
            };
            bestIdx = back[ui][static_cast<size_t> (bestIdx)];
        }
        return out;
    }

    static std::string renderAsciiTab (
        const std::vector<TabNoteSolved>& solved,
        const GuitarTuning& tuning,
        double beatsPerStep = 0.25,
        int totalSteps = 32)
    {
        static const std::array<const char*, 12> kNoteNames {
            "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"
        };
        const int steps = std::clamp (totalSteps, 8, 128);
        std::array<std::string, 6> lines;
        for (int s = 0; s < 6; ++s)
        {
            std::string label = kNoteNames[static_cast<size_t> (tuning.openMidi[static_cast<size_t> (s)] % 12)];
            if (label.size() == 1) label += ' ';
            lines[static_cast<size_t> (s)] = label + "|";
            lines[static_cast<size_t> (s)].append (static_cast<size_t> (steps * 3), '-');
            lines[static_cast<size_t> (s)] += "|";
        }

        for (const auto& note : solved)
        {
            const int step = static_cast<int> (std::llround (note.startBeat / std::max (0.0625, beatsPerStep)));
            if (step < 0 || step >= steps || note.stringIndex < 0 || note.stringIndex >= 6)
                continue;

            const size_t col = 3u + static_cast<size_t> (step * 3);
            const std::string fretStr = std::to_string (note.fret);
            auto& line = lines[static_cast<size_t> (note.stringIndex)];
            for (size_t k = 0; k < fretStr.size() && (col + k) + 1 < line.size(); ++k)
                line[col + k] = fretStr[k];
        }

        std::string result;
        for (int s = 5; s >= 0; --s)
        {
            result += lines[static_cast<size_t> (s)];
            result += '\n';
        }
        return result;
    }
};

} // namespace tcs
