#pragma once

#include "import/Importer.h"
#include "import/SourceScanner.h"

// The Import Wizard's model (SPEC §14.4.7, GUI-50..60): everything the user chose so far, step by step, on top of the
// same pipeline as the CLI (runImport). Same profile, same sources -> the same library as drumblend-import.
// Sessions can be saved and resumed (IMP-05). Not thread-safe: the wizard runs scan / analyse / write on one worker
// thread at a time and reads the results on the message thread afterwards.
namespace drumblend::importer
{
class ImportSession
{
public:
    juce::File sourceFolder;
    juce::File libraryRoot;
    ImportProfile profile;
    Assignments assignments;                     // Map step: files assigned by hand (GUI-51)
    std::map<juce::String, juce::var> overrides; // Review step: per sound id (GUI-55)
    bool addToExisting = false;                  // LIB-21: add sounds to the library at libraryRoot

    // 1. Source: scan and read headers (IMP-06: headers only). Keeps the user's choices unless `detect` is true, in
    // which case the naming, mics and layer source are proposed (GUI-58).
    juce::Result scan (bool detect, std::atomic<bool>* cancel = nullptr);
    const std::vector<SourceFile>& getFiles() const noexcept { return files; }
    const std::vector<SourceFile>& getUnsupported() const noexcept { return unsupported; }
    const std::vector<PatternProposal>& getProposals() const noexcept { return proposals; }
    float getConfidence() const noexcept { return proposals.empty() ? 0.0f : proposals.front().confidence; }

    // 2. Map.
    juce::Result setPattern (const juce::String& pattern); // compiles; the mic candidates follow
    struct MappedFile
    {
        int file = -1;
        std::optional<ParsedName> parsed;
        bool assigned = false; // by hand
    };
    std::vector<MappedFile> mapping() const;
    int countMapped() const;
    void assign (const juce::StringArray& relativeStems, const ParsedName& fields);
    void unassign (const juce::StringArray& relativeStems);

    // 3. Mics.
    std::vector<MicCandidate> micCandidates() const;
    void suggestMics(); // a fresh setup from the tokens (MIC-01..04)

    // 4. Layers: the plan as the current settings make it, plus pre-analysis per-hit loudness for scatter/edits
    // (GUI-53).
    juce::Result plan (ImportPlan& result) const;
    juce::Result measureLoudness (ProgressCallback progress, std::atomic<bool>* cancel);
    bool hasMeasuredLoudness() const noexcept { return loudnessMeasured; }
    const std::map<juce::String, float>& getHitLoudness() const noexcept { return hitLoudnessByKey; }
    juce::Result planWithLoudness (ImportPlan& result, std::vector<float>& loudnessOut) const;
    void applyLayerTemplate (const LayerTemplate& tmpl, const juce::String& categoryFilter); // LAY-07
    void invalidateAnalysis() noexcept { hasLast = false; }

    // 5-6. Validate + analyse (dry run); 8. Write. Run on a worker thread.
    ImportResult analyse (ProgressCallback progress, std::atomic<bool>* cancel);
    ImportResult write (ProgressCallback progress, std::atomic<bool>* cancel);
    const ImportResult& getLastResult() const noexcept { return last; }
    bool hasResult() const noexcept { return hasLast; }

    // GUI-60: the quick path is offered when detection is confident and the last analysis found no errors.
    bool quickPathAvailable() const;

    // 7. Review edits (overrides) for one sound.
    void setOverride (const juce::String& soundId, const juce::String& path, const juce::var& value);
    void clearOverrides (const juce::String& soundId);

    // Fixes (IMP-08): per check, the action the user chose ("" = back to the profile's policy).
    void setFix (const juce::String& check, const juce::String& action);

    ImportRequest makeRequest (bool dryRun) const;

    // IMP-05: save / resume (JSON, *.dbsession).
    juce::var toVar() const;
    juce::Result fromVar (const juce::var& data);
    juce::Result save (const juce::File& file) const;
    juce::Result load (const juce::File& file);

    // The profile is kept next to the library so re-imports and conversions can reuse it (LIB-21).
    static juce::File profileFileOf (const juce::File& libraryRoot);
    // Estimates for the Write step (IMP-13): disk space the library will take and RAM for all its sounds.
    juce::int64 estimateDiskBytes() const;
    juce::int64 estimateRamBytes() const;

private:
    std::vector<SourceFile> files, unsupported;
    std::vector<PatternProposal> proposals;
    TokenPattern compiled;
    std::map<juce::String, float> hitLoudnessByKey; // hit key -> K-weighted LUFS (LAY-01, GUI-53)
    bool loudnessMeasured = false;
    ImportResult last;
    bool hasLast = false;
};

// Default folders: Documents/<Company>/<Product>/Libraries and .../Import Profiles (IMP-14).
juce::File defaultLibrariesFolder();
juce::File defaultProfilesFolder();
void useDocumentsFolderForTesting (const juce::File& folder);

// Built-in naming presets for the Source step (GUI-58).
struct NamingPreset
{
    juce::String name;
    juce::String pattern;
};
std::vector<NamingPreset> namingPresets();
} // namespace drumblend::importer
