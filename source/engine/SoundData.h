#pragma once

#include "engine/Blend.h"
#include "engine/EngineTypes.h"
#include "library/LibraryModel.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <array>
#include <atomic>

// Decoded sample data of one sound, ready for playback (SPEC §7.3, §7.7). Immutable once published to the audio
// thread. Every buffer has `samplePadding` zeros on both sides, so interpolators can read around the edges.
namespace drumblend::engine
{
// One mic of one hit. RAM-resident implementation of the SampleSource of ENG-24.
struct MicAudio
{
    juce::AudioBuffer<float> audio; // 1 or 2 channels, padded
    juce::int64 length = 0;         // file samples, without padding
    double correctionOffset = 0.0;  // per-hit repair from the import (LIB-16), source samples
    float correctionGain = 1.0f;    // per-hit polarity x gain (LIB-16)
    bool present = false;

    int numChannels() const noexcept { return audio.getNumChannels(); }
    // Pointer to file sample 0 of a channel; valid indices are [-samplePadding, length + samplePadding).
    const float* channel (int ch) const noexcept
    {
        return audio.getReadPointer (std::min (ch, audio.getNumChannels() - 1)) + samplePadding;
    }
};

struct HitAudio
{
    std::array<MicAudio, maxMicsPerSound> mics; // index = sound mic index
    double sampleRate = 48000.0;
    juce::int64 startTrim = 0;
    juce::int64 onset = 0; // reference mic onset in file samples (PH-13)
    juce::int64 endFade = 0;
    juce::int64 length = 0; // longest mic
};

struct LayerAudio
{
    juce::String name;
    int velLo = 1;
    int velHi = 127;
    float gainDb = 0.0f;
    MicCovariance covariance; // library measurement for this layer (LIB-06); invalid = none
    std::vector<HitAudio> rr;
};

struct MicInfo
{
    juce::String id;
    float trimGain = 1.0f;
    int polarity = 1;
    double alignSamples = 0.0;
};

class SoundData : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<SoundData>;

    juce::String libraryId;
    juce::String soundId;
    juce::String name;
    juce::String category;
    std::vector<MicInfo> mics; // sound mic order
    std::vector<LayerAudio> layers;
    int referenceMic = 0; // sound mic index of the library's reference mic
    BlendLaw defaultBlendLaw = BlendLaw::smart;
    bool asRecordedAvailable = true;
    float interLayerStepDb = 0.0f;
    int recommendedPolyphony = 8;
    int recommendedChokeGroup = 0;
    double longestSeconds = 0.0;
    size_t bytes = 0;

    // Voices playing this sound. Changed on the audio thread only (ENG-30); read by the reclaimer.
    mutable std::atomic<int> activeVoices { 0 };

    int indexOfMic (const juce::String& micId) const;
};

// Loads a sound of a library into RAM (float32). Runs on a loader thread, never on the audio thread.
juce::Result loadSound (const juce::File& libraryRoot, const library::LibraryDefinition& library,
                        const library::SoundDefinition& definition, juce::AudioFormatManager& formats,
                        SoundData::Ptr& result, const std::atomic<bool>* cancel = nullptr);

// "linear" | "equalPower" | "compromise" | "smart" (library.json defaultBlendLaw, kit state).
BlendLaw blendLawFromString (const juce::String& text, BlendLaw fallback);

// Resolves a manifest path: absolute paths as they are, others relative to the library root.
juce::File resolveLibraryPath (const juce::File& libraryRoot, const juce::String& path);
} // namespace drumblend::engine
