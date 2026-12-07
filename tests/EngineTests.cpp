#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "AllocationCounter.h"
#include "PluginProcessor.h"
#include "TestSupport.h"
#include "dsp/AnalysisDsp.h"
#include "dsp/LagEstimator.h"
#include "engine/Interpolator.h"
#include "engine/KitSnapshot.h"
#include "engine/Velocity.h"
#include "import/DemoLibrary.h"
#include "import/Importer.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"
#include "state/Parameters.h"

#include <cstring>
#include <functional>
#include <numbers>
#include <stdexcept>

using namespace drumblend;

namespace
{
// The demo library, imported once with the M1 pipeline and shared by all engine tests.
struct DemoLibrary
{
    DemoLibrary()
    {
        importer::demo::generate (spec, temp / "src");
        importer::ImportRequest request;
        request.sourceFolder = temp / "src";
        request.libraryRoot = temp / "lib";
        request.profile.libraryName = "Engine Test";
        request.profile.pattern = "{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}";
        if (! importer::runImport (request).written)
            throw std::runtime_error ("demo library import failed");
        root = temp / "lib";
    }

    library::SoundDefinition sound (const juce::String& id) const
    {
        library::LibraryIndexData index;
        library::manifest::readFile (root.getChildFile ("index.json"), index);
        for (const auto& entry : index.sounds)
            if (entry.id == id)
            {
                library::SoundDefinition definition;
                library::manifest::readFile (root.getChildFile (entry.manifestPath), definition);
                return definition;
            }
        throw std::runtime_error ("no such sound");
    }

    TempFolder temp;
    importer::demo::Spec spec;
    juce::File root;
};

const DemoLibrary& demoLibrary()
{
    static const DemoLibrary library;
    return library;
}

struct Event
{
    int time;
    juce::MidiMessage message;
};

juce::MidiMessage noteOn (int note, int velocity)
{
    return juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (velocity));
}

struct TestPlayHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        return info;
    }
    bool playing = false;
};

struct Rig
{
    explicit Rig (double rate = 48000.0, int block = 512)
        : sampleRate (rate)
    {
        processor.setRateAndBufferSizeDetails (rate, block);
        processor.prepareToPlay (rate, block);
    }

    void put (int pad, const juce::String& soundId)
    {
        REQUIRE (processor.getKit().assignSound (pad, demoLibrary().root, soundId).wasOk());
        REQUIRE (processor.getKit().waitUntilLoaded (20000));
    }

    void set (const juce::String& id, float value)
    {
        auto* parameter = processor.getParameterState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    void padProperty (int pad, const juce::Identifier& property, const juce::var& value)
    {
        processor.getKit().setPadProperty (pad, property, value);
    }

    juce::AudioBuffer<float> render (
        int total, const std::vector<Event>& events,
        const std::function<int (int)>& blockSize = [] (int) { return 512; })
    {
        juce::AudioBuffer<float> out (2, total);
        out.clear();
        int position = 0;
        for (int b = 0; position < total; ++b)
        {
            const auto n = std::min (std::max (1, blockSize (b)), total - position);
            juce::AudioBuffer<float> block (processor.getTotalNumOutputChannels(), n);
            juce::MidiBuffer midi;
            for (const auto& e : events)
                if (e.time >= position && e.time < position + n)
                    midi.addEvent (e.message, e.time - position);
            processor.processBlock (block, midi);
            for (int ch = 0; ch < 2; ++ch)
                out.copyFrom (ch, position, block, ch, 0, n);
            position += n;
        }
        return out;
    }

    double sampleRate;
    DrumBlendProcessor processor;
};

juce::AudioBuffer<float> readFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> audio (static_cast<int> (reader->numChannels), static_cast<int> (reader->lengthInSamples));
    reader->read (audio.getArrayOfWritePointers(), audio.getNumChannels(), 0, audio.getNumSamples());
    return audio;
}

bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch),
                         sizeof (float) * static_cast<size_t> (a.getNumSamples())) != 0)
            return false;
    return true;
}

