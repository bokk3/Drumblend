#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "EngineRig.h"
#include "Fixture.h"
#include "PluginEditor.h"
#include "gui/MixerView.h"
#include "gui/SettingsPanel.h"
#include "import/DemoLibrary.h"
#include "import/ImportSession.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"
#include "state/MemoryManager.h"
#include "state/Presets.h"

#include <cmath>
#include <numbers>

// M7 Memory & edge cases (SPEC §7.7, MXR-06, T-MEM-1..6).
using namespace drumblend;
using namespace drumblend::engine;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
struct MemoryTestGuard
{
    ~MemoryTestGuard()
    {
        engine::setAllocationFailureForTesting (0);
        state::MemoryManager::setPhysicalRamForTesting (0);
    }
};

juce::File write24BitSineWav (const juce::File& file, double sampleRate, int length, double freqHz)
{
    file.getParentDirectory().createDirectory();
    juce::AudioBuffer<float> buf (1, length);
    for (int i = 0; i < length; ++i)
    {
        const auto raw = std::sin (2.0 * std::numbers::pi * freqHz * i / sampleRate) * 0.8;
        // Quantize to exact 24-bit grid so Float32 WAV reader and Int24 storage match bit-for-bit.
        const auto q = std::llround (raw * 8388608.0);
        buf.setSample (0, i, static_cast<float> (static_cast<double> (q) / 8388608.0));
    }
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    REQUIRE (stream != nullptr);
    const auto opts =
        juce::AudioFormatWriterOptions {}.withSampleRate (sampleRate).withNumChannels (1).withBitsPerSample (24);
    auto writer = wav.createWriterFor (stream, opts);
    REQUIRE (writer != nullptr);
    REQUIRE (writer->writeFromAudioSampleBuffer (buf, 0, length));
    return file;
}
} // namespace

TEST_CASE ("T-MEM-1: allocation failure injection degrades gracefully with MEM-09 fallbacks", "[memory][engine]")
{
    MemoryTestGuard guard;
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds.resize (1); // Kick_Deep: 3 layers x 2 RRs
    importer::demo::generate (spec, temp / "src");

    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    // Fail the 2nd hit-group mic allocation during load -> partial load, no crash.
    engine::setAllocationFailureForTesting (2);

    Rig rig;
    REQUIRE (rig.processor.getKit().assignSound (0, temp / "lib", "Kick_Deep").wasOk());
    REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
    engine::setAllocationFailureForTesting (0);

    const auto status = rig.processor.getKit().getPadStatus (0);
    CHECK (status.state == state::PadState::partial);
    CHECK (status.failedHits >= 1);

    // Audio thread remains unaffected and produces audible audio across low/mid/high velocities via MEM-09 fallbacks.
    for (const int vel : { 20, 70, 127 })
    {
        const auto out = rig.render (4096, { { 0, noteOn (36, vel) } });
        CHECK (maxAbs (out, 0, 4096) > 0.005f);
    }
}

TEST_CASE ("T-MEM-2: pre-load estimate matches actual allocation within 1 percent for all formats", "[memory]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds = importer::demo::Spec::defaultSounds();
    importer::demo::generate (spec, temp / "src");

    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    library::LibraryDefinition lib;
    library::SoundDefinition def;
    REQUIRE (library::manifest::readFile (temp / "lib/library.json", lib).wasOk());
    REQUIRE (library::manifest::readFile (temp / "lib/Sounds/Snare/Snare_Brass/sound.json", def).wasOk());

    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);

    for (const auto fmt : { StorageFormat::float32, StorageFormat::int24, StorageFormat::int16 })
    {
        const auto est = estimateSoundBytes (lib, def, fmt);
        SoundData::Ptr sound;
        LoadOptions opts;
        opts.format = fmt;
        REQUIRE (loadSound (temp / "lib", lib, def, formats, sound, opts).wasOk());
        REQUIRE (sound != nullptr);
        const auto ratio = static_cast<double> (sound->bytes) / static_cast<double> (std::max<size_t> (1, est));
        INFO ("format " << static_cast<int> (fmt) << " est=" << est << " actual=" << sound->bytes);
        CHECK (std::abs (ratio - 1.0) <= 0.01);
    }

    // Also verify estimate with purged mic + RR cap.
    const juce::StringArray purged { lib.mics.front().id };
    const auto estFiltered = estimateSoundBytes (lib, def, StorageFormat::int16, purged, 1);
    SoundData::Ptr filtered;
    LoadOptions opts;
    opts.format = StorageFormat::int16;
    opts.purgedMics = purged;
    opts.maxRoundRobins = 1;
    REQUIRE (loadSound (temp / "lib", lib, def, formats, filtered, opts).wasOk());
    const auto ratio = static_cast<double> (filtered->bytes) / static_cast<double> (std::max<size_t> (1, estFiltered));
    CHECK (std::abs (ratio - 1.0) <= 0.01);
}

