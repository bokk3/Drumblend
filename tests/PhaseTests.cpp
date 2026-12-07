// M3 render tests: mic blend and phase (SPEC §9, §10, §18.2: T-NULL-2, T-POL-1, T-ALIGN-1/2, T-SMART-1).

#include "EngineRig.h"
#include "dsp/AnalysisDsp.h"
#include "dsp/LagEstimator.h"
#include "engine/PhaseAnalysis.h"
#include "state/BlendCommands.h"

#include <numbers>

using namespace drumblend;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
// ---------------------------------------------------------------------------------------------------------------------
// A hand-made library: one sound, one layer, mono mics, exact calibration values. Lets a test control timing and
// polarity to the sub-sample, which an import would only measure.
struct FixtureMic
{
    juce::String id;
    double alignSamples = 0.0;
    int polarity = 1;
    float trimDb = 0.0f;
};

struct FixtureHit
{
    std::vector<juce::AudioBuffer<float>> mics; // one mono buffer per FixtureMic
    juce::int64 onset = 0;
};

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (
        stream, juce::AudioFormatWriterOptions {}
                    .withSampleRate (rate)
                    .withNumChannels (1)
                    .withBitsPerSample (32)
                    .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

void writeFixture (const juce::File& root, double rate, const std::vector<FixtureMic>& mics,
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
        mic.channels = 1;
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

// Band-limited pulse (windowed sinc, cutoff `cutoff` x fs) centred at a fractional position.
juce::AudioBuffer<float> pulse (int length, double centre, float sign = 1.0f, double cutoff = 0.4)
{
    juce::AudioBuffer<float> audio (1, length);
    audio.clear();
    constexpr double half = 48.0;
    for (int n = 0; n < length; ++n)
    {
        const auto x = static_cast<double> (n) - centre;
        if (std::abs (x) >= half)
            continue;
        const auto arg = 2.0 * cutoff * x;
        const auto sinc = std::abs (arg) < 1.0e-12 ? 1.0 : std::sin (std::numbers::pi * arg) / (std::numbers::pi * arg);
        const auto window = 0.5 * (1.0 + std::cos (std::numbers::pi * x / half));
        audio.setSample (0, n, sign * static_cast<float> (2.0 * cutoff * sinc * window));
    }
    return audio;
}

int peakIndex (const juce::AudioBuffer<float>& audio)
{
    int best = 0;
    for (int i = 1; i < audio.getNumSamples(); ++i)
        if (std::abs (audio.getSample (0, i)) > std::abs (audio.getSample (0, best)))
            best = i;
    return best;
}

std::vector<float> channel0 (const juce::AudioBuffer<float>& audio)
{
    return { audio.getReadPointer (0), audio.getReadPointer (0) + audio.getNumSamples() };
}

// Pulses at 1000, 1012.5 and 1030 samples (T-ALIGN-1), mic "c" optionally recorded inverted.
struct PulseFixture
{
    explicit PulseFixture (bool libraryAligned, bool invertC = false)
    {
        FixtureHit hit;
        hit.onset = 990;
        hit.mics = { pulse (4000, 1000.0), pulse (4000, 1012.5), pulse (4000, 1030.0, invertC ? -1.0f : 1.0f) };
        writeFixture (temp.dir, 48000.0,
                      { { "a", 0.0 }, { "b", libraryAligned ? 12.5 : 0.0 }, { "c", libraryAligned ? 30.0 : 0.0 } },
                      { hit });
    }
    juce::File root() const { return temp.dir; }
    TempFolder temp;
};

// Free mode at 0 dB per listed mic: every mic at full level, nothing normalised.
juce::AudioBuffer<float> renderFree (Rig& rig, std::initializer_list<std::pair<const char*, float>> mics, int length)
{
    rig.padProperty (0, state::kitIds::blendMode, "free");
    rig.weights (0, mics);
    return rig.render (length, { { 0, noteOn (36, 127) } });
}

float kWeightedDb (const juce::AudioBuffer<float>& audio, int start, int length)
{
    return dsp::kWeightedLoudness (audio, 48000.0, start, length);
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE ("T-NULL-2: Linked + Linear 50/50 equals 0.5 A + 0.5 B", "[engine][blend]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.padProperty (0, state::kitIds::alignment, "asRecorded");
    rig.padProperty (0, state::kitIds::blendLaw, "linear");
    rig.weights (0, { { "cond", 0.5f }, { "dyn", 0.5f } });

    constexpr int offset = 100;
    const auto out = rig.render (32000, { { offset, noteOn (36, 127) } });

    const auto definition = demoLibrary().sound ("Kick_Deep");
    const auto& hit = definition.layers.back().rr.front();
    REQUIRE (hit.corrections.empty());
    const auto a = readFile (juce::File (hit.files.at ("cond")));
    const auto b = readFile (juce::File (hit.files.at ("dyn")));
    const auto& calibration = definition.calibration.at ("dyn");
    const auto gainB = juce::Decibels::decibelsToGain (calibration.trimDb) * static_cast<float> (calibration.polarity);

    float worst = 0.0f;
    for (int i = 0; i < 32000 - offset; ++i)
    {
        const auto sa = i < a.getNumSamples() ? a.getSample (0, i) : 0.0f;
        const auto sb = i < b.getNumSamples() ? b.getSample (0, i) : 0.0f;
        const auto expected = 0.5f * sa + 0.5f * gainB * sb;
        for (int ch = 0; ch < 2; ++ch)
            worst = std::max (worst, std::abs (out.getSample (ch, offset + i) - expected));
    }
    CHECK (worst <= 1.0e-6f); // -120 dBFS
    CHECK (maxAbs (out, offset, 4000) > 0.1f);
}

TEST_CASE ("T-POL-1: identical mics, one inverted, cancel completely", "[engine][phase]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    const auto hitAudio = importer::demo::renderHit (spec, 0, 2, 0, 0, 48000.0);
    FixtureHit hit;
    hit.onset = 144;
    hit.mics = { hitAudio, hitAudio };
    writeFixture (temp.dir, 48000.0, { { "a" }, { "b" } }, { hit });

    Rig rig;
    rig.put (0, temp.dir, "Fixture");
    rig.padProperty (0, state::kitIds::blendLaw, "linear");
    rig.weights (0, { { "a", 0.5f }, { "b", 0.5f } });

    const auto together = rig.render (30000, { { 0, noteOn (36, 127) } });
    CHECK (maxAbs (together, 0, 30000) > 0.1f);

    rig.processor.getKit().setMicPolarityFlipped (0, "b", true);
    rig.settle();
    const auto cancelled = rig.render (30000, { { 0, noteOn (36, 127) } });
    CHECK (maxAbs (cancelled, 0, 30000) <= 1.0e-6f); // -120 dBFS

    // The pad's own polarity switch inverts the whole pad, sample for sample.
    rig.processor.getKit().setMicPolarityFlipped (0, "b", false);
    rig.padProperty (0, state::kitIds::polarity, true);
    const auto inverted = rig.render (30000, { { 0, noteOn (36, 127) } });
    float worst = 0.0f;
    for (int i = 0; i < 30000; ++i)
        worst = std::max (worst, std::abs (inverted.getSample (0, i) + together.getSample (0, i)));
    CHECK (juce::exactlyEqual (worst, 0.0f));
}

TEST_CASE ("Polarity flips during playback crossfade instead of clicking (PH-11, ENG-02)", "[engine][phase]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    spec.lengthSeconds = 1.0;
    const auto hitAudio = importer::demo::renderHit (spec, 0, 2, 0, 0, 48000.0);
    FixtureHit hit;
    hit.onset = 144;
    hit.mics = { hitAudio };
    writeFixture (temp.dir, 48000.0, { { "a" } }, { hit });

    Rig reference;
    reference.put (0, temp.dir, "Fixture");
    const auto steady = reference.render (4000, { { 0, noteOn (36, 127) } });

    Rig rig;
    rig.put (0, temp.dir, "Fixture");
    const auto before = rig.render (2000, { { 0, noteOn (36, 127) } });
    rig.processor.getKit().setMicPolarityFlipped (0, "a", true);
    rig.settle();
    const auto after = rig.render (2000, {});

    CHECK (identical (before,
                      [&]
                      {
                          juce::AudioBuffer<float> head (2, 2000);
                          for (int ch = 0; ch < 2; ++ch)
                              head.copyFrom (ch, 0, steady, ch, 0, 2000);
                          return head;
                      }()));

    // A 10 ms ramp from +1 to -1: the first samples barely move, 480 samples later the mic is fully inverted.
    const auto peak = maxAbs (steady, 0, 4000);
    CHECK (std::abs (after.getSample (0, 0) - steady.getSample (0, 2000)) < 0.01f * peak);
    for (int i = 480; i < 2000; ++i)
        CHECK (after.getSample (0, i) == Approx (-steady.getSample (0, 2000 + i)).margin (1.0e-6));
}

TEST_CASE ("T-ALIGN-1: library-aligned band-limited pulses sum at one sample", "[engine][phase]")
{
    PulseFixture fixture (true);
    Rig rig;
    rig.put (0, fixture.root(), "Fixture");

    const auto single = renderFree (rig, { { "a", 0.75f } }, 4000);
    const auto singlePeak = maxAbs (single, 0, 4000);
    const auto position = peakIndex (single);
    CHECK (position == 1000);

    for (const char* mic : { "b", "c" })
    {
        INFO ("mic " << mic);
        CHECK (peakIndex (renderFree (rig, { { mic, 0.75f } }, 4000)) == position);
    }

    const auto sum = renderFree (rig, { { "a", 0.75f }, { "b", 0.75f }, { "c", 0.75f } }, 4000);
    CHECK (peakIndex (sum) == position);
    CHECK (maxAbs (sum, 0, 4000) >= 2.85f * singlePeak);

    // As recorded, the same pulses are spread out: the sum stays far below.
    rig.padProperty (0, state::kitIds::alignment, "asRecorded");
    const auto spread = renderFree (rig, { { "a", 0.75f }, { "b", 0.75f }, { "c", 0.75f } }, 4000);
    CHECK (maxAbs (spread, 0, 4000) < 1.5f * singlePeak);
}

TEST_CASE ("T-ALIGN-2: relative mic lags survive sample-rate conversion and tuning", "[engine][phase]")
{
    PulseFixture fixture (true);

    struct Case
    {
        double hostRate;
        float semitones;
    };
    for (const auto& c : { Case { 44100.0, 0.0f }, Case { 48000.0, 3.0f }, Case { 44100.0, 3.0f } })
    {
        INFO ("host " << c.hostRate << " Hz, tune " << c.semitones << " st");
        Rig rig (c.hostRate);
        rig.put (0, fixture.root(), "Fixture");
        rig.padProperty (0, state::kitIds::alignment, "asRecorded");
        rig.set (params::padId (0, params::pad::tune), c.semitones);

        const auto increment = 48000.0 / c.hostRate * std::pow (2.0, c.semitones / 12.0);
        const auto a = channel0 (renderFree (rig, { { "a", 0.75f } }, 4000));
        const auto peak = peakIndex (renderFree (rig, { { "a", 0.75f } }, 4000));

        for (const auto& [mic, expected] : { std::pair { "b", 12.5 }, std::pair { "c", 30.0 } })
        {
            const auto other = channel0 (renderFree (rig, { { mic, 0.75f } }, 4000));
            const auto lag = dsp::estimateLag (a, other, peak - 60, 120, 45);
            REQUIRE (lag.valid);
            INFO ("mic " << mic);
            CHECK (lag.lag * increment == Approx (expected).margin (0.02));
        }
    }
}

namespace
{
// Largest loudness deviation (dB, K-weighted over [start, start + length)) from mic `mics[0]` alone, over all 2- and
// 3-mic blends in 10 % steps, for one blend law.
float worstBlendDeviation (Rig& rig, const std::array<const char*, 3>& mics, const char* law, int start, int length,
                           juce::String& worstBlend)
{
    rig.padProperty (0, state::kitIds::blendLaw, law);
    auto level = [&] (float a, float b, float c)
    {
        rig.weights (0, { { mics[0], a }, { mics[1], b }, { mics[2], c } });
        const auto out = rig.render (start + length, { { 0, noteOn (36, 127) } });
        rig.render (48000, {}); // let the hit end, so the next blend starts from silence
        return kWeightedDb (out, start, length);
    };

    const auto reference = level (1.0f, 0.0f, 0.0f);
    float worst = 0.0f;
    for (int a = 0; a <= 10; ++a)
        for (int b = 0; a + b <= 10; ++b)
        {
            const auto c = 10 - a - b;
            if ((a > 0) + (b > 0) + (c > 0) < 2)
                continue;
            const auto db =
                level (static_cast<float> (a) / 10.0f, static_cast<float> (b) / 10.0f, static_cast<float> (c) / 10.0f) -
                reference;
            if (std::abs (db) > std::abs (worst))
            {
                worst = db;
                worstBlend = juce::String (a * 10) + "/" + juce::String (b * 10) + "/" + juce::String (c * 10);
            }
        }
    return worst;
}
} // namespace

TEST_CASE ("T-SMART-1: Smart blends hold loudness within 1 dB", "[engine][blend]")
{
    juce::String smartBlend, linearBlend, powerBlend;

    SECTION ("demo kit: close mics, nearly coherent")
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.padProperty (0, state::kitIds::roundRobin, "off"); // the same take for every blend
        const std::array<const char*, 3> mics { "cond", "ribbon", "dyn" };
        const auto smart = worstBlendDeviation (rig, mics, "smart", 0, 19200, smartBlend);
        const auto linear = worstBlendDeviation (rig, mics, "linear", 0, 19200, linearBlend);
        INFO ("worst: smart " << smart << " dB at " << smartBlend << ", linear " << linear << " dB at " << linearBlend);
        CHECK (std::abs (smart) <= 1.0f);
    }

    SECTION ("close, overhead and room: partly independent signals")
    {
        // Decaying noise hits: the overhead shares half its power with the close mic, the room a tenth (plus a longer
        // tail of its own). Trims equalise the mics like an import would; the covariance is measured from the audio.
        constexpr double rate = 48000.0;
        constexpr int length = 30000, onset = 480, window = 14400;
        juce::Random random (7);
        std::array<juce::AudioBuffer<float>, 3> audio;
        for (auto& a : audio)
        {
            a.setSize (1, length);
            a.clear();
        }
        for (int n = onset; n < length; ++n)
        {
            const auto t = static_cast<double> (n - onset) / rate;
            const auto close = static_cast<float> (std::exp (-t / 0.08)) * (random.nextFloat() * 2.0f - 1.0f);
            const auto own = static_cast<float> (std::exp (-t / 0.08)) * (random.nextFloat() * 2.0f - 1.0f);
            const auto room = static_cast<float> (std::exp (-t / 0.25)) * (random.nextFloat() * 2.0f - 1.0f);
            audio[0].setSample (0, n, 0.5f * close);
            audio[1].setSample (0, n, 0.5f * (0.71f * close + 0.71f * own));
            audio[2].setSample (0, n, 0.3f * (0.32f * close + 0.95f * room));
        }

        std::vector<FixtureMic> mics { { "close" }, { "overhead" }, { "room" } };
        const auto ref = dsp::kWeightedLoudness (audio[0], rate, onset, window);
        for (size_t m = 0; m < mics.size(); ++m)
            mics[m].trimDb = ref - dsp::kWeightedLoudness (audio[m], rate, onset, window);

        TempFolder temp;
        FixtureHit hit;
        hit.onset = onset;
        hit.mics = { audio[0], audio[1], audio[2] };
        writeFixture (temp.dir, rate, mics, { hit });

        // Measure the covariance like the import does, then publish it in the manifest.
        {
            library::LibraryDefinition lib;
            library::SoundDefinition definition;
            REQUIRE (library::manifest::readFile (temp.dir.getChildFile ("library.json"), lib).wasOk());
            REQUIRE (
                library::manifest::readFile (temp.dir.getChildFile ("Test/Fixture/sound.json"), definition).wasOk());
            juce::AudioFormatManager formats;
            importer::registerImportFormats (formats);
            engine::SoundData::Ptr sound;
            REQUIRE (engine::loadSound (temp.dir, lib, definition, formats, sound).wasOk());
            const auto c = engine::measureCovariance (*sound, {});
            std::vector<std::vector<float>> covariance (3, std::vector<float> (3));
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    covariance[static_cast<size_t> (i)][static_cast<size_t> (j)] = c.at (i, j);
            INFO ("covariance close/overhead " << c.at (0, 1) << ", close/room " << c.at (0, 2) << ", overhead/room "
                                               << c.at (1, 2));
            CHECK (c.at (0, 1) == Approx (0.71).margin (0.1));
            CHECK (c.at (0, 2) < 0.4f);
            writeFixture (temp.dir, rate, mics, { hit }, covariance);
        }

        Rig rig;
        rig.put (0, temp.dir, "Fixture");
        const std::array<const char*, 3> names { "close", "overhead", "room" };
        const auto smart = worstBlendDeviation (rig, names, "smart", onset, window, smartBlend);
        const auto linear = worstBlendDeviation (rig, names, "linear", onset, window, linearBlend);
        const auto power = worstBlendDeviation (rig, names, "equalPower", onset, window, powerBlend);
        INFO ("worst (close/overhead/room %): smart " << smart << " dB at " << smartBlend << ", linear " << linear
                                                      << " dB at " << linearBlend << ", equal power " << power
                                                      << " dB at " << powerBlend);
        CHECK (std::abs (smart) <= 1.0f);
        CHECK (std::abs (linear) > 1.5f); // the fixture is hard enough to tell the laws apart
        CHECK (std::abs (power) > 1.0f);
    }
}

TEST_CASE ("Smart re-measures the covariance for the pad's timing (MIX-07)", "[engine][blend]")
{
    const auto definition = demoLibrary().sound ("Kick_Deep");
    library::LibraryDefinition lib;
    REQUIRE (library::manifest::readFile (demoLibrary().root.getChildFile ("library.json"), lib).wasOk());
    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);
    engine::SoundData::Ptr sound;
    REQUIRE (engine::loadSound (demoLibrary().root, lib, definition, formats, sound).wasOk());

    std::array<double, engine::maxMicsPerSound> library {}, recorded {};
    for (size_t m = 0; m < sound->mics.size(); ++m)
        library[m] = sound->mics[m].alignSamples;

    // With the library's timing the measurement reproduces the import's covariance of the loudest layer.
    const auto measured = engine::measureCovariance (*sound, library);
    const auto& imported = sound->layers.back().covariance;
    REQUIRE (measured.valid);
    REQUIRE (imported.valid);
    for (int i = 0; i < static_cast<int> (sound->mics.size()); ++i)
        for (int j = 0; j < static_cast<int> (sound->mics.size()); ++j)
        {
            INFO ("mics " << i << ", " << j);
            CHECK (measured.at (i, j) == Approx (imported.at (i, j)).margin (0.05));
        }

    // As recorded, the delayed ribbon is less coherent with the condenser than when aligned.
    const auto cond = sound->indexOfMic ("cond");
    const auto ribbon = sound->indexOfMic ("ribbon");
    const auto unaligned = engine::measureCovariance (*sound, recorded);
    CHECK (unaligned.at (cond, ribbon) < measured.at (cond, ribbon) - 0.01f);
}

TEST_CASE ("Auto-align finds offsets and polarity on the audio in RAM (SPEC 10.5, PH-09)", "[engine][phase]")
{
    PulseFixture fixture (false, true); // library knows nothing; mic c recorded inverted
    Rig rig;
    rig.put (0, fixture.root(), "Fixture");

    const auto single = renderFree (rig, { { "a", 0.75f } }, 4000);
    const auto analysis = rig.processor.getKit().autoAlign (0);
    rig.settle();
    REQUIRE (analysis.mics.size() == 3);
    CHECK (analysis.mics[1].applied);
    CHECK (analysis.mics[2].applied);
    CHECK (analysis.mics[1].offset == Approx (12.5).margin (0.1));
    CHECK (analysis.mics[2].offset == Approx (30.0).margin (0.1));
    CHECK_FALSE (analysis.mics[1].flipPolarity);
    CHECK (analysis.mics[2].flipPolarity);

    CHECK (rig.processor.getKit().getPadProperty (0, state::kitIds::alignment).toString() == "custom");
    CHECK (rig.processor.getKit().isMicPolarityFlipped (0, "c"));

    const auto sum = renderFree (rig, { { "a", 0.75f }, { "b", 0.75f }, { "c", 0.75f } }, 4000);
    CHECK (maxAbs (sum, 0, 4000) >= 2.85f * maxAbs (single, 0, 4000));

    // Editing one mic keeps the others where they are (PH-09).
    rig.processor.getKit().setMicAlignment (0, "b", 0.0);
    rig.settle();
    const auto offsets = rig.processor.getKit().getEffectiveAlignment (0);
    CHECK (offsets[1] == Approx (0.0));
    CHECK (offsets[2] == Approx (30.0).margin (0.1));
}

TEST_CASE ("Tight timing starts every hit a fixed pre-roll before its onset (PH-13)", "[engine][phase]")
{
    TempFolder temp;
    FixtureHit first, second;
    first.onset = 995;
    first.mics = { pulse (3000, 1000.0) };
    second.onset = 1595;
    second.mics = { pulse (3000, 1600.0) };
    writeFixture (temp.dir, 48000.0, { { "a" } }, { first, second });

    auto peaks = [&] (bool tight)
    {
        Rig rig;
        rig.put (0, temp.dir, "Fixture");
        rig.padProperty (0, state::kitIds::tightTiming, tight);
        const auto out = rig.render (10000, { { 0, noteOn (36, 127) }, { 5000, noteOn (36, 127) } });
        juce::AudioBuffer<float> a (1, 5000), b (1, 5000);
        a.copyFrom (0, 0, out, 0, 0, 5000);
        b.copyFrom (0, 0, out, 0, 5000, 5000);
        return std::pair { peakIndex (a), peakIndex (b) };
    };

    CHECK (peaks (false) == std::pair { 1000, 1600 });    // as cut
    CHECK (peaks (true) == std::pair { 48 + 5, 48 + 5 }); // 1 ms pre-roll + (peak - onset)
}

TEST_CASE ("Layer overrides give a layer its own blend (VEL-15, MIX-09)", "[engine][blend]")
{
    auto render = [] (bool overrideTop, const char* padMic, int velocity)
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.weights (0, { { padMic, 1.0f } });
        if (overrideTop)
        {
            std::array<float, 8> raw {};
            raw[static_cast<size_t> (rig.slotOf (0, "ribbon"))] = 1.0f;
            rig.processor.getKit().setLayerBlend (0, rig.processor.getKit().getPadNumLayers (0) - 1, raw);
            rig.settle();
        }
        return rig.render (20000, { { 0, noteOn (36, velocity) } });
    };

    CHECK (identical (render (true, "cond", 127), render (false, "ribbon", 127))); // overridden top layer
    CHECK (identical (render (true, "cond", 10), render (false, "cond", 10)));     // other layers inherit
}

