#include "gui/KitView.h"

#include "PluginProcessor.h"
#include "gui/Theme.h"
#include "state/Parameters.h"

namespace drumblend
{
namespace
{
const int crossfadeWidths[] { 0, 4, 8, 16, 32 };

juce::StringArray outputNames()
{
    juce::StringArray names { strings::outputMain };
    for (int bus = 1; bus < engine::numOutputBuses; ++bus)
        names.add (strings::outputAux + juce::String (bus + 1));
    return names;
}
} // namespace

KitView::KitView (EditorContext& c)
    : context (c)
    , padGrid (c)
    , velocityMap (c)
    , curveEditor (c)
    , blendPanel (c)
{
    setTitle (strings::viewKit);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    for (auto* label : { &padsTitle, &mapTitle, &velocityTitle, &playbackTitle })
    {
        styleCaption (*label, theme::textSmall);
        addAndMakeVisible (*label);
    }
    padsTitle.setText (strings::padsTitle, juce::dontSendNotification);
    mapTitle.setText (strings::velocityMapTitle, juce::dontSendNotification);
    playbackTitle.setText (strings::playbackTitle, juce::dontSendNotification);
    styleCaption (padHint, theme::textSmall);
    padHint.setText (strings::padHint, juce::dontSendNotification);
    styleCaption (mapHint, theme::textSmall, juce::Justification::centredRight);
    mapHint.setText (strings::velocityMapHint, juce::dontSendNotification);
    padTitle.setFont (theme::font (theme::textLarge, true));
    padTitle.setColour (juce::Label::textColourId, theme::textPrimary);
    padTitle.setInterceptsMouseClicks (false, false);
    styleCaption (crossfadeWarning, theme::textSmall);
    crossfadeWarning.setColour (juce::Label::textColourId, theme::warning);
    crossfadeWarning.setText (strings::crossfadeWarning, juce::dontSendNotification);
    styleCaption (outputWarning, theme::textSmall);
    outputWarning.setColour (juce::Label::textColourId, theme::warning);
    for (auto* c2 : std::initializer_list<juce::Component*> { &padHint, &mapHint, &padTitle, &padGrid, &velocityMap,
                                                              &curveEditor, &blendPanel, &browseButton, &fixedButton,
                                                              &tightButton, &selfChokeButton })
        addAndMakeVisible (c2);
    addChildComponent (crossfadeWarning);
    addChildComponent (outputWarning);

    browseButton.setTooltip (strings::tipBrowse);
    browseButton.onClick = [this]
    {
        if (context.showView != nullptr)
            context.showView (View::browser);
    };
    fixedButton.setClickingTogglesState (true);
    fixedButton.setTooltip (strings::tipFixedVelocity);
    fixedButton.onClick = [this]
    {
        context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::fixedVelocity,
                                    fixedButton.getToggleState() ? 100 : 0);
    };
    tightButton.setTooltip (strings::tipTight);
    tightButton.onClick = [this]
    {
        context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::tightTiming, tightButton.getToggleState());
    };
    selfChokeButton.setTooltip (strings::tipSelfChoke);
    selfChokeButton.onClick = [this]
    {
        context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::selfChoke,
                                    selfChokeButton.getToggleState());
    };

    // Velocity (§8).
    dynKnob = &addKnob (strings::dynamics, strings::tipDynamics);
    rangeKnob = &addKnob (strings::range, strings::tipRange);
    auto padProperty = [this] (const juce::Identifier& id)
    { return context.kit.getPadProperty (context.getSelectedPad(), id); };
    auto setProperty = [this] (const juce::Identifier& id, const juce::var& v)
    { context.kit.setPadProperty (context.getSelectedPad(), id, v); };

    lockBox = &addChoice (
        strings::layerLock, { strings::off },
        [padProperty] { return static_cast<int> (padProperty (state::kitIds::lockedLayer)) + 1; },
        [setProperty] (int i) { setProperty (state::kitIds::lockedLayer, i - 1); }, strings::tipLayerLock);
    rrBox = &addChoice (
        strings::roundRobin, { strings::rrCycle, strings::rrRandom, strings::off },
        [padProperty]
        {
            const auto rr = padProperty (state::kitIds::roundRobin).toString();
            return rr == "random" ? 1 : (rr == "off" ? 2 : 0);
        },
        [setProperty] (int i)
        { setProperty (state::kitIds::roundRobin, i == 1 ? "random" : (i == 2 ? "off" : "cycle")); },
        strings::tipRoundRobin);
    rrBox->setTitle (strings::tipRoundRobin);
    xfadeBox = &addChoice (
        strings::crossfade, { strings::off, "4", "8", "16", "32" },
        [padProperty]
        {
            const auto width = static_cast<int> (padProperty (state::kitIds::crossfade));
            for (int i = 0; i < 5; ++i)
                if (crossfadeWidths[i] == width)
                    return i;
            return 0;
        },
        [setProperty] (int i) { setProperty (state::kitIds::crossfade, crossfadeWidths[juce::jlimit (0, 4, i)]); },
        strings::tipCrossfade);

    // Playback.
    tuneKnob = &addKnob (strings::tune, strings::tipTune);
    fineKnob = &addKnob (strings::fine, strings::tipFine);
    startKnob = &addKnob (strings::start, strings::tipStart);
    attackKnob = &addKnob (strings::attack, strings::tipAttack);
    holdKnob = &addKnob (strings::hold, strings::tipHold);
    decayKnob = &addKnob (strings::decay, strings::tipDecay);
    releaseKnob = &addKnob (strings::release, strings::tipRelease);
    chokeTimeKnob = &addKnob (strings::chokeTime, strings::tipChokeTime);
    polyKnob = &addKnob (strings::poly, strings::tipPoly);

    triggerBox = &addChoice (
        strings::trigger, { strings::oneShot, strings::gate }, [padProperty]
        { return padProperty (state::kitIds::trigger).toString() == "gate" ? 1 : 0; }, [setProperty] (int i)
        { setProperty (state::kitIds::trigger, i == 1 ? "gate" : "oneShot"); }, strings::tipTrigger);
    juce::StringArray chokes { strings::off };
    for (int g = 1; g <= 16; ++g)
        chokes.add (juce::String (g));
    chokeBox = &addChoice (
        strings::choke, chokes, [padProperty] { return static_cast<int> (padProperty (state::kitIds::chokeGroup)); },
        [setProperty] (int i) { setProperty (state::kitIds::chokeGroup, i); }, strings::tipChoke);
    outputBox = &addChoice (
        strings::output, outputNames(),
        [padProperty] { return static_cast<int> (padProperty (state::kitIds::output)); },
        [setProperty] (int i) { setProperty (state::kitIds::output, i); }, strings::tipOutput);
    alignBox = &addChoice (
        strings::align, { strings::alignAsRecorded, strings::alignLibrary, strings::alignCustom },
        [padProperty]
        {
            const auto mode = padProperty (state::kitIds::alignment).toString();
            return mode == "asRecorded" ? 0 : (mode == "custom" ? 2 : 1);
        },
        [setProperty] (int i)
        { setProperty (state::kitIds::alignment, i == 0 ? "asRecorded" : (i == 2 ? "custom" : "library")); },
        strings::tipAlignMode);

    // First-run empty state.
    emptyTitle.setText (strings::emptyKitTitle, juce::dontSendNotification);
    emptyTitle.setFont (theme::font (theme::textTitle, true));
    emptyTitle.setJustificationType (juce::Justification::centred);
    emptyText.setText (strings::emptyKitText, juce::dontSendNotification);
    styleCaption (emptyText, theme::textBody, juce::Justification::centredTop);
    emptyButton.setTooltip (strings::tipImport);
    emptyButton.onClick = [this]
    {
        if (context.startImport != nullptr)
            context.startImport ({}); // GUI-57: the wizard
    };
    addChildComponent (emptyTitle);
    addChildComponent (emptyText);
    addChildComponent (emptyButton);

    context.addListener (this);
    bindPad();
    kitChanged();
}

