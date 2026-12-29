#pragma once

#include "engine/KitSnapshot.h"
#include "engine/PhaseAnalysis.h"
#include "library/LibraryModel.h"
#include "state/MemoryManager.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>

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
    partial, // partially loaded after allocation failure or corrupt hit (MEM-07, MEM-14)
    missing, // library or sound not found (LIB-12)
    error
};

struct PadStatus
{
    PadState state = PadState::empty;
    juce::String soundName;
    juce::String message;
    bool filesChanged = false; // MEM-14: source file size/mtime differs from manifest
    int failedHits = 0;        // MEM-07: hits skipped after bad_alloc or corrupt read
    float loadProgress = 0.0f; // 0..1 while loading (MEM-16, ST-08)
};

// Non-modal over-budget prompt payload when editor is open (SPEC MEM-05).
struct OverBudgetRequest
{
    size_t projectedBytes = 0;
    size_t budgetBytes = 0;
    size_t hardLimitBytes = 0;
    engine::StorageFormat currentFormat = engine::StorageFormat::float32;
    std::function<void()> loadAnyway;
    std::function<void (engine::StorageFormat)> switchFormat;
    std::function<void()> purgeUnusedMics;
    std::function<void (int)> limitRoundRobins;
    std::function<void()> cancel;
};

// Per-pad and per-mic memory breakdown for Settings and Status Bar (SPEC MEM-04, MEM-10).
struct MemoryBreakdown
{
    size_t processUsedBytes = 0;
    size_t kitUsedBytes = 0;
    size_t budgetBytes = 0;
    size_t physicalBytes = 0;
    bool pagingWarning = false;
    std::array<size_t, engine::numPads> padBytes {};
    std::array<size_t, 8> micSlotBytes {};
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

    // Kit state (part of the plug-in state). setState() reloads only pads whose sound changed; newKit = true (a kit
    // load: host state, preset) also resets the round robins (VEL-11), false is a restore (undo/redo).
    juce::ValueTree getState() const;
    void setState (const juce::ValueTree& kit, bool newKit = true);
    void resetToDefault();
    static juce::ValueTree makeDefaultKitTree();

    // Called after every user edit through this API (on the calling thread), never for loads or restores: undo (ST-10).
    std::function<void()> onUserEdit;

    // Portable sound references (LIB-18) and relink (LIB-12): libraries are looked for in these folders (the
    // per-machine list) when a pad's stored folder is missing or holds another library. Missing pads retry when the
    // list changes.
    void setKnownLibraryFolders (const juce::StringArray& folders);
    void retryMissing();
    // A library changed on disk (import, re-import, rename, removal: LIB-19): read the manifests again next time and
    // look for the missing pads once more.
    void refreshLibraries();
    // "3 pads were matched to library 'Studio A'" after pads were resolved by name or fingerprint; empty otherwise.
    juce::String getResolveMessage() const;

    // MIDI learn (ENG-23): CC -> parameter (ID), stored in the kit. channel 0 = any.
    struct CcMapping
    {
        int cc = -1;
        int channel = 0;
        juce::String parameterId;
    };
    std::vector<CcMapping> getCcMappings() const;
    void setCcMapping (int cc, int channel,
                       const juce::String& parameterId); // replaces mappings of that CC or parameter
    void removeCcMapping (const juce::String& parameterId);
    void setPadNotes (int pad, const juce::Array<int>& notes); // up to 4 notes (ENG-20)

    // Libraries.
    juce::Result openLibrary (const juce::File& root, LibraryInfo& info);
    // Cached library (opened on first use); false if the folder is not a library.
    bool getLibrary (const juce::File& root, LibraryInfo& info);
    // Library version from the in-memory cache (no file I/O; ST-01/ST-02).
    juce::String getLibraryVersion (const juce::File& root) const;
    // Loads a sound that is not on a pad (Browser preview). Any non-audio thread; nullptr on failure.
    engine::SoundData::Ptr loadSound (const juce::File& root, const juce::String& soundId);

    // Pads.
    juce::Result assignSound (int pad, const juce::File& libraryRoot, const juce::String& soundId);
    int assignSounds (const juce::File& libraryRoot, const std::vector<std::pair<int, juce::String>>& assignments);
    void clearPad (int pad);
    PadStatus getPadStatus (int pad) const;
    juce::Array<int> getPadNotes (int pad) const;

    // Any pad property of the kit tree (see KitManager.cpp for names), e.g. "chokeGroup", "polyphony", "trigger".
    void setPadProperty (int pad, const juce::Identifier& property, const juce::var& value);
    juce::var getPadProperty (int pad, const juce::Identifier& property) const;

    juce::StringArray getMicSlotNames() const;                                       // index = parameter slot
    int getMicSlot (const juce::String& libraryId, const juce::String& micId) const; // -1 = none

