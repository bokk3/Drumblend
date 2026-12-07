#pragma once

#include "import/ImportTypes.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>

// Stage 1 "Source": recursive scan, headers only (SPEC IMP-06, IMP-07).
namespace drumblend::importer
{
// Registers exactly the formats the import supports: WAV, AIFF, FLAC (never platform codecs such as CoreAudio).
void registerImportFormats (juce::AudioFormatManager& manager);

// Reads the header and applies sanity limits so corrupt files cannot cause huge allocations later.
AudioHeader readHeader (juce::AudioFormatManager& manager, const juce::File& file);

struct ScanResult
{
    std::vector<SourceFile> audioFiles;  // supported extension, sorted by relative path
    std::vector<SourceFile> unsupported; // audio-like files we do not import (reason in header.error)
};

ScanResult scanFolder (const juce::File& folder, std::atomic<bool>* cancel = nullptr);

inline constexpr double maxImportFileSeconds = 20.0 * 60.0;
} // namespace drumblend::importer
