#include "dsp/OfflineResampler.h"

#include <cmath>
#include <numbers>
#include <vector>

namespace drumblend::dsp
{
namespace
{
double besselI0 (double x) noexcept
{
    double sum = 1.0, term = 1.0;
    const auto halfX = 0.5 * x;
    for (int k = 1; k < 64; ++k)
    {
        term *= (halfX / k) * (halfX / k);
        sum += term;
        if (term < sum * 1.0e-16)
            break;
    }
    return sum;
}

class KernelTable
{
public:
    KernelTable (double cutoff, double halfWidth, double beta)
        : halfWidthInSamples (halfWidth)
    {
        const auto size = static_cast<size_t> (std::ceil (halfWidth * resolution)) + 2;
        table.resize (size);
        const auto norm = besselI0 (beta);

        for (size_t i = 0; i < size; ++i)
        {
            const auto u = static_cast<double> (i) / resolution;
            if (u >= halfWidth)
            {
                table[i] = 0.0;
                continue;
            }
            const auto ratio = u / halfWidth;
            const auto window = besselI0 (beta * std::sqrt (1.0 - ratio * ratio)) / norm;
            const auto x = cutoff * u;
            const auto sinc = x < 1.0e-12 ? 1.0 : std::sin (std::numbers::pi * x) / (std::numbers::pi * x);
            table[i] = cutoff * sinc * window;
        }
    }

    double operator() (double u) const noexcept
    {
        u = std::abs (u);
        if (u >= halfWidthInSamples)
            return 0.0;
        const auto position = u * resolution;
        const auto index = static_cast<size_t> (position);
        const auto frac = position - static_cast<double> (index);
        return table[index] + frac * (table[index + 1] - table[index]);
    }

    double halfWidthInSamples;

private:
    static constexpr double resolution = 1024.0;
    std::vector<double> table;
};
} // namespace

juce::int64 resampledLength (juce::int64 inputLength, double inputRate, double outputRate) noexcept
{
    return static_cast<juce::int64> (std::ceil (static_cast<double> (inputLength) * outputRate / inputRate - 1.0e-9));
}

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& input, double inputRate, double outputRate,
                                   int halfTaps)
{
    const auto numChannels = input.getNumChannels();
    const auto inputLength = input.getNumSamples();

    if (inputRate <= 0.0 || outputRate <= 0.0 || juce::exactlyEqual (inputRate, outputRate))
        return input;

    const auto ratio = outputRate / inputRate;
    const auto cutoff = 0.96 * std::min (1.0, ratio); // fraction of the input Nyquist
    const auto halfWidth = static_cast<double> (halfTaps) / cutoff;
    const KernelTable kernel (cutoff, halfWidth, 10.0);

    const auto outputLength = static_cast<int> (resampledLength (inputLength, inputRate, outputRate));
    juce::AudioBuffer<float> output (numChannels, outputLength);
    output.clear();

    const auto step = inputRate / outputRate;
    for (int n = 0; n < outputLength; ++n)
    {
        const auto t = static_cast<double> (n) * step;
        const auto first = std::max (0, static_cast<int> (std::ceil (t - halfWidth)));
        const auto last = std::min (inputLength - 1, static_cast<int> (std::floor (t + halfWidth)));

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const auto* in = input.getReadPointer (ch);
            double sum = 0.0;
            for (int k = first; k <= last; ++k)
                sum += static_cast<double> (in[k]) * kernel (t - k);
            output.setSample (ch, n, static_cast<float> (sum));
        }
    }

    return output;
}
} // namespace drumblend::dsp
