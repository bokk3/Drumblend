#include "engine/SoundData.h"

#include <cmath>
#include <cstring>
#include <new>

namespace drumblend::engine
{
namespace
{
std::atomic<size_t> gProcessAllocatedBytes { 0 };
std::atomic<int> gFailAllocationCountdown { 0 };

void checkInjectedAllocationFailure()
{
    int current = gFailAllocationCountdown.load (std::memory_order_relaxed);
    while (current > 0)
    {
        if (gFailAllocationCountdown.compare_exchange_weak (current, current - 1, std::memory_order_acq_rel))
        {
            if (current == 1)
                throw std::bad_alloc();
            return;
        }
    }
}

// Fast deterministic xorshift32 for TPDF dither applied once at load (MEM-02).
struct DitherRng
{
    std::uint32_t state = 0x12345678u;

    float uniform01() noexcept
    {
        std::uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x != 0 ? x : 0x9e3779b9u;
        return static_cast<float> (state & 0x00ffffffu) * (1.0f / 16777216.0f);
    }

    // Triangular PDF in [-1, +1] LSB.
    float tpdf() noexcept { return uniform01() - uniform01(); }
};

// Prefault every OS memory page once after filling the buffer so playback never triggers page faults (MEM-10).
void prefaultPages (std::vector<std::uint8_t>& buffer) noexcept
{
    constexpr size_t pageSize = 4096;
    volatile std::uint8_t sink = 0;
    for (size_t i = 0; i < buffer.size(); i += pageSize)
    {
        const auto v = buffer[i];
        buffer[i] = v;
        sink = static_cast<std::uint8_t> (sink ^ v);
    }
    if (! buffer.empty())
        sink = static_cast<std::uint8_t> (sink ^ buffer.back());
    (void)sink;
}

bool headerFitsFile (const juce::File& file, const juce::AudioFormatReader& reader) noexcept
{
    const auto fileSize = file.getSize();
    if (fileSize <= 0 || reader.lengthInSamples <= 0 || reader.numChannels == 0 || reader.numChannels > 8)
        return false;
    const auto bytesPerSampleEst = std::max<juce::int64> (1, (reader.bitsPerSample + 7) / 8);
    const auto rawBytes = reader.lengthInSamples * static_cast<juce::int64> (reader.numChannels) * bytesPerSampleEst;
    const bool compressed = file.hasFileExtension (".flac");
    if (compressed)
        return rawBytes <= fileSize * 50 + 65536;
    return rawBytes <= fileSize + 65536;
}

juce::Result readChannel (const juce::File& file, juce::AudioFormatManager& formats, juce::AudioBuffer<float>& audio,
                          int destChannel, int sourceChannels, double& sampleRate, juce::int64& length)
{
    if (! file.existsAsFile())
        return juce::Result::fail ("Missing file: " + file.getFullPathName());

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return juce::Result::fail ("Cannot read " + file.getFullPathName());

    sampleRate = reader->sampleRate;
    length = reader->lengthInSamples;
    if (sampleRate <= 0.0 || length <= 0 || length > static_cast<juce::int64> (sampleRate * 1200.0) ||
        ! headerFitsFile (file, *reader))
        return juce::Result::fail ("Truncated or corrupt audio: " + file.getFullPathName());

    const auto channels = std::min (sourceChannels, static_cast<int> (reader->numChannels));
    const auto needed = static_cast<int> (length) + 2 * samplePadding;
    if (audio.getNumSamples() < needed)
        audio.setSize (audio.getNumChannels(), needed, true, true);

    std::array<float*, 2> destination {};
    for (int ch = 0; ch < channels; ++ch)
        destination[static_cast<size_t> (ch)] = audio.getWritePointer (destChannel + ch) + samplePadding;

    if (! reader->read (destination.data(), channels, 0, static_cast<int> (length)))
        return juce::Result::fail ("Read error in " + file.getFullPathName());
    return juce::Result::ok();
}

bool checkFingerprintChanged (const juce::File& file, const juce::String& key,
                              const std::map<juce::String, library::FileFingerprint>& fingerprints)
{
    const auto it = fingerprints.find (key);
    if (it == fingerprints.end() || it->second.size <= 0)
        return false;
    return file.getSize() != it->second.size || file.getLastModificationTime().toMilliseconds() != it->second.mtime;
}
} // namespace

void setAllocationFailureForTesting (int failOnNthAllocation) noexcept
{
    gFailAllocationCountdown.store (std::max (0, failOnNthAllocation), std::memory_order_release);
}

juce::AudioBuffer<float> MicAudio::copyToBuffer (int channel) const
{
    if (! present || channels <= 0 || length <= 0)
        return {};
    const auto first = channel < 0 ? 0 : std::clamp (channel, 0, channels - 1);
    const auto count = channel < 0 ? channels : 1;
    juce::AudioBuffer<float> out (count, static_cast<int> (length));
    for (int c = 0; c < count; ++c)
    {
        auto* dst = out.getWritePointer (c);
        const auto srcCh = first + c;
        if (format == StorageFormat::float32)
            std::memcpy (dst, channelFloat (srcCh), static_cast<size_t> (length) * sizeof (float));
        else
            for (juce::int64 i = 0; i < length; ++i)
                dst[i] = sample (srcCh, i);
    }
    return out;
}

float MicAudio::peakMagnitude() const noexcept
{
    if (! present || channels <= 0 || length <= 0)
        return 0.0f;
    float peak = 0.0f;
    for (int ch = 0; ch < channels; ++ch)
        for (juce::int64 i = 0; i < length; ++i)
            peak = std::max (peak, std::abs (sample (ch, i)));
    return peak;
}

void MicAudio::encodeFromPadded (const juce::AudioBuffer<float>& padded, juce::int64 fileLength, StorageFormat fmt,
                                 std::uint32_t ditherSeed)
{
    checkInjectedAllocationFailure();

    const auto numCh = padded.getNumChannels();
    const auto frames = fileLength + 2 * samplePadding;
    const auto bps = bytesPerSample (fmt);
    const auto totalBytes = static_cast<size_t> (numCh) * static_cast<size_t> (frames) * bps;

    std::vector<std::uint8_t> encoded;
    encoded.resize (totalBytes, 0);

    for (int ch = 0; ch < numCh; ++ch)
    {
        const auto* src = padded.getReadPointer (ch);
        auto* dst = encoded.data() + static_cast<size_t> (ch) * static_cast<size_t> (frames) * bps;
        const auto avail = std::min<juce::int64> (frames, padded.getNumSamples());

        if (fmt == StorageFormat::float32)
        {
            std::memcpy (dst, src, static_cast<size_t> (avail) * sizeof (float));
        }
        else if (fmt == StorageFormat::int24)
        {
            for (juce::int64 i = 0; i < avail; ++i)
            {
                // Bit-exact for 24-bit PCM sources (T-MEM-4): JUCE's 24-bit reader produces int24 / 8388608.0f.
                const auto scaled = std::llround (static_cast<double> (src[i]) * 8388608.0);
                const auto clamped = static_cast<std::int32_t> (std::clamp<long long> (scaled, -8388608LL, 8388607LL));
                const auto u = static_cast<std::uint32_t> (clamped);
                auto* p = dst + static_cast<size_t> (i) * 3;
                p[0] = static_cast<std::uint8_t> (u & 0xffu);
                p[1] = static_cast<std::uint8_t> ((u >> 8) & 0xffu);
                p[2] = static_cast<std::uint8_t> ((u >> 16) & 0xffu);
            }
        }
        else // StorageFormat::int16 + TPDF dither applied once at load (MEM-02, T-MEM-4)
        {
            DitherRng rng { ditherSeed ^ (static_cast<std::uint32_t> (ch + 1) * 0x9e3779b9u) };
            auto* out16 = static_cast<std::int16_t*> (static_cast<void*> (dst));
            for (juce::int64 i = samplePadding; i < std::min<juce::int64> (avail, samplePadding + fileLength); ++i)
            {
                const auto dithered = static_cast<double> (src[i]) * 32768.0 + static_cast<double> (rng.tpdf());
                const auto clamped =
                    static_cast<std::int16_t> (std::clamp<long long> (std::llround (dithered), -32768LL, 32767LL));
                out16[i] = clamped;
            }
        }
    }

    prefaultPages (encoded);
    storage = std::move (encoded);
    format = fmt;
    channels = numCh;
    length = fileLength;
    totalFrames = frames;
    present = fileLength > 0;
}

SoundData::~SoundData()
{
    setAllocatedBytes (0);
}

void SoundData::setAllocatedBytes (size_t newBytes) noexcept
{
    if (newBytes > bytes)
        gProcessAllocatedBytes.fetch_add (newBytes - bytes, std::memory_order_relaxed);
    else if (bytes > newBytes)
        gProcessAllocatedBytes.fetch_sub (bytes - newBytes, std::memory_order_relaxed);
    bytes = newBytes;
}

size_t SoundData::processAllocatedBytes() noexcept
{
    return gProcessAllocatedBytes.load (std::memory_order_relaxed);
}

BlendLaw blendLawFromString (const juce::String& text, BlendLaw fallback)
{
    if (text == "linear")
        return BlendLaw::linear;
    if (text == "equalPower")
        return BlendLaw::equalPower;
    if (text == "compromise")
        return BlendLaw::compromise;
    if (text == "smart")
        return BlendLaw::smart;
    return fallback;
}

int SoundData::indexOfMic (const juce::String& micId) const
{
    for (size_t i = 0; i < mics.size(); ++i)
        if (mics[i].id == micId)
            return static_cast<int> (i);
    return -1;
}

juce::File resolveLibraryPath (const juce::File& libraryRoot, const juce::String& path)
{
    const auto native = path.replaceCharacter ('/', juce::File::getSeparatorChar());
    return juce::File::isAbsolutePath (native) ? juce::File (native) : libraryRoot.getChildFile (path);
}

size_t estimateSoundBytes (const library::LibraryDefinition& library, const library::SoundDefinition& definition,
                           StorageFormat format, const juce::StringArray& purgedMics, int maxRoundRobins) noexcept
{
    const auto bps = bytesPerSample (format);
    size_t total = 0;
    for (const auto& layer : definition.layers)
    {
        const auto rrLimit =
            maxRoundRobins > 0 ? std::min (static_cast<size_t> (maxRoundRobins), layer.rr.size()) : layer.rr.size();
        for (size_t r = 0; r < rrLimit; ++r)
        {
            const auto& hit = layer.rr[r];
            const auto frames = std::max<juce::int64> (0, hit.lengthSamples) + 2 * samplePadding;
            for (const auto& micId : definition.mics)
            {
                if (purgedMics.contains (micId) || hit.files.count (micId) == 0)
                    continue;
                const auto* micDef = library.findMic (micId);
                const auto channels =
                    hit.rightFiles.count (micId) > 0 ? 2 : std::clamp (micDef != nullptr ? micDef->channels : 1, 1, 2);
                total += static_cast<size_t> (frames) * static_cast<size_t> (channels) * bps;
            }
        }
    }
    return total;
}

juce::Result loadSound (const juce::File& libraryRoot, const library::LibraryDefinition& library,
                        const library::SoundDefinition& definition, juce::AudioFormatManager& formats,
                        SoundData::Ptr& result, const std::atomic<bool>* cancel)
{
    return loadSound (libraryRoot, library, definition, formats, result, LoadOptions {}, cancel);
}

juce::Result loadSound (const juce::File& libraryRoot, const library::LibraryDefinition& library,
                        const library::SoundDefinition& definition, juce::AudioFormatManager& formats,
                        SoundData::Ptr& result, const LoadOptions& options, const std::atomic<bool>* cancel)
{
    SoundData::Ptr sound (new SoundData());
    sound->libraryId = library.id;
    sound->soundId = definition.id;
    sound->name = definition.name;
    sound->category = definition.category;
    sound->asRecordedAvailable = definition.asRecordedAvailable;
    sound->interLayerStepDb = definition.interLayerStepDb;
    sound->recommendedPolyphony = definition.recommendedPolyphony;
    sound->recommendedChokeGroup = definition.recommendedChokeGroup;
    sound->storageFormat = options.format;

    if (definition.mics.size() > maxMicsPerSound)
        return juce::Result::fail (definition.name + " has more than " + juce::String (maxMicsPerSound) + " mics");

    for (const auto& micId : definition.mics)
    {
        MicInfo info;
        info.id = micId;
        info.loaded = false;
        if (const auto it = definition.calibration.find (micId); it != definition.calibration.end())
        {
            info.trimGain = juce::Decibels::decibelsToGain (it->second.trimDb);
            info.polarity = it->second.polarity;
            info.alignSamples = it->second.alignSamples;
        }
        sound->mics.push_back (info);
    }
    sound->referenceMic = std::max (0, sound->indexOfMic (library.referenceMic));
    sound->defaultBlendLaw = blendLawFromString (library.defaultBlendLaw, BlendLaw::smart);

    int totalHits = 0;
    for (const auto& layer : definition.layers)
        totalHits += options.maxRoundRobins > 0 ? std::min (options.maxRoundRobins, static_cast<int> (layer.rr.size()))
                                                : static_cast<int> (layer.rr.size());
    int doneHits = 0;
    int loadedHitCount = 0;
    size_t totalBytes = 0;
    juce::String lastError;

    for (size_t l = 0; l < definition.layers.size(); ++l)
    {
        const auto& layer = definition.layers[l];
        LayerAudio layerAudio;
        layerAudio.name = layer.name;
        layerAudio.velLo = layer.velLo;
        layerAudio.velHi = layer.velHi;
        layerAudio.gainDb = layer.gainDb;

        // Covariance in sound mic order; only used when it is complete and finite.
        const auto numMics = static_cast<int> (sound->mics.size());
        if (static_cast<int> (layer.covariance.size()) == numMics)
        {
            bool complete = true;
            for (int i = 0; i < numMics && complete; ++i)
            {
                const auto& row = layer.covariance[static_cast<size_t> (i)];
                complete = static_cast<int> (row.size()) == numMics;
                for (int j = 0; j < numMics && complete; ++j)
                {
                    const auto value = row[static_cast<size_t> (j)];
                    complete = std::isfinite (value) && std::abs (value) <= 1.001f;
                    layerAudio.covariance.set (i, j, i == j ? 1.0f : std::clamp (value, -1.0f, 1.0f));
                }
            }
            layerAudio.covariance.valid = complete && numMics > 0;
        }

        const auto rrLimit = options.maxRoundRobins > 0
                                 ? std::min (static_cast<size_t> (options.maxRoundRobins), layer.rr.size())
                                 : layer.rr.size();
        for (size_t r = 0; r < rrLimit; ++r)
        {
            const auto& hit = layer.rr[r];
            if (cancel != nullptr && cancel->load())
                return juce::Result::fail ("cancelled");

            HitAudio hitAudio;
            hitAudio.startTrim = hit.startTrim;
            hitAudio.onset = hit.onsetSample;
            hitAudio.endFade = hit.endFadeSamples;
            hitAudio.loaded = false;

            try
            {
                std::array<juce::AudioBuffer<float>, maxMicsPerSound> decoded;
                std::array<juce::int64, maxMicsPerSound> decodedLengths {};
                std::array<bool, maxMicsPerSound> hasDecoded {};
                bool hitFailed = false;

                for (size_t m = 0; m < sound->mics.size(); ++m)
                {
                    const auto& micId = sound->mics[m].id;
                    if (options.purgedMics.contains (micId))
                        continue; // MEM-01 / MEM-11 / MXR-06: skip purged mic
                    const auto fileIt = hit.files.find (micId);
                    if (fileIt == hit.files.end())
                        continue;

                    const auto* micDefinition = library.findMic (micId);
                    const auto rightIt = hit.rightFiles.find (micId);
                    const auto channels =
                        rightIt != hit.rightFiles.end()
                            ? 2
                            : std::clamp (micDefinition != nullptr ? micDefinition->channels : 1, 1, 2);

                    const auto leftFile = resolveLibraryPath (libraryRoot, fileIt->second);
                    if (checkFingerprintChanged (leftFile, fileIt->second, hit.fingerprints))
                        sound->filesChanged = true; // MEM-14

                    auto& scratch = decoded[m];
                    scratch.setSize (channels, 2 * samplePadding);
                    scratch.clear();

                    double rate = 0.0;
                    juce::int64 length = 0;
                    auto loaded = readChannel (leftFile, formats, scratch, 0,
                                               rightIt != hit.rightFiles.end() ? 1 : channels, rate, length);
                    if (loaded.failed())
                    {
                        sound->filesMissingOrCorrupt = true;
                        sound->partiallyLoaded = true;
                        lastError = loaded.getErrorMessage();
                        hitFailed = true;
                        break;
                    }

                    if (rightIt != hit.rightFiles.end())
                    {
                        const auto rightFile = resolveLibraryPath (libraryRoot, rightIt->second);
                        if (checkFingerprintChanged (rightFile, rightIt->second, hit.fingerprints))
                            sound->filesChanged = true;
                        double rightRate = 0.0;
                        juce::int64 rightLength = 0;
                        loaded = readChannel (rightFile, formats, scratch, 1, 1, rightRate, rightLength);
                        if (loaded.failed())
                        {
                            sound->filesMissingOrCorrupt = true;
                            sound->partiallyLoaded = true;
                            lastError = loaded.getErrorMessage();
                            hitFailed = true;
                            break;
                        }
                        length = std::max (length, rightLength);
                    }

                    // A mono file for a stereo mic plays on both sides.
                    if (channels == 2 && rightIt == hit.rightFiles.end())
                    {
                        std::unique_ptr<juce::AudioFormatReader> probe (formats.createReaderFor (leftFile));
                        if (probe != nullptr && probe->numChannels == 1)
                            scratch.copyFrom (1, 0, scratch, 0, 0, scratch.getNumSamples());
                    }

                    auto& mic = hitAudio.mics[m];
                    if (const auto c = hit.corrections.find (micId); c != hit.corrections.end())
                    {
                        mic.correctionOffset = c->second.startOffset;
                        mic.correctionGain =
                            static_cast<float> (c->second.polarity) * juce::Decibels::decibelsToGain (c->second.gainDb);
                        if (! juce::exactlyEqual (c->second.dc, 0.0f))
                            for (int ch = 0; ch < scratch.getNumChannels(); ++ch)
                            {
                                auto* data = scratch.getWritePointer (ch) + samplePadding;
                                juce::FloatVectorOperations::add (data, -c->second.dc, static_cast<int> (length));
                            }
                    }

                    decodedLengths[m] = length;
                    hasDecoded[m] = true;
                    hitAudio.sampleRate = rate;
                    hitAudio.length = std::max (hitAudio.length, length);
                }

                if (hitFailed)
                {
                    ++sound->failedHits;
                    hitAudio.length = 0;
                    hitAudio.loaded = false;
                }
                else if (hitAudio.length > 0)
                {
                    // ENG-07: a mic stream that ends earlier than the hit gets a 64-sample safety fade if its last
                    // sample is above -80 dBFS, so it transitions to zeros without clicking.
                    constexpr float safetyThreshold = 1.0e-4f; // -80 dBFS
                    constexpr juce::int64 safetyFadeSamples = 64;
                    for (size_t m = 0; m < sound->mics.size(); ++m)
                    {
                        if (! hasDecoded[m] || decodedLengths[m] <= 0 || decodedLengths[m] >= hitAudio.length)
                            continue;
                        auto& scratch = decoded[m];
                        float endPeak = 0.0f;
                        for (int ch = 0; ch < scratch.getNumChannels(); ++ch)
                            endPeak = std::max (
                                endPeak, std::abs (scratch.getReadPointer (ch)[samplePadding + decodedLengths[m] - 1]));
                        if (endPeak > safetyThreshold)
                        {
                            const auto fadeLen = std::min (safetyFadeSamples, decodedLengths[m]);
                            const auto start = decodedLengths[m] - fadeLen;
                            for (int ch = 0; ch < scratch.getNumChannels(); ++ch)
                            {
                                auto* data = scratch.getWritePointer (ch) + samplePadding;
                                for (juce::int64 i = 0; i < fadeLen; ++i)
                                    data[start + i] *= static_cast<float> (fadeLen - 1 - i) /
                                                       static_cast<float> (std::max<juce::int64> (1, fadeLen));
                            }
                        }
                    }

                    // Encode all mics of this hit group into the selected storage format and prefault pages
                    // (MEM-01, MEM-02, MEM-07, MEM-10).
                    std::array<MicAudio, maxMicsPerSound> encodedMics;
                    size_t hitBytes = 0;
                    std::array<size_t, maxMicsPerSound> hitMicBytes {};
                    for (size_t m = 0; m < sound->mics.size(); ++m)
                    {
                        if (! hasDecoded[m])
                            continue;
                        encodedMics[m].correctionOffset = hitAudio.mics[m].correctionOffset;
                        encodedMics[m].correctionGain = hitAudio.mics[m].correctionGain;
                        const auto seed = static_cast<std::uint32_t> (1u + l * 1009u + r * 37u + m * 7u);
                        encodedMics[m].encodeFromPadded (decoded[m], decodedLengths[m], options.format, seed);
                        hitMicBytes[m] = encodedMics[m].allocatedBytes();
                        hitBytes += hitMicBytes[m];
                    }

                    hitAudio.mics = std::move (encodedMics);
                    hitAudio.loaded = true;
                    ++loadedHitCount;
                    totalBytes += hitBytes;
                    for (size_t m = 0; m < sound->mics.size(); ++m)
                    {
                        if (hitAudio.mics[m].present)
                            sound->mics[m].loaded = true;
                        sound->micBytes[m] += hitMicBytes[m];
                    }
                    sound->longestSeconds =
                        std::max (sound->longestSeconds, static_cast<double> (hitAudio.length) / hitAudio.sampleRate);
                }
            }
            catch (const std::bad_alloc&)
            {
                // MEM-07: catch allocation failure per hit group; mark partially loaded and continue.
                sound->partiallyLoaded = true;
                ++sound->failedHits;
                lastError = "Out of memory while loading " + definition.name;
                hitAudio = HitAudio {};
                hitAudio.loaded = false;
            }

            // Keep layerAudio.rr indices aligned; failed hits stay with loaded == false for MEM-09 fallback.
            if (hitAudio.loaded || sound->partiallyLoaded)
                layerAudio.rr.push_back (std::move (hitAudio));

            ++doneHits;
            if (options.onProgress != nullptr)
                options.onProgress (doneHits, std::max (1, totalHits));
        }

        // Preserve every layer slot (even if empty after partial allocation failure) so layer indices stay aligned
        // with VelocityMap and MEM-09 missing-layer fallback can pick the nearest loaded layer.
        sound->layers.push_back (std::move (layerAudio));
    }

    sound->setAllocatedBytes (totalBytes);

    if (loadedHitCount == 0)
    {
        // All mics may have been manually purged (valid, playable silently) vs real load failure.
        const bool allPurged = ! definition.mics.isEmpty() &&
                               std::all_of (definition.mics.begin(), definition.mics.end(),
                                            [&] (const juce::String& id) { return options.purgedMics.contains (id); });
        if (! allPurged)
            return juce::Result::fail (lastError.isNotEmpty() ? lastError
                                                              : (definition.name + " has no playable hits"));
    }

    result = sound;
    return juce::Result::ok();
}
} // namespace drumblend::engine
