#include "dsp/AnalysisDsp.h"

#include <cmath>

namespace drumblend::dsp
{
namespace
{
Biquad normalise (double b0, double b1, double b2, double a0, double a1, double a2)
{
    return { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}

void processBackward (const Biquad& f, float* data, int numSamples)
{
    double z1 = 0.0, z2 = 0.0;
    for (int i = numSamples - 1; i >= 0; --i)
    {
        const double x = data[i];
        const double y = f.b0 * x + z1;
        z1 = f.b1 * x - f.a1 * y + z2;
        z2 = f.b2 * x - f.a2 * y;
        data[i] = static_cast<float> (y);
    }
}
} // namespace

Biquad makeHighPass (double sampleRate, double frequency, double q)
{
    const auto w0 = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const auto cosW = std::cos (w0);
    const auto alpha = std::sin (w0) / (2.0 * q);
    return normalise ((1.0 + cosW) / 2.0, -(1.0 + cosW), (1.0 + cosW) / 2.0, 1.0 + alpha, -2.0 * cosW, 1.0 - alpha);
}

Biquad makeLowPass (double sampleRate, double frequency, double q)
{
    const auto w0 = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const auto cosW = std::cos (w0);
    const auto alpha = std::sin (w0) / (2.0 * q);
    return normalise ((1.0 - cosW) / 2.0, 1.0 - cosW, (1.0 - cosW) / 2.0, 1.0 + alpha, -2.0 * cosW, 1.0 - alpha);
}

Biquad makeHighShelf (double sampleRate, double frequency, double q, double gainDb)
{
    const auto a = std::pow (10.0, gainDb / 40.0);
    const auto w0 = juce::MathConstants<double>::twoPi * frequency / sampleRate;
    const auto cosW = std::cos (w0);
    const auto alpha = std::sin (w0) / (2.0 * q);
    const auto twoSqrtAAlpha = 2.0 * std::sqrt (a) * alpha;

    return normalise (a * ((a + 1.0) + (a - 1.0) * cosW + twoSqrtAAlpha), -2.0 * a * ((a - 1.0) + (a + 1.0) * cosW),
                      a * ((a + 1.0) + (a - 1.0) * cosW - twoSqrtAAlpha), (a + 1.0) - (a - 1.0) * cosW + twoSqrtAAlpha,
                      2.0 * ((a - 1.0) - (a + 1.0) * cosW), (a + 1.0) - (a - 1.0) * cosW - twoSqrtAAlpha);
}

void processCascade (const std::vector<Biquad>& cascade, float* data, int numSamples)
{
    for (const auto& f : cascade)
    {
        double z1 = 0.0, z2 = 0.0;
        for (int i = 0; i < numSamples; ++i)
        {
            const double x = data[i];
            const double y = f.b0 * x + z1;
            z1 = f.b1 * x - f.a1 * y + z2;
            z2 = f.b2 * x - f.a2 * y;
            data[i] = static_cast<float> (y);
        }
    }
}

void filtfilt (const std::vector<Biquad>& cascade, std::vector<float>& data)
{
    const auto n = static_cast<int> (data.size());
    processCascade (cascade, data.data(), n);
    for (const auto& f : cascade)
        processBackward (f, data.data(), n);
}

std::vector<Biquad> kWeighting (double sampleRate)
{
    // Same parameterisation as pyloudnorm / BS.1770 reference at 48 kHz.
    return { makeHighShelf (sampleRate, 1500.0, 1.0 / std::sqrt (2.0), 4.0), makeHighPass (sampleRate, 38.0, 0.5) };
}

std::vector<Biquad> lagBandPass (double sampleRate)
{
    const auto top = std::min (5000.0, sampleRate * 0.45);
    return { makeHighPass (sampleRate, 80.0, 0.7071), makeLowPass (sampleRate, top, 0.7071) };
}

std::vector<float> monoSegment (const juce::AudioBuffer<float>& audio, juce::int64 start, int length)
{
    std::vector<float> result (static_cast<size_t> (std::max (0, length)), 0.0f);
    const auto numChannels = audio.getNumChannels();
    const auto numSamples = static_cast<juce::int64> (audio.getNumSamples());
    if (numChannels == 0)
        return result;

    const auto scale = 1.0f / static_cast<float> (numChannels);
    for (int i = 0; i < length; ++i)
    {
        const auto pos = start + i;
        if (pos < 0 || pos >= numSamples)
            continue;
        float sum = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            sum += audio.getSample (ch, static_cast<int> (pos));
        result[static_cast<size_t> (i)] = sum * scale;
    }
    return result;
}

float kWeightedLoudness (const juce::AudioBuffer<float>& audio, double sampleRate, juce::int64 start, int length)
{
    if (length <= 0 || audio.getNumChannels() == 0)
        return -120.0f;

    // Let the filters settle on up to 200 ms of audio before the measured region.
    const auto settle = static_cast<int> (std::min<juce::int64> (start, static_cast<juce::int64> (0.2 * sampleRate)));
    const auto filters = kWeighting (sampleRate);
    double power = 0.0;

    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        std::vector<float> segment (static_cast<size_t> (settle + length), 0.0f);
        for (int i = 0; i < settle + length; ++i)
        {
            const auto pos = start - settle + i;
            if (pos >= 0 && pos < audio.getNumSamples())
                segment[static_cast<size_t> (i)] = audio.getSample (ch, static_cast<int> (pos));
        }
        processCascade (filters, segment.data(), static_cast<int> (segment.size()));

        double sum = 0.0;
        for (int i = settle; i < settle + length; ++i)
            sum += static_cast<double> (segment[static_cast<size_t> (i)]) * segment[static_cast<size_t> (i)];
        power += sum / static_cast<double> (length);
    }

