#pragma once

#include "engine/Preview.h"
#include "state/KitManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <mutex>

// Renders previews in the background and hands them to the PreviewPlayer (SPEC GUI-33, GUI-40..42, PH-14).
// Message thread API; the render runs on its own low-priority thread.
namespace drumblend::state
{
struct PadPreview
{
    int pad = 0;
    int layer = -1; // -1: by velocity
    int roundRobin = 0;
    int velocity = 100;
    int soloMic = -1;        // sound mic index: only this mic (Align view "Ref only"); -1 = the pad's blend
    bool asRecorded = false; // GUI-33 A/B: As recorded, level-matched to the current alignment
};

struct SoundPreview
{
    juce::File libraryRoot;
    juce::String soundId;
    int layer = -1;
    int velocity = 100;
    int soloMic = -1; // sound mic index; -1 = the library's default blend
};

class PreviewService : private juce::AsyncUpdater
{
public:
    PreviewService (KitManager& kit, juce::AudioProcessorValueTreeState& parameters, engine::PreviewPlayer& player);
    ~PreviewService() override;

    // Host sample rate and pan law to render for (set by the processor).
    void setRenderSettings (double sampleRate, engine::PanLaw panLaw);

    void previewPad (const PadPreview& preview);
    void previewSound (const SoundPreview& preview);
    // A sound already in memory (the Import Wizard's Review, GUI-55): one take, all mics equally or one mic alone.
    void previewLoaded (engine::SoundData::Ptr sound, int layer, int roundRobin, int soloMic);
    void stop();

    // The last rendered clip (waveform in the Browser) and a counter that moves with every new clip.
    engine::PreviewClip::Ptr getLastClip() const;
    std::uint32_t getClipCount() const noexcept { return clipCount.load(); }
    // The sound the last browser preview loaded (mic names, layers); nullptr before the first one.
    engine::SoundData::Ptr getLastPreviewSound() const;

    // Runs pending jobs to completion (tests).
    bool waitForIdle (int timeoutMs);

private:
    void handleAsyncUpdate() override;
    void render (engine::PreviewRequest request, engine::PreviewRequest matchTo, std::uint32_t ticket);

    KitManager& kit;
    juce::AudioProcessorValueTreeState& parameters;
    engine::PreviewPlayer& player;

    mutable std::mutex lock;
    double sampleRate = 48000.0;
    engine::PanLaw panLaw = engine::PanLaw::minus3Db;
    engine::PreviewClip::Ptr lastClip, readyClip;
    engine::SoundData::Ptr browserSound; // cache: the last sound loaded for a browser preview
    juce::String browserKey;
    std::atomic<std::uint32_t> ticket { 0 };
    std::atomic<std::uint32_t> clipCount { 0 };
    juce::ThreadPool pool { juce::ThreadPoolOptions {}
                                .withThreadName ("DrumBlend preview")
                                .withNumberOfThreads (1)
                                .withDesiredThreadPriority (juce::Thread::Priority::low) };
};
} // namespace drumblend::state
