#include "engine/Interpolator.h"

#include <array>
#include <cmath>
#include <mutex>
#include <numbers>

namespace drumblend::engine
{
namespace
{
double besselI0 (double x) noexcept
{
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 64; ++k)
    {
        term *= (0.5 * x / k) * (0.5 * x / k);
        sum += term;
        if (term < sum * 1.0e-16)
            break;
    }
    return sum;
}

std::once_flag tablesBuilt;
const SincTable* tables[3] {};

void buildTables()
{
    static const SincTable t16 (16), t32 (32), t64 (64);
    tables[0] = &t16;
    tables[1] = &t32;
    tables[2] = &t64;
}

inline float hermite (float xm1, float x0, float x1, float x2, float t) noexcept
{
    const auto c1 = 0.5f * (x1 - xm1);
    const auto c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const auto c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * t + c2) * t + c1) * t + x0;
}

// Dot product with four partial sums (taps are a multiple of 4): lets the compiler pipeline it.
inline float dot (const float* kernel, const float* samples, int taps) noexcept
{
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
    for (int k = 0; k < taps; k += 4)
    {
        s0 += kernel[k] * samples[k];
        s1 += kernel[k + 1] * samples[k + 1];
        s2 += kernel[k + 2] * samples[k + 2];
        s3 += kernel[k + 3] * samples[k + 3];
    }
    return (s0 + s1) + (s2 + s3);
}

// Format-specific channel readers for one templated sample-fetch across all MEM-02 storage formats.
struct Float32Channel
{
    const float* zero = nullptr; // points to sample 0 (valid: [-samplePadding, length + samplePadding))

    explicit Float32Channel (const MicAudio& mic, int ch) noexcept
        : zero (mic.channelFloat (ch))
    {
    }
    inline float at (juce::int64 index) const noexcept { return zero[index]; }
    inline float dotProduct (const float* kernel, juce::int64 first, int taps) const noexcept
    {
        return dot (kernel, zero + first, taps);
    }
};

struct Int24Channel
{
    const std::uint8_t* base = nullptr; // points to sample -samplePadding

    explicit Int24Channel (const MicAudio& mic, int ch) noexcept
        : base (mic.channelBytes (ch))
    {
    }
    inline float at (juce::int64 index) const noexcept
    {
        const auto* p = base + static_cast<size_t> (index + samplePadding) * 3;
        const std::int32_t raw = static_cast<std::int32_t> (
            static_cast<std::uint32_t> (p[0]) | (static_cast<std::uint32_t> (p[1]) << 8) |
            (static_cast<std::uint32_t> (p[2]) << 16) | ((p[2] & 0x80u) != 0 ? 0xff000000u : 0u));
        return static_cast<float> (raw) * (1.0f / 8388608.0f);
    }
    inline float dotProduct (const float* kernel, juce::int64 first, int taps) const noexcept
    {
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (int k = 0; k < taps; k += 4)
        {
            s0 += kernel[k] * at (first + k);
            s1 += kernel[k + 1] * at (first + k + 1);
            s2 += kernel[k + 2] * at (first + k + 2);
            s3 += kernel[k + 3] * at (first + k + 3);
        }
        return (s0 + s1) + (s2 + s3);
    }
};

struct Int16Channel
{
    const std::int16_t* zero = nullptr; // points to sample 0

    explicit Int16Channel (const MicAudio& mic, int ch) noexcept
        : zero (reinterpret_cast<const std::int16_t*> (mic.channelBytes (ch)) + samplePadding)
    {
    }
    inline float at (juce::int64 index) const noexcept { return static_cast<float> (zero[index]) * (1.0f / 32768.0f); }
    inline float dotProduct (const float* kernel, juce::int64 first, int taps) const noexcept
    {
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (int k = 0; k < taps; k += 4)
        {
            s0 += kernel[k] * static_cast<float> (zero[first + k]);
            s1 += kernel[k + 1] * static_cast<float> (zero[first + k + 1]);
            s2 += kernel[k + 2] * static_cast<float> (zero[first + k + 2]);
            s3 += kernel[k + 3] * static_cast<float> (zero[first + k + 3]);
        }
        return ((s0 + s1) + (s2 + s3)) * (1.0f / 32768.0f);
    }
};

template <typename Channel>
inline float safeAt (const Channel& ch, juce::int64 index, juce::int64 length) noexcept
{
    return (index >= -samplePadding && index < length + samplePadding) ? ch.at (index) : 0.0f;
}

