#pragma once

#include <juce_core/juce_core.h>

#include <optional>
#include <utility>
#include <vector>

// Stage 4 "Layers": velocity layers and round robins at import (SPEC §6.7).
namespace drumblend::importer
{
enum class LayerSource
{
    token,   // {layer} in the file or folder name (LAY-01)
    loudness // no layer information: cluster hits by measured loudness
};

enum class RangeStrategy
{
    loudness, // proportional to the loudness steps (default, LAY-04)
    equal,
    token, // MIDI velocity in the token ("vel100" = top of the layer)
    custom
};

juce::String toString (LayerSource source);
juce::String toString (RangeStrategy strategy);
LayerSource layerSourceFromString (const juce::String& text);
RangeStrategy rangeStrategyFromString (const juce::String& text);

struct LayerSetup
{
    LayerSource source = LayerSource::token;
    std::vector<std::pair<juce::String, int>> dynamicNames = defaultDynamicNames(); // word -> rank (softest = 1)
    int clusterCount = 0;                                                           // loudness mode; 0 = automatic
    RangeStrategy rangeStrategy = RangeStrategy::loudness;
    std::vector<std::pair<int, int>> customRanges;
    int maxRoundRobins = 16;

    static std::vector<std::pair<juce::String, int>> defaultDynamicNames();
};

struct LayerKey
{
    bool recognised = false;
    double sortKey = 0.0;
    juce::String name;
    int velocity = 0; // > 0 when the token is a MIDI velocity ("vel100")
};

LayerKey parseLayerToken (const juce::String& token, const LayerSetup& setup);

// Numeric sort key of a round-robin token ("rr03" -> 3, "take12" -> 12); falls back to natural ordering by caller.
std::optional<double> parseRoundRobinToken (const juce::String& token);

bool isDynamicWord (const juce::String& token, const LayerSetup& setup);

// Clusters hit loudness values (LUFS) into layers; returns the layer index per value (0 = softest).
// clusterCount 0 = automatic: split at gaps >= 2 dB that are also >= 3x the median gap (LAY-01).
std::vector<int> clusterByLoudness (const std::vector<float>& loudness, int clusterCount);

// Velocity ranges per layer (layers ordered soft -> hard). Always contiguous and covering 1..127.
std::vector<std::pair<int, int>> velocityRanges (RangeStrategy strategy, const std::vector<float>& layerLoudness,
                                                 const std::vector<int>& tokenVelocities,
                                                 const std::vector<std::pair<int, int>>& customRanges);
} // namespace drumblend::importer
