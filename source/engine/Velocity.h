#pragma once

#include "engine/EngineTypes.h"

#include <array>
#include <cstdint>
#include <vector>

// Velocity -> layer + gain (SPEC §8.1-8.3) and round-robin selection (§8.4).
namespace drumblend::engine
{
struct VelocitySettings
{
    float curve = 0.0f; // -1 hard ... 0 linear ... +1 soft (VEL-01)
    int minVelocity = 1;
    int maxVelocity = 127;
    int fixedVelocity = 0;                  // > 0: every note plays at this velocity (VEL-02)
    float intraLayerDb = -1.0f;             // Z (VEL-07); < 0 = sound's inter-layer step (fallback 4 dB)
    float extraRangeDb = 0.0f;              // R (VEL-08)
    int lockedLayer = -1;                   // VEL-06
    int crossfadeWidth = 0;                 // X, 0-32 velocity steps centred on each boundary (VEL-13); 0 = off
    std::vector<bool> layerEnabled;         // VEL-05; empty = all enabled
    std::vector<std::pair<int, int>> zones; // per layer; empty = library ranges
};

// Precomputed per pad when the kit snapshot is built (message thread); lookups only on the audio thread.
struct VelocityMap
{
    std::array<float, 128> shaped {};      // input velocity -> v' (curve, min/max, fixed)
    std::array<std::int8_t, 128> layer {}; // rounded v' -> layer index (-1 = no layer)
    std::array<float, maxLayers> zoneLo {};
    std::array<float, maxLayers> zoneHi {};
    std::array<float, maxLayers> layerGainDb {};
    std::array<std::int8_t, maxLayers> nextLayer {}; // next enabled layer up (-1 = none), for the crossfade
    float crossfadeWidth = 0.0f;
    float intraLayerDb = 4.0f;
    float extraRangeDb = 0.0f;
    bool locked = false;

    // libraryRanges: per layer (lo, hi) from the sound; layerGainsDb: per-layer gains from the import (QA-04).
    static VelocityMap build (const VelocitySettings& settings, const std::vector<std::pair<int, int>>& libraryRanges,
                              const std::vector<float>& layerGainsDb, float soundInterLayerStepDb);

    struct Result
    {
        int layer = -1;
        float gain = 1.0f;
        int layer2 = -1; // second layer inside a crossfade zone (VEL-13), else -1
        float gain2 = 0.0f;
    };

    Result map (int velocity) const noexcept;

private:
    float gainFor (int layerIndex, float shapedVelocity) const noexcept;
};

// Effective ranges after disabling layers: a disabled layer's range is split at its midpoint between its enabled
// neighbours (VEL-05). Returns (lo, hi) per layer; disabled layers get (0, -1).
std::vector<std::pair<int, int>> effectiveZones (const std::vector<std::pair<int, int>>& zones,
                                                 const std::vector<bool>& enabled);

// Round-robin state of one (pad, layer). Deterministic: seeded xorshift (VEL-10).
class RoundRobin
{
public:
    void reset (std::uint32_t seed) noexcept
    {
        last = -1;
        state = seed != 0 ? seed : 0x9e3779b9u;
    }

    int next (int count, RoundRobinMode mode) noexcept;

private:
    std::uint32_t nextRandom() noexcept
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }

    int last = -1;
    std::uint32_t state = 0x9e3779b9u;
};

std::uint32_t roundRobinSeed (int pad, int layer, std::uint32_t kitSeed) noexcept;
} // namespace drumblend::engine
