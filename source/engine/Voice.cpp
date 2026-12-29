#include "engine/Voice.h"

#include <cmath>

namespace drumblend::engine
{
namespace
{
constexpr float silenceLevel = 1.0e-4f; // -80 dB: end of decay and release (ENG-13)

float coefficientFor (double seconds, double sampleRate) noexcept
{
    const auto samples = std::max (1.0, seconds * sampleRate);
    return static_cast<float> (std::exp (std::log (static_cast<double> (silenceLevel)) / samples));
}
} // namespace

void Voice::start (const VoiceStart& p) noexcept
{
    active = true;
    sound = p.sound;
    hit = p.hit;
    pad = p.pad;
    layer = p.layer;
    note = p.note;
    gated = p.gated;
    direct = p.direct;
    increment = p.increment;
    base = p.base;
    origin = p.origin;
    micGain = p.gain;
    slot = p.slot;
    count = 0;
    age = p.age;

    loudestGain = 0.0f;
    for (const auto g : micGain)
        loudestGain = std::max (loudestGain, std::abs (g));

    fading = false;
    fadeGain = 1.0f;
    fadeStep = 0.0f;
    gainsFrozen = false;

    const auto attackSamples = p.attackMs * 0.001 * p.sampleRate;
    if (attackSamples >= 1.0)
    {
        stage = Stage::attack;
        level = 0.0f;
        attackStep = static_cast<float> (1.0 / attackSamples);
    }
    else
    {
        stage = Stage::hold;
        level = 1.0f;
    }
    holdRemaining = static_cast<juce::int64> (std::max (0.0, p.holdMs * 0.001 * p.sampleRate));
    decayEnabled = p.decaySeconds > 0.0f;
    decayCoefficient = decayEnabled ? coefficientFor (p.decaySeconds, p.sampleRate) : 1.0f;
    releaseCoefficient = coefficientFor (std::max (0.001f, p.releaseMs) * 0.001, p.sampleRate);

    sound->activeVoices.fetch_add (1, std::memory_order_relaxed);
}

void Voice::freezeGains (const std::array<GainRamp, 8>& ramps) noexcept
{
    if (gainsFrozen)
        return;
    for (size_t s = 0; s < frozenGains.size(); ++s)
        frozenGains[s].snap (ramps[s].valueAt (ramps[s].elapsed));
    gainsFrozen = true;
}

void Voice::release() noexcept
{
    if (active && stage != Stage::release)
        stage = Stage::release;
}

void Voice::fadeOut (int numSamples) noexcept
{
    if (! active)
        return;
    const auto step = 1.0f / static_cast<float> (std::max (1, numSamples));
    // A second, faster fade may shorten a running one, never lengthen it.
    if (! fading || step > fadeStep)
    {
        fading = true;
        fadeStep = step;
    }
}

void Voice::kill() noexcept
{
    if (active)
        finish();
}

void Voice::finish() noexcept
{
    active = false;
    if (sound != nullptr)
        sound->activeVoices.fetch_sub (1, std::memory_order_relaxed);
    sound = nullptr;
    hit = nullptr;
}

bool Voice::renderEnvelope (float* envelope, int numSamples) noexcept
{
    const auto hitLength = static_cast<double> (hit->length);
    const auto endFade = static_cast<double> (hit->endFade);

    for (int i = 0; i < numSamples; ++i)
    {
        switch (stage)
        {
            case Stage::attack:
                level += attackStep;
                if (level >= 1.0f)
                {
                    level = 1.0f;
                    stage = Stage::hold;
                }
                break;
            case Stage::hold:
                if (holdRemaining > 0)
                    --holdRemaining;
                else
                    stage = decayEnabled ? Stage::decay : Stage::sustain;
                break;
            case Stage::decay:
                level *= decayCoefficient;
                break;
            case Stage::sustain:
                break;
            case Stage::release:
                level *= releaseCoefficient;
                break;
        }

        if (fading)
            fadeGain = std::max (0.0f, fadeGain - fadeStep);

        float positional = 1.0f;
        if (endFade > 0.0)
        {
            // Fade at the end of a cut-off hit (QA-09), on the shared position: identical for every mic.
            const auto position = base + static_cast<double> (count + i) * increment;
            positional = static_cast<float> (std::clamp ((hitLength - position) / endFade, 0.0, 1.0));
        }

        envelope[i] = level * fadeGain * positional;

        const bool silent = (fading && fadeGain <= 0.0f) ||
                            ((stage == Stage::decay || stage == Stage::release) && level < silenceLevel);
        if (silent)
        {
            for (int j = i + 1; j < numSamples; ++j)
                envelope[j] = 0.0f;
            return false;
        }
    }
    return true;
}

void Voice::render (PadSums& out, int numSamples, const SlotGains& slots, InterpolationQuality quality, float* envelope,
                    float* gain) noexcept
{
    if (! active)
        return;

    const auto keepGoing = renderEnvelope (envelope, numSamples);

    for (int m = 0; m < maxMicsPerSound; ++m)
    {
        const auto s = slot[static_cast<size_t> (m)];
        const auto& mic = hit->mics[static_cast<size_t> (m)];
        if (s < 0 || ! mic.present)
            continue;

        const auto constant = micGain[static_cast<size_t> (m)];
        const auto& ramp = *slots.ramp[static_cast<size_t> (s)];
        const auto& mute = *slots.mute[static_cast<size_t> (s)];
        const auto settled = ramp.elapsed >= ramp.length && mute.elapsed >= mute.length;
        if (settled && (juce::exactlyEqual (ramp.target, 0.0) || juce::exactlyEqual (mute.target, 0.0)))
            continue;

        if (settled)
        {
            const auto value = static_cast<float> (ramp.target) * static_cast<float> (mute.target);
            for (int i = 0; i < numSamples; ++i)
                gain[i] = envelope[i] * constant * value;
        }
        else
            for (int i = 0; i < numSamples; ++i)
                gain[i] = envelope[i] * constant * static_cast<float> (ramp.valueAt (ramp.elapsed + i + 1)) *
                          static_cast<float> (mute.valueAt (mute.elapsed + i + 1));

        if (mic.numChannels() > 1)
        {
            renderMic (mic, origin[static_cast<size_t> (m)], count, increment, numSamples, gain, out.left, out.right,
                       quality, direct);
            out.hasStereo = true;
        }
        else
        {
            renderMic (mic, origin[static_cast<size_t> (m)], count, increment, numSamples, gain, out.mono, nullptr,
                       quality, direct);
            out.hasMono = true;
        }
    }

    count += numSamples;

    // ENG-07: the voice ends with the envelope or when every mic stream has passed its end.
    const auto position = base + static_cast<double> (count) * increment;
    double furthestEnd = 0.0;
    for (int m = 0; m < maxMicsPerSound; ++m)
        if (hit->mics[static_cast<size_t> (m)].present)
            furthestEnd = std::max (furthestEnd, static_cast<double> (hit->mics[static_cast<size_t> (m)].length) +
                                                     samplePadding + (base - origin[static_cast<size_t> (m)]));

    if (! keepGoing || position > furthestEnd)
        finish();
}
} // namespace drumblend::engine