float maxAbs (const juce::AudioBuffer<float>& a, int start, int length)
{
    float peak = 0.0f;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        peak = std::max (peak, a.getMagnitude (ch, start, length));
    return peak;
}
} // namespace

TEST_CASE ("T-NULL-1: one mic at 100 % plays the file bit-exact", "[engine]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.padProperty (0, state::kitIds::alignment, "asRecorded");

    constexpr int offset = 100;
    const auto out = rig.render (32000, { { offset, noteOn (36, 127) } });

    // Velocity 127 plays the hardest layer, first round robin, condenser (the reference mic, trim 0 dB).
    const auto definition = demoLibrary().sound ("Kick_Deep");
    const auto source = readFile (juce::File (definition.layers.back().rr.front().files.at ("cond")));

    CHECK (juce::exactlyEqual (maxAbs (out, 0, offset), 0.0f));
    for (int ch = 0; ch < 2; ++ch)
    {
        INFO ("channel " << ch);
        CHECK (std::memcmp (out.getReadPointer (ch, offset), source.getReadPointer (0),
                            sizeof (float) * static_cast<size_t> (source.getNumSamples())) == 0);
    }
    CHECK (juce::exactlyEqual (maxAbs (out, offset + source.getNumSamples(), 32000 - offset - source.getNumSamples()),
                               0.0f));
}

TEST_CASE ("T-MIDI-1: notes start on their exact sample at any block size", "[engine]")
{
    const auto definition = demoLibrary().sound ("Kick_Deep");
    const auto source = readFile (juce::File (definition.layers.back().rr.front().files.at ("cond")));
    int firstNonZero = 0;
    while (juce::exactlyEqual (source.getSample (0, firstNonZero), 0.0f))
        ++firstNonZero;

    for (const int block : { 1, 64, 100, 512 })
        for (const int noteTime : { 0, 37, 1000, 1023 })
        {
            Rig rig;
            rig.put (0, "Kick_Deep");
            rig.padProperty (0, state::kitIds::alignment, "asRecorded");
            const auto out = rig.render (4096, { { noteTime, noteOn (36, 127) } }, [block] (int) { return block; });

            int first = 0;
            while (first < out.getNumSamples() && juce::exactlyEqual (out.getSample (0, first), 0.0f))
                ++first;
            INFO ("block " << block << " note at " << noteTime);
            CHECK (first == noteTime + firstNonZero);
        }
}

TEST_CASE ("T-BLOCK-1: identical output at every block size", "[engine]")
{
    // Two pads, interpolated playback (tuning + fractional mic alignment), choke group, several velocities.
    auto renderWith = [] (const std::function<int (int)>& blockSize)
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.put (1, "Snare_Brass");
        rig.set (params::padId (1, params::pad::tune), 3.0f);
        rig.set (params::padMicId (0, 2), 0.5f); // kick: condenser + ribbon
        rig.padProperty (0, state::kitIds::chokeGroup, 2);
        rig.padProperty (1, state::kitIds::chokeGroup, 2);
        return rig.render (40000,
                           { { 0, noteOn (36, 127) },
                             { 3001, noteOn (37, 60) },
                             { 9000, noteOn (36, 90) },
                             { 20011, noteOn (37, 127) },
                             { 30000, noteOn (36, 30) } },
                           blockSize);
    };

    const auto reference = renderWith ([] (int) { return 512; });
    REQUIRE (maxAbs (reference, 0, reference.getNumSamples()) > 0.01f);

    for (const int size : { 1, 7, 32, 64, 128, 441, 1024, 4096 })
    {
        INFO ("block size " << size);
        CHECK (identical (renderWith ([size] (int) { return size; }), reference));
    }

    juce::Random random (2024);
    std::vector<int> sizes;
    for (int i = 0; i < 2000; ++i)
        sizes.push_back (1 + random.nextInt (2048));
    CHECK (
        identical (renderWith ([&sizes] (int b) { return sizes[static_cast<size_t> (b) % sizes.size()]; }), reference));
}

