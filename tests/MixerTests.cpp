// M4 tests: the mixer engine (SPEC §11, §18: T-MULTI-1, solo/mute matrix, T-CLICK-1 for mute and solo).

#include "AllocationCounter.h"
#include "EngineRig.h"
#include "Fixture.h"
#include "engine/Metering.h"
#include "engine/Mixer.h"

#include <cmath>
#include <numbers>

using namespace drumblend;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
constexpr float minus3Db = 0.70710678f;

// The source file the top layer's first round robin plays for a mic of a demo sound (as T-NULL-1).
juce::AudioBuffer<float> sourceOf (const juce::String& sound, const juce::String& mic)
{
    const auto definition = demoLibrary().sound (sound);
    return readFile (juce::File (definition.layers.back().rr.front().files.at (mic)));
}

// Max |a - g * b| over a channel range.
float difference (const juce::AudioBuffer<float>& a, int channelA, const juce::AudioBuffer<float>& b, int channelB,
                  float g = 1.0f)
{
    float worst = 0.0f;
    for (int i = 0; i < std::min (a.getNumSamples(), b.getNumSamples()); ++i)
        worst = std::max (worst, std::abs (a.getSample (channelA, i) - g * b.getSample (channelB, i)));
    return worst;
}

bool channelIs (const juce::AudioBuffer<float>& out, int channel, const juce::AudioBuffer<float>& expected,
                int expectedChannel)
{
    for (int i = 0; i < out.getNumSamples(); ++i)
    {
        const auto e = i < expected.getNumSamples() ? expected.getSample (expectedChannel, i) : 0.0f;
        if (! juce::exactlyEqual (out.getSample (channel, i), e))
            return false;
    }
    return true;
}

bool silent (const juce::AudioBuffer<float>& out, int firstChannel, int numChannels)
{
    for (int ch = firstChannel; ch < firstChannel + numChannels; ++ch)
        if (out.getMagnitude (ch, 0, out.getNumSamples()) > 0.0f)
            return false;
    return true;
}

// A one-mic fixture whose mic is stereo, with different content left and right.
struct StereoFixture
{
    StereoFixture()
    {
        juce::AudioBuffer<float> audio (2, length);
        for (int n = 0; n < length; ++n)
        {
            const auto decay = std::exp (-static_cast<double> (n) / 600.0);
            audio.setSample (0, n, static_cast<float> (0.6 * decay * std::sin (0.031 * n)));
            audio.setSample (1, n, static_cast<float> (0.4 * decay * std::sin (0.017 * n + 1.0)));
        }
        source = audio;
        FixtureHit hit;
        hit.mics.push_back (audio);
        writeFixture (temp.dir, 48000.0, { { "pair" } }, { hit });
    }

    static constexpr int length = 4000;
    TempFolder temp;
    juce::AudioBuffer<float> source;
};
} // namespace

TEST_CASE ("Pan laws for mono content (MXR-02)", "[mixer]")
{
    using engine::PanLaw;
    const std::pair<PanLaw, float> centres[] { { PanLaw::zeroDb, 1.0f },
                                               { PanLaw::minus3Db, minus3Db },
                                               { PanLaw::minus4_5Db, std::pow (10.0f, -4.5f / 20.0f) },
                                               { PanLaw::minus6Db, 0.5f } };
    for (const auto& [law, centre] : centres)
    {
        INFO ("law " << static_cast<int> (law));
        const auto c = engine::panGains (0.0f, law);
        CHECK (c.left == Approx (centre).margin (0.002));
        CHECK (c.right == Approx (centre).margin (0.002));

        const auto left = engine::panGains (-1.0f, law);
        CHECK (left.left == Approx (1.0f));
        CHECK (juce::exactlyEqual (left.right, 0.0f));
        const auto right = engine::panGains (1.0f, law);
        CHECK (right.left == Approx (0.0f).margin (1.0e-6));
        CHECK (right.right == Approx (1.0f));

        // Moving right never raises the left side.
        float previous = 2.0f;
        for (int p = -100; p <= 100; p += 5)
        {
            const auto g = engine::panGains (static_cast<float> (p) / 100.0f, law);
            CHECK (g.left <= previous + 1.0e-6f);
            previous = g.left;
        }
    }

    // -3 dB is constant power everywhere; 0 dB is exactly unity at the centre (T-NULL-1).
    for (int p = -100; p <= 100; p += 10)
    {
        const auto g = engine::panGains (static_cast<float> (p) / 100.0f, PanLaw::minus3Db);
        CHECK (g.left * g.left + g.right * g.right == Approx (1.0f));
    }
    CHECK (juce::exactlyEqual (engine::panGains (0.0f, PanLaw::zeroDb).left, 1.0f));
}

