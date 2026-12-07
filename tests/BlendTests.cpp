#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "engine/Blend.h"
#include "engine/Velocity.h"

#include <juce_core/juce_core.h>

#include <cmath>
#include <numbers>

using namespace drumblend::engine;
using Catch::Approx;

namespace
{
BlendInput linked (std::initializer_list<float> raw, BlendLaw law, const MicCovariance* covariance = nullptr)
{
    BlendInput input;
    input.mode = BlendMode::linked;
    input.law = law;
    input.covariance = covariance;
    for (const auto r : raw)
    {
        input.raw[static_cast<size_t> (input.numMics)] = r;
        input.available[static_cast<size_t> (input.numMics)] = true;
        input.sign[static_cast<size_t> (input.numMics)] = 1.0f;
        ++input.numMics;
    }
    return input;
}

MicCovariance covariance2 (float r)
{
    auto c = MicCovariance::identity (2);
    c.set (0, 1, r);
    c.set (1, 0, r);
    return c;
}
} // namespace

TEST_CASE ("Linked mode normalises raw weights over the available mics (MIX-03)", "[blend]")
{
    const auto a = computeBlend (linked ({ 0.2f, 0.2f }, BlendLaw::linear));
    CHECK (a.amplitude[0] == Approx (0.5f));
    CHECK (a.amplitude[1] == Approx (0.5f));

    auto input = linked ({ 0.3f, 0.9f, 0.3f }, BlendLaw::linear);
    input.available[1] = false; // mic without a kit slot: ignored
    const auto b = computeBlend (input);
    CHECK (b.amplitude[0] == Approx (0.5f));
    CHECK (juce::exactlyEqual (b.amplitude[1], 0.0f));
    CHECK (b.amplitude[2] == Approx (0.5f));

    const auto silent = computeBlend (linked ({ 0.0f, 0.0f }, BlendLaw::smart));
    CHECK (juce::exactlyEqual (silent.amplitude[0] + silent.amplitude[1], 0.0f));

    // 100 % of one mic is exactly unity under every law (T-NULL-1 stays bit-exact).
    const auto identity = MicCovariance::identity (2);
    for (const auto law : { BlendLaw::linear, BlendLaw::equalPower, BlendLaw::compromise, BlendLaw::smart })
    {
        const auto single = computeBlend (linked ({ 0.7f, 0.0f }, law, &identity));
        CHECK (juce::exactlyEqual (single.amplitude[0], 1.0f));
    }
}

TEST_CASE ("Blend laws (SPEC 9.3)", "[blend]")
{
    CHECK (lawAmplitude (BlendLaw::linear, 0.25f) == Approx (0.25f));
    CHECK (lawAmplitude (BlendLaw::equalPower, 0.25f) == Approx (0.5f));
    CHECK (lawAmplitude (BlendLaw::compromise, 0.25f) == Approx (std::pow (0.25f, 0.75f)));

    // Smart without covariance falls back to Compromise.
    const auto fallback = computeBlend (linked ({ 1.0f, 1.0f }, BlendLaw::smart));
    CHECK (fallback.amplitude[0] == Approx (std::pow (0.5f, 0.75f)));
    CHECK (juce::exactlyEqual (fallback.smartGain, 1.0f));
}

TEST_CASE ("Smart gain matches hand-computed values (SPEC 9.4)", "[blend]")
{
    const MicArray half { 0.5f, 0.5f };
    const MicArray plus { 1.0f, 1.0f, 1.0f };

    CHECK (smartGain (half, plus, 2, covariance2 (1.0f)) == Approx (1.0f));                     // coherent
    CHECK (smartGain (half, plus, 2, covariance2 (0.0f)) == Approx (std::sqrt (2.0f)));         // uncorrelated
    CHECK (smartGain (half, plus, 2, covariance2 (0.5f)) == Approx (1.0f / std::sqrt (0.75f))); // P = 0.75
    CHECK (smartGain ({ 0.75f, 0.25f }, plus, 2, covariance2 (0.0f)) == Approx (1.0f / std::sqrt (0.625f)));

    // A user polarity flip enters the covariance: r = 0.5 becomes -0.5, P = 0.25, g = 2 (the clamp).
    CHECK (smartGain (half, { 1.0f, -1.0f }, 2, covariance2 (0.5f)) == Approx (2.0f));
    // Anti-correlated mics cancel; the gain is clamped to +6 dB.
    CHECK (smartGain (half, plus, 2, covariance2 (-0.9f)) == Approx (2.0f));

    const MicArray thirds { 1.0f / 3.0f, 1.0f / 3.0f, 1.0f / 3.0f };
    CHECK (smartGain (thirds, plus, 3, MicCovariance::identity (3)) == Approx (std::sqrt (3.0f)));

    // Through computeBlend: a = w * g.
    const auto c = covariance2 (0.0f);
    const auto blend = computeBlend (linked ({ 1.0f, 1.0f }, BlendLaw::smart, &c));
    CHECK (blend.smartGain == Approx (std::sqrt (2.0f)));
    CHECK (blend.amplitude[0] == Approx (0.5f * std::sqrt (2.0f)));
}