TEST_CASE ("Blend commands: Linked drag, layer copies, copy to pads (MIX-05, MIX-09, MIX-10)", "[engine][blend]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.put (1, "Kick_Deep");
    rig.put (2, "Snare_Brass");
    auto& parameters = rig.processor.getParameterState();
    auto& kit = rig.processor.getKit();
    rig.weights (0, { { "cond", 1.0f } });

    const auto cond = rig.slotOf (0, "cond");
    const auto ribbon = rig.slotOf (0, "ribbon");
    const auto dyn = rig.slotOf (0, "dyn");

    state::blend::setShare (parameters, kit, 0, -1, ribbon, 0.5f);
    auto weights = state::blend::getPadWeights (parameters, 0);
    CHECK (weights[static_cast<size_t> (cond)] == Approx (0.5f));
    CHECK (weights[static_cast<size_t> (ribbon)] == Approx (0.5f));
    CHECK (weights[static_cast<size_t> (dyn)] == Approx (0.0f));

    // Layer 0 gets the pad blend, then its own drag; the pad blend is untouched.
    state::blend::copyPadBlendToLayer (parameters, kit, 0, 0);
    state::blend::setShare (parameters, kit, 0, 0, dyn, 1.0f);
    const auto layer0 = kit.getLayerBlend (0, 0);
    REQUIRE (layer0.has_value());
    CHECK ((*layer0)[static_cast<size_t> (dyn)] == Approx (1.0f));
    CHECK ((*layer0)[static_cast<size_t> (cond)] == Approx (0.0f));
    CHECK (state::blend::getPadWeights (parameters, 0)[static_cast<size_t> (ribbon)] == Approx (0.5f));

    state::blend::copyLayerToAllLayers (kit, 0, 0);
    for (int l = 0; l < kit.getPadNumLayers (0); ++l)
        CHECK (kit.getLayerBlend (0, l) == layer0);
    state::blend::resetLayer (kit, 0, 1);
    CHECK_FALSE (kit.getLayerBlend (0, 1).has_value());

    // MIX-10: same category = the other kick, not the snare.
    CHECK (state::blend::padsWithSameCategory (kit, 0) == juce::Array<int> { 1 });
    kit.setPadProperty (0, state::kitIds::blendLaw, "equalPower");
    state::blend::copyBlendToPads (parameters, kit, 0, state::blend::padsWithSameCategory (kit, 0));
    CHECK (state::blend::getPadWeights (parameters, 1) == state::blend::getPadWeights (parameters, 0));
    CHECK (kit.getPadProperty (1, state::kitIds::blendLaw).toString() == "equalPower");
    rig.settle();
}

