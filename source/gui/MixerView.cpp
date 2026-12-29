#include "gui/MixerView.h"

#include "PluginProcessor.h"
#include "engine/Blend.h"
#include "gui/Dialogs.h"
#include "gui/Theme.h"
#include "state/BlendCommands.h"
#include "state/Parameters.h"

namespace drumblend
{
namespace
{
constexpr float faderWheelDb = 0.5f; // GUI-22

// Alt/Option-click on a solo: this one on, every other one of the same kind off (MXR-08).
void exclusiveSolo (juce::AudioProcessorValueTreeState& parameters, const juce::StringArray& ids, int keep)
{
    for (int i = 0; i < ids.size(); ++i)
        if (auto* p = parameters.getParameter (ids[i]))
        {
            const auto target = i == keep ? 1.0f : 0.0f;
            if (juce::exactlyEqual (p->getValue(), target))
                continue;
            p->beginChangeGesture();
            p->setValueNotifyingHost (target);
            p->endChangeGesture();
        }
}

juce::StringArray padSoloIds()
{
    juce::StringArray ids;
    for (int p = 0; p < 16; ++p)
        ids.add (params::padId (p, params::pad::solo));
    return ids;
}

juce::StringArray micSoloIds()
{
    juce::StringArray ids;
    for (int m = 0; m < 8; ++m)
        ids.add (params::micId (m, params::mic::solo));
    return ids;
}

void styleSmallToggle (juce::TextButton& b)
{
    b.setClickingTogglesState (true);
    b.setConnectedEdges (0);
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
class PadStrip final : public juce::Component
{
public:
    PadStrip (EditorContext& c, int index)
        : context (c)
        , pad (index)
        , pan (ValueControl::Style::knob)
        , width (ValueControl::Style::knob)
        , fader (ValueControl::Style::fader)
        , polarity (strings::polarityShort)
        , mute (strings::mutedShort, theme::mute)
        , solo (strings::soloShort, theme::solo)
    {
        auto& parameters = context.parameters;
        auto p = [&parameters, this] (const char* suffix)
        { return parameters.getParameter (params::padId (pad, suffix)); };
        pan.setSource (std::make_unique<ParameterSource> (*p (params::pad::pan), 0.0f, true));
        width.setSource (std::make_unique<ParameterSource> (*p (params::pad::width)));
        fader.setSource (std::make_unique<ParameterSource> (*p (params::pad::level), faderWheelDb));
        pan.setTooltip (strings::tipPan);
        width.setTooltip (strings::tipWidth);
        fader.setTooltip (strings::tipFader);
        mute.bind (p (params::pad::mute));
        solo.bind (p (params::pad::solo));
        mute.setTooltip (strings::tipMute);
        solo.setTooltip (strings::tipSolo);
        solo.onAltClick = [this] { exclusiveSolo (context.parameters, padSoloIds(), pad); };
        polarity.setTooltip (strings::tipPadPolarity);
        polarity.setTitle (strings::tipPadPolarity);
        styleSmallToggle (polarity);
        polarity.onClick = [this]
        { context.kit.setPadProperty (pad, state::kitIds::polarity, polarity.getToggleState()); };

        juce::StringArray outputs { strings::outputMain };
        for (int bus = 1; bus < engine::numOutputBuses; ++bus)
            outputs.add ("A" + juce::String (bus + 1));
        output = std::make_unique<ChoiceBox> (
            strings::output, outputs,
            [this] { return static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::output)); },
            [this] (int i) { context.kit.setPadProperty (pad, state::kitIds::output, i); });
        output->setTooltip (strings::tipOutput);
        meter.setSource (&context.getPadMeter (pad));

        for (juce::Component* comp : std::initializer_list<juce::Component*> { output.get(), &pan, &width, &fader,
                                                                               &meter, &polarity, &mute, &solo })
            addAndMakeVisible (comp);
        setTitle ("Pad " + juce::String (pad + 1));
        refresh();
    }

    void setOptions (bool rack, bool isNarrow, int sharedRackHeight = -1)
    {
        showRack = rack;
        narrow = isNarrow;
        if (sharedRackHeight >= 0)
            uniformRackHeight = sharedRackHeight;
        for (auto& row : rackRows)
        {
            row.value->setVisible (showRack);
            row.polarity->setVisible (showRack && ! narrow);
        }
        resized();
    }

