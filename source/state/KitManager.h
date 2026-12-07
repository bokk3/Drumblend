#pragma once

#include "engine/KitSnapshot.h"
#include "library/LibraryModel.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <mutex>

// The kit on the non-audio side: which sound sits on which pad, pad settings, the kit mic slot table (LIB-14),
// loading sounds in the background and publishing snapshots to the engine (SPEC ENG-29). Thread-safe; never
// called from the audio thread. M6 adds presets, undo and migrations on top of this state.
namespace drumblend::state
{
enum class PadState
{
    empty,
    loading,
    ready,
    missing, // library or sound not found (LIB-12)
    error
};

struct PadStatus
{
    PadState state = PadState::empty;
    juce::String soundName;
    juce::String message;
};

struct LibraryInfo
{
    juce::File root;
    library::LibraryDefinition definition;
    library::LibraryIndexData index;
};

class KitManager : private juce::Timer
{
public:
    explicit KitManager (engine::SnapshotStore& snapshotStore);
    ~KitManager() override;

    // Kit state (part of the plug-in state).
    juce::ValueTree getState() const;
    void setState (const juce::ValueTree& kit);
    void resetToDefault();

    // Libraries.
    juce::Result openLibrary (const juce::File& root, LibraryInfo& info);

    // Pads.
    juce::Result assignSound (int pad, const juce::File& libraryRoot, const juce::String& soundId);
    void clearPad (int pad);
    PadStatus getPadStatus (int pad) const;
    juce::Array<int> getPadNotes (int pad) const;

    // Any pad property of the kit tree (see KitManager.cpp for names), e.g. "chokeGroup", "polyphony", "trigger".
    void setPadProperty (int pad, const juce::Identifier& property, const juce::var& value);
    juce::var getPadProperty (int pad, const juce::Identifier& property) const;

    juce::StringArray getMicSlotNames() const; // index = parameter slot

    bool isLoading() const noexcept { return pendingLoads.load() > 0; }
    bool waitUntilLoaded (int timeoutMs); // ST-09 (offline render) and tests
    double getLongestSoundSeconds() const noexcept { return longestSeconds.load(); }

    // Message thread timer does this at 4 Hz; tests call it directly.
    void collectGarbage() { store.collectGarbage(); }

private:
    void timerCallback() override { collectGarbage(); }

    juce::ValueTree padTree (int pad) const;
    void startLoading (int pad);
    void publishSnapshot();
    juce::Result assignMicSlots (const library::LibraryDefinition& library, const juce::StringArray& mics);
    int slotFor (const juce::String& key) const;
    const LibraryInfo* cachedLibrary (const juce::File& root);

    engine::SnapshotStore& store;
    mutable std::recursive_mutex lock;
    juce::ValueTree kit;
    std::array<engine::SoundData::Ptr, engine::numPads> loaded;
    std::array<PadStatus, engine::numPads> status;
    std::array<std::uint64_t, engine::numPads> loadTicket {};
    std::map<juce::String, LibraryInfo> libraries;
    std::uint32_t loadGeneration = 0;

    std::atomic<int> pendingLoads { 0 };
    std::atomic<double> longestSeconds { 0.0 };
    juce::WaitableEvent idle { true };
    juce::ThreadPool loader { juce::ThreadPoolOptions {}
                                  .withThreadName ("DrumBlend loader")
                                  .withNumberOfThreads (2)
                                  .withDesiredThreadPriority (juce::Thread::Priority::low) };
};

namespace kitIds
{
const juce::Identifier kit { "Kit" };
const juce::Identifier pad { "Pad" };
const juce::Identifier micSlots { "MicSlots" };
const juce::Identifier slot { "Slot" };
const juce::Identifier index { "index" };
const juce::Identifier key { "key" };
const juce::Identifier name { "name" };
const juce::Identifier seed { "seed" };
const juce::Identifier resetRoundRobinOnPlay { "resetRoundRobinOnPlay" };
const juce::Identifier libraryRoot { "libraryRoot" };
const juce::Identifier libraryId { "libraryId" };
const juce::Identifier soundId { "soundId" };
const juce::Identifier soundName { "soundName" };
const juce::Identifier notes { "notes" };
const juce::Identifier midiChannel { "midiChannel" };
const juce::Identifier chokeGroup { "chokeGroup" };
const juce::Identifier selfChoke { "selfChoke" };
const juce::Identifier chokeMs { "chokeMs" };
const juce::Identifier polyphony { "polyphony" };
const juce::Identifier trigger { "trigger" };
const juce::Identifier roundRobin { "roundRobin" };
const juce::Identifier alignment { "alignment" };
const juce::Identifier curve { "curve" };
const juce::Identifier fixedVelocity { "fixedVelocity" };
const juce::Identifier intraLayerDb { "intraLayerDb" };
const juce::Identifier extraRangeDb { "extraRangeDb" };
const juce::Identifier lockedLayer { "lockedLayer" };
const juce::Identifier holdMs { "holdMs" };
const juce::Identifier releaseMs { "releaseMs" };
} // namespace kitIds
} // namespace drumblend::state
