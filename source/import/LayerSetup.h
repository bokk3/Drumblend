#pragma once

#include <juce_core/juce_core.h>

#include <map>
#include <optional>
#include <utility>
#include <vector>

// Stage 4 "Layers": velocity layers and round robins at import (SPEC §6.7).
namespace drumblend::importer
{
enum class LayerSource
{
    token,   // {layer} in the file or folder name (LAY-01)
    folder,  // immediate parent folder name gives the layer (LAY-01)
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

// Per-sound layer edits from the Layers step (LAY-01, LAY-03, LAY-04, GUI-53).
struct SoundLayerOverride
{
    std::optional<LayerSource> source;             // per-sound layer source override (LAY-01)
    int clusterCount = -1;                         // >= 0 overrides LayerSetup::clusterCount
    std::vector<float> loudnessBoundaries;         // ascending LUFS split thresholds (draggable bands, GUI-53)
    std::optional<RangeStrategy> rangeStrategy;    // per-sound range strategy (LAY-04)
    std::vector<std::pair<int, int>> customRanges; // per-sound custom velocity ranges (LAY-04)
    std::vector<juce::String> layerNames;          // per-sound layer renames (LAY-03)
    std::map<juce::String, int> hitLayerOverride;  // hit key -> target layer index (merge/split/move, LAY-03)
    std::vector<juce::String> excludedHits;        // hit keys excluded as bad takes (LAY-03)
    bool orderByLoudness = false;                  // reorder layers by measured loudness (LAY-02/03)

    bool isEmpty() const noexcept
    {
        return ! source.has_value() && clusterCount < 0 && loudnessBoundaries.empty() && ! rangeStrategy.has_value() &&
               customRanges.empty() && layerNames.empty() && hitLayerOverride.empty() && excludedHits.empty() &&
               ! orderByLoudness;
    }
};

// Reusable layer template applied to all sounds or one category (LAY-07).
struct LayerTemplate
{
    juce::String name;
    juce::String category; // empty = applies to all sounds
    LayerSource source = LayerSource::token;
    std::vector<std::pair<juce::String, int>> dynamicNames;
    int clusterCount = 0;
    RangeStrategy rangeStrategy = RangeStrategy::loudness;
    std::vector<juce::String> layerNames;
    int maxRoundRobins = 16;
};

struct LayerSetup
{
    LayerSource source = LayerSource::token;
    std::vector<std::pair<juce::String, int>> dynamicNames = defaultDynamicNames(); // word -> rank (softest = 1)
    int clusterCount = 0;                                                           // loudness mode; 0 = automatic
    RangeStrategy rangeStrategy = RangeStrategy::loudness;
    std::vector<std::pair<int, int>> customRanges;
    int maxRoundRobins = 16;
    std::map<juce::String, SoundLayerOverride> soundOverrides; // sound id -> per-sound layer edits (LAY-03)
    std::vector<LayerTemplate> templates;                      // saved layer templates (LAY-07)

    static std::vector<std::pair<juce::String, int>> defaultDynamicNames();
    static std::vector<LayerTemplate> builtInTemplates();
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

// Clusters hit loudness values using explicit ascending LUFS boundary thresholds (GUI-53 draggable bands).
std::vector<int> clusterByBoundaries (const std::vector<float>& loudness, const std::vector<float>& boundaries);

// Computes default LUFS split thresholds (midpoints between adjacent clusters) for a loudness clustering.
std::vector<float> defaultClusterBoundaries (const std::vector<float>& loudness, int clusterCount);

// Velocity ranges per layer (layers ordered soft -> hard). Always contiguous and covering 1..127.
std::vector<std::pair<int, int>> velocityRanges (RangeStrategy strategy, const std::vector<float>& layerLoudness,
                                                 const std::vector<int>& tokenVelocities,
                                                 const std::vector<std::pair<int, int>>& customRanges);
} // namespace drumblend::importer
