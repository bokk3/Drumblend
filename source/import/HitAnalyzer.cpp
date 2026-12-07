#include "import/HitAnalyzer.h"

#include "dsp/AnalysisDsp.h"
#include "import/SourceScanner.h"

#include <juce_cryptography/juce_cryptography.h>

#include <limits>

namespace drumblend::importer
{
namespace
{
constexpr float clipThreshold = 0.9999f;

bool readWhole (const SourceFile& source, juce::AudioFormatManager& formats, juce::AudioBuffer<float>& audio,
                double& sampleRate, juce::String& error)
{
    if (! source.header.readable)
    {
        error = source.header.error.isNotEmpty() ? source.header.error : juce::String ("not readable");
        return false;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (source.file));
    if (reader == nullptr)
    {
        error = "could not open the file";
        return false;
    }

    const auto length = reader->lengthInSamples;
    const auto channels = static_cast<int> (reader->numChannels);
    if (length <= 0 || length > static_cast<juce::int64> (maxImportFileSeconds * reader->sampleRate) || channels < 1 ||
        channels > 2)
    {
        error = "unexpected file layout";
        return false;
    }

    audio.setSize (channels, static_cast<int> (length));
    audio.clear();
    if (! reader->read (audio.getArrayOfWritePointers(), channels, 0, static_cast<int> (length)))
    {
        error = "the file is truncated or damaged";
        return false;
    }
    sampleRate = reader->sampleRate;
    return true;
}

int countClipRuns (const juce::AudioBuffer<float>& audio)
{
    int runs = 0;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* data = audio.getReadPointer (ch);
        int run = 0;
        for (int i = 0; i < audio.getNumSamples(); ++i)
        {
            if (std::abs (data[i]) >= clipThreshold)
            {
                if (++run == 3)
                    ++runs;
            }
            else
                run = 0;
        }
    }
    return runs;
}

double meanOf (const juce::AudioBuffer<float>& audio, int start, int length)
{
    if (length <= 0)
        return 0.0;
    double sum = 0.0;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* data = audio.getReadPointer (ch);
        for (int i = start; i < start + length; ++i)
            sum += data[i];
    }
    return sum / (static_cast<double> (length) * audio.getNumChannels());
}

// Needs ownOnset. DC offset is constant, so it is measured where there is no hit: the pre-roll if there is enough,
// otherwise the quiet end of the file. The mean of a whole drum hit is not a DC offset.
void measureLevels (const juce::AudioBuffer<float>& audio, double sampleRate, MicMeasurement& m)
{
    const auto numSamples = audio.getNumSamples();
    m.peakDb = dsp::gainToDb (dsp::peakLevel (audio));

    // First 4 samples: a single sample can sit on a zero crossing of a cut-off attack.
    float first = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        first = std::max (first, audio.getMagnitude (ch, 0, std::min (4, numSamples)));
    m.firstSampleDb = dsp::gainToDb (first);

    const auto preRoll = static_cast<int> (m.ownOnset) - static_cast<int> (0.0002 * sampleRate);
    const auto quietEnd =
        std::max (1, std::min (numSamples, std::max (static_cast<int> (0.001 * sampleRate), numSamples / 10)));
    m.dc = static_cast<float> (preRoll >= static_cast<int> (0.0005 * sampleRate)
                                   ? meanOf (audio, 0, preRoll)
                                   : meanOf (audio, numSamples - quietEnd, quietEnd));

    // "Last 10 ms" (never more than the last 20 % of very short files), measured without the DC offset.
    const auto tail = static_cast<int> (std::max (1.0, std::min (0.010 * sampleRate, 0.2 * numSamples)));
    float tailPeak = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        for (int i = numSamples - tail; i < numSamples; ++i)
            tailPeak = std::max (tailPeak, std::abs (audio.getSample (ch, i) - m.dc));
    m.tailDb = dsp::gainToDb (tailPeak);

    m.clipRuns = countClipRuns (audio);

    if (audio.getNumChannels() == 2)
    {
        float maxDifference = 0.0f;
        const auto* l = audio.getReadPointer (0);
        const auto* r = audio.getReadPointer (1);
        for (int i = 0; i < numSamples; ++i)
            maxDifference = std::max (maxDifference, std::abs (l[i] - r[i]));
        m.identicalStereo = maxDifference < 3.2e-5f; // -90 dBFS
    }
}

juce::String hashOf (const juce::File& file)
{
    return juce::SHA256 (file).toHexString();
}
} // namespace

const MicMeasurement* HitMeasurement::find (const juce::String& micId) const
{
    const auto it = mics.find (micId);
    return it != mics.end() ? &it->second : nullptr;
}

