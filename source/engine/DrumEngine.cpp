#include "engine/DrumEngine.h"

#include "state/Parameters.h"

#include <algorithm>
#include <cmath>

namespace drumblend::engine
{
namespace
{
constexpr double gainRampSeconds = 0.010; // ENG-02
constexpr double muteRampSeconds = 0.005; // MXR-08
constexpr float allSoundOffMs = 5.0f;     // ENG-21

float dbToGain (float db) noexcept
{
    return db <= params::faderMinDb ? 0.0f : std::pow (10.0f, db / 20.0f);
}

bool isInteger (double value) noexcept
{
    return juce::exactlyEqual (value, std::floor (value));
}

bool isOn (std::atomic<float>* p) noexcept
{
    return p != nullptr && p->load (std::memory_order_relaxed) >= 0.5f;
}

bool settled (const GainRamp& ramp) noexcept
{
    return ramp.elapsed >= ramp.length;
}

// Ramp value for output sample i of the current block (the same convention as the voice gains).
float rampValue (const GainRamp& ramp, int i) noexcept
{
    return static_cast<float> (ramp.valueAt (ramp.elapsed + i + 1));
}

void advance (GainRamp& ramp, int numSamples) noexcept
{
    ramp.elapsed = std::min (ramp.elapsed + numSamples, ramp.length);
}

void setRamp (GainRamp& ramp, float target, juce::int64 length, bool snap) noexcept
{
    if (snap)
        ramp.snap (target);
    else
        ramp.setTarget (target, length);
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
    for (auto* scratch : { &envelopeScratch, &gainScratch, &padMono, &padLeft, &padRight, &mainLeft, &mainRight })
        scratch->assign (static_cast<size_t> (maxBlock), 0.0f);

    snapshot = store.acquire();
    rampSamples = static_cast<juce::int64> (gainRampSeconds * sampleRate);
    muteRampSamples = static_cast<juce::int64> (muteRampSeconds * sampleRate);
    const auto muteSolo = readMuteSolo();
    for (int p = 0; p < numPads; ++p)
    {
        for (int l = 0; l < maxLayers; ++l)
            snapGains (p, l); // ramps start at the target (ENG-02)
        setPadTargets (p, muteSolo, true);
    }
    masterGain.snap (masterTarget());
    masterLoudness.prepare (sampleRate);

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

bool DrumEngine::padIsSounding (int pad) const noexcept
{
    for (const auto& voice : voices)
        if (voice.isActive() && voice.getPad() == pad)
            return true;
    return false;
}

MuteSolo DrumEngine::readMuteSolo() const noexcept
{
    MuteSolo state;
    for (int p = 0; p < numPads; ++p)
    {
        const auto& refs = parameters.pads[static_cast<size_t> (p)];
        state.padMute |= static_cast<std::uint16_t> (isOn (refs.mute) ? 1u << p : 0u);
        state.padSolo |= static_cast<std::uint16_t> (isOn (refs.solo) ? 1u << p : 0u);
    }
    // Slots no loaded sound uses are inert (PAR-06): their mute or solo changes nothing.
    const auto used = snapshot != nullptr ? snapshot->usedMicSlots : 0u;
    for (int m = 0; m < numMicSlots; ++m)
    {
        if ((used & (1u << m)) == 0)
            continue;
        const auto& refs = parameters.mics[static_cast<size_t> (m)];
        state.micMute |= static_cast<std::uint8_t> (isOn (refs.mute) ? 1u << m : 0u);
        state.micSolo |= static_cast<std::uint8_t> (isOn (refs.solo) ? 1u << m : 0u);
    }
    return state;
}

void DrumEngine::setPadTargets (int pad, const MuteSolo& muteSolo, bool snap) noexcept
{
    auto& mutes = muteGain[static_cast<size_t> (pad)];
    for (int m = 0; m < numMicSlots; ++m)
        setRamp (mutes[static_cast<size_t> (m)], isAudible (muteSolo, pad, m) ? 1.0f : 0.0f, muteRampSamples, snap);

    const auto& refs = parameters.pads[static_cast<size_t> (pad)];
    const auto pan = std::clamp (parameterValue (refs.pan, 0.0f) / 100.0f, -1.0f, 1.0f);
    const auto mono = panGains (pan, panLaw.load (std::memory_order_relaxed));
    const auto stereo = balanceGains (pan);
    auto& c = channelRamps[static_cast<size_t> (pad)];
    setRamp (c.panLeft, mono.left, rampSamples, snap);
    setRamp (c.panRight, mono.right, rampSamples, snap);
    setRamp (c.balanceLeft, stereo.left, rampSamples, snap);
    setRamp (c.balanceRight, stereo.right, rampSamples, snap);
    setRamp (c.width, std::clamp (parameterValue (refs.width, 100.0f), 0.0f, 200.0f) / 100.0f, rampSamples, snap);
}

float DrumEngine::masterTarget() const noexcept
{
    return dbToGain (parameterValue (parameters.masterLevel, 0.0f));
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
        // MEM-09 / MEM-11 / MXR-06: missing or purged mics are absent (blend renormalises and purged stays silent).
        const bool purged = (snapshot->purgedMicSlots & (1u << s)) != 0;
        if (purged || ! sound->mics[static_cast<size_t> (m)].loaded)
            continue;
        input.available[static_cast<size_t> (m)] = true;
        input.raw[static_cast<size_t> (m)] =
            layerBlend.overridden ? layerBlend.raw[static_cast<size_t> (s)]
                                  : parameterValue (refs.micWeight[static_cast<size_t> (s)], s == 0 ? 1.0f : 0.0f);
    }
    input.covariance =
        config.covariance.valid ? &config.covariance : &sound->layers[static_cast<size_t> (layer)].covariance;

    const auto blend = computeBlend (input);
    const auto level = dbToGain (parameterValue (refs.level, 0.0f));
    for (int m = 0; m < input.numMics; ++m)
        if (const auto s = config.micSlot[static_cast<size_t> (m)]; s >= 0 && input.available[static_cast<size_t> (m)])
        {
            const auto vca = dbToGain (parameterValue (parameters.mics[static_cast<size_t> (s)].level, 0.0f));
            targets[static_cast<size_t> (s)] =
                blend.amplitude[static_cast<size_t> (m)] * config.polarity[static_cast<size_t> (m)] * level * vca;
        }
}

void DrumEngine::process (const OutputBuses& outputs, int numSamples, const juce::MidiBuffer& midi,
                          bool transportPlaying, bool offline) noexcept
{
    for (const auto& bus : outputs)
        if (bus.left != nullptr)
        {
            juce::FloatVectorOperations::clear (bus.left, numSamples);
            if (bus.right != bus.left)
                juce::FloatVectorOperations::clear (bus.right, numSamples);
        }
    if (outputs[0].left == nullptr || voices.empty() || numSamples <= 0)
        return;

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
            renderRange (outputs, position, eventPosition - position, quality);
            position = eventPosition;
        }
        // RT-01: skip SysEx / messages > 3 bytes before getMessage(), which calls malloc for > 8 bytes.
        if (metadata.numBytes > 0 && metadata.numBytes <= 3)
            handle (metadata.getMessage());
    }
    if (position < numSamples)
        renderRange (outputs, position, numSamples - position, quality);

