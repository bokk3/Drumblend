#pragma once

#include <juce_core/juce_core.h>

#include <catch2/catch_tostring.hpp>

// RAII temporary folder for tests that write files.
struct TempFolder
{
    TempFolder()
        : dir (juce::File::getSpecialLocation (juce::File::tempDirectory)
                   .getChildFile ("drumblend-tests")
                   .getChildFile (juce::Uuid().toString().substring (0, 12)))
    {
        dir.createDirectory();
    }

    ~TempFolder() { dir.deleteRecursively(); }

    juce::File operator/ (const juce::String& name) const { return dir.getChildFile (name); }

    juce::File dir;
};

namespace Catch
{
template <>
struct StringMaker<juce::String>
{
    static std::string convert (const juce::String& value) { return "\"" + value.toStdString() + "\""; }
};
} // namespace Catch
