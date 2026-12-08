#include "WaveformEditorComponent.h"
#include "AudioToMidiTranscriber.h"
#include "RenderProgressWindow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <vector>

namespace
{
constexpr int kFftSize = 512;

void fft512 (std::array<float, kFftSize>& re, std::array<float, kFftSize>& im, bool inverse)
{
    for (int i = 1, j = 0; i < kFftSize; ++i)
    {
        int bit = kFftSize >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap (re[static_cast<size_t> (i)], re[static_cast<size_t> (j)]);
            std::swap (im[static_cast<size_t> (i)], im[static_cast<size_t> (j)]);
        }
    }

    const float sign = inverse ? 1.0f : -1.0f;
    for (int len = 2; len <= kFftSize; len <<= 1)
    {
        const float ang = sign * juce::MathConstants<float>::twoPi / static_cast<float> (len);
        const float wlenR = std::cos (ang);
        const float wlenI = std::sin (ang);
        for (int i = 0; i < kFftSize; i += len)
        {
            float wR = 1.0f, wI = 0.0f;
            const int half = len >> 1;
            for (int j = 0; j < half; ++j)
            {
                const size_t idx1 = static_cast<size_t> (i + j);
                const size_t idx2 = static_cast<size_t> (i + j + half);
                const float uR = re[idx1], uI = im[idx1];
                const float vR = re[idx2] * wR - im[idx2] * wI;
                const float vI = re[idx2] * wI + im[idx2] * wR;
                re[idx1] = uR + vR;
                im[idx1] = uI + vI;
                re[idx2] = uR - vR;
                im[idx2] = uI - vI;
                const float nextR = wR * wlenR - wI * wlenI;
                wI = wR * wlenI + wI * wlenR;
                wR = nextR;
            }
        }
    }

    if (inverse)
    {
        const float invN = 1.0f / static_cast<float> (kFftSize);
        for (int i = 0; i < kFftSize; ++i)
        {
            re[static_cast<size_t> (i)] *= invN;
            im[static_cast<size_t> (i)] *= invN;
        }
    }
}

juce::Colour spectrogramHeatColour (float norm)
{
    const float v = juce::jlimit (0.0f, 1.0f, norm);
    if (v < 0.35f)
        return juce::Colour (0xff0c1322).interpolatedWith (juce::Colour (0xff0284c7), v / 0.35f);
    if (v < 0.72f)
        return juce::Colour (0xff0284c7).interpolatedWith (juce::Colour (0xff10b981), (v - 0.35f) / 0.37f);
    return juce::Colour (0xff10b981).interpolatedWith (juce::Colour (0xfffbbf24), (v - 0.72f) / 0.28f);
}

// Result of an async waveform summary build (audit A-m3). Built on the
// render pool from the file alone, then swapped into the component on the
// message thread. Never holds the component or the Edit.
struct WaveformSummary
{
    std::vector<float> peakMinL, peakMaxL;
    std::vector<float> peakMinR, peakMaxR;
    juce::Image spectrogramImage;
    double sampleRate = 44100.0;
    juce::int64 totalSamples = 0;
    int channels = 0;
};
}

WaveformEditorComponent::WaveformEditorComponent()
{
    setOpaque (true);

    addAndMakeVisible (titleLabel);
    titleLabel.setText ("WAVEFORM EDITOR", juce::dontSendNotification);
    titleLabel.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xff34d399));

    spectrogramToggle.setClickingTogglesState (true);
    spectrogramToggle.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff0284c7));
    spectrogramToggle.onClick = [this] { repaint(); };

    for (auto* btn : { &spectrogramToggle, &normalizeButton, &reverseButton, &fadeInButton,
                       &fadeOutButton, &silenceButton, &denoiseButton, &selectAllButton,
                       &toMidiButton, &matchFxButton })
    {
        addAndMakeVisible (btn);
    }

    normalizeButton.onClick = [this] { triggerOperation (DspOperation::normalize); };
    reverseButton.onClick   = [this] { triggerOperation (DspOperation::reverse); };
    fadeInButton.onClick    = [this] { triggerOperation (DspOperation::fadeIn); };
    fadeOutButton.onClick   = [this] { triggerOperation (DspOperation::fadeOut); };
    silenceButton.onClick   = [this] { triggerOperation (DspOperation::silence); };
    denoiseButton.onClick   = [this] { triggerOperation (DspOperation::denoise); };

    selectAllButton.onClick = [this]
    {
        selStartNorm = 0.0;
        selEndNorm   = 1.0;
        repaint();
    };

    toMidiButton.onClick = [this]
    {
        if (edit == nullptr || ! targetClipID.isValid())
            return;

        const auto res = AudioToMidiTranscriber::transcribeClipToMidi (*edit, targetClipID, -1, {});

        if (res.success && onTranscribedToMidi)
            onTranscribedToMidi (res.targetTrackIndex, res.createdClipID, static_cast<int> (res.notes.size()));
        else if (! res.success && onWaveformBounced && res.errorMessage.isNotEmpty())
            onWaveformBounced ("Transcribe failed: " + res.errorMessage);
    };

    matchFxButton.onClick = [this]
    {
        if (edit != nullptr && targetClipID.isValid() && onMatchFxRequested)
            onMatchFxRequested (targetClipID);
    };

    popOutButton.setTooltip ("Pop out Waveform Editor into a floating window");
    popOutButton.onClick = [this] { if (onPopOut) onPopOut(); };
    addChildComponent (popOutButton);
}

WaveformEditorComponent::~WaveformEditorComponent()
{
    popOutButton.onClick = nullptr;
    onPopOut = nullptr;
    onMatchFxRequested = nullptr;
    setTarget (nullptr, {});
}

