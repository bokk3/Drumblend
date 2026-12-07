#pragma once

#include "import/ImportTypes.h"
#include "library/LibraryModel.h"

// Import report (SPEC IMP-09): every check, every fix and the resulting calibration, for the user to audit.
namespace drumblend::importer
{
struct ReportSummary
{
    juce::String libraryName;
    juce::String sourceFolder;
    juce::String pattern;
    juce::String outputMode;
    int filesFound = 0;
    int filesMapped = 0;
    int soundsAnalysed = 0;
    int soundsReused = 0;
    int hitsExcluded = 0;
    bool written = false;
    juce::String error;
};

juce::String renderHtmlReport (const ReportSummary& summary, const std::vector<Issue>& issues,
                               const library::LibraryDefinition& library,
                               const std::vector<library::SoundDefinition>& sounds);

juce::String renderCsvReport (const std::vector<Issue>& issues);
} // namespace drumblend::importer
