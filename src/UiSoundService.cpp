#include "UiSoundService.h"

#include "SfxForgeEngine.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_data_structures/juce_data_structures.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace tcs
{
namespace ui
{
std::atomic<bool> UiSoundService::headless { false };
UiSoundService* UiSoundService::currentInstance = nullptr;

namespace
{
struct SoundSpec
{
    const char* name;
    tcs::game::SfxCategory category;
    double durationSec;
    int seed;
};

const SoundSpec specs[UiSoundService::numSounds] = {
    { "click",   tcs::game::SfxCategory::uiClick,     0.055, 101 },
    { "blip",    tcs::game::SfxCategory::sciFiPulse,  0.080, 202 },
    { "beep",    tcs::game::SfxCategory::sciFiPulse,  0.100, 303 },
    { "success", tcs::game::SfxCategory::sciFiPulse,  0.140, 404 },
    { "back",    tcs::game::SfxCategory::uiClick,     0.070, 505 },
    { "error",   tcs::game::SfxCategory::sciFiPulse,  0.120, 606 },
    { "toggle",  tcs::game::SfxCategory::uiClick,     0.045, 707 }
};

juce::File settingsFile()
{
    if (UiSoundService::isHeadless())
        return juce::File::getSpecialLocation (juce::File::tempDirectory)
            .getChildFile ("tcs_ui_sounds_headless.ini");
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("Toxic Creationz Studio").getChildFile ("ui_sounds.ini");
}

int indexOf (const juce::String& name)
{
    for (int i = 0; i < UiSoundService::numSounds; ++i)
        if (name == specs[static_cast<size_t> (i)].name)
            return i;
    return -1;
}
}

UiSoundService::UiSoundService()
{
    currentInstance = this;
    loadSettings();
    renderBank (42);
}

UiSoundService::~UiSoundService()
{
    if (currentInstance == this)
        currentInstance = nullptr;

    for (auto& voice : voices)
    {
        voice.sound.store (-1, std::memory_order_release);
        voice.position.store (0, std::memory_order_release);
    }
}

juce::StringArray UiSoundService::soundNames()
{
    juce::StringArray out;
    for (const auto& spec : specs)
        out.add (spec.name);
    return out;
}

int UiSoundService::durationMs (const juce::String& name)
{
    const int index = indexOf (name);
    return index < 0 ? 0 : static_cast<int> (specs[static_cast<size_t> (index)].durationSec * 1000.0);
}

void UiSoundService::renderBank (int seed)
{
    lastSeed = seed;
    std::array<juce::AudioBuffer<float>, numSounds> nextBank;
    for (int i = 0; i < numSounds; ++i)
    {
        const auto& spec = specs[static_cast<size_t> (i)];
        auto params = tcs::game::SfxRenderParams {};
        params.seed = static_cast<std::uint64_t> (juce::jmax (0, seed)) + static_cast<std::uint64_t> (spec.seed);
        params.durationSec = spec.durationSec;
        params.peakDb = -1.0;
        nextBank[static_cast<size_t> (i)] = tcs::game::SfxForgeEngine::renderSfx (spec.category, params);
    }
    const juce::SpinLock::ScopedLockType lock (bankLock);
    bank = std::move (nextBank);
}

void UiSoundService::play (const juce::String& name)
{
    if (! enabled.load (std::memory_order_acquire))
        return;
    const int index = indexOf (name);
    if (index < 0)
        return;
    const int slot = nextVoice.fetch_add (1, std::memory_order_relaxed) % maxVoices;
    auto& voice = voices[static_cast<size_t> (slot)];
    voice.sound.store (index, std::memory_order_release);
    voice.position.store (0, std::memory_order_release);
    voice.velocity.store (1.0f, std::memory_order_release);
}

bool UiSoundService::loadCustomSlot (int customIdx, const juce::File& wavFile)
{
    if (customIdx < 0 || customIdx >= numCustomSlots || ! wavFile.existsAsFile())
        return false;
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wavFile));
    if (reader == nullptr || reader->lengthInSamples <= 0)
        return false;
    const int n = static_cast<int> (std::min<juce::int64> (reader->lengthInSamples, 44100 * 30));
    juce::AudioBuffer<float> loaded (1, n);
    loaded.clear();
    reader->read (&loaded, 0, n, 0, true, false);
    const juce::SpinLock::ScopedLockType lock (bankLock);
    customSlots[static_cast<size_t> (customIdx)] = std::move (loaded);
    return true;
}

