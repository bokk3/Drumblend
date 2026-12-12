#include "import/LibraryWriter.h"

#include "dsp/OfflineResampler.h"
#include "import/HitAnalyzer.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"
#include "library/SafeNames.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_cryptography/juce_cryptography.h>

#include <mutex>
#include <set>

namespace drumblend::importer
{
namespace
{
const juce::String completeMarker { ".import-complete" };

juce::String toPortablePath (const juce::File& file)
{
    return file.getFullPathName().replaceCharacter ('\\', '/');
}

juce::String twoDigits (int oneBased)
{
    return juce::String (oneBased).paddedLeft ('0', 2);
}

juce::String consolidatedName (const library::SoundDefinition& sound, const juce::String& micId, int layer, int rr)
{
    return sound.id + "__" + micId + "__v" + twoDigits (layer + 1) + "__rr" + twoDigits (rr + 1) + ".wav";
}

juce::String soundFolder (const library::SoundDefinition& sound)
{
    return "Sounds/" + library::makeSafeId (sound.category.isNotEmpty() ? sound.category : "Other") + "/" + sound.id;
}

library::FileFingerprint fingerprintOf (const juce::File& file)
{
    return { file.getSize(), file.getLastModificationTime().toMilliseconds(), juce::SHA256 (file).toHexString() };
}

juce::Result writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate, bool asFloat)
{
    if (file.getParentDirectory().createDirectory().failed())
        return juce::Result::fail ("Cannot create " + file.getParentDirectory().getFullPathName());
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        return juce::Result::fail ("Cannot write " + file.getFullPathName());

    const auto options = juce::AudioFormatWriterOptions {}
                             .withSampleRate (sampleRate)
                             .withNumChannels (audio.getNumChannels())
                             .withBitsPerSample (asFloat ? 32 : 24)
                             .withSampleFormat (asFloat ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                        : juce::AudioFormatWriterOptions::SampleFormat::integral);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, options);
    if (writer == nullptr)
        return juce::Result::fail ("Cannot create a WAV writer for " + file.getFullPathName());
    if (! writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
        return juce::Result::fail ("Write failed for " + file.getFullPathName());
    return juce::Result::ok();
}

juce::AudioBuffer<float> convertChannels (const juce::AudioBuffer<float>& audio, int targetChannels)
{
    if (audio.getNumChannels() == targetChannels)
        return audio;

    juce::AudioBuffer<float> result (targetChannels, audio.getNumSamples());
    if (targetChannels == 1)
    {
        // Stereo -> mono: average (identical channels stay bit-exact).
        result.clear();
        result.addFrom (0, 0, audio, 0, 0, audio.getNumSamples(), 0.5f);
        result.addFrom (0, 0, audio, 1, 0, audio.getNumSamples(), 0.5f);
        bool identical = true;
        for (int i = 0; i < audio.getNumSamples() && identical; ++i)
            identical = juce::exactlyEqual (audio.getSample (0, i), audio.getSample (1, i));
        if (identical)
            result.copyFrom (0, 0, audio, 0, 0, audio.getNumSamples());
    }
    else
    {
        result.copyFrom (0, 0, audio, 0, 0, audio.getNumSamples());
        result.copyFrom (1, 0, audio, 0, 0, audio.getNumSamples());
    }
    return result;
}

struct LockName
{
    static juce::String forRoot (const juce::File& root)
    {
        return "DrumBlendImport_" +
               juce::String::toHexString (root.getFullPathName().toLowerCase().hashCode64()).removeCharacters ("-");
    }
};

class Consolidator
{
public:
    Consolidator (const WriteRequest& r, const juce::File& tempRoot, double libraryRate, juce::String refMic)
        : request (r)
        , root (tempRoot)
        , targetRate (r.targetSampleRate > 0.0 ? r.targetSampleRate : libraryRate)
        , referenceMic (std::move (refMic))
    {
        registerImportFormats (formats);
        for (size_t i = 0; i < request.files->size(); ++i)
            byPath[(*request.files)[i].relativePath] = static_cast<int> (i);
    }

