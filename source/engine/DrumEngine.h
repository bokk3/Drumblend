#pragma once

#include "engine/KitSnapshot.h"
#include "engine/Voice.h"

#include <juce_audio_basics/juce_audio_basics.h>

// The playback engine (SPEC §7). process() runs on the audio thread and is real-time safe (§15.1): no allocation,
// no locks, no I/O. Everything is allocated in prepare().
namespace drumblend::engine
{
// Automatable parameters the engine reads (raw values from the parameter state).
struct PadParameterRefs
{
    std::atomic<float>* level = nullptr;
    std::atomic<float>* tune = nullptr;
    std::atomic<float>* fine = nullptr;
    std::atomic<float>* start = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* decay = nullptr;
    std::array<std::atomic<float>*, 8> micWeight {};
};

struct EngineParameterRefs
{
    std::array<PadParameterRefs, numPads> pads {};
    std::atomic<float>* masterLevel = nullptr;
};

class DrumEngine
{
public:
    explicit DrumEngine (SnapshotStore& snapshotStore);

    void bindParameters (const EngineParameterRefs& refs) noexcept { parameters = refs; }

    // Non-audio thread. maxVoices is the voice limit (ENG-06); a few extra slots hold voices that are fading out.
    void prepare (double sampleRate, int maximumBlockSize, int maxVoices = defaultMaxVoices);
    void releaseResources();

    // Audio thread. Renders into the first two channels of `output` (overwritten); other channels are untouched.
    void process (juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi, bool transportPlaying,
                  bool offline) noexcept;

    // Any non-audio thread (GUI): play a pad on the next block (ENG-22). Returns false if the queue is full.
    bool audition (int pad, int velocity) noexcept;

    void setRealtimeQuality (InterpolationQuality q) noexcept { realtimeQuality.store (q); }
    void setOfflineQuality (InterpolationQuality q) noexcept { offlineQuality.store (q); }
    void setStealFadeMs (float ms) noexcept { stealFadeMs.store (std::clamp (ms, 1.0f, 20.0f)); }

    int getActiveVoiceCount() const noexcept { return activeVoiceCount.load (std::memory_order_relaxed); }

    // For the GUI: how often each pad was triggered and with which velocity (pad flash, GUI-10).
    struct PadActivity
    {
        std::atomic<std::uint32_t> triggers { 0 };
        std::atomic<int> velocity { 0 };
    };
    const PadActivity& getPadActivity (int pad) const noexcept { return activity[static_cast<size_t> (pad)]; }

private:
    void renderRange (float* outL, float* outR, int numSamples, InterpolationQuality quality) noexcept;
    void handle (const juce::MidiMessage& message) noexcept;
    void noteOn (int pad, int note, int velocity) noexcept;
    void startVoice (int pad, int note, int layer, float gain) noexcept;
    void noteOff (int note, int channel) noexcept;
    Voice* allocateVoice() noexcept;
    // Blend gain targets of one (pad, layer) per kit mic slot: blend law, Smart, user polarity, pad level, master.
    void computeTargets (int pad, int layer, std::array<float, 8>& targets) const noexcept;
    void snapGains (int pad, int layer) noexcept;
    float parameterValue (std::atomic<float>* p, float fallback) const noexcept;
    void resetRoundRobins (std::uint32_t seed) noexcept;
    bool layerIsSounding (int pad, int layer) const noexcept;

    SnapshotStore& store;
    EngineParameterRefs parameters;
    const KitSnapshot* snapshot = nullptr;

    double sampleRate = 48000.0;
    int maxBlock = 512;
    int voiceLimit = defaultMaxVoices;
    std::vector<Voice> voices;
    std::vector<float> envelopeScratch, gainScratch;
    std::uint64_t nextAge = 1;

    // Blend gains per (pad, layer, kit mic slot). Only layers with a playing voice are updated; a layer that starts
    // sounding from silence snaps to its targets (ENG-02), so the result never depends on earlier blocks.
    std::array<std::array<std::array<GainRamp, 8>, maxLayers>, numPads> blendGain;
    juce::int64 rampSamples = 480;

    std::array<std::array<RoundRobin, maxLayers>, numPads> roundRobin;
    std::uint32_t roundRobinSeed = 0;
    bool wasPlaying = false;

    juce::AbstractFifo auditionFifo { 64 };
    std::array<std::pair<int, int>, 64> auditionQueue {};

    std::atomic<InterpolationQuality> realtimeQuality { InterpolationQuality::standard };
    std::atomic<InterpolationQuality> offlineQuality { InterpolationQuality::ultra };
    std::atomic<float> stealFadeMs { 5.0f };
    std::atomic<int> activeVoiceCount { 0 };
    std::array<PadActivity, numPads> activity;
};
} // namespace drumblend::engine
