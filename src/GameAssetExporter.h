#pragma once

// Platform-neutral game asset packaging: phase-locked adaptive BGM stems,
// VOX bark trimming/normalization and Godot 4 audio manifest export.

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>

#include "ExportPathGuard.h"
#include "LoudnessMeter.h"
#include "MixdownExporter.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace tcs
{
namespace game
{
struct StemLayer
{
    juce::String name;
    juce::Array<int> trackIndices; // empty => group by track-name prefix
};

struct ManifestAsset
{
    juce::String path;
    juce::String category;   // bgm / sfx / ambient / vox
    bool loop = false;
    double durationSec = 0.0;
    double lufs = -70.0;
    double peakDb = -70.0;
    juce::String variationGroup;
};

class GameAssetExporter
{
public:
    // O-m16 + P5-02: `sampleRate` <= 0 renders at the session (device)
    // rate; `format` "opus" writes `.opus` stems (lossy, opt-in), anything
    // else writes WAV. The silent stem for an unrenderable layer uses the
    // SAME rate and format as the sibling loop render, so the pair stays
    // phase-locked at any device rate.
    static int exportAdaptiveBgmStems (te::Edit& edit, double startBeat, double endBeat,
                                       const juce::File& outputRoot,
                                       const juce::Array<StemLayer>& layers,
                                       double targetLufs, juce::Array<juce::File>* outFiles = nullptr,
                                       double sampleRate = 0.0, const juce::String& format = "wav")
    {
        if (! std::isfinite (startBeat) || ! std::isfinite (endBeat) || endBeat <= startBeat
            || layers.isEmpty())
            return 0;

        const double sr = sampleRate > 0.0
            ? std::max (8000.0, sampleRate)
            : std::max (8000.0, edit.engine.getDeviceManager().getSampleRate());
        const bool wantOpus = format.trim().toLowerCase() == "opus";

        const auto bgmDir = outputRoot.getChildFile ("bgm");
        bgmDir.createDirectory();
        auto tracks = te::getAudioTracks (edit);
        juce::Array<bool> savedMutes;
        for (auto* track : tracks)
            savedMutes.add (track->isMuted (false));

        int written = 0;
        for (const auto& layer : layers)
        {
            // Recon6 Q-03: a layer name is a filename fragment, never a
            // path — `..` / `/` / `\` in it must not escape `bgmDir`.
            // Skipped here (defense in depth; the RPC boundary rejects it).
            if (! tcs::isSafeExportFileName (layer.name))
                continue;

            juce::Array<int> selected = layer.trackIndices;
            if (selected.isEmpty())
            {
                for (int i = 0; i < tracks.size(); ++i)
                    if (tracks[i]->getName().trim().startsWithIgnoreCase (layer.name))
                        selected.add (i);
            }
            if (selected.isEmpty())
                continue;

            for (int i = 0; i < tracks.size(); ++i)
                tracks[i]->setMute (! selected.contains (static_cast<int> (i)));

            const auto wav = bgmDir.getChildFile (layer.name + "_"
                + juce::String (startBeat, 0) + "-" + juce::String (endBeat, 0) + (wantOpus ? ".opus" : ".wav"));

            // The sanitised layer name above is the only reason this is
            // safe: assert the built file really is a child of `bgmDir`.
            jassert (tcs::isFileUnderDirectory (wav, bgmDir));
            if (! tcs::isFileUnderDirectory (wav, bgmDir))
                continue;

            const bool rendered = MixdownExporter::exportSeamlessLoopWav (
                edit, startBeat, endBeat, wav, targetLufs, 2.0, {}, sr, format);

            if (! rendered)
            {
                // An empty intensity layer still needs a phase-locked silent stem
                // so Godot's AudioStreamSynchronized crossfades stay frame-aligned.
                // O-m16: the stem is sized AND labelled at the same rate the
                // sibling loop render uses — a hardcoded 44100.0 here broke
                // phase-lock at a 48 kHz native device rate.
                const auto start = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (startBeat));
                const auto end = edit.tempoSequence.toTime (tracktion::BeatPosition::fromBeats (endBeat));
                const int frames = juce::jmax (64, static_cast<int> (std::lround (
                    (end.inSeconds() - start.inSeconds()) * sr)));
                juce::AudioBuffer<float> silent (2, frames);
                silent.clear();
                if (wantOpus)
                    writeOpus (silent, wav, sr, 2);
                else
                    writeWav (silent, wav, sr, 2);
            }

            if (wav.existsAsFile() && wav.getSize() > 44)
            {
                if (outFiles != nullptr)
                    outFiles->add (wav);
                ++written;
            }
        }

        for (int i = 0; i < tracks.size(); ++i)
            tracks[i]->setMute (savedMutes.getUnchecked (i));
        return written;
    }

    // One entry per written bark, parallel to `outFiles`: the
    // loudness-apply record for that bark — `limited` is true only when
    // the sample-peak ceiling bound and reduced the gain, with
    // `achievedLufs` the LUFS actually reached vs the target
    // (spec 02, rule 4). Entries are appended only for barks that were
    // actually written, at the same place `outFiles` is appended.
    static int processVoxBarkBatch (const juce::Array<juce::File>& inputFiles,
                                    const juce::File& outputRoot, const juce::String& actor,
                                    const juce::String& action, double targetLufs,
                                    juce::Array<juce::File>* outFiles = nullptr,
                                    juce::Array<tcs::loudness::LoudnessApplyResult>* outApply = nullptr)
    {
        // Recon6 Q-03: actor/action are filename fragments, never paths —
        // `..` / `/` / `\` in them must not escape `voxDir`. Refused here
        // (defense in depth; the RPC boundary rejects the prefix too).
        // Empty values keep their old "actor" / "bark" fallbacks.
        const auto safeActor = actor.isNotEmpty() ? actor : juce::String ("actor");
        const auto safeAction = action.isNotEmpty() ? action : juce::String ("bark");
        if (! tcs::isSafeExportFileName (safeActor) || ! tcs::isSafeExportFileName (safeAction))
            return 0;

        // P-09: the K-weighted meter in the per-file loop below runs two
        // recursive IIR filters per frame; same guard as
        // MixdownExporter::exportSeamlessLoopWav (see there for the why).
        juce::ScopedNoDenormals noDenormals;

        const auto voxDir = outputRoot.getChildFile ("vox");
        voxDir.createDirectory();
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        const double threshold = std::pow (10.0, -50.0 / 20.0);
        int written = 0;

        for (const auto& input : inputFiles)
        {
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (input));
            if (reader == nullptr || reader->lengthInSamples <= 0)
                continue;

            const int channels = juce::jlimit (1, 2, static_cast<int> (reader->numChannels));
            const int frames = static_cast<int> (reader->lengthInSamples);
            juce::AudioBuffer<float> source (channels, frames);
            source.clear();
            reader->read (&source, 0, frames, 0, true, channels > 1);

            int first = frames;
            int last = -1;
            for (int i = 0; i < frames; ++i)
            {
                float mag = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                    mag = juce::jmax (mag, std::abs (source.getSample (ch, i)));
                if (mag > static_cast<float> (threshold))
                {
                    if (first == frames) first = i;
                    last = i;
                }
            }
            if (last <= first)
                continue;

            const double sr = reader->sampleRate;
            const int headFrames = static_cast<int> (std::lround (0.015 * sr));
            const int tailFrames = static_cast<int> (std::lround (0.040 * sr));
            const int start = juce::jmax (0, first - headFrames);
            const int end = juce::jmin (frames - 1, last + tailFrames);
            const int outFrames = end - start + 1;
            juce::AudioBuffer<float> bark (channels, outFrames);
            bark.clear();

            for (int ch = 0; ch < channels; ++ch)
            {
                for (int i = 0; i < outFrames; ++i)
                    bark.setSample (ch, i, source.getSample (ch, start + i));

                const int fadeIn = juce::jmin (headFrames, outFrames / 4);
                const int fadeOut = juce::jmin (tailFrames, outFrames / 4);
                for (int i = 0; i < fadeIn; ++i)
                    bark.setSample (ch, i, bark.getSample (ch, i)
                        * (static_cast<float> (i) / static_cast<float> (fadeIn)));
                for (int i = 0; i < fadeOut; ++i)
                    bark.setSample (ch, outFrames - 1 - i, bark.getSample (ch, outFrames - 1 - i)
                        * (static_cast<float> (i) / static_cast<float> (fadeOut)));
            }

            tcs::loudness::KWeightedLoudnessMeter meter (sr, channels);
            meter.reserveForFrames (outFrames);
            for (int i = 0; i < outFrames; ++i)
                meter.processFrame (bark.getSample (0, i), channels > 1 ? bark.getSample (1, i) : 0.0f);

            const double lufs = meter.getLoudnessLufs();
            const float peak = bark.getMagnitude (0, outFrames);
            // F-04: this is a SAMPLE-peak ceiling (-1 dBFS), NOT a true-peak
            // ceiling — see docs/LOUDNESS_TARGETS.md. True peak is
            // unmeasured here; the pinned target is -1.5 dBTP for game
            // SFX/VO.
            // Spec 02, rule 4: the gain comes from the factored
            // computeLimitedGain, which records whether the sample-peak
            // ceiling bound and the LUFS actually achieved.
            const auto apply = tcs::loudness::computeLimitedGain (
                lufs, static_cast<double> (peak),
                juce::jlimit (-60.0, 0.0, targetLufs), -1.0);
            const double gain = apply.gain;
            for (int ch = 0; ch < channels; ++ch)
                for (int i = 0; i < outFrames; ++i)
                    bark.setSample (ch, i, juce::jlimit (-1.0f, 1.0f,
                        static_cast<float> (static_cast<double> (bark.getSample (ch, i)) * gain)));

            const auto prefix = safeActor + "_" + safeAction;
            const auto wav = voxDir.getChildFile (prefix + "_"
                + juce::String (written + 1).paddedLeft ('0', 2) + ".wav");

            // The sanitised actor/action above are the only reason this is
            // safe: assert the built file really is a child of `voxDir`.
            jassert (tcs::isFileUnderDirectory (wav, voxDir));
            if (! tcs::isFileUnderDirectory (wav, voxDir))
                continue;

            if (writeWav (bark, wav, sr, channels))
            {
                if (outFiles != nullptr)
                    outFiles->add (wav);
                if (outApply != nullptr)
                    outApply->add (apply);
                ++written;
            }
        }
        return written;
    }

    // Atomic WAV write (recon6 Q-02/F-02): `.tmp` sibling + rename, so a
    // failed write never truncates a previous good file in place. See
    // ExportPathGuard.h for the shared helper.
    static bool writeWav (const juce::AudioBuffer<float>& buffer, const juce::File& file,
                          double sampleRate = 44100.0, int channels = 2)
    {
        return tcs::writeWavAtomic (buffer, file, sampleRate, channels);
    }

    // P5-02: atomic Opus write, same contract as writeWav. Opus is lossy
    // and opt-in only; the encoder resamples to its native 48 kHz
    // internally, so sampleRate is the buffer's rate.
    static bool writeOpus (const juce::AudioBuffer<float>& buffer, const juce::File& file,
                           double sampleRate = 44100.0, int channels = 2)
    {
        return tcs::writeOpusAtomic (buffer, file, sampleRate, channels);
    }

    static ManifestAsset analyseAsset (const juce::File& file, const juce::String& relativePath,
                                       const juce::String& category, bool loop,
                                       const juce::String& variationGroup = {})
    {
        ManifestAsset asset;
        asset.path = relativePath;
        asset.category = category;
        asset.loop = loop;
        asset.variationGroup = variationGroup.isEmpty() ? category : variationGroup;

        // P-09: same denormal guard as processVoxBarkBatch above — the
        // K-weighted meter loop below drives recursive IIR filters.
        juce::ScopedNoDenormals noDenormals;

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0.0)
            return asset;

        const int frames = static_cast<int> (reader->lengthInSamples);
        const int channels = juce::jlimit (1, 2, static_cast<int> (reader->numChannels));
        asset.durationSec = static_cast<double> (reader->lengthInSamples) / reader->sampleRate;
        juce::AudioBuffer<float> buffer (channels, frames);
        buffer.clear();
        reader->read (&buffer, 0, frames, 0, true, channels > 1);
        asset.peakDb = 20.0 * std::log10 (std::max (1.0e-6,
            static_cast<double> (buffer.getMagnitude (0, frames))));

        tcs::loudness::KWeightedLoudnessMeter meter (reader->sampleRate, channels);
        meter.reserveForFrames (frames);
        for (int i = 0; i < frames; ++i)
            meter.processFrame (buffer.getSample (0, i), channels > 1 ? buffer.getSample (1, i) : 0.0f);
        asset.lufs = meter.getLoudnessLufs();
        return asset;
    }

    static bool writeAudioManifestJson (const juce::File& outputRoot, double bpm,
                                        const juce::Array<ManifestAsset>& assets)
    {
        auto* object = new juce::DynamicObject();
        object->setProperty ("schema_version", 1);
        object->setProperty ("bpm", bpm);

        juce::Array<juce::var> entries;
        for (const auto& asset : assets)
        {
            auto* entry = new juce::DynamicObject();
            entry->setProperty ("path", asset.path);
            entry->setProperty ("category", asset.category);
            entry->setProperty ("loop", asset.loop);
            entry->setProperty ("duration_sec", asset.durationSec);
            entry->setProperty ("lufs", asset.lufs);
            entry->setProperty ("peak_db", asset.peakDb);
            entry->setProperty ("variation_group", asset.variationGroup);
            entries.add (juce::var (entry));
        }
        object->setProperty ("assets", juce::var (entries));

        outputRoot.createDirectory();
        const auto file = outputRoot.getChildFile ("audio_manifest.json");
        return file.replaceWithText (juce::JSON::toString (juce::var (object), true));
    }
};
} // namespace game
} // namespace tcs