    void setSelected (bool s)
    {
        if (s != selected)
        {
            selected = s;
            repaint();
        }
    }

    int preferredRackHeight() const { return showRack ? static_cast<int> (rackRows.size()) * 14 + 4 : 0; }

    // Structure (which mics, names, stereo) after a kit change.
    void refresh()
    {
        name = context.padName (pad);
        colour = context.padColour (pad);
        output->refresh();
        polarity.setToggleState (static_cast<bool> (context.kit.getPadProperty (pad, state::kitIds::polarity)),
                                 juce::dontSendNotification);

        const auto mics = context.kit.getPadMics (pad);
        std::vector<int> slots;
        bool stereo = false;
        for (const auto& mic : mics)
            if (mic.slot >= 0)
            {
                slots.push_back (mic.slot);
                stereo = stereo || context.micSlots()[static_cast<size_t> (mic.slot)].stereo;
            }
        std::sort (slots.begin(), slots.end());
        width.setEnabled (stereo); // MXR-04: width only for stereo content
        width.setVisible (stereo);

        if (slots != rackSlots)
        {
            rackSlots = slots;
            rackRows.clear();
            for (const auto slot : slots)
            {
                RackRow row;
                row.slot = slot;
                for (const auto& mic : mics)
                    if (mic.slot == slot)
                        row.micId = mic.id;
                row.value = std::make_unique<ValueControl> (ValueControl::Style::bar);
                row.value->setShowValue (false);
                row.value->setTooltip (strings::tipMicShare);
                row.polarity = std::make_unique<juce::TextButton> (strings::polarityShort);
                styleSmallToggle (*row.polarity);
                row.polarity->setTooltip (strings::tipMicPolarity);
                addAndMakeVisible (*row.value);
                addAndMakeVisible (*row.polarity);
                rackRows.push_back (std::move (row));
            }
        }
        // GUI-21: the rack is a second view of the pad blend (the same parameters as the Mic Blend panel).
        const auto free = context.kit.getPadProperty (pad, state::kitIds::blendMode).toString() == "free";
        for (auto& row : rackRows)
        {
            const auto slot = row.slot;
            const auto& info = context.micSlots()[static_cast<size_t> (slot)];
            row.value->setLabel (info.shortName.substring (0, 1));
            row.value->setColour (info.purged ? theme::textSecondary.withAlpha (0.4f) : context.micColour (slot));
            row.value->setAlpha (info.purged ? 0.45f : 1.0f);
            row.polarity->setAlpha (info.purged ? 0.45f : 1.0f);
            row.polarity->setToggleState (context.kit.isMicPolarityFlipped (pad, row.micId),
                                          juce::dontSendNotification);
            row.polarity->onClick = [this, id = row.micId, b = row.polarity.get()]
            { context.kit.setMicPolarityFlipped (pad, id, b->getToggleState()); };
            FunctionSource::Spec spec;
            spec.name = "Pad " + juce::String (pad + 1) + " " + info.name;
            auto* parameters = &context.parameters;
            auto* kit = &context.kit;
            const auto padIndex = pad;
            if (auto* param = parameters->getParameter (params::padMicId (padIndex, slot)))
                spec.parameterIndex = param->getParameterIndex();
            if (free)
            {
                spec.range = { 0.0f, 1.0f };
                spec.defaultValue = params::faderUnityPosition;
                spec.get = [parameters, padIndex, slot]
                { return state::blend::getPadWeights (*parameters, padIndex)[static_cast<size_t> (slot)]; };
                spec.set = [parameters, padIndex, slot] (float v)
                {
                    auto raw = state::blend::getPadWeights (*parameters, padIndex);
                    raw[static_cast<size_t> (slot)] = v;
                    state::blend::setPadWeights (*parameters, padIndex, raw);
                };
                spec.toText = [] (float v)
                {
                    return params::formatDb (
                        juce::Decibels::gainToDecibels (engine::freeModeGain (v), params::faderMinDb));
                };
            }
            else
            {
                spec.range = { 0.0f, 100.0f };
                spec.defaultValue = 100.0f / static_cast<float> (std::max<size_t> (1, rackSlots.size()));
                spec.get = [parameters, kit, padIndex, slot]
                {
                    return 100.0f * state::blend::shares (state::blend::getPadWeights (*parameters, padIndex),
                                                          kit->getPadMics (padIndex))[static_cast<size_t> (slot)];
                };
                spec.set = [parameters, kit, padIndex, slot] (float v)
                { state::blend::setShare (*parameters, *kit, padIndex, -1, slot, v / 100.0f); };
                spec.toText = [] (float v) { return juce::String (juce::roundToInt (v)) + "%"; };
            }
            row.value->setSource (std::make_unique<FunctionSource> (std::move (spec)));
        }
        setOptions (showRack, narrow);
        repaint();
    }

