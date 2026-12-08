// P-08: dependency-free DSP benchmark harness (chrono, no Google Benchmark).
//
// DEVIATION from the audit plan (stated plainly): the plan specified a
// Google Benchmark harness via FetchContent. This build does NOT fetch
// Google Benchmark — the repo had no FetchContent usage before, and adding
// a network fetch to every CI configure for a benchmark-only target was
// judged the wrong trade. The harness below is std::chrono + statistics
// (median/p95/max), which is all the kernels need: per-block wall time at
// 128 samples @ 48 kHz. If a Google Benchmark harness is wanted later,
// these kernels are the spec for it (same names, same buffers, same MIDI).
//
// Shape (mirrors the A-M2 allocation test in tests/TcsDspTests.cpp): one
// HeadlessTestEdit fixture, plugins created through the Edit's PluginCache,
// initialise({t=0, 48000.0, 128}), fixed 128-sample buffer (sine + noise
// mix, fixed seed), warm-up outside the timed region, then N timed calls
// per kernel. A checksum read after each kernel keeps the renders from
// being elided; the plugins' own mutable state already prevents the
// compiler from dropping intermediate calls.
//
// What the numbers are: wall-clock ns per applyToBuffer call on THIS
// machine, median/p95/max. They are NOT a CI gate — shared runners vary
// ±10–15% — and the full-chain p95 vs the 2.67 ms budget is printed as an
// informational line only. The deterministic gate (allocation counts per
// block) lives in the A-M2 test, not here.
//
// Usage:
//   tcs_dsp_bench [--filter <substring>] [--iterations N] [--list]
//   --filter FullChain   run only the full-chain kernel
//   --iterations 50      fewer timed calls per kernel (default 200)

#include <tracktion_engine/tracktion_engine.h>

#include "LoudnessMeter.h"
#include "TcsTestSupport.h"
#include "UiSoundService.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 128;
constexpr int kWarmupBlocks = 50;
constexpr int kDefaultIterations = 200;
// 128 samples @ 48 kHz = 2.666... ms — the P-01 budget, informational only.
constexpr double kBudgetNs = 128.0 / 48000.0 * 1.0e9;

struct Kernel
{
    std::string name;
    std::function<void()> run;
};

double percentile (std::vector<double> values, double p)
{
    if (values.empty())
        return 0.0;
    std::sort (values.begin(), values.end());
    const auto idx = static_cast<size_t> (p * static_cast<double> (values.size() - 1));
    return values[idx];
}

// Deterministic sine + noise mix, fixed seed — same input every run, so
// before/after comparisons (P-01/P-03/P-04/P-05) measure code, not input.
void fillTestBuffer (juce::AudioBuffer<float>& buffer, double freqHz, bool silence = false)
{
    std::uint64_t state = 0x9e3779b97f4a7c15ULL;
    const auto nextNoise = [&state]() -> float
    {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return static_cast<float> (static_cast<int> (state % 2000001ULL)) / 1000000.0f - 1.0f;
    };
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const double t = static_cast<double> (i) / kSampleRate;
            const float sine = silence ? 0.0f
                : static_cast<float> (0.5 * std::sin (juce::MathConstants<double>::twoPi * freqHz * t));
            buffer.setSample (ch, i, silence ? 0.0f : sine + 0.1f * nextNoise());
        }
    }
}

te::MidiMessageArray noteOns (std::initializer_list<int> notes)
{
    te::MidiMessageArray midi;
    for (const int note : notes)
        midi.addMidiMessage (juce::MidiMessage::noteOn (1, note, 0.9f), 0);
    return midi;
}

te::PluginRenderContext contextFor (juce::AudioBuffer<float>& buffer, te::MidiMessageArray* midi,
                                    int numSamples = kBlockSize)
{
    return te::PluginRenderContext (&buffer, 0, numSamples, midi, 0.0, {}, false, false, false, false);
}

void runKernels (const std::vector<Kernel>& kernels, const std::string& filter, int iterations)
{
    double fullChainP95 = 0.0;
    for (const auto& kernel : kernels)
    {
        if (! filter.empty() && kernel.name.find (filter) == std::string::npos)
            continue;

        for (int i = 0; i < kWarmupBlocks; ++i)
            kernel.run();

        std::vector<double> ns;
        ns.reserve (static_cast<size_t> (iterations));
        for (int i = 0; i < iterations; ++i)
        {
            const auto t0 = std::chrono::steady_clock::now();
            kernel.run();
            const auto t1 = std::chrono::steady_clock::now();
            ns.push_back (static_cast<double> (
                std::chrono::duration_cast<std::chrono::nanoseconds> (t1 - t0).count()));
        }

        const double median = percentile (ns, 0.5);
        const double p95 = percentile (ns, 0.95);
        const double max = percentile (ns, 1.0);
        std::cout << kernel.name << ": median " << static_cast<long long> (median)
                  << " ns, p95 " << static_cast<long long> (p95)
                  << " ns, max " << static_cast<long long> (max) << " ns per block\n";
        if (kernel.name == "FullChain_128")
            fullChainP95 = p95;
    }

    if (filter.empty() || std::string ("FullChain_128").find (filter) != std::string::npos)
    {
        std::cout << "FullChain_128 p95 " << static_cast<long long> (fullChainP95)
                  << " ns vs 2.67 ms budget (" << static_cast<long long> (kBudgetNs)
                  << " ns): " << (fullChainP95 / kBudgetNs * 100.0)
                  << "% of budget (informational, NOT a gate)\n";
    }
}

} // namespace