TEST_CASE ("Balance for stereo content: centre unity, far side falls with a cosine (MXR-03)", "[mixer]")
{
    const auto centre = engine::balanceGains (0.0f);
    CHECK (juce::exactlyEqual (centre.left, 1.0f));
    CHECK (juce::exactlyEqual (centre.right, 1.0f));

    const auto halfRight = engine::balanceGains (0.5f);
    CHECK (halfRight.left == Approx (std::cos (0.25f * std::numbers::pi_v<float>)));
    CHECK (juce::exactlyEqual (halfRight.right, 1.0f));

    const auto hardLeft = engine::balanceGains (-1.0f);
    CHECK (juce::exactlyEqual (hardLeft.left, 1.0f));
    CHECK (hardLeft.right == Approx (0.0f).margin (1.0e-6));
}

TEST_CASE ("Solo/mute matrix truth table (MXR-07)", "[mixer]")
{
    using engine::isAudible;
    using engine::MuteSolo;

    auto audible = [] (const MuteSolo& state)
    {
        // (pad 0, mic 0), (pad 0, mic 1), (pad 1, mic 0), (pad 1, mic 1)
        return std::array<bool, 4> { isAudible (state, 0, 0), isAudible (state, 0, 1), isAudible (state, 1, 0),
                                     isAudible (state, 1, 1) };
    };
    using Row = std::array<bool, 4>;

    CHECK (audible ({}) == Row { true, true, true, true });
    CHECK (audible ({ .padMute = 0b01 }) == Row { false, false, true, true });
    CHECK (audible ({ .micMute = 0b10 }) == Row { true, false, true, false });
    CHECK (audible ({ .padSolo = 0b10 }) == Row { false, false, true, true });
    CHECK (audible ({ .micSolo = 0b01 }) == Row { true, false, true, false });
    CHECK (audible ({ .padSolo = 0b10, .micSolo = 0b01 }) == Row { false, false, true, false });
    CHECK (audible ({ .padSolo = 0b11 }) == Row { true, true, true, true });
    // Mute wins over solo, on both dimensions.
    CHECK (audible ({ .padMute = 0b10, .padSolo = 0b10 }) == Row { false, false, false, false });
    CHECK (audible ({ .micMute = 0b01, .micSolo = 0b01 }) == Row { false, false, false, false });
    // A pad solo does not touch the mic dimension and vice versa.
    CHECK (audible ({ .padSolo = 0b01, .micMute = 0b01 }) == Row { false, true, false, false });
    // The highest pad and slot.
    CHECK (isAudible ({ .padSolo = 1u << 15 }, 15, 7));
    CHECK_FALSE (isAudible ({ .micMute = 1u << 7 }, 15, 7));
}

