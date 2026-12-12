#include "gui/MicBlendPanel.h"

#include "PluginProcessor.h"
#include "engine/Blend.h"
#include "gui/BlendPadMath.h"
#include "gui/Dialogs.h"
#include "gui/Theme.h"
#include "state/BlendCommands.h"
#include "state/Parameters.h"
#include "state/Presets.h"

namespace drumblend
{
namespace
{
const juce::StringArray blendLaws { "library", "linear", "equalPower", "compromise", "smart" };
constexpr int rowHeight = 24;
} // namespace

BlendPad::BlendPad (EditorContext& c)
    : context (c)
{
    setTooltip (strings::tipBlendPad);
    setTitle (strings::blendTitle);
    setRepaintsOnMouseActivity (true);
}

void BlendPad::setMics (const std::vector<int>& newSlots, const std::vector<float>& newShares)
{
    if (newSlots == slots && newShares == shares)
        return;
    slots = newSlots;
    shares = newShares;
    repaint();
}

juce::Rectangle<float> BlendPad::padArea() const
{
    auto b = getLocalBounds().toFloat().reduced (30.0f, 20.0f);
    if (slots.size() == 2)
        return b.withSizeKeepingCentre (b.getWidth(), 0.0f);
    const auto d = std::min (b.getWidth(), b.getHeight());
    return b.withSizeKeepingCentre (d, d);
}

juce::Point<float> BlendPad::toScreen (juce::Point<float> unit) const
{
    const auto a = padArea();
    return { a.getCentreX() + unit.x * a.getWidth() * 0.5f, a.getCentreY() + unit.y * a.getHeight() * 0.5f };
}

juce::Point<float> BlendPad::toUnit (juce::Point<float> screen) const
{
    const auto a = padArea();
    return { (screen.x - a.getCentreX()) / std::max (1.0f, a.getWidth() * 0.5f),
             a.getHeight() > 0.0f ? (screen.y - a.getCentreY()) / (a.getHeight() * 0.5f) : 0.0f };
}

void BlendPad::paint (juce::Graphics& g)
{
    const auto n = static_cast<int> (slots.size());
    if (n < 2)
        return;
    const auto corners = blendpad::corners (n);
    const auto centre = toScreen ({});
    const auto& info = context.micSlots();
    const auto puck = toScreen (blendpad::positionForShares (shares));

    // Polygon outline & deep obsidian interior with luminous radial barycentric colour field.
    juce::Path outline;
    for (size_t i = 0; i < corners.size(); ++i)
    {
        const auto p = toScreen (corners[i]);
        if (i == 0)
            outline.startNewSubPath (p);
        else
            outline.lineTo (p);
    }
    if (n > 2)
    {
        outline.closeSubPath();
        g.setColour (theme::bg0);
        g.fillPath (outline);

        // Clipped luminous colour field + subtle acoustic geometry guides inside the polygon.
        g.saveState();
        g.reduceClipRegion (outline);
        const auto fieldR = padArea().getWidth() * 0.85f;
        for (size_t i = 0; i < corners.size(); ++i)
        {
            const auto p = toScreen (corners[i]);
            const auto mc = context.micColour (slots[i]);
            const auto strength = 0.10f + 0.24f * shares[i];
            theme::drawGlow (g, p, fieldR, mc, strength);
        }

        // Subtle concentric target rings and center-to-vertex median lines.
        const auto maxR = padArea().getWidth() * 0.45f;
        g.setColour (theme::line.withAlpha (0.45f));
        for (const float frac : { 0.33f, 0.66f })
            g.drawEllipse (juce::Rectangle<float> (maxR * frac * 2.0f, maxR * frac * 2.0f).withCentre (centre), 0.8f);
        for (size_t i = 0; i < corners.size(); ++i)
            g.drawLine ({ centre, toScreen (corners[i]) }, 0.8f);

        // Luminous energy filaments connecting active mics to the blend puck.
        for (size_t i = 0; i < corners.size(); ++i)
            if (shares[i] > 0.02f)
            {
                const auto p = toScreen (corners[i]);
                const auto mc = context.micColour (slots[i]);
                juce::ColourGradient beam (mc.withAlpha (0.55f * shares[i] + 0.12f), p.x, p.y,
                                           theme::accentBright.withAlpha (0.45f * shares[i] + 0.10f), puck.x, puck.y,
                                           false);
                g.setGradientFill (beam);
                g.drawLine ({ p, puck }, 1.0f + 1.4f * shares[i]);
            }
        g.restoreState();
    }

    g.setColour (theme::lineBright.withAlpha (0.85f));
    g.strokePath (outline, juce::PathStrokeType (n > 2 ? 1.5f : 4.5f, juce::PathStrokeType::curved,
                                                 juce::PathStrokeType::rounded));

    // Corners: glowing mic nodes + crisp short name & mono percentage (GUI-06).
    for (size_t i = 0; i < corners.size(); ++i)
    {
        const auto p = toScreen (corners[i]);
        const auto slot = slots[i];
        const auto mc = context.micColour (slot);
        theme::drawGlow (g, p, 14.0f + 10.0f * shares[i], mc, 0.25f + 0.35f * shares[i]);
        g.setColour (mc);
        g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (p));
        g.setColour (theme::bg0);
        g.drawEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (p), 1.2f);

