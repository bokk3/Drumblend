#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestSupport.h"
#include "dsp/AnalysisDsp.h"
#include "dsp/LagEstimator.h"
#include "import/DemoLibrary.h"
#include "import/ImportPlan.h"
#include "import/ImportSession.h"
#include "import/Importer.h"
#include "import/LibraryWriter.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <set>

using namespace drumblend;
using namespace drumblend::importer;

namespace
{
const juce::String demoPattern { "{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}" };

ImportRequest requestFor (const juce::File& source, const juce::File& library, bool dryRun = false)
{
    ImportRequest request;
    request.sourceFolder = source;
    request.libraryRoot = library;
    request.dryRun = dryRun;
    request.profile.libraryName = "Test Library";
    request.profile.pattern = demoPattern;
    return request;
}

std::set<juce::String> checksOf (const ImportResult& result)
{
    std::set<juce::String> checks;
    for (const auto& issue : result.issues)
        checks.insert (issue.check);
    return checks;
}

const library::SoundDefinition* soundNamed (const ImportResult& result, const juce::String& name)
{
    for (const auto& sound : result.sounds)
        if (sound.name == name)
            return &sound;
    return nullptr;
}

std::vector<float> bandLimited (const juce::AudioBuffer<float>& audio, double rate)
{
    auto mono = dsp::monoSegment (audio, 0, audio.getNumSamples());
    dsp::filtfilt (dsp::lagBandPass (rate), mono);
    return mono;
}

juce::AudioBuffer<float> readAudio (const juce::File& file, double& rate)
{
    juce::AudioFormatManager formats;
    registerImportFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> audio (static_cast<int> (reader->numChannels), static_cast<int> (reader->lengthInSamples));
    reader->read (audio.getArrayOfWritePointers(), audio.getNumChannels(), 0, audio.getNumSamples());
    rate = reader->sampleRate;
    return audio;
}

juce::MemoryBlock bytesOf (const juce::File& file)
{
    juce::MemoryBlock block;
    file.loadFileAsData (block);
    return block;
}
} // namespace

TEST_CASE ("T-IMP-0: a clean multi-mic library imports without issues", "[import]")
{
    TempFolder temp;
    demo::generate ({}, temp / "src");
    const auto result = runImport (requestFor (temp / "src", temp / "lib"));

    REQUIRE (result.error.isEmpty());
    CHECK (result.issues.empty());
    REQUIRE (result.written);
    REQUIRE (result.sounds.size() == 2);
    CHECK (result.library.referenceMic == "cond");
    CHECK (result.library.mics.size() == 3);

    const auto* kick = soundNamed (result, "Kick_Deep");
    REQUIRE (kick != nullptr);
    CHECK (kick->layers.size() == 3);
    CHECK (kick->layers[0].rr.size() == 3);
    CHECK (kick->layers[0].velLo == 1);
    CHECK (kick->layers[2].velHi == 127);
    CHECK (kick->layers[0].loudnessLufs < kick->layers[2].loudnessLufs);

    // Ground truth of the demo mics: ribbon 0.42 ms and dynamic 0.10 ms later than the condenser. The demo colours
    // each partial separately (not a true LTI filter), which can move the correlation peak by ~0.1 sample.
    CHECK (kick->calibration.at ("ribbon").alignSamples == Catch::Approx (0.42 * 48.0).margin (0.2));
    CHECK (kick->calibration.at ("dyn").alignSamples == Catch::Approx (0.10 * 48.0).margin (0.2));
    CHECK (kick->calibration.at ("ribbon").polarity == 1);
    CHECK (kick->calibration.at ("ribbon").trimDb > 4.0f); // ribbon recorded ~5 dB quieter
    CHECK (kick->layers[0].covariance.size() == 3);

    // Manifests on disk.
    library::LibraryDefinition onDisk;
    REQUIRE (library::manifest::readFile (temp / "lib/library.json", onDisk).wasOk());
    CHECK (onDisk.id == result.library.id);
    library::LibraryIndexData index;
    REQUIRE (library::manifest::readFile (temp / "lib/index.json", index).wasOk());
    CHECK (index.sounds.size() == 2);
    CHECK ((temp / "lib/import-report.html").existsAsFile());
    CHECK ((temp / ("lib/" + index.sounds[0].manifestPath)).existsAsFile());
}