TEST_CASE ("T-MEM-3: missing RR, layer and mic follow MEM-09 fallback rules", "[memory][engine]")
{
    SnapshotStore store;
    DrumEngine engine (store);
    engine.prepare (48000.0, 256, 16);

    auto makeToneMic = [] (float amp)
    {
        MicAudio mic;
        constexpr int len = 2048;
        juce::AudioBuffer<float> buf (1, len + 2 * samplePadding);
        buf.clear();
        for (int i = 0; i < len; ++i)
            buf.setSample (0, i + samplePadding, amp);
        mic.encodeFromPadded (buf, len, StorageFormat::float32);
        return mic;
    };

    // 3 layers (vel 1-42, 43-84, 85-127), 2 mics.
    // Layer 0 (soft): 2 RRs, RR 0 unloaded (loaded=false), RR 1 loaded with mic0=0.4, mic1 missing!
    // Layer 1 (mid):  1 RR unloaded (missing layer -> must fall back to layer 0, preferring softer!)
    // Layer 2 (loud): 1 RR loaded with mic0=0.9, mic1=0.9
    SoundData::Ptr sound (new SoundData());
    sound->mics = { { "m0", 1.0f, 1, 0.0, true }, { "m1", 1.0f, 1, 0.0, true } };

    LayerAudio l0;
    l0.velLo = 1;
    l0.velHi = 42;
    HitAudio l0r0;
    l0r0.loaded = false; // missing RR
    HitAudio l0r1;
    l0r1.loaded = true;
    l0r1.length = 2048;
    l0r1.mics[0] = makeToneMic (0.4f);
    l0r1.mics[1].present = false; // missing mic on this hit
    l0.rr = { std::move (l0r0), std::move (l0r1) };

    LayerAudio l1;
    l1.velLo = 43;
    l1.velHi = 84;
    HitAudio l1r0;
    l1r0.loaded = false; // missing layer
    l1.rr = { std::move (l1r0) };

    LayerAudio l2;
    l2.velLo = 85;
    l2.velHi = 127;
    HitAudio l2r0;
    l2r0.loaded = true;
    l2r0.length = 2048;
    l2r0.mics[0] = makeToneMic (0.9f);
    l2r0.mics[1] = makeToneMic (0.9f);
    l2.rr = { std::move (l2r0) };

    sound->layers = { std::move (l0), std::move (l1), std::move (l2) };

    KitSnapshot::Ptr snap (new KitSnapshot());
    auto& pad = snap->pads[0];
    pad.sound = sound;
    pad.notes = { 36, -1, -1, -1 };
    pad.micSlot = { 0, 1, -1, -1, -1, -1, -1, -1 };
    pad.blendMode = BlendMode::linked;
    pad.blendLaw = BlendLaw::linear;
    VelocitySettings vs;
    vs.intraLayerDb = 0.0f;
    pad.velocity = VelocityMap::build (vs, { { 1, 42 }, { 43, 84 }, { 85, 127 } }, { 0.0f, 0.0f, 0.0f }, 0.0f);
    snap->buildNoteMap();
    store.publish (snap);

    auto renderNote = [&] (int vel)
    {
        juce::AudioBuffer<float> buf (2, 256);
        buf.clear();
        OutputBuses buses {};
        buses[0] = { buf.getWritePointer (0), buf.getWritePointer (1) };
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 36, static_cast<juce::uint8> (vel)), 0);
        engine.process (buses, 256, midi, false, false);
        return buf.getMagnitude (0, 0, 256);
    };

    // 1. Triggering layer 0 (RR 0 unloaded -> falls back to loaded RR 1).
    const auto magL0 = renderNote (20);
    CHECK (magL0 > 0.1f);
    CHECK (engine.getPadActivity (0).layer.load() == 0);

    // 2. Triggering missing layer 1 (equidistant from layer 0 and layer 2) -> prefers softer layer 0!
    const auto magL1 = renderNote (64);
    CHECK (magL1 > 0.1f);
    CHECK (engine.getPadActivity (0).layer.load() == 0);

    // 3. Nothing loaded -> note ignored silently.
    SoundData::Ptr emptySound (new SoundData());
    emptySound->mics = { { "m0", 1.0f, 1, 0.0, false } };
    LayerAudio emptyLayer;
    emptyLayer.velLo = 1;
    emptyLayer.velHi = 127;
    emptySound->layers = { std::move (emptyLayer) };
    KitSnapshot::Ptr emptySnap (new KitSnapshot());
    emptySnap->pads[0] = pad;
    emptySnap->pads[0].sound = emptySound;
    emptySnap->buildNoteMap();
    store.publish (emptySnap);
    // Let previous voices finish by killing via new prepare or checking no new voice starts on empty sound.
    engine.prepare (48000.0, 256, 16);
    CHECK (renderNote (100) == Approx (0.0f).margin (1e-6f));
    CHECK (engine.getActiveVoiceCount() == 0);
}

