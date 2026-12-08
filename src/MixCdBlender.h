#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "ExportPathGuard.h"

namespace tcs
{

struct CamelotKey
{
    int number = 8;
    bool isMajor = true;
    std::string code = "8B";
};

struct MixTrackEntry
{
    juce::File wavFile;
    double bpm = 120.0;
    std::string keyName = "C";
    bool isMajor = true;
};

struct MixBlendResult
{
    bool success = false;
    juce::File outputFile;
    int tracksBlended = 0;
    double totalDurationSec = 0.0;
    float peakDb = -100.0f;
};

class MixCdBlender
{
public:
    static CamelotKey toCamelot (const std::string& keyName, bool isMajor)
    {
        static const std::array<std::pair<const char*, int>, 17> kMajorMap {{
            { "B", 1 }, { "F#", 2 }, { "Gb", 2 }, { "Db", 3 }, { "C#", 3 },
            { "Ab", 4 }, { "G#", 4 }, { "Eb", 5 }, { "D#", 5 }, { "Bb", 6 }, { "A#", 6 },
            { "F", 7 }, { "C", 8 }, { "G", 9 }, { "D", 10 }, { "A", 11 }, { "E", 12 }
        }};
        static const std::array<std::pair<const char*, int>, 17> kMinorMap {{
            { "Ab", 1 }, { "G#", 1 }, { "Eb", 2 }, { "D#", 2 }, { "Bb", 3 }, { "A#", 3 },
            { "F", 4 }, { "C", 5 }, { "G", 6 }, { "D", 7 }, { "A", 8 },
            { "E", 9 }, { "B", 10 }, { "F#", 11 }, { "Gb", 11 }, { "C#", 12 }, { "Db", 12 }
        }};

        int num = 8;
        const auto& table = isMajor ? kMajorMap : kMinorMap;
        for (const auto& kv : table)
        {
            if (keyName == kv.first)
            {
                num = kv.second;
                break;
            }
        }
        return { num, isMajor, std::to_string (num) + (isMajor ? "B" : "A") };
    }

    static int camelotDistance (const CamelotKey& a, const CamelotKey& b)
    {
        const int diff = std::abs (a.number - b.number);
        const int ringDist = std::min (diff, 12 - diff);
        return ringDist + ((a.isMajor == b.isMajor) ? 0 : 1);
    }

    static std::vector<MixTrackEntry> orderForHarmonicMix (const std::vector<MixTrackEntry>& tracks)
    {
        if (tracks.size() <= 2)
            return tracks;

        std::vector<MixTrackEntry> remaining = tracks;
        std::vector<MixTrackEntry> ordered;
        ordered.reserve (tracks.size());
        ordered.push_back (remaining.front());
        remaining.erase (remaining.begin());

        while (! remaining.empty())
        {
            const auto curCam = toCamelot (ordered.back().keyName, ordered.back().isMajor);
            size_t bestIdx = 0;
            double bestScore = 1e9;

            for (size_t i = 0; i < remaining.size(); ++i)
            {
                const auto candCam = toCamelot (remaining[i].keyName, remaining[i].isMajor);
                const double keyPenalty = static_cast<double> (camelotDistance (curCam, candCam)) * 10.0;
                const double bpmPenalty = std::abs (remaining[i].bpm - ordered.back().bpm) * 0.5;
                const double score = keyPenalty + bpmPenalty;
                if (score < bestScore)
                {
                    bestScore = score;
                    bestIdx = i;
                }
            }

            ordered.push_back (remaining[bestIdx]);
            remaining.erase (remaining.begin() + static_cast<ptrdiff_t> (bestIdx));
        }

        return ordered;
    }

    // F-06: `targetSampleRate` pins the blend rate. 0.0 (default) keeps
    // the old behaviour — the first playlist file's rate — so the smoke
    // test and any caller that does not know the session rate are
    // unchanged; the RPC handler passes the device rate so a blend of
    // 44.1 kHz and 48 kHz files lands at the session rate instead of
    // whichever file happened to be first.
    static MixBlendResult renderSeamlessMixCd (
        const std::vector<MixTrackEntry>& tracks,
        const juce::File& outWav,
        double crossfadeSec = 4.0,
        bool harmonicReorder = true,
        double targetSampleRate = 0.0)
    {
        MixBlendResult res;
        if (tracks.empty())
            return res;

        const auto playlist = harmonicReorder ? orderForHarmonicMix (tracks) : tracks;

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();

        double targetSr = 44100.0;
        const bool targetSrFromCaller = targetSampleRate > 0.0;
        if (targetSrFromCaller)
            targetSr = std::max (8000.0, targetSampleRate);
        std::vector<juce::AudioBuffer<float>> decoded;
        decoded.reserve (playlist.size());

        for (const auto& entry : playlist)
        {
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (entry.wavFile));
            if (reader == nullptr || reader->lengthInSamples <= 0)
                continue;

            if (decoded.empty() && ! targetSrFromCaller)
                targetSr = std::max (8000.0, reader->sampleRate);

            const int len = static_cast<int> (reader->lengthInSamples);
            const double srcSr = std::max (8000.0, reader->sampleRate);
            juce::AudioBuffer<float> raw (static_cast<int> (reader->numChannels), len);
            reader->read (&raw, 0, len, 0, true, true);

            if (std::abs (srcSr - targetSr) <= 1.0)
            {
                juce::AudioBuffer<float> stereo (2, len);
                stereo.clear();
                stereo.copyFrom (0, 0, raw, 0, 0, len);
                stereo.copyFrom (1, 0, raw, (raw.getNumChannels() >= 2) ? 1 : 0, 0, len);
                decoded.push_back (std::move (stereo));
            }
            else
            {
                // F-06: the hand-rolled linear interpolation had no
                // anti-alias filter — a 48 kHz file downsampled to 44.1 kHz
                // folded its top octave back into the audible band.
                // juce::LagrangeInterpolator (4-point, in juce_audio_basics;
                // alias verified at JUCE pin d60b7a7) is a proper
                // band-limited-ish resampler for this one-shot use. The
                // 6-argument process() feeds zeros past the end of the
                // source instead of reading out of bounds. It carries a
                // 2-sample algorithmic latency, which is inaudible here
                // (crossfades are seconds long; track alignment is by
                // buffer length, not by sample).
                const double ratio = srcSr / targetSr;
                const int outLen = std::max (1, static_cast<int> (std::llround (static_cast<double> (len) * targetSr / srcSr)));
                juce::AudioBuffer<float> stereo (2, outLen);
                stereo.clear();
                const float* inL = raw.getReadPointer (0);
                const float* inR = raw.getReadPointer ((raw.getNumChannels() >= 2) ? 1 : 0);
                float* dstL = stereo.getWritePointer (0);
                float* dstR = stereo.getWritePointer (1);
                juce::LagrangeInterpolator interpL, interpR;
                interpL.process (ratio, inL, dstL, outLen, len, 0);
                interpR.process (ratio, inR, dstR, outLen, len, 0);
                decoded.push_back (std::move (stereo));
            }
        }