    void refreshValues()
    {
        for (auto& row : rackRows)
            row.value->refresh();
    }

    void frame()
    {
        meter.refresh();
        const auto bus = static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::output));
        const auto fallback = bus > 0 && ! context.processor.isOutputBusActive (bus);
        if (fallback != routingWarning)
        {
            routingWarning = fallback;
            output->setTooltip (fallback ? strings::outputAux + juce::String (bus + 1) + strings::auxInactive
                                         : juce::String (strings::tipOutput));
            repaint (output->getBounds());
        }
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f, 0.0f);
        theme::drawCard (g, b, 6.0f, selected);
        if (selected)
        {
            juce::ColourGradient wash (theme::accent.withAlpha (0.10f), b.getX(), b.getY(),
                                       theme::accent.withAlpha (0.0f), b.getX(), b.getY() + 48.0f, false);
            g.setGradientFill (wash);
            g.fillRoundedRectangle (b.withHeight (48.0f), 6.0f);
        }
        // Name and luminous colour chip (bottom).
        auto bottom = b.removeFromBottom (20.0f).reduced (5.0f, 3.0f);
        if (! colour.isTransparent())
        {
            const auto chip = bottom.removeFromLeft (5.0f);
            theme::drawGlow (g, chip.getCentre(), 8.0f, colour, 0.35f);
            g.setColour (colour);
            g.fillRoundedRectangle (chip, 2.0f);
            bottom.removeFromLeft (4.0f);
        }
        g.setColour (selected ? theme::textPrimary : theme::textPrimary.withAlpha (0.85f));
        g.setFont (theme::semiBoldFont (10.5f));
        g.drawFittedText (name.toUpperCase(), bottom.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        // Routing warning icon (MXR-11), over the routing box.
        if (! routingWarning)
            return;
        const auto r = output->getBounds().toFloat();
        juce::Path triangle;
        const auto cx = r.getX() + 7.0f;
        triangle.addTriangle (cx, r.getY() + 3.0f, cx - 5.0f, r.getBottom() - 3.0f, cx + 5.0f, r.getBottom() - 3.0f);
        g.setColour (theme::warning);
        g.fillPath (triangle);
        g.setColour (theme::onAccent);
        g.fillRect (juce::Rectangle<float> (1.4f, 4.0f).withCentre ({ cx, r.getCentreY() + 0.5f }));
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (3, 4);
        area.removeFromBottom (18);
        output->setBounds (area.removeFromTop (20));
        area.removeFromTop (4);
        if (showRack)
        {
            const auto rackHeight = uniformRackHeight > 0 ? uniformRackHeight : preferredRackHeight();
            auto rack = area.removeFromTop (rackHeight);
            for (auto& row : rackRows)
            {
                auto r = rack.removeFromTop (14).reduced (0, 1);
                if (! narrow)
                    row.polarity->setBounds (r.removeFromRight (14));
                row.value->setBounds (r);
            }
        }
        const auto knob = narrow ? 40 : 56;
        pan.setLabel (narrow ? juce::String() : juce::String (strings::pan));
        width.setLabel (narrow ? juce::String() : juce::String (strings::width));
        pan.setBounds (area.removeFromTop (knob));
        width.setBounds (area.removeFromTop (knob));
        area.removeFromTop (4);
        auto buttons = area.removeFromTop (18);
        const auto bw = buttons.getWidth() / 3;
        polarity.setBounds (buttons.removeFromLeft (bw).reduced (1, 0));
        mute.setBounds (buttons.removeFromLeft (bw).reduced (1, 0));
        solo.setBounds (buttons.reduced (1, 0));
        area.removeFromTop (4);
        const auto meterWidth = narrow ? 10 : 14;
        meter.setBounds (area.removeFromRight (meterWidth).withTrimmedBottom (18));
        fader.setBounds (area);
    }

    void mouseDown (const juce::MouseEvent&) override { context.selectPad (pad); } // GUI-23

