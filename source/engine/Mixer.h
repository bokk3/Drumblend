#pragma once

#include "engine/EngineTypes.h"

#include <array>
#include <cstdint>

// Mixer maths of the pad channels, mic VCAs and outputs (SPEC §11). Pure functions, shared by the engine and tests.
namespace drumblend::engine
{
inline constexpr int numOutputBuses = 16; // Main + Aux 2..16 (MXR-09)
inline constexpr int numMicSlots = 8;

// Pan law for mono content: level of a centred source (MXR-02). Per machine (§13.4), default -3 dB.
enum class PanLaw : std::uint8_t
{
    zeroDb,
    minus3Db,
    minus4_5Db,
    minus6Db
};

struct StereoGains
{
    float left = 1.0f;
    float right = 1.0f;
};

// pan in -1 (L) ... +1 (R). Hard left is always (1, 0); the centre is the law's level on both sides (D-0032).
StereoGains panGains (float pan, PanLaw law) noexcept;

// Balance for stereo content (MXR-03): centre = unity, the opposite side drops with a cosine.
StereoGains balanceGains (float pan) noexcept;

// Mute/solo state of the whole mixer, one bit per pad and per kit mic slot.
struct MuteSolo
{
    std::uint16_t padMute = 0;
    std::uint16_t padSolo = 0;
    std::uint8_t micMute = 0;
    std::uint8_t micSolo = 0;
};

// MXR-07: cell (pad, mic slot) plays iff
// !padMute(p) && !micMute(m) && (noPadSolo || padSolo(p)) && (noMicSolo || micSolo(m)).
bool isAudible (const MuteSolo& state, int pad, int slot) noexcept;
} // namespace drumblend::engine