    // Kit mic slot table for the GUI (LIB-14): identity from library.json; `used` = a loaded sound plays through it.
    struct MicSlotInfo
    {
        juce::String name, shortName;
        juce::Colour colour; // transparent = none given (the GUI uses its fallback colour)
        bool assigned = false;
        bool used = false;
        bool stereo = false;
        bool purged = false; // MXR-06 / MEM-11: manually unloaded from RAM
    };
    std::array<MicSlotInfo, 8> getMicSlots() const;

    // Manual mic purge (SPEC MXR-06, MEM-11): unloads that mic's audio from RAM on all pads; never automatic.
    void setMicSlotPurged (int slot, bool purged);
    bool isMicSlotPurged (int slot) const;
    void purgeMicSlots (const std::vector<int>& slots);

    // The loaded sound's mics: id and kit mic slot (-1 = none), in sound mic order. Empty while not loaded.
    struct PadMic
    {
        juce::String id;
        int slot = -1;
        double librarySamples = 0.0; // library alignment (PH-08)
    };
    std::vector<PadMic> getPadMics (int pad) const;
    int getPadNumLayers (int pad) const;
    juce::String getPadCategory (int pad) const;

    // Phase (SPEC §10). Polarity flips are relative to the library polarity (PH-11). Setting a mic's offset switches
    // the pad to Custom alignment, starting every other mic from the offset it had (PH-09).
    void setMicPolarityFlipped (int pad, const juce::String& micId, bool flipped);
    bool isMicPolarityFlipped (int pad, const juce::String& micId) const;
    void setMicAlignment (int pad, const juce::String& micId, double sourceSamples);
    // Offsets in effect for the pad's alignment mode, sound mic order (source samples).
    std::array<double, engine::maxMicsPerSound> getEffectiveAlignment (int pad) const;

    // Auto-align (§10.5) on the loaded sound; applies confident results as Custom alignment and polarity flips.
    // Runs on the calling thread (not the message thread for long sounds): the GUI calls it in the background.
    // referenceMic: sound mic index (-1 = the library's reference mic).
    engine::AlignmentAnalysis autoAlign (int pad, int layer = -1, engine::AlignBy by = engine::AlignBy::correlation,
                                         int referenceMic = -1);

    // Per-layer blend override (VEL-15, MIX-09): raw weights per kit mic slot; nullopt = Inherit.
    void setLayerBlend (int pad, int layer, const std::optional<std::array<float, 8>>& raw);
    std::optional<std::array<float, 8>> getLayerBlend (int pad, int layer) const;

    // Velocity zones (VEL-03..05): per layer (lo, hi) in shaped velocity; empty = the library's ranges.
    std::vector<std::pair<int, int>> getLibraryZones (int pad) const;
    std::vector<std::pair<int, int>> getZones (int pad) const; // in effect (custom or library), before disabling
    void setZones (int pad, const std::vector<std::pair<int, int>>& zones); // empty = reset to library
    std::vector<bool> getLayerEnabled (int pad) const;                      // one entry per layer
    void setLayerEnabled (int pad, int layer, bool enabled);
    juce::StringArray getLayerNames (int pad) const;

    // The loaded sound (immutable sample data) for waveform views and previews; nullptr while not loaded.
    engine::SoundData::Ptr getPadSound (int pad) const;
    // Covariance Smart uses for the pad's current timing (MIX-07), or the library's for that layer.
    engine::MicCovariance getCovariance (int pad, int layer) const;
    // Sample memory of the loaded sounds (each sound counted once).
    size_t getLoadedBytes() const;
    MemoryBreakdown getMemoryBreakdown() const;

    // Memory settings & budget (SPEC MEM-02..08, MEM-12, MEM-16).
    void setStorageFormat (engine::StorageFormat format);
    engine::StorageFormat getStorageFormat() const noexcept { return storageFormat.load(); }
    void setMemoryBudgetBytes (size_t bytes); // 0 = automatic 50 % physical RAM (min 1 GB)
    size_t getEffectiveBudgetBytes() const noexcept;
    void setOverBudgetPolicy (engine::OverBudgetPolicy policy) noexcept { overBudgetPolicy.store (policy); }
    void setMaxRoundRobinsOverride (int maxRr); // 0 = all RRs
    int getMaxRoundRobinsOverride() const noexcept { return maxRrOverride.load(); }

    // Pre-load estimates computed from manifests without reading audio (MEM-03, MEM-08, T-MEM-2, T-MEM-5).
    size_t estimateSoundLoadBytes (const juce::File& root, const juce::String& soundId, engine::StorageFormat fmt,
                                   int maxRr = 0);
    size_t estimateKitSwitchPeakBytes (const juce::ValueTree& targetKit, engine::StorageFormat fmt, int maxRr = 0);