template <typename Channel>
void renderMicWithReader (const MicAudio& mic, double origin, juce::int64 firstIndex, double increment, int numSamples,
                          const float* gain, float* outL, float* outR, InterpolationQuality quality,
                          bool direct) noexcept
{
    const auto length = mic.length;
    const auto stereo = mic.numChannels() > 1;
    const Channel left (mic, 0);
    const Channel right (mic, stereo ? 1 : 0);

    if (direct)
    {
        // Integer positions at unity speed: a plain, bit-exact copy (T-NULL-1).
        const auto start = static_cast<juce::int64> (origin) + firstIndex;
        for (int i = 0; i < numSamples; ++i)
        {
            const auto index = start + i;
            const auto l = safeAt (left, index, length);
            const auto r = stereo ? safeAt (right, index, length) : l;
            outL[i] += l * gain[i];
            if (stereo)
                outR[i] += r * gain[i];
        }
        return;
    }

    if (quality == InterpolationQuality::eco)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            const auto pos = origin + static_cast<double> (firstIndex + i) * increment;
            const auto i0 = static_cast<juce::int64> (std::floor (pos));
            const auto t = static_cast<float> (pos - static_cast<double> (i0));
            const auto l = hermite (safeAt (left, i0 - 1, length), safeAt (left, i0, length),
                                    safeAt (left, i0 + 1, length), safeAt (left, i0 + 2, length), t);
            const auto r = stereo ? hermite (safeAt (right, i0 - 1, length), safeAt (right, i0, length),
                                             safeAt (right, i0 + 1, length), safeAt (right, i0 + 2, length), t)
                                  : l;
            outL[i] += l * gain[i];
            if (stereo)
                outR[i] += r * gain[i];
        }
        return;
    }

    const auto& table = SincTable::forTaps (tapsFor (quality));
    const auto taps = table.getTaps();
    const auto half = taps / 2;
    const auto cutoff = SincTable::cutoffIndexFor (increment);
    std::array<float, 64> kernel {};

    auto kernelFor = [&] (double fraction)
    {
        const auto phasePosition = fraction * SincTable::numPhases;
        const auto phase = std::min (static_cast<int> (phasePosition), SincTable::numPhases - 1);
        const auto mix = static_cast<float> (phasePosition - phase);
        const float* a = table.row (cutoff, phase);
        const float* b = table.row (cutoff, phase + 1);
        for (int k = 0; k < taps; ++k)
            kernel[static_cast<size_t> (k)] = a[k] + mix * (b[k] - a[k]);
    };

    auto addSample = [&] (int i, juce::int64 first)
    {
        if (first + taps <= -samplePadding || first >= length + samplePadding)
            return; // entirely outside the sample: silence

        if (first >= -samplePadding && first + taps <= length + samplePadding)
        {
            const auto l = left.dotProduct (kernel.data(), first, taps);
            const auto r = stereo ? right.dotProduct (kernel.data(), first, taps) : l;
            outL[i] += l * gain[i];
            if (stereo)
                outR[i] += r * gain[i];
            return;
        }

        float l = 0.0f, r = 0.0f;
        for (int k = 0; k < taps; ++k)
        {
            l += kernel[static_cast<size_t> (k)] * safeAt (left, first + k, length);
            if (stereo)
                r += kernel[static_cast<size_t> (k)] * safeAt (right, first + k, length);
        }
        outL[i] += l * gain[i];
        if (stereo)
            outR[i] += r * gain[i];
    };

    if (juce::exactlyEqual (increment, 1.0))
    {
        const auto whole = std::floor (origin);
        kernelFor (origin - whole);
        const auto first = static_cast<juce::int64> (whole) + firstIndex - half + 1;
        for (int i = 0; i < numSamples; ++i)
            addSample (i, first + i);
        return;
    }

    for (int i = 0; i < numSamples; ++i)
    {
        const auto pos = origin + static_cast<double> (firstIndex + i) * increment;
        const auto i0 = static_cast<juce::int64> (std::floor (pos));
        const auto first = i0 - half + 1;
        if (first + taps <= -samplePadding || first >= length + samplePadding)
            continue;

        const auto fraction = pos - static_cast<double> (i0);
        if (first >= -samplePadding && first + taps <= length + samplePadding)
        {
            const auto phasePosition = fraction * SincTable::numPhases;
            const auto phase = std::min (static_cast<int> (phasePosition), SincTable::numPhases - 1);
            const auto mix = static_cast<float> (phasePosition - phase);
            const float* a = table.row (cutoff, phase);
            const float* b = table.row (cutoff, phase + 1);

            const auto la = left.dotProduct (a, first, taps);
            const auto l = la + mix * (left.dotProduct (b, first, taps) - la);
            auto r = l;
            if (stereo)
            {
                const auto ra = right.dotProduct (a, first, taps);
                r = ra + mix * (right.dotProduct (b, first, taps) - ra);
            }
            outL[i] += l * gain[i];
            if (stereo)
                outR[i] += r * gain[i];
            continue;
        }

        kernelFor (fraction);
        addSample (i, first);
    }
}
} // namespace