TEST_CASE ("Free mode: independent faders, -inf ... +6 dB, no compensation (MIX-02, MIX-08)", "[blend]")
{
    CHECK (juce::exactlyEqual (freeModeGain (0.0f), 0.0f));
    CHECK (freeModeGain (0.75f) == Approx (1.0f));
    CHECK (freeModeGain (1.0f) == Approx (std::pow (10.0f, 6.0f / 20.0f)));

    auto input = linked ({ 0.75f, 0.75f }, BlendLaw::smart);
    input.mode = BlendMode::free;
    const auto blend = computeBlend (input);
    CHECK (blend.amplitude[0] == Approx (1.0f));
    CHECK (blend.amplitude[1] == Approx (1.0f));
    CHECK (juce::exactlyEqual (blend.smartGain, 1.0f));
}

TEST_CASE ("Linked drag keeps the other mics' ratio (MIX-05)", "[blend]")
{
    const std::array<bool, maxMicsPerSound> all { true, true, true };
    const auto moved = setLinkedShare ({ 0.5f, 0.3f, 0.2f }, all, 3, 0, 0.6f);
    CHECK (moved[0] == Approx (0.6f));
    CHECK (moved[1] == Approx (0.24f));
    CHECK (moved[2] == Approx (0.16f));
    CHECK (moved[0] + moved[1] + moved[2] == Approx (1.0f));

    // Others all zero: they split the rest equally (the client's "50/50 ribbon + dynamic" from 100 % condenser).
    const auto split = setLinkedShare ({ 1.0f, 0.0f, 0.0f }, all, 3, 0, 0.0f);
    CHECK (juce::exactlyEqual (split[0], 0.0f));
    CHECK (split[1] == Approx (0.5f));
    CHECK (split[2] == Approx (0.5f));

    // A mic without a slot is never touched.
    const std::array<bool, maxMicsPerSound> partial { true, false, true };
    const auto skipped = setLinkedShare ({ 0.5f, 0.9f, 0.5f }, partial, 3, 2, 0.25f);
    CHECK (skipped[0] == Approx (0.75f));
    CHECK (juce::exactlyEqual (skipped[1], 0.0f));
    CHECK (skipped[2] == Approx (0.25f));
}

TEST_CASE ("Velocity layer crossfade uses equal-power gains around each boundary (VEL-13)", "[blend][velocity]")
{
    VelocitySettings settings;
    settings.intraLayerDb = 0.0f; // isolate the crossfade gains
    settings.crossfadeWidth = 16;
    const auto map = VelocityMap::build (settings, { { 1, 63 }, { 64, 127 } }, { 0.0f, 0.0f }, 0.0f);

    const auto low = map.map (40);
    CHECK (low.layer == 0);
    CHECK (low.layer2 == -1);
    CHECK (low.gain == Approx (1.0f));

    // Boundary 63.5 +- 8: inside, both layers play; at the boundary exactly cos = sin.
    for (const int v : { 56, 60, 63, 64, 67, 71 })
    {
        const auto r = map.map (v);
        INFO ("velocity " << v);
        CHECK (r.layer == 0);
        CHECK (r.layer2 == 1);
        CHECK (r.gain * r.gain + r.gain2 * r.gain2 == Approx (1.0f)); // equal power
        const auto x = (static_cast<float> (v) - 55.5f) / 16.0f;
        CHECK (r.gain2 == Approx (std::sin (0.5f * std::numbers::pi_v<float> * x)));
    }

    const auto high = map.map (100);
    CHECK (high.layer == 1);
    CHECK (high.layer2 == -1);

    // Off by default, and never while a layer is locked.
    settings.crossfadeWidth = 0;
    CHECK (VelocityMap::build (settings, { { 1, 63 }, { 64, 127 } }, { 0.0f, 0.0f }, 0.0f).map (63).layer2 == -1);
    settings.crossfadeWidth = 16;
    settings.lockedLayer = 1;
    CHECK (VelocityMap::build (settings, { { 1, 63 }, { 64, 127 } }, { 0.0f, 0.0f }, 0.0f).map (63).layer2 == -1);
}
