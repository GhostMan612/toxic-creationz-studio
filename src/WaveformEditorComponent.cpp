#include "WaveformEditorComponent.h"
#include "AudioToMidiTranscriber.h"

#include <algorithm>
#include <array>
#include <cmath>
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

void WaveformEditorComponent::reloadWaveformSummary()
{
    peakMinL.clear();
    peakMaxL.clear();
    peakMinR.clear();
    peakMaxR.clear();
    spectrogramImage = {};

    cachedTotalSamples = 0;
    cachedChannels = 0;

    auto* clip = resolveWaveClip();

    if (clip == nullptr)
        return;

    const juce::File sourceFile = clip->getSourceFileReference().getFile();

    if (! sourceFile.existsAsFile())
        return;

    cachedFile = sourceFile;

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (sourceFile));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return;

    cachedSampleRate   = reader->sampleRate;
    cachedTotalSamples = reader->lengthInSamples;
    cachedChannels     = static_cast<int> (reader->numChannels);

    constexpr int numBuckets = 512;

    peakMinL.assign (numBuckets, 0.0f);
    peakMaxL.assign (numBuckets, 0.0f);
    peakMinR.assign (numBuckets, 0.0f);
    peakMaxR.assign (numBuckets, 0.0f);

    // Stride across the WHOLE file in bounded chunks. The old code read only
    // the first 60 s (44100 * 60 samples), so for longer clips the displayed
    // waveform was a stretched view of the first minute while the DSP
    // selection mapped onto the full file — the region shown was not the
    // region processed. Bucket b covers [b * total / 512, (b + 1) * total / 512).
    constexpr int chunkSize = 65536;
    juce::AudioBuffer<float> chunk (std::max (1, cachedChannels), chunkSize);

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

            peakMinL[bucket] = std::min (peakMinL[bucket], left[i]);
            peakMaxL[bucket] = std::max (peakMaxL[bucket], left[i]);
            peakMinR[bucket] = std::min (peakMinR[bucket], right[i]);
            peakMaxR[bucket] = std::max (peakMaxR[bucket], right[i]);
        }

        samplesRead += toRead;
    }

    // Build cached 160x128 spectrogram strip for quick visual toggling.
    if (reader->lengthInSamples >= kFftSize)
    {
        constexpr int specCols = 160;
        constexpr int specRows = 128;
        spectrogramImage = juce::Image (juce::Image::RGB, specCols, specRows, true);
        juce::AudioBuffer<float> monoWin (1, kFftSize);
        std::array<float, kFftSize> re {}, im {};
        for (int col = 0; col < specCols; ++col)
        {
            const juce::int64 maxStart = reader->lengthInSamples - kFftSize;
            const juce::int64 startSample = (maxStart * col) / std::max (1, specCols - 1);
            monoWin.clear();
            reader->read (&monoWin, 0, kFftSize, startSample, true, false);
            const float* src = monoWin.getReadPointer (0);
            for (int n = 0; n < kFftSize; ++n)
            {
                const float hann = 0.5f * (1.0f - std::cos (juce::MathConstants<float>::twoPi * static_cast<float> (n) / static_cast<float> (kFftSize)));
                re[static_cast<size_t> (n)] = src[n] * hann;
                im[static_cast<size_t> (n)] = 0.0f;
            }
            fft512 (re, im, false);
            for (int row = 0; row < specRows; ++row)
            {
                const int bin = juce::jlimit (1, (kFftSize / 2) - 1, 1 + (row * ((kFftSize / 2) - 2)) / std::max (1, specRows - 1));
                const float mag = std::hypot (re[static_cast<size_t> (bin)], im[static_cast<size_t> (bin)]);
                const float db = juce::Decibels::gainToDecibels (mag / static_cast<float> (kFftSize) + 1.0e-6f);
                const float norm = juce::jlimit (0.0f, 1.0f, (db + 72.0f) / 60.0f);
                spectrogramImage.setPixelAt (col, specRows - 1 - row, spectrogramHeatColour (norm));
            }
        }
    }
}

void WaveformEditorComponent::rebuildSpectrogram (const juce::AudioBuffer<float>&) {}