TEST_CASE ("Velocity crossfade plays both layers inside the zone (VEL-13/14)", "[engine][velocity]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.padProperty (0, state::kitIds::crossfade, 16);

    const auto definition = demoLibrary().sound ("Kick_Deep");
    REQUIRE (definition.layers.size() >= 2);
    const auto boundary = definition.layers[0].velHi;

    rig.render (100, { { 0, noteOn (36, boundary) } });
    CHECK (rig.processor.getEngine().getActiveVoiceCount() == 2);

    rig.processor.getKit().setPadProperty (0, state::kitIds::crossfade, 0);
    rig.settle();
    rig.render (100, { { 0, juce::MidiMessage::allSoundOff (1) } });
    rig.render (1000, {});
    rig.render (100, { { 0, noteOn (36, boundary) } });
    CHECK (rig.processor.getEngine().getActiveVoiceCount() == 1);
}

TEST_CASE ("M3 kit state round-trips: mics, layers, blend and phase settings", "[engine][state]")
{
    Rig a;
    a.put (0, "Kick_Deep");
    auto& kit = a.processor.getKit();
    kit.setMicPolarityFlipped (0, "ribbon", true);
    kit.setMicAlignment (0, "dyn", 7.25);
    std::array<float, 8> raw {};
    raw[2] = 0.4f;
    kit.setLayerBlend (0, 1, raw);
    a.padProperty (0, state::kitIds::blendMode, "free");
    a.padProperty (0, state::kitIds::tightTiming, true);
    a.settle();

    juce::MemoryBlock saved;
    a.processor.getStateInformation (saved);

    Rig b;
    b.processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    b.settle();
    auto& restored = b.processor.getKit();
    CHECK (restored.isMicPolarityFlipped (0, "ribbon"));
    CHECK_FALSE (restored.isMicPolarityFlipped (0, "cond"));
    CHECK (restored.getPadProperty (0, state::kitIds::alignment).toString() == "custom");
    const auto padMics = restored.getPadMics (0);
    const auto dyn = std::find_if (padMics.begin(), padMics.end(), [] (const auto& m) { return m.id == "dyn"; });
    REQUIRE (dyn != padMics.end());
    CHECK (restored.getEffectiveAlignment (0)[static_cast<size_t> (dyn - padMics.begin())] == Approx (7.25));
    CHECK (restored.getLayerBlend (0, 1) == std::optional { raw });
    CHECK_FALSE (restored.getLayerBlend (0, 0).has_value());
    CHECK (restored.getPadProperty (0, state::kitIds::blendMode).toString() == "free");
    CHECK (static_cast<bool> (restored.getPadProperty (0, state::kitIds::tightTiming)));

    // A different sound on the pad starts without the old sound's mic and layer settings.
    b.put (0, "Snare_Brass");
    CHECK_FALSE (restored.isMicPolarityFlipped (0, "ribbon"));
    CHECK_FALSE (restored.getLayerBlend (0, 1).has_value());
}