TEST_CASE ("T-MEM-4: Int24 is bit-exact for 24-bit sources and Int16 error stays below -90 dBFS", "[memory][dsp]")
{
    TempFolder temp;
    const auto wavFile = write24BitSineWav (temp / "sine24.wav", 48000.0, 16384, 997.0);

    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (wavFile));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> padded (1, static_cast<int> (reader->lengthInSamples) + 2 * samplePadding);
    padded.clear();
    REQUIRE (reader->read (padded.getArrayOfWritePointers(), 1, 0, static_cast<int> (reader->lengthInSamples)));
    // Shift read data into padded region.
    juce::AudioBuffer<float> shifted (1, static_cast<int> (reader->lengthInSamples) + 2 * samplePadding);
    shifted.clear();
    shifted.copyFrom (0, samplePadding, padded, 0, 0, static_cast<int> (reader->lengthInSamples));

    MicAudio m32, m24, m16;
    m32.encodeFromPadded (shifted, reader->lengthInSamples, StorageFormat::float32);
    m24.encodeFromPadded (shifted, reader->lengthInSamples, StorageFormat::int24);
    m16.encodeFromPadded (shifted, reader->lengthInSamples, StorageFormat::int16, 42u);

    // Byte sizes: Int24 = 75 % of Float32, Int16 = 50 % of Float32.
    CHECK (m24.allocatedBytes() * 4 == m32.allocatedBytes() * 3);
    CHECK (m16.allocatedBytes() * 2 == m32.allocatedBytes());

    // Render all 3 formats through Interpolator::renderMic (direct + sinc).
    constexpr int n = 8192;
    std::vector<float> gain (n, 1.0f), out32 (n, 0.0f), out24 (n, 0.0f), out16 (n, 0.0f);
    renderMic (m32, 256.0, 0, 1.0, n, gain.data(), out32.data(), nullptr, InterpolationQuality::standard, true);
    renderMic (m24, 256.0, 0, 1.0, n, gain.data(), out24.data(), nullptr, InterpolationQuality::standard, true);
    renderMic (m16, 256.0, 0, 1.0, n, gain.data(), out16.data(), nullptr, InterpolationQuality::standard, true);

    float maxDiff24 = 0.0f;
    double err16SumSq = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const auto idx = static_cast<size_t> (i);
        maxDiff24 = std::max (maxDiff24, std::abs (out32[idx] - out24[idx]));
        const auto d16 = static_cast<double> (out32[idx] - out16[idx]);
        err16SumSq += d16 * d16;
    }
    const auto rmsErr16Db = 20.0 * std::log10 (std::sqrt (err16SumSq / n) + 1e-12);
    INFO ("Int24 maxDiff=" << maxDiff24 << " Int16 rmsErrDb=" << rmsErr16Db);
    CHECK (maxDiff24 == Approx (0.0f).margin (1e-7f)); // bit-exact for 24-bit source
    CHECK (rmsErr16Db <= -90.0);                       // <= -90 dBFS (T-MEM-4)

    // Non-direct sinc path on Int24 and Int16 also stays accurate.
    std::fill (out32.begin(), out32.end(), 0.0f);
    std::fill (out24.begin(), out24.end(), 0.0f);
    renderMic (m32, 256.37, 0, 1.05, 2048, gain.data(), out32.data(), nullptr, InterpolationQuality::standard, false);
    renderMic (m24, 256.37, 0, 1.05, 2048, gain.data(), out24.data(), nullptr, InterpolationQuality::standard, false);
    float sincDiff24 = 0.0f;
    for (int i = 0; i < 2048; ++i)
        sincDiff24 = std::max (sincDiff24, std::abs (out32[static_cast<size_t> (i)] - out24[static_cast<size_t> (i)]));
    CHECK (sincDiff24 < 1e-6f);
}