TEST_CASE ("T-IMP-1: mapping with aliases, L/R pairs, folders and unmatched files", "[import]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.layers = 2;
    spec.roundRobins = 2;
    spec.mics = { { "C414", 0.0, 1.0f, 1, 0.0, 0.0, 0.0 },
                  { "OH_L", 1.2, 0.5f, 1, 0.0, 0.0, 0.0 },
                  { "OH_R", 1.5, 0.5f, 1, 0.0, 0.0, 0.0 } };
    const auto generated = demo::generate (spec, temp / "src");

    // Some files use the alias "414"; one stray file does not match the naming.
    int renamed = 0;
    for (const auto& file : generated.files)
        if (file.getFileName().startsWith ("Kick_Deep__C414__v01"))
        {
            file.moveFileTo (file.getSiblingFile (file.getFileName().replace ("__C414__", "__414__")));
            ++renamed;
        }
    REQUIRE (renamed == 2);
    generated.files.back().copyFileTo (temp / "src/notes.wav");

    // Suggestions find the overhead pair on their own.
    const auto starter = makeStarterProfile (temp / "src");
    const auto* oh = starter.profile.micSetup.find ("oh");
    REQUIRE (oh != nullptr);
    CHECK (oh->isSplitStereo());

    MicSetup mics;
    MicConfig cond;
    cond.id = "cond";
    cond.name = "Condenser";
    cond.tokens = { "C414", "414" };
    MicConfig overheads;
    overheads.id = "oh";
    overheads.name = "Overheads";
    overheads.kind = library::MicKind::overhead;
    overheads.leftToken = "OH_L";
    overheads.rightToken = "OH_R";
    mics.mics = { cond, overheads };

    auto scan = scanFolder (temp / "src");
    juce::AudioFormatManager formats;
    registerImportFormats (formats);
    for (auto& f : scan.audioFiles)
        f.header = readHeader (formats, f.file);

    TokenPattern pattern;
    REQUIRE (TokenPattern::compile (demoPattern, false, pattern).wasOk());
    ImportPlan plan;
    REQUIRE (buildPlan (scan.audioFiles, pattern, mics, LayerSetup {}, plan).wasOk());

    CHECK (plan.sounds.size() == 2);
    CHECK (plan.hits.size() == 8);
    REQUIRE (plan.unparsedFiles.size() == 1);
    CHECK (scan.audioFiles[static_cast<size_t> (plan.unparsedFiles[0])].relativePath == "notes.wav");
    for (const auto& hit : plan.hits)
    {
        CHECK (hit.mics.at ("cond").file >= 0);
        CHECK (hit.mics.at ("oh").file >= 0);
        CHECK (hit.mics.at ("oh").rightFile >= 0);
    }

    // End to end: the stereo pair becomes one stereo mic.
    auto request = requestFor (temp / "src", temp / "lib");
    request.profile.micSetup = mics;
    const auto result = runImport (request);
    REQUIRE (result.succeeded());
    REQUIRE (result.library.mics.size() == 2);
    CHECK (result.library.mics[1].channels == 2);
    CHECK (checksOf (result) == std::set<juce::String> { "QA-16" }); // notes.wav
}

TEST_CASE ("T-IMP-2: velocity layers from loudness when names have no layer", "[import]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.naming = "{category}/{sound}/{sound}__{mic}__take{layer}{rr}"; // e.g. take0203: layer hidden in a take number
    demo::generate (spec, temp / "src");

    auto request = requestFor (temp / "src", temp / "lib", true);
    request.profile.pattern = "{category}/{sound}/{sound}__{mic}__take{rr}";
    request.profile.layerSetup.source = LayerSource::loudness;
    const auto result = runImport (request);
    REQUIRE (result.succeeded());

    for (const auto& sound : result.sounds)
    {
        REQUIRE (sound.layers.size() == 3);
        for (size_t l = 0; l < sound.layers.size(); ++l)
        {
            CHECK (sound.layers[l].rr.size() == 3);
            for (const auto& hit : sound.layers[l].rr)
                CHECK (hit.files.at ("cond").contains ("take0" + juce::String (static_cast<int> (l + 1))));
        }
    }
}