double maxLagMsFor (library::MicKind kind, const Thresholds& thresholds)
{
    return kind == library::MicKind::room ? std::max (thresholds.maxLagMs, thresholds.maxLagRoomMs)
                                          : thresholds.maxLagMs;
}

juce::Result loadMicAudio (const MicFiles& micFiles, const std::vector<SourceFile>& files,
                           juce::AudioFormatManager& formats, juce::AudioBuffer<float>& audio, double& sampleRate)
{
    if (micFiles.file < 0)
        return juce::Result::fail ("missing file");

    juce::String error;
    const auto& left = files[static_cast<size_t> (micFiles.file)];
    if (! readWhole (left, formats, audio, sampleRate, error))
        return juce::Result::fail (left.relativePath + ": " + error);

    if (micFiles.rightFile < 0)
        return juce::Result::ok();

    // Split stereo (MIC-04): left file channel 0 + right file channel 0.
    juce::AudioBuffer<float> right;
    double rightRate = 0.0;
    const auto& rightSource = files[static_cast<size_t> (micFiles.rightFile)];
    if (! readWhole (rightSource, formats, right, rightRate, error))
        return juce::Result::fail (rightSource.relativePath + ": " + error);
    if (! juce::exactlyEqual (rightRate, sampleRate))
        return juce::Result::fail ("left and right files have different sample rates");

    juce::AudioBuffer<float> stereo (2, std::max (audio.getNumSamples(), right.getNumSamples()));
    stereo.clear();
    stereo.copyFrom (0, 0, audio, 0, 0, audio.getNumSamples());
    stereo.copyFrom (1, 0, right, 0, 0, right.getNumSamples());
    audio = std::move (stereo);
    return juce::Result::ok();
}