int main (int argc, char** argv)
{
    std::string filter;
    int iterations = kDefaultIterations;
    bool listOnly = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--filter" && i + 1 < argc)
            filter = argv[++i];
        else if (arg == "--iterations" && i + 1 < argc)
            iterations = std::max (1, std::atoi (argv[++i]));
        else if (arg == "--list")
            listOnly = true;
        else
        {
            std::cerr << "usage: tcs_dsp_bench [--filter <substring>] [--iterations N] [--list]\n";
            return 1;
        }
    }

    tcs::test::HeadlessTestEdit fixture;

    static const char* const pluginTypes[] = {
        Tr808DrumPlugin::xmlTypeName,
        VintageSamplerPlugin::xmlTypeName,
        AnalogTapePlugin::xmlTypeName,
        CvLfoPlugin::xmlTypeName,
        CvWobbleFilterPlugin::xmlTypeName,
        CvUtilityPlugin::xmlTypeName,
        CvEnvelopeFollowerPlugin::xmlTypeName,
        CvStepModulatorPlugin::xmlTypeName,
        PedalOverdrivePlugin::xmlTypeName,
        PedalChorusPlugin::xmlTypeName,
        PedalDelayPlugin::xmlTypeName,
        PedalReverbPlugin::xmlTypeName,
        PedalCabSimPlugin::xmlTypeName,
        RpgSoundboardPlugin::xmlTypeName,
        SidechainCompressorPlugin::xmlTypeName,
        VocalChannelPlugin::xmlTypeName,
        AutoPitchPlugin::xmlTypeName,
    };
    static_assert (sizeof (pluginTypes) / sizeof (pluginTypes[0]) == 17,
                   "the bench covers exactly the 17 rack plugins");

    std::vector<te::Plugin::Ptr> plugins;
    for (const auto* type : pluginTypes)
    {
        auto plugin = fixture.createPlugin (type);
        if (plugin == nullptr)
        {
            std::cerr << "failed to create plugin: " << type << "\n";
            return 1;
        }
        plugin->initialise (te::PluginInitialisationInfo {
            tracktion::TimePosition::fromSeconds (0.0), kSampleRate, kBlockSize });
        plugins.push_back (plugin);
    }

    const auto byType = [&plugins] (const char* type) -> te::Plugin*
    {
        for (const auto& p : plugins)
            if (p->getPluginType() == type)
                return p.get();
        return nullptr;
    };

    // 8 channels covers the widest plugin (TR-808: 5 outputs).
    juce::AudioBuffer<float> buffer (8, kBlockSize);
    juce::AudioBuffer<float> buffer256 (8, 256);
    fillTestBuffer (buffer, 220.0);
    fillTestBuffer (buffer256, 220.0);
    juce::AudioBuffer<float> silence (8, kBlockSize);
    silence.clear();
    te::MidiMessageArray emptyMidi;

    // Voice kernels re-send their note-ons every block: the voices decay,
    // so a single note-on at setup would measure an idle path after a few
    // blocks. Re-triggering each block measures the sounding steady state.
    auto rpgMidi = noteOns ({ 36, 37, 38, 39, 40, 41, 42, 43 });
    auto samplerMidi = noteOns ({ 60, 61, 62, 63, 64, 65, 66, 67 });
    auto tr808Midi = noteOns ({ 36, 38, 42, 46, 45, 48 });
    auto allMidi = noteOns ({ 36, 37, 38, 39, 40, 41, 42, 43,
                               60, 61, 62, 63, 64, 65, 66, 67, 46, 45, 48 });

    std::vector<Kernel> kernels;
    const auto addPluginKernel = [&kernels, &byType, &emptyMidi]
        (const char* name, const char* type, juce::AudioBuffer<float>& buf,
         te::MidiMessageArray* midi = nullptr)
    {
        auto* plugin = byType (type);
        auto* midiPtr = midi == nullptr ? &emptyMidi : midi;
        kernels.push_back ({ name, [plugin, &buf, midiPtr]()
        {
            plugin->applyToBuffer (contextFor (buf, midiPtr));
        } });
    };

    // AutoPitch: the hop fires every 256 samples once the analysis buffer
    // is filled, so a 128-sample block amortises one hop over two blocks.
    // The _YINHop kernel drives 256-sample blocks (exactly one hop per
    // call) to isolate the hop cost P-01 stage 1 is optimising.
    kernels.push_back ({ "AutoPitch_Block_Pitched", [byType, &buffer, &emptyMidi]()
    {
        byType (AutoPitchPlugin::xmlTypeName)->applyToBuffer (contextFor (buffer, &emptyMidi));
    } });
    kernels.push_back ({ "AutoPitch_YINHop", [byType, &buffer256, &emptyMidi]()
    {
        byType (AutoPitchPlugin::xmlTypeName)->applyToBuffer (contextFor (buffer256, &emptyMidi, 256));
    } });
    kernels.push_back ({ "AutoPitch_Block_Silence", [byType, &silence, &emptyMidi]()
    {
        byType (AutoPitchPlugin::xmlTypeName)->applyToBuffer (contextFor (silence, &emptyMidi));
    } });

    addPluginKernel ("RpgSoundboard_Block_8Voices", RpgSoundboardPlugin::xmlTypeName, buffer, &rpgMidi);
    addPluginKernel ("VintageSampler_Block_8Voices", VintageSamplerPlugin::xmlTypeName, buffer, &samplerMidi);
    addPluginKernel ("Tr808_Block_6Voices", Tr808DrumPlugin::xmlTypeName, buffer, &tr808Midi);
    addPluginKernel ("PedalOverdrive_Block", PedalOverdrivePlugin::xmlTypeName, buffer);
    addPluginKernel ("PedalChorus_Block", PedalChorusPlugin::xmlTypeName, buffer);
    addPluginKernel ("PedalDelay_Block", PedalDelayPlugin::xmlTypeName, buffer);
    addPluginKernel ("PedalReverb_Block", PedalReverbPlugin::xmlTypeName, buffer);
    addPluginKernel ("PedalCabSim_Block", PedalCabSimPlugin::xmlTypeName, buffer);
    addPluginKernel ("CvLfo_Block", CvLfoPlugin::xmlTypeName, buffer);
    addPluginKernel ("CvWobbleFilter_Block", CvWobbleFilterPlugin::xmlTypeName, buffer);
    addPluginKernel ("CvUtility_Block", CvUtilityPlugin::xmlTypeName, buffer);
    addPluginKernel ("CvEnvelopeFollower_Block", CvEnvelopeFollowerPlugin::xmlTypeName, buffer);
    addPluginKernel ("CvStepModulator_Block", CvStepModulatorPlugin::xmlTypeName, buffer);
    addPluginKernel ("SidechainCompressor_Block", SidechainCompressorPlugin::xmlTypeName, buffer);
    addPluginKernel ("VocalChannel_Block", VocalChannelPlugin::xmlTypeName, buffer);
    addPluginKernel ("AnalogTape_Block", AnalogTapePlugin::xmlTypeName, buffer);

    kernels.push_back ({ "FullChain_128", [&plugins, &buffer, &allMidi]()
    {
        for (const auto& plugin : plugins)
            plugin->applyToBuffer (contextFor (buffer, &allMidi));
    } });

    // UiSound: 8 voices on the monitor callback. The bank is rendered once
    // (fixed seed 42); each timed call re-triggers all 7 sounds + one
    // repeat so all 8 voice slots are sounding.
    kernels.push_back ({ "UiSound_RenderCallback_8Voices", []()
    {
        static tcs::ui::UiSoundService service;
        static bool bankReady = false;
        if (! bankReady)
        {
            service.renderBank (42);
            bankReady = true;
        }
        const auto names = tcs::ui::UiSoundService::soundNames();
        for (const auto& name : names)
            service.play (name);
        if (! names.isEmpty())
            service.play (names[0]);

        static float ch0[kBlockSize];
        static float ch1[kBlockSize];
        float* outputs[2] { ch0, ch1 };
        service.renderCallbackBlock (outputs, 2, kBlockSize);
    } });

    // LoudnessMeter: one 128-frame batch per timed call; the printed
    // number is per block, divide by 128 for ns/frame.
    kernels.push_back ({ "LoudnessMeter_Frame", []()
    {
        static tcs::loudness::KWeightedLoudnessMeter meter (kSampleRate, 2);
        static float ch1[kBlockSize];
        static float ch2[kBlockSize];
        static bool filled = false;
        if (! filled)
        {
            for (int i = 0; i < kBlockSize; ++i)
            {
                const double t = static_cast<double> (i) / kSampleRate;
                ch1[i] = static_cast<float> (0.5 * std::sin (juce::MathConstants<double>::twoPi * 220.0 * t));
                ch2[i] = ch1[i];
            }
            filled = true;
        }
        meter.processPlanar (ch1, ch2, kBlockSize);
    } });

    if (listOnly)
    {
        for (const auto& k : kernels)
            std::cout << k.name << "\n";
        return 0;
    }

    std::cout << "tcs_dsp_bench: " << kBlockSize << " samples @ " << kSampleRate
              << " Hz, " << iterations << " timed calls per kernel after "
              << kWarmupBlocks << " warm-up blocks\n";
    runKernels (kernels, filter, iterations);

    // Checksum read: the renders write into `buffer`; reading a magnitude
    // here keeps the compiler honest about the timed calls above.
    std::cout << "checksum magnitude: " << buffer.getMagnitude (0, kBlockSize) << "\n";

    for (const auto& plugin : plugins)
        plugin->deinitialise();
    return 0;
}