    int active = 0;
    for (const auto& voice : voices)
        active += voice.isActive() ? 1 : 0;
    activeVoiceCount.store (active, std::memory_order_relaxed);
}

void DrumEngine::renderRange (const OutputBuses& outputs, int offset, int numSamples,
                              InterpolationQuality quality) noexcept
{
    // Blocks larger than prepared are rendered in chunks (RT-06).
    while (numSamples > 0)
    {
        const auto n = std::min (numSamples, maxBlock);

        // Layers with a playing voice, per pad (bit l = layer l).
        std::array<std::uint32_t, numPads> live {};
        std::array<std::uint32_t, numPads> liveCurrent {};
        bool anyLive = false;
        for (auto& voice : voices)
            if (voice.isActive())
            {
                const auto p = static_cast<size_t> (voice.getPad());
                const auto l = static_cast<size_t> (voice.getLayer());
                live[p] |= 1u << l;
                anyLive = true;
                // ENG-31: when a pad's sound changes or clears, ringing voices hold their last mic gains.
                if (voice.getSound() != snapshot->pads[p].sound.get())
                    voice.freezeGains (blendGain[p][l]);
                else
                    liveCurrent[p] |= 1u << l;
            }

        // While nothing plays, the master snaps (like every other gain of a silent channel).
        if (anyLive)
            masterGain.setTarget (masterTarget(), rampSamples);
        else
        {
            masterGain.snap (masterTarget());
            offset += n;
            numSamples -= n;
            continue;
        }

        const auto muteSolo = readMuteSolo();
        std::array<float, 8> targets {};
        for (int p = 0; p < numPads; ++p)
        {
            if (live[static_cast<size_t> (p)] == 0)
                continue;
            setPadTargets (p, muteSolo, false);
            for (int l = 0; l < maxLayers; ++l)
                if ((liveCurrent[static_cast<size_t> (p)] & (1u << l)) != 0)
                {
                    computeTargets (p, l, targets);
                    auto& ramps = blendGain[static_cast<size_t> (p)][static_cast<size_t> (l)];
                    for (size_t s = 0; s < ramps.size(); ++s)
                        ramps[s].setTarget (targets[s], rampSamples);
                }
        }

        juce::FloatVectorOperations::clear (mainLeft.data(), n);
        juce::FloatVectorOperations::clear (mainRight.data(), n);

        // One pad channel at a time: its voices into the mono/stereo sums, then pan, width and routing.
        for (int p = 0; p < numPads; ++p)
        {
            if (live[static_cast<size_t> (p)] == 0)
                continue;

            juce::FloatVectorOperations::clear (padMono.data(), n);
            juce::FloatVectorOperations::clear (padLeft.data(), n);
            juce::FloatVectorOperations::clear (padRight.data(), n);
            PadSums sums { padMono.data(), padLeft.data(), padRight.data() };

            SlotGains gains;
            for (size_t s = 0; s < gains.mute.size(); ++s)
                gains.mute[s] = &muteGain[static_cast<size_t> (p)][s];
            for (auto& voice : voices)
                if (voice.isActive() && voice.getPad() == p)
                {
                    if (voice.isGainsFrozen())
                    {
                        for (size_t s = 0; s < gains.ramp.size(); ++s)
                            gains.ramp[s] = &voice.getFrozenGain (s);
                    }
                    else
                    {
                        const auto& ramps = blendGain[static_cast<size_t> (p)][static_cast<size_t> (voice.getLayer())];
                        for (size_t s = 0; s < ramps.size(); ++s)
                            gains.ramp[s] = &ramps[s];
                    }
                    voice.render (sums, n, gains, quality, envelopeScratch.data(), gainScratch.data());
                }

            mixChannel (p, sums, n);
            padMeters[static_cast<size_t> (p)].add (padLeft.data(), padRight.data(), n);

            // MXR-10/11: an aux bus the host has not enabled falls back to Main.
            const auto bus = snapshot->pads[static_cast<size_t> (p)].output;
            if (bus > 0 && bus < numOutputBuses && outputs[static_cast<size_t> (bus)].left != nullptr)
            {
                const auto& out = outputs[static_cast<size_t> (bus)];
                if (out.right == out.left)
                    for (int i = 0; i < n; ++i)
                        out.left[offset + i] +=
                            0.5f * (padLeft[static_cast<size_t> (i)] + padRight[static_cast<size_t> (i)]);
                else
                {
                    juce::FloatVectorOperations::add (out.left + offset, padLeft.data(), n);
                    juce::FloatVectorOperations::add (out.right + offset, padRight.data(), n);
                }
            }
            else
            {
                juce::FloatVectorOperations::add (mainLeft.data(), padLeft.data(), n);
                juce::FloatVectorOperations::add (mainRight.data(), padRight.data(), n);
            }
        }

        for (int p = 0; p < numPads; ++p)
        {
            if (live[static_cast<size_t> (p)] == 0)
                continue;
            for (int l = 0; l < maxLayers; ++l)
                if ((liveCurrent[static_cast<size_t> (p)] & (1u << l)) != 0)
                    for (auto& ramp : blendGain[static_cast<size_t> (p)][static_cast<size_t> (l)])
                        advance (ramp, n);
            for (auto& ramp : muteGain[static_cast<size_t> (p)])
                advance (ramp, n);
            auto& c = channelRamps[static_cast<size_t> (p)];
            for (auto* ramp : { &c.panLeft, &c.panRight, &c.balanceLeft, &c.balanceRight, &c.width })
                advance (*ramp, n);
        }

        // Master fader on Main only (MXR-10). A mono Main gets the average of left and right.
        if (! settled (masterGain) || ! juce::exactlyEqual (masterGain.target, 1.0))
            for (int i = 0; i < n; ++i)
            {
                const auto g = rampValue (masterGain, i);
                mainLeft[static_cast<size_t> (i)] *= g;
                mainRight[static_cast<size_t> (i)] *= g;
            }
        advance (masterGain, n);
        masterMeter.add (mainLeft.data(), mainRight.data(), n);
        masterLoudness.add (mainLeft.data(), mainRight.data(), n);

        const auto& main = outputs[0];
        if (main.right == main.left)
            for (int i = 0; i < n; ++i)
                main.left[offset + i] = 0.5f * (mainLeft[static_cast<size_t> (i)] + mainRight[static_cast<size_t> (i)]);
        else
        {
            juce::FloatVectorOperations::copy (main.left + offset, mainLeft.data(), n);
            juce::FloatVectorOperations::copy (main.right + offset, mainRight.data(), n);
        }

        offset += n;
        numSamples -= n;
    }
}

