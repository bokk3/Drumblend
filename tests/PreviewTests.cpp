#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "EngineRig.h"
#include "engine/Metering.h"
#include "engine/Preview.h"
#include "state/Settings.h"

// M5 support: previews (GUI-33, GUI-42), momentary loudness, the settings file (§13.4), and the kit state the GUI
// edits (velocity zones, layer enable, pad copy/paste, live layer feedback).
using namespace drumblend;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
double rms (const juce::AudioBuffer<float>& a)
{
    double s = 0.0;
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (int i = 0; i < a.getNumSamples(); ++i)
            s += static_cast<double> (a.getSample (c, i)) * a.getSample (c, i);
    return std::sqrt (s / std::max (1, a.getNumChannels() * a.getNumSamples()));
}

float maxDifference (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b, int length)
{
    float d = 0.0f;
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < length; ++i)
            d = std::max (d, std::abs (a.getSample (c, i) - b.getSample (c, i)));
    return d;
}
} // namespace

TEST_CASE ("A preview sounds exactly like the pad (GUI-42)", "[preview]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    auto& kit = rig.processor.getKit();
    const auto sound = kit.getPadSound (0);
    REQUIRE (sound != nullptr);
    const auto mics = kit.getPadMics (0);

    // The pad: one mic at 100 %, velocity 100.
    rig.weights (0, { { mics[0].id.toRawUTF8(), 1.0f } });
    const auto pad = rig.render (48000, { { 0, noteOn (36, 100) } });

    engine::PreviewRequest request;
    request.sound = sound;
    request.velocity = 100;
    request.raw[0] = 1.0f;
    request.blendLaw = sound->defaultBlendLaw;
    request.panLaw = engine::PanLaw::zeroDb; // as the rig
    request.gainDb = 0.0f;
    const auto preview = engine::renderPreview (request, 48000.0);
    REQUIRE (preview.getNumSamples() > 1000);
    const auto length = std::min (preview.getNumSamples(), pad.getNumSamples());
    CHECK (maxDifference (pad, preview, length) < 1.0e-4f);

    SECTION ("fixed -6 dB trim")
    {
        request.gainDb = -6.0f;
        const auto quieter = engine::renderPreview (request, 48000.0);
        CHECK (rms (quieter) / rms (preview) == Approx (juce::Decibels::decibelsToGain (-6.0)).margin (1e-4));
    }
}

TEST_CASE ("Preview player: plays, interrupts, stops, frees on the message thread", "[preview]")
{
    engine::PreviewPlayer player;
    juce::AudioBuffer<float> audio (2, 1000);
    for (int i = 0; i < 1000; ++i)
    {
        audio.setSample (0, i, static_cast<float> (i) * 0.001f);
        audio.setSample (1, i, -static_cast<float> (i) * 0.001f);
    }
    engine::PreviewClip::Ptr clip (new engine::PreviewClip (audio, 48000.0));

    player.play (clip);
    std::vector<float> left (400, 0.0f), right (400, 0.0f);
    player.mix (left.data(), right.data(), 400, 48000.0);
    CHECK (player.isPlaying());
    CHECK (left[399] == Approx (0.399f));
    CHECK (right[10] == Approx (-0.010f));

    // The next preview interrupts the current one.
    juce::AudioBuffer<float> silence (2, 100);
    silence.clear();
    engine::PreviewClip::Ptr second (new engine::PreviewClip (silence, 48000.0));
    player.play (second);
    std::fill (left.begin(), left.end(), 0.0f);
    player.mix (left.data(), right.data(), 400, 48000.0);
    CHECK (std::abs (left[50]) < 1.0e-9f); // the second clip is silent
    CHECK_FALSE (player.isPlaying());      // and short: finished within this block

    player.collectGarbage();
    CHECK (clip->getReferenceCount() == 1); // only ours: the player released it on the message thread

    SECTION ("stop")
    {
        player.play (clip);
        player.mix (left.data(), right.data(), 10, 48000.0);
        player.stop();
        std::fill (left.begin(), left.end(), 0.0f);
        player.mix (left.data(), right.data(), 10, 48000.0);
        CHECK (std::abs (left[5]) < 1.0e-9f);
    }

    SECTION ("a clip for another sample rate is dropped")
    {
        player.play (clip);
        std::fill (left.begin(), left.end(), 0.0f);
        player.mix (left.data(), right.data(), 10, 44100.0);
        CHECK (std::abs (left[5]) < 1.0e-9f);
    }
}

