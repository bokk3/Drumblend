#pragma once

#include "import/ImportPlan.h"
#include "import/ImportProfile.h"
#include "import/ImportTypes.h"
#include "import/PatternDetector.h"
#include "library/LibraryModel.h"

#include <atomic>

// Runs the whole import pipeline (SPEC §6.5): Source > Map > Mics > Layers > Validate > Analyse > Write.
// Shared by the CLI and (M5b) the Import Wizard. Never runs on the audio thread.
namespace drumblend::importer
{
struct ImportRequest
{
    juce::File sourceFolder;
    juce::File libraryRoot;
    ImportProfile profile;                       // empty pattern / mic list = auto-detect and suggest
    Assignments assignments;                     // files assigned by hand in the Map step (GUI-51), by relative stem
    std::map<juce::String, juce::var> overrides; // sound id -> Review edits ("calibration/dyn/trimDb": -2), IMP-04
    bool dryRun = false;                         // validate + analyse, write nothing
    bool incremental = true;                     // reuse unchanged sounds of an existing library (IMP-04)
    bool addToExisting = false; // keep the library's sounds that are not in this source (LIB-21 "add sounds")
    int numThreads = 0;         // 0 = cores - 2 (IMP-03)
    ProgressCallback progress;
    std::atomic<bool>* cancel = nullptr;
    int testCrashAfterFiles = -1;
};

struct ImportStats
{
    int filesFound = 0;
    int filesMapped = 0;
    int sounds = 0;
    int hits = 0;
    int hitsExcluded = 0;
    int soundsAnalysed = 0;
    int soundsReused = 0;
    double seconds = 0.0;
};

struct ImportResult
{
    juce::String error; // fatal problem (no files, invalid pattern, I/O)
    std::vector<Issue> issues;
    int blockingIssues = 0;
    bool written = false;
    library::LibraryDefinition library;
    std::vector<library::SoundDefinition> sounds;
    ImportStats stats;
    juce::String reportHtml;
    juce::String reportCsv;
    ImportProfile effectiveProfile; // profile incl. auto-detected pattern and suggested mics

    bool succeeded() const noexcept { return error.isEmpty() && blockingIssues == 0; }
};

ImportResult runImport (const ImportRequest& request);

struct StarterProfile
{
    ImportProfile profile;
    std::vector<PatternProposal> proposals;
    juce::String error;
};

// Auto-detects the naming and suggests a mic setup for a source folder (GUI-58).
StarterProfile makeStarterProfile (const juce::File& sourceFolder);
} // namespace drumblend::importer