void DrumEngine::mixChannel (int pad, PadSums& sums, int numSamples) noexcept
{
    const auto& c = channelRamps[static_cast<size_t> (pad)];
    float* left = sums.left;
    float* right = sums.right;

    if (sums.hasStereo)
    {
        // Width (MXR-04): M/S on the stereo mics; 100 % leaves them untouched (bit-exact).
        if (! settled (c.width) || ! juce::exactlyEqual (c.width.target, 1.0))
            for (int i = 0; i < numSamples; ++i)
            {
                const auto mid = 0.5f * (left[i] + right[i]);
                const auto side = 0.5f * (left[i] - right[i]) * rampValue (c.width, i);
                left[i] = mid + side;
                right[i] = mid - side;
            }

        // Balance (MXR-03).
        const bool unity = settled (c.balanceLeft) && settled (c.balanceRight) &&
                           juce::exactlyEqual (c.balanceLeft.target, 1.0) &&
                           juce::exactlyEqual (c.balanceRight.target, 1.0);
        if (! unity)
            for (int i = 0; i < numSamples; ++i)
            {
                left[i] *= rampValue (c.balanceLeft, i);
                right[i] *= rampValue (c.balanceRight, i);
            }
    }

    // Pan law on the mono mics (MXR-02), added to the stereo result.
    if (sums.hasMono)
    {
        const float* mono = sums.mono;
        if (settled (c.panLeft) && settled (c.panRight))
        {
            const auto l = static_cast<float> (c.panLeft.target);
            const auto r = static_cast<float> (c.panRight.target);
            if (sums.hasStereo)
                for (int i = 0; i < numSamples; ++i)
                {
                    left[i] += mono[i] * l;
                    right[i] += mono[i] * r;
                }
            else
                for (int i = 0; i < numSamples; ++i)
                {
                    left[i] = mono[i] * l;
                    right[i] = mono[i] * r;
                }
        }
        else
            for (int i = 0; i < numSamples; ++i)
            {
                left[i] += mono[i] * rampValue (c.panLeft, i);
                right[i] += mono[i] * rampValue (c.panRight, i);
            }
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

    // Voice limit (ENG-16): fade out the quietest playing voice (envelope * velocity gain * pad level; oldest on ties);
    // it keeps a slot while it fades.
    if (playing >= voiceLimit)
    {
        auto voiceScore = [this] (const Voice& v) noexcept
        {
            const auto p = v.getPad();
            const auto padLevel = juce::isPositiveAndBelow (p, numPads)
                                      ? dbToGain (parameterValue (parameters.pads[static_cast<size_t> (p)].level, 0.0f))
                                      : 1.0f;
            return v.loudness() * padLevel;
        };
        Voice* victim = nullptr;
        float victimScore = 0.0f;
        for (auto& voice : voices)
            if (voice.isActive() && ! voice.isFading())
            {
                const auto score = voiceScore (voice);
                if (victim == nullptr || score < victimScore ||
                    (juce::exactlyEqual (score, victimScore) && voice.getAge() < victim->getAge()))
                {
                    victim = &voice;
                    victimScore = score;
                }
            }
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

    // One layer, or two inside a crossfade zone (VEL-13), with MEM-09 fallbacks when a layer failed to load:
    // missing layer -> nearest loaded layer (preferring the softer one), velocity gain unchanged; nothing loaded ->
    // note ignored.
    const auto mapped = config.velocity.map (velocity);
    padActivity.shapedVelocity.store (config.velocity.shaped[static_cast<size_t> (std::clamp (velocity, 0, 127))],
                                      std::memory_order_relaxed);
    const auto numLayers = static_cast<int> (sound->layers.size());
    auto resolveLoadedLayer = [&] (int target) noexcept -> int
    {
        if (target < 0 || numLayers <= 0)
            return -1;
        const auto clamped = std::clamp (target, 0, numLayers - 1);
        if (sound->layers[static_cast<size_t> (clamped)].hasLoadedHit())
            return clamped;
        for (int dist = 1; dist < numLayers; ++dist)
        {
            if (clamped - dist >= 0 && sound->layers[static_cast<size_t> (clamped - dist)].hasLoadedHit())
                return clamped - dist; // prefer softer on ties (MEM-09)
            if (clamped + dist < numLayers && sound->layers[static_cast<size_t> (clamped + dist)].hasLoadedHit())
                return clamped + dist;
        }
        return -1;
    };

    std::array<std::pair<int, float>, 2> parts {};
    int numParts = 0;
    for (const auto& [layer, gain] :
         { std::pair { mapped.layer, mapped.gain }, std::pair { mapped.layer2, mapped.gain2 } })
    {
        if (layer < 0 || gain <= 0.0f)
            continue;
        const auto resolved = resolveLoadedLayer (layer);
        if (resolved < 0)
            continue;
        if (numParts > 0 && parts[0].first == resolved)
            parts[0].second += gain;
        else
            parts[static_cast<size_t> (numParts++)] = { resolved, gain };
    }
    padActivity.layer.store (numParts > 0 ? parts[0].first : -1, std::memory_order_relaxed);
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
    const auto numTakes = static_cast<int> (layer.rr.size());
    if (numTakes <= 0)
        return;
    int take = config.forcedRoundRobin >= 0 ? std::min (config.forcedRoundRobin, numTakes - 1)
                                            : rrState.next (numTakes, config.roundRobin);
    // MEM-09: missing RR -> another loaded RR of the same layer.
    if (! layer.rr[static_cast<size_t> (take)].loaded || layer.rr[static_cast<size_t> (take)].length <= 0)
    {
        int fallback = -1;
        for (int offset = 1; offset < numTakes; ++offset)
        {
            const auto candidate = (take + offset) % numTakes;
            if (layer.rr[static_cast<size_t> (candidate)].loaded &&
                layer.rr[static_cast<size_t> (candidate)].length > 0)
            {
                fallback = candidate;
                break;
            }
        }
        if (fallback < 0)
            return;
        take = fallback;
    }
    const auto& hit = layer.rr[static_cast<size_t> (take)];

    // A layer (or a whole pad channel) that starts sounding from silence starts at its target gains, not with a
    // fade-in (ENG-02).
    if (! layerIsSounding (pad, layerIndex))
        snapGains (pad, layerIndex);
    if (! padIsSounding (pad))
        setPadTargets (pad, readMuteSolo(), true);
    if (std::none_of (voices.begin(), voices.end(), [] (const Voice& v) { return v.isActive(); }))
        masterGain.snap (masterTarget());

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
        if (start.slot[m] >= 0 && (snapshot->purgedMicSlots & (1u << start.slot[m])) != 0)
        {
            start.slot[m] = -1; // MEM-11 / MXR-06: purged mic stays silent even if weight/VCA is raised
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
