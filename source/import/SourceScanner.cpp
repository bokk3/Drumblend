#include "import/SourceScanner.h"

#include "library/LibraryModel.h"

namespace drumblend::importer
{
void registerImportFormats (juce::AudioFormatManager& manager)
{
    manager.registerFormat (new juce::WavAudioFormat(), true);
    manager.registerFormat (new juce::AiffAudioFormat(), false);
    manager.registerFormat (new juce::FlacAudioFormat(), false);
}

namespace
{
// A damaged header can claim far more audio than the file contains; decoding it would allocate for the claim.
// Uncompressed formats hold exactly their frames; FLAC never compresses real recordings 50:1.
bool claimsMoreThanItHolds (const AudioHeader& header, juce::int64 fileSize)
{
    const auto bytes = static_cast<double> (header.length) * header.channels * std::max (8, header.bitsPerSample) / 8.0;
    const auto ratio = header.format.containsIgnoreCase ("flac") ? 50.0 : 1.0;
    return bytes > static_cast<double> (fileSize) * ratio + 4096.0;
}
} // namespace

AudioHeader readHeader (juce::AudioFormatManager& manager, const juce::File& file)
{
    AudioHeader header;

    if (file.getSize() == 0)
    {
        header.error = "file is empty";
        return header;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (manager.createReaderFor (file));
    if (reader == nullptr)
    {
        header.error = "not a readable WAV, AIFF or FLAC file";
        return header;
    }

    header.format = reader->getFormatName();
    header.sampleRate = reader->sampleRate;
    header.channels = static_cast<int> (reader->numChannels);
    header.bitsPerSample = static_cast<int> (reader->bitsPerSample);
    header.isFloat = reader->usesFloatingPointData;
    header.length = reader->lengthInSamples;

    if (header.sampleRate < 8000.0 || header.sampleRate > 384000.0)
        header.error = "unsupported sample rate " + juce::String (header.sampleRate);
    else if (header.channels < 1 || header.channels > library::maxChannelsPerMic)
        header.error = juce::String (header.channels) + " channels (only mono and stereo are supported)";
    else if (header.length <= 0)
        header.error = "contains no audio";
    else if (static_cast<double> (header.length) > maxImportFileSeconds * header.sampleRate)
        header.error = "longer than 20 minutes";
    else if (claimsMoreThanItHolds (header, file.getSize()))
        header.error = "the header claims more audio than the file holds (damaged file)"; // T-IMP-9: no huge allocation
    else
        header.readable = true;

    return header;
}

ScanResult scanFolder (const juce::File& folder, std::atomic<bool>* cancel)
{
    static const juce::StringArray supported { ".wav", ".wave", ".aif", ".aiff", ".flac" };
    static const juce::StringArray lossy { ".mp3", ".ogg", ".m4a", ".aac", ".wma", ".opus", ".caf" };

    ScanResult result;
    if (! folder.isDirectory())
        return result;

    for (const auto& entry : juce::RangedDirectoryIterator (folder, true, "*", juce::File::findFiles))
    {
        if (cancel != nullptr && cancel->load())
            break;

        const auto file = entry.getFile();
        const auto name = file.getFileName();
        if (name.startsWithChar ('.')) // hidden files, macOS "._" resource forks, .DS_Store
            continue;

        const auto extension = file.getFileExtension().toLowerCase();
        const bool isSupported = supported.contains (extension);
        if (! isSupported && ! lossy.contains (extension))
            continue;

        SourceFile source;
        source.file = file;
        source.relativePath = file.getRelativePathFrom (folder).replaceCharacter ('\\', '/');
        source.relativeStem = source.relativePath.upToLastOccurrenceOf (".", false, false);
        source.size = entry.getFileSize();
        source.mtime = entry.getModificationTime().toMilliseconds();

        if (isSupported)
            result.audioFiles.push_back (std::move (source));
        else
        {
            source.header.error = "lossy format " + extension + " is not supported (use WAV, AIFF or FLAC)";
            result.unsupported.push_back (std::move (source));
        }
    }

    auto byPath = [] (const SourceFile& a, const SourceFile& b) { return a.relativePath < b.relativePath; };
    std::sort (result.audioFiles.begin(), result.audioFiles.end(), byPath);
    std::sort (result.unsupported.begin(), result.unsupported.end(), byPath);
    return result;
}
} // namespace drumblend::importer