TEST_CASE ("Pad pan and the pan law on mono mics (MXR-01/02)", "[mixer]")
{
    const auto source = sourceOf ("Kick_Deep", "cond");
    auto play = [] (engine::PanLaw law, float pan)
    {
        Rig rig;
        rig.processor.getEngine().setPanLaw (law);
        rig.put (0, "Kick_Deep");
        rig.padProperty (0, state::kitIds::alignment, "asRecorded");
        rig.set (params::padId (0, params::pad::pan), pan);
        return rig.render (32000, { { 0, noteOn (36, 127) } });
    };

    const auto unity = play (engine::PanLaw::zeroDb, 0.0f);
    CHECK (channelIs (unity, 0, source, 0));
    CHECK (channelIs (unity, 1, source, 0));

    const auto centre = play (engine::PanLaw::minus3Db, 0.0f);
    CHECK (difference (centre, 0, source, 0, minus3Db) < 1.0e-6f);
    CHECK (difference (centre, 1, source, 0, minus3Db) < 1.0e-6f);

    // Hard left: the left channel is the file, bit-exact; the right is silent.
    const auto left = play (engine::PanLaw::minus3Db, -100.0f);
    CHECK (channelIs (left, 0, source, 0));
    CHECK (silent (left, 1, 1));

    const auto halfRight = play (engine::PanLaw::minus6Db, 50.0f);
    CHECK (difference (halfRight, 0, source, 0, 0.25f) < 1.0e-6f);
    CHECK (difference (halfRight, 1, source, 0, 0.75f) < 1.0e-6f);
}

TEST_CASE ("Width and balance on stereo mics (MXR-03/04)", "[mixer]")
{
    const StereoFixture fixture;
    const auto& s = fixture.source;
    auto play = [&] (float width, float pan)
    {
        Rig rig;
        rig.processor.getEngine().setPanLaw (engine::PanLaw::minus3Db); // must not touch stereo content
        rig.put (0, fixture.temp.dir, "Fixture");
        rig.set (params::padId (0, params::pad::width), width);
        rig.set (params::padId (0, params::pad::pan), pan);
        return rig.render (StereoFixture::length + 200, { { 0, noteOn (36, 127) } });
    };

    // 100 % and centre: the recording as it is, bit-exact.
    const auto asIs = play (100.0f, 0.0f);
    CHECK (channelIs (asIs, 0, s, 0));
    CHECK (channelIs (asIs, 1, s, 1));

    float worstMono = 0.0f, worstWide = 0.0f, worstBalance = 0.0f;
    const auto mono = play (0.0f, 0.0f);
    const auto wide = play (200.0f, 0.0f);
    const auto right = play (100.0f, 100.0f);
    for (int i = 0; i < StereoFixture::length; ++i)
    {
        const auto l = s.getSample (0, i), r = s.getSample (1, i);
        const auto mid = 0.5f * (l + r);
        worstMono =
            std::max ({ worstMono, std::abs (mono.getSample (0, i) - mid), std::abs (mono.getSample (1, i) - mid) });
        worstWide = std::max ({ worstWide, std::abs (wide.getSample (0, i) - (1.5f * l - 0.5f * r)),
                                std::abs (wide.getSample (1, i) - (1.5f * r - 0.5f * l)) });
        worstBalance =
            std::max ({ worstBalance, std::abs (right.getSample (0, i)), std::abs (right.getSample (1, i) - r) });
    }
    CHECK (worstMono < 1.0e-6f);
    CHECK (worstWide < 1.0e-6f);
    CHECK (worstBalance < 1.0e-6f); // hard right: the left side is gone, the right side untouched
}

TEST_CASE ("A mic VCA scales that mic on every pad and nothing else (MXR-05, ENG-01)", "[mixer]")
{
    auto play = [] (float condDb, float ribbonDb)
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.put (1, "Snare_Brass");
        rig.set (params::micId (rig.slotOf (0, "cond"), params::mic::level), condDb);
        rig.set (params::micId (rig.slotOf (0, "ribbon"), params::mic::level), ribbonDb);
        return rig.render (24000, { { 0, noteOn (36, 127) }, { 0, noteOn (37, 127) } });
    };

    const auto reference = play (0.0f, 0.0f);
    const auto halved = play (-6.0206f, 0.0f);
    CHECK (difference (halved, 0, reference, 0, 0.5f) < 1.0e-6f);
    CHECK (difference (halved, 1, reference, 1, 0.5f) < 1.0e-6f);

    // Both pads play the condenser only: a VCA on the ribbon changes nothing.
    CHECK (identical (play (0.0f, params::faderMinDb), reference));
    CHECK (silent (play (params::faderMinDb, 0.0f), 0, 2));
}