TEST_CASE ("T-MEM-5: kit switch peak stays within estimate and shared cache counts sounds once", "[memory][state]")
{
    MemoryTestGuard guard;
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds = importer::demo::Spec::defaultSounds();
    importer::demo::generate (spec, temp / "src");

    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    Rig rigA;
    rigA.put (0, temp / "lib", "Kick_Deep");
    rigA.processor.getKit().collectGarbage();
    const auto kitA = rigA.processor.getKit().getState();
    const auto kickBytes = rigA.processor.getKit().getLoadedBytes();
    REQUIRE (kickBytes > 0);

    // MEM-12: Second instance loading the same sound shares the cached SoundData (process bytes do not double).
    Rig rigB;
    rigB.put (0, temp / "lib", "Kick_Deep");
    CHECK (rigA.processor.getKit().getPadSound (0).get() == rigB.processor.getKit().getPadSound (0).get());
    CHECK (state::MemoryManager::processUsedBytes() == kickBytes);

    // Build a target kit B that switches pad 0 to Snare_Brass (and shares nothing with rigA's pad 0).
    rigB.put (0, temp / "lib", "Snare_Brass");
    const auto kitB = rigB.processor.getKit().getState();
    rigB.processor.getKit().resetToDefault();
    rigB.processor.getKit().collectGarbage();
    // Clear rigB's sound from snapshot by rendering 1 empty block and collecting garbage.
    rigB.render (64, {});
    rigB.processor.getKit().collectGarbage();

    // Start a ringing voice on rigA's Kick_Deep before switching to kitB!
    const auto ringStart = rigA.render (256, { { 0, noteOn (36, 127) } });
    CHECK (maxAbs (ringStart, 0, 256) > 0.01f);
    CHECK (rigA.processor.getEngine().getActiveVoiceCount() >= 1);

    const auto estPeak = rigA.processor.getKit().estimateKitSwitchPeakBytes (kitB, StorageFormat::float32);
    rigA.processor.getKit().setState (kitB, true);
    REQUIRE (rigA.processor.getKit().waitUntilLoaded (20000));
    const auto actualPeak = state::MemoryManager::processUsedBytes();
    INFO ("estPeak=" << estPeak << " actualPeak=" << actualPeak);
    CHECK (actualPeak <= estPeak + 4096); // peak memory <= estimate (T-MEM-5)

    // Old ringing voice finishes cleanly without reading freed memory; after it ends, old sound is reclaimed.
    rigA.render (48000, {});
    rigA.processor.getKit().collectGarbage();
    CHECK (rigA.processor.getEngine().getActiveVoiceCount() == 0);
    CHECK (state::MemoryManager::processUsedBytes() == rigA.processor.getKit().getLoadedBytes());
}

