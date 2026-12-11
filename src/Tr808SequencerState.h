#pragma once

// WO-040: platform-neutral TR-808 step-sequencer state.
//
// This header has ZERO JUCE GUI / Tracktion UI dependencies: it only uses
// juce_core (JSON) and the C++ standard library, so it compiles in tcs_core
// and tcs_core_isolation and can be reused verbatim by the Android/Oboe shell.
//
// Threading model: the UI/message thread edits per-step atomics; the audio
// thread only loads them (no locks, no allocation). Swing and accent boost are
// atomics too. evaluateBlock() writes into a caller-provided fixed array.

#if ! defined (TCS_MOBILE_CORE_ONLY)
 #include <juce_core/juce_core.h>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace tcs
{

namespace detail
{
// juce::jlimit is unavailable when TCS_MOBILE_CORE_ONLY keeps JUCE out of
// the Android native build.
template <typename T>
constexpr T clamp (T value, T lower, T upper) noexcept
{
    return value < lower ? lower : (value > upper ? upper : value);
}
} // namespace detail

struct Tr808Step
{
    bool active = false;
    std::uint8_t velocity = 100;    // 1..127
    bool accent = false;           // + accentBoost velocity (clamped 127)
    std::uint8_t probability = 100; // 0..100 %
};

struct Tr808Pattern
{
    std::array<std::array<Tr808Step, 16>, 8> grid {};
    float swingAmount = 0.50f;      // 0.50 (straight) .. 0.75 (heavy swing)
    std::uint8_t accentBoost = 22;  // added to accented steps
};

struct Tr808TriggerEvent
{
    int sampleOffset = 0;
    std::uint8_t midiNote = 0;
    std::uint8_t velocity = 0;
};

class Tr808SequencerState
{
public:
    static constexpr int kNumVoices = 8;
    static constexpr int kNumSteps = 16;
    static constexpr int kNumBanks = 4;
    static constexpr int kMaxEvents = 64;
    static constexpr int kNumFactoryPresets = 4;

    // Voice order: BD, SD, LT, MT, HT, RS, CP, CH.
    // CH with accent also emits an open-hat (46) event.
    static constexpr std::array<std::uint8_t, kNumVoices> kMidiNotes {
        36, 38, 41, 45, 48, 37, 39, 42
    };
    static constexpr std::uint8_t kOpenHatNote = 46;

    static const char* getVoiceName (int voice) noexcept
    {
        static const char* const names[kNumVoices] = { "BD", "SD", "LT", "MT", "HT", "RS", "CP", "CH" };
        return (voice >= 0 && voice < kNumVoices) ? names[voice] : "?";
    }

    static const char* getFactoryPresetName (int presetIndex) noexcept
    {
        static const char* const names[kNumFactoryPresets] = { "Classic Boom-Bap", "Electro 808",
                                                              "Trap Hi-Hat Roll", "Four-on-the-Floor" };
        return (presetIndex >= 0 && presetIndex < kNumFactoryPresets) ? names[presetIndex] : "?";
    }

    Tr808SequencerState()
    {
        resetToDefaults();
        loadFactoryPreset (0, 0);
        loadFactoryPreset (1, 1);
        loadFactoryPreset (2, 2);
        loadFactoryPreset (3, 3);
    }

    //==========================================================================
    // Message-thread accessors
    //==========================================================================
    static std::uint32_t packStep (const Tr808Step& s) noexcept
    {
        const auto vel = static_cast<std::uint32_t> (std::min<std::uint8_t> (127, std::max<std::uint8_t> (1, s.velocity)));
        const auto prob = static_cast<std::uint32_t> (std::min<std::uint8_t> (100, s.probability));
        return (s.active ? 1u : 0u) | (vel << 1) | (s.accent ? (1u << 8) : 0u) | (prob << 9);
    }

    static Tr808Step unpackStep (std::uint32_t packed) noexcept
    {
        Tr808Step s;
        s.active = (packed & 1u) != 0u;
        s.velocity = static_cast<std::uint8_t> ((packed >> 1) & 0x7fu);
        s.accent = ((packed >> 8) & 1u) != 0u;
        s.probability = static_cast<std::uint8_t> ((packed >> 9) & 0x7fu);
        return s;
    }

    static bool isValid (int bank, int voice, int step) noexcept
    {
        return bank >= 0 && bank < kNumBanks && voice >= 0 && voice < kNumVoices
               && step >= 0 && step < kNumSteps;
    }

    Tr808Step getStep (int bank, int voice, int step) const noexcept
    {
        if (! isValid (bank, voice, step))
            return {};
        return unpackStep (grid[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                                [static_cast<std::size_t> (step)].load (std::memory_order_relaxed));
    }

    void setStep (int bank, int voice, int step, const Tr808Step& value) noexcept
    {
        if (! isValid (bank, voice, step))
            return;
        grid[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
            [static_cast<std::size_t> (step)].store (packStep (value), std::memory_order_relaxed);
    }

    void toggleStep (int bank, int voice, int step) noexcept
    {
        auto s = getStep (bank, voice, step);
        s.active = ! s.active;
        setStep (bank, voice, step, s);
    }

    void toggleAccent (int bank, int voice, int step) noexcept
    {
        auto s = getStep (bank, voice, step);
        s.accent = ! s.accent;
        setStep (bank, voice, step, s);
    }

    void cycleVelocity (int bank, int voice, int step) noexcept
    {
        auto s = getStep (bank, voice, step);
        s.velocity = s.velocity >= 127 ? 64 : (s.velocity >= 100 ? 127 : 100);
        setStep (bank, voice, step, s);
    }

    void clearVoice (int bank, int voice) noexcept
    {
        if (bank < 0 || bank >= kNumBanks || voice < 0 || voice >= kNumVoices)
            return;
        for (int step = 0; step < kNumSteps; ++step)
            grid[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                [static_cast<std::size_t> (step)].store (packStep (Tr808Step {}), std::memory_order_relaxed);
    }

    void setVoiceMuted (int bank, int voice, bool muted) noexcept
    {
        if (bank < 0 || bank >= kNumBanks || voice < 0 || voice >= kNumVoices)
            return;
        voiceMute[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
            .store (muted, std::memory_order_relaxed);
    }

    bool isVoiceMuted (int bank, int voice) const noexcept
    {
        if (bank < 0 || bank >= kNumBanks || voice < 0 || voice >= kNumVoices)
            return false;
        return voiceMute[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
            .load (std::memory_order_relaxed);
    }

    void setSwing (int bank, float value) noexcept
    {
        if (bank < 0 || bank >= kNumBanks)
            return;
        swing[static_cast<std::size_t> (bank)].store (detail::clamp (value, 0.50f, 0.75f),
                                                       std::memory_order_relaxed);
    }

    float getSwing (int bank) const noexcept
    {
        if (bank < 0 || bank >= kNumBanks)
            return 0.50f;
        return swing[static_cast<std::size_t> (bank)].load (std::memory_order_relaxed);
    }

    void setAccentBoost (int bank, int value) noexcept
    {
        if (bank < 0 || bank >= kNumBanks)
            return;
        accentBoost[static_cast<std::size_t> (bank)].store (detail::clamp (value, 0, 64),
                                                             std::memory_order_relaxed);
    }

    int getAccentBoost (int bank) const noexcept
    {
        if (bank < 0 || bank >= kNumBanks)
            return 22;
        return accentBoost[static_cast<std::size_t> (bank)].load (std::memory_order_relaxed);
    }

    //==========================================================================
    // Euclidean fill (same cumulative algorithm as MusicTheoryEngine).
    //==========================================================================
    void applyEuclidean (int bank, int voice, int pulses, int steps = 16,
                         int rotation = 0, std::uint8_t velocity = 105) noexcept
    {
        if (bank < 0 || bank >= kNumBanks || voice < 0 || voice >= kNumVoices)
            return;

        const int n = detail::clamp (steps, 1, kNumSteps);
        const int p = detail::clamp (pulses, 0, n);
        std::array<int, kNumSteps> base {};

        int bucket = 0;
        for (int i = 0; i < n; ++i)
        {
            bucket += p;
            if (bucket >= n)
            {
                bucket -= n;
                base[static_cast<std::size_t> (i)] = 1;
            }
        }

        std::array<int, kNumSteps> rotated {};
        const int shift = ((rotation % n) + n) % n;
        for (int i = 0; i < n; ++i)
            rotated[static_cast<std::size_t> ((i + shift) % n)] = base[static_cast<std::size_t> (i)];

        for (int step = 0; step < kNumSteps; ++step)
        {
            Tr808Step s;
            s.active = step < n && rotated[static_cast<std::size_t> (step)] != 0;
            s.velocity = velocity;
            s.probability = 100;
            setStep (bank, voice, step, s);
        }
    }

    //==========================================================================
    // Factory grooves
    //==========================================================================
    void loadFactoryPreset (int bank, int presetIndex) noexcept
    {
        if (bank < 0 || bank >= kNumBanks)
            return;

        for (int voice = 0; voice < kNumVoices; ++voice)
            clearVoice (bank, voice);

        auto setActive = [this, bank] (int voice, int step, std::uint8_t velocity, bool accent = false)
        {
            Tr808Step s;
            s.active = true;
            s.velocity = velocity;
            s.accent = accent;
            setStep (bank, voice, step, s);
        };

        switch (detail::clamp (presetIndex, 0, kNumFactoryPresets - 1))
        {
            case 0: // Classic Boom-Bap
                setActive (0, 0, 120, true);  setActive (0, 7, 104);  setActive (0, 10, 110);
                setActive (1, 4, 108);        setActive (1, 12, 112);
                setActive (7, 0, 80);         setActive (7, 4, 72);   setActive (7, 8, 80); setActive (7, 12, 74);
                break;

            case 1: // Electro 808
                setActive (0, 0, 127, true);  setActive (0, 3, 96);   setActive (0, 8, 118); setActive (0, 11, 92);
                setActive (1, 4, 110);        setActive (1, 12, 118, true);
                setActive (4, 6, 90);         setActive (4, 14, 96);
                setActive (6, 4, 88);         setActive (6, 12, 92);
                setActive (7, 2, 70);         setActive (7, 6, 64);   setActive (7, 10, 70); setActive (7, 14, 66);
                setSwing (bank, 0.54f);
                break;

            case 2: // Trap Hi-Hat Roll
                for (int step = 0; step < kNumSteps; ++step)
                    if (step % 2 == 0 || step == 7 || step == 15)
                        setActive (7, step, static_cast<std::uint8_t> (step % 4 == 0 ? 96 : 70), step == 0);
                setActive (0, 0, 127, true);  setActive (0, 6, 100);  setActive (0, 10, 110);
                setActive (1, 8, 106);
                setSwing (bank, 0.58f);
                break;

            default: // Four-on-the-Floor
                setActive (0, 0, 120, true); setActive (0, 4, 112); setActive (0, 8, 120, true); setActive (0, 12, 112);
                setActive (7, 2, 64);        setActive (7, 6, 64);  setActive (7, 10, 64);       setActive (7, 14, 64);
                setActive (7, 0, 76);        setActive (7, 4, 76);  setActive (7, 8, 76);        setActive (7, 12, 76);
                break;
        }
    }

    //==========================================================================
    // Audio-thread evaluation. Returns the number of events written.
    //==========================================================================
    int evaluateBlock (double startBeat, double endBeat, double bpm, double sampleRate,
                       int numSamples, int activeBank,
                       std::array<Tr808TriggerEvent, kMaxEvents>& out) noexcept
    {
        int numEvents = 0;

        if (! (endBeat > startBeat) || numSamples <= 0 || sampleRate <= 0.0
            || activeBank < 0 || activeBank >= kNumBanks)
        {
            playheadStep.store (-1, std::memory_order_relaxed);
            return 0;
        }

        // The transport beat range is authoritative (it already accounts for
        // tempo changes); bpm stays in the API for callers without a range.
        static_cast<void> (bpm);
        const double beatsPerSample = (endBeat - startBeat) / static_cast<double> (numSamples);
        if (! (beatsPerSample > 0.0))
        {
            playheadStep.store (-1, std::memory_order_relaxed);
            return 0;
        }

        const int bankIdx = activeBank;
        const float swingValue = swing[static_cast<std::size_t> (bankIdx)].load (std::memory_order_relaxed);
        const int boost = accentBoost[static_cast<std::size_t> (bankIdx)].load (std::memory_order_relaxed);
        const double swingOffset = (static_cast<double> (detail::clamp (swingValue, 0.50f, 0.75f)) - 0.5) * 0.25;

        playheadStep.store (((static_cast<int> (std::floor (startBeat * 4.0)) % kNumSteps) + kNumSteps) % kNumSteps,
                            std::memory_order_relaxed);

        const auto firstIndex = static_cast<long long> (std::floor ((startBeat - 0.5) / 0.25));
        const auto lastIndex  = static_cast<long long> (std::ceil ((endBeat + 0.5) / 0.25));

        for (long long index = firstIndex; index <= lastIndex && numEvents < kMaxEvents; ++index)
        {
            long long bar = index / kNumSteps;
            long long step = index % kNumSteps;
            if (step < 0)
            {
                step += kNumSteps;
                --bar;
            }

            const double stepBeat = static_cast<double> (bar) * 4.0
                                    + static_cast<double> (step) * 0.25
                                    + ((step % 2 == 1) ? swingOffset : 0.0);

            if (stepBeat < startBeat || stepBeat >= endBeat)
                continue;

            const int offset = static_cast<int> (std::lround ((stepBeat - startBeat) / beatsPerSample));
            if (offset < 0 || offset >= numSamples)
                continue;

            const int stepIdx = static_cast<int> (step);

            for (int voice = 0; voice < kNumVoices && numEvents < kMaxEvents; ++voice)
            {
                if (voiceMute[static_cast<std::size_t> (bankIdx)][static_cast<std::size_t> (voice)]
                        .load (std::memory_order_relaxed))
                    continue;

                const auto packed = grid[static_cast<std::size_t> (bankIdx)][static_cast<std::size_t> (voice)]
                                        [static_cast<std::size_t> (stepIdx)].load (std::memory_order_relaxed);
                const auto s = unpackStep (packed);

                if (! s.active)
                    continue;

                if (s.probability < 100)
                {
                    const auto roll = nextRandom() % 100u;
                    if (roll >= static_cast<std::uint32_t> (s.probability))
                        continue;
                }

                const int velocity = detail::clamp (static_cast<int> (s.velocity) + (s.accent ? boost : 0), 1, 127);
                out[static_cast<std::size_t> (numEvents++)] = {
                    offset, kMidiNotes[static_cast<std::size_t> (voice)], static_cast<std::uint8_t> (velocity)
                };

                // Accented closed hat also opens the hat. The CH trigger chokes
                // OHat, so the open-hat event must follow the closed-hat event.
                if (voice == 7 && s.accent && numEvents < kMaxEvents)
                    out[static_cast<std::size_t> (numEvents++)] = {
                        offset, kOpenHatNote, static_cast<std::uint8_t> (velocity)
                    };
            }
        }

        return numEvents;
    }

    int getPlayheadStep() const noexcept { return playheadStep.load (std::memory_order_relaxed); }
    void resetRandomForTesting (std::uint32_t seed = 0x9e3779b9u) noexcept { randomState = seed != 0u ? seed : 0x9e3779b9u; }

#if ! defined (TCS_MOBILE_CORE_ONLY)
    //==========================================================================
    // JSON (juce::JSON from juce_core; no GUI dependency). The Android native
    // build keeps JUCE out entirely, so it gets no JSON layer.
    //==========================================================================
    juce::String toJsonString() const
    {
        auto root = std::make_unique<juce::DynamicObject>();
        root->setProperty ("v", 1);

        juce::Array<juce::var> banksArray;

        for (int bank = 0; bank < kNumBanks; ++bank)
        {
            auto bankObj = std::make_unique<juce::DynamicObject>();
            bankObj->setProperty ("swing", static_cast<double> (getSwing (bank)));
            bankObj->setProperty ("accent", getAccentBoost (bank));

            juce::Array<juce::var> voicesArray;
            juce::Array<juce::var> muteArray;
            for (int voice = 0; voice < kNumVoices; ++voice)
            {
                muteArray.add (isVoiceMuted (bank, voice));
                juce::Array<juce::var> stepsArray;
                for (int step = 0; step < kNumSteps; ++step)
                {
                    const auto s = getStep (bank, voice, step);
                    auto stepObj = std::make_unique<juce::DynamicObject>();
                    stepObj->setProperty ("on", s.active);
                    stepObj->setProperty ("vel", static_cast<int> (s.velocity));
                    stepObj->setProperty ("acc", s.accent);
                    stepObj->setProperty ("prob", static_cast<int> (s.probability));
                    stepsArray.add (juce::var (stepObj.release()));
                }
                voicesArray.add (juce::var (stepsArray));
            }
            bankObj->setProperty ("mute", juce::var (muteArray));
            bankObj->setProperty ("grid", juce::var (voicesArray));
            banksArray.add (juce::var (bankObj.release()));
        }

        root->setProperty ("banks", juce::var (banksArray));
        return juce::JSON::toString (juce::var (root.release()), true);
    }

    /** Parses a JSON snapshot. Invalid/missing fields fall back to defaults; never throws. */
    bool fromJsonString (const std::string& json)
    {
        return fromJsonString (juce::String (json));
    }

    bool fromJsonString (const juce::String& json)
    {
        juce::var parsed;
        if (juce::JSON::parse (json, parsed).failed() || ! parsed.isObject())
        {
            resetToDefaults();
            return false;
        }

        // Build a plain snapshot from defaults first, then publish atomically.
        std::array<std::array<std::array<std::uint32_t, kNumSteps>, kNumVoices>, kNumBanks> next {};
        std::array<float, kNumBanks> nextSwing { 0.50f, 0.50f, 0.50f, 0.50f };
        std::array<int, kNumBanks> nextBoost { 22, 22, 22, 22 };
        std::array<std::array<bool, kNumVoices>, kNumBanks> nextMute {};

        for (int bank = 0; bank < kNumBanks; ++bank)
            for (int voice = 0; voice < kNumVoices; ++voice)
                for (int step = 0; step < kNumSteps; ++step)
                    next[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                        [static_cast<std::size_t> (step)] = packStep (Tr808Step {});

        if (const auto* banks = parsed["banks"].getArray())
        {
            for (int bank = 0; bank < kNumBanks && bank < banks->size(); ++bank)
            {
                const auto bankVar = (*banks)[bank];
                if (! bankVar.isObject())
                    continue;

                // WO-043: a NaN/Inf (or non-numeric) field must fall back to the
                // default, never poison the bank or hit an undefined int cast.
                const double storedSwing = static_cast<double> (bankVar["swing"]);
                if (std::isfinite (storedSwing))
                    nextSwing[static_cast<std::size_t> (bank)] =
                        static_cast<float> (detail::clamp (storedSwing, 0.50, 0.75));

                const double storedAccent = static_cast<double> (bankVar["accent"]);
                if (std::isfinite (storedAccent))
                    nextBoost[static_cast<std::size_t> (bank)] =
                        detail::clamp (static_cast<int> (storedAccent), 0, 64);

                if (const auto* mute = bankVar["mute"].getArray())
                    for (int voice = 0; voice < kNumVoices && voice < mute->size(); ++voice)
                        nextMute[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)] =
                            static_cast<bool> ((*mute)[voice]);

                if (const auto* voices = bankVar["grid"].getArray())
                {
                    for (int voice = 0; voice < kNumVoices && voice < voices->size(); ++voice)
                    {
                        if (const auto* steps = (*voices)[voice].getArray())
                        {
                            for (int step = 0; step < kNumSteps && step < steps->size(); ++step)
                            {
                                const auto stepVar = (*steps)[step];
                                if (! stepVar.isObject())
                                    continue;

                                Tr808Step s;
                                s.active = static_cast<bool> (stepVar["on"]);

                                const double storedVel = static_cast<double> (stepVar["vel"]);
                                s.velocity = static_cast<std::uint8_t> (
                                    std::isfinite (storedVel) ? detail::clamp (static_cast<int> (storedVel), 1, 127) : 100);

                                s.accent = static_cast<bool> (stepVar["acc"]);

                                const double storedProb = static_cast<double> (stepVar["prob"]);
                                s.probability = static_cast<std::uint8_t> (
                                    std::isfinite (storedProb) ? detail::clamp (static_cast<int> (storedProb), 0, 100) : 100);
                                next[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                                    [static_cast<std::size_t> (step)] = packStep (s);
                            }
                        }
                    }
                }
            }
        }

        for (int bank = 0; bank < kNumBanks; ++bank)
        {
            swing[static_cast<std::size_t> (bank)].store (nextSwing[static_cast<std::size_t> (bank)],
                                                          std::memory_order_relaxed);
            accentBoost[static_cast<std::size_t> (bank)].store (nextBoost[static_cast<std::size_t> (bank)],
                                                                 std::memory_order_relaxed);
            for (int voice = 0; voice < kNumVoices; ++voice)
                voiceMute[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)].store (
                    nextMute[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)],
                    std::memory_order_relaxed);
            for (int voice = 0; voice < kNumVoices; ++voice)
                for (int step = 0; step < kNumSteps; ++step)
                    grid[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                        [static_cast<std::size_t> (step)].store (
                            next[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                                [static_cast<std::size_t> (step)],
                            std::memory_order_relaxed);
        }

        return true;
    }

#endif // ! TCS_MOBILE_CORE_ONLY

    bool isStepActive (int bank, int voice, int step) const noexcept
    {
        return getStep (bank, voice, step).active;
    }

private:
    void resetToDefaults() noexcept
    {
        for (int bank = 0; bank < kNumBanks; ++bank)
        {
            swing[static_cast<std::size_t> (bank)].store (0.50f, std::memory_order_relaxed);
            accentBoost[static_cast<std::size_t> (bank)].store (22, std::memory_order_relaxed);

            for (int voice = 0; voice < kNumVoices; ++voice)
            {
                voiceMute[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                    .store (false, std::memory_order_relaxed);

                for (int step = 0; step < kNumSteps; ++step)
                    grid[static_cast<std::size_t> (bank)][static_cast<std::size_t> (voice)]
                        [static_cast<std::size_t> (step)].store (packStep (Tr808Step {}),
                                                                std::memory_order_relaxed);
            }
        }

        playheadStep.store (-1, std::memory_order_relaxed);
        randomState = 0x9e3779b9u;
    }

    std::uint32_t nextRandom() noexcept
    {
        randomState ^= randomState << 13;
        randomState ^= randomState >> 17;
        randomState ^= randomState << 5;
        return randomState;
    }

    std::array<std::array<std::array<std::atomic<std::uint32_t>, kNumSteps>, kNumVoices>, kNumBanks> grid {};
    std::array<std::atomic<float>, kNumBanks> swing {};
    std::array<std::atomic<int>, kNumBanks> accentBoost {};
    std::array<std::array<std::atomic<bool>, kNumVoices>, kNumBanks> voiceMute {};
    std::atomic<int> playheadStep { -1 };
    std::uint32_t randomState = 0x9e3779b9u; // audio-thread only

#if defined (TCS_MOBILE_CORE_ONLY)
    Tr808SequencerState (const Tr808SequencerState&) = delete;
    Tr808SequencerState& operator= (const Tr808SequencerState&) = delete;
#else
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Tr808SequencerState)
#endif
};

} // namespace tcs