TEST_CASE ("T-RR-1: round robins restart with the transport, so bounces repeat", "[engine]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    TestPlayHead playHead;
    rig.processor.setPlayHead (&playHead);

    const std::vector<Event> sequence { { 0, noteOn (36, 127) },
                                        { 12000, noteOn (36, 127) },
                                        { 24000, noteOn (36, 127) } };

    rig.render (512, {}); // transport stopped
    playHead.playing = true;
    const auto first = rig.render (36000, sequence);
    playHead.playing = false;
    rig.render (48000, {}); // let everything ring out
    playHead.playing = true;
    const auto second = rig.render (36000, sequence);

    CHECK (identical (first, second));

    // Consecutive hits really are different takes.
    juce::AudioBuffer<float> a (1, 8000), b (1, 8000);
    a.copyFrom (0, 0, first, 0, 0, 8000);
    b.copyFrom (0, 0, first, 0, 12000, 8000);
    CHECK_FALSE (identical (a, b));
}

TEST_CASE ("T-CLICK-1: choke, steal and all-sound-off fade linearly, without clicks", "[engine]")
{
    constexpr int total = 24000;
    constexpr int t = 4800;

    auto expectFade = [] (const juce::AudioBuffer<float>& faded, const juce::AudioBuffer<float>& full,
                          const juce::AudioBuffer<float>& added, int fadeSamples)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            float worst = 0.0f;
            for (int i = 0; i < total - t; ++i)
            {
                const auto g = std::max (0.0f, 1.0f - static_cast<float> (i + 1) / static_cast<float> (fadeSamples));
                const auto expected = full.getSample (ch, t + i) * g + added.getSample (ch, t + i);
                worst = std::max (worst, std::abs (faded.getSample (ch, t + i) - expected));
            }
            CHECK (worst < 1.0e-5f);
            for (int i = 0; i < t; ++i)
                REQUIRE (juce::exactlyEqual (faded.getSample (ch, i), full.getSample (ch, i)));
        }
    };

    juce::AudioBuffer<float> silence (2, total);
    silence.clear();

    SECTION ("choke group: the choked pad fades over its choke time")
    {
        auto setup = [] (Rig& rig)
        {
            rig.put (0, "Kick_Deep");
            rig.put (1, "Kick_Deep");
            for (int m = 0; m < 3; ++m)
                rig.set (params::padMicId (1, m), 0.0f); // pad 2 is silent but chokes
            rig.padProperty (0, state::kitIds::chokeGroup, 1);
            rig.padProperty (1, state::kitIds::chokeGroup, 1);
        };
        Rig full, choked;
        setup (full);
        setup (choked);
        const auto x = full.render (total, { { 0, noteOn (36, 127) } });
        const auto y = choked.render (total, { { 0, noteOn (36, 127) }, { t, noteOn (37, 127) } });
        expectFade (y, x, silence, 960); // 20 ms
    }

    SECTION ("polyphony 1: the old voice is stolen with a 5 ms fade")
    {
        auto setup = [] (Rig& rig)
        {
            rig.put (0, "Kick_Deep");
            rig.padProperty (0, state::kitIds::polyphony, 1);
            rig.padProperty (0, state::kitIds::roundRobin, "off");
        };
        Rig onlyFirst, onlySecond, both;
        setup (onlyFirst);
        setup (onlySecond);
        setup (both);
        const auto x1 = onlyFirst.render (total, { { 0, noteOn (36, 127) } });
        const auto x2 = onlySecond.render (total, { { t, noteOn (36, 100) } });
        const auto y = both.render (total, { { 0, noteOn (36, 127) }, { t, noteOn (36, 100) } });
        expectFade (y, x1, x2, 240);
    }

    SECTION ("all sound off (CC 120)")
    {
        Rig full, stopped;
        full.put (0, "Kick_Deep");
        stopped.put (0, "Kick_Deep");
        const auto x = full.render (total, { { 0, noteOn (36, 127) } });
        const auto y = stopped.render (total, { { 0, noteOn (36, 127) }, { t, juce::MidiMessage::allSoundOff (1) } });
        expectFade (y, x, silence, 240);
    }
}