//==============================================================================
// Bounce-to-take DSP
//==============================================================================
bool WaveformEditorComponent::applyBounceToTakeDsp (te::Edit& edit,
                                                    tracktion::EditItemID clipID,
                                                    DspOperation op,
                                                    double normStart,
                                                    double normEnd,
                                                    const juce::File& takesDirectory,
                                                    juce::File* outBouncedFile)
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

    juce::AudioFormatManager formatManager;
    formatManager.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (srcFile));

    if (reader == nullptr || reader->lengthInSamples <= 0 || reader->numChannels == 0)
        return false;

    const int totalSamples = static_cast<int> (reader->lengthInSamples);
    const int numChannels  = static_cast<int> (reader->numChannels);
    const double sampleRate = reader->sampleRate;

    juce::AudioBuffer<float> buffer (numChannels, totalSamples);

    if (! reader->read (&buffer, 0, totalSamples, 0, true, true))
        return false;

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

    if (op == DspOperation::normalize)
    {
        float maxPeak = 0.0f;

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float* d = buffer.getReadPointer (ch);

            for (int i = s0; i < s1; ++i)
                maxPeak = std::max (maxPeak, std::abs (d[i]));
        }

        if (maxPeak > 1e-6f)
        {
            const float targetLinear = juce::Decibels::decibelsToGain (-0.5f);
            const float scale = targetLinear / maxPeak;

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.applyGain (ch, s0, regionLen, scale);
        }
    }
    else if (op == DspOperation::reverse)
    {
        for (int ch = 0; ch < numChannels; ++ch)
        {
            float* d = buffer.getWritePointer (ch);
            std::reverse (d + s0, d + s1);
        }
    }
    else if (op == DspOperation::fadeIn)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            buffer.applyGainRamp (ch, s0, regionLen, 0.0f, 1.0f);
    }
    else if (op == DspOperation::fadeOut)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            buffer.applyGainRamp (ch, s0, regionLen, 1.0f, 0.0f);
    }
    else if (op == DspOperation::silence)
    {
        for (int ch = 0; ch < numChannels; ++ch)
            buffer.clear (ch, s0, regionLen);
    }
    else if (op == DspOperation::denoise)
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

    // Write the processed buffer to a brand-new, non-destructive take file.
    takesDirectory.createDirectory();

    const juce::String baseStem = srcFile.getFileNameWithoutExtension()
                                    .upToFirstOccurrenceOf ("_take", false, false);

    const juce::File bouncedFile = takesDirectory.getNonexistentChildFile (baseStem + "_take", ".wav", false);

    {
        auto fileStream = std::make_unique<juce::FileOutputStream> (bouncedFile);

        if (fileStream == nullptr || ! fileStream->openedOk())
            return false;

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
            return false;
    }

    // Swap the clip's source inside a transaction. SourceFileReference::source
    // is a CachedValue bound to edit.getUndoManager(), so the assignment below
    // is recorded and Undo/Redo switch between the original and the take.
    auto& um = edit.getUndoManager();

    um.beginNewTransaction ("Bounce Audio Take");

    targetClip->getSourceFileReference().setToFile (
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

    if (applyBounceToTakeDsp (*edit, targetClipID, op, selStartNorm, selEndNorm, takesDir, &bouncedFile))
    {
        reloadWaveformSummary();
        repaint();

        if (onWaveformBounced)
            onWaveformBounced ("Bounced take: " + bouncedFile.getFileName());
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
        const double delta = (wheel.deltaX != 0.0f ? -wheel.deltaX : -wheel.deltaY) * span * 0.25;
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
    repaint();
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

    const juce::String metaText = clip->getName() + "  |  File: " + cachedFile.getFileName()
                                  + "  |  " + juce::String (cachedSampleRate, 0) + " Hz, "
                                  + juce::String (cachedChannels) + " ch";

    g.drawText (metaText, wb.reduced (8, 4).removeFromTop (16).toFloat(), juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff334155));
    g.drawRoundedRectangle (wb.toFloat(), 5.0f, 1.0f);
}