    // Editor callbacks for MEM-05 over-budget dialog and MEM-06 banner when loaded headless.
    std::function<void (OverBudgetRequest)> onOverBudget;
    std::function<std::vector<int>()> findUnusedMicSlots; // slots at 0 % on every pad (MEM-05)
    std::function<void (engine::StorageFormat)> onCompactFormatChosen;
    juce::String getMemoryBanner() const;
    void clearMemoryBanner();

    // Load priority (MEM-16): pads triggered most recently load first, then by pad index.
    void notePadTriggered (int pad) noexcept;
    std::vector<int> computeLoadOrder (const std::vector<int>& pads) const;

    // Copy / paste a whole pad (sound and settings); the target keeps its index.
    juce::ValueTree copyPad (int pad) const;
    void pastePad (int pad, const juce::ValueTree& source);

    // Global setting (§13.4), applied to the kit; also re-applied after a state restore.
    void setResetRoundRobinOnPlay (bool reset);

    // Increases with every kit edit and load-state change: the GUI refreshes when it moves.
    std::uint32_t getChangeCount() const noexcept { return changeCount.load(); }

    bool isLoading() const noexcept { return pendingLoads.load() > 0; }
    bool waitUntilLoaded (int timeoutMs); // ST-09 (offline render) and tests
    double getLongestSoundSeconds() const noexcept { return longestSeconds.load(); }

    // Message thread timer does this at 4 Hz; tests call it directly.
    void collectGarbage()
    {
        store.collectGarbage();
        memoryManager->pruneUnused();
    }

private:
    void timerCallback() override { collectGarbage(); }

    juce::ValueTree padTree (int pad) const;
    juce::ValueTree midiLearnTree() const;
    void userEdit();
    struct Resolved
    {
        juce::File root;
        juce::String libraryId, soundId;
    };
    std::optional<Resolved> resolveSound (const juce::File& root, const juce::String& libraryId,
                                          const juce::String& libraryName, const juce::String& soundId,
                                          const juce::String& fingerprint);
    const std::map<juce::String, juce::String>& fingerprintIndex (const juce::File& root);
    void remapMicSlots (const juce::String& fromLibrary, const juce::String& toLibrary);
    void applyStateNow (const juce::ValueTree& newKit, bool isNewKit, engine::StorageFormat loadFormat, int loadMaxRr,
                        bool holdLoads = false);
    // True when a kit change leaves this pad's audio as it is; previousPad is the pad's tree before the change.
    bool keepsAudioLocked (int pad, const juce::ValueTree& previousPad, const juce::ValueTree& newPad, bool isNewKit,
                           bool purgeChanged, engine::StorageFormat loadFormat) const;
    size_t estimateNewBytesLocked (const juce::ValueTree& targetKit, engine::StorageFormat fmt, int maxRr,
                                   const std::array<bool, engine::numPads>& skipPads, bool allowDiskRead = true);
    size_t estimateLoadBytes (const juce::ValueTree& newKit, bool isNewKit, engine::StorageFormat fmt, int maxRr);
    size_t totalReservedBytes() const noexcept;
    size_t totalReservedBytesLocked() const noexcept;
    const library::SoundDefinition*
    cachedSoundDefinitionLocked (const juce::File& root, const library::IndexEntry& entry, bool allowDiskRead = true);
    void loadHeldPads (engine::StorageFormat loadFormat, int loadMaxRr);
    juce::Result assignSoundNow (int pad, const juce::File& libraryRoot, const juce::String& soundId,
                                 engine::StorageFormat loadFormat, int loadMaxRr);
    juce::StringArray purgedMicsForLibraryLocked (const juce::String& libraryId) const;
    void reloadAllAssignedPadsLocked();
    void startLoading (int pad, engine::StorageFormat loadFormat, int loadMaxRr);
    void startLoading (int pad) { startLoading (pad, storageFormat.load(), maxRrOverride.load()); }
    void publishSnapshot();
    juce::Result assignMicSlots (const library::LibraryDefinition& library, const juce::StringArray& mics);
    juce::ValueTree micNode (int pad, const juce::String& micId, bool create);
    juce::ValueTree layerNode (int pad, int layer, bool create);
    std::array<double, engine::maxMicsPerSound> effectiveAlignmentLocked (int pad) const;
    void updateCovariance (int pad, engine::PadConfig& config);
    void beginJob();
    void endJob();
    int slotFor (const juce::String& key) const;
    int slotForMic (const juce::String& libraryId, const juce::String& micId, int channels = 0) const;
    const LibraryInfo* cachedLibrary (const juce::File& root);