TEST_CASE ("Switching the storage format frees the old audio (MEM-02, ENG-30)", "[memory][state]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    const auto floatBytes = state::MemoryManager::processUsedBytes();
    REQUIRE (floatBytes == rig.processor.getKit().getLoadedBytes());

    rig.processor.getKit().setStorageFormat (StorageFormat::int16);
    rig.settle();
    rig.render (512, {}); // the audio thread moves on to the new snapshot
    rig.processor.getKit().collectGarbage();
    CHECK (state::MemoryManager::processUsedBytes() == rig.processor.getKit().getLoadedBytes());
    CHECK (state::MemoryManager::processUsedBytes() < floatBytes);
}

TEST_CASE ("A pad keeps playing while its sound reloads for a purge or a format change (P-10)", "[memory][engine]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.set (params::padMicId (0, 2), 1.0f); // the ribbon mic, which stays
    rig.settle();
    auto& kit = rig.processor.getKit();

    // Checked right after each call, while the new audio is still loading.
    kit.setMicSlotPurged (0, true);
    CHECK (kit.getPadSound (0) != nullptr);
    CHECK (maxAbs (rig.render (4096, { { 0, noteOn (36, 127) } }), 0, 4096) > 0.001f);
    rig.settle();

    kit.setStorageFormat (StorageFormat::int16);
    CHECK (kit.getPadSound (0) != nullptr);
    rig.settle();
    REQUIRE (kit.getPadSound (0) != nullptr);
    CHECK (kit.getPadSound (0)->storageFormat == StorageFormat::int16);
}

TEST_CASE ("An over-budget restore keeps the kit whatever the user answers (MEM-05, ST-01)", "[memory][state]")
{
    juce::MemoryBlock saved;
    {
        Rig source;
        source.put (0, "Kick_Deep");
        source.processor.getStateInformation (saved);
    } // its audio leaves the shared cache, so the restore below has to load it

    Rig rig;
    auto& kit = rig.processor.getKit();
    kit.setMemoryBudgetBytes (1024);
    int prompts = 0;
    state::OverBudgetRequest request;
    kit.onOverBudget = [&] (state::OverBudgetRequest r)
    {
        ++prompts;
        request = std::move (r);
    };

    rig.processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (prompts == 1);

    // Cancelled or not answered: the kit is there and a project save keeps it; only the audio is missing.
    request.cancel();
    CHECK (kit.getPadProperty (0, state::kitIds::soundId).toString() == "Kick_Deep");
    CHECK (kit.getPadSound (0) == nullptr);
    CHECK (kit.getPadStatus (0).state == state::PadState::error);

    // Undo does not ask again about pads the user chose not to load.
    kit.setState (kit.getState(), false);
    CHECK (prompts == 1);

    request.loadAnyway();
    rig.settle();
    REQUIRE (kit.getPadSound (0) != nullptr);
    CHECK (kit.getPadStatus (0).state == state::PadState::ready);

    // Still over budget, but there is nothing to load: no prompt.
    kit.setState (kit.getState(), false);
    CHECK (prompts == 1);
}

