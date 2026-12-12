#include "import/Importer.h"

#include "BuildInfo.h"
#include "import/HitAnalyzer.h"
#include "import/ImportAnalysis.h"
#include "import/ImportReport.h"
#include "import/LibraryWriter.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"
#include "util/Index.h"

#include <juce_cryptography/juce_cryptography.h>

namespace drumblend::importer
{
namespace
{
juce::String portable (const juce::File& file)
{
    return file.getFullPathName().replaceCharacter ('\\', '/');
}

// Deterministic library ID from the name and the source files, so the same recordings imported on another machine
// get the same ID (helps LIB-18). Formatted like a UUID.
juce::String deterministicLibraryId (const juce::String& name, const std::vector<SourceFile>& files)
{
    juce::String seed = name;
    for (const auto& f : files)
        seed << "\n" << f.relativePath << ":" << juce::String (f.size);
    const auto hex = juce::SHA256 (seed.toUTF8()).toHexString();
    return hex.substring (0, 8) + "-" + hex.substring (8, 12) + "-" + hex.substring (12, 16) + "-" +
           hex.substring (16, 20) + "-" + hex.substring (20, 32);
}

struct PreviousLibrary
{
    bool present = false;
    library::LibraryDefinition library;
    std::map<juce::String, library::SoundDefinition> sounds;
};

PreviousLibrary loadPrevious (const juce::File& root)
{
    PreviousLibrary previous;
    library::LibraryIndexData index;
    if (library::manifest::readFile (root.getChildFile ("library.json"), previous.library).failed() ||
        library::manifest::readFile (root.getChildFile ("index.json"), index).failed())
        return previous;

    for (const auto& entry : index.sounds)
    {
        library::SoundDefinition sound;
        if (library::manifest::readFile (root.getChildFile (entry.manifestPath), sound).wasOk())
            previous.sounds[sound.id] = std::move (sound);
    }
    previous.present = true;
    return previous;
}

// IMP-04: a sound is unchanged when exactly the same source files (by absolute path) still have the same size and
// modification time as recorded in its previous manifest.
bool isUnchanged (const PlanSound& sound, const ImportPlan& plan, const std::vector<SourceFile>& files,
                  const juce::File& sourceRoot, const library::SoundDefinition& previous)
{
    std::map<juce::String, std::pair<juce::int64, juce::int64>> current, before;
    for (const auto h : sound.hits)
        for (const auto& [micId, micFiles] : at (plan.hits, h).mics)
            for (const auto f : { micFiles.file, micFiles.rightFile })
                if (f >= 0)
                {
                    const auto& source = at (files, f);
                    current[portable (sourceRoot.getChildFile (source.relativePath))] = { source.size, source.mtime };
                }

    for (const auto& layer : previous.layers)
        for (const auto& hit : layer.rr)
            for (const auto& [path, fp] : hit.fingerprints)
                if (! path.startsWith ("Sounds/"))
                    before[path] = { fp.size, fp.mtime };

    for (const auto& excluded : previous.excluded)
        if (const auto it = current.find (portable (sourceRoot.getChildFile (excluded.path))); it != current.end())
            before[it->first] = it->second; // excluded files are part of the previous input too

    return ! current.empty() && current == before;
}
} // namespace

StarterProfile makeStarterProfile (const juce::File& sourceFolder)
{
    StarterProfile result;
    const auto scan = scanFolder (sourceFolder);
    if (scan.audioFiles.empty())
    {
        result.error = "No WAV, AIFF or FLAC files found in " + sourceFolder.getFullPathName();
        return result;
    }

    std::vector<juce::String> stems;
    for (const auto& f : scan.audioFiles)
        stems.push_back (f.relativeStem);
    result.proposals = detectPatterns (stems);
    if (result.proposals.empty())
    {
        result.error = "The naming of the files was not recognised; please write a pattern";
        return result;
    }

    auto& profile = result.profile;
    profile.libraryName = sourceFolder.getFileName();
    profile.pattern = result.proposals.front().pattern;

    TokenPattern pattern;
    if (TokenPattern::compile (profile.pattern, false, pattern).wasOk())
    {
        profile.micSetup = suggestMicSetup (collectMicCandidates (scan.audioFiles, pattern));
        if (! pattern.has (Token::layer))
            profile.layerSetup.source = LayerSource::loudness;
    }
    return result;
}

ImportResult runImport (const ImportRequest& request)
{
    ImportResult result;
    const auto started = juce::Time::getMillisecondCounterHiRes();
    auto profile = request.profile;

    auto progress = [&] (const juce::String& stage, int done, int total)
    {
        if (request.progress)
            request.progress ({ stage, done, total });
    };
    auto cancelled = [&] { return request.cancel != nullptr && request.cancel->load(); };
    auto finish = [&]
    {
        result.stats.seconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
        result.effectiveProfile = profile;
        return result;
    };

    if (! request.sourceFolder.isDirectory())
    {
        result.error = "Source folder not found: " + request.sourceFolder.getFullPathName();
        return finish();
    }
    if (! request.dryRun)
        recoverInterruptedWrite (request.libraryRoot);

    // ---- 1. Source: scan + headers ---------------------------------------------------------------------------------
    progress ("Scanning", 0, 0);
    auto scan = scanFolder (request.sourceFolder, request.cancel);
    {
        juce::AudioFormatManager formats;
        registerImportFormats (formats);
        for (int i = 0; i < sizeOf (scan.audioFiles); ++i)
        {
            if (cancelled())
                break;
            auto& source = at (scan.audioFiles, i);
            source.header = readHeader (formats, source.file);
            if (i % 50 == 0)
                progress ("Reading headers", i, sizeOf (scan.audioFiles));
        }
    }
    const auto& files = scan.audioFiles;
    result.stats.filesFound = sizeOf (scan.audioFiles) + sizeOf (scan.unsupported);
    if (files.empty())
    {
        result.error = "No WAV, AIFF or FLAC files found in " + request.sourceFolder.getFullPathName();
        return finish();
    }

    // ---- 2. Map
    // ------------------------------------------------------------------------------------------------------
    if (profile.pattern.isEmpty())
    {
        std::vector<juce::String> stems;
        for (const auto& f : files)
            stems.push_back (f.relativeStem);
        const auto proposals = detectPatterns (stems);
        if (proposals.empty())
        {
            result.error = "The naming of the files was not recognised; please provide a pattern";
            return finish();
        }
        profile.pattern = proposals.front().pattern;
    }

    TokenPattern pattern;
    if (auto compiled = TokenPattern::compile (profile.pattern, profile.caseSensitive, pattern); compiled.failed())
    {
        result.error = compiled.getErrorMessage();
        return finish();
    }
    if (! pattern.has (Token::layer) && profile.layerSetup.source == LayerSource::token &&
        request.profile.pattern.isEmpty())
        profile.layerSetup.source = LayerSource::loudness;

    // ---- 3. Mics
    // -----------------------------------------------------------------------------------------------------
    if (profile.micSetup.mics.empty())
        profile.micSetup = suggestMicSetup (collectMicCandidates (files, pattern));

    // ---- 4. Layers / plan
    // --------------------------------------------------------------------------------------------
    ImportPlan plan;
    if (auto built = buildPlan (files, pattern, profile.micSetup, profile.layerSetup, plan, &request.assignments);
        built.failed())
    {
        result.error = built.getErrorMessage();
        return finish();
    }
    if (plan.sounds.empty())
    {
        result.error = "No file matched the naming pattern \"" + profile.pattern + "\"";
        return finish();
    }

    // Incremental re-import (IMP-04). Converting output mode or target sample rate must re-write every sound (LIB-21).
    PreviousLibrary previous;
    if (request.incremental)
        previous = loadPrevious (request.libraryRoot);

    const auto sameOutputMode = previous.library.import.outputMode.isEmpty() ||
                                previous.library.import.outputMode == toString (profile.outputMode);
    const auto sameSampleRate = profile.outputMode != OutputMode::consolidate || profile.targetSampleRate <= 0.0 ||
                                std::abs (previous.library.sampleRate - profile.targetSampleRate) <= 0.5;
    const auto canReuse = previous.present && sameOutputMode && sameSampleRate;

    std::set<juce::String> reused;
    std::vector<bool> skipHit (plan.hits.size(), false);
    if (canReuse)
        for (const auto& sound : plan.sounds)
            if (const auto it = previous.sounds.find (sound.id);
                it != previous.sounds.end() && isUnchanged (sound, plan, files, request.sourceFolder, it->second))
            {
                reused.insert (sound.id);
                for (const auto h : sound.hits)
                    skipHit[static_cast<size_t> (h)] = true;
            }

    // ---- 5/6. Measure (parallel, one hit group per job)
    // --------------------------------------------------------------
    std::vector<HitMeasurement> measures (plan.hits.size());
    {
        const auto threads =
            request.numThreads > 0 ? request.numThreads : std::max (1, juce::SystemStats::getNumCpus() - 2);
        juce::ThreadPool pool (juce::ThreadPoolOptions {}
                                   .withThreadName ("DrumBlend import")
                                   .withNumberOfThreads (threads)
                                   .withDesiredThreadPriority (juce::Thread::Priority::low));
        std::atomic<int> done { 0 };
        int total = 0;
        for (int h = 0; h < sizeOf (plan.hits); ++h)
        {
            if (skipHit[static_cast<size_t> (h)])
                continue;
            ++total;
            pool.addJob (
                [&, h]
                {
                    if (! cancelled())
                    {
                        juce::AudioFormatManager formats;
                        registerImportFormats (formats);
                        const auto& hit = at (plan.hits, h);
                        at (measures, h) = analyseHit (hit, at (plan.sounds, hit.sound), files, profile.micSetup,
                                                       profile.thresholds, formats);
                    }
                    ++done;
                });
        }
        while (done.load() < total)
        {
            progress ("Analysing", done.load(), total);
            juce::Thread::sleep (25);
        }
        progress ("Analysing", total, total);
    }
    if (cancelled())
    {
        result.error = "Cancelled";
        return finish();
    }

    std::vector<float> loudness (plan.hits.size(), -120.0f);
    for (size_t h = 0; h < measures.size(); ++h)
        if (const auto* ref = measures[h].find (measures[h].measurementReference))
            loudness[h] = ref->loudness;
    applyLayerOverrides (plan, loudness, profile.layerSetup);

    // ---- Validate + calibrate ---------------------------------------------------------------------------------------
    IssueLog log (profile);
    AnalysisInput input { files, plan, measures, profile };
    const auto libraryChecks = runLibraryChecks (input, scan.unsupported, log);

    const auto referenceMic =
        previous.present && profile.micSetup.referenceMic == "auto" && previous.library.referenceMic.isNotEmpty()
            ? previous.library.referenceMic
            : chooseReferenceMic (input);

    for (int s = 0; s < sizeOf (plan.sounds); ++s)
    {
        const auto& sound = at (plan.sounds, s);
        if (reused.count (sound.id) > 0)
        {
            result.sounds.push_back (previous.sounds[sound.id]);
            ++result.stats.soundsReused;
            continue;
        }

        auto definition = analyseSound (s, input, referenceMic, log);
        if (! definition.has_value())
            continue;

        auto reportSkippedOverrides = [&] (const juce::StringArray& skipped)
        {
            for (const auto& path : skipped)
            {
                Issue issue;
                issue.check = "IMP-04";
                issue.severity = Severity::warning;
                issue.sound = sound.sourceName;
                issue.message = "saved override no longer applies: " + path;
                issue.recommended = "acknowledge";
                issue.action = "acknowledge";
                issue.by = "auto";
                log.issues.push_back (std::move (issue));
            }
        };
        if (const auto it = previous.sounds.find (definition->id); it != previous.sounds.end())
        {
            definition->overrides = it->second.overrides; // user overrides survive re-imports (IMP-04)
            reportSkippedOverrides (library::manifest::applyOverrides (*definition));
        }
        if (const auto it = request.overrides.find (definition->id); it != request.overrides.end())
        {
            // Review edits (GUI-55) on top of earlier ones.
            auto* merged = new juce::DynamicObject();
            juce::var all (merged);
            for (const auto* source : { definition->overrides.getDynamicObject(), it->second.getDynamicObject() })
                if (source != nullptr)
                    for (const auto& property : source->getProperties())
                        merged->setProperty (property.name, property.value);
            definition->overrides = all;
            reportSkippedOverrides (library::manifest::applyOverrides (*definition));
        }
        result.sounds.push_back (std::move (*definition));
        ++result.stats.soundsAnalysed;
    }

    // Adding sounds to an existing library (LIB-21): its other sounds stay as they are.
    if (request.addToExisting && previous.present)
        for (const auto& [id, definition] : previous.sounds)
            if (std::none_of (result.sounds.begin(), result.sounds.end(),
                              [&] (const library::SoundDefinition& s) { return s.id == id; }))
            {
                result.sounds.push_back (definition);
                reused.insert (id);
                ++result.stats.soundsReused;
            }

    // ---- Library definition
    // ------------------------------------------------------------------------------------------
    auto& lib = result.library;
    lib.id = previous.present ? previous.library.id : deterministicLibraryId (profile.libraryName, files);
    lib.name = profile.libraryName.isNotEmpty() ? profile.libraryName : request.libraryRoot.getFileName();
    lib.version = previous.present ? juce::String (previous.library.version.getIntValue() + 1) : juce::String ("1");
    lib.sampleRate = profile.outputMode == OutputMode::consolidate && profile.targetSampleRate > 0.0
                         ? profile.targetSampleRate
                         : libraryChecks.sampleRate;
    lib.referenceMic = referenceMic;

    std::set<juce::String> usedMics;
    for (const auto& sound : result.sounds)
        for (const auto& micId : sound.mics)
            usedMics.insert (micId);

    auto makeMicDef = [&] (const MicConfig& mic)
    {
        library::MicDefinition definition;
        definition.id = mic.id;
        definition.name = mic.name;
        definition.shortName = mic.shortName;
        definition.colour = mic.colour;
        definition.kind = mic.kind;
        definition.channels =
            mic.isSplitStereo()
                ? 2
                : (libraryChecks.micChannels.count (mic.id) > 0 ? libraryChecks.micChannels.at (mic.id) : 1);
        definition.defaultWeight = mic.defaultWeight;
        definition.aliases = mic.tokens;
        if (mic.isSplitStereo())
            definition.aliases.addArray (juce::StringArray { mic.leftToken, mic.rightToken });
        return definition;
    };

    // LIB-23: when adding sounds to an existing library, keep existing mics (and their order/channel count) intact.
    if (request.addToExisting && previous.present)
    {
        for (const auto& old : previous.library.mics)
        {
            if (usedMics.count (old.id) == 0)
                continue;
            if (const auto* incoming = profile.micSetup.find (old.id); incoming != nullptr && incoming->include)
            {
                const auto incomingChannels = incoming->isSplitStereo()
                                                  ? 2
                                                  : (libraryChecks.micChannels.count (incoming->id) > 0
                                                         ? libraryChecks.micChannels.at (incoming->id)
                                                         : old.channels);
                if (incomingChannels != old.channels)
                {
                    result.error = "Mic \"" + old.id + "\" is " + (old.channels == 2 ? "stereo" : "mono") +
                                   " in the existing library, but the new recordings are " +
                                   (incomingChannels == 2 ? "stereo" : "mono") + " (LIB-02, LIB-23).";
                    return finish();
                }
            }
            lib.mics.push_back (old);
        }
    }

    for (const auto& mic : profile.micSetup.mics)
    {
        if (! mic.include || usedMics.count (mic.id) == 0)
            continue;
        if (std::any_of (lib.mics.begin(), lib.mics.end(),
                         [&] (const library::MicDefinition& m) { return m.id == mic.id; }))
            continue;
        lib.mics.push_back (makeMicDef (mic));
    }
    // Mics of kept sounds that this import does not configure (LIB-23: compatible mic sets share IDs).
    for (const auto& micId : usedMics)
        if (std::none_of (lib.mics.begin(), lib.mics.end(),
                          [&] (const library::MicDefinition& m) { return m.id == micId; }))
            if (const auto* old = previous.library.findMic (micId))
                lib.mics.push_back (*old);
    if (static_cast<int> (lib.mics.size()) > library::maxMics)
    {
        result.error = "The library would have " + juce::String (static_cast<int> (lib.mics.size())) +
                       " mics; at most 8 are possible. Map the new mics onto the library's mics in the Mics step "
                       "(MIC-09).";
        return finish();
    }

    juce::int64 newest = 0;
    for (const auto& f : files)
        newest = std::max (newest, f.mtime);
    lib.import = { juce::String ("DrumBlend ") + build::versionFull, profile.libraryName,
                   juce::Time (newest).formatted ("%Y-%m-%d"), toString (profile.outputMode) };

    // ---- Stats + report
    // ----------------------------------------------------------------------------------------------
    result.issues = log.issues;
    for (const auto& issue : result.issues)
        result.blockingIssues += issue.isBlocking() ? 1 : 0;

    result.stats.sounds = sizeOf (result.sounds);
    result.stats.hits = sizeOf (plan.hits);
    for (const auto& hit : plan.hits)
    {
        result.stats.hitsExcluded += hit.excluded ? 1 : 0;
        if (! hit.excluded)
            for (const auto& [micId, micFiles] : hit.mics)
                if (! micFiles.absent)
                    result.stats.filesMapped += (micFiles.file >= 0 ? 1 : 0) + (micFiles.rightFile >= 0 ? 1 : 0);
    }

    ReportSummary summary;
    summary.libraryName = lib.name;
    summary.sourceFolder = portable (request.sourceFolder);
    summary.pattern = profile.pattern;
    summary.outputMode = toString (profile.outputMode);
    summary.filesFound = result.stats.filesFound;
    summary.filesMapped = result.stats.filesMapped;
    summary.soundsAnalysed = result.stats.soundsAnalysed;
    summary.soundsReused = result.stats.soundsReused;
    summary.hitsExcluded = result.stats.hitsExcluded;
    summary.written = ! request.dryRun && result.blockingIssues == 0;
    result.reportCsv = renderCsvReport (result.issues);
    result.reportHtml = renderHtmlReport (summary, result.issues, lib, result.sounds);

    // ---- 8. Write
    // ----------------------------------------------------------------------------------------------------
    if (request.dryRun || result.blockingIssues > 0)
    {
        summary.written = false;
        result.reportHtml = renderHtmlReport (summary, result.issues, lib, result.sounds);
        return finish();
    }

    WriteRequest write;
    write.libraryRoot = request.libraryRoot;
    write.sourceRoot = request.sourceFolder;
    write.files = &files;
    write.mode = profile.outputMode;
    write.targetSampleRate = profile.targetSampleRate;
    write.micChannels = libraryChecks.micChannels;
    write.reusedSounds = reused;
    write.reportHtml = result.reportHtml;
    write.reportCsv = result.reportCsv;
    write.progress = request.progress;
    write.cancel = request.cancel;
    write.testCrashAfterFiles = request.testCrashAfterFiles;

    if (auto written = writeLibrary (lib, result.sounds, write); written.failed())
    {
        result.error = written.getErrorMessage();
        summary.written = false;
        summary.error = result.error;
        result.reportHtml = renderHtmlReport (summary, result.issues, lib, result.sounds);
        return finish();
    }

    result.written = true;
    return finish();
}
} // namespace drumblend::importer