TEST_CASE ("T-IMP-3: re-sync restores timing of individually cut files", "[import]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.breakage = demo::Breakage::individuallyTrimmed;
    const auto generated = demo::generate (spec, temp / "src");

    auto request = requestFor (temp / "src", temp / "lib", true);

    SECTION ("without a decision the errors block the import")
    {
        const auto result = runImport (request);
        CHECK (result.blockingIssues > 0);
        CHECK (checksOf (result) == std::set<juce::String> { "QA-01", "QA-02" });
    }

    SECTION ("with re-sync every hit gets the correction that restores the median timing")
    {
        request.profile.fixes["QA-02"] = "resync";
        request.profile.fixes["QA-01"] = "pad";
        const auto result = runImport (request);
        REQUIRE (result.succeeded());

        const auto* kick = soundNamed (result, "Kick_Deep");
        REQUIRE (kick != nullptr);
        const juce::StringArray micIds { "cond", "ribbon", "dyn" };

        for (int m = 1; m < 3; ++m)
        {
            std::vector<double> extras;
            for (int l = 0; l < spec.layers; ++l)
                for (int r = 0; r < spec.roundRobins; ++r)
                    extras.push_back (generated.extraOffsets.at (juce::String (0) + "|" + juce::String (l) + "|" +
                                                                 juce::String (r) + "|" + juce::String (m)));
            auto sorted = extras;
            std::sort (sorted.begin(), sorted.end());
            const auto median = sorted[sorted.size() / 2];

            for (int l = 0; l < spec.layers; ++l)
                for (int r = 0; r < spec.roundRobins; ++r)
                {
                    const auto& hit = kick->layers[static_cast<size_t> (l)].rr[static_cast<size_t> (r)];
                    const auto expected = extras[static_cast<size_t> (l * spec.roundRobins + r)] - median;
                    const auto it = hit.corrections.find (micIds[m]);
                    const auto actual = it != hit.corrections.end() ? it->second.startOffset : 0.0;
                    INFO ("mic " << micIds[m] << " layer " << l << " rr " << r);
                    // 0.1 sample (~2 us at 48 kHz) - see DECISIONS D-0012.
                    CHECK (actual == Catch::Approx (expected).margin (0.1));
                }

            // Library alignment = physical delay + the median extra offset.
            const auto physical = (m == 1 ? 0.42 : 0.10) * 48.0;
            CHECK (kick->calibration.at (micIds[m]).alignSamples == Catch::Approx (physical + median).margin (0.2));
        }
    }
}

TEST_CASE ("T-IMP-4: consolidation 96 kHz -> 48 kHz keeps timing", "[import][consolidate]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.sampleRate = 96000.0;
    spec.sounds.resize (1);
    demo::generate (spec, temp / "src");

    const auto original = runImport (requestFor (temp / "src", temp / "unused", true));
    REQUIRE (original.succeeded());

    auto request = requestFor (temp / "src", temp / "lib");
    request.profile.outputMode = OutputMode::consolidate;
    request.profile.targetSampleRate = 48000.0;
    const auto consolidated = runImport (request);
    REQUIRE (consolidated.succeeded());
    REQUIRE (consolidated.written);
    CHECK (juce::exactlyEqual (consolidated.library.sampleRate, 48000.0));

    // Metadata was scaled with the rate.
    const auto& before = original.sounds[0].calibration;
    const auto& after = consolidated.sounds[0].calibration;
    CHECK (after.at ("ribbon").alignSamples == Catch::Approx (before.at ("ribbon").alignSamples / 2.0).margin (0.02));

    // The consolidated audio lines up with the same hit rendered directly at 48 kHz (onset within 0.1 sample) ...
    const auto& hit = consolidated.sounds[0].layers[2].rr[0];
    const auto libraryRoot = temp.dir.getChildFile ("lib");
    double rate = 0.0;
    const auto cond = readAudio (libraryRoot.getChildFile (hit.files.at ("cond")), rate);
    CHECK (juce::exactlyEqual (rate, 48000.0));
    const auto directCond = demo::renderHit (spec, 0, 2, 0, 0, 48000.0);
    const auto onsetLag =
        dsp::estimateLag (bandLimited (directCond, 48000.0), bandLimited (cond, 48000.0), 100, 3000, 48);
    CHECK (onsetLag.lag == Catch::Approx (0.0).margin (0.1));

    // ... and the relative timing between the mics is unchanged by the conversion (within 0.02 sample).
    for (const int m : { 1, 2 })
    {
        const auto micId = spec.mics[static_cast<size_t> (m)].token;
        const auto converted = readAudio (libraryRoot.getChildFile (hit.files.at (micId)), rate);
        const auto direct = demo::renderHit (spec, 0, 2, 0, m, 48000.0);
        const auto lagConverted =
            dsp::estimateLag (bandLimited (cond, 48000.0), bandLimited (converted, 48000.0), 100, 3000, 240);
        const auto lagDirect =
            dsp::estimateLag (bandLimited (directCond, 48000.0), bandLimited (direct, 48000.0), 100, 3000, 240);
        INFO ("mic " << micId);
        CHECK (lagConverted.lag == Catch::Approx (lagDirect.lag).margin (0.02));
    }
}

