#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestSupport.h"
#include "dsp/AnalysisDsp.h"
#include "dsp/LagEstimator.h"
#include "dsp/OfflineResampler.h"
#include "import/DemoLibrary.h"

#include <numbers>

using namespace drumblend;

namespace
{
juce::AudioBuffer<float> sine (double frequency, float amplitude, double sampleRate, int length)
{
    juce::AudioBuffer<float> buffer (1, length);
    for (int i = 0; i < length; ++i)
        buffer.setSample (
            0, i, amplitude * static_cast<float> (std::sin (2.0 * std::numbers::pi * frequency * i / sampleRate)));
    return buffer;
}

std::vector<float> bandLimited (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    auto mono = dsp::monoSegment (audio, 0, audio.getNumSamples());
    dsp::filtfilt (dsp::lagBandPass (sampleRate), mono);
    return mono;
}
} // namespace

TEST_CASE ("K-weighted loudness of a 1 kHz sine matches BS.1770", "[dsp]")
{
    // A full-scale 1 kHz sine reads -3.01 LUFS; -20 dB amplitude reads -23.01 LUFS.
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        const auto tone = sine (1000.0, 0.1f, rate, static_cast<int> (rate));
        const auto loudness =
            dsp::kWeightedLoudness (tone, rate, static_cast<juce::int64> (0.3 * rate), static_cast<int> (0.5 * rate));
        CHECK (loudness == Catch::Approx (-23.01f).margin (0.15f));
    }

    juce::AudioBuffer<float> silence (1, 48000);
    silence.clear();
    CHECK (juce::exactlyEqual (dsp::kWeightedLoudness (silence, 48000.0, 0, 24000), -120.0f));
}

TEST_CASE ("Onset detection finds the start of a hit", "[dsp]")
{
    importer::demo::Spec spec;
    const auto hit = importer::demo::renderHit (spec, 1, 2, 0, 0, 48000.0);
    const auto onset = dsp::detectOnset (hit, 48000.0);
    CHECK (onset >= 140);
    CHECK (onset <= 150); // 3 ms pre-roll = 144 samples
}

TEST_CASE ("Lag estimation is sub-sample accurate and detects polarity (SPEC 10.5)", "[dsp][lag]")
{
    importer::demo::Spec spec;
    spec.mics[1].delayMs = 0.0;
    spec.mics[1].lowpassHz = 0.0;
    const auto rate = 48000.0;

    for (const auto delay : { 0.0, 3.25, 7.5, -4.75, 20.16 })
    {
        const auto reference = importer::demo::renderHit (spec, 1, 2, 0, 0, rate);
        auto delayed = importer::demo::renderHit (spec, 1, 2, 0, 1, rate, delay);
        const auto ref = bandLimited (reference, rate);
        const auto sig = bandLimited (delayed, rate);

        const auto estimate = dsp::estimateLag (ref, sig, 100, 1600, 240);
        REQUIRE (estimate.valid);
        CHECK (estimate.lag == Catch::Approx (delay).margin (0.02));
        CHECK (estimate.polarity == 1);
        CHECK (estimate.confidence > 0.95f);

        delayed.applyGain (-1.0f);
        const auto inverted = dsp::estimateLag (ref, bandLimited (delayed, rate), 100, 1600, 240);
        CHECK (inverted.polarity == -1);
        CHECK (inverted.lag == Catch::Approx (delay).margin (0.02));
    }
}

TEST_CASE ("Offline resampling keeps timing (zero group delay) and quality", "[dsp][resample]")
{
    importer::demo::Spec spec;
    const auto at96 = importer::demo::renderHit (spec, 1, 2, 0, 0, 96000.0);
    const auto at48 = importer::demo::renderHit (spec, 1, 2, 0, 0, 48000.0);
    const auto converted = dsp::resample (at96, 96000.0, 48000.0);

    CHECK (converted.getNumSamples() ==
           static_cast<int> (dsp::resampledLength (at96.getNumSamples(), 96000.0, 48000.0)));

    // Timing: no shift between the converted and the directly rendered version.
    const auto estimate =
        dsp::estimateLag (bandLimited (at48, 48000.0), bandLimited (converted, 48000.0), 100, 4000, 48);
    CHECK (estimate.lag == Catch::Approx (0.0).margin (0.02));

    // Quality: residual far below the signal.
    double signal = 0.0, error = 0.0;
    for (int i = 0; i < std::min (at48.getNumSamples(), converted.getNumSamples()) - 64; ++i)
    {
        const double a = at48.getSample (0, i), b = converted.getSample (0, i);
        signal += a * a;
        error += (a - b) * (a - b);
    }
    CHECK (10.0 * std::log10 (error / signal) < -60.0);

    // Upsampling too.
    const auto up = dsp::resample (at48, 48000.0, 96000.0);
    CHECK (dsp::estimateLag (bandLimited (at96, 96000.0), bandLimited (up, 96000.0), 200, 8000, 48).lag ==
           Catch::Approx (0.0).margin (0.02));
}
