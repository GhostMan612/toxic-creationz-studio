// A-M2 allocation-counting test (recon-6 batch B-TESTS-A: D-N2 / D11 and
// A-02 — the SAME test closes both; it is built once, here).
//
// Method (TCS Pack 6 §6.4, the ONLY A-M2 detection method): drive
// applyToBuffer() with dummy buffers in the headless test target and count
// heap allocations with a scoped `operator new` counter — 17 plugins x 100
// blocks at 128 samples, assert 0 allocs.
//
// TSan/ASan green is NEVER proof of this: neither sanitizer observes
// whether a real-time render path allocates; only this counting drive
// does. Conversely this test proves nothing about races or memory errors —
// that is the sanitizers' job (see the TCS_ENABLE_TSAN/TCS_ENABLE_UBSAN
// wiring in CMakeLists.txt).
//
// MSVC COUNTING-MECHANISM FLAG (open bit, QA §7): this test counts via a
// global `operator new` / `operator new[]` replacement in this TU. That
// mechanism is UNVERIFIED on MSVC — the alternative is a debug-heap hook
// (_CrtSetAllocHook), which only exists in debug-CRT builds and would not
// cover the Release CI leg. If the sabotage case below ever passes on
// MSVC (i.e. the counter fails to see the sabotage allocation), the
// mechanism is broken, not the plugins: the [!shouldfail] sabotage case
// is the canary for exactly that. The counting is also blind to
// class-specific `operator new` overloads (e.g. JUCE's leak detector):
// only allocations through the global operators are counted.

#include <catch2/catch_test_macros.hpp>

#include <tracktion_engine/tracktion_engine.h>

#include "CvRackPlugins.h"
#include "GuitarPedalPlugins.h"
#include "HardwareRackPlugins.h"
#include "RpgSoundboardPlugin.h"
#include "SidechainCompressorPlugin.h"
#include "TcsTestSupport.h"
#include "VocalChannelPlugin.h"
#include "VocalPitchTunerPlugins.h"

#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <thread>

//==============================================================================
// Scoped global allocation counter.
//==============================================================================

namespace
{

std::atomic<std::size_t> g_allocationsDuringCounting { 0 };
std::atomic<bool> g_countAllocations { false };
std::atomic<std::thread::id> g_countedThread {};

void* countedNew (std::size_t size)
{
    if (g_countAllocations.load (std::memory_order_acquire)
        && std::this_thread::get_id() == g_countedThread.load (std::memory_order_relaxed))
    {
        g_allocationsDuringCounting.fetch_add (1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc (size))
        return p;
    throw std::bad_alloc {};
}

void* countedNewNoThrow (std::size_t size) noexcept
{
    if (g_countAllocations.load (std::memory_order_acquire)
        && std::this_thread::get_id() == g_countedThread.load (std::memory_order_relaxed))
    {
        g_allocationsDuringCounting.fetch_add (1, std::memory_order_relaxed);
    }
    return std::malloc (size);
}

// Counts allocations on the constructing thread only, between construction
// and destruction. Everything outside the scope — plugin construction,
// initialise(), the warm-up block — allocates freely and is not counted.
class ScopedAllocationCounting
{
public:
    ScopedAllocationCounting()
    {
        g_countedThread.store (std::this_thread::get_id(), std::memory_order_relaxed);
        g_allocationsDuringCounting.store (0, std::memory_order_relaxed);
        g_countAllocations.store (true, std::memory_order_release);
    }

    ~ScopedAllocationCounting()
    {
        g_countAllocations.store (false, std::memory_order_release);
    }

    ScopedAllocationCounting (const ScopedAllocationCounting&) = delete;
    ScopedAllocationCounting& operator= (const ScopedAllocationCounting&) = delete;

    [[nodiscard]] std::size_t count() const noexcept
    {
        return g_allocationsDuringCounting.load (std::memory_order_acquire);
    }
};

// Negative-control plugin: allocates once per render block, on purpose.
class SabotageAllocPlugin : public te::Plugin
{
public:
    static inline const char* xmlTypeName = "tcs_test_sabotage_alloc";

    explicit SabotageAllocPlugin (te::PluginCreationInfo info) : te::Plugin (info) {}

    juce::String getName() const override { return "Sabotage Alloc"; }
    // Selectable::getSelectableDescription() is pure virtual and te::Plugin
    // does not implement it (pinned Tracktion c629312, Selectable.h:45);
    // every real rack plugin implements it this way. Without it the canary
    // is abstract and MSVC rejects `new SabotageAllocPlugin` (C2259).
    juce::String getSelectableDescription() override { return getName(); }
    juce::String getPluginType() override { return xmlTypeName; }

    void initialise (const te::PluginInitialisationInfo&) override {}
    void deinitialise() override {}

    te::Plugin::BusLayout getBusses() const override
    {
        return te::Plugin::BusLayout::singleInOut (
            te::ChannelConfiguration::mono(), te::ChannelConfiguration::stereo());
    }

    void applyToBuffer (const te::PluginRenderContext& fc) override
    {
        // Deliberate heap allocation in the render path. The store to a
        // member is an observable side effect, so the compiler cannot
        // elide the allocation.
        float* const scratch = new float[16];
        float sum = 0.0f;
        for (int i = 0; i < 16; ++i)
        {
            scratch[static_cast<size_t> (i)] = static_cast<float> (i);
            sum += scratch[static_cast<size_t> (i)];
        }
        lastSum = sum;
        delete[] scratch;

        if (fc.destBuffer != nullptr)
            fc.destBuffer->clear();
    }

    float lastSum = 0.0f;
};

} // namespace

// Global replaceable operators: the counting shim for this executable.
// Defined in this TU only — no other TU in tcs_tests defines them.
void* operator new (std::size_t size) { return countedNew (size); }
void* operator new[] (std::size_t size) { return countedNew (size); }
void* operator new (std::size_t size, const std::nothrow_t&) noexcept { return countedNewNoThrow (size); }
void* operator new[] (std::size_t size, const std::nothrow_t&) noexcept { return countedNewNoThrow (size); }

//==============================================================================
// The A-M2 gate: 17 plugins x 100 blocks at 128 samples, 0 allocations.
//==============================================================================

TEST_CASE ("A-M2: no heap allocation in applyToBuffer across all 17 rack plugins", "[alloc][a-m2]")
{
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
                   "the A-M2 gate covers exactly the 17 rack plugins");

