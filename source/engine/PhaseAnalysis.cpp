#include "engine/PhaseAnalysis.h"

#include "dsp/AnalysisDsp.h"
#include "dsp/LagEstimator.h"

#include <algorithm>
#include <cmath>

namespace drumblend::engine
{
namespace
{
constexpr float minConfidence = 0.3f; // §10.5 step 6

// A read-only AudioBuffer view of one channel (or all channels) of a mic, without the padding.
juce::AudioBuffer<float> view (const MicAudio& mic, int channel = -1)
{
    auto** data = const_cast<float**> (mic.audio.getArrayOfReadPointers());
    std::array<float*, 2> pointers {};
    const auto first = channel < 0 ? 0 : std::min (channel, mic.numChannels() - 1);
    const auto count = channel < 0 ? mic.numChannels() : 1;
    for (int ch = 0; ch < count; ++ch)
        pointers[static_cast<size_t> (ch)] = data[first + ch] + samplePadding;
    return juce::AudioBuffer<float> (pointers.data(), count, static_cast<int> (mic.length));
}

int resolveLayer (const SoundData& sound, int layer)
{
    if (sound.layers.empty())
        return -1;
    return layer < 0 || layer >= static_cast<int> (sound.layers.size()) ? static_cast<int> (sound.layers.size()) - 1
                                                                        : layer;
}

float signOf (float value) noexcept
{
    return value < 0.0f ? -1.0f : 1.0f;
}

double median (std::vector<double> values)
{
    if (values.empty())
        return 0.0;
    std::sort (values.begin(), values.end());
    const auto n = values.size();
    return n % 2 == 1 ? values[n / 2] : 0.5 * (values[n / 2 - 1] + values[n / 2]);
}
} // namespace

AlignmentAnalysis analyseAlignment (const SoundData& sound, int layerIndex, AlignBy by, double maxLagMs,
                                    int referenceMic)
{
    AlignmentAnalysis result;
    result.layer = resolveLayer (sound, layerIndex);
    result.referenceMic = referenceMic >= 0 ? referenceMic : sound.referenceMic;
    const auto numMics = std::min (static_cast<int> (sound.mics.size()), maxMicsPerSound);
    result.mics.resize (static_cast<size_t> (numMics));
    if (result.layer < 0 || ! juce::isPositiveAndBelow (result.referenceMic, numMics))
        return result;

    const auto ref = result.referenceMic;
    result.mics[static_cast<size_t> (ref)].applied = true;
    result.mics[static_cast<size_t> (ref)].confidence = 1.0f;

    const auto& layer = sound.layers[static_cast<size_t> (result.layer)];
    for (int m = 0; m < numMics; ++m)
    {
        if (m == ref)
            continue;

        std::vector<double> offsets;
        std::vector<double> confidences;
        int polarityVotes = 0;
        bool atLimit = false;

        for (const auto& hit : layer.rr)
        {
            const auto& refMic = hit.mics[static_cast<size_t> (ref)];
            const auto& mic = hit.mics[static_cast<size_t> (m)];
            if (! refMic.present || ! mic.present)
                continue;

            const auto rate = hit.sampleRate;
            const auto samples = [rate] (double ms) { return static_cast<int> (std::ceil (ms * 0.001 * rate)); };
            // What the engine plays: file position + per-hit correction, so the offset excludes the corrections.
            const auto correction = mic.correctionOffset - refMic.correctionOffset;
            const auto relativePolarity = signOf (mic.correctionGain) * signOf (refMic.correctionGain);

            double rawLag = 0.0;
            int polarity = 1;
            float confidence = 0.0f;
            bool valid = false;

            if (by == AlignBy::onset)
            {
                const auto refOnset = dsp::detectOnset (view (refMic), rate);
                const auto micOnset = dsp::detectOnset (view (mic), rate);
                rawLag = static_cast<double> (micOnset - refOnset);
                confidence = 1.0f;
                valid = std::abs (rawLag) <= samples (maxLagMs);
                atLimit = atLimit || ! valid;
            }
            else
            {
                // §10.5 steps 2-5: window [onset - 2 ms, onset + 30 ms], zero-phase band-pass, xcorr within the range.
                const auto maxLag = samples (maxLagMs);
                const auto windowStart = hit.onset - samples (2.0);
                const auto windowLength = samples (32.0);
                const auto margin = maxLag + 64;
                const auto bandPass = dsp::lagBandPass (rate);

                auto refSegment = dsp::monoSegment (view (refMic), windowStart - margin, windowLength + 2 * margin);
                dsp::filtfilt (bandPass, refSegment);

                // Stereo mics are measured per channel (a spaced pair's mono sum has an ambiguous peak).
                std::vector<dsp::LagEstimate> perChannel;
                for (int ch = 0; ch < mic.numChannels(); ++ch)
                {
                    auto segment = dsp::monoSegment (view (mic, ch), windowStart - margin, windowLength + 2 * margin);
                    dsp::filtfilt (bandPass, segment);
                    perChannel.push_back (dsp::estimateLag (refSegment, segment, margin, windowLength, maxLag));
                }
                auto estimate = perChannel.front();
                if (perChannel.size() == 2 && perChannel[0].valid && perChannel[1].valid)
                {
                    estimate.lag = 0.5 * (perChannel[0].lag + perChannel[1].lag);
                    estimate.confidence = std::min (perChannel[0].confidence, perChannel[1].confidence);
                    estimate.atSearchLimit = perChannel[0].atSearchLimit || perChannel[1].atSearchLimit;
                }
                rawLag = estimate.lag;
                polarity = estimate.polarity;
                confidence = estimate.confidence;
                valid = estimate.valid;
                atLimit = atLimit || estimate.atSearchLimit;
            }

            if (! valid)
                continue;
            offsets.push_back (rawLag - correction);
            confidences.push_back (confidence);
            polarityVotes += polarity * static_cast<int> (relativePolarity);
        }

        auto& out = result.mics[static_cast<size_t> (m)];
        if (offsets.empty())
            continue;
        out.offset = median (offsets);
        out.spread =
            *std::max_element (offsets.begin(), offsets.end()) - *std::min_element (offsets.begin(), offsets.end());
        out.confidence = static_cast<float> (median (confidences));
        // Played polarity vs the reference, with the library polarity of both: negative = needs a flip.
        const auto played = (polarityVotes < 0 ? -1 : 1) * sound.mics[static_cast<size_t> (m)].polarity *
                            sound.mics[static_cast<size_t> (ref)].polarity;
        out.flipPolarity = by == AlignBy::correlation && played < 0;
        out.applied = out.confidence >= minConfidence && ! atLimit;
    }
    return result;
}

MicCovariance measureCovariance (const SoundData& sound, const std::array<double, maxMicsPerSound>& offsets,
                                 int layerIndex)
{
    MicCovariance result;
    const auto l = resolveLayer (sound, layerIndex);
    const auto numMics = std::min (static_cast<int> (sound.mics.size()), maxMicsPerSound);
    if (l < 0 || numMics == 0)
        return result;

    std::array<double, maxMicsPerSound * maxMicsPerSound> sum {};
    std::array<int, maxMicsPerSound * maxMicsPerSound> count {};

    for (const auto& hit : sound.layers[static_cast<size_t> (l)].rr)
    {
        const auto rate = hit.sampleRate;
        double maxOffset = 0.0;
        std::array<double, maxMicsPerSound> origin {};
        for (int m = 0; m < numMics; ++m)
        {
            origin[static_cast<size_t> (m)] =
                hit.mics[static_cast<size_t> (m)].correctionOffset + offsets[static_cast<size_t> (m)];
            maxOffset = std::max (maxOffset, std::abs (origin[static_cast<size_t> (m)]));
        }

        const auto window = static_cast<int> (0.3 * rate);
        const auto margin = static_cast<int> (std::ceil (maxOffset)) + 64;
        const auto regionStart = hit.onset - margin;
        const auto regionLength = window + 2 * margin;
        const auto kFilters = dsp::kWeighting (rate);

        std::array<std::vector<float>, maxMicsPerSound> weighted;
        for (int m = 0; m < numMics; ++m)
        {
            const auto& mic = hit.mics[static_cast<size_t> (m)];
            if (! mic.present)
                continue;
            weighted[static_cast<size_t> (m)] = dsp::monoSegment (view (mic), regionStart, regionLength);
            auto& w = weighted[static_cast<size_t> (m)];
            dsp::processCascade (kFilters, w.data(), static_cast<int> (w.size()));
        }

        for (int a = 0; a < numMics; ++a)
            for (int b = a + 1; b < numMics; ++b)
            {
                const auto& wa = weighted[static_cast<size_t> (a)];
                const auto& wb = weighted[static_cast<size_t> (b)];
                if (wa.empty() || wb.empty())
                    continue;
                // The engine plays mic m at file position t + origin[m]: correlate a[n] with b[n + origin_b -
                // origin_a].
                const auto oa = origin[static_cast<size_t> (a)];
                const auto ob = origin[static_cast<size_t> (b)];
                const auto windowStart = static_cast<int> (std::lround (static_cast<double> (margin) + oa));
                auto r = dsp::correlationAtLag (wa, wb, windowStart, window, ob - oa);
                r *= static_cast<double> (sound.mics[static_cast<size_t> (a)].polarity *
                                          sound.mics[static_cast<size_t> (b)].polarity) *
                     signOf (hit.mics[static_cast<size_t> (a)].correctionGain) *
                     signOf (hit.mics[static_cast<size_t> (b)].correctionGain);
                if (! std::isfinite (r))
                    continue;
                sum[static_cast<size_t> (a * maxMicsPerSound + b)] += r;
                ++count[static_cast<size_t> (a * maxMicsPerSound + b)];
            }
    }

    for (int a = 0; a < numMics; ++a)
    {
        result.set (a, a, 1.0f);
        for (int b = a + 1; b < numMics; ++b)
        {
            const auto index = static_cast<size_t> (a * maxMicsPerSound + b);
            const auto r = count[index] > 0 ? static_cast<float> (sum[index] / count[index]) : 0.0f;
            result.set (a, b, std::clamp (r, -1.0f, 1.0f));
            result.set (b, a, std::clamp (r, -1.0f, 1.0f));
        }
    }
    result.valid = true;
    return result;
}
} // namespace drumblend::engine
