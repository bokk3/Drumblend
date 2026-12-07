#include "import/TokenPattern.h"

namespace drumblend::importer
{
namespace
{
std::optional<Token> tokenFromName (const juce::String& name)
{
    const auto n = name.trim().toLowerCase();
    if (n == "sound")
        return Token::sound;
    if (n == "mic")
        return Token::mic;
    if (n == "layer" || n == "velocity" || n == "vel")
        return Token::layer;
    if (n == "rr" || n == "take")
        return Token::rr;
    if (n == "category")
        return Token::category;
    if (n == "ignore" || n == "*")
        return Token::ignore;
    return std::nullopt;
}

juce::String escapeLiteral (juce::juce_wchar c)
{
    if (juce::String ("\\^$.|?+()[]{}").containsChar (c))
        return "\\" + juce::String::charToString (c);
    return juce::String::charToString (c);
}

// Turns capturing groups inside a user-supplied token regex into non-capturing ones, so group numbering stays ours.
juce::String neutraliseGroups (const juce::String& expression)
{
    juce::String result;
    bool escaped = false;
    for (int i = 0; i < expression.length(); ++i)
    {
        const auto c = expression[i];
        result << juce::String::charToString (c);
        if (escaped)
        {
            escaped = false;
            continue;
        }
        if (c == '\\')
            escaped = true;
        else if (c == '(' && expression[i + 1] != '?')
            result << "?:";
    }
    return result;
}

juce::String defaultExpression (Token token)
{
    switch (token)
    {
        case Token::ignore:
            return "[^/]*?";
        case Token::sound:
        case Token::mic:
        case Token::layer:
        case Token::rr:
        case Token::category:
        case Token::count:
            break;
    }
    return "[^/]+?";
}
} // namespace

juce::String toString (Token token)
{
    switch (token)
    {
        case Token::sound:
            return "sound";
        case Token::mic:
            return "mic";
        case Token::layer:
            return "layer";
        case Token::rr:
            return "rr";
        case Token::category:
            return "category";
        case Token::ignore:
        case Token::count:
            break;
    }
    return "ignore";
}

juce::Result TokenPattern::compile (const juce::String& pattern, bool caseSensitive, TokenPattern& result)
{
    result = {};
    result.text = pattern;

    juce::String expression { "^" };
    std::array<int, static_cast<size_t> (Token::count)> firstGroup {};
    firstGroup.fill (0);
    int groupCount = 0;

    if (pattern.startsWith ("re:"))
    {
        // Raw regex: named groups "(?<name>" are rewritten to plain groups and recorded in order.
        const auto raw = pattern.substring (3);
        for (int i = 0; i < raw.length(); ++i)
        {
            if (raw.substring (i).startsWith ("(?<"))
            {
                const auto close = raw.indexOfChar (i, '>');
                if (close < 0)
                    return juce::Result::fail ("Unclosed group name in regex");
                const auto name = raw.substring (i + 3, close);
                const auto token = tokenFromName (name);
                if (! token.has_value())
                    return juce::Result::fail ("Unknown token \"" + name + "\" in regex");
                expression << "(";
                result.groupTokens.push_back (*token);
                result.present[static_cast<size_t> (*token)] = true;
                i = close;
                continue;
            }
            const auto c = raw[i];
            if (c == '(' && raw[i + 1] != '?')
            {
                expression << "(?:";
                continue;
            }
            expression << juce::String::charToString (c);
        }
    }
    else
    {
        for (int i = 0; i < pattern.length(); ++i)
        {
            const auto c = pattern[i];
            if (c == '*')
            {
                expression << "[^/]*?";
                continue;
            }
            if (c != '{')
            {
                expression << escapeLiteral (c);
                continue;
            }

            const auto close = pattern.indexOfChar (i, '}');
            if (close < 0)
                return juce::Result::fail ("Missing '}' after position " + juce::String (i + 1));

            const auto body = pattern.substring (i + 1, close);
            const auto name = body.upToFirstOccurrenceOf (":", false, false);
            const auto token = tokenFromName (name);
            if (! token.has_value())
                return juce::Result::fail ("Unknown token {" + name + "}");

            const auto custom =
                body.containsChar (':') ? body.fromFirstOccurrenceOf (":", false, false) : juce::String();
            const auto tokenIndex = static_cast<size_t> (*token);

            if (*token == Token::ignore)
                expression << "(?:" << (custom.isNotEmpty() ? neutraliseGroups (custom) : defaultExpression (*token))
                           << ")";
            else if (firstGroup[tokenIndex] > 0)
                expression << "\\" << juce::String (firstGroup[tokenIndex]); // repeated token: same value
            else
            {
                expression << "(" << (custom.isNotEmpty() ? neutraliseGroups (custom) : defaultExpression (*token))
                           << ")";
                firstGroup[tokenIndex] = ++groupCount;
                result.groupTokens.push_back (*token);
            }

            result.present[tokenIndex] = true;
            i = close;
        }
    }

    expression << "$";

    if (! result.has (Token::sound))
        return juce::Result::fail ("The pattern needs a {sound} token");
    if (! result.has (Token::mic))
        return juce::Result::fail ("The pattern needs a {mic} token");

    try
    {
        auto flags = std::regex::ECMAScript | std::regex::optimize;
        if (! caseSensitive)
            flags |= std::regex::icase;
        result.regex = std::regex (expression.toStdString(), flags);
    }
    catch (const std::regex_error& e)
    {
        return juce::Result::fail ("Invalid pattern: " + juce::String (e.what()));
    }

    result.valid = true;
    return juce::Result::ok();
}

std::optional<ParsedName> TokenPattern::match (const juce::String& relativeStem) const
{
    if (! valid)
        return std::nullopt;

    const auto subject = relativeStem.toStdString();
    std::smatch m;
    if (! std::regex_match (subject, m, regex))
        return std::nullopt;

    ParsedName parsed;
    for (size_t i = 0; i < groupTokens.size() && i + 1 < m.size(); ++i)
    {
        const auto value = juce::String::fromUTF8 (m[i + 1].str().c_str()).trim();
        switch (groupTokens[i])
        {
            case Token::sound:
                parsed.sound = value;
                break;
            case Token::mic:
                parsed.mic = value;
                break;
            case Token::layer:
                parsed.layer = value;
                break;
            case Token::rr:
                parsed.rr = value;
                break;
            case Token::category:
                parsed.category = value;
                break;
            case Token::ignore:
            case Token::count:
                break;
        }
    }

    if (parsed.sound.isEmpty() || parsed.mic.isEmpty())
        return std::nullopt;
    return parsed;
}
} // namespace drumblend::importer
