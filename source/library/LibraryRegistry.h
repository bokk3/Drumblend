#pragma once

#include "library/LibraryModel.h"

#include <juce_events/juce_events.h>

#include <mutex>
#include <optional>
#include <vector>

// The per-machine library registry (SPEC LIB-20): libraries.json next to settings.json lists every library the user
// imported or added. One instance per process (SharedResourcePointer) tells every plug-in instance when it changes;
// other processes are noticed through the file's modification time, checked every 2 s on the message thread (LIB-19).
// A library whose folder cannot be reached stays listed as offline and comes back by itself (LIB-22).
namespace drumblend::library
{
struct RegistryEntry
{
    juce::String libraryId;
    juce::String name;
    juce::File root;                 // manifest folder (library.json, index.json)
    juce::StringArray sourceFolders; // where the recordings were imported from
    juce::String outputMode;         // "reference" | "consolidate"
    juce::StringArray mics;          // mic ids
    int soundCount = 0;
    juce::int64 bytes = 0; // audio the library uses (consolidated files, or the referenced source files)
    juce::String importDate;
    juce::String profile; // import profile used, if any
    bool online = true;   // the folder holds this library right now

    juce::String describe() const; // "12 sounds, 3 mics, 1.2 GB"
};

class LibraryRegistry final : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    LibraryRegistry(); // the default file, or the one set by useFileForTesting()
    explicit LibraryRegistry (juce::File file);
    ~LibraryRegistry() override;

    static juce::File defaultFile();
    static void useFileForTesting (const juce::File& file);

    std::vector<RegistryEntry> getEntries() const;
    std::optional<RegistryEntry> find (const juce::String& libraryId) const;
    std::optional<RegistryEntry> findByRoot (const juce::File& root) const;
    juce::StringArray getRoots() const; // every library folder, online or not

    // Reads the library at `root` (library.json, index.json, manifests) and adds or updates its entry. Any thread.
    juce::Result addOrUpdate (const juce::File& root, const juce::File& sourceFolder = {},
                              const juce::String& profile = {});
    void remove (const juce::String& libraryId);
    juce::Result rename (const juce::String& libraryId, const juce::String& newName); // also in library.json
    // MIC-10: edit mic display name, short name, colour, kind, default weight, reference mic and order without
    // re-importing; rejects ID or channel-count changes.
    juce::Result updateMicMetadata (const juce::String& libraryId, const std::vector<MicDefinition>& updatedMics,
                                    const juce::String& referenceMic);
    void setSourceFolder (const juce::String& libraryId, const juce::File& sourceFolder);

    juce::Result reload();
    juce::File getFile() const { return file; }

private:
    void timerCallback() override;
    juce::Result save();
    bool refreshOnline();

    const juce::File file;
    mutable std::mutex lock;
    std::vector<RegistryEntry> entries;
    juce::Time lastWrite;
};
} // namespace drumblend::library