        if (decoded.empty())
            return res;

        const int xfadeReq = std::max (64, static_cast<int> (std::llround (std::max (0.1, crossfadeSec) * targetSr)));
        int totalFrames = decoded[0].getNumSamples();
        std::vector<int> startOffsets (decoded.size(), 0);

        for (size_t i = 1; i < decoded.size(); ++i)
        {
            const int prevLen = decoded[i - 1].getNumSamples();
            const int curLen  = decoded[i].getNumSamples();
            const int overlap = std::min ({ xfadeReq, prevLen / 2, curLen / 2 });
            startOffsets[i] = std::max (0, totalFrames - overlap);
            totalFrames = std::max (totalFrames, startOffsets[i] + curLen);
        }

        juce::AudioBuffer<float> mix (2, totalFrames);
        mix.clear();

        for (size_t i = 0; i < decoded.size(); ++i)
        {
            const auto& clip = decoded[i];
            const int len = clip.getNumSamples();
            const int offset = startOffsets[i];

            const int fadeInLen = (i > 0)
                                      ? std::min ({ xfadeReq, decoded[i - 1].getNumSamples() / 2, len / 2 })
                                      : 0;
            const int fadeOutLen = (i + 1 < decoded.size())
                                       ? std::min ({ xfadeReq, len / 2, decoded[i + 1].getNumSamples() / 2 })
                                       : 0;

            for (int ch = 0; ch < 2; ++ch)
            {
                const float* src = clip.getReadPointer (ch);
                float* dst = mix.getWritePointer (ch);
                for (int s = 0; s < len; ++s)
                {
                    float gain = 1.0f;
                    if (fadeInLen > 0 && s < fadeInLen)
                    {
                        const float t = static_cast<float> (s) / static_cast<float> (fadeInLen);
                        gain *= std::sin (t * juce::MathConstants<float>::halfPi);
                    }
                    if (fadeOutLen > 0 && s >= len - fadeOutLen)
                    {
                        const float t = static_cast<float> (len - s) / static_cast<float> (fadeOutLen);
                        gain *= std::sin (t * juce::MathConstants<float>::halfPi);
                    }
                    dst[offset + s] += src[s] * gain;
                }
            }
        }

        const float maxMag = mix.getMagnitude (0, totalFrames);
        const float ceiling = juce::Decibels::decibelsToGain (-1.0f);
        if (maxMag > ceiling && maxMag > 1e-6f)
            mix.applyGain (ceiling / maxMag);

        // Atomic write (recon6 Q-02/F-02): the blend goes to a `.tmp`
        // sibling and is renamed into place only once the writer is closed
        // and the write verified — never `deleteFile` + truncate in place,
        // so a failed blend leaves the previous good file byte-identical.
        outWav.getParentDirectory().createDirectory();
        const auto tmpWav = tcs::tempSiblingFor (outWav);
        tmpWav.deleteFile(); // stale .tmp from a crashed blend is ours to remove

        bool writtenOk = false;
        {
            juce::WavAudioFormat wav;
            if (auto stream = std::unique_ptr<juce::OutputStream> (tmpWav.createOutputStream()))
            {
                auto opts = juce::AudioFormatWriterOptions()
                                .withSampleRate (targetSr)
                                .withNumChannels (2)
                                .withBitsPerSample (16);
                if (auto writer = wav.createWriterFor (stream, opts))
                    writtenOk = writer->writeFromAudioSampleBuffer (mix, 0, totalFrames);
            }
        } // writer + stream closed here: Windows cannot rename an open file

        if (writtenOk && tcs::atomicReplaceFile (tmpWav, outWav))
        {
            res.success = true;
            res.outputFile = outWav;
            res.tracksBlended = static_cast<int> (decoded.size());
            res.totalDurationSec = static_cast<double> (totalFrames) / targetSr;
            res.peakDb = juce::Decibels::gainToDecibels (std::max (1e-6f, mix.getMagnitude (0, totalFrames)));
        }
        else
        {
            tmpWav.deleteFile();
        }

        return res;
    }
};

} // namespace tcs
