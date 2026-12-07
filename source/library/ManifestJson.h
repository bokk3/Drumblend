#pragma once

#include "library/LibraryModel.h"

// JSON mapping of library.json, sound.json and index.json (SPEC §6.4, LIB-04).
// Output is deterministic (fixed key order, rounded numbers, LF line endings) so identical imports produce
// byte-identical manifests (IMP-02). Unknown fields are ignored; unknown major schemas are rejected.
namespace drumblend::library::manifest
{
juce::var toVar (const LibraryDefinition& library);
juce::var toVar (const SoundDefinition& sound);
juce::var toVar (const LibraryIndexData& index);

juce::Result fromVar (const juce::var& data, LibraryDefinition& library);
juce::Result fromVar (const juce::var& data, SoundDefinition& sound);
juce::Result fromVar (const juce::var& data, LibraryIndexData& index);

juce::String toJsonText (const juce::var& data);
juce::Result writeJsonFile (const juce::File& file, const juce::var& data);
juce::Result readJsonFile (const juce::File& file, juce::var& data);

template <typename Definition>
juce::Result readFile (const juce::File& file, Definition& definition)
{
    juce::var data;
    if (auto result = readJsonFile (file, data); result.failed())
        return result;
    return fromVar (data, definition);
}

// Applies `sound.overrides` ({ "calibration/ribbon/alignSamples": 20.5, "layers/2/velLo": 60, ... }) on top of the
// definition. Paths that no longer exist are skipped and returned, so the UI can flag them (IMP-04).
juce::StringArray applyOverrides (SoundDefinition& sound);

double roundTo (double value, int decimals) noexcept;
} // namespace drumblend::library::manifest
