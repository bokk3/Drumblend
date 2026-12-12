#include "import/ImportAnalysis.h"

#include "dsp/AnalysisDsp.h"
#include "library/SafeNames.h"
#include "util/Index.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace drumblend::importer
{
namespace
{
float median (std::vector<float> values)
{
    if (values.empty())
        return 0.0f;
    std::sort (values.begin(), values.end());
    const auto n = values.size();
    return n % 2 == 1 ? values[n / 2] : 0.5f * (values[n / 2 - 1] + values[n / 2]);
}

double medianD (std::vector<double> values)
{
    if (values.empty())
        return 0.0;
    std::sort (values.begin(), values.end());
    const auto n = values.size();
    return n % 2 == 1 ? values[n / 2] : 0.5 * (values[n / 2 - 1] + values[n / 2]);
}

float dbToGain (float db)
{
    return std::pow (10.0f, db / 20.0f);
}

// Groups sorted values where neighbours are closer than `gap`; returns groups of indices into `values`.
std::vector<std::vector<size_t>> clusterValues (const std::vector<double>& values, double gap)
{
    std::vector<size_t> order (values.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return values[a] < values[b]; });

    std::vector<std::vector<size_t>> clusters;
    for (size_t k = 0; k < order.size(); ++k)
    {
        if (k == 0 || values[order[k]] - values[order[k - 1]] > gap)
            clusters.emplace_back();
        clusters.back().push_back (order[k]);
    }
    return clusters;
}

struct HitLag
{
    double lag = 0.0;
    int polarity = 1;
    float confidence = 0.0f;
};

struct HitPosition
{
    int layer = -1;
    int rr = -1;
};
} // namespace

// --- IssueLog --------------------------------------------------------------------------------------------------------

juce::String IssueLog::report (Issue issue, const juce::StringArray& allowed)
{
    const auto* info = findCheck (issue.check);
    jassert (info != nullptr);
    const auto permitted = allowed.isEmpty() && info != nullptr ? info->actions : allowed;

    if (const auto chosen = profile.fixes.find (issue.check);
        chosen != profile.fixes.end() && permitted.contains (chosen->second))
    {
        issue.action = chosen->second;
        issue.by = "profile";
    }
    else if ((profile.applyRecommended == "all" ||
              (profile.applyRecommended == "warnings" && issue.severity == Severity::warning)) &&
             permitted.contains (issue.recommended))
    {
        issue.action = issue.recommended;
        issue.by = "auto";
    }

    const auto action = issue.action;
    issues.push_back (std::move (issue));
    return action;
}

juce::String IssueLog::decidedBy (const juce::String& check) const
{
    return profile.fixes.count (check) > 0 ? juce::String ("user") : juce::String ("auto");
}

// --- Library-wide checks -------------------------------------------------------------------------------------------