void WaveformEditorComponent::setPopOutButtonVisible (bool visible)
{
    popOutButton.setVisible (visible);
    resized();
}

juce::File WaveformEditorComponent::getDefaultTakesDirectory (const juce::File& currentEditFile)
{
    if (currentEditFile != juce::File() && currentEditFile.getParentDirectory().isDirectory())
        return currentEditFile.getParentDirectory().getChildFile ("Takes");

    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
             .getChildFile ("Toxic Creationz Studio")
             .getChildFile ("Takes");
}

void WaveformEditorComponent::setTarget (te::Edit* targetEdit, tracktion::EditItemID clipID)
{
    const bool clipChanged = (edit != targetEdit || targetClipID != clipID);
    edit = targetEdit;
    targetClipID = clipID;
    if (clipChanged)
    {
        viewStartNorm = 0.0;
        viewEndNorm   = 1.0;
    }

    // No valid WaveAudioClip ID was supplied: auto-bind to the first one.
    if (edit != nullptr && ! clipID.isValid() && resolveWaveClip() == nullptr)
    {
        for (auto* track : te::getAudioTracks (*edit))
        {
            for (auto* clip : track->getClips())
            {
                if (auto* wc = dynamic_cast<te::WaveAudioClip*> (clip))
                {
                    targetClipID = wc->itemID;
                    break;
                }
            }

            if (resolveWaveClip() != nullptr)
                break;
        }
    }

    cachedFile = juce::File();
    reloadWaveformSummary();
    repaint();
}

void WaveformEditorComponent::syncFromEdit()
{
    // Strictly read-only sync: never touch UndoManager.
    cachedFile = juce::File();
    reloadWaveformSummary();
    repaint();
}

te::WaveAudioClip* WaveformEditorComponent::resolveWaveClip() const
{
    if (edit == nullptr || ! targetClipID.isValid())
        return nullptr;

    for (auto* track : te::getAudioTracks (*edit))
        for (auto* clip : track->getClips())
            if (clip->itemID == targetClipID)
                return dynamic_cast<te::WaveAudioClip*> (clip);

    return nullptr;
}

// Worker-thread half of reloadWaveformSummary (audit A-m3): reads the whole
// file into peak buckets plus the spectrogram strip. Touches no component
// or Edit state — only the file and the result struct — so it is safe to run
// on the render pool.
static void buildWaveformSummary (const juce::File& sourceFile, WaveformSummary& summary)
{
    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (sourceFile));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return;

    summary.sampleRate   = reader->sampleRate;
    summary.totalSamples = reader->lengthInSamples;
    summary.channels     = static_cast<int> (reader->numChannels);

    constexpr int numBuckets = 512;

    summary.peakMinL.assign (numBuckets, 0.0f);
    summary.peakMaxL.assign (numBuckets, 0.0f);
    summary.peakMinR.assign (numBuckets, 0.0f);
    summary.peakMaxR.assign (numBuckets, 0.0f);

    // Stride across the WHOLE file in bounded chunks. The old code read only
    // the first 60 s (44100 * 60 samples), so for longer clips the displayed
    // waveform was a stretched view of the first minute while the DSP
    // selection mapped onto the full file — the region shown was not the
    // region processed. Bucket b covers [b * total / 512, (b + 1) * total / 512).
    constexpr int chunkSize = 65536;
    juce::AudioBuffer<float> chunk (std::max (1, summary.channels), chunkSize);

    juce::int64 samplesRead = 0;

    while (samplesRead < reader->lengthInSamples)
    {
        const int toRead = static_cast<int> (std::min<juce::int64> (chunkSize, reader->lengthInSamples - samplesRead));

        if (! reader->read (&chunk, 0, toRead, samplesRead, true, true))
            break;

        const float* left  = chunk.getReadPointer (0);
        const float* right = chunk.getNumChannels() > 1 ? chunk.getReadPointer (1) : left;

        for (int i = 0; i < toRead; ++i)
        {
            const int b = static_cast<int> (((samplesRead + i) * numBuckets) / reader->lengthInSamples);
            const auto bucket = static_cast<size_t> (juce::jlimit (0, numBuckets - 1, b));

            summary.peakMinL[bucket] = std::min (summary.peakMinL[bucket], left[i]);
            summary.peakMaxL[bucket] = std::max (summary.peakMaxL[bucket], left[i]);
            summary.peakMinR[bucket] = std::min (summary.peakMinR[bucket], right[i]);
            summary.peakMaxR[bucket] = std::max (summary.peakMaxR[bucket], right[i]);
        }

        samplesRead += toRead;
    }

    // Build cached 160x128 spectrogram strip for quick visual toggling.
    // F-14: the old strip read channel 0 only, mapped rows linearly to
    // FFT bins (so the bottom ~10 rows covered 0-2 kHz and the top ~118
    // rows covered 2-22 kHz), and wrote each of the 20,480 pixels with an
    // individual setPixelAt (a lock/unlock per pixel) on the message
    // thread. Now: max(L, R) magnitude per bin, log-frequency rows so the
    // bottom half covers the audible fundamentals, and one BitmapData lock
    // for the whole fill (setPixelColour on the locked bitmap, not
    // setPixelAt — raw write pointers would need the platform byte order
    // of PixelRGB, which setPixelColour already handles).
    if (reader->lengthInSamples >= kFftSize)
    {
        constexpr int specCols = 160;
        constexpr int specRows = 128;
        constexpr int numBins = kFftSize / 2;
        const bool stereoFile = reader->numChannels > 1;
        summary.spectrogramImage = juce::Image (juce::Image::RGB, specCols, specRows, true);
        juce::AudioBuffer<float> stereoWin (2, kFftSize);
        std::array<float, kFftSize> re {}, im {};
        std::array<float, numBins> mags {};
        juce::Image::BitmapData bitmap (summary.spectrogramImage, juce::Image::BitmapData::writeOnly);
        for (int col = 0; col < specCols; ++col)
        {
            const juce::int64 maxStart = reader->lengthInSamples - kFftSize;
            const juce::int64 startSample = (maxStart * col) / std::max (1, specCols - 1);
            stereoWin.clear();
            reader->read (&stereoWin, 0, kFftSize, startSample, true, true);
            const float* srcL = stereoWin.getReadPointer (0);
            const float* srcR = stereoFile ? stereoWin.getReadPointer (1) : srcL;
            for (int n = 0; n < kFftSize; ++n)
            {
                const float hann = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (n) / static_cast<float> (kFftSize)));
                re[static_cast<size_t> (n)] = srcL[n] * hann;
                im[static_cast<size_t> (n)] = 0.0f;
            }
            fft512 (re, im, false);
            for (int b = 0; b < numBins; ++b)
                mags[static_cast<size_t> (b)] = std::hypot (re[static_cast<size_t> (b)], im[static_cast<size_t> (b)]);
            if (stereoFile)
            {
                for (int n = 0; n < kFftSize; ++n)
                {
                    const float hann = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (n) / static_cast<float> (kFftSize)));
                    re[static_cast<size_t> (n)] = srcR[n] * hann;
                    im[static_cast<size_t> (n)] = 0.0f;
                }
                fft512 (re, im, false);
                for (int b = 0; b < numBins; ++b)
                    mags[static_cast<size_t> (b)] = std::max (mags[static_cast<size_t> (b)],
                        std::hypot (re[static_cast<size_t> (b)], im[static_cast<size_t> (b)]));
            }
            for (int row = 0; row < specRows; ++row)
            {
                // Log-frequency rows: bin = round(exp(f * ln(numBins - 1))),
                // f = row / (specRows - 1) in [0, 1]. Row 0 is bin 1, the
                // top row is bin numBins - 1, and the bottom half of the
                // strip covers roughly the first 1-2 kHz (fundamentals)
                // instead of the first 10 rows.
                const double f = static_cast<double> (row) / static_cast<double> (std::max (1, specRows - 1));
                const int bin = juce::jlimit (1, numBins - 1,
                    static_cast<int> (std::llround (std::exp (f * std::log (static_cast<double> (numBins - 1))))));
                const float mag = mags[static_cast<size_t> (bin)];
                const float db = juce::Decibels::gainToDecibels (mag / static_cast<float> (kFftSize) + 1.0e-6f);
                const float norm = juce::jlimit (0.0f, 1.0f, (db + 72.0f) / 60.0f);
                bitmap.setPixelColour (col, specRows - 1 - row, spectrogramHeatColour (norm));
            }
        }
    }
}

