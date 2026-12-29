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

#include "EngineRig.h"
#include "Fixture.h"

using namespace drumblend;
using namespace drumblend::enginetest;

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
    juce::AudioBuffer<float> buf (1, length + 2 * samplePadding);
    buf.clear();
    for (int i = 0; i < length; ++i)
        buf.setSample (0, i + samplePadding,
                       static_cast<float> (std::sin (2.0 * std::numbers::pi * 1000.0 * i / sourceRate)));
    mic.encodeFromPadded (buf, length, StorageFormat::float32);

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
            CHECK (std::all_of (right.begin(), right.end(), [] (float x) { return juce::exactlyEqual (x, 0.0f); }));
            // A mono mic writes its one channel only (the pad's mono sum, MXR-01).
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

TEST_CASE ("T-SR-1: sample rate sweep onset accuracy and +12 st High quality aliasing", "[engine][interpolation][sr]")
{
    using namespace engine;
    SincTable::prepareAll();

    // 1. Onset accuracy < 0.1 source sample across 44.1 / 48 / 88.2 / 96 / 192 kHz.
    constexpr double sourceRate = 48000.0;
    constexpr int pulseLen = 4096;
    constexpr double pulseCentre = 1000.0;
    MicAudio pulse;
    juce::AudioBuffer<float> pulseBuf (1, pulseLen + 2 * samplePadding);
    pulseBuf.clear();
    for (int i = 0; i < pulseLen; ++i)
    {
        const auto x = static_cast<double> (i) - pulseCentre;
        const auto arg = std::numbers::pi * 0.7 * x; // band-limited to 0.35 * fs
        const auto sinc = std::abs (arg) < 1.0e-12 ? 1.0 : std::sin (arg) / arg;
        const auto win = std::abs (x) < 128.0 ? 0.5 * (1.0 + std::cos (std::numbers::pi * x / 128.0)) : 0.0;
        pulseBuf.setSample (0, i + samplePadding, static_cast<float> (sinc * win));
    }
    pulse.encodeFromPadded (pulseBuf, pulseLen, StorageFormat::float32);

    for (const auto hostRate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        const auto increment = sourceRate / hostRate;
        const auto outLen = static_cast<int> (std::ceil (2200.0 / increment));
        std::vector<float> gain (static_cast<size_t> (outLen), 1.0f), left (static_cast<size_t> (outLen), 0.0f);
        renderMic (pulse, 0.0, 0, increment, outLen, gain.data(), left.data(), nullptr, InterpolationQuality::high,
                   false);

        int peakIdx = 1;
        for (int i = 2; i + 1 < outLen; ++i)
            if (left[static_cast<size_t> (i)] > left[static_cast<size_t> (peakIdx)])
                peakIdx = i;
        const double ym = left[static_cast<size_t> (peakIdx - 1)];
        const double y0 = left[static_cast<size_t> (peakIdx)];
        const double yp = left[static_cast<size_t> (peakIdx + 1)];
        const double denom = (ym - 2.0 * y0 + yp);
        const double delta = std::abs (denom) > 1.0e-12 ? 0.5 * (ym - yp) / denom : 0.0;
        const double measuredSrc = (static_cast<double> (peakIdx) + delta) * increment;
        INFO ("hostRate " << hostRate << " measured " << measuredSrc << " expected " << pulseCentre);
        CHECK (std::abs (measuredSrc - pulseCentre) < 0.1);
    }

    // 2. Pitch +12 st (increment = 2.0) with High quality: signal above fs/4 must not alias above -90 dBFS.
    constexpr int toneLen = 16384;
    MicAudio tone;
    juce::AudioBuffer<float> toneBuf (1, toneLen + 2 * samplePadding);
    toneBuf.clear();
    // 16 kHz at 48 kHz -> 32 kHz at +12 st (well above Nyquist = 24 kHz); stopband must attenuate below -90 dBFS.
    for (int i = 0; i < toneLen; ++i)
        toneBuf.setSample (0, i + samplePadding,
                           static_cast<float> (std::sin (2.0 * std::numbers::pi * 16000.0 * i / sourceRate)));
    tone.encodeFromPadded (toneBuf, toneLen, StorageFormat::float32);

    constexpr int n = 4096;
    std::vector<float> gain (n, 1.0f), out (n, 0.0f);
    renderMic (tone, 512.0, 0, 2.0, n, gain.data(), out.data(), nullptr, InterpolationQuality::high, false);
    float peak = 0.0f;
    for (int i = 128; i < n - 128; ++i)
        peak = std::max (peak, std::abs (out[static_cast<size_t> (i)]));
    const auto aliasDb = juce::Decibels::gainToDecibels (peak, -160.0f);
    INFO ("+12 st High quality aliasing peak " << aliasDb << " dBFS");
    CHECK (aliasDb < -90.0f);
}

