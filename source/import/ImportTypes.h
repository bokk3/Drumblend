#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <vector>

namespace drumblend::importer
{
enum class Severity
{
    warning,
    error
};

juce::String toString (Severity severity);

// One finding of an import check (SPEC §6.8). Unresolved errors block writing (IMP-08).
struct Issue
{
    juce::String check; // "QA-02"
    Severity severity = Severity::warning;
    juce::String sound; // source sound name ("" = library-wide)
    int layer = -1;
    int rr = -1;
    juce::String mic;
    juce::String file;        // source path relative to the import folder
    juce::String message;     // specific details
    juce::String recommended; // recommended action for this instance
    juce::String action;      // applied action ("" = unresolved)
    juce::String by;          // "auto" | "profile" | "user"

    bool isBlocking() const noexcept { return severity == Severity::error && action.isEmpty(); }
};

// Catalogue entry with plain-language texts for musicians (GUI-59).
struct CheckInfo
{
    juce::String id;
    juce::String title;
    juce::String explanation;
    Severity severity;
    juce::StringArray actions; // first = recommended by default
};

const std::vector<CheckInfo>& allChecks();
const CheckInfo* findCheck (const juce::String& id);
juce::String describeAction (const juce::String& action);

struct AudioHeader
{
    bool readable = false;
    juce::String error;
    juce::String format;
    double sampleRate = 0.0;
    int channels = 0;
    int bitsPerSample = 0;
    bool isFloat = false;
    juce::int64 length = 0;
};

struct SourceFile
{
    juce::File file;
    juce::String relativePath; // '/' separators, with extension
    juce::String relativeStem; // '/' separators, without extension
    juce::int64 size = 0;
    juce::int64 mtime = 0;
    AudioHeader header;
};

struct Progress
{
    juce::String stage;
    int done = 0;
    int total = 0;
};

using ProgressCallback = std::function<void (const Progress&)>;
} // namespace drumblend::importer
