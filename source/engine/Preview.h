#pragma once

#include "engine/KitSnapshot.h"
#include "engine/Mixer.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <atomic>

// Previews (SPEC GUI-42, GUI-33, PH-14): a hit is rendered on a background thread through a private DrumEngine, so a
// preview sounds exactly like the pad would (same blend law, alignment, polarity and interpolation), then played on
// the Main bus by a PreviewPlayer. The next preview interrupts the current one.
namespace drumblend::engine
{
struct PreviewRequest
{
    SoundData::Ptr sound;
    int velocity = 100;
    int layer = -1;     // >= 0: this layer regardless of the velocity
    int roundRobin = 0; // take within the layer
    BlendMode blendMode = BlendMode::linked;
    BlendLaw blendLaw = BlendLaw::smart;
    std::array<float, maxMicsPerSound> raw {}; // raw weights per sound mic (the layer's effective blend)
    std::array<float, maxMicsPerSound> polarity { 1, 1, 1, 1, 1, 1, 1, 1 };
    AlignmentMode alignment = AlignmentMode::library;
    std::array<double, maxMicsPerSound> customAlign {};
    MicCovariance covariance; // for Smart with custom timing; invalid = the library's
    bool tightTiming = false;
    PanLaw panLaw = PanLaw::minus3Db;
    float gainDb = -6.0f; // GUI-42: fixed trim
};

// Renders the whole hit (until the voice ends, at most maxSeconds) as stereo at the given rate. Non-audio thread.
juce::AudioBuffer<float> renderPreview (const PreviewRequest& request, double sampleRate, double maxSeconds = 10.0);

// Immutable rendered audio, shared between the message thread (waveform) and the audio thread (playback).
class PreviewClip : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<PreviewClip>;
    PreviewClip (juce::AudioBuffer<float> audioToUse, double rate)
        : audio (std::move (audioToUse))
        , sampleRate (rate)
    {
    }
    const juce::AudioBuffer<float> audio; // 2 channels
    const double sampleRate;
};

// Plays one clip at a time on the audio thread. Clips are only ever freed on the message thread (RT-04).
class PreviewPlayer
{
public:
    PreviewPlayer() = default;
    ~PreviewPlayer();

    // Message thread.
    void play (PreviewClip::Ptr clip);
    void stop();
    void collectGarbage();
    bool isPlaying() const noexcept { return playing.load() != nullptr; }

    // Audio thread: adds the current clip to the Main bus. right may equal left (mono Main: the average is added).
    void mix (float* left, float* right, int numSamples, double hostSampleRate) noexcept;

private:
    std::atomic<PreviewClip*> pending { nullptr };
    std::atomic<bool> stopRequested { false };
    std::atomic<PreviewClip*> playing { nullptr }; // audio thread's current clip (read by isPlaying)
    PreviewClip* current = nullptr;                // audio thread only
    juce::int64 position = 0;                      // audio thread only

    juce::AbstractFifo retiredFifo { 32 }; // audio -> message thread: clips the audio thread no longer uses
    std::array<PreviewClip*, 32> retired {};
    std::vector<PreviewClip::Ptr> owned; // message thread: every clip handed to the audio thread
    void retire (PreviewClip* clip) noexcept;
    void removeOwned (PreviewClip* clip);
};
} // namespace drumblend::engine
