#include "import/ImportSession.h"

#include "BuildInfo.h"
#include "dsp/AnalysisDsp.h"
#include "import/HitAnalyzer.h"

#include <cmath>

namespace drumblend::importer
{
namespace
{
juce::File& documentsOverride()
{
    static juce::File f;
    return f;
}

juce::File productDocuments()
{
    if (documentsOverride() != juce::File())
        return documentsOverride();
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile (build::companyName)
        .getChildFile (build::productName);
}

juce::var parsedToVar (const ParsedName& p)
{
    auto* o = new juce::DynamicObject();
    juce::var v (o);
    o->setProperty ("sound", p.sound);
    o->setProperty ("mic", p.mic);
    o->setProperty ("layer", p.layer);
    o->setProperty ("rr", p.rr);
    o->setProperty ("category", p.category);
    return v;
}

ParsedName parsedFromVar (const juce::var& v)
{
    return { v.getProperty ("sound", {}).toString(), v.getProperty ("mic", {}).toString(),
             v.getProperty ("layer", {}).toString(), v.getProperty ("rr", {}).toString(),
             v.getProperty ("category", {}).toString() };
}
} // namespace

juce::File defaultLibrariesFolder()
{
    return productDocuments().getChildFile ("Libraries");
}

juce::File defaultProfilesFolder()
{
    return productDocuments().getChildFile ("Import Profiles");
}

void useDocumentsFolderForTesting (const juce::File& folder)
{
    documentsOverride() = folder;
}

std::vector<NamingPreset> namingPresets()
{
    return { { "Sound_Mic_Velocity_RR", "{sound}_{mic}_{layer}_{rr}" },
             { "Sound_Mic_RR (layers by loudness)", "{sound}_{mic}_{rr}" },
             { "Folder per mic", "{mic}/{sound}_{layer}_{rr}" },
             { "Folder per velocity", "{layer}/{sound}_{mic}_{rr}" },
             { "Folder per sound", "{sound}/{mic}_{layer}_{rr}" },
             { "Category/Sound folders", "{category}/{sound}/{sound}_{mic}_{layer}_{rr}" },
             { "Numbered takes", "{sound}-{mic}-{rr}" } };
}

juce::Result ImportSession::scan (bool detect, std::atomic<bool>* cancel)
{
    auto result = scanFolder (sourceFolder, cancel);
    juce::AudioFormatManager formats;
    registerImportFormats (formats);
    for (auto& f : result.audioFiles)
    {
        if (cancel != nullptr && cancel->load())
            return juce::Result::fail ("Cancelled");
        f.header = readHeader (formats, f.file);
    }
    files = std::move (result.audioFiles);
    unsupported = std::move (result.unsupported);
    hitLoudnessByKey.clear();
    loudnessMeasured = false;
    hasLast = false;
    if (files.empty())
        return juce::Result::fail ("No WAV, AIFF or FLAC files found in " + sourceFolder.getFullPathName());

    std::vector<juce::String> stems;
    for (const auto& f : files)
        stems.push_back (f.relativeStem);
    proposals = detectPatterns (stems);

    if (detect)
    {
        if (profile.libraryName.isEmpty())
            profile.libraryName = sourceFolder.getFileName();
        if (! proposals.empty())
        {
            setPattern (proposals.front().pattern);
            suggestMics();
            if (! compiled.has (Token::layer))
                profile.layerSetup.source = LayerSource::loudness;
        }
    }
    else if (profile.pattern.isNotEmpty())
        setPattern (profile.pattern);
    return proposals.empty() && profile.pattern.isEmpty()
               ? juce::Result::fail ("The naming of the files was not recognised; write a pattern in the Map step")
               : juce::Result::ok();
}

juce::Result ImportSession::setPattern (const juce::String& pattern)
{
    TokenPattern p;
    if (auto r = TokenPattern::compile (pattern, profile.caseSensitive, p); r.failed())
        return r;
    compiled = p;
    profile.pattern = pattern;
    hitLoudnessByKey.clear();
    loudnessMeasured = false;
    hasLast = false;
    return juce::Result::ok();
}

std::vector<ImportSession::MappedFile> ImportSession::mapping() const
{
    std::vector<MappedFile> result;
    result.reserve (files.size());
    for (size_t i = 0; i < files.size(); ++i)
    {
        MappedFile m;
        m.file = static_cast<int> (i);
        if (const auto it = assignments.find (files[i].relativeStem); it != assignments.end())
        {
            m.parsed = it->second;
            m.assigned = true;
        }
        else if (compiled.isValid())
            m.parsed = compiled.match (files[i].relativeStem);
        result.push_back (m);
    }
    return result;
}

int ImportSession::countMapped() const
{
    int n = 0;
    for (const auto& m : mapping())
        n += m.parsed.has_value() ? 1 : 0;
    return n;
}

void ImportSession::assign (const juce::StringArray& stems, const ParsedName& fields)
{
    for (const auto& stem : stems)
    {
        // Empty fields keep what the pattern (or an earlier assignment) found.
        ParsedName base;
        if (const auto it = assignments.find (stem); it != assignments.end())
            base = it->second;
        else if (compiled.isValid())
            if (const auto parsed = compiled.match (stem))
                base = *parsed;
        for (const auto& [target, value] :
             { std::pair { &base.sound, fields.sound }, std::pair { &base.mic, fields.mic },
               std::pair { &base.layer, fields.layer }, std::pair { &base.rr, fields.rr },
               std::pair { &base.category, fields.category } })
            if (value.isNotEmpty())
                *target = value;
        assignments[stem] = base;
    }
    hitLoudnessByKey.clear();
    loudnessMeasured = false;
    hasLast = false;
}

void ImportSession::unassign (const juce::StringArray& stems)
{
    for (const auto& stem : stems)
        assignments.erase (stem);
    hitLoudnessByKey.clear();
    loudnessMeasured = false;
    hasLast = false;
}

std::vector<MicCandidate> ImportSession::micCandidates() const
{
    std::map<juce::String, int> counts;
    std::vector<juce::String> order;
    for (const auto& m : mapping())
        if (m.parsed.has_value() && m.parsed->mic.isNotEmpty())
        {
            if (counts.count (m.parsed->mic) == 0)
                order.push_back (m.parsed->mic);
            ++counts[m.parsed->mic];
        }
    std::vector<MicCandidate> result;
    for (const auto& token : order)
        result.push_back ({ token, counts[token] });
    std::sort (result.begin(), result.end(),
               [] (const MicCandidate& a, const MicCandidate& b) { return a.token.compareNatural (b.token) < 0; });
    return result;
}

void ImportSession::suggestMics()
{
    profile.micSetup = suggestMicSetup (micCandidates());
    hitLoudnessByKey.clear();
    loudnessMeasured = false;
    hasLast = false;
}

juce::Result ImportSession::plan (ImportPlan& result) const
{
    if (! compiled.isValid())
        return juce::Result::fail ("No naming pattern yet");
    return buildPlan (files, compiled, profile.micSetup, profile.layerSetup, result, &assignments);
}

juce::Result ImportSession::measureLoudness (ProgressCallback progress, std::atomic<bool>* cancel)
{
    ImportPlan base;
    if (auto r = plan (base); r.failed())
        return r;

    auto pickMic = [&] (const PlanHit& hit) -> juce::String
    {
        if (profile.micSetup.referenceMic.isNotEmpty() && profile.micSetup.referenceMic != "auto" &&
            hit.hasMic (profile.micSetup.referenceMic))
            return profile.micSetup.referenceMic;
        for (const auto& mic : profile.micSetup.mics)
            if (mic.include && mic.kind == library::MicKind::close && hit.hasMic (mic.id))
                return mic.id;
        for (const auto& mic : profile.micSetup.mics)
            if (mic.include && hit.hasMic (mic.id))
                return mic.id;
        return {};
    };

    const auto total = static_cast<int> (base.hits.size());
    std::vector<float> values (base.hits.size(), -120.0f);
    std::atomic<int> done { 0 };
    {
        const auto threads = std::max (1, juce::SystemStats::getNumCpus() - 2);
        juce::ThreadPool pool (juce::ThreadPoolOptions {}
                                   .withThreadName ("DrumBlend loudness")
                                   .withNumberOfThreads (threads)
                                   .withDesiredThreadPriority (juce::Thread::Priority::low));
        for (size_t h = 0; h < base.hits.size(); ++h)
            pool.addJob (
                [&, h]
                {
                    if (cancel == nullptr || ! cancel->load())
                    {
                        const auto& hit = base.hits[h];
                        const auto micId = pickMic (hit);
                        if (micId.isNotEmpty())
                        {
                            juce::AudioFormatManager formats;
                            registerImportFormats (formats);
                            juce::AudioBuffer<float> audio;
                            double rate = 0.0;
                            if (loadMicAudio (hit.mics.at (micId), files, formats, audio, rate).wasOk() && rate > 0.0)
                            {
                                const auto onset = dsp::detectOnset (audio, rate);
                                const auto window = static_cast<int> (std::llround (0.3 * rate));
                                values[h] = dsp::kWeightedLoudness (audio, rate, onset, window);
                            }
                        }
                    }
                    ++done;
                });
        while (done.load() < total)
        {
            if (progress)
                progress ({ "Measuring loudness", done.load(), total });
            juce::Thread::sleep (20);
        }
        if (progress)
            progress ({ "Measuring loudness", total, total });
    }
    if (cancel != nullptr && cancel->load())
        return juce::Result::fail ("Cancelled");

    hitLoudnessByKey.clear();
    for (size_t h = 0; h < base.hits.size(); ++h)
        if (base.hits[h].key.isNotEmpty())
            hitLoudnessByKey[base.hits[h].key] = values[h];
    loudnessMeasured = true;
    return juce::Result::ok();
}

juce::Result ImportSession::planWithLoudness (ImportPlan& result, std::vector<float>& loudnessOut) const
{
    if (auto r = plan (result); r.failed())
        return r;
    loudnessOut.assign (result.hits.size(), -120.0f);
    if (loudnessMeasured)
    {
        for (size_t h = 0; h < result.hits.size(); ++h)
            if (const auto it = hitLoudnessByKey.find (result.hits[h].key); it != hitLoudnessByKey.end())
                loudnessOut[h] = it->second;
        applyLayerOverrides (result, loudnessOut, profile.layerSetup);
    }
    else
    {
        applyLayerOverrides (result, {}, profile.layerSetup);
    }
    return juce::Result::ok();
}

void ImportSession::applyLayerTemplate (const LayerTemplate& tmpl, const juce::String& categoryFilter)
{
    ImportPlan current;
    const auto hasPlan = plan (current).wasOk();
    if (categoryFilter.isEmpty())
    {
        auto& setup = profile.layerSetup;
        setup.source = tmpl.source;
        setup.clusterCount = tmpl.clusterCount;
        setup.rangeStrategy = tmpl.rangeStrategy;
        setup.maxRoundRobins = juce::jlimit (1, library::maxRoundRobins, tmpl.maxRoundRobins);
        if (! tmpl.dynamicNames.empty())
            setup.dynamicNames = tmpl.dynamicNames;
        setup.soundOverrides.clear();
        if (! tmpl.layerNames.empty() && hasPlan)
            for (const auto& s : current.sounds)
                setup.soundOverrides[s.id].layerNames = tmpl.layerNames;
    }
    else if (hasPlan)
    {
        for (const auto& s : current.sounds)
            if (s.category.equalsIgnoreCase (categoryFilter))
            {
                auto& ov = profile.layerSetup.soundOverrides[s.id];
                ov.source = tmpl.source;
                ov.clusterCount = tmpl.clusterCount;
                ov.loudnessBoundaries.clear();
                ov.hitLayerOverride.clear();
                ov.rangeStrategy = tmpl.rangeStrategy;
                ov.customRanges.clear();
                ov.layerNames = tmpl.layerNames;
            }
    }
    hasLast = false;
}

ImportRequest ImportSession::makeRequest (bool dryRun) const
{
    ImportRequest request;
    request.sourceFolder = sourceFolder;
    request.libraryRoot = libraryRoot;
    request.profile = profile;
    request.assignments = assignments;
    request.overrides = overrides;
    request.dryRun = dryRun;
    request.addToExisting = addToExisting;
    return request;
}

ImportResult ImportSession::analyse (ProgressCallback progress, std::atomic<bool>* cancel)
{
    auto request = makeRequest (true);
    request.progress = std::move (progress);
    request.cancel = cancel;
    last = runImport (request);
    hasLast = true;
    return last;
}

ImportResult ImportSession::write (ProgressCallback progress, std::atomic<bool>* cancel)
{
    auto request = makeRequest (false);
    request.progress = std::move (progress);
    request.cancel = cancel;
    last = runImport (request);
    hasLast = true;
    if (last.written)
        saveProfile (last.effectiveProfile, profileFileOf (libraryRoot));
    return last;
}

bool ImportSession::quickPathAvailable() const
{
    return getConfidence() >= 0.9f && hasLast && last.error.isEmpty() && last.blockingIssues == 0 &&
           ! last.sounds.empty();
}

void ImportSession::setOverride (const juce::String& soundId, const juce::String& path, const juce::var& value)
{
    auto& v = overrides[soundId];
    if (v.getDynamicObject() == nullptr)
        v = juce::var (new juce::DynamicObject());
    v.getDynamicObject()->setProperty (path, value);
    hasLast = false;
}

void ImportSession::clearOverrides (const juce::String& soundId)
{
    overrides.erase (soundId);
    hasLast = false;
}

void ImportSession::setFix (const juce::String& check, const juce::String& action)
{
    if (action.isEmpty())
        profile.fixes.erase (check);
    else
        profile.fixes[check] = action;
    hasLast = false;
}

juce::var ImportSession::toVar() const
{
    auto* o = new juce::DynamicObject();
    juce::var v (o);
    o->setProperty ("schemaVersion", 1);
    o->setProperty ("source", sourceFolder.getFullPathName());
    o->setProperty ("library", libraryRoot.getFullPathName());
    o->setProperty ("addToExisting", addToExisting);
    o->setProperty ("profile", importer::toVar (profile));
    auto* a = new juce::DynamicObject();
    for (const auto& [stem, fields] : assignments)
        a->setProperty (stem, parsedToVar (fields));
    o->setProperty ("assignments", juce::var (a));
    auto* ov = new juce::DynamicObject();
    for (const auto& [sound, value] : overrides)
        ov->setProperty (sound, value);
    o->setProperty ("overrides", juce::var (ov));
    return v;
}

juce::Result ImportSession::fromVar (const juce::var& data)
{
    if (! data.isObject())
        return juce::Result::fail ("Not an import session");
    ImportProfile p;
    if (auto r = importer::fromVar (data.getProperty ("profile", {}), p); r.failed())
        return r;
    profile = p;
    sourceFolder = juce::File (data.getProperty ("source", {}).toString());
    libraryRoot = juce::File (data.getProperty ("library", {}).toString());
    addToExisting = static_cast<bool> (data.getProperty ("addToExisting", false));
    assignments.clear();
    if (const auto* a = data.getProperty ("assignments", {}).getDynamicObject())
        for (const auto& property : a->getProperties())
            assignments[property.name.toString()] = parsedFromVar (property.value);
    overrides.clear();
    if (const auto* ov = data.getProperty ("overrides", {}).getDynamicObject())
        for (const auto& property : ov->getProperties())
            overrides[property.name.toString()] = property.value;
    hitLoudnessByKey.clear();
    loudnessMeasured = false;
    hasLast = false;
    return juce::Result::ok();
}

juce::Result ImportSession::save (const juce::File& file) const
{
    file.getParentDirectory().createDirectory();
    return file.replaceWithText (juce::JSON::toString (toVar()))
               ? juce::Result::ok()
               : juce::Result::fail ("Cannot write " + file.getFullPathName());
}

juce::Result ImportSession::load (const juce::File& file)
{
    juce::var data;
    if (auto r = juce::JSON::parse (file.loadFileAsString(), data); r.failed())
        return juce::Result::fail ("Not an import session: " + file.getFileName());
    return fromVar (data);
}

juce::File ImportSession::profileFileOf (const juce::File& root)
{
    return root.getChildFile ("import-profile.dbimport");
}

juce::int64 ImportSession::estimateDiskBytes() const
{
    // Reference: only manifests (the audio stays where it is). Consolidate: the mapped audio, at 24 bit (float stays
    // float), resampled to the target rate if one is set.
    if (profile.outputMode == OutputMode::reference)
        return static_cast<juce::int64> (files.size()) * 4096;
    double bytes = 0.0;
    for (const auto& m : mapping())
        if (m.parsed.has_value())
        {
            const auto& h = files[static_cast<size_t> (m.file)].header;
            const auto rate =
                profile.targetSampleRate > 0.0 && h.sampleRate > 0.0 ? profile.targetSampleRate / h.sampleRate : 1.0;
            bytes += static_cast<double> (h.length) * rate * h.channels * (h.isFloat ? 4.0 : 3.0);
        }
    return static_cast<juce::int64> (bytes);
}

juce::int64 ImportSession::estimateRamBytes() const
{
    // RAM-resident float32 (§7.7), all sounds loaded.
    double bytes = 0.0;
    for (const auto& m : mapping())
        if (m.parsed.has_value())
        {
            const auto& h = files[static_cast<size_t> (m.file)].header;
            const auto rate =
                profile.outputMode == OutputMode::consolidate && profile.targetSampleRate > 0.0 && h.sampleRate > 0.0
                    ? profile.targetSampleRate / h.sampleRate
                    : 1.0;
            bytes += static_cast<double> (h.length) * rate * h.channels * 4.0;
        }
    return static_cast<juce::int64> (bytes);
}
} // namespace drumblend::importer