private:
    EditorContext& context;
    const int pad;
    std::unique_ptr<ChoiceBox> output;
    ValueControl pan, width, fader;
    juce::TextButton polarity;
    ParameterToggle mute, solo;
    LevelMeter meter;
    struct RackRow
    {
        int slot = -1;
        juce::String micId;
        std::unique_ptr<ValueControl> value;
        std::unique_ptr<juce::TextButton> polarity;
    };
    std::vector<RackRow> rackRows;
    std::vector<int> rackSlots;
    juce::String name;
    juce::Colour colour;
    int uniformRackHeight = 0;
    bool showRack = true, narrow = false, selected = false, routingWarning = false;
};

// ---------------------------------------------------------------------------------------------------------------------
class MicStrip final : public juce::Component
{
public:
    MicStrip (EditorContext& c, int s)
        : context (c)
        , slot (s)
        , fader (ValueControl::Style::fader)
        , mute (strings::mutedShort, theme::mute)
        , solo (strings::soloShort, theme::solo)
    {
        auto& parameters = context.parameters;
        fader.setSource (std::make_unique<ParameterSource> (
            *parameters.getParameter (params::micId (slot, params::mic::level)), faderWheelDb));
        fader.setTooltip (strings::tipMicVca);
        mute.bind (parameters.getParameter (params::micId (slot, params::mic::mute)));
        solo.bind (parameters.getParameter (params::micId (slot, params::mic::solo)));
        mute.setTooltip (strings::tipMute);
        solo.setTooltip (strings::tipSolo);
        solo.onAltClick = [this] { exclusiveSolo (context.parameters, micSoloIds(), slot); };
        purgeButton.setButtonText (strings::purgeMic);
        purgeButton.setTooltip (strings::tipPurgeMic);
        purgeButton.onClick = [this]
        {
            const bool currentlyPurged = context.kit.isMicSlotPurged (slot);
            if (currentlyPurged)
            {
                context.kit.setMicSlotPurged (slot, false);
                return;
            }
            // MXR-06: confirm if any pad uses this mic above 0 %.
            if (context.processor.isMicSlotActiveOnAnyPad (slot))
            {
                dialogs::confirm (this, strings::purgeConfirmTitle, strings::purgeConfirmPrompt, strings::purgeMic,
                                  [this] { context.kit.setMicSlotPurged (slot, true); });
            }
            else
            {
                context.kit.setMicSlotPurged (slot, true);
            }
        };
        for (juce::Component* comp : std::initializer_list<juce::Component*> { &fader, &mute, &solo, &purgeButton })
            addAndMakeVisible (comp);
        refresh();
    }

    void refresh()
    {
        const auto& info = context.micSlots()[static_cast<size_t> (slot)];
        name = info.shortName.isNotEmpty() ? info.shortName : "Mic " + juce::String (slot + 1);
        used = info.used;
        purged = info.purged;
        setTitle ("Mic " + juce::String (slot + 1) + " " + info.name);
        purgeButton.setButtonText (purged ? strings::purgedBadge : strings::purgeMic);
        purgeButton.setTooltip (purged ? strings::tipUnpurgeMic : strings::tipPurgeMic);
        purgeButton.setColour (juce::TextButton::buttonColourId, purged ? theme::warning : theme::bg1);
        purgeButton.setColour (juce::TextButton::textColourOffId, purged ? theme::bg0 : theme::textSecondary);
        fader.setAlpha (purged ? 0.4f : 1.0f);
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f, 0.0f);
        theme::drawCard (g, b, 6.0f);
        const auto mc = context.micColour (slot);
        if (used && ! purged)
        {
            juce::ColourGradient wash (mc.withAlpha (0.14f), b.getX(), b.getY(), mc.withAlpha (0.0f), b.getX(),
                                       b.getY() + 34.0f, false);
            g.setGradientFill (wash);
            g.fillRoundedRectangle (b.withHeight (34.0f), 6.0f);
        }
        auto top = b.removeFromTop (22.0f).reduced (5.0f, 4.0f);
        const auto chip = top.removeFromLeft (5.0f);
        if (used && ! purged)
            theme::drawGlow (g, chip.getCentre(), 8.0f, mc, 0.4f);
        g.setColour (mc.withAlpha (used && ! purged ? 1.0f : 0.35f));
        g.fillRoundedRectangle (chip, 2.0f);
        top.removeFromLeft (4.0f);
        g.setColour (used && ! purged ? theme::textPrimary : theme::textSecondary);
        g.setFont (theme::semiBoldFont (theme::textSmall));
        g.drawFittedText (used ? name : name + " " + strings::unusedMic, top.toNearestInt(),
                          juce::Justification::centredLeft, 1, 0.7f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (3, 4);
        area.removeFromTop (22);
        auto buttons = area.removeFromTop (18);
        mute.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (1, 0));
        solo.setBounds (buttons.reduced (1, 0));
        area.removeFromTop (3);
        purgeButton.setBounds (area.removeFromTop (18).reduced (1, 0));
        area.removeFromTop (4);
        fader.setBounds (area.withTrimmedBottom (18));
    }