TEST_CASE ("Mute and solo silence exactly the cells of the matrix (MXR-07, PAR-06)", "[mixer]")
{
    auto play = [] (const std::function<void (Rig&)>& setup, std::initializer_list<int> notes = { 36, 37 })
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.put (1, "Snare_Brass");
        setup (rig);
        std::vector<Event> events;
        for (const auto note : notes)
            events.push_back ({ 0, noteOn (note, 127) });
        return rig.render (24000, events);
    };
    auto nothing = [] (Rig&) {};

    const auto both = play (nothing);
    const auto kickOnly = play (nothing, { 36 });
    const auto snareOnly = play (nothing, { 37 });

    CHECK (identical (play ([] (Rig& r) { r.set (params::padId (0, params::pad::mute), 1.0f); }), snareOnly));
    CHECK (identical (play ([] (Rig& r) { r.set (params::padId (1, params::pad::solo), 1.0f); }), snareOnly));
    CHECK (identical (play (
                          [] (Rig& r)
                          {
                              r.set (params::padId (0, params::pad::solo), 1.0f);
                              r.set (params::padId (1, params::pad::solo), 1.0f);
                          }),
                      both));
    // Both pads play the condenser only: muting it silences everything, soloing another mic too.
    CHECK (
        silent (play ([] (Rig& r) { r.set (params::micId (r.slotOf (0, "cond"), params::mic::mute), 1.0f); }), 0, 2));
    CHECK (silent (play ([] (Rig& r) { r.set (params::micId (r.slotOf (0, "dyn"), params::mic::solo), 1.0f); }), 0, 2));
    CHECK (identical (play ([] (Rig& r) { r.set (params::micId (r.slotOf (0, "cond"), params::mic::solo), 1.0f); }),
                      both));
    // A slot no sound uses is inert (PAR-06): soloing or muting it changes nothing.
    CHECK (identical (play ([] (Rig& r) { r.set (params::micId (7, params::mic::solo), 1.0f); }), both));
    CHECK (identical (play ([] (Rig& r) { r.set (params::micId (7, params::mic::mute), 1.0f); }), both));
    CHECK_FALSE (identical (kickOnly, snareOnly));
}

TEST_CASE ("T-CLICK-1: mute and solo during playback fade linearly over 5 ms (MXR-08)", "[mixer][engine]")
{
    constexpr int total = 24000;
    constexpr int t = 4800;
    constexpr int fade = 240; // 5 ms at 48 kHz

    auto split = [] (const std::function<void (Rig&)>& change)
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.put (1, "Snare_Brass");
        rig.set (params::padMicId (1, 0), 0.0f); // pad 2 plays nothing, its solo only silences pad 1
        auto out = rig.render (t, { { 0, noteOn (36, 127) }, { 0, noteOn (37, 127) } });
        change (rig);
        const auto rest = rig.render (total - t, {});
        out.setSize (2, total, true);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, t, rest, ch, 0, total - t);
        return out;
    };

    const auto full = split ([] (Rig&) {});
    for (const auto& [name, change] :
         std::initializer_list<std::pair<const char*, std::function<void (Rig&)>>> {
             { "pad mute", [] (Rig& r) { r.set (params::padId (0, params::pad::mute), 1.0f); } },
             { "other pad solo", [] (Rig& r) { r.set (params::padId (1, params::pad::solo), 1.0f); } },
             { "mic mute", [] (Rig& r) { r.set (params::micId (r.slotOf (0, "cond"), params::mic::mute), 1.0f); } } })
    {
        INFO (name);
        const auto faded = split (change);
        for (int ch = 0; ch < 2; ++ch)
        {
            for (int i = 0; i < t; ++i)
                REQUIRE (juce::exactlyEqual (faded.getSample (ch, i), full.getSample (ch, i)));
            float worst = 0.0f;
            for (int i = 0; i < total - t; ++i)
            {
                const auto g = std::max (0.0f, 1.0f - static_cast<float> (i + 1) / static_cast<float> (fade));
                worst = std::max (worst, std::abs (faded.getSample (ch, t + i) - g * full.getSample (ch, t + i)));
            }
            CHECK (worst < 1.0e-5f);
        }
    }
}

