#pragma once

#include "engine/Interpolator.h"
#include "engine/SoundData.h"

#include <array>

// One playing hit: all mic streams of one hit group, sample-locked (SPEC P-1, ENG-04/05, PH-01).
namespace drumblend::engine
{
struct VoiceStart
{
    const SoundData* sound = nullptr;
    const HitAudio* hit = nullptr;
    int pad = -1;
    int layer = 0;
    int note = -1;
    double increment = 1.0;                        // source samples per output sample
    double base = 0.0;                             // source position of output sample 0 (start trim + pad start)
    std::array<double, maxMicsPerSound> origin {}; // base + per-mic offsets (corrections, alignment)
    std::array<float, maxMicsPerSound> gain {};    // velocity x layer x trim x library polarity x correction
    std::array<int, maxMicsPerSound> slot {};      // kit mic slot per sound mic (-1 = not routed)
    bool direct = false;                           // every position is an integer at unity speed
    bool gated = false;
    double sampleRate = 48000.0; // host rate
    float attackMs = 0.0f;
    float holdMs = 0.0f;
    float decaySeconds = -1.0f; // < 0 = off
    float releaseMs = 200.0f;
    std::uint64_t age = 0;
};

// Linear gain ramp (ENG-02). The value is always computed from the ramp's start and an integer sample count, so it
// is identical however the audio is split into blocks (T-BLOCK-1).
struct GainRamp
{
    double origin = 0.0;
    double target = 0.0;
    double step = 0.0;
    juce::int64 length = 0;
    juce::int64 elapsed = 0;

    double valueAt (juce::int64 sample) const noexcept
    {
        return sample >= length ? target : origin + step * static_cast<double> (sample);
    }

    void snap (double value) noexcept
    {
        origin = target = value;
        step = 0.0;
        length = elapsed = 0;
    }

    void setTarget (double value, juce::int64 rampSamples) noexcept
    {
        if (juce::exactlyEqual (value, target))
            return;
        origin = valueAt (elapsed);
        target = value;
        length = std::max<juce::int64> (1, rampSamples);
        step = (target - origin) / static_cast<double> (length);
        elapsed = 0;
    }
};

// Gains of every kit mic slot for the current block: the cell gain of the voice's (pad, layer) (ENG-02, 10 ms) and
// the pad's mute/solo gain (MXR-08, 5 ms).
struct SlotGains
{
    std::array<const GainRamp*, 8> ramp {};
    std::array<const GainRamp*, 8> mute {};
};

// The two sums of a pad channel (MXR-01): mono mics add into `mono`, stereo mics into `left`/`right`.
struct PadSums
{
    float* mono = nullptr;
    float* left = nullptr;
    float* right = nullptr;
    bool hasMono = false;
    bool hasStereo = false;
};

class Voice
{
public:
    bool isActive() const noexcept { return active; }
    bool isFading() const noexcept { return fading || stage == Stage::release; }
    bool isGated() const noexcept { return gated; }
    int getPad() const noexcept { return pad; }
    int getLayer() const noexcept { return layer; }
    int getNote() const noexcept { return note; }
    const SoundData* getSound() const noexcept { return sound; }
    bool isGainsFrozen() const noexcept { return gainsFrozen; }
    void freezeGains (const std::array<GainRamp, 8>& ramps) noexcept;
    const GainRamp& getFrozenGain (size_t slotIndex) const noexcept { return frozenGains[slotIndex]; }
    std::uint64_t getAge() const noexcept { return age; }
    float getFadeGain() const noexcept { return fadeGain; }
    float loudness() const noexcept { return level * fadeGain * loudestGain; }

    void start (const VoiceStart& parameters) noexcept;
    void release() noexcept;                // gate mode note-off
    void fadeOut (int numSamples) noexcept; // steal, choke, all sound off (ENG-18)
    void kill() noexcept;                   // immediate stop, only when no voice is free at all

    // Adds this voice to its pad's sums. envelope and gain are scratch buffers of at least numSamples.
    void render (PadSums& out, int numSamples, const SlotGains& slots, InterpolationQuality quality, float* envelope,
                 float* gain) noexcept;

private:
    enum class Stage
    {
        attack,
        hold,
        decay,
        sustain,
        release
    };

    void finish() noexcept;
    bool renderEnvelope (float* envelope, int numSamples) noexcept; // false when the voice ends in this block

    bool active = false;
    const SoundData* sound = nullptr;
    const HitAudio* hit = nullptr;
    int pad = -1;
    int layer = 0;
    int note = -1;
    bool gated = false;
    bool direct = false;
    double increment = 1.0;
    double base = 0.0;
    std::array<double, maxMicsPerSound> origin {};
    std::array<float, maxMicsPerSound> micGain {};
    std::array<int, maxMicsPerSound> slot {};
    float loudestGain = 0.0f;
    juce::int64 count = 0; // output samples rendered since note-on
    std::uint64_t age = 0;

    Stage stage = Stage::sustain;
    float level = 0.0f;
    float attackStep = 1.0f;
    juce::int64 holdRemaining = 0;
    float decayCoefficient = 1.0f;
    bool decayEnabled = false;
    float releaseCoefficient = 0.999f;

    bool fading = false;
    float fadeGain = 1.0f;
    float fadeStep = 0.0f;

    bool gainsFrozen = false;
    std::array<GainRamp, 8> frozenGains {};
};
} // namespace drumblend::engine
