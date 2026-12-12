#pragma once

#include "engine/Blend.h"
#include "engine/EngineTypes.h"
#include "library/LibraryModel.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

// Decoded sample data of one sound, ready for playback (SPEC §7.3, §7.7). Immutable once published to the audio
// thread. Every buffer has `samplePadding` zeros on both sides, so interpolators can read around the edges.
namespace drumblend::engine
{
// One mic of one hit. RAM-resident implementation of the SampleSource of ENG-24, supporting Float32, packed Int24
// and TPDF-dithered Int16 (MEM-02).
struct MicAudio
{
    std::vector<std::uint8_t> storage; // planar: ch * totalFrames * bytesPerSample(format)
    StorageFormat format = StorageFormat::float32;
    int channels = 0;
    juce::int64 length = 0;        // file samples, without padding
    juce::int64 totalFrames = 0;   // length + 2 * samplePadding
    double correctionOffset = 0.0; // per-hit repair from the import (LIB-16), source samples
    float correctionGain = 1.0f;   // per-hit polarity x gain (LIB-16)
    bool present = false;

    int numChannels() const noexcept { return channels; }
    size_t allocatedBytes() const noexcept { return storage.size(); }

    // Pointer to sample 0 of a channel when format == float32; valid indices are [-samplePadding, length +
    // samplePadding).
    const float* channelFloat (int ch) const noexcept
    {
        const auto c = std::clamp (ch, 0, std::max (0, channels - 1));
        return static_cast<const float*> (static_cast<const void*> (storage.data())) +
               static_cast<size_t> (c) * static_cast<size_t> (totalFrames) + samplePadding;
    }

    // Pointer to sample 0 of a channel when format == int16; valid indices are [-samplePadding, length +
    // samplePadding).
    const std::int16_t* channelInt16 (int ch) const noexcept
    {
        const auto c = std::clamp (ch, 0, std::max (0, channels - 1));
        return static_cast<const std::int16_t*> (static_cast<const void*> (storage.data())) +
               static_cast<size_t> (c) * static_cast<size_t> (totalFrames) + samplePadding;
    }

    // Raw channel base byte pointer (points to sample -samplePadding).
    const std::uint8_t* channelBytes (int ch) const noexcept
    {
        const auto c = std::clamp (ch, 0, std::max (0, channels - 1));
        return storage.data() + static_cast<size_t> (c) * static_cast<size_t> (totalFrames) * bytesPerSample (format);
    }

    // Format-agnostic sample read (MEM-02). Valid for [-samplePadding, length + samplePadding); 0 outside.
    float sample (int ch, juce::int64 index) const noexcept
    {
        if (! present || channels <= 0 || index < -samplePadding || index >= length + samplePadding)
            return 0.0f;
        const auto offset = static_cast<size_t> (index + samplePadding);
        const auto* base = channelBytes (ch);
        switch (format)
        {
            case StorageFormat::float32:
                return static_cast<const float*> (static_cast<const void*> (base))[offset];
            case StorageFormat::int24:
            {
                const auto* p = base + offset * 3;
                const std::int32_t raw = static_cast<std::int32_t> (
                    static_cast<std::uint32_t> (p[0]) | (static_cast<std::uint32_t> (p[1]) << 8) |
                    (static_cast<std::uint32_t> (p[2]) << 16) | ((p[2] & 0x80u) != 0 ? 0xff000000u : 0u));
                return static_cast<float> (raw) * (1.0f / 8388608.0f);
            }
            case StorageFormat::int16:
            {
                const auto raw = static_cast<const std::int16_t*> (static_cast<const void*> (base))[offset];
                return static_cast<float> (raw) * (1.0f / 32768.0f);
            }
        }
        return 0.0f;
    }

    // Decodes channel (or all channels if channel < 0) without padding into a float buffer (non-audio threads).
    juce::AudioBuffer<float> copyToBuffer (int channel = -1) const;
    float peakMagnitude() const noexcept;

