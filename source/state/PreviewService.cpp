#include "state/PreviewService.h"

#include "state/BlendCommands.h"

namespace drumblend::state
{
namespace
{
double rms (const juce::AudioBuffer<float>& audio)
{
    double sum = 0.0;
    for (int c = 0; c < audio.getNumChannels(); ++c)
        for (int i = 0; i < audio.getNumSamples(); ++i)
            sum += static_cast<double> (audio.getSample (c, i)) * audio.getSample (c, i);
    const auto n = audio.getNumChannels() * audio.getNumSamples();
    return n > 0 ? std::sqrt (sum / n) : 0.0;
}
} // namespace

PreviewService::PreviewService (KitManager& k, juce::AudioProcessorValueTreeState& p, engine::PreviewPlayer& pl)
    : kit (k)
    , parameters (p)
    , player (pl)
{
}

PreviewService::~PreviewService()
{
    cancelPendingUpdate();
    pool.removeAllJobs (true, 10000);
}

void PreviewService::setRenderSettings (double rate, engine::PanLaw law)
{
    std::lock_guard<std::mutex> guard (lock);
    sampleRate = rate > 0.0 ? rate : 48000.0;
    panLaw = law;
}

void PreviewService::previewPad (const PadPreview& preview)
{
    const auto sound = kit.getPadSound (preview.pad);
    if (sound == nullptr)
        return;

    engine::PreviewRequest request;
    request.sound = sound;
    request.velocity = preview.velocity;
    request.layer = preview.layer;
    request.roundRobin = preview.roundRobin;

    const auto pad = preview.pad;
    request.blendMode = kit.getPadProperty (pad, kitIds::blendMode).toString() == "free" ? engine::BlendMode::free
                                                                                         : engine::BlendMode::linked;
    request.blendLaw =
        engine::blendLawFromString (kit.getPadProperty (pad, kitIds::blendLaw).toString(), sound->defaultBlendLaw);
    request.tightTiming = static_cast<bool> (kit.getPadProperty (pad, kitIds::tightTiming)) ||
                          static_cast<int> (kit.getPadProperty (pad, kitIds::crossfade)) > 0;

    // The layer that will play: the requested one, or the first layer for the blend when it goes by velocity.
    const auto layerForBlend = preview.layer >= 0 ? preview.layer : 0;
    const auto weights = blend::getLayerWeights (parameters, kit, pad, layerForBlend);
    const auto mics = kit.getPadMics (pad);
    const auto padSign = static_cast<bool> (kit.getPadProperty (pad, kitIds::polarity)) ? -1.0f : 1.0f;
    for (size_t m = 0; m < mics.size() && m < request.raw.size(); ++m)
    {
        request.raw[m] = mics[m].slot >= 0 ? weights[static_cast<size_t> (mics[m].slot)] : 0.0f;
        request.polarity[m] = padSign * (kit.isMicPolarityFlipped (pad, mics[m].id) ? -1.0f : 1.0f);
    }
    request.alignment = engine::AlignmentMode::custom;
    request.customAlign = kit.getEffectiveAlignment (pad);
    request.covariance = kit.getCovariance (pad, layerForBlend);

    if (juce::isPositiveAndBelow (preview.soloMic, static_cast<int> (mics.size())))
    {
        // One mic alone: Linked at 100 % of that mic (no law or Smart gain changes a single mic).
        request.blendMode = engine::BlendMode::linked;
        request.raw.fill (0.0f);
        request.raw[static_cast<size_t> (preview.soloMic)] = 1.0f;
    }

    engine::PreviewRequest matchTo;
    if (preview.asRecorded)
    {
        matchTo = request; // level reference: the current alignment
        request.alignment = engine::AlignmentMode::asRecorded;
        request.covariance = {};
    }

    const auto t = ++ticket;
    pool.addJob ([this, request, matchTo, t] { render (request, matchTo, t); });
}

void PreviewService::previewSound (const SoundPreview& preview)
{
    const auto t = ++ticket;
    pool.addJob (
        [this, preview, t]
        {
            const auto key = preview.libraryRoot.getFullPathName() + "|" + preview.soundId;
            engine::SoundData::Ptr sound;
            {
                std::lock_guard<std::mutex> guard (lock);
                if (browserKey == key)
                    sound = browserSound;
            }
            if (sound == nullptr)
            {
                sound = kit.loadSound (preview.libraryRoot, preview.soundId);
                std::lock_guard<std::mutex> guard (lock);
                browserKey = key;
                browserSound = sound;
            }
            if (sound == nullptr || t != ticket.load())
                return;

            engine::PreviewRequest request;
            request.sound = sound;
            request.velocity = preview.velocity;
            request.layer = preview.layer;
            request.blendLaw = sound->defaultBlendLaw;
            const auto numMics = std::min (sound->mics.size(), request.raw.size());
            if (juce::isPositiveAndBelow (preview.soloMic, static_cast<int> (numMics)))
                request.raw[static_cast<size_t> (preview.soloMic)] = 1.0f;
            else
            {
                // The library's default blend (what a fresh pad plays).
                LibraryInfo info;
                kit.getLibrary (preview.libraryRoot, info);
                float total = 0.0f;
                for (size_t m = 0; m < numMics; ++m)
                {
                    const auto* mic = info.definition.findMic (sound->mics[m].id);
                    request.raw[m] = mic != nullptr ? mic->defaultWeight : 0.0f;
                    total += request.raw[m];
                }
                if (total <= 0.0f)
                    std::fill (request.raw.begin(), request.raw.begin() + static_cast<std::ptrdiff_t> (numMics), 1.0f);
            }
            render (request, {}, t);
        });
}

void PreviewService::previewLoaded (engine::SoundData::Ptr sound, int layer, int roundRobin, int soloMic)
{
    if (sound == nullptr || sound->layers.empty())
        return;
    engine::PreviewRequest request;
    request.sound = sound;
    request.layer = juce::jlimit (0, static_cast<int> (sound->layers.size()) - 1, layer);
    request.roundRobin = roundRobin;
    request.velocity = sound->layers[static_cast<size_t> (request.layer)].velHi;
    request.blendLaw = sound->defaultBlendLaw;
    const auto numMics = std::min (sound->mics.size(), request.raw.size());
    for (size_t m = 0; m < numMics; ++m)
        request.raw[m] = soloMic < 0 || static_cast<size_t> (soloMic) == m ? 1.0f : 0.0f;
    const auto t = ++ticket;
    pool.addJob ([this, request, t] { render (request, {}, t); });
}

void PreviewService::render (engine::PreviewRequest request, engine::PreviewRequest matchTo, std::uint32_t t)
{
    if (t != ticket.load())
        return; // superseded before it started
    double rate = 48000.0;
    {
        std::lock_guard<std::mutex> guard (lock);
        rate = sampleRate;
        request.panLaw = matchTo.panLaw = panLaw;
    }

    auto audio = engine::renderPreview (request, rate);
    if (matchTo.sound != nullptr)
    {
        // GUI-33: level-matched, so the A/B compares timing, not loudness.
        const auto reference = engine::renderPreview (matchTo, rate);
        if (const auto level = rms (audio); level > 1.0e-9)
            audio.applyGain (static_cast<float> (rms (reference) / level));
    }
    if (t != ticket.load() || audio.getNumSamples() == 0)
        return;

    {
        std::lock_guard<std::mutex> guard (lock);
        readyClip = new engine::PreviewClip (std::move (audio), rate);
    }
    triggerAsyncUpdate();
}

void PreviewService::handleAsyncUpdate()
{
    engine::PreviewClip::Ptr clip;
    {
        std::lock_guard<std::mutex> guard (lock);
        clip = std::move (readyClip);
        readyClip = nullptr;
        if (clip != nullptr)
            lastClip = clip;
    }
    if (clip == nullptr)
        return;
    ++clipCount;
    player.play (clip);
}

void PreviewService::stop()
{
    ++ticket;
    player.stop();
}

engine::PreviewClip::Ptr PreviewService::getLastClip() const
{
    std::lock_guard<std::mutex> guard (lock);
    return lastClip;
}

engine::SoundData::Ptr PreviewService::getLastPreviewSound() const
{
    std::lock_guard<std::mutex> guard (lock);
    return browserSound;
}

bool PreviewService::waitForIdle (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (timeoutMs);
    while (pool.getNumJobs() > 0 || isUpdatePending())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        if (isUpdatePending())
            handleUpdateNowIfNeeded();
        else
            juce::Thread::sleep (2);
    }
    return true;
}
} // namespace drumblend::state