    engine::SnapshotStore& store;
    juce::SharedResourcePointer<MemoryManager> memoryManager;
    mutable std::recursive_mutex lock;
    juce::ValueTree kit;
    std::array<engine::SoundData::Ptr, engine::numPads> loaded;
    std::array<PadStatus, engine::numPads> status;
    std::array<std::uint64_t, engine::numPads> loadTicket {};
    std::array<size_t, engine::numPads> reservedBytes {}; // estimated bytes for queued background loads (AUD-5)
    std::array<bool, engine::numPads> held {}; // sound not loaded: the over-budget prompt was not accepted (MEM-05)
    std::array<std::atomic<std::uint64_t>, engine::numPads> lastTriggerSeq {};
    std::atomic<std::uint64_t> triggerCounter { 0 };
    std::map<juce::String, LibraryInfo> libraries;
    std::map<juce::String, library::SoundDefinition>
        soundDefinitions; // cached manifests to avoid repeat disk I/O (AUD-7)
    std::map<juce::String, std::map<juce::String, juce::String>> fingerprints; // library root -> fingerprint -> sound
    juce::StringArray knownFolders;
    juce::String resolveMessage;
    juce::String memoryBanner;
    std::map<juce::String, int> resolvedCounts; // library name -> pads matched by name or fingerprint
    std::uint32_t loadGeneration = 0;
    std::atomic<engine::StorageFormat> storageFormat { engine::StorageFormat::float32 };
    std::atomic<size_t> memoryBudgetBytes { 0 };
    std::atomic<engine::OverBudgetPolicy> overBudgetPolicy { engine::OverBudgetPolicy::reduceRrThenInt16 };
    std::atomic<int> maxRrOverride { 0 };

    // MIX-07: covariance measured for the pad's current timing, computed in the background.
    struct CovarianceCache
    {
        const engine::SoundData* sound = nullptr;
        juce::String key, pendingKey;
        engine::MicCovariance covariance;
    };
    std::array<CovarianceCache, engine::numPads> covarianceCache;

    std::atomic<int> pendingLoads { 0 };
    std::atomic<std::uint32_t> changeCount { 0 };
    std::atomic<bool> resetRoundRobinSetting { true };
    std::atomic<double> longestSeconds { 0.0 };
    mutable std::mutex idleLock;
    std::condition_variable idleCv;
    juce::ThreadPool loader { juce::ThreadPoolOptions {}
                                  .withThreadName ("DrumBlend loader")
                                  .withNumberOfThreads (std::clamp (juce::SystemStats::getNumCpus() - 1, 2, 8))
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
const juce::Identifier shortName { "short" };
const juce::Identifier channels { "channels" };
const juce::Identifier purged { "purged" }; // MXR-06 / MEM-11 manual mic purge, bool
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
const juce::Identifier blendMode { "blendMode" };     // "linked" | "free"
const juce::Identifier blendLaw { "blendLaw" };       // "library" | "linear" | "equalPower" | "compromise" | "smart"
const juce::Identifier polarity { "polarity" };       // pad polarity switch (PH-11), bool
const juce::Identifier tightTiming { "tightTiming" }; // PH-13, bool
const juce::Identifier preRollMs { "preRollMs" };
const juce::Identifier crossfade { "crossfade" };           // VEL-13 width in velocity steps
const juce::Identifier output { "output" };                 // MXR-09 output bus: 0 = Main, k = Aux k+1
const juce::Identifier padName { "padName" };               // user name of the pad (empty = from the sound)
const juce::Identifier colour { "colour" };                 // pad colour, "#RRGGBB" (empty = default)
const juce::Identifier zones { "zones" };                   // VEL-04 custom zones "lo-hi lo-hi ..." (empty = library)
const juce::Identifier disabledLayers { "disabledLayers" }; // VEL-05 "0 3 ..."
const juce::Identifier velMin { "velMin" };                 // VEL-01 vMin
const juce::Identifier velMax { "velMax" };                 // VEL-01 vMax
const juce::Identifier libraryName { "libraryName" };       // LIB-18 portable reference
const juce::Identifier fingerprint { "fingerprint" };       // LIB-18: SHA-256 of the reference mic, loudest layer, RR 1
const juce::Identifier midiLearn { "MidiLearn" };           // ENG-23: <Cc cc channel param/>
const juce::Identifier cc { "Cc" };
const juce::Identifier ccNumber { "cc" };
const juce::Identifier parameter { "param" };
// Pad children: <Mic id flip align/> per sound mic, <Layer index override weights/> per layer.
const juce::Identifier mic { "Mic" };
const juce::Identifier id { "id" };
const juce::Identifier flip { "flip" };
const juce::Identifier align { "align" };
const juce::Identifier layer { "Layer" };
const juce::Identifier overridden { "override" };
const juce::Identifier weights { "weights" };
} // namespace kitIds
} // namespace drumblend::state