TEST_CASE ("T-MULTI-1: a pad on Aux 3 plays only there; with Aux 3 disabled it falls back to Main", "[mixer]")
{
    const auto source = sourceOf ("Kick_Deep", "cond");
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.padProperty (0, state::kitIds::alignment, "asRecorded");
    rig.padProperty (0, state::kitIds::output, 2); // Aux 3
    rig.padProperty (0, state::kitIds::roundRobin, "off");

    rig.enableBus (2, true);
    CHECK (rig.processor.isOutputBusActive (2));
    REQUIRE (rig.processor.getTotalNumOutputChannels() == 4); // Main + Aux 3
    const auto routed = rig.renderAll (32000, { { 0, noteOn (36, 127) } });
    CHECK (silent (routed, 0, 2));
    CHECK (channelIs (routed, 2, source, 0));
    CHECK (channelIs (routed, 3, source, 0));

    rig.enableBus (2, false);
    CHECK_FALSE (rig.processor.isOutputBusActive (2));
    const auto fallback = rig.renderAll (32000, { { 0, noteOn (36, 127) } });
    REQUIRE (fallback.getNumChannels() == 2);
    CHECK (channelIs (fallback, 0, source, 0));
    CHECK (channelIs (fallback, 1, source, 0));

    // Routed to an aux the host has not enabled, while another aux is on: Main.
    rig.enableBus (2, true);
    rig.padProperty (0, state::kitIds::output, 4); // Aux 5, disabled
    const auto otherAux = rig.renderAll (32000, { { 0, noteOn (36, 127) } });
    CHECK (channelIs (otherAux, 0, source, 0));
    CHECK (silent (otherAux, 2, 2));
}

TEST_CASE ("The master fader acts on Main only (MXR-10)", "[mixer]")
{
    auto play = [] (float masterDb)
    {
        Rig rig;
        rig.put (0, "Kick_Deep");
        rig.put (1, "Snare_Brass");
        rig.padProperty (1, state::kitIds::output, 1); // Aux 2
        rig.enableBus (1, true);
        rig.set (params::masterLevel, masterDb);
        return rig.renderAll (24000, { { 0, noteOn (36, 127) }, { 0, noteOn (37, 127) } });
    };

    const auto reference = play (0.0f);
    const auto muted = play (params::faderMinDb);
    CHECK_FALSE (silent (reference, 0, 2));
    CHECK (silent (muted, 0, 2));
    CHECK (juce::exactlyEqual (difference (muted, 2, reference, 2), 0.0f));
    CHECK (juce::exactlyEqual (difference (muted, 3, reference, 3), 0.0f));
    CHECK (difference (play (-6.0206f), 0, reference, 0, 0.5f) < 1.0e-6f);
}

TEST_CASE ("A mono Main bus gets the average of left and right", "[mixer]")
{
    const auto source = sourceOf ("Kick_Deep", "cond");
    Rig rig;
    auto layout = rig.processor.getBusesLayout();
    layout.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    REQUIRE (rig.processor.setBusesLayout (layout));
    rig.processor.prepareToPlay (48000.0, 512);
    rig.put (0, "Kick_Deep");
    rig.padProperty (0, state::kitIds::alignment, "asRecorded");
    rig.set (params::padId (0, params::pad::pan), -100.0f);

    const auto out = rig.renderAll (32000, { { 0, noteOn (36, 127) } });
    REQUIRE (out.getNumChannels() == 1);
    CHECK (difference (out, 0, source, 0, 0.5f) < 1.0e-7f);
}