// C-02: the footer line is composed once per summary swap-in (and
// cleared with it), never per paint. Runs on the message thread only.
void WaveformEditorComponent::rebuildMetaText()
{
    auto* clip = resolveWaveClip();
    if (clip == nullptr || cachedFile == juce::File())
    {
        metaText.clear();
        return;
    }
    metaText = clip->getName() + "  |  File: " + cachedFile.getFileName()
             + "  |  " + juce::String (cachedSampleRate, 0) + " Hz, "
             + juce::String (cachedChannels) + " ch";
}

void WaveformEditorComponent::reloadWaveformSummary()
{
    const int generation = ++summaryGeneration;

    auto* clip = resolveWaveClip();

    // No clip / no file: clear synchronously, as before.
    if (clip == nullptr || ! clip->getSourceFileReference().getFile().existsAsFile())
    {
        peakMinL.clear();
        peakMaxL.clear();
        peakMinR.clear();
        peakMaxR.clear();
        spectrogramImage = {};
        cachedTotalSamples = 0;
        cachedChannels = 0;
        cachedFile = juce::File();
        rebuildMetaText();
        return;
    }

    const juce::File sourceFile = clip->getSourceFileReference().getFile();

    // The old peaks stay visible until the fresh summary swaps in, so the
    // waveform never flashes empty while the file is re-read. The pool job
    // holds only the file path and a shared result struct — never this
    // component or the Edit — and the swap-in is SafePointer-guarded and
    // generation-checked, so a stale job (selection changed again) is
    // dropped and a destroyed component is never touched.
    auto summary = std::make_shared<WaveformSummary>();
    juce::Component::SafePointer<WaveformEditorComponent> safeThis (this);

    auto* job = new MixdownExporter::LambdaJob ("Waveform summary",
        [sourceFile, summary, safeThis, generation]
        {
            buildWaveformSummary (sourceFile, *summary);

            juce::MessageManager::callAsync ([safeThis, generation, summary, sourceFile]
            {
                if (safeThis == nullptr || safeThis->summaryGeneration != generation)
                    return;

                safeThis->peakMinL = summary->peakMinL;
                safeThis->peakMaxL = summary->peakMaxL;
                safeThis->peakMinR = summary->peakMinR;
                safeThis->peakMaxR = summary->peakMaxR;
                safeThis->spectrogramImage = summary->spectrogramImage;
                safeThis->cachedFile = sourceFile;
                safeThis->cachedSampleRate = summary->sampleRate;
                safeThis->cachedTotalSamples = summary->totalSamples;
                safeThis->cachedChannels = summary->channels;
                safeThis->rebuildMetaText();
                safeThis->repaint();
            });

            return juce::ThreadPoolJob::jobHasFinished;
        });

    MixdownExporter::getRenderThreadPool().addJob (job, true);
}