LibraryCheckResult runLibraryChecks (AnalysisInput& in, const std::vector<SourceFile>& unsupported, IssueLog& log)
{
    LibraryCheckResult result;
    auto& plan = in.plan;
    const auto& files = in.files;

    auto fileIssue =
        [&] (const char* check, Severity severity, int fileIndex, const juce::String& message, const char* recommended)
    {
        Issue issue;
        issue.check = check;
        issue.severity = severity;
        issue.file = at (files, fileIndex).relativePath;
        issue.message = message;
        issue.recommended = recommended;
        return issue;
    };

    // QA-16: files that are not imported.
    for (const auto f : plan.unparsedFiles)
        log.report (fileIssue ("QA-16", Severity::warning, f, "does not match the naming pattern", "ignore"));
    for (const auto& [f, token] : plan.unknownMicFiles)
        log.report (fileIssue ("QA-16", Severity::warning, f, "mic \"" + token + "\" is not configured", "ignore"));
    for (const auto& [f, why] : plan.conflictingFiles)
        log.report (fileIssue ("QA-16", Severity::warning, f, why, "ignore"));
    for (const auto& source : unsupported)
    {
        Issue issue;
        issue.check = "QA-16";
        issue.file = source.relativePath;
        issue.message = source.header.error;
        issue.recommended = "ignore";
        log.report (issue);
    }

    // QA-14: unreadable mapped files.
    for (int h = 0; h < sizeOf (plan.hits); ++h)
    {
        auto& hit = at (plan.hits, h);
        const auto& measure = at (in.measures, h);
        for (auto& [micId, micFiles] : hit.mics)
        {
            juce::String error;
            int badFile = -1;
            for (const auto f : { micFiles.file, micFiles.rightFile })
                if (f >= 0 && ! at (files, f).header.readable)
                {
                    badFile = f;
                    error = at (files, f).header.error;
                    break;
                }
            if (badFile < 0)
                if (const auto* m = measure.find (micId); m != nullptr && m->present && ! m->readable)
                {
                    badFile = micFiles.file;
                    error = m->error;
                }
            if (badFile < 0)
                continue;

            auto issue = fileIssue ("QA-14", Severity::error, badFile, error, "exclude");
            issue.sound = at (plan.sounds, hit.sound).sourceName;
            issue.mic = micId;
            if (log.report (issue) == "exclude")
            {
                micFiles.absent = true;
                micFiles.absentCheck = "QA-14";
            }
        }
    }

    // QA-13: identical audio under different names. The first occurrence (plan order) is kept.
    std::map<juce::String, int> firstFileWithHash;
    for (auto& sound : plan.sounds)
        for (const auto h : sound.hits)
        {
            auto& hit = at (plan.hits, h);
            for (const auto& micId : sound.mics)
            {
                const auto* m = at (in.measures, h).find (micId);
                auto it = hit.mics.find (micId);
                if (m == nullptr || it == hit.mics.end() || it->second.absent || m->sha256.isEmpty())
                    continue;
                const auto hash = m->sha256 + m->rightSha256;
                const auto [existing, inserted] = firstFileWithHash.emplace (hash, it->second.file);
                if (inserted)
                    continue;

                auto issue = fileIssue ("QA-13", Severity::warning, it->second.file,
                                        "same audio as " + at (files, existing->second).relativePath, "keep-first");
                issue.sound = sound.sourceName;
                issue.mic = micId;
                if (log.report (issue) == "keep-first")
                {
                    it->second.absent = true;
                    it->second.absentCheck = "QA-13";
                }
            }
        }

    // QA-17: names that are not portable (including case clashes on case-insensitive filesystems such as macOS).
    std::map<juce::String, int> byLowerPath;
    for (const auto& hit : plan.hits)
        for (const auto& [micId, micFiles] : hit.mics)
            for (const auto f : { micFiles.file, micFiles.rightFile })
                if (f >= 0)
                {
                    const auto& rel = at (files, f).relativePath;
                    if (const auto problem = library::portabilityProblem (rel); problem.isNotEmpty())
                    {
                        auto issue = fileIssue ("QA-17", Severity::warning, f, problem, "acknowledge");
                        issue.sound = at (plan.sounds, hit.sound).sourceName;
                        issue.mic = micId;
                        log.report (issue);
                    }
                    const auto [it, inserted] = byLowerPath.emplace (rel.toLowerCase(), f);
                    if (! inserted && at (files, it->second).relativePath != rel)
                    {
                        auto issue = fileIssue ("QA-17", Severity::warning, f,
                                                "name differs only in letter case from \"" +
                                                    at (files, it->second).relativePath + "\" (clashes on macOS)",
                                                "acknowledge");
                        issue.sound = at (plan.sounds, hit.sound).sourceName;
                        issue.mic = micId;
                        log.report (issue);
                    }
                }

    // QA-05: one sample rate per library, one channel count per mic (LIB-03, LIB-02).
    std::map<double, int> rateCounts;
    std::map<juce::String, std::map<int, int>> channelCounts;
    std::map<juce::String, bool> allStereoIdentical;
    for (int h = 0; h < sizeOf (plan.hits); ++h)
        for (const auto& [micId, m] : at (in.measures, h).mics)
            if (m.readable && ! at (plan.hits, h).mics.at (micId).absent)
            {
                ++rateCounts[m.sampleRate];
                ++channelCounts[micId][m.channels];
                if (m.channels == 2)
                    allStereoIdentical.try_emplace (micId, true).first->second &= m.identicalStereo;
            }

    for (const auto& [rate, count] : rateCounts)
        if (result.sampleRate <= 0.0 || count > rateCounts[result.sampleRate])
            result.sampleRate = rate;

    for (const auto& [micId, counts] : channelCounts)
    {
        int target = 1, best = -1;
        for (const auto& [channels, count] : counts)
            if (count > best)
            {
                best = count;
                target = channels;
            }
        if (target == 2 && in.profile.monoFromIdenticalStereo && allStereoIdentical[micId] && counts.size() == 1)
            target = 1; // MIC-05
        result.micChannels[micId] = target;
    }

    const bool canConvert = in.profile.outputMode == OutputMode::consolidate;
    for (const auto& [micId, counts] : channelCounts)
    {
        std::vector<int> deviating;
        for (int h = 0; h < sizeOf (plan.hits); ++h)
            if (const auto* m = at (in.measures, h).find (micId); m != nullptr && m->readable)
            {
                const bool rateDiffers = std::abs (m->sampleRate - result.sampleRate) > 0.5;
                const bool channelsDiffer =
                    m->channels != result.micChannels[micId] && ! (m->channels == 2 && m->identicalStereo);
                if ((rateDiffers || channelsDiffer) && ! at (plan.hits, h).mics.at (micId).absent)
                    deviating.push_back (h);
            }
        if (deviating.empty())
            continue;

        Issue issue;
        issue.check = "QA-05";
        issue.severity = Severity::error;
        issue.mic = micId;
        issue.message = juce::String (sizeOf (deviating)) + " file(s) of this mic differ from " +
                        juce::String (result.sampleRate, 0) + " Hz / " +
                        (result.micChannels[micId] == 1 ? "mono" : "stereo") +
                        (canConvert ? "" : " - choose 'Consolidate' as output to convert them");
        issue.recommended = "convert";
        const auto action = log.report (issue, canConvert ? juce::StringArray { "convert", "exclude" }
                                                          : juce::StringArray { "exclude" });
        if (action == "convert")
            result.needsConversion = true;
        else if (action == "exclude")
            for (const auto h : deviating)
            {
                at (plan.hits, h).excluded = true;
                at (plan.hits, h).excludedCheck = "QA-05";
            }
    }

    return result;
}

// --- Reference mic -------------------------------------------------------------------------------------------------