TEST_CASE ("T-RT-1: rendering does not allocate", "[engine][rt]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.put (1, "Snare_Brass");
    rig.set (params::padId (1, params::pad::tune), -5.0f);
    rig.padProperty (0, state::kitIds::chokeGroup, 1);
    rig.padProperty (1, state::kitIds::chokeGroup, 1);
    rig.render (2048, { { 0, noteOn (36, 127) } }); // warm-up

    juce::AudioBuffer<float> block (rig.processor.getTotalNumOutputChannels(), 512);
    std::vector<juce::MidiBuffer> midi (40);
    for (size_t i = 0; i < midi.size(); ++i)
    {
        midi[i].addEvent (noteOn (36 + static_cast<int> (i % 2), 20 + static_cast<int> (i * 3 % 100)),
                          static_cast<int> (i * 7 % 512));
        if (i % 9 == 0)
            midi[i].addEvent (juce::MidiMessage::allSoundOff (1), 300);
    }
    rig.processor.getEngine().audition (0, 100);

    allocations::Scoped scope;
    for (auto& m : midi)
        rig.processor.processBlock (block, m);
    CHECK (scope.finish() == 0);
}

TEST_CASE ("Library alignment advances later mics by their measured delay (PH-08, PH-10)", "[engine]")
{
    auto ribbonOnly = [] (const char* alignment)
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.set (params::padMicId (0, 0), 0.0f); // condenser off
        rig.set (params::padMicId (0, 2), 1.0f); // ribbon (third mic of the sound) on
        rig.padProperty (0, state::kitIds::alignment, alignment);
        return rig.render (8000, { { 0, noteOn (36, 127) } });
    };
    const auto recorded = ribbonOnly ("asRecorded");
    const auto aligned = ribbonOnly ("library");

    auto band = [] (const juce::AudioBuffer<float>& audio)
    {
        auto mono = dsp::monoSegment (audio, 0, audio.getNumSamples());
        dsp::filtfilt (dsp::lagBandPass (48000.0), mono);
        return mono;
    };
    const auto lag = dsp::estimateLag (band (recorded), band (aligned), 100, 2000, 64);
    const auto expected = demoLibrary().sound ("Kick_Deep").calibration.at ("ribbon").alignSamples;
    CHECK (lag.lag == Catch::Approx (-expected).margin (0.1)); // estimator precision on kick hits, D-0012
}

TEST_CASE ("Velocity picks the layer, sets the gain and respects the kit settings (VEL-01..08)", "[engine][velocity]")
{
    using namespace engine;
    const std::vector<std::pair<int, int>> library { { 1, 40 }, { 41, 90 }, { 91, 127 } };

    auto map = VelocityMap::build ({}, library, { 0.0f, 0.0f, 0.0f }, 6.0f);
    CHECK (map.map (1).layer == 0);
    CHECK (map.map (40).layer == 0);
    CHECK (map.map (41).layer == 1);
    CHECK (map.map (127).layer == 2);
    CHECK (juce::exactlyEqual (map.map (127).gain, 1.0f));
    CHECK (map.map (91).gain == Catch::Approx (std::pow (10.0f, -6.0f / 20.0f)).margin (1.0e-4f)); // bottom of zone: -Z

    VelocitySettings soft;
    soft.curve = 1.0f; // VEL-01: soft curve reaches loud layers earlier
    CHECK (VelocityMap::build (soft, library, {}, 6.0f).map (40).layer == 2);

    VelocitySettings fixed;
    fixed.fixedVelocity = 100;
    CHECK (VelocityMap::build (fixed, library, {}, 6.0f).map (5).layer == 2);

    VelocitySettings onlyHard;
    onlyHard.layerEnabled = { false, false, true }; // VEL-05
    const auto hard = VelocityMap::build (onlyHard, library, {}, 6.0f);
    CHECK (hard.map (1).layer == 2);
    CHECK (hard.map (127).layer == 2);

    VelocitySettings middleOff;
    middleOff.layerEnabled = { true, false, true };
    const auto split = effectiveZones (library, middleOff.layerEnabled);
    CHECK (split[0] == std::pair<int, int> { 1, 65 });
    CHECK (split[2] == std::pair<int, int> { 66, 127 });

    VelocitySettings locked;
    locked.lockedLayer = 1; // VEL-06
    const auto lockedMap = VelocityMap::build (locked, library, {}, 6.0f);
    CHECK (lockedMap.map (1).layer == 1);
    CHECK (lockedMap.map (127).layer == 1);
    CHECK (lockedMap.map (1).gain < lockedMap.map (127).gain);

    VelocitySettings range;
    range.extraRangeDb = 12.0f; // VEL-08
    range.intraLayerDb = 0.0f;
    const auto ranged = VelocityMap::build (range, library, {}, 6.0f);
    CHECK (juce::exactlyEqual (ranged.map (127).gain, 1.0f));
    CHECK (ranged.map (64).gain ==
           Catch::Approx (std::pow (10.0f, -12.0f * (1.0f - 64.0f / 127.0f) / 20.0f)).margin (1e-4f));
}