        const auto outward = p - centre;
        const auto length = outward.getDistanceFromOrigin();
        auto labelPos = length > 0.0f ? p + outward * (18.0f / length) : p;
        if (n == 2)
            labelPos = p.translated (0.0f, -18.0f);
        const auto labelRect =
            juce::Rectangle<float> (72.0f, 15.0f).withCentre (labelPos).constrainedWithin (getLocalBounds().toFloat());
        g.setColour (mc.brighter (0.15f));
        g.setFont (theme::monoFont (10.5f, true));
        g.drawText (info[static_cast<size_t> (slot)].shortName + " " +
                        juce::String (juce::roundToInt (shares[i] * 100.0f)) + "%",
                    labelRect, juce::Justification::centred);
    }

    // Luminous Blend Puck (MIX-11: shares' weighted mean of the corners).
    theme::drawGlow (g, puck, dragging ? 24.0f : 18.0f, theme::accent, dragging ? 0.55f : 0.38f);
    g.setColour (theme::accent);
    g.fillEllipse (juce::Rectangle<float> (15.0f, 15.0f).withCentre (puck));
    g.setColour (theme::accentBright);
    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (puck.translated (-1.0f, -1.0f)));
    g.setColour (theme::onAccent);
    g.drawEllipse (juce::Rectangle<float> (15.0f, 15.0f).withCentre (puck), 1.6f);

    // MIX-12: while dragging, show frosted-obsidian telemetry pill above puck.
    if (dragging)
    {
        juce::StringArray parts;
        for (size_t i = 0; i < slots.size(); ++i)
            if (shares[i] >= 0.005f)
                parts.add (info[static_cast<size_t> (slots[i])].shortName + " " +
                           juce::String (juce::roundToInt (shares[i] * 100.0f)));
        const auto text = parts.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 "));
        const juce::Font font (theme::monoFont (10.5f, true));
        const auto width = static_cast<float> (juce::GlyphArrangement::getStringWidthInt (font, text) + 14);
        auto box = juce::Rectangle<float> (width, 20.0f).withCentre (puck.translated (0.0f, -22.0f));
        box = box.constrainedWithin (getLocalBounds().toFloat());
        g.setColour (theme::bg1Top.withAlpha (0.95f));
        g.fillRoundedRectangle (box, 5.0f);
        g.setColour (theme::accent.withAlpha (0.8f));
        g.drawRoundedRectangle (box, 5.0f, 1.0f);
        g.setColour (theme::textPrimary);
        g.setFont (font);
        g.drawText (text, box, juce::Justification::centred);
    }
}

void BlendPad::moveTo (juce::Point<float> screen, bool constrainToEdge)
{
    const auto n = static_cast<int> (slots.size());
    auto unit = toUnit (screen);
    if (constrainToEdge && n > 2)
        unit = blendpad::nearestEdgePoint (unit, n); // MIX-12: Shift = two-mic blend
    shares = blendpad::sharesForPosition (unit, n);
    repaint();
    if (onSharesChanged != nullptr)
        onSharesChanged (shares);
}

void BlendPad::mouseDown (const juce::MouseEvent& e)
{
    if (slots.size() < 2)
        return;
    dragging = true;
    moveTo (e.position, e.mods.isShiftDown());
}

void BlendPad::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging)
        moveTo (e.position, e.mods.isShiftDown());
}

void BlendPad::mouseUp (const juce::MouseEvent&)
{
    dragging = false;
    repaint();
}

