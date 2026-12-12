#pragma once

#include "engine/SoundData.h"
#include "engine/Velocity.h"

#include <array>
#include <mutex>

// Everything the audio thread needs about the kit, except automatable parameters (SPEC ENG-29). Immutable after
// publishing; replaced as a whole by the message thread on every edit.
namespace drumblend::engine
{
// Per-layer blend override (VEL-15, MIX-09). Raw weights per kit mic slot, like the pad parameters.
struct LayerBlend
{
    bool overridden = false;
    std::array<float, 8> raw {};
};

struct PadConfig
{
    SoundData::Ptr sound; // nullptr = empty pad
    std::array<int, maxNotesPerPad> notes { -1, -1, -1, -1 };
    int midiChannel = 0; // 0 = omni (ENG-20)
    VelocityMap velocity;
    RoundRobinMode roundRobin = RoundRobinMode::cycle;
    TriggerMode trigger = TriggerMode::oneShot;
    AlignmentMode alignment = AlignmentMode::library;
    std::array<double, maxMicsPerSound> customAlign {}; // PH-09, source samples per sound mic (Custom mode)

    BlendMode blendMode = BlendMode::linked;
    BlendLaw blendLaw = BlendLaw::smart;
    std::array<LayerBlend, maxLayers> layerBlend {};
    // User polarity per sound mic, +1 / -1, including the pad's own polarity switch (PH-11). Applied through the
    // blend gain ramps, so toggling it during playback crossfades instead of clicking.
    std::array<float, maxMicsPerSound> polarity { 1, 1, 1, 1, 1, 1, 1, 1 };
    // Covariance for Smart when the timing differs from the library's (MIX-07): measured from the sound's audio,
    // used for every layer. Invalid = use the library's per-layer covariance.
    MicCovariance covariance;

    bool tightTiming = false; // PH-13 (forced on while the layer crossfade is on, VEL-14)
    float preRollMs = 1.0f;
    int polyphony = 8;
    int chokeGroup = 0;
    bool selfChoke = false;
    float chokeMs = 20.0f;
    float holdMs = 0.0f; // time at full level before Decay starts (ENG-13)
    float releaseMs = 200.0f;
    // Sound mic index -> kit mic slot (LIB-14); -1 = no slot.
    std::array<int, maxMicsPerSound> micSlot { -1, -1, -1, -1, -1, -1, -1, -1 };
    int output = 0;            // output bus (MXR-09): 0 = Main, k = Aux k+1
    int forcedRoundRobin = -1; // >= 0: always this take (previews of one hit, GUI-30/33); -1 = round robin
};

class KitSnapshot : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<KitSnapshot>;

    std::array<PadConfig, numPads> pads;
    std::uint32_t seed = 1;    // round-robin seed (VEL-10)
    std::uint64_t version = 0; // increases with every published snapshot
    bool resetRoundRobinOnPlay = true;
    std::uint32_t usedMicSlots = 0;   // bit s set = a loaded sound plays through kit mic slot s
    std::uint32_t purgedMicSlots = 0; // bit s set = kit mic slot s is manually purged (MXR-06, MEM-11)

    // Bit i set = pad i listens to this note.
    std::array<std::uint16_t, 128> padsForNote {};

    void buildNoteMap() noexcept;
};

// Hands snapshots to the audio thread without locks and frees them only when the audio thread no longer uses
// them (ENG-30). publish()/collectGarbage() run on non-audio threads; acquire() on the audio thread.
class SnapshotStore
{
public:
    SnapshotStore();

    void publish (KitSnapshot::Ptr snapshot);
    void collectGarbage();

    // Audio thread, once per block: the snapshot to use for this block.
    const KitSnapshot* acquire() noexcept;

    KitSnapshot::Ptr current() const;
    int numRetained() const;

private:
    std::atomic<KitSnapshot*> latest { nullptr };
    std::atomic<KitSnapshot*> inUse { nullptr };

    mutable std::mutex lock;
    std::vector<KitSnapshot::Ptr> snapshots; // owned: latest + not yet released
    std::vector<SoundData::Ptr> sounds;      // every sound ever published, until no voice plays it
    std::uint64_t nextVersion = 1;
};
} // namespace drumblend::engine