KitView::~KitView()
{
    context.removeListener (this);
}

ValueControl& KitView::addKnob (const juce::String& label, const juce::String& tooltip)
{
    auto knob = std::make_unique<ValueControl> (ValueControl::Style::knob);
    knob->setLabel (label);
    knob->setTooltip (tooltip);
    addAndMakeVisible (*knob);
    knobs.push_back (std::move (knob));
    return *knobs.back();
}

ChoiceBox& KitView::addChoice (const juce::String& title, const juce::StringArray& items, std::function<int()> get,
                               std::function<void (int)> set, const juce::String& tooltip)
{
    auto box = std::make_unique<ChoiceBox> (title, items, std::move (get), std::move (set));
    box->setTooltip (tooltip);
    addAndMakeVisible (*box);
    choices.push_back (std::move (box));
    auto caption = std::make_unique<juce::Label> (juce::String(), title);
    styleCaption (*caption, theme::textSmall);
    addAndMakeVisible (*caption);
    captions.push_back (std::move (caption));
    return *choices.back();
}

void KitView::placeChoice (ChoiceBox* box, juce::Rectangle<int> area)
{
    // Caption above the box.
    for (size_t i = 0; i < choices.size(); ++i)
        if (choices[i].get() == box)
        {
            captions[i]->setBounds (area.removeFromTop (14));
            box->setBounds (area.removeFromTop (22));
        }
}