TEST_CASE ("ENG-07: early-ending mic stream gets a 64-sample safety fade", "[engine]")
{
    TempFolder temp;
    juce::AudioBuffer<float> longMic (1, 1000), shortMic (1, 300);
    for (int i = 0; i < longMic.getNumSamples(); ++i)
        longMic.setSample (0, i, 0.5f);
    for (int i = 0; i < shortMic.getNumSamples(); ++i)
        shortMic.setSample (0, i, 0.5f);

    writeFixture (temp / "lib", 48000.0, { { "long" }, { "short" } }, { { { longMic, shortMic }, 0 } });

    library::LibraryDefinition lib;
    library::SoundDefinition def;
    REQUIRE (library::manifest::readFile (temp / "lib/library.json", lib).wasOk());
    REQUIRE (library::manifest::readFile (temp / "lib/Test/Fixture/sound.json", def).wasOk());

    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);
    engine::SoundData::Ptr sound;
    REQUIRE (engine::loadSound (temp / "lib", lib, def, formats, sound).wasOk());

    const auto& hit = sound->layers[0].rr[0];
    // Long mic ends at hit length: left untouched.
    CHECK (hit.mics[0].sample (0, 999) == Catch::Approx (0.5f));
    // Short mic ended early above -80 dBFS: faded linearly to 0 over its last 64 samples.
    CHECK (hit.mics[1].sample (0, 200) == Catch::Approx (0.5f));
    CHECK (hit.mics[1].sample (0, 299) == Catch::Approx (0.0f).margin (1e-5));
    CHECK (std::abs (hit.mics[1].sample (0, 299) - hit.mics[1].sample (0, 298)) < 0.02f);
}

TEST_CASE ("ENG-15 and ENG-16: recommended polyphony and pad-level global voice stealing", "[engine][kit]")
{
    TempFolder temp;
    juce::AudioBuffer<float> tone (1, 8000);
    for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample (0, i, static_cast<float> (0.5 * std::sin (2.0 * std::numbers::pi * 400.0 * i / 48000.0)));
    writeFixture (temp / "lib", 48000.0, { { "a" } }, { { { tone }, 0 } });

    // Patch recommendedPolyphony = 3 into sound.json.
    library::SoundDefinition def;
    REQUIRE (library::manifest::readFile (temp / "lib/Test/Fixture/sound.json", def).wasOk());
    def.recommendedPolyphony = 3;
    REQUIRE (library::manifest::writeJsonFile (temp / "lib/Test/Fixture/sound.json", library::manifest::toVar (def))
                 .wasOk());

    Rig rig;
    rig.put (0, temp / "lib", "Fixture");
    CHECK (static_cast<int> (rig.processor.getKit().getPadProperty (0, state::kitIds::polyphony)) == 3);

    // ENG-16: global voice stealing considers pad level (quiet pad stolen before loud pad).
    rig.enableBus (1, true);
    rig.processor.getEngine().prepare (48000.0, 512, 2);
    rig.put (1, temp / "lib", "Fixture");
    rig.set (params::padId (0, params::pad::level), 0.0f);
    rig.set (params::padId (1, params::pad::level), -24.0f);
    rig.padProperty (0, state::kitIds::output, 0);
    rig.padProperty (1, state::kitIds::output, 1);
    rig.padProperty (0, state::kitIds::polyphony, 4);
    rig.padProperty (1, state::kitIds::polyphony, 4);

    // Trigger pad 0 (loud), then pad 1 (quiet), then pad 0 again -> voice limit 2 must steal pad 1 (quiet).
    const auto out =
        rig.renderAll (2000, { { 0, noteOn (36, 127) }, { 100, noteOn (37, 127) }, { 200, noteOn (36, 127) } });
    // After the 5 ms steal fade (240 samples), Aux 2 (channel 2) must be silent while Main (channel 0) keeps ringing.
    CHECK (out.getMagnitude (2, 600, 1200) < 1e-4f);
    CHECK (out.getMagnitude (0, 600, 1200) > 0.2f);
}

TEST_CASE ("ENG-31: changing or clearing a pad sound preserves ringing voice tail", "[engine][kit]")
{
    TempFolder temp;
    juce::AudioBuffer<float> tone (1, 12000);
    for (int i = 0; i < tone.getNumSamples(); ++i)
        tone.setSample (0, i, static_cast<float> (0.5 * std::sin (2.0 * std::numbers::pi * 400.0 * i / 48000.0)));
    writeFixture (temp / "lib", 48000.0, { { "a" } }, { { { tone }, 0 } });

    Rig rig;
    rig.put (0, temp / "lib", "Fixture");
    rig.settle();

    // Start a long ringing voice on pad 0.
    const auto startOut = rig.render (256, { { 0, noteOn (36, 127) } });
    REQUIRE (maxAbs (startOut, 0, 256) > 0.2f);
    REQUIRE (rig.processor.getEngine().getActiveVoiceCount() == 1);

    // Clear the pad while the voice is ringing: the tail must hold its last gains well past the 10 ms ramp (480 smp).
    rig.processor.getKit().clearPad (0);
    const auto tailOut = rig.render (4000, {});
    CHECK (maxAbs (tailOut, 1000, 2500) > 0.2f);
    CHECK (rig.processor.getEngine().getActiveVoiceCount() == 1);
}

TEST_CASE ("RT-01: incoming SysEx messages do not allocate on the audio thread", "[engine][rt]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.settle();

    juce::AudioBuffer<float> block (rig.processor.getTotalNumOutputChannels(), 256);
    std::array<std::uint8_t, 64> sysexPayload {};
    sysexPayload.fill (0x42);
    const auto sysex =
        juce::MidiMessage::createSysExMessage (sysexPayload.data(), static_cast<int> (sysexPayload.size()));

    juce::MidiBuffer midi;
    midi.addEvent (sysex, 0);
    midi.addEvent (noteOn (36, 110), 16);

    allocations::beginCounting();
    rig.processor.processBlock (block, midi);
    const auto allocs = allocations::endCounting();

    CHECK (allocs == 0);
    CHECK (block.getMagnitude (0, 0, 256) > 0.01f);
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