void BlendPad::mouseDoubleClick (const juce::MouseEvent& e)
{
    // MIX-12: double-click a corner = 100 % of that mic.
    const auto corners = blendpad::corners (static_cast<int> (slots.size()));
    for (size_t i = 0; i < corners.size(); ++i)
        if (toScreen (corners[i]).getDistanceFrom (e.position) < 18.0f)
        {
            shares.assign (slots.size(), 0.0f);
            shares[i] = 1.0f;
            repaint();
            if (onSharesChanged != nullptr)
                onSharesChanged (shares);
            return;
        }
}

// ---------------------------------------------------------------------------------------------------------------------
MicBlendPanel::MicBlendPanel (EditorContext& c)
    : context (c)
    , blendPad (c)
{
    setTitle (strings::blendTitle);
    title.setText (strings::blendTitle, juce::dontSendNotification);
    styleCaption (title, theme::textSmall);
    styleCaption (padNote, theme::textBody, juce::Justification::centred);
    addAndMakeVisible (title);
    addChildComponent (padNote);
    addAndMakeVisible (blendPad);
    addAndMakeVisible (editingButton);
    addAndMakeVisible (blendMenuButton);
    editingButton.setTooltip (strings::tipEditing);
    editingButton.onClick = [this] { context.setEditLayer (-1); };
    blendMenuButton.setTooltip (strings::tipBlendMenu);
    blendMenuButton.onClick = [this] { showBlendMenu(); };

    modeBox = std::make_unique<ChoiceBox> (
        strings::mode, juce::StringArray { strings::linked, strings::freeMode }, [this]
        { return context.kit.getPadProperty (context.getSelectedPad(), state::kitIds::blendMode) == "free" ? 1 : 0; },
        [this] (int index)
        {
            context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::blendMode,
                                        index == 1 ? "free" : "linked");
        });
    modeBox->setTooltip (strings::tipBlendMode);
    lawBox = std::make_unique<ChoiceBox> (
        strings::law,
        juce::StringArray { strings::lawLibrary, strings::lawLinear, strings::lawEqualPower, strings::lawCompromise,
                            strings::lawSmart },
        [this]
        {
            return std::max (
                0, blendLaws.indexOf (
                       context.kit.getPadProperty (context.getSelectedPad(), state::kitIds::blendLaw).toString()));
        },
        [this] (int index)
        { context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::blendLaw, blendLaws[index]); });
    lawBox->setTooltip (strings::tipBlendLaw);
    addAndMakeVisible (*modeBox);
    addAndMakeVisible (*lawBox);

    blendPad.onSharesChanged = [this] (const std::vector<float>& shares)
    {
        auto raw = state::blend::getEditWeights (context.parameters, context.kit, context.getSelectedPad(),
                                                 context.getEditLayer());
        for (size_t i = 0; i < shownSlots.size() && i < shares.size(); ++i)
            raw[static_cast<size_t> (shownSlots[i])] = shares[i];
        state::blend::setEditWeights (context.parameters, context.kit, context.getSelectedPad(), context.getEditLayer(),
                                      raw);
    };

    context.addListener (this);
    rebuild();
}

MicBlendPanel::~MicBlendPanel()
{
    context.removeListener (this);
}