private:
    EditorContext& context;
    const int slot;
    ValueControl fader;
    ParameterToggle mute, solo;
    juce::TextButton purgeButton;
    juce::String name;
    bool used = false;
    bool purged = false;
};

// ---------------------------------------------------------------------------------------------------------------------
class MasterStrip final : public juce::Component
{
public:
    explicit MasterStrip (EditorContext& c)
        : context (c)
        , fader (ValueControl::Style::fader)
    {
        fader.setSource (
            std::make_unique<ParameterSource> (*context.parameters.getParameter (params::masterLevel), faderWheelDb));
        fader.setTooltip (strings::tipFader);
        meter.setSource (&context.getMasterMeter());
        meter.setShowScale (true);
        correlation.setSource (&context.getMasterMeter());
        loudness.setTooltip (strings::tipLoudness);
        loudness.setJustificationType (juce::Justification::centred);
        loudness.setFont (theme::monoFont (10.5f, true));
        loudness.setColour (juce::Label::backgroundColourId, theme::bg0);
        loudness.setColour (juce::Label::outlineColourId, theme::line);
        loudness.setColour (juce::Label::textColourId, theme::textPrimary);
        for (juce::Component* comp :
             std::initializer_list<juce::Component*> { &fader, &meter, &correlation, &loudness })
            addAndMakeVisible (comp);
        setTitle (strings::master);
    }

    void frame()
    {
        meter.refresh();
        correlation.refresh();
        const auto lufs = context.getMomentaryLoudness();
        const auto text =
            (lufs <= engine::LoudnessMeter::floorLufs + 1.0f ? juce::String ("-inf") : juce::String (lufs, 1)) + " " +
            strings::lufs;
        if (text != loudness.getText())
            loudness.setText (text, juce::dontSendNotification);
    }

