#pragma once

#include <vector>

// Inter-mic lag and polarity estimation (SPEC §10.5). Analysis only.
namespace drumblend::dsp
{
struct LagEstimate
{
    double lag = 0.0;        // samples; positive = `signal` arrives later than `reference`
    int polarity = 1;        // sign of the correlation peak
    float confidence = 0.0f; // |normalised correlation| at the peak, 0..1
    bool atSearchLimit = false;
    bool valid = false;
};

// `reference` and `signal` share one time base (index 0 = same instant) and should be band-limited (lagBandPass).
// The correlation is evaluated over reference[windowStart, windowStart + windowLength) for lags within +-maxLag.
// The peak is refined to sub-sample precision by band-limited interpolation of the correlation sequence.
LagEstimate estimateLag (const std::vector<float>& reference, const std::vector<float>& signal, int windowStart,
                         int windowLength, int maxLag);

// Normalised correlation of a[n] and b[n + lag] over the window, at a fractional lag.
double correlationAtLag (const std::vector<float>& a, const std::vector<float>& b, int windowStart, int windowLength,
                         double lag);

// Interpolates an evenly spaced sequence (seq[i] = value at firstIndex + i) at a fractional position using a
// Hann-windowed sinc with +-16 taps. Positions outside the sequence read as zero.
double interpolateSequence (const std::vector<double>& seq, int firstIndex, double position);
} // namespace drumblend::dsp
