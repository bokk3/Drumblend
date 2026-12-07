#include "dsp/LagEstimator.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drumblend::dsp
{
namespace
{
constexpr int interpolationHalfWidth = 16;

double sampleAt (const std::vector<float>& v, long long index) noexcept
{
    return (index >= 0 && index < static_cast<long long> (v.size()))
               ? static_cast<double> (v[static_cast<size_t> (index)])
               : 0.0;
}

// r[k] = sum_{n in window} a[n] * b[n + k], plus the energy of b over the shifted window.
void correlate (const std::vector<float>& a, const std::vector<float>& b, int windowStart, int windowLength,
                int firstLag, int lastLag, std::vector<double>& r, std::vector<double>& energyB)
{
    const auto count = static_cast<size_t> (lastLag - firstLag + 1);
    r.assign (count, 0.0);
    energyB.assign (count, 0.0);

    for (int k = firstLag; k <= lastLag; ++k)
    {
        double sum = 0.0, energy = 0.0;
        for (int n = windowStart; n < windowStart + windowLength; ++n)
        {
            const auto bv = sampleAt (b, static_cast<long long> (n) + k);
            sum += sampleAt (a, n) * bv;
            energy += bv * bv;
        }
        r[static_cast<size_t> (k - firstLag)] = sum;
        energyB[static_cast<size_t> (k - firstLag)] = energy;
    }
}

double energyOf (const std::vector<float>& a, int windowStart, int windowLength)
{
    double energy = 0.0;
    for (int n = windowStart; n < windowStart + windowLength; ++n)
    {
        const auto v = sampleAt (a, n);
        energy += v * v;
    }
    return energy;
}

double hannSinc (double x) noexcept
{
    const auto ax = std::abs (x);
    if (ax >= interpolationHalfWidth)
        return 0.0;
    const auto window = 0.5 + 0.5 * std::cos (std::numbers::pi * ax / interpolationHalfWidth);
    if (ax < 1.0e-12)
        return window;
    const auto px = std::numbers::pi * x;
    return window * std::sin (px) / px;
}

// Golden-section search for the maximum of f on [lo, hi].
template <typename Function>
double goldenMaximum (Function&& f, double lo, double hi)
{
    constexpr double ratio = 0.6180339887498949;
    auto c = hi - ratio * (hi - lo);
    auto d = lo + ratio * (hi - lo);
    auto fc = f (c), fd = f (d);

    for (int i = 0; i < 60 && hi - lo > 1.0e-7; ++i)
    {
        if (fc > fd)
        {
            hi = d;
            d = c;
            fd = fc;
            c = hi - ratio * (hi - lo);
            fc = f (c);
        }
        else
        {
            lo = c;
            c = d;
            fc = fd;
            d = lo + ratio * (hi - lo);
            fd = f (d);
        }
    }
    return 0.5 * (lo + hi);
}
} // namespace

double interpolateSequence (const std::vector<double>& seq, int firstIndex, double position)
{
    const auto centre = static_cast<int> (std::floor (position));
    double sum = 0.0;
    for (int i = centre - interpolationHalfWidth + 1; i <= centre + interpolationHalfWidth; ++i)
    {
        const auto local = i - firstIndex;
        if (local < 0 || local >= static_cast<int> (seq.size()))
            continue;
        sum += seq[static_cast<size_t> (local)] * hannSinc (position - i);
    }
    return sum;
}

LagEstimate estimateLag (const std::vector<float>& reference, const std::vector<float>& signal, int windowStart,
                         int windowLength, int maxLag)
{
    LagEstimate result;
    if (windowLength <= 0 || maxLag < 0)
        return result;

    const auto referenceEnergy = energyOf (reference, windowStart, windowLength);
    if (referenceEnergy <= 1.0e-12)
        return result;

    const int firstLag = -maxLag - interpolationHalfWidth;
    const int lastLag = maxLag + interpolationHalfWidth;
    std::vector<double> r, energy;
    correlate (reference, signal, windowStart, windowLength, firstLag, lastLag, r, energy);

    // Integer peak of the normalised correlation within +-maxLag.
    int bestLag = 0;
    double bestValue = 0.0;
    for (int k = -maxLag; k <= maxLag; ++k)
    {
        const auto i = static_cast<size_t> (k - firstLag);
        if (energy[i] <= 1.0e-12)
            continue;
        const auto rho = r[i] / std::sqrt (referenceEnergy * energy[i]);
        if (std::abs (rho) > std::abs (bestValue))
        {
            bestValue = rho;
            bestLag = k;
        }
    }

    if (bestValue == 0.0)
        return result;

    result.polarity = bestValue < 0.0 ? -1 : 1;
    result.atSearchLimit = std::abs (bestLag) == maxLag;

    const auto polarity = static_cast<double> (result.polarity);
    const auto peakEnergy = std::max (1.0e-12, energy[static_cast<size_t> (bestLag - firstLag)]);
    result.confidence = static_cast<float> (std::min (1.0, std::abs (r[static_cast<size_t> (bestLag - firstLag)]) /
                                                               std::sqrt (referenceEnergy * peakEnergy)));

    // Sub-sample refinement. Correlating a fixed window of the reference against a sliding window of the signal is
    // slightly asymmetric when the hit is still ringing at the window end. So both signals are cut out over the same
    // content (the signal shifted by the integer estimate) with the same tapered window, and the residual shift is
    // found on their band-limited cross-correlation, which is then symmetric around it.
    std::vector<double> a (static_cast<size_t> (windowLength)), b (static_cast<size_t> (windowLength));
    const auto startTaper = std::max (1, windowLength / 32);
    const auto endTaper = std::max (1, windowLength / 4);
    for (int n = 0; n < windowLength; ++n)
    {
        double w = 1.0;
        if (n < startTaper)
            w = 0.5 - 0.5 * std::cos (std::numbers::pi * (n + 0.5) / startTaper);
        else if (n >= windowLength - endTaper)
            w = 0.5 - 0.5 * std::cos (std::numbers::pi * (windowLength - n - 0.5) / endTaper);
        a[static_cast<size_t> (n)] = w * sampleAt (reference, windowStart + n);
        b[static_cast<size_t> (n)] = w * sampleAt (signal, static_cast<long long> (windowStart) + bestLag + n);
    }

    constexpr int residualRange = interpolationHalfWidth + 2;
    std::vector<double> c (2 * residualRange + 1, 0.0);
    for (int k = -residualRange; k <= residualRange; ++k)
    {
        double sum = 0.0;
        for (int n = std::max (0, -k); n < std::min (windowLength, windowLength - k); ++n)
            sum += a[static_cast<size_t> (n)] * b[static_cast<size_t> (n + k)];
        c[static_cast<size_t> (k + residualRange)] = sum;
    }

    const auto residual =
        goldenMaximum ([&] (double tau) { return polarity * interpolateSequence (c, -residualRange, tau); }, -1.0, 1.0);

    result.lag = bestLag + residual;
    result.valid = true;
    return result;
}

double correlationAtLag (const std::vector<float>& a, const std::vector<float>& b, int windowStart, int windowLength,
                         double lag)
{
    const auto centre = static_cast<int> (std::floor (lag));
    const int firstLag = centre - interpolationHalfWidth;
    const int lastLag = centre + interpolationHalfWidth + 1;

    std::vector<double> r, energy;
    correlate (a, b, windowStart, windowLength, firstLag, lastLag, r, energy);

    const auto energyA = energyOf (a, windowStart, windowLength);
    const auto energyB = std::max (1.0e-12, interpolateSequence (energy, firstLag, lag));
    if (energyA <= 1.0e-12)
        return 0.0;

    return std::clamp (interpolateSequence (r, firstLag, lag) / std::sqrt (energyA * energyB), -1.0, 1.0);
}
} // namespace drumblend::dsp