    juce::Result consolidate (library::SoundDefinition& sound, int& filesWritten)
    {
        const auto folder = soundFolder (sound);
        double soundRatio = 0.0;

        for (size_t l = 0; l < sound.layers.size(); ++l)
            for (size_t r = 0; r < sound.layers[l].rr.size(); ++r)
            {
                auto& hit = sound.layers[l].rr[r];
                std::map<juce::String, juce::AudioBuffer<float>> converted;
                std::map<juce::String, double> micRatios;
                bool anyFloat = false;
                double hitRatio = 1.0;
                bool haveRefRatio = false;

                for (const auto& [micId, path] : hit.files)
                {
                    MicFiles micFiles;
                    micFiles.file = indexOf (path);
                    if (const auto right = hit.rightFiles.find (micId); right != hit.rightFiles.end())
                        micFiles.rightFile = indexOf (right->second);

                    juce::AudioBuffer<float> audio;
                    double rate = 0.0;
                    if (auto loaded = loadMicAudio (micFiles, *request.files, formats, audio, rate); loaded.failed())
                        return loaded;

                    anyFloat = anyFloat || (*request.files)[static_cast<size_t> (micFiles.file)].header.isFloat;
                    const auto channels =
                        request.micChannels.count (micId) > 0 ? request.micChannels.at (micId) : audio.getNumChannels();
                    audio = convertChannels (audio, channels);
                    if (std::abs (rate - targetRate) > 0.5)
                        audio = dsp::resample (audio, rate, targetRate);
                    const auto ratio = targetRate / rate;
                    micRatios[micId] = ratio;
                    if (! haveRefRatio || micId == referenceMic)
                    {
                        hitRatio = ratio;
                        haveRefRatio = (micId == referenceMic);
                    }
                    converted[micId] = std::move (audio);
                }

                // Scale hit-level sample metadata by the reference mic's ratio; per-mic offsets use that mic's ratio.
                auto scale = [hitRatio] (double value) { return value * hitRatio; };
                const auto trim = static_cast<int> (std::llround (scale (static_cast<double> (hit.startTrim))));
                int length = 0;
                for (const auto& [micId, audio] : converted)
                    length = std::max (length, audio.getNumSamples() - trim);

                for (auto& [micId, audio] : converted)
                {
                    // Apply the pre-roll trim (QA-08) and pad to the group length (QA-01).
                    juce::AudioBuffer<float> out (audio.getNumChannels(), std::max (1, length));
                    out.clear();
                    const auto available = std::max (0, audio.getNumSamples() - trim);
                    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                        out.copyFrom (ch, 0, audio, ch, trim, available);

                    const auto relative =
                        folder + "/" + consolidatedName (sound, micId, static_cast<int> (l), static_cast<int> (r));
                    const auto file = root.getChildFile (relative);
                    if (auto written = writeWav (file, out, targetRate, anyFloat); written.failed())
                        return written;

                    hit.fingerprints[relative] = fingerprintOf (file);
                    hit.files[micId] = relative;
                    ++filesWritten;
                    if (request.testCrashAfterFiles >= 0 && filesWritten >= request.testCrashAfterFiles)
                        return juce::Result::fail ("simulated crash");
                    if (request.cancel != nullptr && request.cancel->load())
                        return juce::Result::fail ("cancelled");
                }
                hit.rightFiles.clear();

                hit.onsetSample =
                    std::max<juce::int64> (0, std::llround (scale (static_cast<double> (hit.onsetSample))) - trim);
                hit.lengthSamples = length;
                hit.endFadeSamples = std::llround (scale (static_cast<double> (hit.endFadeSamples)));
                hit.startTrim = 0;
                for (auto& [micId, correction] : hit.corrections)
                {
                    const auto ratio = micRatios.count (micId) > 0 ? micRatios.at (micId) : hitRatio;
                    correction.startOffset *= ratio;
                }
                soundRatio = hitRatio;
            }

        if (soundRatio > 0.0 && std::abs (soundRatio - 1.0) > 1.0e-9)
            for (auto& [micId, calibration] : sound.calibration)
                calibration.alignSamples *= soundRatio;

        return juce::Result::ok();
    }

    double getTargetRate() const noexcept { return targetRate; }

private:
    int indexOf (const juce::String& relativePath) const
    {
        const auto it = byPath.find (relativePath);
        return it != byPath.end() ? it->second : -1;
    }

    const WriteRequest& request;
    juce::File root;
    double targetRate;
    juce::String referenceMic;
    juce::AudioFormatManager formats;
    std::map<juce::String, int> byPath;
};

juce::int64 estimateBytes (const std::vector<library::SoundDefinition>& sounds, const WriteRequest& request)
{
    juce::int64 bytes = 1024 * 1024;
    if (request.mode != OutputMode::consolidate || request.files == nullptr)
        return bytes;
    std::map<juce::String, juce::int64> sizes;
    for (const auto& f : *request.files)
        sizes[f.relativePath] = f.size;
    for (const auto& sound : sounds)
        for (const auto& layer : sound.layers)
            for (const auto& hit : layer.rr)
                for (const auto& [micId, path] : hit.files)
                    bytes += sizes.count (path) > 0 ? sizes[path] * 2 : 0; // generous: rate/bit-depth changes
    return bytes;
}
} // namespace

