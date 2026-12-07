#include "import/MicSetup.h"

#include "library/SafeNames.h"

namespace drumblend::importer
{
namespace
{
struct Vocabulary
{
    const char* word;
    const char* id;
    const char* name;
    const char* shortName;
    library::MicKind kind;
    bool generic; // a type word ("ribbon"), not a model name ("R121")
};

const std::vector<Vocabulary>& vocabulary()
{
    using K = library::MicKind;
    static const std::vector<Vocabulary> words {
        { "cond", "cond", "Condenser", "CND", K::close, true },
        { "condenser", "cond", "Condenser", "CND", K::close, true },
        { "ribbon", "ribbon", "Ribbon", "RIB", K::close, true },
        { "rib", "ribbon", "Ribbon", "RIB", K::close, true },
        { "dynamic", "dyn", "Dynamic", "DYN", K::close, true },
        { "dyn", "dyn", "Dynamic", "DYN", K::close, true },
        { "oh", "oh", "Overheads", "OH", K::overhead, true },
        { "ovh", "oh", "Overheads", "OH", K::overhead, true },
        { "overhead", "oh", "Overheads", "OH", K::overhead, true },
        { "overheads", "oh", "Overheads", "OH", K::overhead, true },
        { "room", "room", "Room", "RM", K::room, true },
        { "amb", "room", "Room", "RM", K::room, true },
        { "ambient", "room", "Room", "RM", K::room, true },
        { "far", "far", "Far", "FAR", K::room, true },
        { "close", "close", "Close", "CLS", K::close, true },
        { "top", "top", "Top", "TOP", K::close, true },
        { "bottom", "bottom", "Bottom", "BOT", K::close, true },
        { "bot", "bottom", "Bottom", "BOT", K::close, true },
        { "in", "in", "In", "IN", K::close, true },
        { "out", "out", "Out", "OUT", K::close, true },
        { "sub", "sub", "Sub", "SUB", K::close, true },
        // Common model names: keep the model as display name.
        { "c414", "", "", "", K::close, false },
        { "414", "", "", "", K::close, false },
        { "u87", "", "", "", K::close, false },
        { "u47", "", "", "", K::close, false },
        { "km184", "", "", "", K::close, false },
        { "km84", "", "", "", K::close, false },
        { "c451", "", "", "", K::close, false },
        { "r121", "", "", "", K::close, false },
        { "m160", "", "", "", K::close, false },
        { "4038", "", "", "", K::close, false },
        { "sm57", "", "", "", K::close, false },
        { "sm7", "", "", "", K::close, false },
        { "sm7b", "", "", "", K::close, false },
        { "md421", "", "", "", K::close, false },
        { "421", "", "", "", K::close, false },
        { "d112", "", "", "", K::close, false },
        { "beta52", "", "", "", K::close, false },
        { "e602", "", "", "", K::close, false },
        { "re20", "", "", "", K::close, false },
        { "d6", "", "", "", K::close, false },
    };
    return words;
}

const Vocabulary* lookup (const juce::String& token)
{
    const auto t = token.toLowerCase().removeCharacters (" _-");
    for (const auto& v : vocabulary())
        if (t == v.word)
            return &v;
    return nullptr;
}

// "OH_L" -> {"OH", 'L'}; "RoomRight" -> {"Room", 'R'}; otherwise {"", 0}.
std::pair<juce::String, char> splitStereoSuffix (const juce::String& token)
{
    const auto lower = token.toLowerCase();
    for (const auto& [suffix, side] : std::initializer_list<std::pair<const char*, char>> { { "_left", 'L' },
                                                                                            { "-left", 'L' },
                                                                                            { " left", 'L' },
                                                                                            { "left", 'L' },
                                                                                            { "_right", 'R' },
                                                                                            { "-right", 'R' },
                                                                                            { " right", 'R' },
                                                                                            { "right", 'R' },
                                                                                            { "_l", 'L' },
                                                                                            { "-l", 'L' },
                                                                                            { " l", 'L' },
                                                                                            { "_r", 'R' },
                                                                                            { "-r", 'R' },
                                                                                            { " r", 'R' },
                                                                                            { "l", 'L' },
                                                                                            { "r", 'R' } })
    {
        const juce::String s (suffix);
        if (lower.endsWith (s) && lower.length() > s.length())
            return { token.dropLastCharacters (s.length()), side };
    }
    return { {}, 0 };
}
} // namespace

bool isKnownMicWord (const juce::String& token)
{
    if (lookup (token) != nullptr)
        return true;
    const auto [base, side] = splitStereoSuffix (token);
    return side != 0 && lookup (base) != nullptr;
}

ResolvedMic MicSetup::resolve (const juce::String& token) const
{
    for (size_t i = 0; i < mics.size(); ++i)
    {
        const auto& mic = mics[i];
        if (mic.isSplitStereo())
        {
            if (token.equalsIgnoreCase (mic.leftToken))
                return { static_cast<int> (i), ChannelRole::left };
            if (token.equalsIgnoreCase (mic.rightToken))
                return { static_cast<int> (i), ChannelRole::right };
        }
        if (mic.tokens.contains (token, true))
            return { static_cast<int> (i), ChannelRole::whole };
    }
    return {};
}

std::vector<const MicConfig*> MicSetup::includedMics() const
{
    std::vector<const MicConfig*> result;
    for (const auto& mic : mics)
        if (mic.include)
            result.push_back (&mic);
    return result;
}

const MicConfig* MicSetup::find (const juce::String& id) const
{
    for (const auto& mic : mics)
        if (mic.id == id)
            return &mic;
    return nullptr;
}

juce::Result MicSetup::validate() const
{
    const auto included = includedMics();
    if (included.empty())
        return juce::Result::fail ("At least one microphone must be included");
    if (static_cast<int> (included.size()) > library::maxMics)
        return juce::Result::fail ("At most " + juce::String (library::maxMics) +
                                   " microphones can be included; exclude or merge the others (MIC-08)");

    juce::StringArray ids, tokens;
    for (const auto& mic : mics)
    {
        if (mic.id.isEmpty() || mic.id != library::makeSafeMicId (mic.id))
            return juce::Result::fail ("Invalid mic id \"" + mic.id + "\" (use lowercase letters, digits and _)");
        if (ids.contains (mic.id))
            return juce::Result::fail ("Duplicate mic id \"" + mic.id + "\"");
        ids.add (mic.id);

        auto allTokens = mic.tokens;
        if (mic.isSplitStereo())
            allTokens.addArray (juce::StringArray { mic.leftToken, mic.rightToken });
        for (const auto& t : allTokens)
        {
            if (tokens.contains (t, true))
                return juce::Result::fail ("File token \"" + t + "\" is assigned to more than one mic");
            tokens.add (t);
        }
    }

    if (referenceMic != "auto" && find (referenceMic) == nullptr)
        return juce::Result::fail ("Reference mic \"" + referenceMic + "\" does not exist");

    return juce::Result::ok();
}

MicSetup suggestMicSetup (const std::vector<MicCandidate>& candidates)
{
    static const juce::Colour fallbackColours[] { juce::Colour (0xff4fc3f7), juce::Colour (0xffffb74d),
                                                  juce::Colour (0xfff06292), juce::Colour (0xff81c784),
                                                  juce::Colour (0xffba68c8), juce::Colour (0xff4dd0e1),
                                                  juce::Colour (0xffffd54f), juce::Colour (0xff90a4ae) };
    MicSetup setup;
    juce::StringArray usedTokens, usedIds;

    auto addMic = [&] (MicConfig mic)
    {
        if (mic.id.isEmpty())
            mic.id = library::makeSafeMicId (mic.name);
        mic.id = library::makeUnique (mic.id, usedIds);
        mic.colour = fallbackColours[setup.mics.size() % std::size (fallbackColours)];
        mic.defaultWeight = setup.mics.empty() ? 1.0f : 0.0f;
        mic.include = static_cast<int> (setup.includedMics().size()) < library::maxMics;
        setup.mics.push_back (std::move (mic));
    };

    // 1. L/R pairs from split files (MIC-04).
    for (const auto& left : candidates)
    {
        const auto [base, side] = splitStereoSuffix (left.token);
        if (side != 'L' || usedTokens.contains (left.token, true))
            continue;
        for (const auto& right : candidates)
        {
            const auto [rightBase, rightSide] = splitStereoSuffix (right.token);
            if (rightSide == 'R' && rightBase.equalsIgnoreCase (base) && ! usedTokens.contains (right.token, true))
            {
                MicConfig mic;
                const auto* known = lookup (base);
                mic.name = known != nullptr && known->generic ? juce::String (known->name) : base.trim();
                mic.shortName = known != nullptr && known->generic ? juce::String (known->shortName)
                                                                   : base.trim().substring (0, 4).toUpperCase();
                mic.id = known != nullptr && known->generic ? juce::String (known->id) : juce::String();
                mic.kind = known != nullptr ? known->kind : library::MicKind::overhead;
                mic.leftToken = left.token;
                mic.rightToken = right.token;
                usedTokens.addArray (juce::StringArray { left.token, right.token });
                addMic (std::move (mic));
                break;
            }
        }
    }

    // 2. Remaining tokens: one mic each; tokens with the same generic meaning become aliases (MIC-03).
    for (const auto& candidate : candidates)
    {
        if (usedTokens.contains (candidate.token, true))
            continue;
        usedTokens.add (candidate.token);

        const auto* known = lookup (candidate.token);
        if (known != nullptr && known->generic)
        {
            auto existing = std::find_if (setup.mics.begin(), setup.mics.end(),
                                          [known] (const MicConfig& m) { return m.id == known->id; });
            if (existing != setup.mics.end() && ! existing->isSplitStereo())
            {
                existing->tokens.add (candidate.token);
                continue;
            }
        }

        MicConfig mic;
        mic.tokens.add (candidate.token);
        if (known != nullptr && known->generic)
        {
            mic.id = known->id;
            mic.name = known->name;
            mic.shortName = known->shortName;
            mic.kind = known->kind;
        }
        else
        {
            mic.name = candidate.token;
            mic.shortName = candidate.token.removeCharacters (" _-").substring (0, 4).toUpperCase();
            mic.kind = known != nullptr ? known->kind : library::MicKind::close;
        }
        addMic (std::move (mic));
    }

    return setup;
}
} // namespace drumblend::importer
