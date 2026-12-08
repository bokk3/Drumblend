#pragma once

#include "state/KitManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

// Presets (SPEC §13.2, ST-05): human-readable XML with a schema version.
// - Kit (.dbkit): everything, parameters and the kit (pads, sounds, zones, blends, overrides, alignment, mixer, MIDI).
// - Mix (.dbmix): pad channels, mic VCAs, master and pad blends; any kit, by pad index, mics by ID.
// - Blend (.dbblend): one pad's blend incl. layer overrides; any pad, mics by ID.
// User presets live in Documents/<Company>/<Product>/Presets/{Kits,Mixes,Blends}. Starter kits are built in and
// contain no audio: pad names, a GM or chromatic note map, choke groups.
namespace drumblend::state::presets
{
enum class Kind
{
    kit,
    mix,
    blend
};

juce::String extension (Kind kind); // ".dbkit", ...
juce::File folder (Kind kind);      // created on demand
void useRootForTesting (const juce::File& root);
juce::Array<juce::File> list (Kind kind); // every preset file below the kind's folder, sorted by path

juce::Result save (const juce::ValueTree& preset, const juce::File& file); // atomic write
juce::ValueTree load (const juce::File& file, juce::String& error);        // upgraded to the current schema
juce::String nameOf (const juce::ValueTree& preset);

// Kit presets.
juce::ValueTree makeKit (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit,
                         const juce::String& name);
// Parameters missing from the preset go to their defaults; the kit is loaded as a new kit (round robins reset).
juce::Result applyKit (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, const juce::ValueTree& preset);

// Mix presets.
juce::ValueTree makeMix (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit,
                         const juce::String& name);
juce::Result applyMix (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, const juce::ValueTree& preset);

// Blend presets.
juce::ValueTree makeBlend (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit, int pad,
                           const juce::String& name);
juce::Result applyBlend (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad,
                         const juce::ValueTree& preset);

// Starter kits (built in, no audio).
juce::StringArray starterKitNames();
juce::ValueTree makeStarterKit (int index);

// "Auto-fill from library" (ST-05): every empty pad whose name names a drum gets the first sound of that category
// (by name, unused sounds first). Returns how many pads were filled.
int autoFill (KitManager& kit, const LibraryInfo& library);
juce::StringArray categoryKeywords (const juce::String& padName); // e.g. "HH Open" -> { "hat", "hh", "hihat" }
} // namespace drumblend::state::presets
