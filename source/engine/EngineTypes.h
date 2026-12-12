#pragma once

#include <cstddef>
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
    library,    // PH-08
    custom      // PH-09
};

enum class BlendMode : std::uint8_t
{
    linked, // MIX-01: shares sum to 100 %, loudness held by the blend law
    free    // MIX-02: independent mic faders
};

enum class BlendLaw : std::uint8_t
{
    linear,
    equalPower,
    compromise,
    smart // §9.4, default
};

enum class InterpolationQuality : std::uint8_t
{
    eco,      // 4-point Hermite
    standard, // 16-tap sinc
    high,     // 32-tap sinc
    ultra     // 64-tap sinc (offline)
};

// RAM sample storage format (SPEC MEM-02): all mics of a hit group always share it.
enum class StorageFormat : std::uint8_t
{
    float32, // 4 bytes/sample (default, fastest)
    int24,   // 3 bytes/sample packed (-25 %, bit-exact for 24-bit sources)
    int16    // 2 bytes/sample + TPDF dither (-50 % "Eco", dither applied once at load)
};

inline constexpr std::size_t bytesPerSample (StorageFormat format) noexcept
{
    switch (format)
    {
        case StorageFormat::float32:
            return 4;
        case StorageFormat::int24:
            return 3;
        case StorageFormat::int16:
            return 2;
    }
    return 4;
}

// Over-budget policy when loading without an open editor above the hard limit (SPEC MEM-06).
enum class OverBudgetPolicy : std::uint8_t
{
    reduceRrThenInt16, // default: keep at most 2 RRs per layer, then switch to Int16
    compactFormat,     // switch to Int16 (keeping all RRs)
    loadAnyway         // attempt full load (still bounded by MEM-07 allocation checks)
};
} // namespace drumblend::engine
