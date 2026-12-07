#include "engine/Velocity.h"

#include <algorithm>
#include <cmath>

namespace drumblend::engine
{
std::vector<std::pair<int, int>> effectiveZones (const std::vector<std::pair<int, int>>& zones,
                                                 const std::vector<bool>& enabled)
{
    const auto n = zones.size();
    auto isOn = [&] (size_t i) { return enabled.size() != n || enabled[i]; };

    std::vector<std::pair<int, int>> result (n, { 0, -1 });
    std::vector<size_t> on;
    for (size_t i = 0; i < n; ++i)
        if (isOn (i))
            on.push_back (i);
    if (on.empty())
        return result;

    // Boundaries between consecutive enabled layers sit in the middle of whatever is disabled between them.
    for (size_t k = 0; k < on.size(); ++k)
    {
        const auto i = on[k];
        auto lo = zones[i].first;
        auto hi = zones[i].second;
        if (k == 0)
            lo = 1;
        else
        {
            const auto previous = on[k - 1];
            if (previous + 1 < i) // disabled layers in between
            {
                const auto gapLo = zones[previous].second + 1;
                const auto gapHi = zones[i].first - 1;
                lo = gapLo + (gapHi - gapLo + 1) / 2;
            }
        }
        if (k + 1 == on.size())
            hi = 127;
        else
        {
            const auto following = on[k + 1];
            if (i + 1 < following)
            {
                const auto gapLo = zones[i].second + 1;
                const auto gapHi = zones[following].first - 1;
                hi = gapLo + (gapHi - gapLo + 1) / 2 - 1;
            }
        }
        result[i] = { lo, hi };
    }
    return result;
}

VelocityMap VelocityMap::build (const VelocitySettings& settings, const std::vector<std::pair<int, int>>& libraryRanges,
                                const std::vector<float>& layerGainsDb, float soundInterLayerStepDb)
{
    VelocityMap map;
    const auto numLayers = std::min (static_cast<int> (libraryRanges.size()), maxLayers);

    // VEL-01/02: shaped velocity.
    const auto exponent = std::pow (4.0, -static_cast<double> (std::clamp (settings.curve, -1.0f, 1.0f)));
    const auto vMin = std::clamp (settings.minVelocity, 1, 127);
    const auto vMax = std::clamp (settings.maxVelocity, vMin, 127);
    for (int v = 0; v < 128; ++v)
    {
        const auto input = settings.fixedVelocity > 0 ? std::min (settings.fixedVelocity, 127) : std::max (1, v);
        const auto x = static_cast<double> (input - 1) / 126.0;
        map.shaped[static_cast<size_t> (v)] = static_cast<float> (vMin + (vMax - vMin) * std::pow (x, exponent));
    }

    const auto zones = settings.zones.size() == static_cast<size_t> (numLayers) ? settings.zones : libraryRanges;
    auto ranges = effectiveZones (std::vector<std::pair<int, int>> (zones.begin(), zones.begin() + numLayers),
                                  settings.layerEnabled);

    map.locked = settings.lockedLayer >= 0 && settings.lockedLayer < numLayers;
    map.layer.fill (-1);
    for (int l = 0; l < numLayers; ++l)
    {
        const auto [lo, hi] = ranges[static_cast<size_t> (l)];
        map.zoneLo[static_cast<size_t> (l)] = static_cast<float> (map.locked ? 1 : lo);
        map.zoneHi[static_cast<size_t> (l)] = static_cast<float> (map.locked ? 127 : hi);
        map.layerGainDb[static_cast<size_t> (l)] =
            static_cast<size_t> (l) < layerGainsDb.size() ? layerGainsDb[static_cast<size_t> (l)] : 0.0f;
        if (! map.locked)
            for (int v = std::max (1, lo); v <= std::min (127, hi); ++v)
                map.layer[static_cast<size_t> (v)] = static_cast<std::int8_t> (l);
    }
    if (map.locked)
        for (int v = 1; v < 128; ++v)
            map.layer[static_cast<size_t> (v)] = static_cast<std::int8_t> (settings.lockedLayer);

    map.intraLayerDb = settings.intraLayerDb >= 0.0f
                           ? std::min (settings.intraLayerDb, 12.0f)
                           : (soundInterLayerStepDb > 0.0f ? std::min (soundInterLayerStepDb, 12.0f) : 4.0f);
    map.extraRangeDb = std::clamp (settings.extraRangeDb, 0.0f, 24.0f);
    return map;
}

VelocityMap::Result VelocityMap::map (int velocity) const noexcept
{
    Result result;
    const auto v = shaped[static_cast<size_t> (std::clamp (velocity, 1, 127))];
    const auto index = std::clamp (static_cast<int> (std::lround (v)), 1, 127);
    result.layer = layer[static_cast<size_t> (index)];
    if (result.layer < 0)
        return result;

    const auto l = static_cast<size_t> (result.layer);
    const auto lo = zoneLo[l], hi = zoneHi[l];
    const auto t = hi > lo ? std::clamp ((v - lo) / (hi - lo), 0.0f, 1.0f) : 1.0f;
    const auto gainDb = -intraLayerDb * (1.0f - t) - extraRangeDb * (1.0f - v / 127.0f) + layerGainDb[l];
    result.gain = std::pow (10.0f, gainDb / 20.0f);
    return result;
}

int RoundRobin::next (int count, RoundRobinMode mode) noexcept
{
    if (count <= 1 || mode == RoundRobinMode::off)
        return last = 0;

    if (mode == RoundRobinMode::cycle)
        return last = (last + 1) % count;

    auto pick = static_cast<int> (nextRandom() % static_cast<std::uint32_t> (count - 1));
    if (last >= 0 && pick >= last)
        ++pick;
    else if (last < 0)
        pick = static_cast<int> (nextRandom() % static_cast<std::uint32_t> (count));
    return last = pick;
}

std::uint32_t roundRobinSeed (int pad, int layer, std::uint32_t kitSeed) noexcept
{
    auto h = kitSeed ^ 0x85ebca6bu;
    h ^= static_cast<std::uint32_t> (pad + 1) * 0xc2b2ae35u;
    h = (h << 13) | (h >> 19);
    h ^= static_cast<std::uint32_t> (layer + 1) * 0x27d4eb2fu;
    h ^= h >> 16;
    return h != 0 ? h : 1u;
}
} // namespace drumblend::engine