TEST_CASE ("T-IMP-5: identical imports give byte-identical manifests", "[import]")
{
    TempFolder temp;
    demo::generate ({}, temp / "src");

    auto first = requestFor (temp / "src", temp / "a/Lib");
    first.numThreads = 1;
    auto second = requestFor (temp / "src", temp / "b/Lib");
    second.numThreads = 4;
    REQUIRE (runImport (first).written);
    REQUIRE (runImport (second).written);

    auto files = (temp / "a/Lib").findChildFiles (juce::File::findFiles, true, "*.json");
    REQUIRE (files.size() == 4);
    for (const auto& file : files)
    {
        const auto twin = (temp / "b/Lib").getChildFile (file.getRelativePathFrom (temp / "a/Lib"));
        INFO (file.getFileName().toStdString());
        CHECK (bytesOf (file) == bytesOf (twin));
    }
}

TEST_CASE ("T-IMP-6: every editing mistake triggers its own check", "[import][checks]")
{
    using B = demo::Breakage;
    const std::vector<std::pair<B, std::set<juce::String>>> cases {
        { B::individuallyTrimmed, { "QA-01", "QA-02" } },
        { B::polarityFlip, { "QA-03" } },
        { B::normalisedPerFile, { "QA-04" } },
        { B::mixedSampleRates, { "QA-05" } },
        { B::clipping, { "QA-06" } },
        { B::dcOffset, { "QA-07" } },
        { B::truncatedAttack, { "QA-08" } },
        { B::longPreRoll, { "QA-08" } },
        { B::cutTail, { "QA-09" } },
        { B::missingMicFile, { "QA-10" } },
        { B::trimmedToTransient, { "QA-11" } },
        { B::silentFile, { "QA-12" } },
        { B::duplicateFile, { "QA-13" } },
        { B::corruptFile, { "QA-14" } },
        { B::tooShort, { "QA-15" } },
        { B::unparsedName, { "QA-16" } },
        { B::problematicName, { "QA-17" } },
        { B::movedMics, { "QA-18" } },
    };

    for (const auto& [breakage, expected] : cases)
    {
        TempFolder temp;
        demo::Spec spec;
        spec.breakage = breakage;
        demo::generate (spec, temp / "src");

        const auto result = runImport (requestFor (temp / "src", temp / "lib", true));
        INFO ("breakage " << static_cast<int> (breakage));
        REQUIRE (result.error.isEmpty());
        CHECK (checksOf (result) == expected);

        // Errors wait for a decision; warnings get their recommended fix automatically.
        for (const auto& issue : result.issues)
        {
            if (issue.severity == Severity::error)
                CHECK (issue.isBlocking());
            else
                CHECK (issue.action == issue.recommended);
        }
    }
}

