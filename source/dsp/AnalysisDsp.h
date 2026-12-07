#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <vector>

// Offline analysis helpers used by the import (SPEC §6.9, §10.5). Not real-time code.
namespace drumblend::dsp
{
struct Biquad
{
    double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
};

Biquad makeHighPass (double sampleRate, double frequency, double q);
Biquad makeLowPass (double sampleRate, double frequency, double q);
Biquad makeHighShelf (double sampleRate, double frequency, double q, double gainDb);

void processCascade (const std::vector<Biquad>& cascade, float* data, int numSamples);
// Zero-phase filtering (forward + backward). Analysis only: never applied to playback audio (§10.5).
void filtfilt (const std::vector<Biquad>& cascade, std::vector<float>& data);

// ITU-R BS.1770 K-weighting (pre-filter shelf + RLB high-pass), designed for any sample rate.
std::vector<Biquad> kWeighting (double sampleRate);
// 80 Hz - 5 kHz band-pass used for inter-mic lag estimation (§10.5).
std::vector<Biquad> lagBandPass (double sampleRate);

// Mono mix of [start, start + length) of the buffer. Positions outside the buffer read as silence.
std::vector<float> monoSegment (const juce::AudioBuffer<float>& audio, juce::int64 start, int length);

// Ungated K-weighted loudness of [start, start + length) in LUFS (channel powers summed). Returns -120 for silence.
float kWeightedLoudness (const juce::AudioBuffer<float>& audio, double sampleRate, juce::int64 start, int length);

// First crossing of (peak - thresholdDb), refined back to the preceding zero crossing (max 5 ms). 0 for silence.
juce::int64 detectOnset (const juce::AudioBuffer<float>& audio, double sampleRate, float thresholdDb = 30.0f);

float gainToDb (float gain, float floorDb = -120.0f) noexcept;
float peakLevel (const juce::AudioBuffer<float>& audio, juce::int64 start = 0, juce::int64 length = -1);
} // namespace drumblend::dsp