TEST_CASE ("Round-robin modes (VEL-09/10)", "[engine][velocity]")
{
    using namespace engine;
    RoundRobin rr;
    rr.reset (roundRobinSeed (0, 0, 1));
    std::vector<int> cycle;
    for (int i = 0; i < 7; ++i)
        cycle.push_back (rr.next (3, RoundRobinMode::cycle));
    CHECK (cycle == std::vector<int> { 0, 1, 2, 0, 1, 2, 0 });

    auto randomSequence = [] (std::uint32_t seed)
    {
        RoundRobin r;
        r.reset (seed);
        std::vector<int> picks;
        for (int i = 0; i < 200; ++i)
            picks.push_back (r.next (4, RoundRobinMode::random));
        return picks;
    };
    const auto a = randomSequence (roundRobinSeed (3, 1, 7));
    CHECK (a == randomSequence (roundRobinSeed (3, 1, 7))); // deterministic
    for (size_t i = 1; i < a.size(); ++i)
        CHECK (a[i] != a[i - 1]); // never the same take twice in a row
    for (int take = 0; take < 4; ++take)
        CHECK (std::count (a.begin(), a.end(), take) > 25);

    CHECK (rr.next (5, RoundRobinMode::off) == 0);
}

TEST_CASE ("Sinc interpolation is accurate at any speed (ENG-09)", "[engine][interpolation]")
{
    using namespace engine;
    SincTable::prepareAll();

    // A 1 kHz sine, played at 44.1/48 speed and one semitone up.
    constexpr double sourceRate = 48000.0;
    constexpr int length = 48000;
    MicAudio mic;
    mic.audio.setSize (1, length + 2 * samplePadding);
    mic.audio.clear();
    for (int i = 0; i < length; ++i)
        mic.audio.setSample (0, i + samplePadding,
                             static_cast<float> (std::sin (2.0 * std::numbers::pi * 1000.0 * i / sourceRate)));
    mic.length = length;
    mic.present = true;

    for (const auto quality : { InterpolationQuality::standard, InterpolationQuality::high, InterpolationQuality::ultra,
                                InterpolationQuality::eco })
        for (const auto increment : { 48000.0 / 44100.0, std::pow (2.0, 1.0 / 12.0), 0.5 })
        {
            constexpr int n = 4000;
            std::vector<float> gain (n, 1.0f), left (n, 0.0f), right (n, 0.0f);
            const double origin = 1000.37;
            renderMic (mic, origin, 0, increment, n, gain.data(), left.data(), right.data(), quality, false);

            double error = 0.0, signal = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const auto expected =
                    std::sin (2.0 * std::numbers::pi * 1000.0 * (origin + i * increment) / sourceRate);
                error += (left[static_cast<size_t> (i)] - expected) * (left[static_cast<size_t> (i)] - expected);
                signal += expected * expected;
            }
            const auto db = 10.0 * std::log10 (error / signal);
            INFO ("quality " << static_cast<int> (quality) << " increment " << increment << " error " << db << " dB");
            const auto limit = quality == InterpolationQuality::eco
                                   ? -45.0
                                   : (quality == InterpolationQuality::standard ? -60.0 : -70.0);
            CHECK (db < limit);
            CHECK (left == right); // mono source on both sides
        }
}

