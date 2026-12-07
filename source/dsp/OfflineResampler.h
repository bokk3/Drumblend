#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

// High-quality offline sample-rate conversion for import consolidation (SPEC IMP-11).
// Kaiser-windowed sinc, symmetric (zero group delay): output sample n lies exactly at input time n * inRate / outRate,
// so onsets do not move and every mic of a hit group keeps its relative timing (PH-03).
namespace drumblend::dsp
{
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& input, double inputRate, double outputRate,
                                   int halfTaps = 32);

juce::int64 resampledLength (juce::int64 inputLength, double inputRate, double outputRate) noexcept;
} // namespace drumblend::dsp
