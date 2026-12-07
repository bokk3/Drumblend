#pragma once

#include "engine/EngineTypes.h"

#include <array>

// Mic blend math (SPEC §9): blend modes, blend laws, Smart loudness compensation, and the Linked-mode edit rule.
// Everything here is real-time safe (no allocation, no locks) and works on sound mic indices.
namespace drumblend::engine
{
using MicArray = std::array<float, maxMicsPerSound>;

// Normalised covariance of the K-weighted, trimmed, polarity-corrected, aligned mic signals (LIB-06): 1 on the
// diagonal, correlation coefficients elsewhere. Row-major, maxMicsPerSound x maxMicsPerSound.
struct MicCovariance
{
    std::array<float, maxMicsPerSound * maxMicsPerSound> values {};
    bool valid = false;

    float at (int i, int j) const noexcept { return values[static_cast<size_t> (i * maxMicsPerSound + j)]; }
    void set (int i, int j, float value) noexcept { values[static_cast<size_t> (i * maxMicsPerSound + j)] = value; }

    static MicCovariance identity (int numMics) noexcept;
};

struct BlendInput
{
    BlendMode mode = BlendMode::linked;
    BlendLaw law = BlendLaw::smart;
    int numMics = 0; // sound mics; index = sound mic index
    MicArray raw {}; // raw weights 0..1 (MIX-03); mics without a kit slot must be 0 and `available` false
    std::array<bool, maxMicsPerSound> available {};
    MicArray sign {}; // user polarity per mic (+1 / -1), used by Smart (the covariance is measured without it)
    const MicCovariance* covariance = nullptr; // Smart only; nullptr or invalid = Compromise (§9.3 fallback)
};

struct BlendResult
{
    MicArray amplitude {}; // a_m, without polarity (§9.5 blendAmp x smartComp)
    float smartGain = 1.0f;
};

// Linked: effective weights w = r / sum(r) over the available mics (MIX-03), then the blend law (§9.3, §9.4).
// Free: every raw weight is an independent fader, -inf ... +6 dB (MIX-02), never compensated (MIX-08).
BlendResult computeBlend (const BlendInput& input) noexcept;

// Amplitude of one mic under a blend law, from its effective weight w (Smart's compensation is separate).
float lawAmplitude (BlendLaw law, float weight) noexcept;

// g(w) = clamp (sqrt (1 / (w' C w)), 0.5, 2) with the user polarity folded into C (MIX-06).
float smartGain (const MicArray& weights, const MicArray& sign, int numMics, const MicCovariance& covariance) noexcept;

// Free mode: raw weight -> gain, fader taper with 0 dB at 75 % and +6 dB at the top (Appendix A).
float freeModeGain (float raw) noexcept;

// MIX-05: the GUI drags mic `index` to share `target` (0..1). The other available mics keep their mutual ratio and
// share 1 - target; if they are all 0, they split it equally. Returns the new raw weights (they sum to 1).
MicArray setLinkedShare (const MicArray& raw, const std::array<bool, maxMicsPerSound>& available, int numMics,
                         int index, float target) noexcept;
} // namespace drumblend::engine
