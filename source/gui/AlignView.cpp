#include "gui/AlignView.h"

#include "PluginProcessor.h"
#include "engine/Blend.h"
#include "gui/Theme.h"
#include "state/BlendCommands.h"

namespace drumblend
{
namespace
{
constexpr double preRollMs = 2.0;      // shown before the onset (§10.5 window starts 2 ms before)
constexpr double correlationMs = 30.0; // GUI-31 window
constexpr double marginMs = 25.0;      // audio kept around the window for offsets up to +-20 ms (D-0026)
constexpr int nameWidth = 96;
constexpr int polarityWidth = 28;
constexpr int offsetWidth = 150;
constexpr int correlationWidth = 96;
} // namespace

AlignView::AlignView (EditorContext& c)
    : context (c)
{
    setTitle (strings::viewAlign);
    setTooltip (strings::tipWaveform);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    juce::StringArray padNames;
    for (int p = 0; p < 16; ++p)
        padNames.add (juce::String (p + 1));
    padBox = std::make_unique<ChoiceBox> (
        strings::pad, padNames, [this] { return context.getSelectedPad(); }, [this] (int i) { context.selectPad (i); });
    layerBox = std::make_unique<ChoiceBox> (
        strings::layer, juce::StringArray { strings::loudestLayer }, [this] { return layerChoice + 1; },
        [this] (int i)
        {
            layerChoice = i - 1;
            reload();
        });
    takeBox = std::make_unique<ChoiceBox> (
        strings::take, juce::StringArray { "1" }, [this] { return take; },
        [this] (int i)
        {
            take = i;
            reload();
        });
    refBox = std::make_unique<ChoiceBox> (
        strings::refMic, juce::StringArray {}, [this] { return referenceMic; },
        [this] (int i)
        {
            referenceMic = i;
            updateDerived();
        });
    refBox->setTooltip (strings::tipRefMic);
    padBox->setTooltip (strings::tipAlignPad);
    layerBox->setTooltip (strings::tipAlignLayer);
    takeBox->setTooltip (strings::tipAlignTake);
    alignByBox = std::make_unique<ChoiceBox> (
        strings::alignBy, juce::StringArray { strings::byCorrelation, strings::byOnset }, nullptr, nullptr);
    alignByBox->setSelectedId (1, juce::dontSendNotification);
    alignByBox->setTooltip (strings::tipAlignBy);
    for (auto* box : { padBox.get(), layerBox.get(), takeBox.get(), refBox.get(), alignByBox.get() })
        addAndMakeVisible (*box);

    for (auto* b : { &asRecordedButton, &libraryButton, &customButton })
    {
        b->setClickingTogglesState (false);
        b->setTooltip (strings::tipAlignMode);
        addAndMakeVisible (*b);
    }
    asRecordedButton.onClick = [this]
    { context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::alignment, "asRecorded"); };
    libraryButton.onClick = [this]
    { context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::alignment, "library"); };
    customButton.onClick = [this] { ensureCustom(); };

    autoAlignButton.setTooltip (strings::tipAutoAlign);
    autoAlignButton.onClick = [this] { runAutoAlign(); };
    resetButton.setTooltip (strings::tipResetToLibrary);
    resetButton.onClick = [this]
    {
        const auto pad = context.getSelectedPad();
        context.kit.setPadProperty (pad, state::kitIds::alignment, "library");
        for (const auto& mic : context.kit.getPadMics (pad))
            context.kit.setMicPolarityFlipped (pad, mic.id, false);
        confidenceText = {};
    };
    overlayButton.setClickingTogglesState (true);
    overlayButton.setTooltip (strings::tipOverlay);
    overlayButton.onClick = [this]
    {
        overlay = overlayButton.getToggleState();
        resized();
        repaint();
    };

    auto play = [this] (int soloMic, bool asRecorded)
    {
        if (sound == nullptr)
            return;
        state::PadPreview preview;
        preview.pad = context.getSelectedPad();
        preview.layer = displayedLayer();
        preview.roundRobin = take;
        preview.velocity = sound->layers[static_cast<size_t> (preview.layer)].velHi;
        preview.soloMic = soloMic;
        preview.asRecorded = asRecorded;
        context.processor.getPreviews().previewPad (preview);
    };
    playSumButton.setTooltip (strings::tipAuditionSum);
    playSumButton.onClick = [play] { play (-1, false); };
    playRefButton.setTooltip (strings::tipRefOnly);
    playRefButton.onClick = [this, play] { play (referenceMic, false); };
    playAButton.setTooltip (strings::tipAb);
    playAButton.setToggleState (true, juce::dontSendNotification);
    playAButton.onClick = [this, play]
    {
        playAButton.setToggleState (true, juce::dontSendNotification);
        playBButton.setToggleState (false, juce::dontSendNotification);
        play (-1, false);
    };
    playBButton.setTooltip (strings::tipAb);
    playBButton.onClick = [this, play]
    {
        playAButton.setToggleState (false, juce::dontSendNotification);
        playBButton.setToggleState (true, juce::dontSendNotification);
        play (-1, true);
    };

    FunctionSource::Spec zoomSpec;
    zoomSpec.name = strings::zoom;
    zoomSpec.range = { 5.0f, 30.0f };
    zoomSpec.defaultValue = 15.0f;
    zoomSpec.get = [this] { return zoomMs; };
    zoomSpec.set = [this] (float v)
    {
        zoomMs = v;
        updateDerived();
    };
    zoomSpec.toText = [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; };
    zoom.setSource (std::make_unique<FunctionSource> (std::move (zoomSpec)));
    zoom.setLabel (strings::zoom);
    zoom.setTooltip (strings::tipZoom);

    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &autoAlignButton, &resetButton, &overlayButton, &zoom, &playSumButton, &playRefButton, &playAButton,
             &playBButton, &smartLabel, &confidenceLabel })
        addAndMakeVisible (comp);
    styleCaption (smartLabel, theme::textBody);
    styleCaption (confidenceLabel, theme::textBody);
    styleCaption (emptyLabel, theme::textBody, juce::Justification::centred);
    emptyLabel.setText (strings::alignNoSound, juce::dontSendNotification);
    addChildComponent (emptyLabel);

    context.addListener (this);
    reload();
}