TEST_CASE ("T-IMP-7: incremental re-import keeps unchanged sounds and user overrides", "[import]")
{
    TempFolder temp;
    demo::Spec spec;
    demo::generate (spec, temp / "src");
    const auto first = runImport (requestFor (temp / "src", temp / "lib"));
    REQUIRE (first.written);

    // The user fine-tunes both sounds in Review (overrides stored in sound.json).
    auto setOverride = [&] (const juce::String& soundName, const juce::String& path, double value)
    {
        for (const auto& file : (temp / "lib/Sounds").findChildFiles (juce::File::findFiles, true, "sound.json"))
        {
            library::SoundDefinition sound;
            REQUIRE (library::manifest::readFile (file, sound).wasOk());
            if (sound.name != soundName)
                continue;
            sound.overrides.getDynamicObject()->setProperty (path, value);
            library::manifest::applyOverrides (sound);
            REQUIRE (library::manifest::writeJsonFile (file, library::manifest::toVar (sound)).wasOk());
        }
    };
    setOverride ("Kick_Deep", "calibration/ribbon/trimDb", 9.5);
    setOverride ("Snare_Brass", "calibration/dyn/trimDb", -2.5);

    // One snare recording changes.
    const auto changed = temp / ("src/" + demo::fileNameFor (spec, 1, 0, 0, 2));
    auto audio = demo::renderHit (spec, 1, 0, 0, 2, spec.sampleRate);
    audio.applyGain (0.8f);
    {
        changed.deleteFile();
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (changed);
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}
                                                       .withSampleRate (spec.sampleRate)
                                                       .withNumChannels (1)
                                                       .withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
    }
    changed.setLastModificationTime (juce::Time::getCurrentTime() + juce::RelativeTime::seconds (10));

    const auto second = runImport (requestFor (temp / "src", temp / "lib"));
    REQUIRE (second.written);
    CHECK (second.stats.soundsReused == 1);
    CHECK (second.stats.soundsAnalysed == 1);
    CHECK (second.library.id == first.library.id);
    CHECK (second.library.version == "2");

    const auto* kick = soundNamed (second, "Kick_Deep");
    const auto* snare = soundNamed (second, "Snare_Brass");
    REQUIRE ((kick != nullptr && snare != nullptr));
    CHECK (kick->calibration.at ("ribbon").trimDb == Catch::Approx (9.5f));
    CHECK (snare->calibration.at ("dyn").trimDb == Catch::Approx (-2.5f));
}

TEST_CASE ("T-IMP-8: an interrupted write never damages the existing library", "[import][write]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.sounds.resize (1);
    demo::generate (spec, temp / "src");

    auto request = requestFor (temp / "src", temp / "lib");
    request.profile.outputMode = OutputMode::consolidate;
    REQUIRE (runImport (request).written);
    const auto libraryJson = bytesOf (temp / "lib/library.json");

    auto staleFolders = [&] { return temp.dir.findChildFiles (juce::File::findDirectories, false, ".lib.*").size(); };

    SECTION ("crash while writing audio")
    {
        request.incremental = false;
        request.testCrashAfterFiles = 5;
        const auto crashed = runImport (request);
        CHECK_FALSE (crashed.written);
        CHECK (crashed.error.isNotEmpty());
        CHECK (staleFolders() == 1);
        CHECK (bytesOf (temp / "lib/library.json") == libraryJson);
    }

    SECTION ("crash between moving the old version away and the new one in")
    {
        REQUIRE ((temp / "lib").moveFileTo (temp / ".lib.old-crashed"));
        CHECK_FALSE ((temp / "lib").exists());
    }

    REQUIRE (recoverInterruptedWrite (temp / "lib").wasOk());
    CHECK (staleFolders() == 0);
    CHECK (bytesOf (temp / "lib/library.json") == libraryJson);

    library::LibraryIndexData index;
    REQUIRE (library::manifest::readFile (temp / "lib/index.json", index).wasOk());
    library::SoundDefinition sound;
    REQUIRE (library::manifest::readFile ((temp / "lib").getChildFile (index.sounds[0].manifestPath), sound).wasOk());
    for (const auto& layer : sound.layers)
        for (const auto& hit : layer.rr)
            for (const auto& [mic, path] : hit.files)
                CHECK ((temp / "lib").getChildFile (path).existsAsFile());
}

TEST_CASE ("Convert reference to consolidate and back re-writes sounds (LIB-21, IMP-04)", "[import][write]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.sounds.resize (1);
    demo::generate (spec, temp / "src");

    // 1. Import in reference mode.
    auto req = requestFor (temp / "src", temp / "lib");
    req.profile.outputMode = OutputMode::reference;
    const auto ref = runImport (req);
    REQUIRE (ref.written);
    CHECK (ref.library.import.outputMode == "reference");

    // 2. Convert to consolidate with incremental = true: must re-write sounds, not reuse reference paths.
    req.incremental = true;
    req.profile.outputMode = OutputMode::consolidate;
    const auto cons = runImport (req);
    REQUIRE (cons.written);
    CHECK (cons.stats.soundsReused == 0);
    CHECK (cons.stats.soundsAnalysed == 1);
    CHECK (cons.library.import.outputMode == "consolidate");
    for (const auto& layer : cons.sounds[0].layers)
        for (const auto& hit : layer.rr)
            for (const auto& [mic, path] : hit.files)
            {
                CHECK (path.startsWith ("Sounds/"));
                CHECK ((temp / "lib").getChildFile (path).existsAsFile());
            }

    // 3. Convert back to reference with incremental = true: must re-write paths back to source files.
    req.profile.outputMode = OutputMode::reference;
    const auto back = runImport (req);
    REQUIRE (back.written);
    CHECK (back.stats.soundsReused == 0);
    CHECK (back.stats.soundsAnalysed == 1);
    CHECK (back.library.import.outputMode == "reference");
    for (const auto& layer : back.sounds[0].layers)
        for (const auto& hit : layer.rr)
            for (const auto& [mic, path] : hit.files)
                CHECK_FALSE (path.startsWith ("Sounds/"));
}

