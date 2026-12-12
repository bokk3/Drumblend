#include "import/ImportPlan.h"

#include "library/SafeNames.h"

#include <set>

namespace drumblend::importer
{
namespace
{
juce::String keyOf (const juce::String& text, bool caseSensitive)
{
    return caseSensitive ? text : text.toLowerCase();
}

bool naturalLess (const juce::String& a, const juce::String& b)
{
    return a.compareNatural (b, false) < 0;
}

void sortRoundRobins (ImportPlan& plan, PlanLayer& layer)
{
    std::stable_sort (layer.hits.begin(), layer.hits.end(),
                      [&] (int a, int b)
                      {
                          const auto& ha = plan.hits[static_cast<size_t> (a)];
                          const auto& hb = plan.hits[static_cast<size_t> (b)];
                          if (! juce::exactlyEqual (ha.rrSort, hb.rrSort))
                              return ha.rrSort < hb.rrSort;
                          return naturalLess (ha.rrToken, hb.rrToken);
                      });
}

juce::String parentFolderOf (const juce::String& relativeStem)
{
    if (! relativeStem.containsChar ('/'))
        return {};
    return relativeStem.upToLastOccurrenceOf ("/", false, false).fromLastOccurrenceOf ("/", false, false);
}

float medianOf (std::vector<float> values)
{
    if (values.empty())
        return -120.0f;
    std::sort (values.begin(), values.end());
    const auto n = values.size();
    return n % 2 == 1 ? values[n / 2] : 0.5f * (values[n / 2 - 1] + values[n / 2]);
}
} // namespace

bool PlanHit::hasMic (const juce::String& micId) const
{
    const auto it = mics.find (micId);
    return it != mics.end() && ! it->second.absent && it->second.file >= 0;
}

juce::StringArray PlanHit::presentMics (const juce::StringArray& order) const
{
    juce::StringArray result;
    for (const auto& micId : order)
        if (hasMic (micId))
            result.add (micId);
    return result;
}

juce::String guessCategory (const juce::String& soundName, const juce::String& path)
{
    juce::StringArray words;
    words.addTokens ((path + " " + soundName).toLowerCase(), " _-./()[]0123456789", "");
    words.removeEmptyStrings();
    const auto all = words.joinIntoString (" ");

    auto hasWord = [&] (std::initializer_list<const char*> candidates)
    {
        for (const auto* c : candidates)
            if (words.contains (c))
                return true;
        return false;
    };
    auto containsAny = [&] (std::initializer_list<const char*> candidates)
    {
        for (const auto* c : candidates)
            if (all.contains (c))
                return true;
        return false;
    };

    if (containsAny ({ "kick", "bassdrum" }) || hasWord ({ "bd", "kik" }))
        return "Kick";
    if (containsAny ({ "snare", "sidestick", "rimshot" }) || hasWord ({ "sn", "sd", "rim" }))
        return "Snare";
    if (containsAny ({ "hihat", "hi-hat", "hat" }) || hasWord ({ "hh" }))
        return "Hi-hat";
    if (containsAny ({ "tom", "floor" }))
        return "Toms";
    if (containsAny ({ "crash", "ride", "china", "splash", "cymbal", "bell" }) || hasWord ({ "cym" }))
        return "Cymbals";
    if (containsAny ({ "clap", "perc", "shaker", "tamb", "cowbell", "block", "conga", "bongo" }))
        return "Percussion";
    return "Other";
}

std::vector<MicCandidate> collectMicCandidates (const std::vector<SourceFile>& files, const TokenPattern& pattern)
{
    std::vector<MicCandidate> candidates;
    for (const auto& file : files)
        if (const auto parsed = pattern.match (file.relativeStem))
        {
            auto it = std::find_if (candidates.begin(), candidates.end(),
                                    [&] (const MicCandidate& c) { return c.token.equalsIgnoreCase (parsed->mic); });
            if (it == candidates.end())
                candidates.push_back ({ parsed->mic, 1 });
            else
                ++it->fileCount;
        }
    return candidates;
}

juce::Result buildPlan (const std::vector<SourceFile>& files, const TokenPattern& pattern, const MicSetup& mics,
                        const LayerSetup& layerSetup, ImportPlan& plan, const Assignments* assignments)
{
    plan = {};
    if (! pattern.isValid())
        return juce::Result::fail ("No valid naming pattern");
    if (auto result = mics.validate(); result.failed())
        return result;

    struct Entry
    {
        int file;
        juce::String soundKey;
        juce::String tokenLayer;
        juce::String folderLayer;
        juce::String layerToken;
        juce::String rrToken;
        juce::String micId;
        ChannelRole role;
    };

    // 1. Map every file.
    std::vector<Entry> entries;
    std::map<juce::String, juce::String> soundNames; // key -> first-seen source name
    std::map<juce::String, juce::String> soundCategories;
    std::map<juce::String, juce::String> soundPaths;

    for (size_t i = 0; i < files.size(); ++i)
    {
        std::optional<ParsedName> parsed;
        if (assignments != nullptr)
            if (const auto it = assignments->find (files[i].relativeStem); it != assignments->end())
                parsed = it->second;
        if (! parsed.has_value())
            parsed = pattern.match (files[i].relativeStem);
        if (! parsed.has_value() || parsed->sound.isEmpty() || parsed->mic.isEmpty())
        {
            plan.unparsedFiles.push_back (static_cast<int> (i));
            continue;
        }

        const auto resolved = mics.resolve (parsed->mic);
        if (resolved.micIndex < 0)
        {
            plan.unknownMicFiles.emplace_back (static_cast<int> (i), parsed->mic);
            continue;
        }
        const auto& mic = mics.mics[static_cast<size_t> (resolved.micIndex)];
        if (! mic.include)
            continue;

        const auto soundKey = keyOf (parsed->sound, false);
        soundNames.try_emplace (soundKey, parsed->sound);
        soundPaths.try_emplace (soundKey, files[i].relativePath);
        if (parsed->category.isNotEmpty())
            soundCategories.try_emplace (soundKey, parsed->category);

        entries.push_back ({ static_cast<int> (i),
                             soundKey,
                             parsed->layer,
                             parentFolderOf (files[i].relativeStem),
                             {},
                             parsed->rr,
                             mic.id,
                             resolved.role });
    }

    // 2. Sounds in natural order of their names, with safe unique IDs.
    std::vector<juce::String> soundKeys;
    for (const auto& [key, name] : soundNames)
        soundKeys.push_back (key);
    std::stable_sort (soundKeys.begin(), soundKeys.end(), [&] (const juce::String& a, const juce::String& b)
                      { return naturalLess (soundNames[a], soundNames[b]); });

    std::map<juce::String, int> soundIndex;
    juce::StringArray takenIds;
    for (const auto& key : soundKeys)
    {
        PlanSound sound;
        sound.key = key;
        sound.sourceName = soundNames[key];
        sound.id = library::makeUnique (library::makeSafeId (sound.sourceName), takenIds);
        const auto category = soundCategories.find (key);
        sound.category =
            category != soundCategories.end() ? category->second : guessCategory (sound.sourceName, soundPaths[key]);
        soundIndex[key] = static_cast<int> (plan.sounds.size());
        plan.sounds.push_back (std::move (sound));
    }

    // Resolve per-sound layer source (LAY-01: token / folder / loudness, with per-sound override).
    for (auto& e : entries)
    {
        const auto& sound = plan.sounds[static_cast<size_t> (soundIndex[e.soundKey])];
        auto source = layerSetup.source;
        if (const auto ov = layerSetup.soundOverrides.find (sound.id);
            ov != layerSetup.soundOverrides.end() && ov->second.source.has_value())
            source = *ov->second.source;
        e.layerToken = source == LayerSource::token    ? e.tokenLayer
                       : source == LayerSource::folder ? e.folderLayer
                                                       : juce::String();
    }

    // 3. Round robins without a token: k-th file (natural order) per sound/layer/mic/channel belongs to hit k.
    const bool rrFromToken = pattern.has (Token::rr);
    std::vector<juce::String> hitKeys (entries.size());
    std::vector<double> rrSorts (entries.size(), 0.0);
    if (rrFromToken)
    {
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& e = entries[i];
            hitKeys[i] = keyOf (e.layerToken, false) + "|" + keyOf (e.rrToken, false);
            rrSorts[i] = parseRoundRobinToken (e.rrToken).value_or (0.0);
        }
    }
    else
    {
        std::map<juce::String, std::vector<size_t>> streams;
        for (size_t i = 0; i < entries.size(); ++i)
        {
            const auto& e = entries[i];
            streams[e.soundKey + "|" + keyOf (e.layerToken, false) + "|" + e.micId + "|" +
                    juce::String (static_cast<int> (e.role))]
                .push_back (i);
        }
        for (auto& [streamKey, members] : streams)
        {
            std::stable_sort (members.begin(), members.end(),
                              [&] (size_t a, size_t b)
                              {
                                  return naturalLess (files[static_cast<size_t> (entries[a].file)].relativeStem,
                                                      files[static_cast<size_t> (entries[b].file)].relativeStem);
                              });
            for (size_t ordinal = 0; ordinal < members.size(); ++ordinal)
            {
                const auto i = members[ordinal];
                hitKeys[i] = keyOf (entries[i].layerToken, false) + "|#" + juce::String (static_cast<int> (ordinal));
                rrSorts[i] = static_cast<double> (ordinal);
                entries[i].rrToken = juce::String (static_cast<int> (ordinal + 1));
            }
        }
    }

