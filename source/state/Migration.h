#pragma once

#include <juce_data_structures/juce_data_structures.h>

// Schema migrations of saved state (SPEC ST-04): project state (DrumBlendState) and kit presets (DrumBlendKit) are
// upgraded step by step to the current schema before anything reads them. Each step is a pure tree transform.
//
//   1  M0-M5: Parameters, Kit (MicSlots, Pads), Editor (width, height, lastLibrary, scale since M5).
//   2  M6: Libraries (ST-01), Kit/MidiLearn (ENG-23), portable pad references (LIB-18: libraryName, fingerprint,
//      filled in when the pads load), Preset (ST-06), Editor scale always present.
namespace drumblend::state::migration
{
inline constexpr int currentSchema = 2;

const juce::Identifier schemaVersion { "schemaVersion" };

// Returns the upgraded copy. A tree from a newer schema is returned as it is (this build reads what it knows).
// `log` collects one line per step applied.
juce::ValueTree upgrade (const juce::ValueTree& state, juce::StringArray* log = nullptr);

int schemaOf (const juce::ValueTree& state); // 1 when the property is missing (the earliest saved states)
} // namespace drumblend::state::migration
