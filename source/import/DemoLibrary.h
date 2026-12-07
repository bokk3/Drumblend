#pragma once

#include "library/LibraryModel.h"

#include <juce_audio_basics/juce_audio_basics.h>

// Synthetic multi-mic drum recordings with known ground truth, for tests and for trying the importer without real
// data. Hits are rendered from a continuous-time model (decaying partials + one reflection), so mic delays are exact
// at any sample rate. Each Breakage reproduces one editing mistake that an import check must catch (SPEC §6.8).
namespace drumblend::importer::demo
{
enum class Breakage
{
    none,
    individuallyTrimmed, // QA-01 + QA-02
    polarityFlip,        // QA-03
    normalisedPerFile,   // QA-04
    mixedSampleRates,    // QA-05
    clipping,            // QA-06
    dcOffset,            // QA-07
    truncatedAttack,     // QA-08
    longPreRoll,         // QA-08
    cutTail,             // QA-09
    missingMicFile,      // QA-10
    trimmedToTransient,  // QA-11
    silentFile,          // QA-12
    duplicateFile,       // QA-13
    corruptFile,         // QA-14
    tooShort,            // QA-15
    unparsedName,        // QA-16
    problematicName,     // QA-17
    movedMics            // QA-18
};

struct Mic
{
    juce::String token;
    double delayMs = 0.0;
    float gain = 1.0f;
    int polarity = 1;
    double lowpassHz = 0.0; // 0 = none
    double presenceDb = 0.0;
    double brightDb = 0.0;
};

struct Sound
{
    juce::String name;
    juce::String category;
    double fundamentalHz = 60.0;
    double decaySeconds = 0.08;
    double brightness = 1.0;
};

struct Spec
{
    std::vector<Mic> mics = defaultMics();
    std::vector<Sound> sounds = defaultSounds();
    int layers = 3;
    int roundRobins = 3;
    double sampleRate = 48000.0;
    int bitsPerSample = 24;
    double lengthSeconds = 0.6;
    double preRollMs = 3.0;
    juce::String naming { "{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}" };
    Breakage breakage = Breakage::none; // applied to the first sound (or as noted)
    juce::uint32 seed = 1;

    static std::vector<Mic> defaultMics();
    static std::vector<Sound> defaultSounds();
};

struct Result
{
    juce::File root;
    std::vector<juce::File> files;
    // Extra per-file time offset in samples (individuallyTrimmed), keyed "sound|layer|rr|mic" (0-based indices).
    std::map<juce::String, double> extraOffsets;
};

Result generate (const Spec& spec, const juce::File& folder);

// One mic of one hit (indices are 0-based). extraDelaySamples shifts the content later in the file.
juce::AudioBuffer<float> renderHit (const Spec& spec, int sound, int layer, int rr, int mic, double sampleRate,
                                    double extraDelaySamples = 0.0, double preRollMs = -1.0);

juce::String fileNameFor (const Spec& spec, int sound, int layer, int rr, int mic);

Breakage breakageFromString (const juce::String& name);
juce::StringArray breakageNames();
} // namespace drumblend::importer::demo