//==============================================================================
// Bounce-to-take DSP
//==============================================================================
// Worker-thread half of applyBounceToTakeDsp (audit A-m3): decode the source
// file, apply the DSP, and write the brand-new take file. Touches no Edit
// state — only files and the local buffer — so it is safe to run on the
// render pool. Progress runs read 0 -> 0.3, DSP 0.3 -> 0.9, write 0.9 -> 1.
// Returns the take file, or an empty File on failure / cancel; a take file
// is only ever written as the last step, so a cancelled job never publishes
// a partial take.
static juce::File renderBounceTakeFile (const juce::File& srcFile,
                                        WaveformEditorComponent::DspOperation op,
                                        double normStart,
                                        double normEnd,
                                        const juce::File& takesDirectory,
                                        std::atomic<float>& progress,
                                        const std::atomic<bool>& cancelRequested,
                                        juce::String* outError = nullptr)
{
    auto cancelled = [&cancelRequested]
    {
        return cancelRequested.load (std::memory_order_relaxed);
    };

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (srcFile));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        return juce::File();

    // C-06: the whole file used to be loaded into RAM in one allocation
    // with no size sanity check (and an int64 -> int narrowing cast).
    // Reject before allocating: bad length, absurd channel count, a
    // length that does not fit in an int, or a float buffer over the
    // cap. The cap (512 MiB ~= 30 min stereo 48 kHz float) is
    // PROVISIONAL — the audit suggests it, Glenn has not pinned it; do
    // not present it as final. Rejection returns an empty File, the
    // same as every other failure path — no partial take, no undo entry
    // — and the reason travels back via outError to the status path.
    constexpr juce::int64 kMaxBounceBytes = 512LL * 1024LL * 1024LL;
    if (reader->lengthInSamples > std::numeric_limits<int>::max()
        || reader->numChannels <= 0 || reader->numChannels > 32)
        return juce::File();
    const juce::int64 byteSize = reader->lengthInSamples
                               * static_cast<juce::int64> (reader->numChannels)
                               * static_cast<juce::int64> (sizeof (float));
    if (byteSize > kMaxBounceBytes)
    {
        if (outError != nullptr)
            *outError = "file too large to bounce (over the 512 MiB provisional cap)";
        return juce::File();
    }

    const int totalSamples = static_cast<int> (reader->lengthInSamples);
    const int numChannels  = static_cast<int> (reader->numChannels);
    const double sampleRate = reader->sampleRate;

    juce::AudioBuffer<float> buffer (numChannels, totalSamples);

    // Chunked read (the old code read the whole file in one call) so cancel
    // stays responsive on long clips.
    {
        constexpr int readChunk = 262144;
        int offset = 0;

        while (offset < totalSamples)
        {
            if (cancelled())
                return juce::File();

            const int toRead = std::min (readChunk, totalSamples - offset);

            if (! reader->read (&buffer, offset, toRead, offset, true, true))
                return juce::File();

            offset += toRead;
            progress.store (0.3f * static_cast<float> (offset) / static_cast<float> (totalSamples),
                            std::memory_order_relaxed);
        }
    }

    reader.reset(); // Close the input stream before writing the take.

    const double clampedStart = juce::jlimit (0.0, 1.0, std::min (normStart, normEnd));
    const double clampedEnd   = juce::jlimit (0.0, 1.0, std::max (normStart, normEnd));

    int s0 = static_cast<int> (std::floor (clampedStart * static_cast<double> (totalSamples)));
    int s1 = static_cast<int> (std::ceil  (clampedEnd   * static_cast<double> (totalSamples)));

    if (s1 - s0 < 2)
    {
        s0 = 0;
        s1 = totalSamples;
    }

    s0 = juce::jlimit (0, totalSamples - 1, s0);
    s1 = juce::jlimit (s0 + 1, totalSamples, s1);

    const int regionLen = s1 - s0;

    if (op == WaveformEditorComponent::DspOperation::normalize)
    {
        float maxPeak = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (cancelled())
                return juce::File();

            const float* d = buffer.getReadPointer (ch);

            for (int i = s0; i < s1; ++i)
                maxPeak = std::max (maxPeak, std::abs (d[i]));
        }

        if (maxPeak > 1e-6f)
        {
            const float targetLinear = juce::Decibels::decibelsToGain (-0.5f);
            const float scale = targetLinear / maxPeak;

            for (int ch = 0; ch < numChannels; ++ch)
            {
                if (cancelled())
                    return juce::File();

                buffer.applyGain (ch, s0, regionLen, scale);
            }
        }
    }
    else if (op == WaveformEditorComponent::DspOperation::reverse)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (cancelled())
                return juce::File();

            float* d = buffer.getWritePointer (ch);
            std::reverse (d + s0, d + s1);
        }
    }
    else if (op == WaveformEditorComponent::DspOperation::fadeIn)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (cancelled())
                return juce::File();

            buffer.applyGainRamp (ch, s0, regionLen, 0.0f, 1.0f);
        }
    }
    else if (op == WaveformEditorComponent::DspOperation::fadeOut)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (cancelled())
                return juce::File();

            buffer.applyGainRamp (ch, s0, regionLen, 1.0f, 0.0f);
        }
    }
    else if (op == WaveformEditorComponent::DspOperation::silence)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            if (cancelled())
                return juce::File();

            buffer.clear (ch, s0, regionLen);
        }
    }
    else if (op == WaveformEditorComponent::DspOperation::denoise)
    {
        constexpr int hop = kFftSize / 4;
        if (regionLen >= kFftSize)
        {
            std::array<float, kFftSize> hann {};
            for (int n = 0; n < kFftSize; ++n)
                hann[static_cast<size_t> (n)] = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (n) / static_cast<float> (kFftSize)));

            std::vector<int> frameStarts;
            for (int pos = s0; pos + kFftSize <= s1; pos += hop)
                frameStarts.push_back (pos);

            std::vector<std::pair<float, int>> frameEnergies;
            frameEnergies.reserve (frameStarts.size());
            const float* ch0 = buffer.getReadPointer (0);
            for (int i = 0; i < static_cast<int> (frameStarts.size()); ++i)
            {
                if (cancelled())
                    return juce::File();

                const int fs = frameStarts[static_cast<size_t> (i)];
                float e = 0.0f;
                for (int n = 0; n < kFftSize; ++n)
                    e += ch0[fs + n] * ch0[fs + n];
                frameEnergies.emplace_back (e, fs);
            }
            std::sort (frameEnergies.begin(), frameEnergies.end(),
                       [] (const auto& a, const auto& b) { return a.first < b.first; });

            const int noiseFrameCount = std::max (1, static_cast<int> (frameEnergies.size()) / 5);
            std::array<float, kFftSize / 2 + 1> noiseMag {};
            std::array<float, kFftSize> re {}, im {};
            for (int nf = 0; nf < noiseFrameCount; ++nf)
            {
                const int fs = frameEnergies[static_cast<size_t> (nf)].second;
                for (int n = 0; n < kFftSize; ++n)
                {
                    re[static_cast<size_t> (n)] = ch0[fs + n] * hann[static_cast<size_t> (n)];
                    im[static_cast<size_t> (n)] = 0.0f;
                }
                fft512 (re, im, false);
                for (int k = 0; k <= kFftSize / 2; ++k)
                    noiseMag[static_cast<size_t> (k)] += std::hypot (re[static_cast<size_t> (k)], im[static_cast<size_t> (k)]);
            }
            for (auto& nm : noiseMag)
                nm /= static_cast<float> (noiseFrameCount);

            std::vector<float> outAccum (static_cast<size_t> (regionLen), 0.0f);
            std::vector<float> winAccum (static_cast<size_t> (regionLen), 0.0f);
            for (int ch = 0; ch < numChannels; ++ch)
            {
                std::fill (outAccum.begin(), outAccum.end(), 0.0f);
                std::fill (winAccum.begin(), winAccum.end(), 0.0f);
                const float* src = buffer.getReadPointer (ch);
                for (const int fs : frameStarts)
                {
                    if (cancelled())
                        return juce::File();

                    for (int n = 0; n < kFftSize; ++n)
                    {
                        re[static_cast<size_t> (n)] = src[fs + n] * hann[static_cast<size_t> (n)];
                        im[static_cast<size_t> (n)] = 0.0f;
                    }
                    fft512 (re, im, false);

                    for (int k = 0; k <= kFftSize / 2; ++k)
                    {
                        const float mag = std::hypot (re[static_cast<size_t> (k)], im[static_cast<size_t> (k)]);
                        const float gain = (mag > 1.0e-8f)
                            ? std::max (0.06f, (mag - 1.45f * noiseMag[static_cast<size_t> (k)]) / mag)
                            : 0.0f;
                        re[static_cast<size_t> (k)] *= gain;
                        im[static_cast<size_t> (k)] *= gain;
                        if (k > 0 && k < kFftSize / 2)
                        {
                            const size_t sym = static_cast<size_t> (kFftSize - k);
                            re[sym] = re[static_cast<size_t> (k)];
                            im[sym] = -im[static_cast<size_t> (k)];
                        }
                    }
                    fft512 (re, im, true);

                    const int rel = fs - s0;
                    for (int n = 0; n < kFftSize; ++n)
                    {
                        const float w = hann[static_cast<size_t> (n)];
                        outAccum[static_cast<size_t> (rel + n)] += re[static_cast<size_t> (n)] * w;
                        winAccum[static_cast<size_t> (rel + n)] += w * w;
                    }
                }
                float* dst = buffer.getWritePointer (ch);
                for (int i = 0; i < regionLen; ++i)
                {
                    const float normW = winAccum[static_cast<size_t> (i)];
                    if (normW > 1.0e-5f)
                        dst[s0 + i] = outAccum[static_cast<size_t> (i)] / normW;
                }
            }
        }
    }

    progress.store (0.9f, std::memory_order_relaxed);

    // Write the processed buffer to a brand-new, non-destructive take file.
    takesDirectory.createDirectory();

    const juce::String baseStem = srcFile.getFileNameWithoutExtension()
                                    .upToFirstOccurrenceOf ("_take", false, false);

    const juce::File bouncedFile = takesDirectory.getNonexistentChildFile (baseStem + "_take", ".wav", false);

    {
        auto fileStream = std::make_unique<juce::FileOutputStream> (bouncedFile);

        if (fileStream == nullptr || ! fileStream->openedOk())
            return juce::File();

        fileStream->setPosition (0);
        fileStream->truncate();

        std::unique_ptr<juce::OutputStream> outStream (fileStream.release());

        juce::WavAudioFormat wavFormat;

        const auto options = juce::AudioFormatWriterOptions{}
                                .withSampleRate (sampleRate)
                                .withNumChannels (numChannels)
                                .withBitsPerSample (16);

        std::unique_ptr<juce::AudioFormatWriter> writer (wavFormat.createWriterFor (outStream, options));

        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, totalSamples))
        {
            bouncedFile.deleteFile();
            return juce::File();
        }
    }

    if (cancelled())
    {
        bouncedFile.deleteFile();
        return juce::File();
    }

    progress.store (1.0f, std::memory_order_relaxed);
    return bouncedFile;
}

