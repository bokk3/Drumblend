#pragma once

#include "import/HitAnalyzer.h"
#include "library/LibraryModel.h"

#include <optional>

// Stages 5 + 6: validation with fixes (SPEC §6.8) and calibration (§6.9).
namespace drumblend::importer
{
// Collects issues and decides their action: explicit profile choice > recommended action (per applyRecommended).
class IssueLog
{
public:
    explicit IssueLog (const ImportProfile& importProfile)
        : profile (importProfile)
    {
    }

    // `allowed` lists the actions that make sense for this instance (empty = all actions of the check).
    juce::String report (Issue issue, const juce::StringArray& allowed = {});
    // IMP-09: "user" when the check's action came from the profile/user, "auto" when chosen automatically.
    juce::String decidedBy (const juce::String& check) const;

    std::vector<Issue> issues;

private:
    const ImportProfile& profile;
};

struct AnalysisInput
{
    const std::vector<SourceFile>& files;
    ImportPlan& plan;
    const std::vector<HitMeasurement>& measures; // indexed like plan.hits
    const ImportProfile& profile;
};

struct LibraryCheckResult
{
    std::map<juce::String, int> micChannels; // target channel count per mic (QA-05, MIC-05)
    double sampleRate = 0.0;                 // most common source sample rate
    bool needsConversion = false;            // QA-05 "convert" chosen
};

// QA-05, QA-13, QA-14, QA-16, QA-17. Applies their fixes to the plan.
LibraryCheckResult runLibraryChecks (AnalysisInput& input, const std::vector<SourceFile>& unsupported, IssueLog& log);

// MIC-06: the configured reference, or the mic that hears the hits first (smallest median lag).
juce::String chooseReferenceMic (const AnalysisInput& input);

// Per-sound checks, fixes and calibration. Returns nothing when every hit of the sound was left out.
// Paths in the result are source paths relative to the import folder; the writer turns them into final paths.
std::optional<library::SoundDefinition> analyseSound (int soundIndex, AnalysisInput& input,
                                                      const juce::String& referenceMic, IssueLog& log);
} // namespace drumblend::importer
