#include "engine/Blend.h"

#include "state/Parameters.h"

#include <cmath>

namespace drumblend::engine
{
namespace
{
constexpr float freeModeMaxDb = 6.0f; // Appendix A: Free mode maps the raw weight to -inf ... +6 dB
constexpr float smartMinGain = 0.5f;  // ±6 dB (§9.4)
constexpr float smartMaxGain = 2.0f;
} // namespace

MicCovariance MicCovariance::identity (int numMics) noexcept
{
    MicCovariance c;
    for (int i = 0; i < std::min (numMics, maxMicsPerSound); ++i)
        c.set (i, i, 1.0f);
    c.valid = true;
    return c;
}

float lawAmplitude (BlendLaw law, float weight) noexcept
{
    weight = std::max (0.0f, weight);
    switch (law)
    {
        case BlendLaw::linear:
        case BlendLaw::smart: // Smart = linear weights x g(w)
            return weight;
        case BlendLaw::equalPower:
            return std::sqrt (weight);
        case BlendLaw::compromise:
            return std::pow (weight, 0.75f);
    }
    return weight;
}

float smartGain (const MicArray& weights, const MicArray& sign, int numMics, const MicCovariance& covariance) noexcept
{
    // P(w) = w' C w: at most 64 multiply-adds (MIX-06).
    const auto n = std::min (numMics, maxMicsPerSound);
    float power = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const auto wi = weights[static_cast<size_t> (i)] * sign[static_cast<size_t> (i)];
        if (juce::exactlyEqual (wi, 0.0f))
            continue;
        float row = 0.0f;
        for (int j = 0; j < n; ++j)
            row += covariance.at (i, j) * weights[static_cast<size_t> (j)] * sign[static_cast<size_t> (j)];
        power += wi * row;
    }
    if (! (power > 1.0e-6f)) // also catches NaN
        return smartMaxGain;
    return std::clamp (1.0f / std::sqrt (power), smartMinGain, smartMaxGain);
}

float freeModeGain (float raw) noexcept
{
    const auto db = params::faderPositionToDb (raw, freeModeMaxDb);
    return db <= params::faderMinDb ? 0.0f : std::pow (10.0f, db / 20.0f);
}

BlendResult computeBlend (const BlendInput& input) noexcept
{
    BlendResult result;
    const auto n = std::min (input.numMics, maxMicsPerSound);

    if (input.mode == BlendMode::free)
    {
        for (int m = 0; m < n; ++m)
            if (input.available[static_cast<size_t> (m)])
                result.amplitude[static_cast<size_t> (m)] = freeModeGain (input.raw[static_cast<size_t> (m)]);
        return result;
    }

    float sum = 0.0f;
    for (int m = 0; m < n; ++m)
        if (input.available[static_cast<size_t> (m)])
            sum += std::max (0.0f, input.raw[static_cast<size_t> (m)]);
    if (sum <= 0.0f)
        return result; // MIX-03: all raws 0 = silent pad

    MicArray weights {};
    for (int m = 0; m < n; ++m)
        if (input.available[static_cast<size_t> (m)])
            weights[static_cast<size_t> (m)] = std::max (0.0f, input.raw[static_cast<size_t> (m)]) / sum;

    auto law = input.law;
    const bool haveCovariance = input.covariance != nullptr && input.covariance->valid;
    if (law == BlendLaw::smart && ! haveCovariance)
        law = BlendLaw::compromise;

    for (int m = 0; m < n; ++m)
        result.amplitude[static_cast<size_t> (m)] = lawAmplitude (law, weights[static_cast<size_t> (m)]);

    if (law == BlendLaw::smart)
    {
        result.smartGain = smartGain (weights, input.sign, n, *input.covariance);
        for (int m = 0; m < n; ++m)
            result.amplitude[static_cast<size_t> (m)] *= result.smartGain;
    }
    return result;
}

MicArray setLinkedShare (const MicArray& raw, const std::array<bool, maxMicsPerSound>& available, int numMics,
                         int index, float target) noexcept
{
    const auto n = std::min (numMics, maxMicsPerSound);
    MicArray result {};
    if (! juce::isPositiveAndBelow (index, n) || ! available[static_cast<size_t> (index)])
        return raw;

    target = std::clamp (target, 0.0f, 1.0f);
    float others = 0.0f;
    int numOthers = 0;
    for (int m = 0; m < n; ++m)
        if (m != index && available[static_cast<size_t> (m)])
        {
            others += std::max (0.0f, raw[static_cast<size_t> (m)]);
            ++numOthers;
        }

    result[static_cast<size_t> (index)] = numOthers == 0 ? 1.0f : target;
    for (int m = 0; m < n; ++m)
    {
        if (m == index || ! available[static_cast<size_t> (m)])
            continue;
        result[static_cast<size_t> (m)] = others > 0.0f
                                              ? std::max (0.0f, raw[static_cast<size_t> (m)]) / others * (1.0f - target)
                                              : (1.0f - target) / static_cast<float> (numOthers);
    }
    return result;
}
} // namespace drumblend::engine