std::unique_ptr<ValueSource> KitView::kitNumber (const char* name, const juce::Identifier& id,
                                                 juce::NormalisableRange<float> range, float defaultValue,
                                                 std::function<juce::String (float)> toText)
{
    FunctionSource::Spec spec;
    spec.name = name;
    spec.range = range;
    spec.defaultValue = defaultValue;
    const auto pad = context.getSelectedPad();
    auto* kit = &context.kit;
    spec.get = [kit, pad, id, defaultValue]
    {
        const auto v = kit->getPadProperty (pad, id);
        return v.isVoid() ? defaultValue : static_cast<float> (v);
    };
    spec.set = [kit, pad, id] (float v) { kit->setPadProperty (pad, id, v); };
    spec.toText = std::move (toText);
    return std::make_unique<FunctionSource> (std::move (spec));
}

void KitView::bindPad()
{
    const auto pad = context.getSelectedPad();
    auto& parameters = context.parameters;
    auto param = [&parameters, pad] (const char* name) -> juce::RangedAudioParameter&
    { return *parameters.getParameter (params::padId (pad, name)); };

    tuneKnob->setSource (std::make_unique<ParameterSource> (param (params::pad::tune), 1.0f, true));
    fineKnob->setSource (std::make_unique<ParameterSource> (param (params::pad::fine), 0.0f, true));
    startKnob->setSource (std::make_unique<ParameterSource> (param (params::pad::start)));
    attackKnob->setSource (std::make_unique<ParameterSource> (param (params::pad::attack)));
    decayKnob->setSource (std::make_unique<ParameterSource> (param (params::pad::decay)));

    auto holdRange = juce::NormalisableRange<float> (0.0f, 2000.0f);
    holdRange.setSkewForCentre (100.0f);
    holdKnob->setSource (kitNumber (strings::hold, state::kitIds::holdMs, holdRange, 0.0f,
                                    [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
    auto releaseRange = juce::NormalisableRange<float> (1.0f, 5000.0f);
    releaseRange.setSkewForCentre (200.0f);
    releaseKnob->setSource (kitNumber (strings::release, state::kitIds::releaseMs, releaseRange, 200.0f,
                                       [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
    auto chokeRange = juce::NormalisableRange<float> (1.0f, 500.0f);
    chokeRange.setSkewForCentre (40.0f);
    chokeTimeKnob->setSource (kitNumber (strings::chokeTime, state::kitIds::chokeMs, chokeRange, 20.0f,
                                         [] (float v) { return juce::String (juce::roundToInt (v)) + " ms"; }));
    polyKnob->setSource (kitNumber (strings::poly, state::kitIds::polyphony, { 1.0f, 32.0f, 1.0f }, 8.0f,
                                    [] (float v) { return juce::String (juce::roundToInt (v)); }));

    // Dyn (VEL-07): below 0 in the kit = the sound's own step (fallback 4 dB).
    const auto sound = context.kit.getPadSound (pad);
    const auto soundStep = sound != nullptr && sound->interLayerStepDb > 0.0f ? sound->interLayerStepDb : 4.0f;
    {
        FunctionSource::Spec spec;
        spec.name = strings::dynamics;
        spec.range = { 0.0f, 12.0f };
        spec.defaultValue = soundStep;
        auto* kit = &context.kit;
        spec.get = [kit, pad, soundStep]
        {
            const auto v = static_cast<float> (kit->getPadProperty (pad, state::kitIds::intraLayerDb));
            return v < 0.0f ? soundStep : v;
        };
        spec.set = [kit, pad] (float v) { kit->setPadProperty (pad, state::kitIds::intraLayerDb, v); };
        spec.toText = [] (float v) { return juce::String (v, 1) + " dB"; };
        dynKnob->setSource (std::make_unique<FunctionSource> (std::move (spec)));
    }
    rangeKnob->setSource (kitNumber (strings::range, state::kitIds::extraRangeDb, { 0.0f, 24.0f }, 0.0f,
                                     [] (float v) { return juce::String (v, 1) + " dB"; }));
    kitChanged();
}

void KitView::refreshChoices()
{
    const auto pad = context.getSelectedPad();
    const auto names = context.kit.getLayerNames (pad);
    if (names.size() != shownLayerCount)
    {
        shownLayerCount = names.size();
        lockBox->clear (juce::dontSendNotification);
        lockBox->addItem (strings::off, 1);
        for (int l = 0; l < names.size(); ++l)
            lockBox->addItem ("L" + juce::String (l + 1) + " " + names[l], l + 2);
    }
    for (auto& box : choices)
        box->refresh();
    for (auto& knob : knobs)
        knob->refresh();
    fixedButton.setToggleState (static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::fixedVelocity)) > 0,
                                juce::dontSendNotification);
    tightButton.setToggleState (static_cast<bool> (context.kit.getPadProperty (pad, state::kitIds::tightTiming)),
                                juce::dontSendNotification);
    selfChokeButton.setToggleState (static_cast<bool> (context.kit.getPadProperty (pad, state::kitIds::selfChoke)),
                                    juce::dontSendNotification);
    const auto sound = context.kit.getPadSound (pad);
    alignBox->setItemEnabled (1, sound == nullptr || sound->asRecordedAvailable); // IMP-16
    crossfadeWarning.setVisible (static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::crossfade)) > 0);
}

void KitView::kitChanged()
{
    const auto pad = context.getSelectedPad();
    const auto status = context.kit.getPadStatus (pad);
    juce::String title =
        "PAD " + juce::String (pad + 1) + juce::String::fromUTF8 (" \xc2\xb7 ") + context.padName (pad).toUpperCase();
    if (status.soundName.isNotEmpty())
        title << juce::String::fromUTF8 (" \xc2\xb7 \xe2\x80\x9c") << status.soundName
              << juce::String::fromUTF8 ("\xe2\x80\x9d");
    padTitle.setText (title, juce::dontSendNotification);

    // GUI-57: nothing on any pad and no library known.
    bool anySound = false;
    for (int p = 0; p < 16 && ! anySound; ++p)
        anySound = context.kit.getPadProperty (p, state::kitIds::soundId).toString().isNotEmpty();
    const auto empty = ! anySound && context.registry.getEntries().empty();
    if (empty != kitEmpty)
    {
        kitEmpty = empty;
        resized();
        repaint();
    }
    refreshChoices();
}

void KitView::frame()
{
    if (! isVisibleInEditor (*this))
        return;
    // MXR-11: routing warning when the chosen aux is not enabled in the host.
    const auto bus = static_cast<int> (context.kit.getPadProperty (context.getSelectedPad(), state::kitIds::output));
    const auto inactive = bus > 0 && ! context.processor.isOutputBusActive (bus);
    if (inactive != outputWarning.isVisible())
    {
        outputWarning.setText (juce::String::fromUTF8 ("\xe2\x9a\xa0 ") + juce::String (strings::outputAux) +
                                   juce::String (bus + 1) + strings::auxInactive,
                               juce::dontSendNotification);
        outputWarning.setVisible (inactive);
    }
}

void KitView::mouseDown (const juce::MouseEvent& e)
{
    // GUI-14: clicking the pad header returns the Mic Blend panel to the pad blend.
    if (padTitle.getBounds().contains (e.getPosition()))
        context.setEditLayer (-1);
}

void KitView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);
    if (kitEmpty)
        return;
    for (const auto& box : { mapBox, velocityBox, playbackBox })
        theme::drawCard (g, box.toFloat(), theme::radius);
}

