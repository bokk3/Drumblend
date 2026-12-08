#include "import/PatternDetector.h"

#include "import/LayerSetup.h"
#include "import/MicSetup.h"
#include "import/TokenPattern.h"

#include <map>
#include <optional>
#include <set>

namespace drumblend::importer
{
namespace
{
enum class Kind
{
    other,
    mic,
    layerWord,
    layerNumber, // prefixed: v01, vel100, layer2
    rrNumber,    // prefixed: rr01, take3
    plainNumber  // 1, 02 ...
};

struct Column
{
    Kind kind = Kind::other;
    juce::StringArray values; // distinct, in first-seen order
    juce::String prefix;      // literal prefix for prefixed numbers
};

juce::String escapeRegex (const juce::String& s)
{
    juce::String result;
    for (auto c : s)
    {
        if (juce::String ("\\^$.|?*+()[]{}").containsChar (c))
            result << "\\";
        result << juce::String::charToString (c);
    }
    return result;
}

juce::String escapeLiteral (const juce::String& s)
{
    // Literals in token patterns: '{', '}' and '*' are special.
    juce::String result;
    for (auto c : s)
        result << (c == '*' ? juce::String ("[*]") : juce::String::charToString (c));
    return result;
}

std::optional<std::pair<juce::String, juce::String>> splitPrefixNumber (const juce::String& value)
{
    int i = value.length();
    while (i > 0 && juce::CharacterFunctions::isDigit (value[i - 1]))
        --i;
    if (i == value.length() || value.length() - i > 4)
        return std::nullopt;
    const auto prefix = value.substring (0, i);
    if (! prefix.containsOnly ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"))
        return std::nullopt;
    return std::make_pair (prefix, value.substring (i));
}

Column classify (const std::vector<juce::String>& values)
{
    Column column;
    std::map<juce::String, int> counts;
    for (const auto& v : values)
    {
        if (! column.values.contains (v))
            column.values.add (v);
        ++counts[v.toLowerCase()];
    }

    const LayerSetup layerSetup;
    const auto distinct = column.values.size();

    // Prefixed or plain numbers.
    std::set<juce::String> prefixes;
    bool allNumeric = true;
    for (const auto& v : column.values)
    {
        if (const auto split = splitPrefixNumber (v))
            prefixes.insert (split->first.toLowerCase());
        else
            allNumeric = false;
    }
    if (allNumeric && prefixes.size() == 1)
    {
        static const juce::StringArray layerPrefixes { "v", "vel", "velocity", "l", "layer", "dyn", "lvl", "level" };
        static const juce::StringArray rrPrefixes { "rr", "r", "take", "tk", "t", "alt", "var", "x", "hit", "h" };
        const auto prefix = *prefixes.begin();
        column.prefix = splitPrefixNumber (column.values[0])->first;
        if (prefix.isEmpty())
            column.kind = Kind::plainNumber;
        else if (layerPrefixes.contains (prefix))
            column.kind = Kind::layerNumber;
        else if (rrPrefixes.contains (prefix))
            column.kind = Kind::rrNumber;
        return column;
    }

    if (distinct >= 2 && std::all_of (column.values.begin(), column.values.end(),
                                      [&] (const juce::String& v) { return isDynamicWord (v, layerSetup); }))
    {
        column.kind = Kind::layerWord;
        return column;
    }

    if (distinct >= 1 && distinct <= 8)
    {
        int known = 0;
        int minCount = std::numeric_limits<int>::max(), maxCount = 0;
        for (const auto& [value, count] : counts)
        {
            known += isKnownMicWord (value) ? 1 : 0;
            minCount = std::min (minCount, count);
            maxCount = std::max (maxCount, count);
        }
        const bool balanced = distinct >= 2 && maxCount <= minCount * 3 / 2 + 1;
        if (known * 2 >= distinct || balanced)
            column.kind = Kind::mic;
    }
    return column;
}

juce::String tokenText (const juce::String& token, const Column& column)
{
    switch (column.kind)
    {
        case Kind::mic:
        case Kind::layerWord:
        {
            juce::StringArray alternatives;
            for (const auto& v : column.values)
                alternatives.add (escapeRegex (v));
            // Longest first so "OH_L" wins over "OH".
            std::sort (alternatives.begin(), alternatives.end(),
                       [] (const juce::String& a, const juce::String& b) { return a.length() > b.length(); });
            return "{" + token + ":" + alternatives.joinIntoString ("|") + "}";
        }
        case Kind::layerNumber:
        case Kind::rrNumber:
            return escapeLiteral (column.prefix) + "{" + token + ":\\d+}";
        case Kind::plainNumber:
            return "{" + token + ":\\d+}";
        case Kind::other:
            break;
    }
    return "{" + token + "}";
}

// Splits on a (possibly multi-character) delimiter; trims and drops empty fields.
juce::StringArray splitBy (const juce::String& text, const juce::String& delimiter)
{
    juce::StringArray result;
    int start = 0;
    for (;;)
    {
        const auto next = text.indexOf (start, delimiter);
        const auto field = text.substring (start, next < 0 ? text.length() : next).trim();
        if (field.isNotEmpty())
            result.add (field);
        if (next < 0)
            break;
        start = next + delimiter.length();
    }
    return result;
}

struct Candidate
{
    juce::String pattern;
    juce::String description;
};

// Builds one proposal for a given file-name delimiter, using files that have the most common folder depth.
std::optional<Candidate> buildCandidate (const std::vector<juce::String>& stems, const juce::String& delimiter)
{
    std::map<int, int> depthCounts;
    for (const auto& s : stems)
        ++depthCounts[juce::StringArray::fromTokens (s, "/", "").size()];
    const auto depth = std::max_element (depthCounts.begin(), depthCounts.end(),
                                         [] (const auto& a, const auto& b) { return a.second < b.second; })
                           ->first;

    std::vector<juce::StringArray> folders;
    std::vector<juce::StringArray> fields;
    for (const auto& s : stems)
    {
        auto parts = juce::StringArray::fromTokens (s, "/", "");
        if (parts.size() != depth)
            continue;
        const auto name = parts[parts.size() - 1];
        parts.remove (parts.size() - 1);
        folders.push_back (parts);

        fields.push_back (splitBy (name, delimiter));
    }
    if (fields.empty())
        return std::nullopt;

    // Classify with the names of the most common shape only: a few stray files (a talkback take, a renamed hit) must
    // not change the proposal; verification counts them as unmatched.
    std::map<int, int> sizeCounts;
    for (const auto& f : fields)
        ++sizeCounts[f.size()];
    const auto usual = std::max_element (sizeCounts.begin(), sizeCounts.end(),
                                         [] (const auto& a, const auto& b) { return a.second < b.second; })
                           ->first;
    {
        std::vector<juce::StringArray> keptFolders, keptFields;
        for (size_t i = 0; i < fields.size(); ++i)
            if (fields[i].size() == usual)
            {
                keptFolders.push_back (folders[i]);
                keptFields.push_back (fields[i]);
            }
        folders = std::move (keptFolders);
        fields = std::move (keptFields);
    }
    const auto minFields = usual;

    // Classify file-name columns from the right.
    std::vector<std::pair<int, Column>> nameColumns; // (offset from right, column)
    bool haveMic = false, haveLayer = false, haveRr = false;
    for (int offset = 1; offset <= std::min (3, minFields); ++offset)
    {
        std::vector<juce::String> values;
        for (const auto& f : fields)
            values.push_back (f[f.size() - offset]);
        auto column = classify (values);

        auto claim = [&] (bool& flag)
        {
            if (flag)
                column.kind = Kind::other;
            flag = true;
        };
        switch (column.kind)
        {
            case Kind::mic:
                claim (haveMic);
                break;
            case Kind::layerWord:
            case Kind::layerNumber:
                claim (haveLayer);
                break;
            case Kind::rrNumber:
                claim (haveRr);
                break;
            case Kind::plainNumber:
            case Kind::other:
                break;
        }
        if (column.kind == Kind::other)
            break;
        nameColumns.emplace_back (offset, column);
    }

    // Plain numbers: the right-most one is the round robin unless an rr already exists; the next one is the layer.
    for (auto& [offset, column] : nameColumns)
        if (column.kind == Kind::plainNumber)
        {
            if (! haveRr)
            {
                column.kind = Kind::rrNumber;
                haveRr = true;
            }
            else if (! haveLayer)
            {
                column.kind = Kind::layerNumber;
                haveLayer = true;
            }
        }

    // Folder columns from the right (mic or layer folders), the rest becomes sound/category/ignore.
    const auto numFolders = depth - 1;
    std::vector<juce::String> folderTokens (static_cast<size_t> (numFolders));
    for (int offset = 1; offset <= numFolders; ++offset)
    {
        std::vector<juce::String> values;
        for (const auto& f : folders)
            values.push_back (f[f.size() - offset]);
        const auto column = classify (values);
        auto& slot = folderTokens[static_cast<size_t> (numFolders - offset)];
        if (column.kind == Kind::mic && ! haveMic)
        {
            slot = tokenText ("mic", column);
            haveMic = true;
        }
        else if ((column.kind == Kind::layerWord || column.kind == Kind::layerNumber) && ! haveLayer)
        {
            slot = tokenText ("layer", column);
            haveLayer = true;
        }
    }
    if (! haveMic)
        return std::nullopt;

    const bool soundInName = minFields > static_cast<int> (nameColumns.size());
    bool soundAssigned = soundInName;
    bool categoryAssigned = false;
    for (int i = numFolders - 1; i >= 0; --i)
    {
        auto& slot = folderTokens[static_cast<size_t> (i)];
        if (slot.isNotEmpty())
            continue;
        if (! soundAssigned)
        {
            slot = "{sound}";
            soundAssigned = true;
        }
        else if (i == 0 && ! categoryAssigned)
        {
            slot = "{category}";
            categoryAssigned = true;
        }
        else
            slot = "{ignore}";
    }
    if (! soundAssigned)
        return std::nullopt;

    // File name: [sound fields] + classified columns in left-to-right order.
    juce::StringArray nameParts;
    if (soundInName)
        nameParts.add ("{sound}");
    for (auto it = nameColumns.rbegin(); it != nameColumns.rend(); ++it)
    {
        const auto& column = it->second;
        const auto token = column.kind == Kind::mic ? "mic" : (column.kind == Kind::rrNumber ? "rr" : "layer");
        nameParts.add (tokenText (token, column));
    }

    juce::StringArray all (folderTokens.data(), static_cast<int> (folderTokens.size()));
    all.add (nameParts.joinIntoString (escapeLiteral (delimiter)));

    Candidate candidate;
    candidate.pattern = all.joinIntoString ("/");

    juce::StringArray description;
    description.add ("names split by \"" + delimiter + "\"");
    if (! haveLayer)
        description.add ("no layer in the names (use loudness clustering)");
    if (! haveRr)
        description.add ("round robins numbered by file order");
    candidate.description = description.joinIntoString ("; ");
    return candidate;
}
} // namespace

std::vector<PatternProposal> detectPatterns (const std::vector<juce::String>& relativeStems, int maxProposals)
{
    std::vector<PatternProposal> proposals;
    if (relativeStems.empty())
        return proposals;

    for (const auto* delimiter : { "__", "_", "-", " ", "." })
    {
        int filesWithDelimiter = 0;
        for (const auto& s : relativeStems)
            filesWithDelimiter += s.fromLastOccurrenceOf ("/", false, false).contains (delimiter) ? 1 : 0;
        if (filesWithDelimiter * 10 < static_cast<int> (relativeStems.size()) * 8)
            continue;

        const auto candidate = buildCandidate (relativeStems, delimiter);
        if (! candidate.has_value())
            continue;

        TokenPattern pattern;
        if (TokenPattern::compile (candidate->pattern, false, pattern).failed())
            continue;

        // Verify: share of matched files and completeness of hit groups (every group has every mic).
        std::map<juce::String, std::set<juce::String>> groups;
        std::set<juce::String> mics;
        int matched = 0;
        for (const auto& s : relativeStems)
            if (const auto parsed = pattern.match (s))
            {
                ++matched;
                const auto key = parsed->sound.toLowerCase() + "|" + parsed->layer + "|" + parsed->rr;
                groups[key].insert (parsed->mic.toLowerCase());
                mics.insert (parsed->mic.toLowerCase());
            }
        if (matched == 0)
            continue;

        int complete = 0;
        for (const auto& [key, groupMics] : groups)
            complete += groupMics.size() == mics.size() ? 1 : 0;

        const auto matchRatio = static_cast<float> (matched) / static_cast<float> (relativeStems.size());
        const auto completeness = static_cast<float> (complete) / static_cast<float> (groups.size());

        PatternProposal proposal;
        proposal.pattern = candidate->pattern;
        proposal.matchedFiles = matched;
        proposal.confidence = matchRatio * (0.5f + 0.5f * completeness);
        proposal.description = candidate->description;

        const bool duplicate = std::any_of (proposals.begin(), proposals.end(),
                                            [&] (const PatternProposal& p) { return p.pattern == proposal.pattern; });
        if (! duplicate)
            proposals.push_back (std::move (proposal));
    }

    std::stable_sort (proposals.begin(), proposals.end(),
                      [] (const PatternProposal& a, const PatternProposal& b) { return a.confidence > b.confidence; });
    if (static_cast<int> (proposals.size()) > maxProposals)
        proposals.resize (static_cast<size_t> (maxProposals));
    return proposals;
}
} // namespace drumblend::importer