TEST_CASE ("T-MEM-6: changed, truncated and deleted files after import are flagged without crashing", "[memory]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds.resize (1); // Kick_Deep
    importer::demo::generate (spec, temp / "src");

    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    session.profile.outputMode = importer::OutputMode::consolidate;
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    library::LibraryDefinition lib;
    library::SoundDefinition def;
    REQUIRE (library::manifest::readFile (temp / "lib/library.json", lib).wasOk());
    REQUIRE (library::manifest::readFile (temp / "lib/Sounds/Kick/Kick_Deep/sound.json", def).wasOk());
    REQUIRE_FALSE (def.layers.empty());
    REQUIRE_FALSE (def.layers[0].rr.empty());

    const auto firstFileRel = def.layers[0].rr[0].files.begin()->second;
    const auto firstFile = resolveLibraryPath (temp / "lib", firstFileRel);
    REQUIRE (firstFile.existsAsFile());

    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);

    // 1. Changed file (valid header, updated mtime): flagged filesChanged = true, still loads!
    REQUIRE (
        firstFile.setLastModificationTime (firstFile.getLastModificationTime() + juce::RelativeTime::seconds (10)));
    {
        SoundData::Ptr sound;
        REQUIRE (loadSound (temp / "lib", lib, def, formats, sound).wasOk());
        CHECK (sound->filesChanged);
        CHECK_FALSE (sound->partiallyLoaded);
    }

    // 2. Truncated file: no crash, flagged partiallyLoaded + filesMissingOrCorrupt, remaining hits still load!
    {
        juce::MemoryBlock bytes;
        REQUIRE (firstFile.loadFileAsData (bytes));
        REQUIRE (firstFile.replaceWithData (bytes.getData(), std::min<size_t> (64, bytes.getSize())));
        SoundData::Ptr sound;
        REQUIRE (loadSound (temp / "lib", lib, def, formats, sound).wasOk());
        CHECK (sound->partiallyLoaded);
        CHECK (sound->filesMissingOrCorrupt);
        CHECK (sound->failedHits >= 1);
    }

    // 3. Deleted file: no crash, flagged partiallyLoaded + filesMissingOrCorrupt!
    {
        REQUIRE (firstFile.deleteFile());
        SoundData::Ptr sound;
        REQUIRE (loadSound (temp / "lib", lib, def, formats, sound).wasOk());
        CHECK (sound->partiallyLoaded);
        CHECK (sound->filesMissingOrCorrupt);
    }
}

TEST_CASE ("Manual mic purge frees RAM and stays silent under weight/VCA changes (MXR-06, MEM-11)", "[memory][mixer]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds.resize (1);
    importer::demo::generate (spec, temp / "src");

    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    Rig rig;
    rig.put (0, temp / "lib", "Kick_Deep");
    const auto fullBytes = rig.processor.getKit().getLoadedBytes();
    REQUIRE (fullBytes > 0);

    // Purge slot 0 and wait for reload -> RAM decreases and mic 0 stays silent even when soloed/raised!
    rig.processor.getKit().setMicSlotPurged (0, true);
    REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
    CHECK (rig.processor.getKit().isMicSlotPurged (0));
    CHECK (rig.processor.getKit().getLoadedBytes() < fullBytes);
    rig.render (512, {});
    rig.processor.getKit().collectGarbage();
    CHECK (state::MemoryManager::processUsedBytes() == rig.processor.getKit().getLoadedBytes());

    // Solo mic slot 0 and raise its weight + VCA -> must stay completely silent (MEM-11).
    rig.set (params::padMicId (0, 0), 1.0f);
    rig.set (params::micId (0, params::mic::solo), 1.0f);
    rig.set (params::micId (0, params::mic::level), 6.0f);
    const auto purgedOut = rig.render (2048, { { 0, noteOn (36, 127) } });
    CHECK (maxAbs (purgedOut, 0, 2048) == Approx (0.0f).margin (1e-6f));

    // Unpurge slot 0 -> reloads and becomes audible again!
    rig.processor.getKit().setMicSlotPurged (0, false);
    REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
    CHECK_FALSE (rig.processor.getKit().isMicSlotPurged (0));
    CHECK (rig.processor.getKit().getLoadedBytes() == fullBytes);
    const auto unpurgedOut = rig.render (2048, { { 0, noteOn (36, 127) } });
    CHECK (maxAbs (unpurgedOut, 0, 2048) > 0.01f);
}