AlignView::~AlignView()
{
    context.removeListener (this);
    pool.removeAllJobs (true, 30000);
}

int AlignView::displayedLayer() const
{
    if (sound == nullptr || sound->layers.empty())
        return 0;
    if (juce::isPositiveAndBelow (layerChoice, static_cast<int> (sound->layers.size())))
        return layerChoice;
    int loudest = 0;
    for (size_t l = 0; l < sound->layers.size(); ++l)
        if (sound->layers[l].velHi >= sound->layers[static_cast<size_t> (loudest)].velHi)
            loudest = static_cast<int> (l);
    return loudest;
}

void AlignView::kitChanged()
{
    if (context.kit.getPadSound (context.getSelectedPad()) != sound)
        reload();
    else
        updateOffsets();
}

void AlignView::reload()
{
    const auto pad = context.getSelectedPad();
    sound = context.kit.getPadSound (pad);
    traces.clear();
    polarityButtons.clear();
    if (sound == nullptr || sound->layers.empty())
    {
        emptyLabel.setVisible (true);
        refreshControls();
        repaint();
        return;
    }
    emptyLabel.setVisible (false);

    const auto& layer = sound->layers[static_cast<size_t> (displayedLayer())];
    take = juce::jlimit (0, std::max (0, static_cast<int> (layer.rr.size()) - 1), take);
    if (layer.rr.empty())
        return;
    const auto& hit = layer.rr[static_cast<size_t> (take)];
    rate = hit.sampleRate;
    if (! juce::isPositiveAndBelow (referenceMic, static_cast<int> (sound->mics.size())))
        referenceMic = sound->referenceMic;

    const auto mics = context.kit.getPadMics (pad);
    const auto margin = (marginMs + preRollMs) * 0.001 * rate;
    const auto first = static_cast<double> (hit.onset) - margin;
    const auto count = static_cast<int> ((correlationMs + marginMs + preRollMs) * 0.001 * rate + margin);
    for (size_t m = 0; m < sound->mics.size(); ++m)
    {
        const auto& audio = hit.mics[m];
        Trace t;
        t.mic = static_cast<int> (m);
        t.id = sound->mics[m].id;
        t.slot = m < mics.size() ? mics[m].slot : -1;
        t.name =
            juce::isPositiveAndBelow (t.slot, 8) ? context.micSlots()[static_cast<size_t> (t.slot)].shortName : t.id;
        t.colour = context.micColour (t.slot);
        t.firstSample = first;
        t.correction = audio.correctionOffset;
        t.samples.assign (static_cast<size_t> (count), 0.0f);
        if (audio.present)
        {
            const auto gain =
                sound->mics[m].trimGain * static_cast<float> (sound->mics[m].polarity) * audio.correctionGain;
            const auto channels = audio.numChannels();
            for (int i = 0; i < count; ++i)
            {
                const auto index = static_cast<juce::int64> (first) + i;
                if (index < 0 || index >= audio.length)
                    continue;
                float v = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                    v += audio.sample (ch, index);
                t.samples[static_cast<size_t> (i)] = gain * v / static_cast<float> (std::max (1, channels));
            }
        }
        traces.push_back (std::move (t));

        auto button = std::make_unique<juce::TextButton> (strings::polarityShort);
        button->setClickingTogglesState (true);
        button->setTooltip (strings::tipMicPolarity);
        button->onClick = [this, id = sound->mics[m].id, b = button.get()]
        {
            ensureCustom();
            context.kit.setMicPolarityFlipped (context.getSelectedPad(), id, b->getToggleState());
        };
        addAndMakeVisible (*button);
        polarityButtons.push_back (std::move (button));
    }
    refreshControls();
    updateOffsets();
    resized();
}

