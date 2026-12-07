#include "engine/Metering.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drumblend::engine
{
namespace
{
// Single writer (audio) and single reader (GUI): compare-and-swap loops never wait on a lock.
void storeMax (std::atomic<float>& target, float value) noexcept
{
    auto current = target.load (std::memory_order_relaxed);
    while (value > current && ! target.compare_exchange_weak (current, value, std::memory_order_relaxed))
    {
    }
}

void storeAdd (std::atomic<float>& target, float value) noexcept
{
    auto current = target.load (std::memory_order_relaxed);
    while (! target.compare_exchange_weak (current, current + value, std::memory_order_relaxed))
    {
    }
}

float toDb (double linear) noexcept
{
    return linear > 1.0e-5 ? std::max (MeterBallistics::floorDb, static_cast<float> (20.0 * std::log10 (linear)))
                           : MeterBallistics::floorDb;
}
} // namespace

void MeterTap::add (const float* left, const float* right, int numSamples) noexcept
{
    if (numSamples <= 0)
        return;

    float peakL = 0.0f, peakR = 0.0f, squaresL = 0.0f, squaresR = 0.0f, product = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const auto l = left[i];
        const auto r = right[i];
        peakL = std::max (peakL, std::abs (l));
        peakR = std::max (peakR, std::abs (r));
        squaresL += l * l;
        squaresR += r * r;
        product += l * r;
    }

    storeMax (peak[0], peakL);
    storeMax (peak[1], peakR);
    storeAdd (sumSquares[0], squaresL);
    storeAdd (sumSquares[1], squaresR);
    storeAdd (sumProduct, product);
    samples.fetch_add (numSamples, std::memory_order_relaxed);
    if (peakL > 1.0f || peakR > 1.0f)
        clipped.store (true, std::memory_order_relaxed);
}

MeterReading MeterTap::take() noexcept
{
    MeterReading reading;
    for (size_t ch = 0; ch < 2; ++ch)
    {
        reading.peak[ch] = peak[ch].exchange (0.0f, std::memory_order_relaxed);
        reading.sumSquares[ch] = sumSquares[ch].exchange (0.0f, std::memory_order_relaxed);
    }
    reading.sumProduct = sumProduct.exchange (0.0f, std::memory_order_relaxed);
    reading.samples = samples.exchange (0, std::memory_order_relaxed);
    reading.clipped = clipped.exchange (false, std::memory_order_relaxed);
    return reading;
}

void MeterBallistics::reset() noexcept
{
    *this = MeterBallistics();
}