    // 4. Hits.
    std::map<std::pair<int, juce::String>, int> hitIndex;
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto& e = entries[i];
        const auto s = soundIndex[e.soundKey];
        const auto key = std::make_pair (s, hitKeys[i]);

        auto it = hitIndex.find (key);
        if (it == hitIndex.end())
        {
            PlanHit hit;
            hit.sound = s;
            hit.layerToken = e.layerToken;
            hit.rrToken = e.rrToken;
            hit.rrSort = rrSorts[i];
            it = hitIndex.emplace (key, static_cast<int> (plan.hits.size())).first;
            plan.sounds[static_cast<size_t> (s)].hits.push_back (it->second);
            plan.hits.push_back (std::move (hit));
        }

        auto& slot = plan.hits[static_cast<size_t> (it->second)].mics[e.micId];
        auto& target = e.role == ChannelRole::right ? slot.rightFile : slot.file;
        if (target >= 0)
            plan.conflictingFiles.emplace_back (e.file, "same sound, layer, round robin and mic as " +
                                                            files[static_cast<size_t> (target)].relativePath);
        else
            target = e.file;
    }

    // Assign each hit a stable key (lexicographically smallest source relativePath) for LAY-03 overrides.
    for (auto& hit : plan.hits)
        for (const auto& [micId, mf] : hit.mics)
            for (const auto f : { mf.file, mf.rightFile })
                if (f >= 0)
                {
                    const auto& rel = files[static_cast<size_t> (f)].relativePath;
                    if (hit.key.isEmpty() || rel < hit.key)
                        hit.key = rel;
                }

    // 5. Mic order per sound, layers per sound.
    for (auto& sound : plan.sounds)
    {
        for (const auto& mic : mics.mics)
            for (const auto h : sound.hits)
                if (plan.hits[static_cast<size_t> (h)].mics.count (mic.id) > 0)
                {
                    sound.mics.addIfNotAlreadyThere (mic.id);
                    break;
                }

        std::map<juce::String, size_t> layerIndex;
        for (const auto h : sound.hits)
        {
            const auto& token = plan.hits[static_cast<size_t> (h)].layerToken;
            const auto key = keyOf (token, false);
            auto it = layerIndex.find (key);
            if (it == layerIndex.end())
            {
                PlanLayer layer;
                layer.token = token;
                const auto parsed = parseLayerToken (token, layerSetup);
                layer.name = token.isNotEmpty() ? token : juce::String ("L1");
                layer.sortKey = parsed.recognised ? parsed.sortKey : 1.0e9;
                layer.tokenVelocity = parsed.velocity;
                it = layerIndex.emplace (key, sound.layers.size()).first;
                sound.layers.push_back (std::move (layer));
            }
            sound.layers[it->second].hits.push_back (h);
        }

        std::stable_sort (sound.layers.begin(), sound.layers.end(),
                          [] (const PlanLayer& a, const PlanLayer& b)
                          {
                              if (! juce::exactlyEqual (a.sortKey, b.sortKey))
                                  return a.sortKey < b.sortKey;
                              return naturalLess (a.token, b.token);
                          });
        for (auto& layer : sound.layers)
            sortRoundRobins (plan, layer);
    }

    return juce::Result::ok();
}

