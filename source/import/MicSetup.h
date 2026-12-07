#pragma once

#include "library/LibraryModel.h"

// Stage 3 "Mics": microphone configuration at import (SPEC §6.6).
namespace drumblend::importer
{
struct MicConfig
{
    juce::String id;
    juce::String name;
    juce::String shortName;
    juce::Colour colour;
    library::MicKind kind = library::MicKind::close;
    float defaultWeight = 0.0f;
    bool include = true;
    juce::StringArray tokens; // file tokens that are this mic (aliases, MIC-03)
    juce::String leftToken;   // stereo mic built from two mono files (MIC-04): both set
    juce::String rightToken;

    bool isSplitStereo() const noexcept { return leftToken.isNotEmpty() && rightToken.isNotEmpty(); }
};

enum class ChannelRole
{
    whole, // the file is the complete mic (mono or stereo)
    left,
    right
};

struct ResolvedMic
{
    int micIndex = -1;
    ChannelRole role = ChannelRole::whole;
};

struct MicSetup
{
    std::vector<MicConfig> mics;
    juce::String referenceMic { "auto" }; // mic id, or "auto" = earliest arriving mic (MIC-06)

    ResolvedMic resolve (const juce::String& token) const; // case-insensitive
    std::vector<const MicConfig*> includedMics() const;
    const MicConfig* find (const juce::String& id) const;
    juce::Result validate() const;
};

struct MicCandidate
{
    juce::String token;
    int fileCount = 0;
};

// Suggests names, kinds, colours, aliases and L/R pairs from the tokens found in the file names (MIC-01, MIC-02).
MicSetup suggestMicSetup (const std::vector<MicCandidate>& candidates);

// Known mic vocabulary, used for suggestions and naming auto-detection.
bool isKnownMicWord (const juce::String& token);
} // namespace drumblend::importer