    void paint (juce::Graphics& g) override
    {
        theme::drawCard (g, getLocalBounds().toFloat().reduced (1.0f, 0.0f), 6.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (4, 6);
        correlation.setBounds (area.removeFromTop (22));
        area.removeFromTop (4);
        loudness.setBounds (area.removeFromTop (16));
        area.removeFromTop (6);
        meter.setBounds (area.removeFromRight (40).withTrimmedBottom (18));
        fader.setBounds (area);
    }

private:
    EditorContext& context;
    ValueControl fader;
    LevelMeter meter;
    CorrelationMeter correlation;
    juce::Label loudness;
};

// ---------------------------------------------------------------------------------------------------------------------
MixerView::MixerView (EditorContext& c)
    : context (c)
{
    setTitle (strings::viewMixer);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    for (auto* label : { &padTitle, &micTitle, &masterTitle })
    {
        styleCaption (*label, theme::textSmall);
        addAndMakeVisible (*label);
    }
    padTitle.setText (strings::padChannels, juce::dontSendNotification);
    micTitle.setText (strings::micVcas, juce::dontSendNotification);
    masterTitle.setText (strings::master, juce::dontSendNotification);

    rackButton.setClickingTogglesState (true);
    rackButton.setToggleState (showRack, juce::dontSendNotification);
    rackButton.setTooltip (strings::tipMicRack);
    rackButton.onClick = [this]
    {
        showRack = rackButton.getToggleState();
        layoutStrips();
    };
    narrowButton.setClickingTogglesState (true);
    narrowButton.setTooltip (strings::tipNarrow);
    narrowButton.onClick = [this]
    {
        narrow = narrowButton.getToggleState();
        layoutStrips();
    };
    addAndMakeVisible (rackButton);
    addAndMakeVisible (narrowButton);

    for (int p = 0; p < 16; ++p)
    {
        padStrips[static_cast<size_t> (p)] = std::make_unique<PadStrip> (context, p);
        stripHolder.addAndMakeVisible (*padStrips[static_cast<size_t> (p)]);
    }
    viewport.setViewedComponent (&stripHolder, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);

    for (int m = 0; m < 8; ++m)
    {
        micStrips[static_cast<size_t> (m)] = std::make_unique<MicStrip> (context, m);
        addChildComponent (*micStrips[static_cast<size_t> (m)]);
    }
    masterStrip = std::make_unique<MasterStrip> (context);
    addAndMakeVisible (*masterStrip);

    context.addListener (this);
    kitChanged();
    selectionChanged();
}

MixerView::~MixerView()
{
    context.removeListener (this);
}

void MixerView::selectionChanged()
{
    for (int p = 0; p < 16; ++p)
        padStrips[static_cast<size_t> (p)]->setSelected (p == context.getSelectedPad());
    // Keep the selected strip in view, scrolling as little as possible.
    const auto bounds = padStrips[static_cast<size_t> (context.getSelectedPad())]->getBounds();
    const auto visible = viewport.getViewArea();
    if (visible.getWidth() <= 0 || (bounds.getX() >= visible.getX() && bounds.getRight() <= visible.getRight()))
        return;
    viewport.setViewPosition (bounds.getX() < visible.getX() ? bounds.getX() : bounds.getRight() - visible.getWidth(),
                              0);
}

void MixerView::kitChanged()
{
    for (auto& strip : padStrips)
        strip->refresh();
    int shown = 0;
    for (int m = 0; m < 8; ++m)
    {
        auto& strip = micStrips[static_cast<size_t> (m)];
        strip->refresh();
        const auto assigned = context.micSlots()[static_cast<size_t> (m)].assigned;
        strip->setVisible (assigned);
        shown += assigned ? 1 : 0;
    }
    if (shown != numMicStripsShown)
    {
        numMicStripsShown = shown;
        resized();
    }
    else
        layoutStrips();
}

void MixerView::parametersChanged()
{
    for (auto& strip : padStrips)
        strip->refreshValues();
}

void MixerView::frame()
{
    if (! isVisibleInEditor (*this))
        return;
    for (auto& strip : padStrips)
        strip->frame();
    masterStrip->frame();
}

void MixerView::layoutStrips()
{
    const auto stripWidth = narrow ? theme::narrowStripWidth : theme::stripWidth;
    const auto height =
        viewport.getHeight() - (viewport.isHorizontalScrollBarShown() ? viewport.getScrollBarThickness() : 0);
    stripHolder.setSize (16 * stripWidth, std::max (200, height));
    int maxRackHeight = 0;
    if (showRack)
        for (const auto& strip : padStrips)
            maxRackHeight = std::max (maxRackHeight, strip->preferredRackHeight());
    for (int p = 0; p < 16; ++p)
    {
        auto& strip = padStrips[static_cast<size_t> (p)];
        strip->setOptions (showRack, narrow, maxRackHeight);
        strip->setBounds (p * stripWidth, 0, stripWidth, stripHolder.getHeight());
    }
}

void MixerView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);
}

void MixerView::resized()
{
    auto area = getLocalBounds().reduced (12);
    auto top = area.removeFromTop (24);

    // Pinned on the right (GUI-20): master, then the mic VCAs.
    auto masterArea = area.removeFromRight (96);
    area.removeFromRight (10);
    auto micArea = area.removeFromRight (numMicStripsShown * theme::stripWidth);
    if (numMicStripsShown > 0)
        area.removeFromRight (10);

    masterTitle.setBounds (top.removeFromRight (96));
    top.removeFromRight (10);
    micTitle.setBounds (top.removeFromRight (std::max (80, numMicStripsShown * theme::stripWidth)));
    top.removeFromRight (10);
    narrowButton.setBounds (top.removeFromRight (64).reduced (0, 2));
    top.removeFromRight (4);
    rackButton.setBounds (top.removeFromRight (56).reduced (0, 2));
    padTitle.setBounds (top);

    area.removeFromTop (4);
    masterStrip->setBounds (masterArea.withTrimmedTop (4));
    int x = micArea.getX();
    for (auto& strip : micStrips)
        if (strip->isVisible())
        {
            strip->setBounds (x, micArea.getY() + 4, theme::stripWidth, micArea.getHeight() - 4);
            x += theme::stripWidth;
        }
    viewport.setBounds (area);
    layoutStrips();
}
} // namespace drumblend
