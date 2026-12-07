#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <optional>
#include <regex>

// Stage 2 "Map": naming patterns (SPEC §6.5, GUI-51).
//
// A pattern is matched against the path of a file relative to the import folder, with '/' separators and without
// extension. Tokens: {sound} {mic} {layer} {rr} {category} {ignore}. A token may carry its own regular expression:
// {mic:C414|SM57|R121} or {rr:\d+}. A token that appears twice (e.g. {sound} as folder and in the name) must have the
// same value in both places. "*" matches anything within one path segment. A pattern starting with "re:" is a raw
// regular expression whose capture groups are named in order with "(?<token>...)" style markers converted for
// std::regex, e.g. "re:(?<sound>[^_]+)_(?<mic>[^_]+)".
namespace drumblend::importer
{
enum class Token
{
    sound,
    mic,
    layer,
    rr,
    category,
    ignore,
    count
};

juce::String toString (Token token);

struct ParsedName
{
    juce::String sound;
    juce::String mic;
    juce::String layer;
    juce::String rr;
    juce::String category;
};

class TokenPattern
{
public:
    TokenPattern() = default;

    static juce::Result compile (const juce::String& pattern, bool caseSensitive, TokenPattern& result);

    std::optional<ParsedName> match (const juce::String& relativeStem) const;

    bool has (Token token) const noexcept { return present[static_cast<size_t> (token)]; }
    const juce::String& getText() const noexcept { return text; }
    bool isValid() const noexcept { return valid; }

private:
    juce::String text;
    std::regex regex;
    std::vector<Token> groupTokens; // capture group i+1 -> token
    std::array<bool, static_cast<size_t> (Token::count)> present {};
    bool valid = false;
};
} // namespace drumblend::importer