TEST_CASE ("Mixer output is identical at every block size (T-BLOCK-1 with pan, width and aux)", "[mixer][engine]")
{
    const StereoFixture fixture;
    auto setup = [&] (Rig& rig)
    {
        rig.processor.getEngine().setPanLaw (engine::PanLaw::minus4_5Db);
        rig.put (0, "Kick_Deep");
        rig.put (1, fixture.temp.dir, "Fixture");
        rig.weights (1, { { "pair", 1.0f } }); // the fixture's mic sits in kit slot 4
        rig.set (params::padId (0, params::pad::pan), -37.0f);
        rig.set (params::padId (1, params::pad::pan), 21.0f);
        rig.set (params::padId (1, params::pad::width), 140.0f);
        rig.set (params::masterLevel, -3.0f);
        rig.padProperty (1, state::kitIds::output, 3); // Aux 4
        rig.enableBus (3, true);
    };
    const std::vector<Event> events { { 10, noteOn (36, 127) }, { 333, noteOn (37, 90) }, { 5000, noteOn (36, 64) } };

    Rig reference;
    setup (reference);
    const auto expected = reference.renderAll (12000, events);
    CHECK_FALSE (silent (expected, 0, 2));
    CHECK_FALSE (silent (expected, 2, 2));

    for (const int block : { 1, 7, 441, 1024, 4096 })
    {
        INFO ("block " << block);
        Rig rig;
        setup (rig);
        CHECK (identical (rig.renderAll (12000, events, [block] (int) { return block; }), expected));
    }
}

TEST_CASE ("Meters: the audio thread accumulates, take() hands over and resets (MXR-14)", "[mixer][meter]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.put (1, "Snare_Brass");
    auto& engine = rig.processor.getEngine();
    for (int p = 0; p < 2; ++p)
        engine.getPadMeter (p).take();
    engine.getMasterMeter().take();

    // The snare clips: +12 dB pad level, and Free mode with its fader at the top (+6 dB).
    rig.padProperty (1, state::kitIds::blendMode, "free");
    rig.set (params::padMicId (1, rig.slotOf (1, "cond")), 1.0f);
    rig.set (params::padId (1, params::pad::level), 12.0f);
    const auto out = rig.render (24000, { { 0, noteOn (36, 127) }, { 0, noteOn (37, 127) } });

    const auto master = engine.getMasterMeter().take();
    CHECK (master.peak[0] == Approx (out.getMagnitude (0, 0, 24000)));
    CHECK (master.peak[1] == Approx (out.getMagnitude (1, 0, 24000)));
    double squares = 0.0;
    for (int i = 0; i < 24000; ++i)
        squares += static_cast<double> (out.getSample (0, i)) * out.getSample (0, i);
    CHECK (master.sumSquares[0] == Approx (squares).epsilon (1.0e-3));
    CHECK (master.clipped);
    CHECK (master.samples > 0);

    const auto kick = engine.getPadMeter (0).take();
    CHECK (kick.peak[0] > 0.0f);
    CHECK (kick.peak[0] <= 1.0f);
    CHECK_FALSE (kick.clipped);
    CHECK (engine.getPadMeter (1).take().clipped);
    CHECK (engine.getPadMeter (2).take().samples == 0); // empty pad

    const auto again = engine.getMasterMeter().take();
    CHECK (juce::exactlyEqual (again.peak[0], 0.0f));
    CHECK (again.samples == 0);
    CHECK_FALSE (again.clipped);
}