juce::String soundManifestPath (const library::SoundDefinition& sound)
{
    return soundFolder (sound) + "/sound.json";
}

juce::Result recoverInterruptedWrite (const juce::File& libraryRoot)
{
    const auto parent = libraryRoot.getParentDirectory();
    if (! parent.isDirectory())
        return juce::Result::ok();

    const auto prefixImporting = "." + libraryRoot.getFileName() + ".importing-";
    const auto prefixOld = "." + libraryRoot.getFileName() + ".old-";

    juce::Array<juce::File> importing, old;
    for (const auto& dir : parent.findChildFiles (juce::File::findDirectories, false, "*"))
    {
        if (dir.getFileName().startsWith (prefixImporting))
            importing.add (dir);
        else if (dir.getFileName().startsWith (prefixOld))
            old.add (dir);
    }

    if (! libraryRoot.exists())
    {
        // Crash between the two renames: prefer a complete new version, else the previous one.
        for (const auto& dir : importing)
            if (dir.getChildFile (completeMarker).existsAsFile() && dir.moveFileTo (libraryRoot))
                break;
        if (! libraryRoot.exists())
            for (const auto& dir : old)
                if (dir.moveFileTo (libraryRoot))
                    break;
    }

    for (const auto& dir : importing)
        if (dir.exists())
            dir.deleteRecursively();
    for (const auto& dir : old)
        if (dir.exists())
            dir.deleteRecursively();
    return juce::Result::ok();
}

