#pragma once

#include "import/ImportTypes.h"
#include "import/LayerSetup.h"
#include "import/MicSetup.h"
#include "import/TokenPattern.h"

#include <map>

// Groups mapped files into sounds -> layers -> hits (round robins) -> mic files (SPEC §6.1, §6.5 steps 2-4).
namespace drumblend::importer
{
struct MicFiles
{
    int file = -1;       // whole mic file, or the left file of a split-stereo mic
    int rightFile = -1;  // right file of a split-stereo mic (MIC-04)
    bool absent = false; // treated as absent for this hit by a fix (QA-10/12/13)
    juce::String absentCheck;
};

struct PlanHit
{
    int sound = -1;
    juce::String key; // stable hit identity (first source file relativePath) for LAY-03 overrides
    juce::String layerToken;
    juce::String rrToken;
    double rrSort = 0.0;
    std::map<juce::String, MicFiles> mics; // mic id -> files
    bool excluded = false;
    juce::String excludedCheck;

    bool hasMic (const juce::String& micId) const;
    juce::StringArray presentMics (const juce::StringArray& order) const;
};

struct PlanLayer
{
    juce::String token;
    juce::String name;
    double sortKey = 0.0;
    int tokenVelocity = 0;
    std::vector<int> hits; // indices into ImportPlan::hits, in round-robin order
};

struct PlanSound
{
    juce::String key;        // grouping key
    juce::String sourceName; // as written in the file names
    juce::String id;         // safe, unique
    juce::String category;
    juce::StringArray mics; // mic ids present in any hit, in setup order
    std::vector<int> hits;
    std::vector<PlanLayer> layers; // soft -> hard
};

struct ImportPlan
{
    std::vector<PlanSound> sounds;
    std::vector<PlanHit> hits;
    std::vector<int> unparsedFiles;                             // pattern did not match
    std::vector<std::pair<int, juce::String>> unknownMicFiles;  // mic token not configured
    std::vector<std::pair<int, juce::String>> conflictingFiles; // second file for the same hit + mic
};

std::vector<MicCandidate> collectMicCandidates (const std::vector<SourceFile>& files, const TokenPattern& pattern);

// Manual assignments (GUI-51 bulk edit): relative stem -> parsed fields, used instead of the pattern for that file.
using Assignments = std::map<juce::String, ParsedName>;

juce::Result buildPlan (const std::vector<SourceFile>& files, const TokenPattern& pattern, const MicSetup& mics,
                        const LayerSetup& layers, ImportPlan& plan, const Assignments* assignments = nullptr);

// Loudness mode (LAY-01): replaces the layers of every sound by clusters of the given per-hit loudness (LUFS).
void assignLayersByLoudness (ImportPlan& plan, const std::vector<float>& hitLoudness, const LayerSetup& layers);

// Applies loudness clustering (global or per-sound) and all per-sound layer overrides (LAY-01..04, GUI-53).
void applyLayerOverrides (ImportPlan& plan, const std::vector<float>& hitLoudness, const LayerSetup& layers);

juce::String guessCategory (const juce::String& soundName, const juce::String& path);
} // namespace drumblend::importer