bool WaveformEditorComponent::applyBounceToTakeDsp (te::Edit& edit,
                                                    tracktion::EditItemID clipID,
                                                    DspOperation op,
                                                    double normStart,
                                                    double normEnd,
                                                    const juce::File& takesDirectory,
                                                    juce::File* outBouncedFile,
                                                    const MixdownExporter::RenderOptions& options,
                                                    juce::String* outErrorMessage)
{
    te::WaveAudioClip* targetClip = nullptr;

    for (auto* track : te::getAudioTracks (edit))
    {
        for (auto* clip : track->getClips())
        {
            if (clip->itemID == clipID)
            {
                targetClip = dynamic_cast<te::WaveAudioClip*> (clip);
                break;
            }
        }

        if (targetClip != nullptr)
            break;
    }

    if (targetClip == nullptr)
        return false;

    const juce::File srcFile = targetClip->getSourceFileReference().getFile();

    if (! srcFile.existsAsFile())
        return false;

    // The DSP runs on the shared render pool (one thread), which serialises
    // it against mixdown renders, while the message thread waits with the
    // message loop pumping. The commit below is message-thread-only and runs
    // after the pool job succeeds. A mixdown graph is a snapshot built from
    // the Edit, so a commit landing after the graph was built renders the
    // pre-bounce audio from the (never deleted) source file; no render-slot
    // claim is needed here because the worker touches no Edit state.
    std::atomic<float> progress { 0.0f };
    std::atomic<bool> cancelRequested { false };

    juce::File bouncedFile;
    juce::String bounceError;
    MixdownExporter::LambdaJob job ("Bounce clip take",
        [&]
        {
            bouncedFile = renderBounceTakeFile (srcFile, op, normStart, normEnd,
                                                takesDirectory, progress, cancelRequested,
                                                &bounceError);
            return juce::ThreadPoolJob::jobHasFinished;
        });

    // A-02: arm the epoch guard — the commit step below swaps the clip's
    // source from a pointer resolved before the wait, so an edit landing
    // mid-bounce must refuse the take instead of committing against a
    // possibly-deleted clip.
    MixdownExporter::RenderOptions waitOptions = options;
    waitOptions.getEditEpoch = [&edit] { return MixdownExporter::captureEditEpoch (edit); };

    const auto outcome = MixdownExporter::waitForPoolJob (job, waitOptions, progress, cancelRequested);

    if (outcome != MixdownExporter::RenderOutcome::succeeded || bouncedFile == juce::File())
    {
        // C-06: surface the oversize rejection (the only failure that
        // sets bounceError) to the caller so the UI can say why instead
        // of failing silently.
        if (outErrorMessage != nullptr && bounceError.isNotEmpty())
            *outErrorMessage = bounceError;
        // Diagnostic (recon6 round 3): the WO-008 smoke block only reports
        // "returned false" — the outcome enum is what distinguishes a
        // refused render (editedDuringRender) from a worker failure
        // (failed), a cancel, or an empty output file. Keep this line.
        std::cerr << "[WaveformEditor] bounce-to-take wait outcome=" << static_cast<int> (outcome)
                  << " (0=succeeded, 1=failed, 2=cancelled, 3=timedOut, 4=busy, 5=editedDuringRender)"
                  << " bouncedFile=" << (bouncedFile == juce::File() ? "empty" : "set") << std::endl;
        if (bouncedFile != juce::File())
            bouncedFile.deleteFile();

        return false;
    }

    if (! bouncedFile.existsAsFile())
        return false;

    // Round 5 (recon6): the epoch guard is now undo-time-only (see
    // EditEpoch in MixdownExporter.h) — a bare count growth is Tracktion's
    // own async bookkeeping, not an edit. The time-only rule has one
    // narrow hole: an edit that appends to the already-open transaction
    // (a gesture continued from <350 ms before the bounce, with no
    // coalescing timer fire in between) does not move the undo time. Close
    // it here, at the only moment it matters: re-resolve the clip by ID
    // instead of trusting the pre-wait pointer, and refuse if it is gone
    // or its source was retargeted mid-bounce. This also removes the
    // stale-pointer dereference the old code had if the clip was deleted
    // mid-bounce and the epoch guard missed it.
    te::WaveAudioClip* freshClip = nullptr;

    for (auto* track : te::getAudioTracks (edit))
    {
        for (auto* clip : track->getClips())
        {
            if (clip->itemID == clipID)
            {
                freshClip = dynamic_cast<te::WaveAudioClip*> (clip);
                break;
            }
        }

        if (freshClip != nullptr)
            break;
    }

    if (freshClip == nullptr
        || freshClip->getSourceFileReference().getFile() != srcFile)
    {
        std::cerr << "[WaveformEditor] bounce-to-take refused: target clip gone "
                     "or source changed during render (bounced take discarded)"
                  << std::endl;
        bouncedFile.deleteFile();
        return false;
    }

    // Swap the clip's source inside a transaction. SourceFileReference::source
    // is a CachedValue bound to edit.getUndoManager(), so the assignment below
    // is recorded and Undo/Redo switch between the original and the take.
    // Only a successful bounce reaches this point: a cancelled or failed
    // bounce leaves no partial take and no undo entry.
    auto& um = edit.getUndoManager();

    um.beginNewTransaction ("Bounce Audio Take");

    freshClip->getSourceFileReference().setToFile (
        bouncedFile, te::SourceFileReference::PathStyle::alwaysAbsolute, false);

    if (outBouncedFile != nullptr)
        *outBouncedFile = bouncedFile;

    return true;
}