    for (const auto* type : pluginTypes)
    {
        auto plugin = fixture.createPlugin (type);
        REQUIRE (plugin != nullptr);
        plugin->initialise (te::PluginInitialisationInfo {
            tracktion::TimePosition::fromSeconds (0.0), 44100.0, 128 });
    }

    // 8 channels covers the widest plugin (TR-808: 5 outputs). Dummy
    // buffers only — no audio devices, no files.
    juce::AudioBuffer<float> buffer (8, 128);
    buffer.clear();
    te::MidiMessageArray midi;

    // Warm-up block outside the counter: first-block lazy state must not
    // pollute the measurement.
    for (const auto& plugin : fixture.plugins)
    {
        plugin->applyToBuffer (te::PluginRenderContext (
            &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));
    }

    std::size_t allocations = 0;
    {
        ScopedAllocationCounting counting;
        for (int block = 0; block < 100; ++block)
        {
            for (const auto& plugin : fixture.plugins)
            {
                plugin->applyToBuffer (te::PluginRenderContext (
                    &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));
            }
        }
        allocations = counting.count();
    }

    // TSan/ASan green is never proof of this — only this count is.
    CHECK (allocations == 0);

    for (const auto& plugin : fixture.plugins)
        plugin->deinitialise();
}

TEST_CASE ("A-M2: Voice808 engine triggers at full density allocate nothing", "[alloc][a-m2][voice808]")
{
    // Spec 01 AC-2: drive the TR-808 plugin at full density — every drum
    // note, every block — through the new pool/stealing/choke path and
    // assert zero audio-thread allocations. Reuses this TU's scoped
    // operator new counter; no other TU defines one.
    tcs::test::HeadlessTestEdit fixture;

    auto plugin = fixture.createPlugin (Tr808DrumPlugin::xmlTypeName);
    REQUIRE (plugin != nullptr);
    plugin->initialise (te::PluginInitialisationInfo {
        tracktion::TimePosition::fromSeconds (0.0), 44100.0, 128 });

    // 8 channels covers the TR-808's 5 outputs.
    juce::AudioBuffer<float> buffer (8, 128);
    buffer.clear();

    // All nine drum notes, every block: pool fills, stealing fires,
    // CH chokes OH — the whole engine path, at full density.
    te::MidiMessageArray midi;
    for (int note : { 36, 38, 41, 45, 48, 37, 39, 42, 46 })
        midi.addMidiMessage (juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (120)),
                             0.0, te::MPESourceID{});

    // Warm-up block outside the counter.
    plugin->applyToBuffer (te::PluginRenderContext (
        &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));

    std::size_t allocations = 0;
    {
        ScopedAllocationCounting counting;
        for (int block = 0; block < 100; ++block)
        {
            plugin->applyToBuffer (te::PluginRenderContext (
                &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));
        }
        allocations = counting.count();
    }

    CHECK (allocations == 0);

    plugin->deinitialise();
}

TEST_CASE ("A-M2 sabotage: the counter sees a heap allocation in a plugin render path", "[!shouldfail][alloc]")
{
    // Negative control for the counting shim. This test MUST fail: it
    // proves the counter can detect a render-path allocation. If it ever
    // passes, the counting mechanism is broken on that platform (see the
    // MSVC flag at the top of this file) — do not "fix" it by removing
    // the sabotage; the 0-alloc case above is the passing counterpart.
    tcs::test::HeadlessTestEdit fixture;
    fixture.engine.getPluginManager().createBuiltInType<SabotageAllocPlugin>();

    auto plugin = fixture.createPlugin (SabotageAllocPlugin::xmlTypeName);
    REQUIRE (plugin != nullptr);
    plugin->initialise (te::PluginInitialisationInfo {
        tracktion::TimePosition::fromSeconds (0.0), 44100.0, 128 });

    juce::AudioBuffer<float> buffer (2, 128);
    buffer.clear();
    te::MidiMessageArray midi;

    ScopedAllocationCounting counting;
    plugin->applyToBuffer (te::PluginRenderContext (
        &buffer, 0, 128, &midi, 0.0, {}, false, false, false, false));
    CHECK (counting.count() == 0); // FAILS by design: the sabotage allocates.

    plugin->deinitialise();
}