juce::String chooseReferenceMic (const AnalysisInput& in)
{
    const auto& setup = in.profile.micSetup;
    if (setup.referenceMic != "auto")
        return setup.referenceMic;

    std::map<juce::String, int> referenceCounts;
    int analysed = 0;
    for (const auto& m : in.measures)
        if (m.analysed)
        {
            ++referenceCounts[m.measurementReference];
            ++analysed;
        }
    if (referenceCounts.empty())
        return setup.includedMics().empty() ? juce::String() : setup.includedMics().front()->id;

    juce::String commonReference;
    int best = -1;
    for (const auto& mic : setup.mics)
        if (const auto it = referenceCounts.find (mic.id); it != referenceCounts.end() && it->second > best)
        {
            best = it->second;
            commonReference = mic.id;
        }

    std::map<juce::String, std::vector<double>> lags;
    std::map<juce::String, int> presence;
    for (const auto& m : in.measures)
    {
        if (! m.analysed)
            continue;
        for (const auto& [micId, mm] : m.mics)
            if (mm.readable)
                ++presence[micId];
        if (m.measurementReference != commonReference)
            continue;
        for (const auto& [micId, mm] : m.mics)
            if (mm.lag.valid && mm.lag.confidence >= in.profile.thresholds.alignMinConfidence)
                lags[micId].push_back (mm.lag.lag);
    }

    juce::String chosen = commonReference;
    double bestLag = 0.0;
    bool bestIsRoom = true;
    for (const auto& mic : setup.mics)
    {
        if (! mic.include || presence[mic.id] * 2 < analysed || lags[mic.id].empty())
            continue;
        const auto value = medianD (lags[mic.id]);
        const bool isRoom = mic.kind == library::MicKind::room;
        // Prefer close mics; among those the one that hears the hit first.
        if ((bestIsRoom && ! isRoom) || (isRoom == bestIsRoom && value < bestLag - 1.0e-6))
        {
            chosen = mic.id;
            bestLag = value;
            bestIsRoom = isRoom;
        }
    }
    return chosen;
}

// --- Per sound
// ---------------------------------------------------------------------------------------------------------