TEST_CASE ("Snapshots and sounds are only freed when the audio thread is done (ENG-30)", "[engine][snapshot]")
{
    using namespace engine;
    SnapshotStore store;

    auto* sound = new SoundData();
    KitSnapshot::Ptr first (new KitSnapshot());
    first->pads[0].sound = sound;
    store.publish (first);
    store.collectGarbage();           // drops the initial empty snapshot
    CHECK (store.numRetained() == 2); // first + its sound

    const auto* used = store.acquire(); // the audio thread works with `first`
    CHECK (used == first.get());

    store.publish (KitSnapshot::Ptr (new KitSnapshot())); // pad cleared
    first = nullptr;
    store.collectGarbage();
    CHECK (store.numRetained() == 3); // new + first (in use) + sound
    CHECK (used->pads[0].sound.get() == sound);

    sound->activeVoices = 1; // a voice still plays the sound
    store.acquire();         // the next block uses the new snapshot
    store.collectGarbage();
    CHECK (store.numRetained() == 2); // new snapshot + sound (still playing)

    sound->activeVoices = 0;
    store.collectGarbage();
    CHECK (store.numRetained() == 1); // only the new snapshot
}

TEST_CASE ("Kit state round-trips through the plug-in state", "[engine][state]")
{
    Rig a;
    a.put (3, "Snare_Brass");
    a.padProperty (3, state::kitIds::chokeGroup, 5);

    juce::MemoryBlock saved;
    a.processor.getStateInformation (saved);

    Rig b;
    b.processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (b.processor.getKit().waitUntilLoaded (20000));
    CHECK (b.processor.getKit().getPadStatus (3).state == state::PadState::ready);
    CHECK (static_cast<int> (b.processor.getKit().getPadProperty (3, state::kitIds::chokeGroup)) == 5);

    const auto out = b.render (4000, { { 0, noteOn (39, 127) } }); // pad 4 = note 39
    CHECK (maxAbs (out, 0, 4000) > 0.01f);
}

TEST_CASE ("Benchmark: CPU load of 32 voices x 3 mics (SPEC 15.2)", "[.benchmark]")
{
    for (const auto quality : { engine::InterpolationQuality::standard, engine::InterpolationQuality::high })
        for (const auto tuned : { false, true })
        {
            Rig rig (48000.0, 128);
            rig.processor.getEngine().setRealtimeQuality (quality);
            for (int pad = 0; pad < 8; ++pad)
            {
                rig.put (pad, pad % 2 == 0 ? "Kick_Deep" : "Snare_Brass");
                for (int m = 0; m < 3; ++m)
                    rig.set (params::padMicId (pad, m), 1.0f);
                rig.padProperty (pad, state::kitIds::polyphony, 8);
                if (tuned)
                    rig.set (params::padId (pad, params::pad::tune), 2.0f);
            }

            std::vector<Event> events;
            for (int i = 0; i < 32; ++i)
                events.push_back ({ i * 64, noteOn (36 + i % 8, 100) });

            juce::AudioBuffer<float> block (rig.processor.getTotalNumOutputChannels(), 128);
            juce::MidiBuffer midi;
            for (const auto& e : events) // all 32 notes within the first blocks
            {
                midi.clear();
                midi.addEvent (e.message, 0);
                rig.processor.processBlock (block, midi);
            }
            midi.clear();

            const auto voices = rig.processor.getEngine().getActiveVoiceCount();
            constexpr int blocks = 150; // 0.4 s of audio, before the hits decay
            const auto start = juce::Time::getHighResolutionTicks();
            for (int b = 0; b < blocks; ++b)
                rig.processor.processBlock (block, midi);
            const auto seconds =
                juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - start);
            const auto load = seconds / (blocks * 128.0 / 48000.0) * 100.0;
            WARN ("quality " << static_cast<int> (quality) << (tuned ? " tuned" : " untuned") << ": " << voices
                             << " voices, " << load << " % of one core");
        }
}