TEST_CASE ("Over-budget headless policy, editor prompt, load order and M7 GUI (MEM-05, MEM-06, MEM-16)",
           "[memory][gui]")
{
    MemoryTestGuard guard;
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds.resize (1);
    importer::demo::generate (spec, temp / "src");

    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    // 1. Load order (MEM-16): most recently triggered pads first, then pad index.
    Rig rig;
    rig.processor.getKit().notePadTriggered (5);
    rig.processor.getKit().notePadTriggered (2);
    const auto order = rig.processor.getKit().computeLoadOrder ({ 0, 1, 2, 3, 5 });
    REQUIRE (order.size() == 5);
    CHECK (order[0] == 2);
    CHECK (order[1] == 5);
    CHECK (order[2] == 0);
    CHECK (order[3] == 1);
    CHECK (order[4] == 3);

    // 2. Headless over hard limit (MEM-06): set tiny simulated physical RAM so load hits 85% hard limit.
    state::MemoryManager::setPhysicalRamForTesting (64 * 1024); // 64 KB -> hard limit ~54 KB
    rig.processor.getKit().setOverBudgetPolicy (OverBudgetPolicy::reduceRrThenInt16);
    REQUIRE (rig.processor.getKit().assignSound (0, temp / "lib", "Kick_Deep").wasOk());
    REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
    const auto loadedSound = rig.processor.getKit().getPadSound (0);
    REQUIRE (loadedSound != nullptr);
    CHECK (loadedSound->storageFormat == StorageFormat::int16);
    CHECK (loadedSound->layers.size() == 3); // velocity layers are never dropped silently (MEM-06)
    CHECK (rig.processor.getKit().getMemoryBanner().isNotEmpty());

    // 3. Editor open over-budget prompt (MEM-05) + M7 GUI views paint cleanly.
    state::MemoryManager::setPhysicalRamForTesting (0);
    DrumBlendEditor editor (rig.processor);
    editor.setVisible (true);
    editor.showSettings (true);
    editor.tickForTesting();
    juce::Image canvas (
        juce::SoftwareImageType().create (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true));
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, true);
    }
    editor.showSettings (false);
    editor.showView (View::mixer);
    editor.tickForTesting();
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, true);
    }

    // Trigger MEM-05 over-budget dialog with tiny budget and verify it opens and cancels cleanly.
    bool promptFired = false;
    rig.processor.getKit().setMemoryBudgetBytes (1024); // 1 KB
    rig.processor.getKit().onOverBudget = [&] (state::OverBudgetRequest req)
    {
        promptFired = true;
        CHECK (req.projectedBytes > req.budgetBytes);
        REQUIRE (req.cancel != nullptr);
        req.cancel();
    };
    REQUIRE (rig.processor.getKit().assignSound (1, temp / "lib", "Kick_Deep").wasOk());
    CHECK (promptFired);
}

TEST_CASE ("Auto-fill enforces the memory budget with a single prompt (AUD-5)", "[memory][state]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    importer::demo::generate (spec, temp / "src");
    importer::ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib";
    session.profile.outputMode = importer::OutputMode::consolidate;
    REQUIRE (session.scan().wasOk());
    session.suggestMics();
    REQUIRE (session.analyse().wasOk());
    REQUIRE (session.write().wasOk());

    Rig rig;
    auto& kit = rig.processor.getKit();
    kit.setPadProperty (0, state::kitIds::padName, "Kick");
    kit.setPadProperty (1, state::kitIds::padName, "Snare");
    kit.setMemoryBudgetBytes (1024); // force over-budget across both sounds

    state::LibraryInfo library;
    REQUIRE (kit.getLibrary (temp / "lib", library));

    int prompts = 0;
    state::OverBudgetRequest request;
    kit.onOverBudget = [&] (state::OverBudgetRequest req)
    {
        ++prompts;
        request = std::move (req);
    };

    const auto filled = state::presets::autoFill (kit, library);
    CHECK (filled == 2);
    REQUIRE (prompts == 1); // single combined prompt for the entire batch
    CHECK (kit.getPadStatus (0).state == state::PadState::error);
    CHECK (kit.getPadStatus (1).state == state::PadState::error);

    request.loadAnyway();
    rig.settle();
    CHECK (kit.getPadStatus (0).state == state::PadState::ready);
    CHECK (kit.getPadStatus (1).state == state::PadState::ready);
}
