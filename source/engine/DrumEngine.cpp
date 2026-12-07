#include "engine/DrumEngine.h"

#include "state/Parameters.h"

#include <cmath>

namespace drumblend::engine
{
namespace
{
constexpr double gainRampSeconds = 0.010; // ENG-02
constexpr float allSoundOffMs = 5.0f;     // ENG-21

float dbToGain (float db) noexcept
{
    return db <= params::faderMinDb ? 0.0f : std::pow (10.0f, db / 20.0f);
}

bool isInteger (double value) noexcept
{
    return juce::exactlyEqual (value, std::floor (value));
}
} // namespace

DrumEngine::DrumEngine (SnapshotStore& snapshotStore)
    : store (snapshotStore)
{
}

void DrumEngine::prepare (double newSampleRate, int maximumBlockSize, int maxVoices)
{
    SincTable::prepareAll();

    sampleRate = newSampleRate;
    maxBlock = std::max (1, maximumBlockSize);
    voiceLimit = std::clamp (maxVoices, 1, 512);

    voices.assign (static_cast<size_t> (voiceLimit + overflowVoices), Voice {});
    envelopeScratch.assign (static_cast<size_t> (maxBlock), 0.0f);
    gainScratch.assign (static_cast<size_t> (maxBlock), 0.0f);

    snapshot = store.acquire();
    rampSamples = static_cast<juce::int64> (gainRampSeconds * sampleRate);
    for (int p = 0; p < numPads; ++p)
        for (int l = 0; l < maxLayers; ++l)
            snapGains (p, l); // ramps start at the target (ENG-02)

    roundRobinSeed = snapshot->seed;
    resetRoundRobins (roundRobinSeed);
    wasPlaying = false;
    activeVoiceCount = 0;
}

bool DrumEngine::layerIsSounding (int pad, int layer) const noexcept
{
    for (const auto& voice : voices)
        if (voice.isActive() && voice.getPad() == pad && voice.getLayer() == layer)
            return true;
    return false;
}

void DrumEngine::snapGains (int pad, int layer) noexcept
{
    std::array<float, 8> targets {};
    computeTargets (pad, layer, targets);
    auto& ramps = blendGain[static_cast<size_t> (pad)][static_cast<size_t> (layer)];
    for (size_t s = 0; s < ramps.size(); ++s)
        ramps[s].snap (targets[s]);
}

void DrumEngine::releaseResources()
{
    for (auto& voice : voices)
        voice.kill();
    activeVoiceCount = 0;
}

bool DrumEngine::audition (int pad, int velocity) noexcept
{
    if (! juce::isPositiveAndBelow (pad, numPads))
        return false;
    const auto scope = auditionFifo.write (1);
    if (scope.blockSize1 + scope.blockSize2 == 0)
        return false;
    auditionQueue[static_cast<size_t> (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)] = {
        pad, std::clamp (velocity, 1, 127)
    };
    return true;
}

float DrumEngine::parameterValue (std::atomic<float>* p, float fallback) const noexcept
{
    return p != nullptr ? p->load (std::memory_order_relaxed) : fallback;
}

void DrumEngine::resetRoundRobins (std::uint32_t seed) noexcept
{
    for (int p = 0; p < numPads; ++p)
        for (int l = 0; l < maxLayers; ++l)
            roundRobin[static_cast<size_t> (p)][static_cast<size_t> (l)].reset (engine::roundRobinSeed (p, l, seed));
}

void DrumEngine::computeTargets (int pad, int layer, std::array<float, 8>& targets) const noexcept
{
    targets.fill (0.0f);
    if (snapshot == nullptr)
        return;
    const auto& config = snapshot->pads[static_cast<size_t> (pad)];
    const auto* sound = config.sound.get();
    if (sound == nullptr || layer >= static_cast<int> (sound->layers.size()))
        return;

    // §9.5: raw weights from the pad parameters, or the layer's override (VEL-15), then mode and law.
    const auto& refs = parameters.pads[static_cast<size_t> (pad)];
    const auto& layerBlend = config.layerBlend[static_cast<size_t> (layer)];
    BlendInput input;
    input.mode = config.blendMode;
    input.law = config.blendLaw;
    input.numMics = std::min (static_cast<int> (sound->mics.size()), maxMicsPerSound);
    for (int m = 0; m < input.numMics; ++m)
    {
        const auto s = config.micSlot[static_cast<size_t> (m)];
        input.sign[static_cast<size_t> (m)] = config.polarity[static_cast<size_t> (m)];
        if (s < 0)
            continue;
        input.available[static_cast<size_t> (m)] = true;
        input.raw[static_cast<size_t> (m)] =
            layerBlend.overridden ? layerBlend.raw[static_cast<size_t> (s)]
                                  : parameterValue (refs.micWeight[static_cast<size_t> (s)], s == 0 ? 1.0f : 0.0f);
    }
    input.covariance =
        config.covariance.valid ? &config.covariance : &sound->layers[static_cast<size_t> (layer)].covariance;

    const auto blend = computeBlend (input);
    const auto level =
        dbToGain (parameterValue (refs.level, 0.0f)) * dbToGain (parameterValue (parameters.masterLevel, 0.0f));
    for (int m = 0; m < input.numMics; ++m)
        if (const auto s = config.micSlot[static_cast<size_t> (m)]; s >= 0)
            targets[static_cast<size_t> (s)] =
                blend.amplitude[static_cast<size_t> (m)] * config.polarity[static_cast<size_t> (m)] * level;
}

void DrumEngine::process (juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi, bool transportPlaying,
                          bool offline) noexcept
{
    const auto numSamples = output.getNumSamples();
    if (output.getNumChannels() == 0 || voices.empty())
        return;

    float* outL = output.getWritePointer (0);
    float* outR = output.getNumChannels() > 1 ? output.getWritePointer (1) : outL;
    juce::FloatVectorOperations::clear (outL, numSamples);
    if (outR != outL)
        juce::FloatVectorOperations::clear (outR, numSamples);

    snapshot = store.acquire();

    // VEL-11: reset round robins on kit load and on transport start.
    if (snapshot->seed != roundRobinSeed)
    {
        roundRobinSeed = snapshot->seed;
        resetRoundRobins (roundRobinSeed);
    }
    if (transportPlaying && ! wasPlaying && snapshot->resetRoundRobinOnPlay)
        resetRoundRobins (roundRobinSeed);
    wasPlaying = transportPlaying;

    const auto quality = offline ? offlineQuality.load() : realtimeQuality.load();

    // Auditions from the GUI land at the start of the block.
    {
        const auto scope = auditionFifo.read (auditionFifo.getNumReady());
        auto play = [this] (int start, int size)
        {
            for (int i = start; i < start + size; ++i)
                noteOn (auditionQueue[static_cast<size_t> (i)].first, -1,
                        auditionQueue[static_cast<size_t> (i)].second);
        };
        play (scope.startIndex1, scope.blockSize1);
        play (scope.startIndex2, scope.blockSize2);
    }

    // Render up to each MIDI event, then handle it: events start exactly on their sample (ENG-19).
    int position = 0;
    for (const auto metadata : midi)
    {
        const auto eventPosition = std::clamp (metadata.samplePosition, 0, numSamples);
        if (eventPosition > position)
        {
            renderRange (outL + position, outR + position, eventPosition - position, quality);
            position = eventPosition;
        }
        handle (metadata.getMessage());
    }
    if (position < numSamples)
        renderRange (outL + position, outR + position, numSamples - position, quality);

    if (outR == outL) // mono output: the sum was rendered twice into one channel
        juce::FloatVectorOperations::multiply (outL, 0.5f, numSamples);

    int active = 0;
    for (const auto& voice : voices)
        active += voice.isActive() ? 1 : 0;
    activeVoiceCount.store (active, std::memory_order_relaxed);
}

void DrumEngine::renderRange (float* outL, float* outR, int numSamples, InterpolationQuality quality) noexcept
{
    // Blocks larger than prepared are rendered in chunks (RT-06).
    while (numSamples > 0)
    {
        const auto n = std::min (numSamples, maxBlock);

        // Layers with a playing voice, per pad (bit l = layer l).
        std::array<std::uint32_t, numPads> live {};
        for (const auto& voice : voices)
            if (voice.isActive())
                live[static_cast<size_t> (voice.getPad())] |= 1u << voice.getLayer();

        std::array<float, 8> targets {};
        for (int p = 0; p < numPads; ++p)
            for (int l = 0; l < maxLayers; ++l)
                if ((live[static_cast<size_t> (p)] & (1u << l)) != 0)
                {
                    computeTargets (p, l, targets);
                    auto& ramps = blendGain[static_cast<size_t> (p)][static_cast<size_t> (l)];
                    for (size_t s = 0; s < ramps.size(); ++s)
                        ramps[s].setTarget (targets[s], rampSamples);
                }

        for (auto& voice : voices)
            if (voice.isActive())
            {
                SlotGains gains;
                const auto& ramps =
                    blendGain[static_cast<size_t> (voice.getPad())][static_cast<size_t> (voice.getLayer())];
                for (size_t s = 0; s < ramps.size(); ++s)
                    gains.ramp[s] = &ramps[s];
                voice.render (outL, outR, n, gains, quality, envelopeScratch.data(), gainScratch.data());
            }

        for (int p = 0; p < numPads; ++p)
            for (int l = 0; l < maxLayers; ++l)
                if ((live[static_cast<size_t> (p)] & (1u << l)) != 0)
                    for (auto& ramp : blendGain[static_cast<size_t> (p)][static_cast<size_t> (l)])
                        ramp.elapsed = std::min (ramp.elapsed + n, ramp.length);

        outL += n;
        outR += n;
        numSamples -= n;
    }
}

void DrumEngine::handle (const juce::MidiMessage& message) noexcept
{
    if (message.isNoteOn())
    {
        const auto note = message.getNoteNumber();
        const auto channel = message.getChannel();
        const auto mask = snapshot->padsForNote[static_cast<size_t> (note)];
        for (int p = 0; p < numPads; ++p)
            if ((mask & (1u << p)) != 0)
            {
                const auto padChannel = snapshot->pads[static_cast<size_t> (p)].midiChannel;
                if (padChannel == 0 || padChannel == channel)
                    noteOn (p, note, message.getVelocity());
            }
    }
    else if (message.isNoteOff()) // includes note-on with velocity 0 (ENG-20)
        noteOff (message.getNoteNumber(), message.getChannel());
    else if (message.isAllSoundOff())
    {
        for (auto& voice : voices)
            voice.fadeOut (static_cast<int> (allSoundOffMs * 0.001 * sampleRate));
    }
    else if (message.isAllNotesOff())
    {
        for (auto& voice : voices)
            if (voice.isActive() && voice.isGated())
                voice.release();
    }
}

void DrumEngine::noteOff (int note, int channel) noexcept
{
    for (auto& voice : voices)
    {
        if (! voice.isActive() || ! voice.isGated() || voice.getNote() != note)
            continue;
        const auto padChannel = snapshot->pads[static_cast<size_t> (voice.getPad())].midiChannel;
        if (padChannel == 0 || padChannel == channel)
            voice.release();
    }
}

Voice* DrumEngine::allocateVoice() noexcept
{
    int playing = 0;
    Voice* free = nullptr;
    for (auto& voice : voices)
    {
        if (! voice.isActive())
        {
            if (free == nullptr)
                free = &voice;
        }
        else if (! voice.isFading())
            ++playing;
    }

    // Voice limit (ENG-16): fade out the quietest playing voice (oldest on ties); it keeps a slot while it fades.
    if (playing >= voiceLimit)
    {
        Voice* victim = nullptr;
        for (auto& voice : voices)
            if (voice.isActive() && ! voice.isFading() &&
                (victim == nullptr || voice.loudness() < victim->loudness() ||
                 (juce::exactlyEqual (voice.loudness(), victim->loudness()) && voice.getAge() < victim->getAge())))
                victim = &voice;
        if (victim != nullptr)
            victim->fadeOut (static_cast<int> (stealFadeMs.load() * 0.001 * sampleRate));
    }

    if (free != nullptr)
        return free;

    // Every slot busy, even the overflow: cut the voice that is closest to the end of its fade.
    Voice* nearlyDone = nullptr;
    for (auto& voice : voices)
        if (voice.isFading() && (nearlyDone == nullptr || voice.getFadeGain() < nearlyDone->getFadeGain()))
            nearlyDone = &voice;
    if (nearlyDone == nullptr)
        return nullptr;
    nearlyDone->kill();
    return nearlyDone;
}

void DrumEngine::noteOn (int pad, int note, int velocity) noexcept
{
    const auto& config = snapshot->pads[static_cast<size_t> (pad)];
    auto& padActivity = activity[static_cast<size_t> (pad)];
    padActivity.velocity.store (velocity, std::memory_order_relaxed);
    padActivity.triggers.fetch_add (1, std::memory_order_relaxed);

    const auto* sound = config.sound.get();
    if (sound == nullptr)
        return;

    // One layer, or two inside a crossfade zone (VEL-13).
    const auto mapped = config.velocity.map (velocity);
    std::array<std::pair<int, float>, 2> parts {};
    int numParts = 0;
    for (const auto& [layer, gain] :
         { std::pair { mapped.layer, mapped.gain }, std::pair { mapped.layer2, mapped.gain2 } })
        if (layer >= 0 && layer < static_cast<int> (sound->layers.size()) &&
            ! sound->layers[static_cast<size_t> (layer)].rr.empty() && gain > 0.0f)
            parts[static_cast<size_t> (numParts++)] = { layer, gain };
    if (numParts == 0)
        return;

    const auto stealSamples = static_cast<int> (stealFadeMs.load() * 0.001 * sampleRate);

    // Choke groups (ENG-17): other pads of the group fade with *their* choke time; self-choke makes a pad mono.
    for (auto& voice : voices)
    {
        if (! voice.isActive() || voice.isFading())
            continue;
        const auto other = voice.getPad();
        const auto& otherConfig = snapshot->pads[static_cast<size_t> (other)];
        const bool chokedByGroup = config.chokeGroup > 0 && other != pad && otherConfig.chokeGroup == config.chokeGroup;
        const bool chokedBySelf = other == pad && config.selfChoke;
        if (chokedByGroup || chokedBySelf)
            voice.fadeOut (static_cast<int> (otherConfig.chokeMs * 0.001f * static_cast<float> (sampleRate)));
    }

    // Polyphony per pad (ENG-15): the oldest voices of the pad make room.
    int padVoices = 0;
    for (const auto& voice : voices)
        padVoices += (voice.isActive() && ! voice.isFading() && voice.getPad() == pad) ? 1 : 0;
    while (padVoices + numParts > std::max (1, config.polyphony))
    {
        Voice* oldest = nullptr;
        for (auto& voice : voices)
            if (voice.isActive() && ! voice.isFading() && voice.getPad() == pad &&
                (oldest == nullptr || voice.getAge() < oldest->getAge()))
                oldest = &voice;
        if (oldest == nullptr)
            break;
        oldest->fadeOut (stealSamples);
        --padVoices;
    }

    for (int i = 0; i < numParts; ++i)
        startVoice (pad, note, parts[static_cast<size_t> (i)].first, parts[static_cast<size_t> (i)].second);
}

void DrumEngine::startVoice (int pad, int note, int layerIndex, float velocityGain) noexcept
{
    const auto& config = snapshot->pads[static_cast<size_t> (pad)];
    const auto* sound = config.sound.get();
    const auto& layer = sound->layers[static_cast<size_t> (layerIndex)];

    auto& rrState = roundRobin[static_cast<size_t> (pad)][static_cast<size_t> (layerIndex)];
    const auto take = rrState.next (static_cast<int> (layer.rr.size()), config.roundRobin);
    const auto& hit = layer.rr[static_cast<size_t> (take)];

    // A layer that starts sounding from silence starts at its target gains, not with a fade-in (ENG-02).
    if (! layerIsSounding (pad, layerIndex))
        snapGains (pad, layerIndex);

    auto* voice = allocateVoice();
    if (voice == nullptr)
        return;

    const auto& refs = parameters.pads[static_cast<size_t> (pad)];
    const auto semitones = parameterValue (refs.tune, 0.0f) + parameterValue (refs.fine, 0.0f) / 100.0f;

    VoiceStart start;
    start.sound = sound;
    start.hit = &hit;
    start.pad = pad;
    start.layer = layerIndex;
    start.note = note;
    start.sampleRate = sampleRate;
    start.increment = hit.sampleRate / sampleRate;
    if (! juce::exactlyEqual (semitones, 0.0f))
        start.increment *= std::pow (2.0, static_cast<double> (semitones) / 12.0);

    // Every offset that is not per mic is applied to the voice (PH-05): where the hit starts (the trimmed pre-roll,
    // or with Tight timing a fixed pre-roll before the onset, PH-13) plus the pad's Start.
    const bool tight = config.tightTiming || config.velocity.crossfadeWidth > 0.0f; // VEL-14
    const auto hitStart = tight ? static_cast<double> (hit.onset) - config.preRollMs * 0.001 * hit.sampleRate
                                : static_cast<double> (hit.startTrim);
    start.base = hitStart + parameterValue (refs.start, 0.0f) * 0.001 * hit.sampleRate;

    bool allInteger = juce::exactlyEqual (start.increment, 1.0);
    for (size_t m = 0; m < maxMicsPerSound; ++m)
    {
        start.slot[m] = config.micSlot[m];
        if (m >= sound->mics.size())
        {
            start.slot[m] = -1;
            continue;
        }
        const auto& info = sound->mics[m];
        const auto& mic = hit.mics[m];

        double align = 0.0; // PH-07..10: a positive offset advances a mic that heard the hit later
        if (config.alignment == AlignmentMode::library)
            align = info.alignSamples;
        else if (config.alignment == AlignmentMode::custom)
            align = config.customAlign[m];

        start.origin[m] = start.base + mic.correctionOffset + align;
        start.gain[m] = velocityGain * info.trimGain * static_cast<float> (info.polarity) * mic.correctionGain;
        allInteger = allInteger && (! mic.present || isInteger (start.origin[m]));
    }
    start.direct = allInteger;

    start.gated = config.trigger == TriggerMode::gate;
    start.attackMs = parameterValue (refs.attack, 0.0f);
    start.holdMs = config.holdMs;
    const auto decay = parameterValue (refs.decay, params::decayOffSeconds);
    start.decaySeconds = params::isDecayOff (decay) ? -1.0f : decay;
    start.releaseMs = config.releaseMs;
    start.age = nextAge++;

    voice->start (start);
}
} // namespace drumblend::engine