TEST_CASE ("Meter ballistics: peak hold and fall, 300 ms RMS, correlation, clip latch (MXR-13)", "[mixer][meter]")
{
    constexpr double rate = 48000.0;
    engine::MeterBallistics meter;

    auto block = [] (float amplitude, bool inverted, int samples)
    {
        juce::AudioBuffer<float> audio (2, samples);
        for (int i = 0; i < samples; ++i)
        {
            const auto x = amplitude * std::sin (2.0f * std::numbers::pi_v<float> * 1000.0f * static_cast<float> (i) /
                                                 static_cast<float> (rate));
            audio.setSample (0, i, x);
            audio.setSample (1, i, inverted ? -x : x);
        }
        engine::MeterTap tap;
        tap.add (audio.getReadPointer (0), audio.getReadPointer (1), samples);
        return tap.take();
    };

    meter.update (block (1.0f, false, 4800), 0.1, rate);
    CHECK (meter.getPeakDb (0) == Approx (0.0f).margin (0.01));
    CHECK (meter.getRmsDb (0) == Approx (-3.01f).margin (0.05));
    CHECK (meter.getCorrelation() == Approx (1.0f));
    CHECK_FALSE (meter.isClipped());

    // Hold for 1 s, then fall at 20 dB/s.
    meter.update ({}, 0.9, rate);
    CHECK (meter.getPeakDb (0) == Approx (0.0f).margin (0.01));
    meter.update ({}, 0.6, rate); // 0.1 s of hold left, then 0.5 s of fall
    CHECK (meter.getPeakDb (0) == Approx (-10.0f).margin (0.01));
    // After 300 ms of nothing the RMS window holds only silence.
    CHECK (meter.getRmsDb (0) <= engine::MeterBallistics::floorDb);

    // A new, lower peak takes over the falling display only once it is above it.
    meter.update (block (0.1f, true, 4800), 0.1, rate);
    CHECK (meter.getPeakDb (0) == Approx (-12.0f).margin (0.01)); // -10 - 2 dB of fall
    CHECK (meter.getCorrelation() == Approx (-1.0f));

    meter.update (block (0.5f, false, 14400), 0.3, rate); // 300 ms
    CHECK (meter.getRmsDb (1) == Approx (-9.03f).margin (0.05));
    CHECK (meter.getCorrelation() == Approx (1.0f));

    engine::MeterReading clip;
    clip.peak = { 1.5f, 0.2f };
    clip.clipped = true;
    meter.update (clip, 0.02, rate);
    meter.update ({}, 5.0, rate);
    CHECK (meter.isClipped()); // latched
    meter.clearClip();
    CHECK_FALSE (meter.isClipped());
}

TEST_CASE ("T-RT-1: the mixer does not allocate (multi-out, pan, mute ramps)", "[mixer][rt]")
{
    const StereoFixture fixture;
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.put (1, fixture.temp.dir, "Fixture");
    rig.weights (1, { { "pair", 1.0f } });
    rig.padProperty (1, state::kitIds::output, 2);
    rig.enableBus (2, true);
    rig.render (2048, { { 0, noteOn (36, 127) } }); // warm-up

    juce::AudioBuffer<float> block (rig.processor.getTotalNumOutputChannels(), 512);
    std::vector<juce::MidiBuffer> midi (40);
    for (size_t i = 0; i < midi.size(); ++i)
        midi[i].addEvent (noteOn (36 + static_cast<int> (i % 2), 100), static_cast<int> (i * 11 % 512));

    // The raw values the engine reads (as a host automating them would set them).
    auto& state = rig.processor.getParameterState();
    auto* pan = state.getRawParameterValue (params::padId (0, params::pad::pan));
    auto* mute = state.getRawParameterValue (params::padId (1, params::pad::mute));
    auto* width = state.getRawParameterValue (params::padId (1, params::pad::width));
    auto* vca = state.getRawParameterValue (params::micId (0, params::mic::level));
    allocations::Scoped scope;
    for (size_t i = 0; i < midi.size(); ++i)
    {
        pan->store (static_cast<float> (i % 5) * 50.0f - 100.0f);
        mute->store (i % 3 == 0 ? 1.0f : 0.0f);
        width->store (static_cast<float> (i % 4) * 50.0f);
        vca->store (i % 2 == 0 ? -6.0f : 0.0f);
        rig.processor.processBlock (block, midi[i]);
    }
    CHECK (scope.finish() == 0);
}