void WaveformEditorComponent::triggerOperation (DspOperation op)
{
    if (edit == nullptr || ! targetClipID.isValid())
        return;

    const juce::File takesDir = getTakesDirectoryCallback
                                  ? getTakesDirectoryCallback()
                                  : getDefaultTakesDirectory (juce::File());

    juce::File bouncedFile;
    juce::String bounceError;

    // Audit A-m3: the bounce runs on the render pool with a modal progress
    // window, so the UI stays live and the user can cancel; a cancelled
    // bounce changes nothing (no take, no undo entry).
    RenderProgressWindow progressWindow ("Bouncing Clip...");
    progressWindow.showModal();

    MixdownExporter::RenderOptions options;
    options.onProgress = progressWindow.makeProgressCallback();

    const bool bounced = applyBounceToTakeDsp (*edit, targetClipID, op, selStartNorm, selEndNorm,
                                               takesDir, &bouncedFile, options, &bounceError);
    progressWindow.dismiss();

    if (bounced)
    {
        reloadWaveformSummary();
        repaint();

        if (onWaveformBounced)
            onWaveformBounced ("Bounced take: " + bouncedFile.getFileName());
    }
    else if (onWaveformBounced && bounceError.isNotEmpty())
    {
        // C-06: the oversize rejection (and only it) carries a reason —
        // surface it on the status path instead of failing silently.
        onWaveformBounced ("Bounce failed: " + bounceError);
    }
}

