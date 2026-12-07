#include "engine/Mixer.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace drumblend::engine
{
namespace
{
constexpr float halfPi = 0.5f * std::numbers::pi_v<float>;

// cos/sin on a quarter turn, never below 0 (cos (pi/2) is -4e-8 in float).
float cosQ (float t) noexcept
{
    return std::max (0.0f, std::cos (t * halfPi));
}

float sinQ (float t) noexcept
{
    return std::max (0.0f, std::sin (t * halfPi));
}

// Sine/cosine "balance" curve: 1 on the near side, cos on the far side. Exact 1 at the centre and on the near side.
StereoGains sideCurve (float pan) noexcept
{
    pan = std::clamp (pan, -1.0f, 1.0f);
    if (pan > 0.0f)
        return { cosQ (pan), 1.0f };
    if (pan < 0.0f)
        return { 1.0f, cosQ (-pan) };
    return {};
}
} // namespace

StereoGains panGains (float pan, PanLaw law) noexcept
{
    pan = std::clamp (pan, -1.0f, 1.0f);
    const auto x = 0.5f * (pan + 1.0f); // 0 = hard left, 1 = hard right

    switch (law)
    {
        case PanLaw::zeroDb:
            return sideCurve (pan);
        case PanLaw::minus3Db:
            return { cosQ (x), sinQ (x) };
        case PanLaw::minus6Db:
            return { 1.0f - x, x };
        case PanLaw::minus4_5Db:
            // Geometric mean of the -3 dB and -6 dB laws.
            return { std::sqrt (cosQ (x) * (1.0f - x)), std::sqrt (sinQ (x) * x) };
    }
    return {};
}

StereoGains balanceGains (float pan) noexcept
{
    return sideCurve (pan);
}

bool isAudible (const MuteSolo& state, int pad, int slot) noexcept
{
    const auto padBit = static_cast<std::uint16_t> (1u << pad);
    const auto micBit = static_cast<std::uint8_t> (1u << slot);
    return (state.padMute & padBit) == 0 && (state.micMute & micBit) == 0 &&
           (state.padSolo == 0 || (state.padSolo & padBit) != 0) &&
           (state.micSolo == 0 || (state.micSolo & micBit) != 0);
}
} // namespace drumblend::engine