void AlignView::updateOffsets()
{
    if (sound == nullptr)
    {
        refreshControls();
        return;
    }
    const auto pad = context.getSelectedPad();
    const auto offsets = context.kit.getEffectiveAlignment (pad);
    const auto padSign = static_cast<bool> (context.kit.getPadProperty (pad, state::kitIds::polarity)) ? -1.0f : 1.0f;
    for (size_t i = 0; i < traces.size(); ++i)
    {
        auto& t = traces[i];
        t.offset = offsets[static_cast<size_t> (t.mic)];
        const auto flipped = context.kit.isMicPolarityFlipped (pad, t.id);
        t.sign = padSign * (flipped ? -1.0f : 1.0f);
        polarityButtons[i]->setToggleState (flipped, juce::dontSendNotification);
    }
    refreshControls();
    updateDerived();
}

float AlignView::sampleAt (const Trace& t, double tau) const
{
    if (traces.empty() || sound == nullptr)
        return 0.0f;
    const auto& ref =
        traces[static_cast<size_t> (juce::jlimit (0, static_cast<int> (traces.size()) - 1, referenceMic))];
    const auto& layer = sound->layers[static_cast<size_t> (displayedLayer())];
    const auto onset = static_cast<double> (layer.rr[static_cast<size_t> (take)].onset);
    // The engine reads mic m at origin_m + t, origin_m = base + correction_m + offset_m (PH-10): relative to the
    // reference's onset, mic m plays file sample onset + (c_m + o_m) - (c_ref + o_ref) + tau.
    const auto position = onset + (t.correction + t.offset) - (ref.correction + ref.offset) + tau - t.firstSample;
    const auto i = static_cast<int> (std::floor (position));
    if (i < 0 || i + 1 >= static_cast<int> (t.samples.size()))
        return 0.0f;
    const auto frac = static_cast<float> (position - i);
    const auto a = t.samples[static_cast<size_t> (i)];
    const auto b = t.samples[static_cast<size_t> (i + 1)];
    return t.sign * (a + (b - a) * frac);
}