    // Encodes a padded float buffer (numSamples == fileLength + 2 * samplePadding) into `fmt` and prefaults pages
    // (MEM-02, MEM-10). May throw std::bad_alloc (caught by loader, MEM-07).
    void encodeFromPadded (const juce::AudioBuffer<float>& padded, juce::int64 fileLength, StorageFormat fmt,
                           std::uint32_t ditherSeed = 1);
};

struct HitAudio
{
    std::array<MicAudio, maxMicsPerSound> mics; // index = sound mic index
    double sampleRate = 48000.0;
    juce::int64 startTrim = 0;
    juce::int64 onset = 0; // reference mic onset in file samples (PH-13)
    juce::int64 endFade = 0;
    juce::int64 length = 0; // longest mic
    bool loaded = true;     // false when a hit failed to load (MEM-07/MEM-09)
};

struct LayerAudio
{
    juce::String name;
    int velLo = 1;
    int velHi = 127;
    float gainDb = 0.0f;
    MicCovariance covariance; // library measurement for this layer (LIB-06); invalid = none
    std::vector<HitAudio> rr;

    bool hasLoadedHit() const noexcept
    {
        for (const auto& h : rr)
            if (h.loaded && h.length > 0)
                return true;
        return false;
    }
};

struct MicInfo
{
    juce::String id;
    float trimGain = 1.0f;
    int polarity = 1;
    double alignSamples = 0.0;
    bool loaded = true; // false if purged or missing on every hit (MEM-09, MEM-11)
};

class SoundData : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<SoundData>;

    ~SoundData() override;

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
    StorageFormat storageFormat = StorageFormat::float32;
    size_t bytes = 0;
    std::array<size_t, maxMicsPerSound> micBytes {}; // RAM bytes per sound mic (MEM-04)

    // Edge-case load flags (MEM-07, MEM-14).
    bool partiallyLoaded = false;
    bool filesChanged = false;
    bool filesMissingOrCorrupt = false;
    int failedHits = 0;

    // Voices playing this sound. Changed on the audio thread only (ENG-30); read by the reclaimer.
    mutable std::atomic<int> activeVoices { 0 };

    int indexOfMic (const juce::String& micId) const;
    void setAllocatedBytes (size_t newBytes) noexcept;

    // Process-wide live sample bytes across all SoundData instances (MEM-04, MEM-08, MEM-12).
    static size_t processAllocatedBytes() noexcept;
};

struct LoadOptions
{
    StorageFormat format = StorageFormat::float32;
    juce::StringArray purgedMics; // mic IDs to skip loading (MEM-01, MEM-11, MXR-06)
    int maxRoundRobins = 0;       // 0 = all; > 0 = cap RRs per layer (MEM-05, MEM-06)
    std::function<void (int done, int total)> onProgress;
};

// Exact pre-load memory requirement computed from the manifest alone without opening audio files (MEM-03, T-MEM-2).
size_t estimateSoundBytes (const library::LibraryDefinition& library, const library::SoundDefinition& definition,
                           StorageFormat format = StorageFormat::float32, const juce::StringArray& purgedMics = {},
                           int maxRoundRobins = 0) noexcept;

// Loads a sound of a library into RAM. Runs on a loader thread, never on the audio thread.
juce::Result loadSound (const juce::File& libraryRoot, const library::LibraryDefinition& library,
                        const library::SoundDefinition& definition, juce::AudioFormatManager& formats,
                        SoundData::Ptr& result, const LoadOptions& options, const std::atomic<bool>* cancel = nullptr);

juce::Result loadSound (const juce::File& libraryRoot, const library::LibraryDefinition& library,
                        const library::SoundDefinition& definition, juce::AudioFormatManager& formats,
                        SoundData::Ptr& result, const std::atomic<bool>* cancel = nullptr);

// Test hook for T-MEM-1: fail the Nth hit-group buffer allocation (1-based; 0 disables injection).
void setAllocationFailureForTesting (int failOnNthAllocation) noexcept;

// "linear" | "equalPower" | "compromise" | "smart" (library.json defaultBlendLaw, kit state).
BlendLaw blendLawFromString (const juce::String& text, BlendLaw fallback);

// Resolves a manifest path: absolute paths as they are, others relative to the library root.
juce::File resolveLibraryPath (const juce::File& libraryRoot, const juce::String& path);
} // namespace drumblend::engine