void MeterBallistics::update (const MeterReading& reading, double elapsedSeconds, double sampleRate) noexcept
{
    elapsedSeconds = std::max (0.0, elapsedSeconds);

    // Peak: instant attack, hold, then a constant fall in dB.
    for (size_t ch = 0; ch < 2; ++ch)
    {
        auto& hold = holdLeft[ch];
        if (hold >= elapsedSeconds)
            hold -= elapsedSeconds;
        else
        {
            peakDb[ch] = std::max (floorDb, peakDb[ch] - fallDbPerSecond * static_cast<float> (elapsedSeconds - hold));
            hold = 0.0;
        }

        const auto incoming = toDb (reading.peak[ch]);
        if (incoming > floorDb && incoming >= peakDb[ch])
        {
            peakDb[ch] = incoming;
            hold = holdSeconds;
        }
    }

    clip = clip || reading.clipped;

    // RMS and correlation over the last 300 ms of audio (by sample count, so the GUI frame rate does not matter).
    // A channel that rendered nothing (no voices) counts as silence for the elapsed time, so its RMS falls.
    const auto frameSamples = reading.samples > 0 ? static_cast<long long> (reading.samples)
                                                  : static_cast<long long> (elapsedSeconds * sampleRate);
    if (frameSamples > 0)
    {
        if (numFrames == maxFrames)
        {
            const auto& oldest = frames[static_cast<size_t> (firstFrame)];
            total.sumL -= oldest.sumL;
            total.sumR -= oldest.sumR;
            total.sumLR -= oldest.sumLR;
            total.samples -= oldest.samples;
            firstFrame = (firstFrame + 1) % maxFrames;
            --numFrames;
        }
        const Frame frame { reading.sumSquares[0], reading.sumSquares[1], reading.sumProduct, frameSamples };
        frames[static_cast<size_t> ((firstFrame + numFrames) % maxFrames)] = frame;
        ++numFrames;
        total.sumL += frame.sumL;
        total.sumR += frame.sumR;
        total.sumLR += frame.sumLR;
        total.samples += frame.samples;

        const auto window = static_cast<long long> (rmsWindowSeconds * sampleRate);
        while (numFrames > 1 && total.samples - frames[static_cast<size_t> (firstFrame)].samples >= window)
        {
            const auto& oldest = frames[static_cast<size_t> (firstFrame)];
            total.sumL -= oldest.sumL;
            total.sumR -= oldest.sumR;
            total.sumLR -= oldest.sumLR;
            total.samples -= oldest.samples;
            firstFrame = (firstFrame + 1) % maxFrames;
            --numFrames;
        }
    }

    if (total.samples > 0)
    {
        const auto n = static_cast<double> (total.samples);
        const auto sumL = std::max (0.0, total.sumL);
        const auto sumR = std::max (0.0, total.sumR);
        rmsDb[0] = toDb (std::sqrt (sumL / n));
        rmsDb[1] = toDb (std::sqrt (sumR / n));
        const auto denominator = std::sqrt (sumL * sumR);
        correlation =
            denominator > 1.0e-12 ? static_cast<float> (std::clamp (total.sumLR / denominator, -1.0, 1.0)) : 0.0f;
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// K-weighting for any sample rate: the BS.1770 pre-filter (high shelf) and RLB filter (high pass), designed from their
// analogue prototypes. At 48 kHz they match the coefficients printed in BS.1770.

void LoudnessTap::prepare (double sampleRate) noexcept
{
    {
        constexpr double f0 = 1681.974450955533, gainDb = 3.999843853973347, q = 0.7071752369554196;
        const auto k = std::tan (std::numbers::pi * f0 / sampleRate);
        const auto vh = std::pow (10.0, gainDb / 20.0);
        const auto vb = std::pow (vh, 0.4996667741545416);
        const auto a0 = 1.0 + k / q + k * k;
        shelf = { (vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
                  2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    {
        constexpr double f0 = 38.13547087602444, q = 0.5003270373238773;
        const auto k = std::tan (std::numbers::pi * f0 / sampleRate);
        const auto a0 = 1.0 + k / q + k * k;
        highPass = { 1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0 };
    }
    reset();
}

void LoudnessTap::reset() noexcept
{
    state = {};
}

double LoudnessTap::run (const Biquad& f, State& s, double x) noexcept
{
    const auto y = f.b0 * x + f.b1 * s.x1 + f.b2 * s.x2 - f.a1 * s.y1 - f.a2 * s.y2;
    s.x2 = s.x1;
    s.x1 = x;
    s.y2 = s.y1;
    s.y1 = y;
    return y;
}

void LoudnessTap::add (const float* left, const float* right, int numSamples) noexcept
{
    if (numSamples <= 0)
        return;
    double sum = 0.0;
    const float* channels[] { left, right };
    for (size_t c = 0; c < 2; ++c)
    {
        auto& st = state[c];
        for (int i = 0; i < numSamples; ++i)
        {
            const auto y = run (highPass, st[1], run (shelf, st[0], static_cast<double> (channels[c][i])));
            sum += y * y;
        }
        // Denormal guard for long silences.
        for (auto& s : st)
            if (std::abs (s.y1) < 1.0e-20 && std::abs (s.y2) < 1.0e-20)
                s = {};
    }

    auto current = sumSquares.load (std::memory_order_relaxed);
    while (! sumSquares.compare_exchange_weak (current, current + static_cast<float> (sum), std::memory_order_relaxed))
    {
    }
    samples.fetch_add (numSamples, std::memory_order_relaxed);
}

LoudnessTap::Reading LoudnessTap::take() noexcept
{
    Reading r;
    r.samples = samples.exchange (0, std::memory_order_relaxed);
    r.sumSquares = static_cast<double> (sumSquares.exchange (0.0f, std::memory_order_relaxed));
    return r;
}

void LoudnessMeter::reset() noexcept
{
    firstFrame = numFrames = 0;
    total = {};
    lufs = floorLufs;
}

void LoudnessMeter::update (const LoudnessTap::Reading& reading, double elapsedSeconds, double sampleRate) noexcept
{
    // A frame without audio (transport stopped, plug-in bypassed) counts as silence for its duration.
    Frame frame { reading.sumSquares, reading.samples };
    if (frame.samples == 0)
        frame.samples = static_cast<long long> (std::max (0.0, elapsedSeconds) * sampleRate);
    if (frame.samples == 0)
        return;

    if (numFrames == maxFrames)
    {
        const auto& oldest = frames[static_cast<size_t> (firstFrame)];
        total.sum -= oldest.sum;
        total.samples -= oldest.samples;
        firstFrame = (firstFrame + 1) % maxFrames;
        --numFrames;
    }
    frames[static_cast<size_t> ((firstFrame + numFrames) % maxFrames)] = frame;
    ++numFrames;
    total.sum += frame.sum;
    total.samples += frame.samples;

    const auto window = static_cast<long long> (windowSeconds * sampleRate);
    while (numFrames > 1 && total.samples - frames[static_cast<size_t> (firstFrame)].samples >= window)
    {
        const auto& oldest = frames[static_cast<size_t> (firstFrame)];
        total.sum -= oldest.sum;
        total.samples -= oldest.samples;
        firstFrame = (firstFrame + 1) % maxFrames;
        --numFrames;
    }

    const auto meanSquare = total.samples > 0 ? std::max (0.0, total.sum) / static_cast<double> (total.samples) : 0.0;
    lufs = meanSquare > 1.0e-10 ? static_cast<float> (-0.691 + 10.0 * std::log10 (meanSquare)) : floorLufs;
}
} // namespace drumblend::engine
