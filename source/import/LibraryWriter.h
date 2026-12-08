#pragma once

#include "import/ImportProfile.h"
#include "import/ImportTypes.h"
#include "library/LibraryModel.h"

#include <atomic>
#include <set>

// Stage 8 "Write" (SPEC §6.10): manifests and optionally consolidated audio, written transactionally (IMP-12).
namespace drumblend::importer
{
// Name of the inter-process lock that keeps two imports from writing one library at once (IMP-12, T-LIB-2).
juce::String importLockName (const juce::File& libraryRoot);

// The lock an import holds while it writes a library (IMP-12): a guard within this process (two plug-in instances in
// one DAW: on macOS the inter-process lock is per process and would let both in) plus the inter-process lock (other
// DAWs, the CLI).
class ImportLock
{
public:
    explicit ImportLock (const juce::File& libraryRoot);
    ~ImportLock();
    bool isHeld() const noexcept { return held; }

private:
    juce::String key;
    juce::InterProcessLock processLock;
    bool held = false, inProcess = false;
    JUCE_DECLARE_NON_COPYABLE (ImportLock)
};

struct WriteRequest
{
    juce::File libraryRoot;
    juce::File sourceRoot;
    const std::vector<SourceFile>* files = nullptr; // sources, for consolidation
    OutputMode mode = OutputMode::reference;
    double targetSampleRate = 0.0;           // consolidation target (0 = library rate)
    std::map<juce::String, int> micChannels; // target channels per mic (QA-05, MIC-05)
    std::set<juce::String> reusedSounds;     // incremental: sounds whose final paths are already set
    juce::String reportHtml;
    juce::String reportCsv;
    ProgressCallback progress;
    std::atomic<bool>* cancel = nullptr;
    int testCrashAfterFiles = -1; // test hook: stop like a crash after N audio files (T-IMP-8)
};

// Converts source-relative paths of new sounds into final paths (absolute sources, or consolidated copies),
// writes everything into a temporary sibling folder and swaps it into place.
juce::Result writeLibrary (library::LibraryDefinition& library, std::vector<library::SoundDefinition>& sounds,
                           const WriteRequest& request);

// Completes or rolls back a write that was interrupted by a crash, and removes stale temporary folders.
juce::Result recoverInterruptedWrite (const juce::File& libraryRoot);

juce::String soundManifestPath (const library::SoundDefinition& sound); // "Sounds/<Category>/<id>/sound.json"
} // namespace drumblend::importer