void KitView::resized()
{
    auto area = getLocalBounds().reduced (12);

    // Left: pads.
    auto left = area.removeFromLeft (std::min (area.getWidth() * 2 / 5, area.getHeight() - 40));
    padsTitle.setBounds (left.removeFromTop (18));
    padHint.setBounds (left.removeFromBottom (32));
    left.removeFromBottom (4);
    padGrid.setBounds (left.withHeight (std::min (left.getHeight(), left.getWidth())));
    area.removeFromLeft (12);

    for (auto* c2 : std::initializer_list<juce::Component*> { &emptyTitle, &emptyText, &emptyButton })
        c2->setVisible (kitEmpty);
    for (auto* c2 : std::initializer_list<juce::Component*> {
             &padTitle, &browseButton, &mapTitle, &mapHint, &velocityMap, &curveEditor, &fixedButton, &blendPanel,
             &velocityTitle, &playbackTitle, &tightButton, &selfChokeButton })
        c2->setVisible (! kitEmpty);
    for (auto& k : knobs)
        k->setVisible (! kitEmpty);
    for (auto& b : choices)
        b->setVisible (! kitEmpty);
    for (auto& c3 : captions)
        c3->setVisible (! kitEmpty);
    if (kitEmpty)
    {
        crossfadeWarning.setVisible (false);
        auto centre = area.withSizeKeepingCentre (std::min (area.getWidth(), 520), 200);
        emptyTitle.setBounds (centre.removeFromTop (36));
        emptyText.setBounds (centre.removeFromTop (100));
        emptyButton.setBounds (centre.removeFromTop (32).withSizeKeepingCentre (220, 32));
        return;
    }

    auto top = area.removeFromTop (26);
    browseButton.setBounds (top.removeFromRight (90));
    padTitle.setBounds (top);
    area.removeFromTop (8);

    // Bottom: playback.
    playbackBox = area.removeFromBottom (122);
    area.removeFromBottom (10);
    {
        auto p = playbackBox.reduced (10, 6);
        playbackTitle.setBounds (p.removeFromTop (16));
        const auto rightWidth = std::clamp (p.getWidth() * 35 / 100, 224, 250);
        auto knobRow = p.removeFromLeft (std::min (p.getWidth() - rightWidth - 6, 9 * 58));
        const auto knobWidth = knobRow.getWidth() / 9;
        chokeTimeKnob->setLabel (knobWidth < 52 ? strings::choke : strings::chokeTime);
        for (auto* k :
             { tuneKnob, fineKnob, startKnob, attackKnob, holdKnob, decayKnob, releaseKnob, chokeTimeKnob, polyKnob })
            k->setBounds (knobRow.removeFromLeft (knobWidth));
        p.removeFromLeft (6);
        outputWarning.setBounds (p.removeFromBottom (16));
        auto row1 = p.removeFromTop (38);
        const auto w3 = row1.getWidth() / 3;
        placeChoice (triggerBox, row1.removeFromLeft (w3).reduced (3, 0));
        placeChoice (chokeBox, row1.removeFromLeft (w3).reduced (3, 0));
        placeChoice (outputBox, row1.reduced (3, 0));
        p.removeFromTop (4);
        auto row2 = p.removeFromTop (38);
        placeChoice (alignBox, row2.removeFromLeft (w3).reduced (3, 0));
        tightButton.setBounds (row2.removeFromLeft (w3).reduced (3, 0).withTrimmedTop (14).withHeight (22));
        selfChokeButton.setBounds (row2.reduced (3, 0).withTrimmedTop (14).withHeight (22));
    }

    // Right: Mic Blend panel.
    auto blendArea = area.removeFromRight (std::max (250, area.getWidth() * 2 / 5));
    area.removeFromRight (10);
    blendPanel.setBounds (blendArea);

    // Centre: map and velocity settings.
    // Narrow windows: the three velocity boxes go on a second row.
    const auto twoRows = area.getWidth() < 440;
    velocityBox = area.removeFromBottom (twoRows ? 140 : 96);
    area.removeFromBottom (10);
    mapBox = area;
    {
        auto m = mapBox.reduced (8, 6);
        auto header = m.removeFromTop (16);
        mapTitle.setBounds (header.removeFromLeft (150));
        mapHint.setText (header.getWidth() < 260 ? juce::String::fromUTF8 ("drag boundaries \xc2\xb7 click layer")
                                                 : juce::String (strings::mapHint),
                         juce::dontSendNotification);
        mapHint.setBounds (header);
        velocityMap.setBounds (m);
    }
    {
        auto v = velocityBox.reduced (8, 6);
        auto boxRow = twoRows ? v.removeFromBottom (40) : juce::Rectangle<int>();
        auto curveArea = v.removeFromLeft (110);
        fixedButton.setBounds (curveArea.removeFromBottom (20).reduced (16, 0));
        curveArea.removeFromBottom (2);
        curveEditor.setBounds (curveArea);
        v.removeFromLeft (8);
        dynKnob->setBounds (v.removeFromLeft (50).withTrimmedBottom (20));
        rangeKnob->setBounds (v.removeFromLeft (50).withTrimmedBottom (20));
        v.removeFromLeft (8);
        crossfadeWarning.setBounds (twoRows ? v.withSizeKeepingCentre (v.getWidth(), 20) : v.removeFromBottom (20));
        auto boxes = twoRows ? boxRow : v.withSizeKeepingCentre (v.getWidth(), 38);
        const auto w3 = boxes.getWidth() / 3;
        placeChoice (lockBox, boxes.removeFromLeft (w3).reduced (3, 0));
        placeChoice (rrBox, boxes.removeFromLeft (w3).reduced (3, 0));
        placeChoice (xfadeBox, boxes.reduced (3, 0));
    }
}
} // namespace drumblend
