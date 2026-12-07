#pragma once

// Hand-made fixture libraries for render tests (shared by PhaseTests and MixerTests).

#include "EngineRig.h"

namespace drumblend::enginetest
{
// A hand-made library: one sound, one layer, mono or stereo mics, exact calibration values. Lets a test control timing
// and polarity to the sub-sample, which an import would only measure.
struct FixtureMic
{
    juce::String id;
    double alignSamples = 0.0;
    int polarity = 1;
    float trimDb = 0.0f;
};

struct FixtureHit
{
    std::vector<juce::AudioBuffer<float>> mics; // one buffer per FixtureMic (1 channel = mono mic, 2 = stereo)
    juce::int64 onset = 0;
};

inline bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (
        stream, juce::AudioFormatWriterOptions {}
                    .withSampleRate (rate)
                    .withNumChannels (audio.getNumChannels())
                    .withBitsPerSample (32)
                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

inline void writeFixture (const juce::File& root, double rate, const std::vector<FixtureMic>& mics,
                          const std::vector<FixtureHit>& hits, const std::vector<std::vector<float>>& covariance = {})
{
    library::LibraryDefinition lib;
    lib.id = "fixture-library";
    lib.name = "Fixture";
    lib.version = "1";
    lib.sampleRate = rate;
    lib.referenceMic = mics.front().id;

    library::SoundDefinition sound;
    sound.id = "Fixture";
    sound.name = "Fixture";
    sound.category = "Test";

    for (size_t m = 0; m < mics.size(); ++m)
    {
        library::MicDefinition mic;
        mic.id = mics[m].id;
        mic.name = mics[m].id;
        mic.shortName = mics[m].id;
        mic.colour = juce::Colours::grey;
        mic.channels = hits.empty() ? 1 : hits.front().mics[m].getNumChannels();
        mic.defaultWeight = m == 0 ? 1.0f : 0.0f;
        lib.mics.push_back (mic);
        sound.mics.add (mics[m].id);

        library::MicCalibration calibration;
        calibration.alignSamples = mics[m].alignSamples;
        calibration.polarity = mics[m].polarity;
        calibration.alignConfidence = 1.0f;
        calibration.trimDb = mics[m].trimDb;
        sound.calibration[mics[m].id] = calibration;
    }

    library::LayerDefinition layer;
    layer.name = "all";
    layer.covariance = covariance;
    for (size_t h = 0; h < hits.size(); ++h)
    {
        library::HitDefinition hit;
        hit.index = static_cast<int> (h);
        hit.onsetSample = hits[h].onset;
        for (size_t m = 0; m < mics.size(); ++m)
        {
            const auto path = "Test/Fixture/" + mics[m].id + "_rr" + juce::String (h + 1) + ".wav";
            REQUIRE (writeWav (root.getChildFile (path), hits[h].mics[m], rate));
            hit.files[mics[m].id] = path;
            hit.lengthSamples = std::max<juce::int64> (hit.lengthSamples, hits[h].mics[m].getNumSamples());
        }
        layer.rr.push_back (hit);
    }
    sound.layers.push_back (layer);

    library::LibraryIndexData index;
    index.libraryId = lib.id;
    library::IndexEntry entry;
    entry.id = sound.id;
    entry.name = sound.name;
    entry.category = sound.category;
    entry.manifestPath = "Test/Fixture/sound.json";
    entry.numLayers = 1;
    entry.maxRoundRobins = static_cast<int> (hits.size());
    entry.mics = sound.mics;
    index.sounds.push_back (entry);

    REQUIRE (
        library::manifest::writeJsonFile (root.getChildFile ("library.json"), library::manifest::toVar (lib)).wasOk());
    REQUIRE (library::manifest::writeJsonFile (root.getChildFile (entry.manifestPath), library::manifest::toVar (sound))
                 .wasOk());
    REQUIRE (
        library::manifest::writeJsonFile (root.getChildFile ("index.json"), library::manifest::toVar (index)).wasOk());
}

} // namespace drumblend::enginetest