std::optional<library::SoundDefinition> analyseSound (int soundIndex, AnalysisInput& in,
                                                      const juce::String& referenceMic, IssueLog& log)
{
    auto& plan = in.plan;
    auto& sound = at (plan.sounds, soundIndex);
    const auto& th = in.profile.thresholds;
    const auto& files = in.files;

    // Hit positions for issue reporting.
    std::map<int, HitPosition> positions;
    for (int l = 0; l < sizeOf (sound.layers); ++l)
        for (int r = 0; r < sizeOf (at (sound.layers, l).hits); ++r)
            positions[at (at (sound.layers, l).hits, r)] = { l, r };

    auto active = [&] (int h) { return ! at (plan.hits, h).excluded; };
    auto exclude = [&] (int h, const juce::String& check)
    {
        at (plan.hits, h).excluded = true;
        at (plan.hits, h).excludedCheck = check;
    };
    auto fileOf = [&] (int h, const juce::String& micId) -> juce::String
    {
        const auto& micFiles = at (plan.hits, h).mics;
        const auto it = micFiles.find (micId);
        return it != micFiles.end() && it->second.file >= 0 ? at (files, it->second.file).relativePath : juce::String();
    };
    auto makeIssue = [&] (const char* check, Severity severity, int h, const juce::String& micId,
                          const juce::String& message, const char* recommended)
    {
        Issue issue;
        issue.check = check;
        issue.severity = severity;
        issue.sound = sound.sourceName;
        if (h >= 0)
        {
            issue.layer = positions[h].layer;
            issue.rr = positions[h].rr;
        }
        issue.mic = micId;
        if (h >= 0 && micId.isNotEmpty())
            issue.file = fileOf (h, micId);
        issue.message = message;
        issue.recommended = recommended;
        return issue;
    };
    auto usable = [&] (int h, const juce::String& micId) -> const MicMeasurement*
    {
        const auto& hit = at (plan.hits, h);
        const auto it = hit.mics.find (micId);
        if (it == hit.mics.end() || it->second.absent || it->second.file < 0)
            return nullptr;
        const auto* m = at (in.measures, h).find (micId);
        return m != nullptr && m->readable ? m : nullptr;
    };

    std::map<int, std::map<juce::String, library::HitCorrection>> corrections;
    std::map<int, juce::int64> startTrim, endFade;
    auto correction = [&] (int h, const juce::String& micId, const char* check) -> library::HitCorrection&
    {
        auto& c = corrections[h][micId];
        if (c.check.isEmpty())
            c.check = check;
        else if (! c.check.contains (check))
            c.check << "," << check;
        if (c.by != "user")
            c.by = log.decidedBy (check);
        return c;
    };

    double soundRate = 0.0;
    for (const auto h : sound.hits)
        if (at (in.measures, h).analysed)
        {
            soundRate = at (in.measures, h).referenceRate;
            break;
        }
    if (soundRate <= 0.0)
        soundRate = 48000.0;
    auto msToSamples = [soundRate] (double ms) { return ms * soundRate / 1000.0; };

    // ---- A. Hit-level checks
    // -----------------------------------------------------------------------------------------
    for (const auto h : sound.hits)
    {
        if (! active (h))
            continue;
        auto& hit = at (plan.hits, h);
        const auto& measure = at (in.measures, h);

        // QA-10 missing mic files.
        for (const auto& micId : sound.mics)
        {
            auto it = hit.mics.find (micId);
            const bool hasEntry = it != hit.mics.end();
            if (hasEntry && it->second.absent)
                continue;
            const auto* config = in.profile.micSetup.find (micId);
            const bool needsRight = config != nullptr && config->isSplitStereo();
            const bool missing = ! hasEntry || it->second.file < 0 || (needsRight && it->second.rightFile < 0);
            if (! missing)
                continue;

            const auto action = log.report (
                makeIssue ("QA-10", Severity::error, h, micId,
                           needsRight ? "left or right file is missing" : "no file for this mic", "absent"));
            if (action == "absent")
            {
                auto& slot = hit.mics[micId];
                slot.absent = true;
                slot.absentCheck = "QA-10";
            }
            else if (action == "exclude")
                exclude (h, "QA-10");
        }
        if (! active (h))
            continue;

        // Mic-level checks.
        for (const auto& micId : sound.mics)
        {
            const auto* m = usable (h, micId);
            if (m == nullptr || ! active (h))
                continue;

            if (m->peakDb < th.silentDb)
            {
                const auto action = log.report (makeIssue ("QA-12", Severity::warning, h, micId,
                                                           "peak " + juce::String (m->peakDb, 1) + " dBFS", "absent"));
                if (action == "absent")
                {
                    hit.mics[micId].absent = true;
                    hit.mics[micId].absentCheck = "QA-12";
                }
                else if (action == "exclude")
                    exclude (h, "QA-12");
                continue;
            }

            const auto seconds = static_cast<double> (m->length) / m->sampleRate;
            if (seconds > th.longFileSeconds || seconds * 1000.0 < th.shortFileMs)
                if (log.report (makeIssue ("QA-15", Severity::warning, h, micId, juce::String (seconds, 3) + " s long",
                                           "accept")) == "exclude")
                    exclude (h, "QA-15");

            if (m->clipRuns > 0)
                if (log.report (makeIssue ("QA-06", Severity::warning, h, micId,
                                           juce::String (m->clipRuns) + " clipped passage(s)", "accept")) == "exclude")
                    exclude (h, "QA-06");

            if (std::abs (m->dc) > dbToGain (th.dcDb))
                if (log.report (makeIssue ("QA-07", Severity::warning, h, micId,
                                           "offset " + juce::String (dsp::gainToDb (std::abs (m->dc)), 1) + " dBFS",
                                           "subtract")) == "subtract")
                    correction (h, micId, "QA-07").dc = m->dc;
        }
        if (! active (h))
            continue;

        // QA-01: equal lengths within the hit group.
        juce::int64 shortest = std::numeric_limits<juce::int64>::max(), longest = 0;
        for (const auto& micId : sound.mics)
            if (const auto* m = usable (h, micId);
                m != nullptr && std::abs (m->sampleRate - measure.referenceRate) < 0.5)
            {
                shortest = std::min (shortest, m->length);
                longest = std::max (longest, m->length);
            }
        if (longest > 0 && shortest != longest)
            if (log.report (makeIssue ("QA-01", Severity::error, h, {},
                                       "lengths differ by " + juce::String (longest - shortest) + " samples", "pad")) ==
                "exclude")
                exclude (h, "QA-01");
        if (! active (h))
            continue;

        // QA-08: truncated attack or long pre-roll (reference mic of the measurement).
        if (const auto* ref = usable (h, measure.measurementReference))
        {
            const auto preRollMs = static_cast<double> (measure.referenceOnset) * 1000.0 / ref->sampleRate;
            if (ref->firstSampleDb > th.truncatedDb)
            {
                if (log.report (makeIssue ("QA-08", Severity::warning, h, measure.measurementReference,
                                           "the file starts at " + juce::String (ref->firstSampleDb, 1) + " dBFS",
                                           "accept"),
                                { "accept", "exclude" }) == "exclude")
                    exclude (h, "QA-08");
            }
            else if (preRollMs > th.maxPreRollMs)
            {
                const auto action =
                    log.report (makeIssue ("QA-08", Severity::warning, h, measure.measurementReference,
                                           juce::String (preRollMs, 1) + " ms of silence before the hit", "trim"));
                if (action == "trim")
                    startTrim[h] = std::max<juce::int64> (
                        0, measure.referenceOnset -
                               static_cast<juce::int64> (std::round (th.preRollTargetMs * ref->sampleRate / 1000.0)));
                else if (action == "exclude")
                    exclude (h, "QA-08");
            }
        }
        if (! active (h))
            continue;

        // QA-09: still ringing at the end of a file.
        float loudestTail = -120.0f;
        for (const auto& micId : sound.mics)
            if (const auto* m = usable (h, micId);
                m != nullptr && static_cast<double> (m->length) * 1000.0 / m->sampleRate >= 2.0 * th.shortFileMs)
                loudestTail = std::max (loudestTail, m->tailDb); // very short files are QA-15's business
        if (loudestTail > th.tailDb)
            if (log.report (makeIssue ("QA-09", Severity::warning, h, {},
                                       "last 10 ms peak at " + juce::String (loudestTail, 1) + " dBFS", "fade")) ==
                "fade")
                endFade[h] = static_cast<juce::int64> (std::round (msToSamples (th.endFadeMs)));
    }

    // ---- B. Lags in the frame of the sound's reference mic
    // -------------------------------------------------------------
    const auto soundRef = sound.mics.contains (referenceMic) ? referenceMic : sound.mics[0];
    std::map<int, std::map<juce::String, HitLag>> lags;
    std::vector<int> needsOffset;

    for (const auto h : sound.hits)
    {
        if (! active (h) || ! at (in.measures, h).analysed)
            continue;
        const auto& measure = at (in.measures, h);
        if (usable (h, measure.measurementReference) == nullptr)
            continue; // the mic everything was measured against was left out (e.g. a duplicate): no timing data
        const auto* refLag = usable (h, soundRef);

        for (const auto& micId : sound.mics)
        {
            const auto* m = usable (h, micId);
            if (m == nullptr || ! m->lag.valid)
                continue;
            if (measure.measurementReference == soundRef)
                lags[h][micId] = { m->lag.lag, m->lag.polarity, m->lag.confidence };
            else if (refLag != nullptr && refLag->lag.valid)
                lags[h][micId] = { m->lag.lag - refLag->lag.lag, m->lag.polarity * refLag->lag.polarity,
                                   std::min (m->lag.confidence, refLag->lag.confidence) };
        }
        if (measure.measurementReference != soundRef && (refLag == nullptr || ! refLag->lag.valid))
            needsOffset.push_back (h);
    }

    // Hits without the reference mic: shift by the median lag of their measurement reference.
    for (const auto h : needsOffset)
    {
        const auto& measure = at (in.measures, h);
        std::vector<double> refLags;
        std::vector<int> refPolarities;
        for (const auto& [other, micLags] : lags)
            if (const auto it = micLags.find (measure.measurementReference); it != micLags.end())
            {
                refLags.push_back (it->second.lag);
                refPolarities.push_back (it->second.polarity);
            }
        if (refLags.empty())
            continue;
        const auto offset = medianD (refLags);
        const auto polarity =
            std::count (refPolarities.begin(), refPolarities.end(), -1) * 2 > static_cast<long> (refPolarities.size())
                ? -1
                : 1;
        for (const auto& micId : sound.mics)
            if (const auto* m = usable (h, micId); m != nullptr && m->lag.valid)
                lags[h][micId] = { m->lag.lag + offset, m->lag.polarity * polarity, m->lag.confidence * 0.9f };
    }

    // ---- C. Polarity and timing consistency per mic (QA-03, QA-02, QA-18)
    // --------------------------------------------
    std::map<juce::String, double> micLag;
    std::map<juce::String, int> micPolarity;
    std::map<juce::String, float> micConfidence;
    bool onsetAlign = false;

    for (const auto& micId : sound.mics)
    {
        micPolarity[micId] = 1;
        if (micId == soundRef)
        {
            micLag[micId] = 0.0;
            micConfidence[micId] = 1.0f;
            continue;
        }

        auto confidentHits = [&]
        {
            std::vector<int> result;
            for (const auto h : sound.hits)
                if (active (h))
                    if (const auto it = lags[h].find (micId);
                        it != lags[h].end() && it->second.confidence >= th.resyncMinConfidence)
                        result.push_back (h);
            return result;
        };

        // QA-03
        auto hitsWithLag = confidentHits();
        const auto negatives =
            std::count_if (hitsWithLag.begin(), hitsWithLag.end(), [&] (int h) { return lags[h][micId].polarity < 0; });
        const auto majority = negatives * 2 > static_cast<long> (hitsWithLag.size()) ? -1 : 1;
        micPolarity[micId] = majority;
        for (const auto h : hitsWithLag)
        {
            if (lags[h][micId].polarity == majority)
                continue;
            const auto action = log.report (
                makeIssue ("QA-03", Severity::error, h, micId, "inverted compared to the other hits", "correct"));
            if (action == "correct")
            {
                correction (h, micId, "QA-03").polarity = -1;
                lags[h][micId].polarity = majority;
            }
            else if (action == "exclude")
                exclude (h, "QA-03");
        }

        hitsWithLag = confidentHits();
        std::vector<double> values;
        for (const auto h : hitsWithLag)
            values.push_back (lags[h][micId].lag);

        std::vector<float> confidences;
        for (const auto h : sound.hits)
            if (active (h))
                if (const auto it = lags[h].find (micId); it != lags[h].end())
                    confidences.push_back (it->second.confidence);
        micConfidence[micId] = median (confidences);

        if (values.size() < 2)
        {
            micLag[micId] = values.empty() ? 0.0 : values.front();
            continue;
        }

        auto centre = medianD (values);
        auto spreadOf = [&]
        {
            double spread = 0.0;
            for (const auto v : values)
                spread = std::max (spread, std::abs (v - centre));
            return spread;
        };

        const auto warnSamples = msToSamples (th.lagWarnMs);
        if (spreadOf() > warnSamples)
        {
            // Tight groups: hits whose lags agree within 2x the warning threshold. Mics that were moved give a few
            // tight, separate groups (QA-18); files cut one by one give scattered lags without a majority group.
            const auto tightRange = 2.0 * warnSamples;
            const auto clusters = clusterValues (values, tightRange);
            auto isTight = [&] (const std::vector<size_t>& cluster)
            {
                auto lo = values[cluster.front()], hi = lo;
                for (const auto i : cluster)
                {
                    lo = std::min (lo, values[i]);
                    hi = std::max (hi, values[i]);
                }
                return hi - lo <= tightRange;
            };

            size_t largest = 0, largestSize = 0;
            for (size_t c = 0; c < clusters.size(); ++c)
                if (isTight (clusters[c]) && clusters[c].size() > largestSize)
                {
                    largest = c;
                    largestSize = clusters[c].size();
                }

            // Moved mics: two or more tight groups of real size that together hold (nearly) every hit.
            const auto minClusterSize = std::max<size_t> (2, (values.size() + 4) / 5);
            size_t bigClusters = 0, hitsInBigClusters = 0;
            for (const auto& c : clusters)
                if (c.size() >= minClusterSize && isTight (c))
                {
                    ++bigClusters;
                    hitsInBigClusters += c.size();
                }
            const bool movedMics = bigClusters >= 2 && hitsInBigClusters * 10 >= values.size() * 8;

            if (movedMics)
            {
                const auto action = log.report (
                    makeIssue ("QA-18", Severity::warning, -1, micId,
                               juce::String (static_cast<int> (clusters.size())) + " timing groups; the largest has " +
                                   juce::String (static_cast<int> (clusters[largest].size())) + " of " +
                                   juce::String (static_cast<int> (values.size())) + " hits",
                               "keep-majority"));
                if (action == "keep-majority")
                {
                    std::set<size_t> keep (clusters[largest].begin(), clusters[largest].end());
                    for (size_t i = 0; i < values.size(); ++i)
                        if (keep.count (i) == 0)
                            exclude (hitsWithLag[i], "QA-18");

                    hitsWithLag = confidentHits();
                    values.clear();
                    for (const auto h : hitsWithLag)
                        values.push_back (lags[h][micId].lag);
                    centre = medianD (values);
                }
            }

            const auto spread = spreadOf();
            if (spread > warnSamples)
            {
                const auto spreadMs = spread * 1000.0 / soundRate;
                const bool hasMajority = largestSize * 2 > values.size() || movedMics;

                // Without a majority the median is a guess: transient alignment is recommended, but re-sync to
                // the median stays available as an explicit choice (IMP-16).
                const auto action =
                    hasMajority
                        ? log.report (makeIssue (
                              "QA-02", spreadMs > th.lagErrorMs ? Severity::error : Severity::warning, -1, micId,
                              "timing varies by up to " + juce::String (spreadMs, 2) + " ms between hits", "resync"))
                        : log.report (makeIssue ("QA-02", Severity::error, -1, micId,
                                                 "timing varies by up to " + juce::String (spreadMs, 2) +
                                                     " ms with no consistent value; the files were probably cut "
                                                     "separately",
                                                 "onset-align"),
                                      { "onset-align", "resync", "exclude", "accept" });

                if (action == "onset-align")
                    onsetAlign = true;
                else if (action == "resync")
                {
                    for (size_t i = 0; i < values.size(); ++i)
                    {
                        const auto deviation = values[i] - centre;
                        if (std::abs (deviation) >= 0.01)
                            correction (hitsWithLag[i], micId, "QA-02").startOffset = deviation;
                    }
                    // Hits whose timing could not be measured reliably are listed (IMP-16).
                    for (const auto h : sound.hits)
                        if (active (h))
                            if (const auto it = lags[h].find (micId);
                                it != lags[h].end() && it->second.confidence < th.resyncMinConfidence)
                                if (log.report (makeIssue ("QA-02", Severity::warning, h, micId,
                                                           "timing could not be measured reliably (confidence " +
                                                               juce::String (it->second.confidence, 2) + ")",
                                                           "accept"),
                                                { "accept", "exclude" }) == "exclude")
                                    exclude (h, "QA-02");
                }
                else if (action == "exclude")
                    for (size_t i = 0; i < values.size(); ++i)
                        if (std::abs (values[i] - centre) > warnSamples)
                            exclude (hitsWithLag[i], "QA-02");
            }
        }

        micLag[micId] = centre;
    }

    if (onsetAlign)
    {
        // No consistent timing: align every hit on the transients of each mic (Library aligned only).
        for (const auto h : sound.hits)
        {
            if (! active (h))
                continue;
            const auto* ref = usable (h, soundRef);
            if (ref == nullptr)
                continue;
            for (const auto& micId : sound.mics)
                if (const auto* m = usable (h, micId); m != nullptr && micId != soundRef)
                    correction (h, micId, "QA-02").startOffset =
                        static_cast<double> (m->ownOnset) - static_cast<double> (ref->ownOnset);
        }
    }

    // ---- D. QA-11: natural timing lost
    // ---------------------------------------------------------------------------------
    {
        const auto* refConfig = in.profile.micSetup.find (soundRef);
        bool differentKinds = false, allZero = true;
        for (const auto& micId : sound.mics)
        {
            const auto* config = in.profile.micSetup.find (micId);
            if (micId == soundRef || config == nullptr || refConfig == nullptr || config->kind == refConfig->kind)
                continue;
            differentKinds = true;
            allZero = allZero && std::abs (micLag[micId]) < msToSamples (th.zeroLagMs);
        }

        bool allStartAtTransient = true;
        int checkedFiles = 0;
        for (const auto h : sound.hits)
            if (active (h))
                for (const auto& micId : sound.mics)
                    if (const auto* m = usable (h, micId))
                    {
                        ++checkedFiles;
                        allStartAtTransient =
                            allStartAtTransient && static_cast<double> (m->ownOnset) <= 0.0005 * m->sampleRate;
                    }

        if ((differentKinds && allZero) || (checkedFiles > 1 && allStartAtTransient && sound.mics.size() > 1))
            log.report (makeIssue ("QA-11", Severity::warning, -1, {},
                                   allStartAtTransient ? "every file starts exactly at its own transient"
                                                       : "close and distant mics arrive at the same time",
                                   "acknowledge"));
    }

    // ---- E. QA-04: normalisation and layer order
    // -----------------------------------------------------------------------
    auto activeHits = [&] (const PlanLayer& layer)
    {
        std::vector<int> result;
        for (const auto h : layer.hits)
            if (active (h))
                result.push_back (h);
        return result;
    };
    auto layerLoudness = [&] (const PlanLayer& layer, const juce::String& micId)
    {
        std::vector<float> values;
        for (const auto h : activeHits (layer))
            if (const auto* m = usable (h, micId))
                values.push_back (m->loudness);
        return median (values);
    };

    std::vector<float> layerGains (sound.layers.size(), 0.0f);
    bool normalised = false;
    if (sound.layers.size() >= 2)
    {
        for (const auto& micId : sound.mics)
        {
            std::vector<float> peaks;
            for (const auto& layer : sound.layers)
                for (const auto h : activeHits (layer))
                    if (const auto* m = usable (h, micId))
                        peaks.push_back (m->peakDb);
            if (peaks.size() < 4)
                continue;
            const auto typical = median (peaks);
            const auto close = std::count_if (peaks.begin(), peaks.end(),
                                              [typical] (float p) { return std::abs (p - typical) <= 0.05f; });
            if (typical > -3.0f && close * 10 >= static_cast<long> (peaks.size()) * 8)
            {
                normalised = true;
                const auto action = log.report (makeIssue ("QA-04", Severity::warning, -1, micId,
                                                           "most files peak at exactly " + juce::String (typical, 2) +
                                                               " dBFS (normalised per file)",
                                                           "accept"),
                                                { "restore-step", "accept" });
                if (action == "restore-step")
                    for (size_t i = 0; i < layerGains.size(); ++i)
                        layerGains[i] = -static_cast<float> (layerGains.size() - 1 - i) * in.profile.restoreLayerStepDb;
                break;
            }
        }

        if (! normalised)
            for (const auto& micId : sound.mics)
            {
                if (micId == soundRef)
                    continue;
                std::vector<float> ratios;
                for (const auto& layer : sound.layers)
                {
                    std::vector<float> perHit;
                    for (const auto h : activeHits (layer))
                        if (const auto* m = usable (h, micId))
                            if (const auto* r = usable (h, soundRef))
                                perHit.push_back (m->loudness - r->loudness);
                    if (! perHit.empty())
                        ratios.push_back (median (perHit));
                }
                if (ratios.size() < 2)
                    continue;
                const auto [lo, hi] = std::minmax_element (ratios.begin(), ratios.end());
                if (*hi - *lo > th.levelRatioSpreadDb)
                    log.report (makeIssue ("QA-04", Severity::warning, -1, micId,
                                           "level relative to " + soundRef + " changes by " +
                                               juce::String (*hi - *lo, 1) + " dB between layers",
                                           "accept"),
                                { "accept" });
            }

        if (in.profile.layerSetup.source == LayerSource::token)
        {
            // Layers whose hits were all left out are ignored for the order check (they disappear later).
            std::vector<float> loudness;
            for (const auto& layer : sound.layers)
                if (! activeHits (layer).empty())
                    loudness.push_back (layerLoudness (layer, soundRef));
            if (! std::is_sorted (loudness.begin(), loudness.end(), [] (float a, float b) { return a < b; }) ||
                std::adjacent_find (loudness.begin(), loudness.end(),
                                    [] (float a, float b) { return std::abs (a - b) < 1.0e-3f; }) != loudness.end())
            {
                juce::StringArray order;
                for (const auto& layer : sound.layers)
                    order.add (layer.name + " " + juce::String (layerLoudness (layer, soundRef), 1) + " LUFS");
                const auto action =
                    log.report (makeIssue ("QA-04", Severity::warning, -1, {},
                                           "layer loudness is not rising: " + order.joinIntoString (", "), "reorder"),
                                { "reorder", "accept" });
                if (action == "reorder")
                {
                    std::vector<size_t> order2 (sound.layers.size());
                    for (size_t i = 0; i < order2.size(); ++i)
                        order2[i] = i;
                    std::vector<float> sortKey;
                    for (const auto& layer : sound.layers)
                        sortKey.push_back (activeHits (layer).empty() ? 1000.0f : layerLoudness (layer, soundRef));
                    std::stable_sort (order2.begin(), order2.end(),
                                      [&] (size_t a, size_t b) { return sortKey[a] < sortKey[b]; });
                    std::vector<PlanLayer> sorted;
                    std::vector<float> sortedGains;
                    for (const auto i : order2)
                    {
                        sorted.push_back (sound.layers[i]);
                        sortedGains.push_back (layerGains[i]);
                    }
                    sound.layers = std::move (sorted);
                    layerGains = std::move (sortedGains);
                }
            }
        }
    }

    // ---- F. Round-robin limit (LAY-06): keep the hits closest to the layer's median loudness
    // -------------------------
    for (auto& layer : sound.layers)
    {
        auto hits = activeHits (layer);
        if (sizeOf (hits) <= in.profile.layerSetup.maxRoundRobins)
            continue;
        const auto typical = layerLoudness (layer, soundRef);
        auto distance = [&] (int h)
        {
            const auto* m = usable (h, soundRef);
            return m != nullptr ? std::abs (m->loudness - typical) : 1000.0f;
        };
        std::stable_sort (hits.begin(), hits.end(), [&] (int a, int b) { return distance (a) < distance (b); });
        for (size_t i = static_cast<size_t> (in.profile.layerSetup.maxRoundRobins); i < hits.size(); ++i)
            exclude (hits[i], "LAY-06");
    }

    // ---- G. Calibration and definition
    // ---------------------------------------------------------------------------------
    library::SoundDefinition def;
    def.id = sound.id;
    def.name = sound.sourceName;
    def.category = sound.category;
    def.tags.add (sound.category.toLowerCase());
    def.asRecordedAvailable = ! onsetAlign;
    def.recommendedChokeGroup = sound.category == "Hi-hat" ? 1 : 0;

    for (const auto& micId : sound.mics)
    {
        bool used = false;
        for (const auto h : sound.hits)
            used = used || (active (h) && at (plan.hits, h).hasMic (micId));
        if (used)
            def.mics.add (micId);
    }
    if (def.mics.isEmpty())
        return std::nullopt;

    // Loudest layer with hits for the trims.
    const PlanLayer* loudestLayer = nullptr;
    for (const auto& layer : sound.layers)
        if (! activeHits (layer).empty())
            loudestLayer = &layer;

    for (const auto& micId : def.mics)
    {
        library::MicCalibration calibration;
        calibration.polarity = micPolarity[micId];
        calibration.alignConfidence = micConfidence[micId];
        calibration.alignSamples = onsetAlign || micConfidence[micId] < th.alignMinConfidence ? 0.0 : micLag[micId];

        if (loudestLayer != nullptr && micId != soundRef)
        {
            std::vector<float> differences;
            for (const auto h : activeHits (*loudestLayer))
                if (const auto* m = usable (h, micId))
                    if (const auto* r = usable (h, soundRef))
                        differences.push_back (r->loudness - m->loudness);
            calibration.trimDb = juce::jlimit (-18.0f, 18.0f, median (differences));
        }
        def.calibration[micId] = calibration;
    }

    std::vector<float> loudnessPerLayer;
    std::vector<int> tokenVelocities;
    for (size_t l = 0; l < sound.layers.size(); ++l)
    {
        const auto& layer = sound.layers[l];
        const auto hits = activeHits (layer);
        if (hits.empty())
            continue;

        library::LayerDefinition definition;
        definition.index = static_cast<int> (def.layers.size());
        definition.name = layer.name;
        definition.loudnessLufs = layerLoudness (layer, soundRef);
        definition.gainDb = layerGains[l];

        // Covariance: mean over hits, mapped from plan mic order to definition mic order.
        const auto n = static_cast<size_t> (def.mics.size());
        std::vector<std::vector<double>> sum (n, std::vector<double> (n, 0.0));
        std::vector<std::vector<int>> count (n, std::vector<int> (n, 0));
        for (const auto h : hits)
        {
            const auto& c = at (in.measures, h).correlation;
            for (size_t i = 0; i < n; ++i)
                for (size_t j = 0; j < n; ++j)
                {
                    const auto pi = sound.mics.indexOf (def.mics[static_cast<int> (i)]);
                    const auto pj = sound.mics.indexOf (def.mics[static_cast<int> (j)]);
                    if (pi < 0 || pj < 0 || c.empty() || ! usable (h, def.mics[static_cast<int> (i)]) ||
                        ! usable (h, def.mics[static_cast<int> (j)]))
                        continue;
                    const auto value = at (at (c, pi), pj);
                    if (std::isfinite (value))
                    {
                        sum[i][j] += value;
                        ++count[i][j];
                    }
                }
        }
        definition.covariance.assign (n, std::vector<float> (n, 0.0f));
        for (size_t i = 0; i < n; ++i)
            for (size_t j = 0; j < n; ++j)
                definition.covariance[i][j] =
                    i == j ? 1.0f : (count[i][j] > 0 ? static_cast<float> (sum[i][j] / count[i][j]) : 0.0f);

        for (const auto h : hits)
        {
            const auto& hit = at (plan.hits, h);
            const auto& measure = at (in.measures, h);
            library::HitDefinition hitDef;
            hitDef.index = static_cast<int> (definition.rr.size());

            const auto* ref = usable (h, soundRef);
            hitDef.onsetSample = ref != nullptr ? ref->ownOnset : measure.referenceOnset;
            for (const auto& micId : def.mics)
                if (const auto* m = usable (h, micId))
                    hitDef.lengthSamples = std::max (hitDef.lengthSamples, m->length);
            if (const auto it = startTrim.find (h); it != startTrim.end())
                hitDef.startTrim = it->second;
            if (const auto it = endFade.find (h); it != endFade.end())
                hitDef.endFadeSamples = it->second;

            for (const auto& micId : def.mics)
            {
                const auto it = hit.mics.find (micId);
                if (it == hit.mics.end() || it->second.absent || it->second.file < 0)
                    continue;
                const auto& source = at (files, it->second.file);
                hitDef.files[micId] = source.relativePath;
                const auto* m = measure.find (micId);
                hitDef.fingerprints[source.relativePath] = { source.size, source.mtime, m != nullptr ? m->sha256 : "" };
                if (it->second.rightFile >= 0)
                {
                    const auto& right = at (files, it->second.rightFile);
                    hitDef.rightFiles[micId] = right.relativePath;
                    hitDef.fingerprints[right.relativePath] = { right.size, right.mtime,
                                                                m != nullptr ? m->rightSha256 : "" };
                }
            }

            if (const auto it = corrections.find (h); it != corrections.end())
                for (const auto& [micId, c] : it->second)
                    if (! c.isIdentity() && hitDef.files.count (micId) > 0)
                        hitDef.corrections[micId] = c;

            definition.rr.push_back (std::move (hitDef));
        }

        loudnessPerLayer.push_back (definition.loudnessLufs);
        tokenVelocities.push_back (layer.tokenVelocity);
        def.layers.push_back (std::move (definition));
    }

    if (def.layers.empty())
        return std::nullopt;

    auto rangeStrategy = in.profile.layerSetup.rangeStrategy;
    const auto* customRanges = &in.profile.layerSetup.customRanges;
    if (const auto ov = in.profile.layerSetup.soundOverrides.find (def.id);
        ov != in.profile.layerSetup.soundOverrides.end())
    {
        if (ov->second.rangeStrategy.has_value())
            rangeStrategy = *ov->second.rangeStrategy;
        if (! ov->second.customRanges.empty())
            customRanges = &ov->second.customRanges;
    }
    const auto ranges = velocityRanges (rangeStrategy, loudnessPerLayer, tokenVelocities, *customRanges);
    for (size_t l = 0; l < def.layers.size(); ++l)
    {
        def.layers[l].velLo = ranges[l].first;
        def.layers[l].velHi = ranges[l].second;
    }

    std::vector<float> steps;
    for (size_t l = 1; l < loudnessPerLayer.size(); ++l)
        steps.push_back (loudnessPerLayer[l] - loudnessPerLayer[l - 1]);
    def.interLayerStepDb = std::max (0.0f, median (steps));

    // Everything that was left out, with the reason.
    for (const auto h : sound.hits)
    {
        const auto& hit = at (plan.hits, h);
        for (const auto& [micId, micFiles] : hit.mics)
        {
            const auto reason = hit.excluded ? hit.excludedCheck : (micFiles.absent ? micFiles.absentCheck : "");
            if (reason.isEmpty())
                continue;
            for (const auto f : { micFiles.file, micFiles.rightFile })
                if (f >= 0)
                    def.excluded.push_back ({ at (files, f).relativePath, reason, log.decidedBy (reason) });
        }
    }
    std::sort (def.excluded.begin(), def.excluded.end(),
               [] (const library::ExcludedFile& a, const library::ExcludedFile& b) { return a.path < b.path; });

    return def;
}
} // namespace drumblend::importer