void MicBlendPanel::rebuild()
{
    const auto pad = context.getSelectedPad();
    auto& kit = context.kit;
    const auto mics = kit.getPadMics (pad);
    freeMode = kit.getPadProperty (pad, state::kitIds::blendMode).toString() == "free";

    std::vector<int> slots;
    for (const auto& mic : mics)
        if (mic.slot >= 0)
            slots.push_back (mic.slot);
    std::sort (slots.begin(), slots.end());

    const auto layer = context.getEditLayer();
    const auto names = kit.getLayerNames (pad);
    editingButton.setButtonText (strings::editing + (layer < 0 ? juce::String (strings::editingPad)
                                                               : "L" + juce::String (layer + 1) + " " + names[layer]));

    const auto structureChanged = slots != shownSlots || rows.size() != slots.size();
    shownSlots = slots;
    if (structureChanged)
    {
        rows.clear();
        for (const auto slot : slots)
        {
            MicRow row;
            row.slot = slot;
            for (const auto& mic : mics)
                if (mic.slot == slot)
                    row.micId = mic.id;
            row.value = std::make_unique<ValueControl> (ValueControl::Style::bar);
            row.polarity = std::make_unique<juce::TextButton> (strings::polarityShort);
            row.polarity->setClickingTogglesState (true);
            row.polarity->setTooltip (strings::tipMicPolarity);
            addAndMakeVisible (*row.value);
            addAndMakeVisible (*row.polarity);
            rows.push_back (std::move (row));
        }
    }

    const auto& info = context.micSlots();
    for (auto& row : rows)
    {
        const auto slot = row.slot;
        const auto& slotInfo = info[static_cast<size_t> (slot)];
        const bool isPurged = slotInfo.purged;
        row.value->setColour (isPurged ? theme::textSecondary.withAlpha (0.4f) : context.micColour (slot));
        row.value->setLabel (isPurged ? slotInfo.shortName + " (purged)" : slotInfo.shortName);
        row.value->setAlpha (isPurged ? 0.5f : 1.0f);
        row.polarity->setAlpha (isPurged ? 0.5f : 1.0f);
        row.polarity->setTitle (slotInfo.name + " " + strings::tipMicPolarity);
        row.polarity->setToggleState (kit.isMicPolarityFlipped (pad, row.micId), juce::dontSendNotification);
        row.polarity->onClick = [this, pad, id = row.micId, button = row.polarity.get()]
        { context.kit.setMicPolarityFlipped (pad, id, button->getToggleState()); };

        FunctionSource::Spec spec;
        spec.name = slotInfo.name;
        auto* parameters = &context.parameters;
        auto* kitPtr = &kit;
        if (layer < 0)
            if (auto* param = parameters->getParameter (params::padMicId (pad, slot)))
                spec.parameterIndex = param->getParameterIndex();
        if (freeMode)
        {
            // Free (MIX-02): the raw weight is the mic's fader, shown in dB.
            spec.range = { 0.0f, 1.0f };
            spec.defaultValue = params::faderUnityPosition;
            spec.get = [parameters, kitPtr, pad, layer, slot]
            { return state::blend::getEditWeights (*parameters, *kitPtr, pad, layer)[static_cast<size_t> (slot)]; };
            spec.set = [parameters, kitPtr, pad, layer, slot] (float v)
            {
                auto raw = state::blend::getEditWeights (*parameters, *kitPtr, pad, layer);
                raw[static_cast<size_t> (slot)] = v;
                state::blend::setEditWeights (*parameters, *kitPtr, pad, layer, raw);
            };
            spec.toText = [] (float v)
            {
                return params::formatDb (
                           juce::Decibels::gainToDecibels (engine::freeModeGain (v), params::faderMinDb)) +
                       " dB";
            };
            spec.fromText = [] (const juce::String& text)
            {
                const auto db = text.trim().startsWithIgnoreCase ("-inf") ? params::faderMinDb : text.getFloatValue();
                // Free mode taper: the fader taper with +6 dB at the top (Appendix A).
                return params::faderDbToPosition (db, 6.0f);
            };
            row.value->setTooltip (strings::tipMicFree);
        }
        else
        {
            // Linked (MIX-01/05): shares in %, the other mics keep their ratio.
            const auto count = static_cast<float> (std::max<size_t> (1, slots.size()));
            spec.range = { 0.0f, 100.0f };
            spec.defaultValue = 100.0f / count;
            spec.get = [parameters, kitPtr, pad, layer, slot]
            {
                const auto raw = state::blend::getEditWeights (*parameters, *kitPtr, pad, layer);
                return 100.0f * state::blend::shares (raw, kitPtr->getPadMics (pad))[static_cast<size_t> (slot)];
            };
            spec.set = [parameters, kitPtr, pad, layer, slot] (float v)
            { state::blend::setShare (*parameters, *kitPtr, pad, layer, slot, v / 100.0f); };
            spec.toText = [] (float v) { return juce::String (juce::roundToInt (v)) + "%"; };
            row.value->setTooltip (strings::tipMicShare);
        }
        row.value->setSource (std::make_unique<FunctionSource> (std::move (spec)));
    }

    modeBox->refresh();
    lawBox->refresh();
    lawBox->setEnabled (! freeMode);

    const auto showPad = ! freeMode && slots.size() >= 2;
    blendPad.setVisible (showPad);
    padNote.setVisible (! showPad && ! slots.empty());
    padNote.setText (freeMode ? strings::freeModeNoPad : strings::oneMicNoPad, juce::dontSendNotification);
    refreshValues();
    resized();
}

void MicBlendPanel::refreshValues()
{
    for (auto& row : rows)
        row.value->refresh();
    if (blendPad.isVisible())
    {
        const auto pad = context.getSelectedPad();
        const auto raw = state::blend::getEditWeights (context.parameters, context.kit, pad, context.getEditLayer());
        const auto allShares = state::blend::shares (raw, context.kit.getPadMics (pad));
        std::vector<float> shares;
        for (const auto slot : shownSlots)
            shares.push_back (allShares[static_cast<size_t> (slot)]);
        blendPad.setMics (shownSlots, shares);
    }
}

