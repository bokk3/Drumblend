#include "import/LayerSetup.h"

#include <algorithm>
#include <numeric>
#include <optional>

namespace drumblend::importer
{
namespace
{
// Leading letters + digits, e.g. "v03" -> ("v", 3). Returns nullopt if there are no trailing digits.
std::optional<std::pair<juce::String, int>> prefixAndNumber (const juce::String& token)
{
    const auto t = token.trim();
    int firstDigit = t.length();
    while (firstDigit > 0 && juce::CharacterFunctions::isDigit (t[firstDigit - 1]))
        --firstDigit;
    if (firstDigit == t.length() || t.length() - firstDigit > 4)
        return std::nullopt;
    const auto prefix = t.substring (0, firstDigit).trimCharactersAtEnd (" _-").toLowerCase();
    if (! prefix.containsOnly ("abcdefghijklmnopqrstuvwxyz"))
        return std::nullopt;
    return std::make_pair (prefix, t.substring (firstDigit).getIntValue());
}

std::vector<std::pair<int, int>> fromBoundaries (std::vector<int> tops)
{
    // tops[i] = highest velocity of layer i. Make strictly increasing and end at 127.
    const auto n = static_cast<int> (tops.size());
    std::vector<std::pair<int, int>> ranges;
    int previous = 0;
    for (int i = 0; i < n; ++i)
    {
        const auto minTop = previous + 1;
        const auto maxTop = 127 - (n - 1 - i);
        const auto top = i == n - 1 ? 127 : juce::jlimit (minTop, maxTop, tops[static_cast<size_t> (i)]);
        ranges.emplace_back (previous + 1, top);
        previous = top;
    }
    return ranges;
}
} // namespace

juce::String toString (LayerSource source)
{
    switch (source)
    {
        case LayerSource::folder:
            return "folder";
        case LayerSource::loudness:
            return "loudness";
        case LayerSource::token:
            break;
    }
    return "token";
}

juce::String toString (RangeStrategy strategy)
{
    switch (strategy)
    {
        case RangeStrategy::equal:
            return "equal";
        case RangeStrategy::token:
            return "token";
        case RangeStrategy::custom:
            return "custom";
        case RangeStrategy::loudness:
            break;
    }
    return "loudness";
}

LayerSource layerSourceFromString (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (t == "folder")
        return LayerSource::folder;
    if (t == "loudness")
        return LayerSource::loudness;
    return LayerSource::token;
}

RangeStrategy rangeStrategyFromString (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (t == "equal")
        return RangeStrategy::equal;
    if (t == "token")
        return RangeStrategy::token;
    if (t == "custom")
        return RangeStrategy::custom;
    return RangeStrategy::loudness;
}

std::vector<std::pair<juce::String, int>> LayerSetup::defaultDynamicNames()
{
    return { { "ppp", 1 },  { "pp", 2 },   { "p", 3 },     { "mp", 4 },    { "mf", 5 },     { "f", 6 },   { "ff", 7 },
             { "fff", 8 },  { "soft", 2 }, { "light", 2 }, { "low", 2 },   { "medium", 5 }, { "med", 5 }, { "mid", 5 },
             { "hard", 7 }, { "loud", 7 }, { "high", 7 },  { "ghost", 1 }, { "accent", 8 } };
}

std::vector<LayerTemplate> LayerSetup::builtInTemplates()
{
    const auto defaults = defaultDynamicNames();
    return {
        { "3 layers (Soft / Med / Hard)",
          "",
          LayerSource::loudness,
          defaults,
          3,
          RangeStrategy::loudness,
          { "Soft", "Med", "Hard" },
          16 },
        { "5 layers (pp / p / mf / f / ff)",
          "",
          LayerSource::loudness,
          defaults,
          5,
          RangeStrategy::loudness,
          { "pp", "p", "mf", "f", "ff" },
          16 },
        { "Auto loudness clusters", "", LayerSource::loudness, defaults, 0, RangeStrategy::loudness, {}, 16 },
        { "From filename tokens (equal ranges)", "", LayerSource::token, defaults, 0, RangeStrategy::equal, {}, 16 },
        { "From velocity folders", "", LayerSource::folder, defaults, 0, RangeStrategy::loudness, {}, 16 }
    };
}

bool isDynamicWord (const juce::String& token, const LayerSetup& setup)
{
    for (const auto& [word, rank] : setup.dynamicNames)
        if (token.trim().equalsIgnoreCase (word))
            return true;
    return false;
}

LayerKey parseLayerToken (const juce::String& token, const LayerSetup& setup)
{
    LayerKey key;
    key.name = token.trim();

    for (const auto& [word, rank] : setup.dynamicNames)
        if (key.name.equalsIgnoreCase (word))
        {
            key.recognised = true;
            key.sortKey = rank;
            return key;
        }

    if (const auto parsed = prefixAndNumber (key.name))
    {
        static const juce::StringArray layerPrefixes { "", "v", "l", "layer", "dyn", "lvl", "level" };
        static const juce::StringArray velocityPrefixes { "vel", "velocity" };
        const auto& [prefix, number] = *parsed;

        if (velocityPrefixes.contains (prefix) && number >= 1 && number <= 127)
        {
            key.recognised = true;
            key.sortKey = number;
            key.velocity = number;
            return key;
        }
        if (layerPrefixes.contains (prefix))
        {
            key.recognised = true;
            key.sortKey = number;
            return key;
        }
    }
    return key;
}

std::optional<double> parseRoundRobinToken (const juce::String& token)
{
    if (const auto parsed = prefixAndNumber (token))
        return static_cast<double> (parsed->second);
    return std::nullopt;
}

std::vector<int> clusterByLoudness (const std::vector<float>& loudness, int clusterCount)
{
    const auto n = loudness.size();
    std::vector<int> result (n, 0);
    if (n < 2)
        return result;

    std::vector<size_t> order (n);
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return loudness[a] < loudness[b]; });

    std::vector<float> gaps;
    for (size_t i = 1; i < n; ++i)
        gaps.push_back (loudness[order[i]] - loudness[order[i - 1]]);

    std::vector<size_t> splitAfter; // positions in `order` after which a new layer starts
    if (clusterCount <= 0)
    {
        auto sorted = gaps;
        std::sort (sorted.begin(), sorted.end());
        const auto medianGap = sorted[sorted.size() / 2];
        for (size_t i = 0; i < gaps.size(); ++i)
            if (gaps[i] >= 2.0f && gaps[i] >= 3.0f * medianGap)
                splitAfter.push_back (i);
    }
    else
    {
        // Take the (clusterCount - 1) largest gaps.
        std::vector<size_t> byGap (gaps.size());
        std::iota (byGap.begin(), byGap.end(), 0);
        std::stable_sort (byGap.begin(), byGap.end(), [&] (size_t a, size_t b) { return gaps[a] > gaps[b]; });
        const auto count = std::min (static_cast<size_t> (clusterCount - 1), byGap.size());
        splitAfter.assign (byGap.begin(), byGap.begin() + static_cast<std::ptrdiff_t> (count));
        std::sort (splitAfter.begin(), splitAfter.end());
    }

    int layer = 0;
    size_t nextSplit = 0;
    for (size_t i = 0; i < n; ++i)
    {
        result[order[i]] = layer;
        if (nextSplit < splitAfter.size() && splitAfter[nextSplit] == i)
        {
            ++layer;
            ++nextSplit;
        }
    }
    return result;
}