HitMeasurement analyseHit (const PlanHit& hit, const PlanSound& sound, const std::vector<SourceFile>& files,
                           const MicSetup& micSetup, const Thresholds& thresholds, juce::AudioFormatManager& formats)
{
    HitMeasurement result;
    std::map<juce::String, juce::AudioBuffer<float>> audio;

    // 1. Decode and measure each mic.
    for (const auto& micId : sound.mics)
    {
        const auto it = hit.mics.find (micId);
        if (it == hit.mics.end() || it->second.file < 0)
            continue;

        auto& m = result.mics[micId];
        m.present = true;
        const auto& micFiles = it->second;
        const auto& source = files[static_cast<size_t> (micFiles.file)];
        m.bitsPerSample = source.header.bitsPerSample;
        m.isFloat = source.header.isFloat;
        m.sha256 = hashOf (source.file);
        if (micFiles.rightFile >= 0)
            m.rightSha256 = hashOf (files[static_cast<size_t> (micFiles.rightFile)].file);

        juce::AudioBuffer<float> buffer;
        double rate = 0.0;
        if (const auto loaded = loadMicAudio (micFiles, files, formats, buffer, rate); loaded.failed())
        {
            m.error = loaded.getErrorMessage();
            continue;
        }

        m.readable = true;
        m.sampleRate = rate;
        m.channels = buffer.getNumChannels();
        m.length = buffer.getNumSamples();
        m.ownOnset = dsp::detectOnset (buffer, rate);
        measureLevels (buffer, rate, m);
        audio[micId] = std::move (buffer);
    }

    // 2. Measurement reference: the configured reference, else the first readable mic in setup order.
    juce::String reference;
    if (micSetup.referenceMic != "auto" && audio.count (micSetup.referenceMic) > 0)
        reference = micSetup.referenceMic;
    else
        for (const auto& micId : sound.mics)
            if (audio.count (micId) > 0)
            {
                reference = micId;
                break;
            }

    if (reference.isEmpty())
        return result;

    const auto& refAudio = audio[reference];
    const auto refRate = result.mics[reference].sampleRate;
    result.measurementReference = reference;
    result.referenceOnset = result.mics[reference].ownOnset;
    result.referenceRate = refRate;

    auto samples = [refRate] (double ms) { return static_cast<int> (std::round (ms * refRate / 1000.0)); };

    // 3. Loudness of every mic over the same 300 ms window (§6.9 trims).
    for (auto& [micId, buffer] : audio)
    {
        auto& m = result.mics[micId];
        const auto start = static_cast<juce::int64> (
            std::round (static_cast<double> (result.referenceOnset) * m.sampleRate / refRate));
        m.loudness = dsp::kWeightedLoudness (buffer, m.sampleRate, start, static_cast<int> (0.3 * m.sampleRate));
    }

    // 4. Lag + polarity vs the reference (§10.5).
    auto& refMeasure = result.mics[reference];
    refMeasure.lag = dsp::LagEstimate { 0.0, 1, 1.0f, false, true };

    const auto windowStart = result.referenceOnset - samples (2.0);
    const auto windowLength = samples (34.0);
    const auto pad = samples (20.0);
    const auto bandPass = dsp::lagBandPass (refRate);

    for (auto& [micId, buffer] : audio)
    {
        if (micId == reference)
            continue;
        auto& m = result.mics[micId];
        if (! juce::exactlyEqual (m.sampleRate, refRate))
            continue; // QA-05 handles mixed rates

        const auto* config = micSetup.find (micId);
        const auto maxLag =
            samples (maxLagMsFor (config != nullptr ? config->kind : library::MicKind::close, thresholds));
        const auto margin = maxLag + 32 + pad;
        const auto regionStart = windowStart - margin;
        const auto regionLength = windowLength + 2 * margin;

        auto refSegment = dsp::monoSegment (refAudio, regionStart, regionLength);
        dsp::filtfilt (bandPass, refSegment);

        // Stereo mics (e.g. a spaced pair) are measured per channel: the mono sum of two different arrival times
        // has an ambiguous peak. The mic's lag is the mean of its channels.
        std::vector<dsp::LagEstimate> perChannel;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            juce::AudioBuffer<float> channel (buffer.getArrayOfWritePointers() + ch, 1, buffer.getNumSamples());
            auto micSegment = dsp::monoSegment (channel, regionStart, regionLength);
            dsp::filtfilt (bandPass, micSegment);
            perChannel.push_back (dsp::estimateLag (refSegment, micSegment, margin, windowLength, maxLag));
        }

        m.lag = perChannel.front();
        if (perChannel.size() == 2 && perChannel[0].valid && perChannel[1].valid)
        {
            m.lag.lag = 0.5 * (perChannel[0].lag + perChannel[1].lag);
            m.lag.confidence = std::min (perChannel[0].confidence, perChannel[1].confidence);
            m.lag.polarity =
                perChannel[0].confidence >= perChannel[1].confidence ? perChannel[0].polarity : perChannel[1].polarity;
            m.lag.atSearchLimit = perChannel[0].atSearchLimit || perChannel[1].atSearchLimit;
        }
    }

    // 5. Correlation matrix of the K-weighted, aligned, polarity-corrected mics (LIB-06), in sound mic order.
    const auto n = sound.mics.size();
    constexpr auto nan = std::numeric_limits<float>::quiet_NaN();
    result.correlation.assign (static_cast<size_t> (n), std::vector<float> (static_cast<size_t> (n), nan));

    const auto window300 = samples (300.0);
    int maxLagAll = 0;
    for (const auto& [micId, m] : result.mics)
        if (m.lag.valid)
            maxLagAll = std::max (maxLagAll, static_cast<int> (std::ceil (std::abs (m.lag.lag))));
    const auto kMargin = maxLagAll + 64;
    const auto kStart = result.referenceOnset - kMargin - samples (50.0);
    const auto kLength = window300 + 2 * kMargin + samples (50.0);
    const auto kWindowStart = static_cast<int> (result.referenceOnset - kStart);
    const auto kFilters = dsp::kWeighting (refRate);

    std::map<juce::String, std::vector<float>> weighted;
    for (const auto& micId : sound.mics)
    {
        const auto m = result.mics.find (micId);
        if (m == result.mics.end() || ! m->second.lag.valid || audio.count (micId) == 0)
            continue;
        auto segment = dsp::monoSegment (audio[micId], kStart, kLength);
        dsp::processCascade (kFilters, segment.data(), static_cast<int> (segment.size()));
        weighted[micId] = std::move (segment);
    }

    for (int i = 0; i < n; ++i)
    {
        const auto& a = sound.mics[i];
        if (weighted.count (a) == 0)
            continue;
        result.correlation[static_cast<size_t> (i)][static_cast<size_t> (i)] = 1.0f;
        for (int j = i + 1; j < n; ++j)
        {
            const auto& b = sound.mics[j];
            if (weighted.count (b) == 0)
                continue;
            const auto& la = result.mics[a].lag;
            const auto& lb = result.mics[b].lag;
            const auto r = dsp::correlationAtLag (weighted[a], weighted[b], kWindowStart, window300, lb.lag - la.lag) *
                           la.polarity * lb.polarity;
            result.correlation[static_cast<size_t> (i)][static_cast<size_t> (j)] = static_cast<float> (r);
            result.correlation[static_cast<size_t> (j)][static_cast<size_t> (i)] = static_cast<float> (r);
        }
    }

    result.analysed = true;
    return result;
}
} // namespace drumblend::importer