void UiSoundService::playCustomSlot (int customIdx)
{
    if (! enabled.load (std::memory_order_acquire) || customIdx < 0 || customIdx >= numCustomSlots)
        return;
    const int slot = nextVoice.fetch_add (1, std::memory_order_relaxed) % maxVoices;
    auto& voice = voices[static_cast<size_t> (slot)];
    voice.sound.store (numSounds + customIdx, std::memory_order_release);
    voice.position.store (0, std::memory_order_release);
    voice.velocity.store (1.0f, std::memory_order_release);
}

void UiSoundService::renderCallbackBlock (float* const* outputs, int numChannels, int numSamples) noexcept
{
    if (outputs == nullptr || numChannels <= 0 || numSamples <= 0)
        return;
    for (int ch = 0; ch < numChannels; ++ch)
        if (outputs[ch] != nullptr)
            std::fill (outputs[ch], outputs[ch] + numSamples, 0.0f);

    if (! enabled.load (std::memory_order_acquire))
        return;

    const juce::SpinLock::ScopedTryLockType tryLock (bankLock);
    if (! tryLock.isLocked())
        return;

    const float gain = static_cast<float> (std::pow (10.0,
        juce::jlimit (-60.0, 0.0, volumeDb.load (std::memory_order_relaxed)) / 20.0));

    for (auto& voice : voices)
    {
        const int soundIndex = voice.sound.load (std::memory_order_acquire);
        if (soundIndex < 0 || soundIndex >= (numSounds + numCustomSlots))
            continue;
        const auto& buffer = (soundIndex < numSounds)
            ? bank[static_cast<size_t> (soundIndex)]
            : customSlots[static_cast<size_t> (soundIndex - numSounds)];
        if (buffer.getNumSamples() <= 0 || buffer.getNumChannels() <= 0)
            continue;

        // P-02: hoist the per-voice position/velocity atomics into locals
        // and store the position back once per block (also on the
        // end-of-sample early break below) instead of one atomic load +
        // store per sample. The voice still stops at the same sample:
        // `pos` is re-checked against the buffer length every iteration.
        // P-06 wave 1 (same shape): one read pointer for the bank buffer.
        int pos = voice.position.load (std::memory_order_relaxed);
        const float velocity = voice.velocity.load (std::memory_order_relaxed);
        const float* bankData = buffer.getReadPointer (0);

        for (int i = 0; i < numSamples; ++i)
        {
            if (pos >= buffer.getNumSamples())
            {
                voice.sound.store (-1, std::memory_order_release);
                break;
            }
            const float sample = bankData[pos] * gain * velocity;
            for (int ch = 0; ch < numChannels; ++ch)
                if (outputs[ch] != nullptr)
                    outputs[ch][i] += sample;
            ++pos;
        }
        voice.position.store (pos, std::memory_order_relaxed);
    }
}

void UiSoundService::setEnabled (bool value) noexcept
{
    enabled.store (value, std::memory_order_release);
}

void UiSoundService::setVolumeDb (double db) noexcept
{
    volumeDb.store (juce::jlimit (-60.0, 0.0, db), std::memory_order_release);
}

void UiSoundService::saveSettings() const
{
    juce::PropertiesFile::Options options;
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile file (settingsFile(), options);
    file.setValue ("enabled", enabled.load (std::memory_order_acquire));
    file.setValue ("volume_db", volumeDb.load (std::memory_order_relaxed));
    file.setValue ("seed", lastSeed);
    file.save();
}

void UiSoundService::loadSettings()
{
    juce::PropertiesFile::Options options;
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    juce::PropertiesFile file (settingsFile(), options);
    enabled.store (file.getBoolValue ("enabled", true), std::memory_order_release);
    volumeDb.store (juce::jlimit (-60.0, 0.0, file.getDoubleValue ("volume_db", -18.0)),
                    std::memory_order_release);
    lastSeed = file.getIntValue ("seed", 42);
}
} // namespace ui
} // namespace tcs