std::vector<int> clusterByBoundaries (const std::vector<float>& loudness, const std::vector<float>& boundaries)
{
    auto sorted = boundaries;
    std::sort (sorted.begin(), sorted.end());
    std::vector<int> result (loudness.size(), 0);
    for (size_t i = 0; i < loudness.size(); ++i)
    {
        int layer = 0;
        while (layer < static_cast<int> (sorted.size()) && loudness[i] >= sorted[static_cast<size_t> (layer)])
            ++layer;
        result[i] = layer;
    }
    return result;
}

std::vector<float> defaultClusterBoundaries (const std::vector<float>& loudness, int clusterCount)
{
    const auto clusters = clusterByLoudness (loudness, clusterCount);
    if (clusters.empty())
        return {};
    const auto numLayers = *std::max_element (clusters.begin(), clusters.end()) + 1;
    if (numLayers < 2)
        return {};
    std::vector<float> lo (static_cast<size_t> (numLayers), 1.0e9f);
    std::vector<float> hi (static_cast<size_t> (numLayers), -1.0e9f);
    for (size_t i = 0; i < loudness.size(); ++i)
    {
        const auto l = static_cast<size_t> (clusters[i]);
        lo[l] = std::min (lo[l], loudness[i]);
        hi[l] = std::max (hi[l], loudness[i]);
    }
    std::vector<float> boundaries;
    boundaries.reserve (static_cast<size_t> (numLayers - 1));
    for (int i = 0; i < numLayers - 1; ++i)
        boundaries.push_back (0.5f * (hi[static_cast<size_t> (i)] + lo[static_cast<size_t> (i + 1)]));
    return boundaries;
}

std::vector<std::pair<int, int>> velocityRanges (RangeStrategy strategy, const std::vector<float>& layerLoudness,
                                                 const std::vector<int>& tokenVelocities,
                                                 const std::vector<std::pair<int, int>>& customRanges)
{
    const auto n = static_cast<int> (layerLoudness.size());
    if (n <= 0)
        return {};
    if (n == 1)
        return { { 1, 127 } };

    if (strategy == RangeStrategy::custom && static_cast<int> (customRanges.size()) == n)
    {
        std::vector<int> tops;
        for (const auto& range : customRanges)
            tops.push_back (range.second);
        return fromBoundaries (tops);
    }

    if (strategy == RangeStrategy::token && static_cast<int> (tokenVelocities.size()) == n &&
        std::all_of (tokenVelocities.begin(), tokenVelocities.end(), [] (int v) { return v > 0; }))
        return fromBoundaries (tokenVelocities);

    std::vector<int> tops;
    if (strategy == RangeStrategy::loudness)
    {
        // Map layer centres linearly onto 1..127 and split halfway between neighbours.
        const auto lo = layerLoudness.front();
        const auto hi = layerLoudness.back();
        bool monotonic = hi - lo > 0.5f;
        for (int i = 1; i < n && monotonic; ++i)
            monotonic = layerLoudness[static_cast<size_t> (i)] > layerLoudness[static_cast<size_t> (i - 1)];

        if (monotonic)
        {
            const auto firstStep = layerLoudness[1] - layerLoudness[0];
            const auto lastStep =
                layerLoudness[static_cast<size_t> (n - 1)] - layerLoudness[static_cast<size_t> (n - 2)];
            const auto start = lo - firstStep * 0.5f;
            const auto end = hi + lastStep * 0.5f;
            for (int i = 0; i < n - 1; ++i)
            {
                const auto boundary =
                    0.5f * (layerLoudness[static_cast<size_t> (i)] + layerLoudness[static_cast<size_t> (i + 1)]);
                tops.push_back (static_cast<int> (std::round (1.0f + 126.0f * (boundary - start) / (end - start))));
            }
            tops.push_back (127);
            return fromBoundaries (tops);
        }
    }

    for (int i = 0; i < n; ++i)
        tops.push_back (static_cast<int> (std::round (127.0 * (i + 1) / n)));
    return fromBoundaries (tops);
}
} // namespace drumblend::importer