juce::Rectangle<int> WaveformEditorComponent::getWaveformBounds() const
{
    return getLocalBounds().withTrimmedTop (topBarHeight).reduced (12, 8);
}

double WaveformEditorComponent::xToNorm (int x) const
{
    const auto wb = getWaveformBounds();

    if (wb.getWidth() <= 1)
        return viewStartNorm;

    const double local = juce::jlimit (0.0, 1.0, static_cast<double> (x - wb.getX()) / static_cast<double> (wb.getWidth()));
    return juce::jlimit (0.0, 1.0, viewStartNorm + local * (viewEndNorm - viewStartNorm));
}

int WaveformEditorComponent::normToX (double norm, const juce::Rectangle<int>& wb) const
{
    const double span = std::max (1.0e-6, viewEndNorm - viewStartNorm);
    const double rel = (norm - viewStartNorm) / span;
    return wb.getX() + static_cast<int> (std::lround (rel * static_cast<double> (wb.getWidth())));
}

void WaveformEditorComponent::zoomAround (int xPixels, float scaleFactor)
{
    if (! std::isfinite (scaleFactor) || scaleFactor <= 0.0f)
        return;
    if (! getWaveformBounds().contains (xPixels, getWaveformBounds().getCentreY()))
        return;

    const double span = std::max (0.02, viewEndNorm - viewStartNorm);
    const double anchor = xToNorm (xPixels);
    const double factor = static_cast<double> (juce::jlimit (0.5f, 2.0f, scaleFactor));
    const double newSpan = juce::jlimit (0.04, 1.0, span / factor);
    const double ratio = (anchor - viewStartNorm) / span;
    viewStartNorm = juce::jlimit (0.0, std::max (0.0, 1.0 - newSpan), anchor - ratio * newSpan);
    viewEndNorm   = juce::jlimit (viewStartNorm + 0.04, 1.0, viewStartNorm + newSpan);
    repaint();
}

void WaveformEditorComponent::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    if (getWaveformBounds().contains (e.getPosition()))
        zoomAround (e.x, scaleFactor);
}

void WaveformEditorComponent::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (! getWaveformBounds().contains (e.getPosition()))
        return;

    const double span = std::max (0.02, viewEndNorm - viewStartNorm);
    if (e.mods.isShiftDown() || std::abs (wheel.deltaX) > std::abs (wheel.deltaY))
    {
        const double delta = (std::abs (wheel.deltaX) > 1e-6f ? -wheel.deltaX : -wheel.deltaY) * span * 0.25;
        viewStartNorm = juce::jlimit (0.0, std::max (0.0, 1.0 - span), viewStartNorm + delta);
        viewEndNorm   = juce::jlimit (viewStartNorm + span, 1.0, viewStartNorm + span);
    }
    else if (std::abs (wheel.deltaY) > 1.0e-4f)
    {
        zoomAround (e.x, wheel.deltaY > 0.0f ? 1.25f : 0.8f);
    }
    repaint();
}

void WaveformEditorComponent::mouseDown (const juce::MouseEvent& e)
{
    if (! getWaveformBounds().contains (e.getPosition()))
        return;

    dragAnchorNorm = xToNorm (e.x);
    selStartNorm   = dragAnchorNorm;
    selEndNorm     = dragAnchorNorm;
    repaint();
}

void WaveformEditorComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (e.y < topBarHeight)
        return;

    const double curr = xToNorm (e.x);

    selStartNorm = std::min (dragAnchorNorm, curr);
    selEndNorm   = std::max (dragAnchorNorm, curr);
    // C-02: a drag only moves the selection inside the waveform area —
    // repaint that region, not the whole editor (title bar, buttons,
    // footer text are untouched by the drag).
    repaint (getWaveformBounds());
}

