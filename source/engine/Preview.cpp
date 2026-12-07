#include "engine/Preview.h"

#include "engine/DrumEngine.h"
#include "state/Parameters.h"

namespace drumblend::engine
{
juce::AudioBuffer<float> renderPreview (const PreviewRequest& request, double sampleRate, double maxSeconds)
{
    const auto* sound = request.sound.get();
    if (sound == nullptr || sound->layers.empty() || sampleRate <= 0.0)
        return {};

    // A one-pad kit: sound mic m plays through mic slot m.
    KitSnapshot::Ptr snapshot (new KitSnapshot());
    auto& pad = snapshot->pads[0];
    pad.sound = request.sound;
    pad.notes = { 60, -1, -1, -1 };
    pad.blendMode = request.blendMode;
    pad.blendLaw = request.blendLaw;
    pad.polarity = request.polarity;
    pad.alignment = request.alignment;
    pad.customAlign = request.customAlign;
    pad.covariance = request.covariance;
    pad.tightTiming = request.tightTiming;
    pad.polyphony = 1;
    pad.forcedRoundRobin = std::max (0, request.roundRobin);
    for (size_t m = 0; m < std::min (sound->mics.size(), pad.micSlot.size()); ++m)
    {
        pad.micSlot[m] = static_cast<int> (m);
        snapshot->usedMicSlots |= 1u << m;
    }

    VelocitySettings velocity;
    velocity.fixedVelocity = juce::jlimit (1, 127, request.velocity);
    velocity.lockedLayer = request.layer;
    std::vector<std::pair<int, int>> ranges;
    std::vector<float> gains;
    for (const auto& layer : sound->layers)
    {
        ranges.emplace_back (layer.velLo, layer.velHi);
        gains.push_back (layer.gainDb);
    }
    pad.velocity = VelocityMap::build (velocity, ranges, gains, sound->interLayerStepDb);

    // Parameters at their neutral values; the mic weights are the request's.
    std::atomic<float> zero { 0.0f }, unityDb { 0.0f }, width { 100.0f }, decayOff { params::decayOffSeconds };
    std::array<std::atomic<float>, numMicSlots> weights {};
    for (size_t m = 0; m < weights.size(); ++m)
        weights[m] = m < request.raw.size() ? request.raw[m] : 0.0f;

    EngineParameterRefs refs;
    auto& p = refs.pads[0];
    p.level = &unityDb;
    p.pan = &zero;
    p.width = &width;
    p.mute = &zero;
    p.solo = &zero;
    p.tune = &zero;
    p.fine = &zero;
    p.start = &zero;
    p.attack = &zero;
    p.decay = &decayOff;
    for (size_t m = 0; m < weights.size(); ++m)
        p.micWeight[m] = &weights[m];
    for (auto& mic : refs.mics)
    {
        mic.level = &unityDb;
        mic.mute = &zero;
        mic.solo = &zero;
    }
    refs.masterLevel = &unityDb;

    SnapshotStore store;
    store.publish (snapshot);
    DrumEngine engine (store);
    engine.bindParameters (refs);
    engine.setPanLaw (request.panLaw);
    engine.setRealtimeQuality (InterpolationQuality::high);
    constexpr int blockSize = 512;
    engine.prepare (sampleRate, blockSize, 4);
    engine.audition (0, velocity.fixedVelocity);

    const auto maxSamples = static_cast<int> (std::min (maxSeconds, sound->longestSeconds + 0.5) * sampleRate);
    juce::AudioBuffer<float> out (2, std::max (blockSize, maxSamples));
    out.clear();
    juce::MidiBuffer noMidi;
    int rendered = 0;
    while (rendered < maxSamples)
    {
        const auto n = std::min (blockSize, maxSamples - rendered);
        OutputBuses buses {};
        buses[0] = { out.getWritePointer (0, rendered), out.getWritePointer (1, rendered) };
        engine.process (buses, n, noMidi, false, false);
        rendered += n;
        if (engine.getActiveVoiceCount() == 0 && rendered > blockSize)
            break;
    }
    out.setSize (2, rendered, true);
    out.applyGain (juce::Decibels::decibelsToGain (request.gainDb));
    return out;
}

PreviewPlayer::~PreviewPlayer()
{
    collectGarbage();
}

void PreviewPlayer::play (PreviewClip::Ptr clip)
{
    collectGarbage();
    if (clip == nullptr)
    {
        stop();
        return;
    }
    owned.push_back (clip);
    stopRequested = false;
    if (auto* old = pending.exchange (clip.get()))
        removeOwned (old); // never reached the audio thread
}

void PreviewPlayer::stop()
{
    stopRequested = true;
    if (auto* old = pending.exchange (nullptr))
        removeOwned (old);
}

void PreviewPlayer::collectGarbage()
{
    const auto scope = retiredFifo.read (retiredFifo.getNumReady());
    for (const auto [start, size] :
         { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
        for (int i = start; i < start + size; ++i)
            removeOwned (retired[static_cast<size_t> (i)]);
}

void PreviewPlayer::removeOwned (PreviewClip* clip)
{
    if (const auto it = std::find (owned.begin(), owned.end(), clip); it != owned.end())
        owned.erase (it);
}

void PreviewPlayer::retire (PreviewClip* clip) noexcept
{
    if (clip == nullptr)
        return;
    const auto scope = retiredFifo.write (1);
    if (scope.blockSize1 > 0)
        retired[static_cast<size_t> (scope.startIndex1)] = clip;
    else if (scope.blockSize2 > 0)
        retired[static_cast<size_t> (scope.startIndex2)] = clip;
    // A full FIFO keeps the clip owned until the player goes away: never freed here (RT-04).
}

void PreviewPlayer::mix (float* left, float* right, int numSamples, double hostSampleRate) noexcept
{
    if (stopRequested.exchange (false))
    {
        retire (current);
        current = nullptr;
    }
    if (auto* next = pending.exchange (nullptr))
    {
        retire (current);
        current = next;
        position = 0;
    }
    // A clip rendered for another sample rate would play at the wrong pitch: drop it.
    if (current != nullptr && std::abs (current->sampleRate - hostSampleRate) > 1.0)
    {
        retire (current);
        current = nullptr;
    }
    playing.store (current);
    if (current == nullptr || left == nullptr)
        return;

    const auto remaining =
        static_cast<int> (std::min<juce::int64> (numSamples, current->audio.getNumSamples() - position));
    const auto* l = current->audio.getReadPointer (0, static_cast<int> (position));
    const auto* r = current->audio.getReadPointer (1, static_cast<int> (position));
    if (right == left || right == nullptr)
        for (int i = 0; i < remaining; ++i)
            left[i] += 0.5f * (l[i] + r[i]);
    else
    {
        juce::FloatVectorOperations::add (left, l, remaining);
        juce::FloatVectorOperations::add (right, r, remaining);
    }
    position += remaining;
    if (position >= current->audio.getNumSamples())
    {
        retire (current);
        current = nullptr;
        playing.store (nullptr);
    }
}
} // namespace drumblend::engine