    if (power < 1.0e-12)
        return -120.0f;
    return static_cast<float> (-0.691 + 10.0 * std::log10 (power));
}

juce::int64 detectOnset (const juce::AudioBuffer<float>& audio, double sampleRate, float thresholdDb)
{
    const auto numSamples = audio.getNumSamples();
    const auto numChannels = audio.getNumChannels();
    if (numSamples == 0 || numChannels == 0)
        return 0;

    const auto peak = peakLevel (audio);
    if (peak < 1.0e-6f)
        return 0;

    const auto threshold = peak * std::pow (10.0f, -thresholdDb / 20.0f);
    int crossing = 0;
    for (int i = 0; i < numSamples; ++i)
    {
        float level = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            level = std::max (level, std::abs (audio.getSample (ch, i)));
        if (level >= threshold)
        {
            crossing = i;
            break;
        }
    }

    // Walk back to the preceding zero crossing of the mono mix (at most 5 ms).
    const auto maxBack = static_cast<int> (0.005 * sampleRate);
    const auto mono = monoSegment (audio, 0, crossing + 1);
    for (int i = crossing; i > 0 && crossing - i < maxBack; --i)
    {
        const auto a = mono[static_cast<size_t> (i - 1)];
        const auto b = mono[static_cast<size_t> (i)];
        if (a == 0.0f || (a < 0.0f) != (b < 0.0f))
            return i - 1;
    }
    return crossing;
}

float gainToDb (float gain, float floorDb) noexcept
{
    return gain > 0.0f ? std::max (floorDb, 20.0f * std::log10 (gain)) : floorDb;
}

float peakLevel (const juce::AudioBuffer<float>& audio, juce::int64 start, juce::int64 length)
{
    const auto numSamples = static_cast<juce::int64> (audio.getNumSamples());
    start = juce::jlimit<juce::int64> (0, numSamples, start);
    const auto end = length < 0 ? numSamples : std::min (numSamples, start + length);
    if (end <= start)
        return 0.0f;

    float peak = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        peak = std::max (peak, audio.getMagnitude (ch, static_cast<int> (start), static_cast<int> (end - start)));
    return peak;
}
} // namespace drumblend::dsp
