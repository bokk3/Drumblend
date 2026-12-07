#pragma once

#include <juce_core/juce_core.h>

// Safe identifiers and file names (SPEC QA-17, §6.3). "__" is reserved as the field separator in consolidated names.
namespace drumblend::library
{
// Keeps letters, digits, '-' and single '_'; everything else becomes '_'. Never empty, at most maxLength chars.
juce::String makeSafeId (const juce::String& text, int maxLength = 64);

// Lower-case variant for mic IDs (MIC-02).
juce::String makeSafeMicId (const juce::String& text);

// Appends "_2", "_3", ... until `candidate` is unique among `taken` (case-insensitive). Adds the result to `taken`.
juce::String makeUnique (const juce::String& candidate, juce::StringArray& taken);

// Reasons a relative source path is not portable ("" = fine).
juce::String portabilityProblem (const juce::String& relativePath);
} // namespace drumblend::library