TEST_CASE ("Import fixes: QA-02 onset-align, IMP-04 stale overrides, IMP-09 user attribution", "[import][checks]")
{
    // QA-02 offers onset-align in the check catalogue (IMP-16).
    const auto* qa02 = findCheck ("QA-02");
    REQUIRE (qa02 != nullptr);
    CHECK (qa02->actions.contains ("onset-align"));

    TempFolder temp;
    demo::Spec spec;
    spec.sounds.resize (1);
    spec.breakage = demo::Breakage::individuallyTrimmed;
    demo::generate (spec, temp / "src");

    // Explicit profile fix -> by == "user" (IMP-09).
    auto req = requestFor (temp / "src", temp / "lib");
    req.profile.fixes["QA-01"] = "pad";
    req.profile.fixes["QA-02"] = "resync";
    const auto resynced = runImport (req);
    REQUIRE (resynced.written);
    bool foundUserCorrection = false;
    for (const auto& layer : resynced.sounds[0].layers)
        for (const auto& hit : layer.rr)
            for (const auto& [mic, corr] : hit.corrections)
                if (corr.check.contains ("QA-02"))
                    foundUserCorrection = foundUserCorrection || (corr.by == "user");
    CHECK (foundUserCorrection);

    // onset-align sets asRecordedAvailable = false (IMP-16).
    req.profile.fixes["QA-02"] = "onset-align";
    req.incremental = false;
    const auto onsetAligned = runImport (req);
    REQUIRE (onsetAligned.written);
    CHECK_FALSE (onsetAligned.sounds[0].asRecordedAvailable);

    // IMP-04: a saved override that no longer applies is flagged as a warning on re-import.
    auto* badOverride = new juce::DynamicObject();
    badOverride->setProperty ("calibration.nonexistent_mic.trimDb", 3.0);
    req.overrides["Kick_Deep"] = juce::var (badOverride);
    const auto withStale = runImport (req);
    REQUIRE (withStale.written);
    const bool flaggedStale = std::any_of (withStale.issues.begin(), withStale.issues.end(),
                                           [] (const Issue& i) { return i.check == "IMP-04"; });
    CHECK (flaggedStale);
}