void MicBlendPanel::showBlendMenu()
{
    const auto pad = context.getSelectedPad();
    const auto layer = context.getEditLayer();
    auto& kit = context.kit;
    auto& parameters = context.parameters;
    juce::PopupMenu menu;
    menu.addItem (strings::menuCopyBlendAll,
                  [&kit, &parameters, pad]
                  {
                      juce::Array<int> all;
                      for (int p = 0; p < 16; ++p)
                          all.add (p);
                      state::blend::copyBlendToPads (parameters, kit, pad, all);
                  });
    menu.addItem (
        strings::menuCopyBlendCategory, [&kit, &parameters, pad]
        { state::blend::copyBlendToPads (parameters, kit, pad, state::blend::padsWithSameCategory (kit, pad)); });
    menu.addSeparator();
    menu.addItem (strings::menuCopyBlend, [this, &kit, &parameters, pad, layer]
                  { context.blendClipboard = state::blend::getEditWeights (parameters, kit, pad, layer); });
    menu.addItem (strings::menuPasteBlend, context.blendClipboard.has_value(), false,
                  [this, &kit, &parameters, pad, layer]
                  {
                      if (context.blendClipboard.has_value())
                          state::blend::setEditWeights (parameters, kit, pad, layer, *context.blendClipboard);
                  });
    // Blend presets (ST-05): the pad's blend with its layer overrides, matched by mic.
    menu.addSeparator();
    menu.addItem (strings::menuSaveBlend,
                  [this, pad]
                  {
                      dialogs::askForPresetFile (
                          this, strings::saveBlendTitle, state::presets::folder (state::presets::Kind::blend),
                          state::presets::extension (state::presets::Kind::blend), context.padName (pad),
                          [this, pad] (const juce::File& file)
                          {
                              state::presets::save (state::presets::makeBlend (context.parameters, context.kit, pad,
                                                                               file.getFileNameWithoutExtension()),
                                                    file);
                          });
                  });
    juce::PopupMenu blends;
    for (const auto& file : state::presets::list (state::presets::Kind::blend))
        blends.addItem (file.getFileNameWithoutExtension(),
                        [this, pad, file]
                        {
                            const auto result = context.processor.loadBlendPreset (file, pad);
                            if (result.failed() && context.showMessage != nullptr)
                                context.showMessage (result.getErrorMessage());
                        });
    if (blends.getNumItems() > 0)
        menu.addSubMenu (strings::menuLoadBlend, blends);

    if (layer >= 0)
    {
        menu.addSeparator();
        menu.addItem (strings::menuCopyPadToLayer, [&kit, &parameters, pad, layer]
                      { state::blend::copyPadBlendToLayer (parameters, kit, pad, layer); });
        menu.addItem (strings::menuCopyLayerToAll,
                      [&kit, pad, layer] { state::blend::copyLayerToAllLayers (kit, pad, layer); });
        menu.addItem (strings::menuResetLayer, [&kit, pad, layer] { state::blend::resetLayer (kit, pad, layer); });
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&blendMenuButton));
}

void MicBlendPanel::paint (juce::Graphics& g)
{
    theme::drawCard (g, getLocalBounds().toFloat(), theme::radius);
}

void MicBlendPanel::resized()
{
    auto area = getLocalBounds().reduced (10);
    auto top = area.removeFromTop (22);
    title.setBounds (top.removeFromLeft (80));
    blendMenuButton.setBounds (top.removeFromRight (64));
    top.removeFromRight (4);
    editingButton.setBounds (top);
    area.removeFromTop (6);

    auto bottom = area.removeFromBottom (24);
    modeBox->setBounds (bottom.removeFromLeft (bottom.getWidth() / 2).reduced (0, 0).withTrimmedRight (2));
    lawBox->setBounds (bottom.withTrimmedLeft (2));
    area.removeFromBottom (6);

    auto rowsArea = area.removeFromBottom (static_cast<int> (rows.size()) * rowHeight);
    for (auto& row : rows)
    {
        auto r = rowsArea.removeFromTop (rowHeight).reduced (0, 2);
        row.polarity->setBounds (r.removeFromRight (26));
        r.removeFromRight (4);
        row.value->setBounds (r);
    }
    area.removeFromBottom (4);
    blendPad.setBounds (area);
    padNote.setBounds (area);
}
} // namespace drumblend
