#include "library/SafeNames.h"

namespace drumblend::library
{
juce::String makeSafeId (const juce::String& text, int maxLength)
{
    juce::String result;
    bool lastWasUnderscore = false;

    for (auto c : text.trim())
    {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
        if (keep)
        {
            result << juce::String::charToString (c);
            lastWasUnderscore = false;
        }
        else if (! lastWasUnderscore)
        {
            result << "_";
            lastWasUnderscore = true;
        }
    }

    result = result.trimCharactersAtStart ("_-").trimCharactersAtEnd ("_-").substring (0, maxLength);
    result = result.trimCharactersAtEnd ("_-");
    return result.isEmpty() ? juce::String ("sound") : result;
}

juce::String makeSafeMicId (const juce::String& text)
{
    auto id = makeSafeId (text, 16).toLowerCase().replaceCharacter ('-', '_');
    return id == "sound" ? juce::String ("mic") : id;
}

juce::String makeUnique (const juce::String& candidate, juce::StringArray& taken)
{
    auto result = candidate;
    for (int suffix = 2; taken.contains (result, true); ++suffix)
        result = candidate + "_" + juce::String (suffix);
    taken.add (result);
    return result;
}

juce::String portabilityProblem (const juce::String& relativePath)
{
    if (relativePath.length() > 200)
        return "path is longer than 200 characters";

    static const juce::StringArray reserved { "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4",
                                              "COM5", "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3",
                                              "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9" };

    for (const auto& part : juce::StringArray::fromTokens (relativePath, "/", ""))
    {
        if (part.endsWithChar ('.') || part.endsWithChar (' '))
            return "\"" + part + "\" ends with a dot or space (not allowed on Windows)";

        if (reserved.contains (part.upToFirstOccurrenceOf (".", false, false), true))
            return "\"" + part + "\" is a reserved name on Windows";

        for (auto c : part)
        {
            if (c < 32 || juce::String ("<>:\"\\|?*").containsChar (c))
                return "\"" + part + "\" contains a character that is not allowed on Windows or macOS";
            if (c > 126)
                return "\"" + part + "\" contains non-ASCII characters";
        }
    }
    return {};
}
} // namespace drumblend::library
