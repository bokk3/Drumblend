#pragma once

#include "engine/EngineTypes.h"
#include "engine/SoundData.h"

#include <vector>

// Sample interpolation for playback (SPEC ENG-09..12). One configuration per voice, shared by all its mics (PH-01).
namespace drumblend::engine
{
// Polyphase Kaiser-windowed sinc tables. The kernel is centred on the read position (zero group delay, ENG-10).
// For playback faster than the source (pitch up / downsampling) the cutoff drops in quarter-octave steps.
class SincTable
{
public:
    static constexpr int numPhases = 512;
    static constexpr int numCutoffs = 9; // 0.95 x 2^(-k/4), k = 0..8 (up to 2 octaves faster)

    // Builds the tables for 16/32/64 taps. Call from a non-audio thread (prepareToPlay) before rendering.
    static void prepareAll();
    static const SincTable& forTaps (int taps);

    static int cutoffIndexFor (double increment) noexcept;

    int getTaps() const noexcept { return taps; }
    const float* row (int cutoffIndex, int phase) const noexcept
    {
        return coefficients.data() +
               (static_cast<size_t> (cutoffIndex) * (numPhases + 1) + static_cast<size_t> (phase)) *
                   static_cast<size_t> (taps);
    }

    explicit SincTable (int numTaps);

private:
    int taps;
    std::vector<float> coefficients;
};

int tapsFor (InterpolationQuality quality) noexcept; // 4 for Hermite

// Adds gain[i] * mic(pos_i) to out (stereo mics: per channel; mono mics: outL only, outR unused), for i in
// [0, numSamples), where
// pos_i = origin + (firstIndex + i) * increment in source samples. Computing positions from an integer index keeps
// the result identical for any block size (T-BLOCK-1). Uses a plain copy when every position is an integer.
void renderMic (const MicAudio& mic, double origin, juce::int64 firstIndex, double increment, int numSamples,
                const float* gain, float* outL, float* outR, InterpolationQuality quality, bool direct) noexcept;
} // namespace drumblend::engine