void assignLayersByLoudness (ImportPlan& plan, const std::vector<float>& hitLoudness, const LayerSetup& layerSetup)
{
    LayerSetup forced = layerSetup;
    forced.source = LayerSource::loudness;
    applyLayerOverrides (plan, hitLoudness, forced);
}

void applyLayerOverrides (ImportPlan& plan, const std::vector<float>& hitLoudness, const LayerSetup& layerSetup)
{
    const bool haveLoudness = hitLoudness.size() == plan.hits.size();

    for (auto& sound : plan.sounds)
    {
        const auto ovIt = layerSetup.soundOverrides.find (sound.id);
        const SoundLayerOverride* ov = ovIt != layerSetup.soundOverrides.end() ? &ovIt->second : nullptr;

        // 1. User hit exclusions (LAY-03).
        if (ov != nullptr && ! ov->excludedHits.empty())
        {
            std::set<juce::String> excluded (ov->excludedHits.begin(), ov->excludedHits.end());
            for (const auto h : sound.hits)
            {
                auto& hit = plan.hits[static_cast<size_t> (h)];
                if (excluded.count (hit.key) > 0)
                {
                    hit.excluded = true;
                    hit.excludedCheck = "LAY-03";
                }
            }
            for (auto& layer : sound.layers)
                layer.hits.erase (std::remove_if (layer.hits.begin(), layer.hits.end(),
                                                  [&] (int h) { return plan.hits[static_cast<size_t> (h)].excluded; }),
                                  layer.hits.end());
            sound.layers.erase (std::remove_if (sound.layers.begin(), sound.layers.end(),
                                                [] (const PlanLayer& l) { return l.hits.empty(); }),
                                sound.layers.end());
        }

        // 2. Loudness clustering (global or per-sound source == loudness, optional draggable boundaries).
        const auto effectiveSource = (ov != nullptr && ov->source.has_value()) ? *ov->source : layerSetup.source;
        if (effectiveSource == LayerSource::loudness && haveLoudness)
        {
            std::vector<int> candidates;
            std::vector<float> values;
            for (const auto h : sound.hits)
                if (! plan.hits[static_cast<size_t> (h)].excluded)
                {
                    candidates.push_back (h);
                    values.push_back (hitLoudness[static_cast<size_t> (h)]);
                }

            const auto clusters =
                (ov != nullptr && ! ov->loudnessBoundaries.empty())
                    ? clusterByBoundaries (values, ov->loudnessBoundaries)
                    : clusterByLoudness (values, (ov != nullptr && ov->clusterCount >= 0) ? ov->clusterCount
                                                                                          : layerSetup.clusterCount);
            const auto numLayers = clusters.empty() ? 0 : *std::max_element (clusters.begin(), clusters.end()) + 1;

            sound.layers.assign (static_cast<size_t> (numLayers), PlanLayer {});
            for (int i = 0; i < numLayers; ++i)
            {
                auto& layer = sound.layers[static_cast<size_t> (i)];
                layer.name = "L" + juce::String (i + 1);
                layer.sortKey = i;
            }
            for (size_t i = 0; i < candidates.size(); ++i)
                sound.layers[static_cast<size_t> (clusters[i])].hits.push_back (candidates[i]);
            sound.layers.erase (std::remove_if (sound.layers.begin(), sound.layers.end(),
                                                [] (const PlanLayer& l) { return l.hits.empty(); }),
                                sound.layers.end());
            for (auto& layer : sound.layers)
                sortRoundRobins (plan, layer);
        }

        // 3. Explicit per-hit layer assignments (merge / split / move-hit, LAY-03).
        if (ov != nullptr && ! ov->hitLayerOverride.empty())
        {
            std::map<int, int> currentLayer;
            for (size_t l = 0; l < sound.layers.size(); ++l)
                for (const auto h : sound.layers[l].hits)
                    currentLayer[h] = static_cast<int> (l);

            std::map<int, std::vector<int>> buckets;
            for (const auto h : sound.hits)
            {
                const auto& hit = plan.hits[static_cast<size_t> (h)];
                if (hit.excluded)
                    continue;
                int target = currentLayer.count (h) > 0 ? currentLayer[h] : 0;
                if (const auto it = ov->hitLayerOverride.find (hit.key); it != ov->hitLayerOverride.end())
                    target = std::clamp (it->second, 0, library::maxLayers - 1);
                buckets[target].push_back (h);
            }

            std::vector<PlanLayer> rebuilt;
            int idx = 0;
            for (auto& [bucketIdx, hits] : buckets)
            {
                PlanLayer layer;
                layer.name = (bucketIdx < static_cast<int> (sound.layers.size()) &&
                              sound.layers[static_cast<size_t> (bucketIdx)].name.isNotEmpty())
                                 ? sound.layers[static_cast<size_t> (bucketIdx)].name
                                 : ("L" + juce::String (idx + 1));
                layer.sortKey = idx;
                layer.hits = std::move (hits);
                sortRoundRobins (plan, layer);
                rebuilt.push_back (std::move (layer));
                ++idx;
            }
            sound.layers = std::move (rebuilt);
        }

        // 4. Reorder layers by measured loudness (LAY-02/03).
        if (ov != nullptr && ov->orderByLoudness && haveLoudness && sound.layers.size() > 1)
        {
            std::vector<std::pair<float, size_t>> order;
            for (size_t l = 0; l < sound.layers.size(); ++l)
            {
                std::vector<float> vals;
                for (const auto h : sound.layers[l].hits)
                    vals.push_back (hitLoudness[static_cast<size_t> (h)]);
                order.emplace_back (medianOf (std::move (vals)), l);
            }
            std::stable_sort (order.begin(), order.end(),
                              [] (const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<PlanLayer> sorted;
            sorted.reserve (sound.layers.size());
            for (const auto& [lufs, l] : order)
                sorted.push_back (std::move (sound.layers[l]));
            sound.layers = std::move (sorted);
        }

        // 5. User layer names (LAY-03).
        if (ov != nullptr && ! ov->layerNames.empty())
            for (size_t l = 0; l < std::min (sound.layers.size(), ov->layerNames.size()); ++l)
                if (ov->layerNames[l].trim().isNotEmpty())
                    sound.layers[l].name = ov->layerNames[l].trim();
    }
}
} // namespace drumblend::importer