void AlignView::updateDerived()
{
    smartLabel.setText ({}, juce::dontSendNotification);
    if (sound == nullptr || traces.empty())
    {
        repaint();
        return;
    }
    const auto pad = context.getSelectedPad();
    const auto layer = displayedLayer();

    // GUI-31: zero-lag correlation vs the reference, 0-30 ms after the onset.
    const auto& ref =
        traces[static_cast<size_t> (juce::jlimit (0, static_cast<int> (traces.size()) - 1, referenceMic))];
    const auto window = static_cast<int> (correlationMs * 0.001 * rate);
    for (auto& t : traces)
    {
        double xy = 0.0, xx = 0.0, yy = 0.0;
        for (int i = 0; i < window; ++i)
        {
            const auto x = static_cast<double> (sampleAt (ref, i));
            const auto y = static_cast<double> (sampleAt (t, i));
            xy += x * y;
            xx += x * x;
            yy += y * y;
        }
        t.correlation = xx > 0.0 && yy > 0.0 ? static_cast<float> (xy / std::sqrt (xx * yy)) : 0.0f;
    }

    // The blend sum and Smart's gain for this layer (§9.3, §9.4), as the engine computes them.
    engine::BlendInput input;
    input.mode = context.kit.getPadProperty (pad, state::kitIds::blendMode).toString() == "free"
                     ? engine::BlendMode::free
                     : engine::BlendMode::linked;
    input.law = engine::blendLawFromString (context.kit.getPadProperty (pad, state::kitIds::blendLaw).toString(),
                                            sound->defaultBlendLaw);
    input.numMics = static_cast<int> (std::min<size_t> (traces.size(), engine::maxMicsPerSound));
    const auto raw = state::blend::getLayerWeights (context.parameters, context.kit, pad, layer);
    for (int m = 0; m < input.numMics; ++m)
    {
        const auto& t = traces[static_cast<size_t> (m)];
        input.available[static_cast<size_t> (m)] = t.slot >= 0;
        input.raw[static_cast<size_t> (m)] = t.slot >= 0 ? raw[static_cast<size_t> (t.slot)] : 0.0f;
        input.sign[static_cast<size_t> (m)] = t.sign;
    }
    const auto covariance = context.kit.getCovariance (pad, layer);
    input.covariance = &covariance;
    const auto blend = engine::computeBlend (input);
    smartActive = input.mode == engine::BlendMode::linked && input.law == engine::BlendLaw::smart;
    smartGainDb = juce::Decibels::gainToDecibels (blend.smartGain);

    const auto pre = preRollMs * 0.001 * rate;
    const auto length = static_cast<int> ((preRollMs + correlationMs) * 0.001 * rate);
    sum.assign (static_cast<size_t> (length), 0.0f);
    for (int i = 0; i < length; ++i)
    {
        float v = 0.0f;
        for (int m = 0; m < input.numMics; ++m)
            v += blend.amplitude[static_cast<size_t> (m)] * sampleAt (traces[static_cast<size_t> (m)], i - pre);
        sum[static_cast<size_t> (i)] = v;
    }

    smartLabel.setText (smartActive ? strings::smartGain + juce::String (smartGainDb >= 0.0f ? "+" : "") +
                                          juce::String (smartGainDb, 1) + " dB"
                                    : juce::String(),
                        juce::dontSendNotification);
    juce::String statusNote = confidenceText.isNotEmpty() ? strings::lowConfidence + confidenceText
                                                          : juce::String (strings::lowConfidenceNone);
    if (! sound->asRecordedAvailable)
        statusNote = juce::String (strings::asRecordedUnavailable) +
                     (confidenceText.isNotEmpty() ? juce::String ("  |  ") + strings::lowConfidence + confidenceText
                                                  : juce::String());
    confidenceLabel.setText (statusNote, juce::dontSendNotification);
    repaint();
}