SincTable::SincTable (int numTaps)
    : taps (numTaps)
{
    coefficients.resize (static_cast<size_t> (numCutoffs) * (numPhases + 1) * static_cast<size_t> (taps));
    const auto half = taps / 2;
    constexpr double beta = 9.0; // SPEC ENG-09 (beta ~ 9)
    const auto norm = besselI0 (beta);

    for (int c = 0; c < numCutoffs; ++c)
    {
        // Unity/down-pitch keeps 0.95 * Nyquist; pitched-up/downsampling tables pull cutoff to 0.88 so 32-tap High
        // quality stays below -90 dBFS aliasing at +12 st (T-SR-1).
        const auto cutoff = (c == 0 ? 0.95 : 0.88) * std::pow (2.0, -c / 4.0);
        for (int p = 0; p <= numPhases; ++p)
        {
            const auto frac = static_cast<double> (p) / numPhases;
            auto* r = const_cast<float*> (row (c, p));
            double sum = 0.0;
            std::vector<double> values (static_cast<size_t> (taps));
            for (int k = 0; k < taps; ++k)
            {
                const auto x = static_cast<double> (k - half + 1) - frac; // tap position relative to the read point
                const auto ratio = x / static_cast<double> (half);
                const auto window =
                    std::abs (ratio) < 1.0 ? besselI0 (beta * std::sqrt (1.0 - ratio * ratio)) / norm : 0.0;
                const auto arg = std::numbers::pi * cutoff * x;
                const auto sinc = std::abs (arg) < 1.0e-12 ? 1.0 : std::sin (arg) / arg;
                values[static_cast<size_t> (k)] = cutoff * sinc * window;
                sum += values[static_cast<size_t> (k)];
            }
            for (int k = 0; k < taps; ++k)
                r[k] = static_cast<float> (values[static_cast<size_t> (k)] / sum); // unity gain at DC
        }
    }
}

void SincTable::prepareAll()
{
    std::call_once (tablesBuilt, buildTables);
}

const SincTable& SincTable::forTaps (int numTaps)
{
    std::call_once (tablesBuilt, buildTables);
    return *tables[numTaps >= 64 ? 2 : (numTaps >= 32 ? 1 : 0)];
}

int SincTable::cutoffIndexFor (double increment) noexcept
{
    if (increment <= 1.0)
        return 0;
    return std::clamp (static_cast<int> (std::ceil (4.0 * std::log2 (increment) - 1.0e-9)), 0, numCutoffs - 1);
}

int tapsFor (InterpolationQuality quality) noexcept
{
    switch (quality)
    {
        case InterpolationQuality::eco:
            return 4;
        case InterpolationQuality::standard:
            return 16;
        case InterpolationQuality::high:
            return 32;
        case InterpolationQuality::ultra:
            return 64;
    }
    return 16;
}

void renderMic (const MicAudio& mic, double origin, juce::int64 firstIndex, double increment, int numSamples,
                const float* gain, float* outL, float* outR, InterpolationQuality quality, bool direct) noexcept
{
    if (! mic.present || mic.numChannels() <= 0 || numSamples <= 0)
        return;

    switch (mic.format)
    {
        case StorageFormat::float32:
            renderMicWithReader<Float32Channel> (mic, origin, firstIndex, increment, numSamples, gain, outL, outR,
                                                 quality, direct);
            return;
        case StorageFormat::int24:
            renderMicWithReader<Int24Channel> (mic, origin, firstIndex, increment, numSamples, gain, outL, outR,
                                               quality, direct);
            return;
        case StorageFormat::int16:
            renderMicWithReader<Int16Channel> (mic, origin, firstIndex, increment, numSamples, gain, outL, outR,
                                               quality, direct);
            return;
    }
}
} // namespace drumblend::engine
