#include "engine/SoundData.h"

#include <cmath>

namespace drumblend::engine
{
namespace
{
juce::Result readChannel (const juce::File& file, juce::AudioFormatManager& formats, juce::AudioBuffer<float>& audio,
                          int destChannel, int sourceChannels, double& sampleRate, juce::int64& length)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return juce::Result::fail ("Cannot read " + file.getFullPathName());

    sampleRate = reader->sampleRate;
    length = reader->lengthInSamples;
    if (length <= 0 || length > static_cast<juce::int64> (reader->sampleRate * 1200.0))
        return juce::Result::fail ("Unexpected length: " + file.getFullPathName());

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
} // namespace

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

juce::Result loadSound (const juce::File& libraryRoot, const library::LibraryDefinition& library,
                        const library::SoundDefinition& definition, juce::AudioFormatManager& formats,
                        SoundData::Ptr& result, const std::atomic<bool>* cancel)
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

    if (definition.mics.size() > maxMicsPerSound)
        return juce::Result::fail (definition.name + " has more than " + juce::String (maxMicsPerSound) + " mics");

    for (const auto& micId : definition.mics)
    {
        MicInfo info;
        info.id = micId;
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

    for (const auto& layer : definition.layers)
    {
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

        for (const auto& hit : layer.rr)
        {
            if (cancel != nullptr && cancel->load())
                return juce::Result::fail ("cancelled");

            HitAudio hitAudio;
            hitAudio.startTrim = hit.startTrim;
            hitAudio.onset = hit.onsetSample;
            hitAudio.endFade = hit.endFadeSamples;

            for (size_t m = 0; m < sound->mics.size(); ++m)
            {
                const auto& micId = sound->mics[m].id;
                const auto file = hit.files.find (micId);
                if (file == hit.files.end())
                    continue;

                const auto* micDefinition = library.findMic (micId);
                const auto right = hit.rightFiles.find (micId);
                const auto channels = right != hit.rightFiles.end()
                                          ? 2
                                          : std::clamp (micDefinition != nullptr ? micDefinition->channels : 1, 1, 2);

                auto& mic = hitAudio.mics[m];
                mic.audio.setSize (channels, 2 * samplePadding);
                mic.audio.clear();

                double rate = 0.0;
                juce::int64 length = 0;
                auto loaded = readChannel (resolveLibraryPath (libraryRoot, file->second), formats, mic.audio, 0,
                                           right != hit.rightFiles.end() ? 1 : channels, rate, length);
                if (loaded.failed())
                    return loaded;

                if (right != hit.rightFiles.end())
                {
                    double rightRate = 0.0;
                    juce::int64 rightLength = 0;
                    loaded = readChannel (resolveLibraryPath (libraryRoot, right->second), formats, mic.audio, 1, 1,
                                          rightRate, rightLength);
                    if (loaded.failed())
                        return loaded;
                    length = std::max (length, rightLength);
                }

                // A mono file for a stereo mic plays on both sides.
                if (channels == 2 && right == hit.rightFiles.end())
                {
                    std::unique_ptr<juce::AudioFormatReader> probe (
                        formats.createReaderFor (resolveLibraryPath (libraryRoot, file->second)));
                    if (probe != nullptr && probe->numChannels == 1)
                        mic.audio.copyFrom (1, 0, mic.audio, 0, 0, mic.audio.getNumSamples());
                }

                mic.length = length;
                mic.present = true;
                hitAudio.sampleRate = rate;
                hitAudio.length = std::max (hitAudio.length, length);

                if (const auto c = hit.corrections.find (micId); c != hit.corrections.end())
                {
                    mic.correctionOffset = c->second.startOffset;
                    mic.correctionGain =
                        static_cast<float> (c->second.polarity) * juce::Decibels::decibelsToGain (c->second.gainDb);
                    if (! juce::exactlyEqual (c->second.dc, 0.0f))
                        for (int ch = 0; ch < mic.audio.getNumChannels(); ++ch)
                        {
                            auto* data = mic.audio.getWritePointer (ch) + samplePadding;
                            juce::FloatVectorOperations::add (data, -c->second.dc, static_cast<int> (length));
                        }
                }

                sound->bytes +=
                    static_cast<size_t> (mic.audio.getNumSamples() * mic.audio.getNumChannels()) * sizeof (float);
            }

            if (hitAudio.length > 0)
            {
                sound->longestSeconds =
                    std::max (sound->longestSeconds, static_cast<double> (hitAudio.length) / hitAudio.sampleRate);
                layerAudio.rr.push_back (std::move (hitAudio));
            }
        }

        if (! layerAudio.rr.empty())
            sound->layers.push_back (std::move (layerAudio));
    }

    if (sound->layers.empty())
        return juce::Result::fail (definition.name + " has no playable hits");

    result = sound;
    return juce::Result::ok();
}
} // namespace drumblend::engine