TEST_CASE ("Wizard and CLI produce byte-identical sound manifests with layer overrides and per-hit Review corrections",
           "[import][layers][parity]")
{
    TempFolder temp;
    demo::Spec spec;
    spec.sounds = demo::Spec::defaultSounds();
    demo::generate (spec, temp / "src");

    // 1. Run via ImportSession (Wizard path) with loudness measurement, template, per-sound override and Review edits.
    ImportSession session;
    session.sourceFolder = temp / "src";
    session.libraryRoot = temp / "lib-wizard";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.measureLoudness (nullptr, nullptr).wasOk());
    CHECK (session.hasMeasuredLoudness());

    ImportPlan plan;
    std::vector<float> hitLufs;
    REQUIRE (session.planWithLoudness (plan, hitLufs).wasOk());
    REQUIRE (plan.sounds.size() == 2);
    CHECK (hitLufs.size() == plan.hits.size());

    // Apply a built-in template to one category (LAY-07).
    const auto tmpl = LayerSetup::builtInTemplates().front();
    session.applyLayerTemplate (tmpl, "Snare");
    CHECK (session.profile.layerSetup.soundOverrides.count ("Snare_Brass") == 1);

    // Apply per-sound overrides on Kick_Deep: exclude 1 hit, rename layer 0, custom velocity ranges (LAY-03/04).
    const auto kickIt =
        std::find_if (plan.sounds.begin(), plan.sounds.end(), [] (const PlanSound& s) { return s.id == "Kick_Deep"; });
    REQUIRE (kickIt != plan.sounds.end());
    SoundLayerOverride kickOv;
    kickOv.excludedHits.push_back (plan.hits[static_cast<size_t> (kickIt->hits.front())].key);
    kickOv.layerNames = { "SoftKick", "MidKick", "HardKick" };
    kickOv.rangeStrategy = RangeStrategy::custom;
    kickOv.customRanges = { { 1, 40 }, { 41, 90 }, { 91, 127 } };
    session.profile.layerSetup.soundOverrides["Kick_Deep"] = kickOv;

    const auto analysed = session.analyse (nullptr, nullptr);
    REQUIRE (analysed.error.isEmpty());
    REQUIRE (analysed.blockingIssues == 0);

    // Per-mic confidence override + per-hit Review correction override on a hit with no prior auto-correction (GUI-55).
    const auto refMic = analysed.library.mics.front().id;
    session.setOverride ("Kick_Deep", "calibration/" + refMic + "/alignConfidence", 0.77);
    session.setOverride ("Kick_Deep", "layers/0/rr/0/corrections/" + refMic + "/startOffset", 3.5);
    session.setOverride ("Kick_Deep", "layers/0/rr/0/corrections/" + refMic + "/gainDb", -1.5);
    session.setOverride ("Kick_Deep", "layers/0/rr/0/corrections/" + refMic + "/polarity", -1);
    session.setOverride ("Kick_Deep", "layers/0/rr/0/corrections/" + refMic + "/dc", 0.012);
    session.setOverride ("Kick_Deep", "layers/0/rr/0/corrections/" + refMic + "/by", juce::String ("user"));

    const auto wizardResult = session.write (nullptr, nullptr);
    REQUIRE (wizardResult.written);

    // Verify overrides actually landed in the written Kick_Deep sound.json.
    library::SoundDefinition kickDef;
    REQUIRE (library::manifest::readFile (temp / "lib-wizard/Sounds/Kick/Kick_Deep/sound.json", kickDef).wasOk());
    CHECK (kickDef.layers.size() == 3);
    CHECK (kickDef.layers[0].name == "SoftKick");
    CHECK (kickDef.layers[0].velLo == 1);
    CHECK (kickDef.layers[0].velHi == 40);
    CHECK (kickDef.layers[1].velLo == 41);
    CHECK (kickDef.layers[1].velHi == 90);
    CHECK (kickDef.layers[2].velLo == 91);
    CHECK (kickDef.layers[2].velHi == 127);
    CHECK (kickDef.calibration.at (refMic).alignConfidence == Catch::Approx (0.77f));
    REQUIRE (kickDef.layers[0].rr[0].corrections.count (refMic) == 1);
    const auto& corr = kickDef.layers[0].rr[0].corrections.at (refMic);
    CHECK (corr.startOffset == Catch::Approx (3.5));
    CHECK (corr.gainDb == Catch::Approx (-1.5f));
    CHECK (corr.polarity == -1);
    CHECK (corr.dc == Catch::Approx (0.012f));
    CHECK (corr.by == "user");

    // Invalid override path is still rejected.
    auto* invalidObj = new juce::DynamicObject();
    invalidObj->setProperty ("calibration/nonexistent/trimDb", 2.0);
    kickDef.overrides = juce::var (invalidObj);
    CHECK_FALSE (library::manifest::applyOverrides (kickDef).isEmpty());

    // 2. Run via runImport (CLI path) loading the saved import-profile.dbimport + same overrides.
    ImportProfile savedProfile;
    REQUIRE (loadProfile (ImportSession::profileFileOf (temp / "lib-wizard"), savedProfile).wasOk());
    ImportRequest cliReq;
    cliReq.sourceFolder = temp / "src";
    cliReq.libraryRoot = temp / "lib-cli";
    cliReq.profile = savedProfile;
    cliReq.overrides = session.overrides;
    cliReq.dryRun = false;
    cliReq.incremental = false;
    const auto cliResult = runImport (cliReq);
    REQUIRE (cliResult.written);

    // Sound manifests must be byte-identical between Wizard and CLI (IMP-02 / LAY-03).
    CHECK (bytesOf (temp / "lib-wizard/Sounds/Kick/Kick_Deep/sound.json") ==
           bytesOf (temp / "lib-cli/Sounds/Kick/Kick_Deep/sound.json"));
    CHECK (bytesOf (temp / "lib-wizard/Sounds/Snare/Snare_Brass/sound.json") ==
           bytesOf (temp / "lib-cli/Sounds/Snare/Snare_Brass/sound.json"));
}
