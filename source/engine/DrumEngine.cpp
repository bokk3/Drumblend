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
    updateSlotTargets();
    rampSamples = static_cast<juce::int64> (gainRampSeconds * sampleRate);
    for (size_t p = 0; p < slotGain.size(); ++p)
        for (size_t s = 0; s < 8; ++s)
            slotGain[p][s].snap (slotTarget[p][s]); // ramps start at the target (ENG-02)

    roundRobinSeed = snapshot->seed;
    resetRoundRobins (roundRobinSeed);
    wasPlaying = false;
    activeVoiceCount = 0;
}

bool DrumEngine::padIsSounding (int pad) const noexcept
{
    for (const auto& voice : voices)
        if (voice.isActive() && voice.getPad() == pad)
            return true;
    return false;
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

void DrumEngine::updateSlotTargets() noexcept
{
    // Per pad and kit mic slot: normalised weight (Linked mode, MIX-03) x pad level x master.
    // Weights are normalised over the mics the pad's sound actually has (LIB-01). Blend laws are M3.
    const auto master = dbToGain (parameterValue (parameters.masterLevel, 0.0f));
    for (int p = 0; p < numPads; ++p)
    {
        const auto& pad = snapshot->pads[static_cast<size_t> (p)];
        auto& targets = slotTarget[static_cast<size_t> (p)];
        targets.fill (0.0f);
        if (pad.sound == nullptr)
            continue;

        const auto& refs = parameters.pads[static_cast<size_t> (p)];
        float sum = 0.0f;
        for (const auto s : pad.micSlot)
            if (s >= 0)
                sum += std::max (0.0f, parameterValue (refs.micWeight[static_cast<size_t> (s)], s == 0 ? 1.0f : 0.0f));
        if (sum <= 0.0f)
            continue;

        const auto level = dbToGain (parameterValue (refs.level, 0.0f)) * master;
        for (const auto s : pad.micSlot)
            if (s >= 0)
                targets[static_cast<size_t> (s)] =
                    std::max (0.0f, parameterValue (refs.micWeight[static_cast<size_t> (s)], s == 0 ? 1.0f : 0.0f)) /
                    sum * level;
    }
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
        updateSlotTargets();

        std::array<SlotGains, numPads> gains;
        for (size_t p = 0; p < gains.size(); ++p)
            for (size_t s = 0; s < 8; ++s)
            {
                slotGain[p][s].setTarget (slotTarget[p][s], rampSamples);
                gains[p].ramp[s] = &slotGain[p][s];
            }

        for (auto& voice : voices)
            if (voice.isActive())
                voice.render (outL, outR, n, gains[static_cast<size_t> (voice.getPad())], quality,
                              envelopeScratch.data(), gainScratch.data());

        for (auto& pad : slotGain)
            for (auto& ramp : pad)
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

    const auto mapped = config.velocity.map (velocity);
    if (mapped.layer < 0 || mapped.layer >= static_cast<int> (sound->layers.size()))
        return;
    const auto& layer = sound->layers[static_cast<size_t> (mapped.layer)];
    if (layer.rr.empty())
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

    // Polyphony per pad (ENG-15): the oldest voice of the pad makes room.
    int padVoices = 0;
    Voice* oldest = nullptr;
    for (auto& voice : voices)
        if (voice.isActive() && ! voice.isFading() && voice.getPad() == pad)
        {
            ++padVoices;
            if (oldest == nullptr || voice.getAge() < oldest->getAge())
                oldest = &voice;
        }
    if (padVoices >= std::max (1, config.polyphony) && oldest != nullptr)
        oldest->fadeOut (stealSamples);

    auto& rrState = roundRobin[static_cast<size_t> (pad)][static_cast<size_t> (mapped.layer)];
    const auto take = rrState.next (static_cast<int> (layer.rr.size()), config.roundRobin);
    const auto& hit = layer.rr[static_cast<size_t> (take)];

    // A pad that starts sounding from silence starts at its target gains, not with a fade-in (ENG-02).
    if (! padIsSounding (pad))
    {
        updateSlotTargets();
        for (size_t s = 0; s < 8; ++s)
            slotGain[static_cast<size_t> (pad)][s].snap (slotTarget[static_cast<size_t> (pad)][s]);
    }

    auto* voice = allocateVoice();
    if (voice == nullptr)
        return;

    const auto& refs = parameters.pads[static_cast<size_t> (pad)];
    const auto semitones = parameterValue (refs.tune, 0.0f) + parameterValue (refs.fine, 0.0f) / 100.0f;

    VoiceStart start;
    start.sound = sound;
    start.hit = &hit;
    start.pad = pad;
    start.note = note;
    start.sampleRate = sampleRate;
    start.increment = hit.sampleRate / sampleRate;
    if (! juce::exactlyEqual (semitones, 0.0f))
        start.increment *= std::pow (2.0, static_cast<double> (semitones) / 12.0);

    // Every offset that is not per mic is applied to the voice (PH-05): pre-roll trim and the pad's Start.
    start.base = static_cast<double> (hit.startTrim) + parameterValue (refs.start, 0.0f) * 0.001 * hit.sampleRate;

    const bool aligned = config.alignment == AlignmentMode::library;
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
        start.origin[m] = start.base + mic.correctionOffset + (aligned ? info.alignSamples : 0.0);
        start.gain[m] = mapped.gain * info.trimGain * static_cast<float> (info.polarity) * mic.correctionGain;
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