TEST_CASE ("Preview service: pad previews reach Main; A/B is level-matched (GUI-33)", "[preview]")
{
    Rig rig;
    rig.put (0, "Snare_Brass");
    auto& previews = rig.processor.getPreviews();

    state::PadPreview preview;
    preview.pad = 0;
    previews.previewPad (preview);
    REQUIRE (previews.waitForIdle (20000));
    const auto aligned = previews.getLastClip();
    REQUIRE (aligned != nullptr);
    const auto out = rig.render (4800, {});
    CHECK (maxAbs (out, 0, 4800) > 0.01f); // the preview plays on Main without any note

    preview.asRecorded = true;
    previews.previewPad (preview);
    REQUIRE (previews.waitForIdle (20000));
    const auto raw = previews.getLastClip();
    REQUIRE (raw != aligned);
    CHECK (rms (raw->audio) == Approx (rms (aligned->audio)).epsilon (0.01));

    SECTION ("browser preview of a sound that is not on a pad")
    {
        state::SoundPreview sound;
        sound.libraryRoot = demoLibrary().root;
        sound.soundId = "Kick_Deep";
        sound.soloMic = 0;
        previews.previewSound (sound);
        REQUIRE (previews.waitForIdle (20000));
        REQUIRE (previews.getLastPreviewSound() != nullptr);
        CHECK (previews.getLastPreviewSound()->soundId == "Kick_Deep");
        CHECK (previews.getLastClip()->audio.getMagnitude (0, previews.getLastClip()->audio.getNumSamples()) > 0.0f);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Momentary loudness: EBU Tech 3341 case 1 (1 kHz at -23 dBFS = -23 LUFS)", "[meter][loudness]")
{
    for (const auto rate : { 44100.0, 48000.0, 96000.0 })
    {
        INFO ("rate " << rate);
        engine::LoudnessTap tap;
        tap.prepare (rate);
        engine::LoudnessMeter meter;
        const auto amplitude = juce::Decibels::decibelsToGain (-23.0f);
        const auto blockSize = 480;
        std::vector<float> block (static_cast<size_t> (blockSize));
        double phase = 0.0;
        for (int b = 0; b < static_cast<int> (rate) / blockSize * 2; ++b)
        {
            for (auto& x : block)
            {
                x = amplitude * static_cast<float> (std::sin (phase));
                phase += juce::MathConstants<double>::twoPi * 1000.0 / rate;
            }
            tap.add (block.data(), block.data(), blockSize);
            if (b % 4 == 3)
                meter.update (tap.take(), 0.04, rate);
        }
        CHECK (meter.getMomentaryLufs() == Approx (-23.0f).margin (0.1));
    }

    SECTION ("silence")
    {
        engine::LoudnessMeter meter;
        meter.update ({}, 0.5, 48000.0);
        CHECK (meter.getMomentaryLufs() == Approx (engine::LoudnessMeter::floorLufs));
    }
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Settings file: round trip, defaults, damaged files, other instances (SPEC 13.4, ST-11)", "[settings]")
{
    TempFolder temp;
    const auto file = temp / "settings.json";

    {
        state::Settings settings (file);
        CHECK (settings.get().panLaw == engine::PanLaw::minus3Db);
        CHECK_FALSE (file.existsAsFile()); // nothing written until something changes
        settings.update (
            [] (state::SettingsData& d)
            {
                d.panLaw = engine::PanLaw::minus6Db;
                d.libraryFolders.add ("C:/Libraries/One");
                d.noteNames = state::NoteNames::c5;
                d.guiScale = 1.5f;
            });
        CHECK (file.existsAsFile());
    }
    {
        state::Settings again (file);
        const auto d = again.get();
        CHECK (d.panLaw == engine::PanLaw::minus6Db);
        CHECK (d.libraryFolders == juce::StringArray { "C:/Libraries/One" });
        CHECK (d.noteNames == state::NoteNames::c5);
        CHECK (d.guiScale == Approx (1.5f));
    }

    SECTION ("another instance's change is picked up")
    {
        state::Settings a (file), b (file);
        a.update ([] (state::SettingsData& d) { d.maxVoices = 64; });
        CHECK (b.reload().wasOk());
        CHECK (b.get().maxVoices == 64);
    }

    SECTION ("invalid values keep their defaults")
    {
        file.replaceWithText (R"({ "maxVoices": 100000, "panLaw": "loud", "guiScale": "big", "tooltips": 3 })");
        state::Settings s (file);
        CHECK (s.get().maxVoices == 512); // clamped
        CHECK (s.get().panLaw == engine::PanLaw::minus3Db);
        CHECK (s.get().guiScale == Approx (1.0f));
        CHECK (s.get().tooltips);
    }

    SECTION ("a damaged file keeps the defaults")
    {
        file.replaceWithText ("{ not json");
        state::Settings s (file);
        CHECK (s.get().maxVoices == engine::defaultMaxVoices);
    }

    SECTION ("note names")
    {
        CHECK (state::noteName (60, state::NoteNames::c3) == "C3");
        CHECK (state::noteName (60, state::NoteNames::c5) == "C5");
        CHECK (state::noteName (36, state::NoteNames::c3) == "C1");
    }
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Kit state for the GUI: zones, disabled layers, vMin/vMax drive the engine (VEL-01..05)", "[kit][velocity]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    auto& kit = rig.processor.getKit();
    const auto layers = kit.getPadNumLayers (0);
    REQUIRE (layers >= 3);
    auto& activity = rig.processor.getEngine().getPadActivity (0);

    auto layerFor = [&] (int velocity)
    {
        rig.render (512, { { 0, noteOn (36, velocity) } });
        return activity.layer.load();
    };

    // Library zones: the loudest layer at 127, the softest at 1.
    CHECK (layerFor (1) == 0);
    CHECK (layerFor (127) == layers - 1);

    SECTION ("custom zones (VEL-04)")
    {
        // Layer 0 up to 100; the others share 101-127.
        std::vector<std::pair<int, int>> zones { { 1, 100 } };
        for (int l = 1; l < layers; ++l)
            zones.emplace_back (100 + l, l == layers - 1 ? 127 : 100 + l);
        kit.setZones (0, zones);
        CHECK (kit.getZones (0) == zones);
        CHECK (layerFor (90) == 0);
        kit.setZones (0, {});
        CHECK (kit.getZones (0) == kit.getLibraryZones (0));
    }

    SECTION ("a disabled layer is absorbed by its neighbours (VEL-05)")
    {
        kit.setLayerEnabled (0, 0, false);
        CHECK_FALSE (kit.getLayerEnabled (0)[0]);
        CHECK (layerFor (1) == 1);
        // The last enabled layer cannot be disabled.
        for (int l = 1; l < layers; ++l)
            kit.setLayerEnabled (0, l, false);
        const auto flags = kit.getLayerEnabled (0);
        CHECK (std::count (flags.begin(), flags.end(), true) == 1);
    }

    SECTION ("vMin / vMax and the live velocity (VEL-01, GUI-15)")
    {
        kit.setPadProperty (0, state::kitIds::velMin, 100);
        layerFor (1);
        CHECK (activity.shapedVelocity.load() == Approx (100.0f));
        CHECK (activity.velocity.load() == 1);
    }
}

TEST_CASE ("Kit state for the GUI: copy/paste pads, mic slot identity, memory", "[kit]")
{
    Rig rig;
    rig.put (0, "Snare_Brass");
    auto& kit = rig.processor.getKit();
    kit.setPadProperty (0, state::kitIds::padName, "Main snare");
    kit.setPadProperty (0, state::kitIds::chokeGroup, 3);

    kit.pastePad (5, kit.copyPad (0));
    rig.settle();
    CHECK (kit.getPadProperty (5, state::kitIds::soundId).toString() == "Snare_Brass");
    CHECK (kit.getPadProperty (5, state::kitIds::padName).toString() == "Main snare");
    CHECK (static_cast<int> (kit.getPadProperty (5, state::kitIds::chokeGroup)) == 3);
    CHECK (kit.getPadNotes (5) == juce::Array<int> { 41 }); // the MIDI note stays with the pad
    CHECK (kit.getPadStatus (5).state == state::PadState::ready);

    const auto slots = kit.getMicSlots();
    for (const auto& mic : kit.getPadMics (0))
    {
        const auto& info = slots[static_cast<size_t> (mic.slot)];
        CHECK (info.assigned);
        CHECK (info.used);
        CHECK (info.shortName.isNotEmpty());
    }
    // Each loaded sound counts once; the pasted pad loaded its own copy (a shared cache comes with M7).
    const auto a = kit.getPadSound (0), b = kit.getPadSound (5);
    CHECK (kit.getLoadedBytes() == a->bytes + (b != a ? b->bytes : 0));
}
