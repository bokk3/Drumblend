#pragma once

#include <cstdint>

namespace drumblend::engine
{
inline constexpr int numPads = 16;
inline constexpr int maxMicsPerSound = 8;
inline constexpr int maxLayers = 32;
inline constexpr int maxNotesPerPad = 4;
inline constexpr int defaultMaxVoices = 128;
inline constexpr int overflowVoices = 32; // room for voices that are fading out after being stolen (ENG-16)
inline constexpr int samplePadding = 64;  // zeros before and after every sample buffer (>= max sinc half length)

enum class TriggerMode : std::uint8_t
{
    oneShot, // note-off ignored (ENG-14)
    gate     // note-off starts the release
};

enum class RoundRobinMode : std::uint8_t
{
    cycle,
    random, // no immediate repeat
    off     // always the first take
};

enum class AlignmentMode : std::uint8_t
{
    asRecorded, // PH-07
    library     // PH-08 (Custom = M3)
};

enum class InterpolationQuality : std::uint8_t
{
    eco,      // 4-point Hermite
    standard, // 16-tap sinc
    high,     // 32-tap sinc
    ultra     // 64-tap sinc (offline)
};
} // namespace drumblend::engine
