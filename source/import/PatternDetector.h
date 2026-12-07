#pragma once

#include <juce_core/juce_core.h>

#include <vector>

// Naming auto-detection (SPEC GUI-58): proposes a token pattern from file and folder names so users only correct
// what is wrong. Heuristic; every proposal is verified by matching it against all files.
namespace drumblend::importer
{
struct PatternProposal
{
    juce::String pattern;
    float confidence = 0.0f; // 0..1: share of files matched x completeness of the hit groups
    int matchedFiles = 0;
    juce::String description;
};

std::vector<PatternProposal> detectPatterns (const std::vector<juce::String>& relativeStems, int maxProposals = 3);
} // namespace drumblend::importer