void AlignView::refreshControls()
{
    padBox->clear (juce::dontSendNotification);
    for (int p = 0; p < 16; ++p)
        padBox->addItem (juce::String (p + 1) + " " + context.padName (p), p + 1);
    padBox->refresh();

    layerBox->clear (juce::dontSendNotification);
    layerBox->addItem (strings::loudestLayer, 1);
    takeBox->clear (juce::dontSendNotification);
    refBox->clear (juce::dontSendNotification);
    if (sound != nullptr)
    {
        for (size_t l = 0; l < sound->layers.size(); ++l)
            layerBox->addItem ("L" + juce::String (static_cast<int> (l) + 1) + " " + sound->layers[l].name,
                               static_cast<int> (l) + 2);
        const auto& layer = sound->layers[static_cast<size_t> (displayedLayer())];
        for (size_t r = 0; r < layer.rr.size(); ++r)
            takeBox->addItem ("Take " + juce::String (static_cast<int> (r) + 1), static_cast<int> (r) + 1);
        for (size_t m = 0; m < traces.size(); ++m)
            refBox->addItem ("Ref: " + traces[m].name, static_cast<int> (m) + 1);
    }
    layerBox->refresh();
    takeBox->refresh();
    refBox->refresh();

    const auto mode = context.kit.getPadProperty (context.getSelectedPad(), state::kitIds::alignment).toString();
    asRecordedButton.setToggleState (mode == "asRecorded", juce::dontSendNotification);
    libraryButton.setToggleState (mode == "library", juce::dontSendNotification);
    customButton.setToggleState (mode == "custom", juce::dontSendNotification);
    const auto enabled = sound != nullptr;
    const auto asRecordedOk = enabled && sound->asRecordedAvailable; // IMP-16
    for (juce::Component* comp :
         std::initializer_list<juce::Component*> { &autoAlignButton, &resetButton, &playSumButton, &playRefButton,
                                                   &playAButton, &libraryButton, &customButton })
        comp->setEnabled (enabled && ! aligning);
    asRecordedButton.setEnabled (asRecordedOk && ! aligning);
    playBButton.setEnabled (asRecordedOk && ! aligning);
    asRecordedButton.setTooltip (asRecordedOk || ! enabled ? strings::tipAlignMode : strings::asRecordedUnavailable);
    playBButton.setTooltip (asRecordedOk || ! enabled ? strings::tipAb : strings::asRecordedUnavailable);
    autoAlignButton.setButtonText (aligning ? strings::aligning : strings::autoAlign);
}

void AlignView::ensureCustom()
{
    const auto pad = context.getSelectedPad();
    if (sound == nullptr || context.kit.getPadProperty (pad, state::kitIds::alignment).toString() == "custom")
        return;
    // Switching to Custom keeps every offset as it is (setMicAlignment copies the current ones).
    const auto offsets = context.kit.getEffectiveAlignment (pad);
    context.kit.setMicAlignment (pad, sound->mics[static_cast<size_t> (referenceMic)].id,
                                 offsets[static_cast<size_t> (referenceMic)]);
}

void AlignView::runAutoAlign()
{
    if (sound == nullptr || aligning)
        return;
    aligning = true;
    refreshControls();
    const auto pad = context.getSelectedPad();
    const auto layer = layerChoice;
    const auto by = alignByBox->getSelectedId() == 2 ? engine::AlignBy::onset : engine::AlignBy::correlation;
    const auto ref = referenceMic;
    auto* kit = &context.kit;
    pool.addJob (
        [kit, pad, layer, by, ref, safe = juce::Component::SafePointer<AlignView> (this)]
        {
            const auto analysis = kit->autoAlign (pad, layer, by, ref); // §10.5, in the background (D-0028)
            juce::MessageManager::callAsync (
                [safe, analysis]
                {
                    if (safe == nullptr)
                        return;
                    safe->aligning = false;
                    juce::StringArray low;
                    for (size_t m = 0; m < analysis.mics.size() && m < safe->traces.size(); ++m)
                        if (! analysis.mics[m].applied)
                            low.add (safe->traces[m].name + " (" + juce::String (analysis.mics[m].confidence, 2) + ")");
                    safe->confidenceText = low.joinIntoString (", ");
                    safe->updateOffsets();
                });
        });
}

double AlignView::pixelsPerSample() const
{
    const auto w = waveArea (rowBounds (0)).getWidth();
    return static_cast<double> (w) / std::max (1.0, (preRollMs + static_cast<double> (zoomMs)) * 0.001 * rate);
}

juce::Rectangle<int> AlignView::rowsArea() const
{
    return getLocalBounds().reduced (12).withTrimmedTop (72).withTrimmedBottom (40);
}

juce::Rectangle<int> AlignView::rowBounds (int row) const
{
    auto area = rowsArea().withTrimmedTop (16);
    const auto rows = static_cast<int> (traces.size()) + 1;
    const auto h = std::min (156, area.getHeight() / std::max (1, rows));
    return { area.getX(), area.getY() + row * h, area.getWidth(), h - 4 };
}

juce::Rectangle<int> AlignView::waveArea (juce::Rectangle<int> row) const
{
    return row.withTrimmedLeft (nameWidth).withTrimmedRight (polarityWidth + offsetWidth + correlationWidth + 12);
}

int AlignView::traceAt (juce::Point<int> p) const
{
    for (int i = 0; i < static_cast<int> (traces.size()); ++i)
        if (waveArea (rowBounds (i)).contains (p))
            return i;
    return -1;
}