void WaveformEditorComponent::resized()
{
    auto bar = getLocalBounds().removeFromTop (topBarHeight).reduced (8, 4);

    if (popOutButton.isVisible())
    {
        popOutButton.setBounds (bar.removeFromRight (38));
        bar.removeFromRight (4);
    }
    matchFxButton.setBounds (bar.removeFromRight (64));
    bar.removeFromRight (4);
    toMidiButton.setBounds (bar.removeFromRight (56));
    bar.removeFromRight (4);
    selectAllButton.setBounds (bar.removeFromRight (34));
    bar.removeFromRight (4);
    denoiseButton.setBounds (bar.removeFromRight (58));
    bar.removeFromRight (4);
    silenceButton.setBounds (bar.removeFromRight (52));
    bar.removeFromRight (4);
    fadeOutButton.setBounds (bar.removeFromRight (58));
    bar.removeFromRight (4);
    fadeInButton.setBounds (bar.removeFromRight (54));
    bar.removeFromRight (4);
    reverseButton.setBounds (bar.removeFromRight (44));
    bar.removeFromRight (4);
    normalizeButton.setBounds (bar.removeFromRight (50));
    bar.removeFromRight (4);
    spectrogramToggle.setBounds (bar.removeFromRight (44));
    bar.removeFromRight (6);

    titleLabel.setBounds (bar);
}

void WaveformEditorComponent::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff11141b));

    const auto bounds = getLocalBounds();

    g.setColour (juce::Colour (0xff1b202b));
    g.fillRect (0, 0, bounds.getWidth(), topBarHeight);

    g.setColour (juce::Colour (0xff2d3444));
    g.drawHorizontalLine (topBarHeight - 1, 0.0f, static_cast<float> (bounds.getWidth()));

    auto* clip = resolveWaveClip();

    if (clip == nullptr || peakMaxL.empty())
    {
        g.setColour (juce::Colour (0xff94a3b8));
        g.setFont (juce::Font (juce::FontOptions (12.5f)));
        g.drawText ("Select an audio clip on the timeline (or generate BGM) to edit its waveform.",
                    bounds.withTrimmedTop (topBarHeight).toFloat(),
                    juce::Justification::centred);
        return;
    }

    const auto wb = getWaveformBounds();

    g.setColour (juce::Colour (0xff161b24));
    g.fillRoundedRectangle (wb.toFloat(), 5.0f);

    if (spectrogramToggle.getToggleState() && spectrogramImage.isValid())
    {
        const int sx0 = juce::jlimit (0, spectrogramImage.getWidth() - 1,
                                      static_cast<int> (std::floor (viewStartNorm * spectrogramImage.getWidth())));
        const int sx1 = juce::jlimit (sx0 + 1, spectrogramImage.getWidth(),
                                      static_cast<int> (std::ceil (viewEndNorm * spectrogramImage.getWidth())));
        g.drawImage (spectrogramImage,
                     wb.getX(), wb.getY(), wb.getWidth(), wb.getHeight(),
                     sx0, 0, sx1 - sx0, spectrogramImage.getHeight());
    }

    const int selX0 = juce::jlimit (wb.getX(), wb.getRight(), normToX (selStartNorm, wb));
    const int selX1 = juce::jlimit (wb.getX(), wb.getRight(), normToX (selEndNorm, wb));

    if (selX1 > selX0)
    {
        g.setColour (juce::Colour (0xff0ea5e9).withAlpha (0.20f));
        g.fillRect (selX0, wb.getY(), selX1 - selX0, wb.getHeight());

        g.setColour (juce::Colour (0xff38bdf8));
        g.drawVerticalLine (selX0, static_cast<float> (wb.getY()), static_cast<float> (wb.getBottom()));
        g.drawVerticalLine (selX1, static_cast<float> (wb.getY()), static_cast<float> (wb.getBottom()));
    }

    const int halfH = wb.getHeight() / 2;
    const float midL = static_cast<float> (wb.getY() + halfH / 2);
    const float midR = static_cast<float> (wb.getY() + halfH + halfH / 2);
    const float ampScale = static_cast<float> (std::max (8, halfH / 2 - 4));

    if (! spectrogramToggle.getToggleState())
    {
        g.setColour (juce::Colour (0xff2b3344));
        g.drawHorizontalLine (static_cast<int> (midL), static_cast<float> (wb.getX()), static_cast<float> (wb.getRight()));
        g.drawHorizontalLine (static_cast<int> (midR), static_cast<float> (wb.getX()), static_cast<float> (wb.getRight()));
        g.drawHorizontalLine (wb.getY() + halfH, static_cast<float> (wb.getX()), static_cast<float> (wb.getRight()));

        g.setColour (juce::Colour (0xff34d399));

        const int numBuckets = static_cast<int> (peakMaxL.size());

        for (int px = 0; px < wb.getWidth(); ++px)
        {
            const double normPos = viewStartNorm + (static_cast<double> (px) / std::max (1, wb.getWidth())) * (viewEndNorm - viewStartNorm);
            const int b = juce::jlimit (0, numBuckets - 1, static_cast<int> (normPos * numBuckets));
            const float x = static_cast<float> (wb.getX() + px);

            const float yMinL = midL - peakMaxL[static_cast<size_t> (b)] * ampScale;
            const float yMaxL = midL - peakMinL[static_cast<size_t> (b)] * ampScale;
            g.drawVerticalLine (static_cast<int> (x), std::min (yMinL, yMaxL), std::max (yMinL, yMaxL) + 1.0f);

            const float yMinR = midR - peakMaxR[static_cast<size_t> (b)] * ampScale;
            const float yMaxR = midR - peakMinR[static_cast<size_t> (b)] * ampScale;
            g.drawVerticalLine (static_cast<int> (x), std::min (yMinR, yMaxR), std::max (yMinR, yMaxR) + 1.0f);
        }
    }

    g.setColour (juce::Colour (0xffe2e8f0));
    g.setFont (juce::Font (juce::FontOptions (11.0f)));

    // C-02: precomputed by rebuildMetaText() per summary swap-in;
    // paint() only draws the stored string.
    g.drawText (metaText, wb.reduced (8, 4).removeFromTop (16).toFloat(), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff334155));
    g.drawRoundedRectangle (wb.toFloat(), 5.0f, 1.0f);
}