juce::Result writeLibrary (library::LibraryDefinition& library, std::vector<library::SoundDefinition>& sounds,
                           const WriteRequest& request)
{
    const auto root = request.libraryRoot;
    const auto parent = root.getParentDirectory();
    if (parent.createDirectory().failed())
        return juce::Result::fail ("Cannot create " + parent.getFullPathName());

    const ImportLock lock (root);
    const auto lockInfo = parent.getChildFile ("." + root.getFileName() + ".import-lock");
    if (! lock.isHeld())
    {
        // IMP-12: say who is importing.
        const auto who = lockInfo.loadFileAsString().trim();
        return juce::Result::fail ("Another import is writing to this library right now" +
                                   (who.isNotEmpty() ? " (" + who + ")" : juce::String()) +
                                   ". Try again when it has finished.");
    }
    lockInfo.replaceWithText (juce::File::getSpecialLocation (juce::File::currentApplicationFile).getFileName() +
                              " on " + juce::SystemStats::getComputerName() + ", started " +
                              juce::Time::getCurrentTime().toString (true, true));
    const juce::ScopeGuard removeInfo { [lockInfo] { lockInfo.deleteFile(); } };

    if (auto recovered = recoverInterruptedWrite (root); recovered.failed())
        return recovered;

    const auto needed = estimateBytes (sounds, request);
    if (parent.getBytesFreeOnVolume() < needed + needed / 10)
        return juce::Result::fail ("Not enough free disk space: about " +
                                   juce::File::descriptionOfSizeInBytes (needed) + " needed");

    const auto temp =
        parent.getChildFile ("." + root.getFileName() + ".importing-" + juce::Uuid().toString().substring (0, 8));
    if (temp.createDirectory().failed())
        return juce::Result::fail ("Cannot create " + temp.getFullPathName());

    auto fail = [&temp] (const juce::String& message)
    {
        temp.deleteRecursively();
        return juce::Result::fail (message);
    };

    // Audio + final paths.
    int filesWritten = 0;
    std::unique_ptr<Consolidator> consolidator;
    if (request.mode == OutputMode::consolidate)
    {
        if (request.files == nullptr)
            return fail ("No source files for consolidation");
        consolidator = std::make_unique<Consolidator> (request, temp, library.sampleRate, library.referenceMic);
        library.sampleRate = consolidator->getTargetRate();
    }

    for (size_t s = 0; s < sounds.size(); ++s)
    {
        auto& sound = sounds[s];
        if (request.progress)
            request.progress ({ "Writing", static_cast<int> (s), static_cast<int> (sounds.size()) });

        if (request.reusedSounds.count (sound.id) > 0)
        {
            if (request.mode == OutputMode::consolidate)
                for (const auto& layer : sound.layers)
                    for (const auto& hit : layer.rr)
                        for (const auto& [micId, path] : hit.files)
                            if (! root.getChildFile (path).copyFileTo (temp.getChildFile (path)))
                                return fail ("Cannot copy " + path + " from the previous library version");
            continue;
        }

        if (consolidator != nullptr)
        {
            if (auto result = consolidator->consolidate (sound, filesWritten); result.failed())
            {
                if (request.testCrashAfterFiles >= 0)
                    return juce::Result::fail (result.getErrorMessage()); // leave the temp folder, like a crash
                return fail (result.getErrorMessage());
            }
            continue;
        }

        // Reference in place: absolute source paths (LIB-09: portable resolution happens through the registry).
        for (auto& layer : sound.layers)
            for (auto& hit : layer.rr)
            {
                std::map<juce::String, library::FileFingerprint> fingerprints;
                for (auto& [micId, path] : hit.files)
                    path = toPortablePath (request.sourceRoot.getChildFile (path));
                for (auto& [micId, path] : hit.rightFiles)
                    path = toPortablePath (request.sourceRoot.getChildFile (path));
                for (const auto& [path, fp] : hit.fingerprints)
                    fingerprints[toPortablePath (request.sourceRoot.getChildFile (path))] = fp;
                hit.fingerprints = std::move (fingerprints);
            }
    }

    // Consolidated sounds keep source fingerprints (for incremental re-import) next to the output fingerprints.
    if (request.mode == OutputMode::consolidate)
        for (auto& sound : sounds)
            if (request.reusedSounds.count (sound.id) == 0)
                for (auto& layer : sound.layers)
                    for (auto& hit : layer.rr)
                    {
                        std::map<juce::String, library::FileFingerprint> fingerprints;
                        for (const auto& [path, fp] : hit.fingerprints)
                            fingerprints[path.startsWith ("Sounds/")
                                             ? path
                                             : toPortablePath (request.sourceRoot.getChildFile (path))] = fp;
                        hit.fingerprints = std::move (fingerprints);
                    }

    // Manifests.
    library::LibraryIndexData index;
    index.libraryId = library.id;
    for (const auto& sound : sounds)
    {
        const auto manifestPath = soundManifestPath (sound);
        if (auto written =
                library::manifest::writeJsonFile (temp.getChildFile (manifestPath), library::manifest::toVar (sound));
            written.failed())
            return fail (written.getErrorMessage());

        index.sounds.push_back ({ sound.id, sound.name, sound.category, sound.tags, manifestPath,
                                  static_cast<int> (sound.layers.size()), sound.numRoundRobinsMax(), sound.mics });
    }

    if (auto written =
            library::manifest::writeJsonFile (temp.getChildFile ("library.json"), library::manifest::toVar (library));
        written.failed())
        return fail (written.getErrorMessage());
    if (auto written =
            library::manifest::writeJsonFile (temp.getChildFile ("index.json"), library::manifest::toVar (index));
        written.failed())
        return fail (written.getErrorMessage());

    if (request.reportHtml.isNotEmpty())
        temp.getChildFile ("import-report.html").replaceWithText (request.reportHtml, false, false, "\n");
    if (request.reportCsv.isNotEmpty())
        temp.getChildFile ("import-report.csv").replaceWithText (request.reportCsv, false, false, "\n");

    if (! temp.getChildFile (completeMarker).create())
        return fail ("Cannot finish " + temp.getFullPathName());

    // Swap into place: old -> backup, new -> root, delete backup.
    juce::File backup;
    if (root.exists())
    {
        backup = parent.getChildFile ("." + root.getFileName() + ".old-" + juce::Uuid().toString().substring (0, 8));
        if (! root.moveFileTo (backup))
            return fail ("Cannot replace " + root.getFullPathName() + " (is a file in it open?)");
    }
    if (! temp.moveFileTo (root))
    {
        if (backup.exists())
            backup.moveFileTo (root);
        return fail ("Cannot move the new library into place");
    }
    root.getChildFile (completeMarker).deleteFile();
    if (backup.exists())
        backup.deleteRecursively();

    return juce::Result::ok();
}

juce::String importLockName (const juce::File& libraryRoot)
{
    return LockName::forRoot (libraryRoot);
}

namespace
{
std::mutex& writingLock()
{
    static std::mutex m;
    return m;
}
std::set<juce::String>& writingRoots()
{
    static std::set<juce::String> roots;
    return roots;
}
} // namespace

ImportLock::ImportLock (const juce::File& libraryRoot)
    : key (libraryRoot.getFullPathName().toLowerCase())
    , processLock (importLockName (libraryRoot))
{
    {
        const std::lock_guard<std::mutex> guard (writingLock());
        inProcess = writingRoots().insert (key).second;
    }
    held = inProcess && processLock.enter (0);
    if (inProcess && ! held)
    {
        const std::lock_guard<std::mutex> guard (writingLock());
        writingRoots().erase (key);
        inProcess = false;
    }
}

ImportLock::~ImportLock()
{
    if (! held)
        return;
    processLock.exit();
    const std::lock_guard<std::mutex> guard (writingLock());
    writingRoots().erase (key);
}
} // namespace drumblend::importer