void AlignView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);
    if (traces.empty())
        return;

    const auto pps = pixelsPerSample();
    const auto pre = preRollMs * 0.001 * rate;
    const auto visible = (preRollMs + static_cast<double> (zoomMs)) * 0.001 * rate;

    // Common scale, so level differences between the mics stay visible.
    float peak = 1.0e-6f;
    for (const auto& t : traces)
        for (int i = 0; i < static_cast<int> (visible); i += 2)
            peak = std::max (peak, std::abs (sampleAt (t, i - pre)));

    // Time axis: every 5 ms, onset at 0.
    {
        const auto wave = waveArea (rowBounds (0));
        g.setFont (theme::font (theme::textSmall));
        for (double ms = 0.0; ms <= zoomMs + 0.01; ms += 5.0)
        {
            const auto x = static_cast<float> (wave.getX() + (ms * 0.001 * rate + pre) * pps);
            g.setColour (theme::textSecondary);
            g.drawText (juce::String (juce::roundToInt (ms)) + " ms",
                        juce::Rectangle<float> (x - 24.0f, static_cast<float> (rowsArea().getY()), 48.0f, 14.0f),
                        juce::Justification::centred);
        }
    }

    auto drawTrace = [&] (juce::Rectangle<int> area, auto&& valueAt, juce::Colour colour, float scale, bool glow)
    {
        juce::Path strokePath;
        juce::Path fillPath;
        const auto mid = static_cast<float> (area.getCentreY());
        const auto half = static_cast<float> (area.getHeight()) * 0.44f;
        for (int x = 0; x < area.getWidth(); ++x)
        {
            const auto tau = x / pps - pre;
            const auto px = static_cast<float> (area.getX() + x);
            const auto py = mid - juce::jlimit (-1.0f, 1.0f, valueAt (tau) / scale) * half;
            if (x == 0)
            {
                strokePath.startNewSubPath (px, py);
                fillPath.startNewSubPath (px, mid);
                fillPath.lineTo (px, py);
            }
            else
            {
                strokePath.lineTo (px, py);
                fillPath.lineTo (px, py);
            }
        }
        fillPath.lineTo (static_cast<float> (area.getRight() - 1), mid);
        fillPath.closeSubPath();

        // Translucent oscilloscope fill under the waveform + crisp glowing stroke.
        g.setColour (colour.withAlpha (glow ? 0.16f : 0.11f));
        g.fillPath (fillPath);
        if (glow)
        {
            g.setColour (colour.withAlpha (0.24f));
            g.strokePath (strokePath,
                          juce::PathStrokeType (3.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (colour);
        g.strokePath (strokePath,
                      juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };

    auto drawWaveBackground = [&] (juce::Rectangle<int> area)
    {
        theme::drawWell (g, area.toFloat(), 5.0f);
        // Subtle vertical ms gridlines inside oscilloscope well.
        g.setColour (theme::line.withAlpha (0.35f));
        const auto stepMs = zoomMs <= 10.0f ? 2.0 : 5.0;
        for (double ms = stepMs; ms <= zoomMs; ms += stepMs)
        {
            const auto gx = static_cast<float> (area.getX() + (pre + ms * 0.001 * rate) * pps);
            if (gx < static_cast<float> (area.getRight()) - 2.0f)
                g.drawVerticalLine (juce::roundToInt (gx), static_cast<float> (area.getY() + 2),
                                    static_cast<float> (area.getBottom() - 2));
        }
        g.setColour (theme::line.withAlpha (0.75f));
        g.drawHorizontalLine (area.getCentreY(), static_cast<float> (area.getX() + 1),
                              static_cast<float> (area.getRight() - 1));
        const auto onsetX = static_cast<float> (area.getX() + pre * pps);
        g.setColour (theme::accent.withAlpha (0.20f));
        g.fillRect (onsetX - 1.5f, static_cast<float> (area.getY() + 1), 3.0f,
                    static_cast<float> (area.getHeight() - 2));
        g.setColour (theme::accent.withAlpha (0.7f));
        g.drawVerticalLine (juce::roundToInt (onsetX), static_cast<float> (area.getY() + 1),
                            static_cast<float> (area.getBottom() - 1));
    };

    const auto n = static_cast<int> (traces.size());
    juce::Rectangle<int> overlayArea;
    if (overlay)
    {
        overlayArea = waveArea (rowBounds (0)).getUnion (waveArea (rowBounds (n - 1)));
        drawWaveBackground (overlayArea);
    }

    for (int i = 0; i < n; ++i)
    {
        const auto& t = traces[static_cast<size_t> (i)];
        const auto row = rowBounds (i);
        // Luminous vertical mic bar + label.
        const auto chip = row.withWidth (5).toFloat().reduced (0.0f, 6.0f);
        theme::drawGlow (g, chip.getCentre(), 10.0f, t.colour, 0.35f);
        g.setColour (t.colour);
        g.fillRoundedRectangle (chip, 2.5f);
        g.setColour (theme::textPrimary);
        g.setFont (theme::semiBoldFont (theme::textBody));
        g.drawText (t.name + (i == referenceMic ? juce::String (" (") + strings::ref + ")" : juce::String()),
                    row.withTrimmedLeft (12).withWidth (nameWidth - 12), juce::Justification::centredLeft, true);

        const auto wave = waveArea (row);
        if (! overlay)
            drawWaveBackground (wave);
        drawTrace (
            overlay ? overlayArea : wave, [this, &t] (double tau) { return sampleAt (t, tau); },
            t.colour.withAlpha (i == dragTrace ? 1.0f : 0.92f), peak, i == dragTrace);

        // Offset (tabular mono) and colour-coded correlation pill badge.
        auto right = row.withTrimmedLeft (wave.getRight() - row.getX() + 4 + polarityWidth + 6);
        const auto& ref = traces[static_cast<size_t> (referenceMic)];
        const auto relative = t.offset - ref.offset;
        const auto ms = relative / rate * 1000.0;
        g.setColour (theme::textPrimary);
        g.setFont (theme::monoFont (10.5f));
        g.drawText (juce::String (strings::offsetMs) + " " + (ms >= 0.0 ? "+" : "") + juce::String (ms, 3) + " ms (" +
                        (relative >= 0.0 ? "+" : "") + juce::String (relative, 1) + " smp)",
                    right.removeFromLeft (offsetWidth), juce::Justification::centredLeft);

        const auto corr = t.correlation;
        const auto corrBox =
            right.removeFromLeft (correlationWidth).withSizeKeepingCentre (correlationWidth - 6, 20).toFloat();
        const auto corrCol = corr < 0.0f ? theme::error : (corr >= 0.7f ? theme::meterGreen : theme::warning);
        g.setColour (corrCol.withAlpha (0.14f));
        g.fillRoundedRectangle (corrBox, 5.0f);
        g.setColour (corrCol.withAlpha (0.55f));
        g.drawRoundedRectangle (corrBox, 5.0f, 0.9f);
        g.setColour (corr < 0.0f ? theme::error : theme::textPrimary);
        g.setFont (theme::monoFont (10.5f, true));
        g.drawText (juce::String (strings::correlation) + " " + juce::String (corr, 2) +
                        (corr < 0.0f ? juce::String (" ") + strings::polarityHint : juce::String()),
                    corrBox, juce::Justification::centred);
    }

    // Sum of the blend (luminous amber oscilloscope trace).
    const auto sumRow = rowBounds (n);
    const auto sumChip = sumRow.withWidth (5).toFloat().reduced (0.0f, 6.0f);
    theme::drawGlow (g, sumChip.getCentre(), 10.0f, theme::accent, 0.4f);
    g.setColour (theme::accent);
    g.fillRoundedRectangle (sumChip, 2.5f);
    g.setColour (theme::accentBright);
    g.setFont (theme::semiBoldFont (theme::textBody));
    g.drawText (strings::sumTrace, sumRow.withTrimmedLeft (12).withWidth (nameWidth - 12),
                juce::Justification::centredLeft);
    const auto sumWave = waveArea (sumRow);
    drawWaveBackground (sumWave);
    float sumPeak = 1.0e-6f;
    for (const auto v : sum)
        sumPeak = std::max (sumPeak, std::abs (v));
    drawTrace (
        sumWave,
        [this, pre] (double tau)
        {
            const auto i = static_cast<int> (tau + pre);
            return juce::isPositiveAndBelow (i, static_cast<int> (sum.size())) ? sum[static_cast<size_t> (i)] : 0.0f;
        },
        theme::accentBright, std::max (peak, sumPeak), true);
}

void AlignView::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto row1 = area.removeFromTop (26);
    auto place = [] (juce::Component& comp, juce::Rectangle<int>& row, int width)
    { comp.setBounds (row.removeFromLeft (width).reduced (2, 1)); };
    place (*padBox, row1, 150);
    place (*layerBox, row1, 120);
    place (*takeBox, row1, 90);
    row1.removeFromLeft (10);
    place (asRecordedButton, row1, 100);
    place (libraryButton, row1, 80);
    place (customButton, row1, 80);
    row1.removeFromLeft (10);
    place (*refBox, row1, 126);

    area.removeFromTop (8);
    auto row2 = area.removeFromTop (26);
    place (autoAlignButton, row2, 100);
    place (*alignByBox, row2, 140);
    place (resetButton, row2, 120);
    row2.removeFromLeft (12);
    place (zoom, row2, 180);
    place (overlayButton, row2, 80);
    row2.removeFromLeft (12);
    place (playAButton, row2, 90);
    place (playBButton, row2, 110);

    auto footer = getLocalBounds().reduced (12).removeFromBottom (28);
    place (playSumButton, footer, 90);
    place (playRefButton, footer, 110);
    footer.removeFromLeft (16);
    smartLabel.setBounds (footer.removeFromLeft (180));
    confidenceLabel.setBounds (footer);

    emptyLabel.setBounds (rowsArea());
    for (size_t i = 0; i < polarityButtons.size(); ++i)
    {
        const auto row = rowBounds (static_cast<int> (i));
        const auto wave = waveArea (row);
        polarityButtons[i]->setBounds (
            juce::Rectangle<int> (wave.getRight() + 4, row.getCentreY() - 11, polarityWidth, 22));
    }
}

void AlignView::mouseMove (const juce::MouseEvent& e)
{
    const auto t = traceAt (e.getPosition());
    setMouseCursor (t >= 0 && t != referenceMic ? juce::MouseCursor::LeftRightResizeCursor
                                                : juce::MouseCursor::NormalCursor);
}

void AlignView::mouseDown (const juce::MouseEvent& e)
{
    dragTrace = -1;
    auto t = traceAt (e.getPosition());
    if (overlay && t >= 0)
    {
        // Overlay: the trace whose curve is nearest to the click.
        const auto area =
            waveArea (rowBounds (0)).getUnion (waveArea (rowBounds (static_cast<int> (traces.size()) - 1)));
        const auto tau =
            (e.position.x - static_cast<float> (area.getX())) / pixelsPerSample() - preRollMs * 0.001 * rate;
        float best = std::numeric_limits<float>::max();
        for (int i = 0; i < static_cast<int> (traces.size()); ++i)
        {
            const auto d = std::abs (sampleAt (traces[static_cast<size_t> (i)], tau) -
                                     (static_cast<float> (area.getCentreY()) - e.position.y) /
                                         (static_cast<float> (area.getHeight()) * 0.45f));
            if (i != referenceMic && d < best)
            {
                best = d;
                t = i;
            }
        }
    }
    if (t < 0 || t == referenceMic)
        return; // the reference stays put; the others move against it
    dragTrace = t;
    dragStartOffset = traces[static_cast<size_t> (t)].offset;
    dragStartX = e.position.x;
    repaint();
}

void AlignView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragTrace < 0)
        return;
    const auto fine = e.mods.isShiftDown() ? 0.1 : 1.0; // Shift = sub-sample
    const auto samples = static_cast<double> (e.position.x - dragStartX) / pixelsPerSample() * fine;
    // Dragging right = the mic plays later = a smaller start offset (PH-10). Resolution 0.01 sample (PH-09).
    const auto offset = std::round ((dragStartOffset - samples) * 100.0) / 100.0;
    context.kit.setMicAlignment (context.getSelectedPad(), traces[static_cast<size_t> (dragTrace)].id, offset);
}

void AlignView::mouseUp (const juce::MouseEvent&)
{
    dragTrace = -1;
    repaint();
}
} // namespace drumblend
