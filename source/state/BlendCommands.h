#pragma once

#include "state/KitManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

// Blend edits that touch both the automatable pad weights (parameters) and the kit state (layer overrides): the
// Linked-mode drag rule (MIX-05) and the copy commands (MIX-09, MIX-10). Message thread.
namespace drumblend::state::blend
{
using Weights = std::array<float, 8>; // raw weights per kit mic slot

Weights getPadWeights (juce::AudioProcessorValueTreeState& parameters, int pad);
// Sets every pad weight inside one gesture per parameter (MIX-05: host automation records one consistent move).
void setPadWeights (juce::AudioProcessorValueTreeState& parameters, int pad, const Weights& raw);

// Effective raw weights of a layer: its override, or the pad weights when it inherits.
Weights getLayerWeights (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit, int pad, int layer);

// MIX-05: drag the mic in kit slot `slot` to `share` (0..1) of the blend; the pad's other mics keep their ratio.
// layer < 0 edits the pad blend (parameters); otherwise the layer's override (which is created if needed).
void setShare (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad, int layer, int slot,
               float share);

// MIX-09
void copyPadBlendToLayer (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad, int layer);
void copyLayerToAllLayers (KitManager& kit, int pad, int layer); // an inheriting layer resets all layers to Inherit
void resetLayer (KitManager& kit, int pad, int layer);

// MIX-10: the pad weights and blend mode/law of `source` onto every pad in `targets`.
void copyBlendToPads (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int source,
                      const juce::Array<int>& targets);
juce::Array<int> padsWithSameCategory (const KitManager& kit, int pad); // excluding `pad`

// The blend being edited: the pad's (layer < 0) or a layer's effective raw weights; setting a layer's creates its
// override.
Weights getEditWeights (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit, int pad, int layer);
void setEditWeights (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad, int layer,
                     const Weights& raw);

// Linked shares per kit slot: raw weights normalised over the slots the pad's sound uses (0 elsewhere; all 0 if the
// sum is 0).
Weights shares (const Weights& raw, const std::vector<KitManager::PadMic>& mics);

// GUI-43 off: the library's default weights, alignment and blend law for a sound just put on the pad (its mics).
void applyLibraryDefaults (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad,
                           const library::LibraryDefinition& library, const juce::StringArray& micIds);
} // namespace drumblend::state::blend
