#include "gui/VelocityMap.h"

#include "engine/Blend.h"
#include "gui/Strings.h"
#include "gui/Theme.h"
#include "state/BlendCommands.h"

namespace drumblend
{
namespace
{
constexpr float axisWidth = 30.0f;
constexpr float nameWidth = 92.0f;
constexpr float tagWidth = 64.0f;

void drawPadlock (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour)
{
    const auto body = r.removeFromBottom (r.getHeight() * 0.55f);
    g.setColour (colour);
    g.fillRoundedRectangle (body, 1.5f);
    juce::Path shackle;
    shackle.addCentredArc (body.getCentreX(), body.getY(), body.getWidth() * 0.32f, r.getHeight() * 0.7f, 0.0f,
                           -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
    g.strokePath (shackle, juce::PathStrokeType (1.5f));
}
} // namespace

VelocityMicMap::VelocityMicMap (EditorContext& c)
    : context (c)
{
    setTooltip (strings::tipVelocityMap);
    setTitle (strings::velocityMapTitle);
    context.addListener (this);
    rebuild();
}

VelocityMicMap::~VelocityMicMap()
{
    context.removeListener (this);
}

void VelocityMicMap::rebuild()
{
    const auto pad = context.getSelectedPad();
    auto& kit = context.kit;
    rows.clear();
    zones = kit.getZones (pad);
    const auto enabled = kit.getLayerEnabled (pad);
    const auto names = kit.getLayerNames (pad);
    const auto locked = static_cast<int> (kit.getPadProperty (pad, state::kitIds::lockedLayer));
    const auto mics = kit.getPadMics (pad);
    const auto free = kit.getPadProperty (pad, state::kitIds::blendMode).toString() == "free";

    for (int l = 0; l < static_cast<int> (zones.size()); ++l)
    {
        Row row;
        row.layer = l;
        row.lo = zones[static_cast<size_t> (l)].first;
        row.hi = zones[static_cast<size_t> (l)].second;
        row.name = "L" + juce::String (l + 1) + (names[l].isNotEmpty() ? " " + names[l] : juce::String());
        row.enabled = l < static_cast<int> (enabled.size()) ? enabled[static_cast<size_t> (l)] : true;
        row.locked = locked == l;
        row.overridden = kit.getLayerBlend (pad, l).has_value();
        auto raw = state::blend::getLayerWeights (context.parameters, kit, pad, l);
        if (free)
            for (auto& w : raw)
                w = engine::freeModeGain (w); // Free: the bar shows the mics' level ratios
        row.shares = state::blend::shares (raw, mics);
        rows.push_back (row);
    }
    std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.lo > b.lo; });
    repaint();
}

juce::Rectangle<float> VelocityMicMap::mapArea() const
{
    return getLocalBounds().toFloat().reduced (4.0f, 6.0f).withTrimmedLeft (axisWidth);
}

float VelocityMicMap::velocityToY (float velocity) const
{
    const auto area = mapArea();
    return area.getBottom() - (velocity - 1.0f) / 127.0f * area.getHeight();
}

int VelocityMicMap::rowAt (float y) const
{
    for (size_t i = 0; i < rows.size(); ++i)
        if (y >= velocityToY (static_cast<float> (rows[i].hi + 1)) && y < velocityToY (static_cast<float> (rows[i].lo)))
            return static_cast<int> (i);
    return -1;
}

int VelocityMicMap::boundaryAt (float y) const
{
    for (size_t i = 0; i + 1 < rows.size(); ++i)
        if (std::abs (y - velocityToY (static_cast<float> (rows[i].lo))) <= 4.0f)
            return static_cast<int> (i);
    return -1;
}

juce::Rectangle<float> VelocityMicMap::tagArea (const Row& row) const
{
    const auto area = mapArea();
    const auto top = velocityToY (static_cast<float> (row.hi + 1));
    const auto bottom = velocityToY (static_cast<float> (row.lo));
    return { area.getRight() - tagWidth, top, tagWidth, bottom - top };
}

void VelocityMicMap::paint (juce::Graphics& g)
{
    const auto area = mapArea();
    if (rows.empty())
    {
        theme::drawWell (g, area, 6.0f);
        g.setColour (theme::textSecondary);
        g.setFont (theme::font (theme::textBody));
        g.drawFittedText (strings::noSoundOnPad, area.toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    // Recessed obsidian frame around the zone rows.
    theme::drawWell (g, area.expanded (1.0f), 6.0f);

    // Axis 1-127 (GUI-12) in crisp tabular mono.
    g.setFont (theme::monoFont (10.0f));
    for (const auto v : { 1, 32, 64, 96, 127 })
    {
        const auto y = velocityToY (static_cast<float> (v) + 0.5f);
        g.setColour (theme::textSecondary.withAlpha (0.85f));
        g.drawText (juce::String (v),
                    juce::Rectangle<float> (area.getX() - axisWidth, y - 6.0f, axisWidth - 6.0f, 12.0f),
                    juce::Justification::centredRight);
    }

    const auto slots = context.micSlots();
    const auto editLayer = context.getEditLayer();
    const auto lastLayer = context.getLastLayer (context.getSelectedPad());
    for (const auto& row : rows)
    {
        const auto top = velocityToY (static_cast<float> (row.hi + 1));
        const auto bottom = velocityToY (static_cast<float> (row.lo));
        const auto full = juce::Rectangle<float> (area.getX(), top, area.getWidth(), bottom - top).reduced (1.5f, 1.5f);
        auto r = full;
        juce::ColourGradient rowGrad (row.overridden ? theme::bg2Top : theme::bg2.darker (0.12f), r.getX(), r.getY(),
                                      row.overridden ? theme::bg2.darker (0.10f) : theme::bg1, r.getX(), r.getBottom(),
                                      false);
        g.setGradientFill (rowGrad);
        g.fillRoundedRectangle (r, 4.0f);

        // Paint live hit flash behind the mic bar so stacked mic colours stay vibrant and legible.
        const auto rowFlash = row.layer == lastLayer ? context.getLayerFlash (context.getSelectedPad()) : 0.0f;
        if (rowFlash > 0.0f)
        {
            g.setColour (theme::accent.withAlpha (0.24f * rowFlash));
            g.fillRoundedRectangle (full, 4.0f);
        }

        // Name and velocity range.
        auto nameArea = r.removeFromLeft (nameWidth).reduced (7.0f, 0.0f);
        g.setColour (row.enabled ? theme::textPrimary : theme::textSecondary);
        g.setFont (theme::semiBoldFont (theme::textSmall));
        const auto small = r.getHeight() < 26.0f;
        g.drawText (row.name, nameArea.withHeight (small ? r.getHeight() : r.getHeight() * 0.55f),
                    small ? juce::Justification::centredLeft : juce::Justification::bottomLeft, true);
        if (! small)
        {
            g.setColour (theme::textSecondary);
            g.setFont (theme::monoFont (10.0f));
            g.drawText (juce::String (row.lo) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (row.hi),
                        nameArea.withTrimmedTop (r.getHeight() * 0.55f), juce::Justification::topLeft);
        }
        if (row.locked)
            drawPadlock (
                g, juce::Rectangle<float> (10.0f, 12.0f).withCentre ({ nameArea.getRight() - 6.0f, r.getCentreY() }),
                theme::accent);

        // Tag: override amber pill / inherit muted text.
        auto tag = r.removeFromRight (tagWidth);
        if (row.overridden)
        {
            const auto pill = tag.withSizeKeepingCentre (std::min (54.0f, tag.getWidth() - 6.0f), 17.0f);
            g.setColour (theme::accent.withAlpha (0.16f));
            g.fillRoundedRectangle (pill, 8.5f);
            g.setColour (theme::accent.withAlpha (0.7f));
            g.drawRoundedRectangle (pill, 8.5f, 1.0f);
            g.setColour (theme::accentBright);
            g.setFont (theme::semiBoldFont (10.0f));
            g.drawText (strings::overrideTag, pill, juce::Justification::centred);
        }
        else
        {
            g.setColour (theme::textSecondary.withAlpha (0.8f));
            g.setFont (theme::font (10.5f));
            g.drawText (strings::inheritTag, tag, juce::Justification::centred);
        }

        // Stacked blend bar (GUI-13): rounded container with gradient-sheen segments.
        auto bar = r.reduced (4.0f, std::min (6.0f, r.getHeight() * 0.18f));
        g.saveState();
        juce::Path barClip;
        barClip.addRoundedRectangle (bar, 4.0f);
        g.reduceClipRegion (barClip);
        auto x = bar.getX();
        for (int slot = 0; slot < 8; ++slot)
        {
            const auto share = row.shares[static_cast<size_t> (slot)];
            if (share <= 0.0f)
                continue;
            const auto w = share * bar.getWidth();
            const auto segment = juce::Rectangle<float> (x, bar.getY(), w, bar.getHeight());
            const auto baseCol = context.micColour (slot).withAlpha (row.overridden ? 0.94f : 0.48f);
            juce::ColourGradient segGrad (baseCol.brighter (0.12f), segment.getX(), segment.getY(),
                                          baseCol.darker (0.12f), segment.getX(), segment.getBottom(), false);
            g.setGradientFill (segGrad);
            g.fillRect (segment);
            if (x > bar.getX() + 0.5f)
            {
                g.setColour (theme::bg0.withAlpha (0.75f));
                g.drawVerticalLine (juce::roundToInt (x), bar.getY(), bar.getBottom());
            }
            if (w >= 38.0f && bar.getHeight() >= 11.0f)
            {
                g.setColour (row.overridden ? theme::onAccent : theme::textPrimary.withAlpha (0.9f));
                g.setFont (theme::monoFont (10.0f, true));
                g.drawText (slots[static_cast<size_t> (slot)].shortName + " " +
                                juce::String (juce::roundToInt (share * 100.0f)) + "%",
                            segment.reduced (2.0f, 0.0f), juce::Justification::centred, true);
            }
            x += w;
        }
        g.restoreState();
        g.setColour (theme::bg0.withAlpha (0.6f));
        g.drawRoundedRectangle (bar, 4.0f, 1.0f);

        if (! row.enabled)
        {
            // GUI-15: disabled layers are hatched.
            g.saveState();
            g.reduceClipRegion (full.toNearestInt());
            g.setColour (theme::bg0.withAlpha (0.72f));
            for (auto hx = full.getX() - full.getHeight(); hx < full.getRight(); hx += 8.0f)
                g.drawLine (hx, full.getBottom(), hx + full.getHeight(), full.getY(), 2.0f);
            g.restoreState();
        }
        if (rowFlash > 0.0f)
        {
            g.setColour (theme::accentBright.withAlpha (0.55f * rowFlash));
            g.drawRoundedRectangle (full, 4.0f, 1.4f);
        }
        if (row.layer == editLayer)
        {
            g.setColour (theme::accent.withAlpha (0.25f));
            g.drawRoundedRectangle (full.expanded (0.5f), 4.5f, 2.5f);
            g.setColour (theme::accentBright);
            g.drawRoundedRectangle (full, 4.0f, 1.6f);
        }
    }

    // Draggable zone boundaries.
    for (size_t i = 0; i + 1 < rows.size(); ++i)
    {
        const auto y = velocityToY (static_cast<float> (rows[i].lo));
        const auto active = static_cast<int> (i) == hoverBoundary || static_cast<int> (i) == dragBoundary;
        g.setColour (active ? theme::accentBright : theme::line.withAlpha (0.9f));
        g.fillRect (area.getX() + 1.0f, y - (active ? 1.0f : 0.5f), area.getWidth() - 2.0f, active ? 2.0f : 1.0f);
    }

    // Live luminous velocity needle + mono velocity readout pill (GUI-15).
    if (shownMarker > 0.0f)
    {
        const auto y = velocityToY (shownMarker + 0.5f);
        g.setColour (theme::accentBright.withAlpha (0.28f));
        g.fillRect (area.getX(), y - 2.0f, area.getWidth(), 4.0f);
        g.setColour (theme::textPrimary);
        g.drawHorizontalLine (juce::roundToInt (y), area.getX() - 6.0f, area.getRight());
        juce::Path arrow;
        arrow.addTriangle (area.getX() - 7.0f, y - 4.0f, area.getX() - 7.0f, y + 4.0f, area.getX(), y);
        g.setColour (theme::accentBright);
        g.fillPath (arrow);

        const auto pillY = std::clamp (y - 7.0f, area.getY() + 2.0f, area.getBottom() - 16.0f);
        const auto pill = juce::Rectangle<float> (area.getRight() - tagWidth - 32.0f, pillY, 28.0f, 14.0f);
        g.setColour (theme::bg0.withAlpha (0.9f));
        g.fillRoundedRectangle (pill, 3.5f);
        g.setColour (theme::accent.withAlpha (0.85f));
        g.drawRoundedRectangle (pill, 3.5f, 0.9f);
        g.setColour (theme::textPrimary);
        g.setFont (theme::monoFont (9.5f, true));
        g.drawText (juce::String (juce::roundToInt (shownMarker)), pill, juce::Justification::centred);
    }
}

void VelocityMicMap::frame()
{
    if (! isVisibleInEditor (*this))
        return;
    const auto pad = context.getSelectedPad();
    const auto marker = context.getLastLayer (pad) >= 0 ? context.getLastVelocity (pad) : -1.0f;
    const auto flash = context.getLayerFlash (pad);
    const auto layer = context.getLastLayer (pad);
    if (! juce::approximatelyEqual (marker, shownMarker) || ! juce::approximatelyEqual (flash, shownFlash) ||
        layer != shownLayer)
    {
        shownMarker = marker;
        shownFlash = flash;
        shownLayer = layer;
        repaint();
    }
}

void VelocityMicMap::mouseMove (const juce::MouseEvent& e)
{
    const auto b = boundaryAt (e.position.y);
    setMouseCursor (b >= 0 ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
    if (b != hoverBoundary)
    {
        hoverBoundary = b;
        repaint();
    }
}

void VelocityMicMap::mouseDown (const juce::MouseEvent& e)
{
    const auto pad = context.getSelectedPad();
    if (const auto b = boundaryAt (e.position.y); b >= 0 && ! e.mods.isPopupMenu())
    {
        dragBoundary = b;
        dragStartY = e.position.y;
        dragStartValue = rows[static_cast<size_t> (b)].lo;
        return;
    }
    const auto index = rowAt (e.position.y);
    if (index < 0 || ! mapArea().contains (e.position))
    {
        context.setEditLayer (-1);
        return;
    }
    const auto& row = rows[static_cast<size_t> (index)];
    if (e.mods.isPopupMenu())
    {
        showRowMenu (index);
        return;
    }
    if (tagArea (row).contains (e.position))
    {
        // GUI-14: toggle Inherit <-> Override.
        if (row.overridden)
            state::blend::resetLayer (context.kit, pad, row.layer);
        else
            state::blend::copyPadBlendToLayer (context.parameters, context.kit, pad, row.layer);
    }
    context.setEditLayer (row.layer); // GUI-14: the Mic Blend panel edits this layer
}

void VelocityMicMap::mouseDrag (const juce::MouseEvent& e)
{
    if (dragBoundary < 0)
        return;
    const auto pixelsPerStep = mapArea().getHeight() / 127.0f;
    const auto fine = e.mods.isShiftDown() ? 0.25f : 1.0f; // GUI-12: Shift = fine
    const auto steps = (dragStartY - e.position.y) / std::max (0.5f, pixelsPerStep) * fine;
    setBoundary (dragBoundary, dragStartValue + juce::roundToInt (steps));
}

void VelocityMicMap::mouseUp (const juce::MouseEvent&)
{
    dragBoundary = -1;
    repaint();
}

void VelocityMicMap::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const auto b = boundaryAt (e.position.y); b >= 0)
        editBoundary (b);
}

void VelocityMicMap::setBoundary (int boundary, int lowOfUpper)
{
    if (! juce::isPositiveAndBelow (boundary + 1, static_cast<int> (rows.size())))
        return;
    const auto& upper = rows[static_cast<size_t> (boundary)];
    const auto& lower = rows[static_cast<size_t> (boundary + 1)];
    // Every layer keeps at least one velocity step (GUI-12: integers).
    const auto value = juce::jlimit (lower.lo + 1, upper.hi, lowOfUpper);
    if (value == upper.lo)
        return;
    auto newZones = zones;
    newZones[static_cast<size_t> (upper.layer)].first = value;
    newZones[static_cast<size_t> (lower.layer)].second = value - 1;
    context.kit.setZones (context.getSelectedPad(), newZones);
}

void VelocityMicMap::editBoundary (int boundary)
{
    auto* window =
        new juce::AlertWindow (strings::boundaryTitle, strings::boundaryPrompt, juce::MessageBoxIconType::NoIcon, this);
    window->addTextEditor ("value", juce::String (rows[static_cast<size_t> (boundary)].lo));
    window->addButton (strings::ok, 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton (strings::cancel, 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (
        true,
        juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<VelocityMicMap> (this), window, boundary] (int result)
            {
                if (result == 1 && safe != nullptr)
                    safe->setBoundary (boundary, window->getTextEditorContents ("value").getIntValue());
            }),
        true);
}

void VelocityMicMap::showRowMenu (int rowIndex)
{
    const auto row = rows[static_cast<size_t> (rowIndex)];
    const auto pad = context.getSelectedPad();
    auto& kit = context.kit;
    auto& parameters = context.parameters;
    juce::PopupMenu menu;
    menu.addSectionHeader (row.name);
    if (row.overridden)
        menu.addItem (strings::menuInherit, [&kit, pad, row] { state::blend::resetLayer (kit, pad, row.layer); });
    else
        menu.addItem (strings::menuOverride, [&kit, &parameters, pad, row]
                      { state::blend::copyPadBlendToLayer (parameters, kit, pad, row.layer); });
    menu.addItem (strings::menuCopyPadToLayer, [&kit, &parameters, pad, row]
                  { state::blend::copyPadBlendToLayer (parameters, kit, pad, row.layer); });
    menu.addItem (strings::menuCopyLayerToAll,
                  [&kit, pad, row] { state::blend::copyLayerToAllLayers (kit, pad, row.layer); });
    menu.addSeparator();
    menu.addItem (row.enabled ? strings::menuDisableLayer : strings::menuEnableLayer,
                  [&kit, pad, row] { kit.setLayerEnabled (pad, row.layer, ! row.enabled); });
    menu.addItem (row.locked ? strings::menuUnlockLayer : strings::menuLockLayer, [&kit, pad, row]
                  { kit.setPadProperty (pad, state::kitIds::lockedLayer, row.locked ? -1 : row.layer); });
    menu.addSeparator();
    menu.addItem (strings::menuResetZones, [&kit, pad] { kit.setZones (pad, {}); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

// ---------------------------------------------------------------------------------------------------------------------
namespace
{
class CurveValueInterface final : public juce::AccessibilityRangedNumericValueInterface
{
public:
    explicit CurveValueInterface (EditorContext& c)
        : context (c)
    {
    }
    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override
    {
        return 100.0 *
               static_cast<double> (context.kit.getPadProperty (context.getSelectedPad(), state::kitIds::curve));
    }
    void setValue (double v) override
    {
        context.kit.setPadProperty (context.getSelectedPad(), state::kitIds::curve,
                                    juce::jlimit (-1.0, 1.0, v / 100.0));
    }
    AccessibleValueRange getRange() const override { return { { -100.0, 100.0 }, 1.0 }; }

private:
    EditorContext& context;
};
} // namespace

CurveEditor::CurveEditor (EditorContext& c)
    : context (c)
{
    setTooltip (strings::tipCurve);
    setTitle (strings::curve);
    context.addListener (this);
}

CurveEditor::~CurveEditor()
{
    context.removeListener (this);
}

float CurveEditor::shape (int v, float curve, int vMin, int vMax)
{
    const auto x = static_cast<float> (juce::jlimit (1, 127, v) - 1) / 126.0f;
    const auto e = std::pow (4.0f, -juce::jlimit (-1.0f, 1.0f, curve));
    return static_cast<float> (vMin) + static_cast<float> (vMax - vMin) * std::pow (x, e);
}

juce::Rectangle<float> CurveEditor::graphArea() const
{
    return getLocalBounds().toFloat().reduced (8.0f);
}

void CurveEditor::paint (juce::Graphics& g)
{
    const auto pad = context.getSelectedPad();
    const auto curve = static_cast<float> (context.kit.getPadProperty (pad, state::kitIds::curve));
    const auto vMin = static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::velMin));
    const auto vMax = static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::velMax));
    const auto fixed = static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::fixedVelocity));

    theme::drawWell (g, getLocalBounds().toFloat(), 5.0f);
    const auto a = graphArea();

    // Subtle 2x2 internal grid + diagonal reference.
    g.setColour (theme::line.withAlpha (0.45f));
    g.drawHorizontalLine (juce::roundToInt (a.getCentreY()), a.getX(), a.getRight());
    g.drawVerticalLine (juce::roundToInt (a.getCentreX()), a.getY(), a.getBottom());
    g.drawLine (a.getX(), a.getBottom(), a.getRight(), a.getY(), 0.8f);

    auto toPoint = [a] (float in, float out)
    {
        return juce::Point<float> (a.getX() + (in - 1.0f) / 126.0f * a.getWidth(),
                                   a.getBottom() - (out - 1.0f) / 126.0f * a.getHeight());
    };
    juce::Path path;
    juce::Path fill;
    for (int v = 1; v <= 127; ++v)
    {
        const auto out = fixed > 0 ? static_cast<float> (fixed) : shape (v, curve, vMin, vMax);
        const auto p = toPoint (static_cast<float> (v), out);
        if (v == 1)
        {
            path.startNewSubPath (p);
            fill.startNewSubPath (a.getX(), a.getBottom());
            fill.lineTo (p);
        }
        else
        {
            path.lineTo (p);
            fill.lineTo (p);
        }
    }
    fill.lineTo (a.getRight(), a.getBottom());
    fill.closeSubPath();

    // Soft glowing amber area under the velocity curve.
    juce::ColourGradient areaGrad (theme::accent.withAlpha (0.24f), a.getX(), a.getY(), theme::accent.withAlpha (0.02f),
                                   a.getX(), a.getBottom(), false);
    g.setGradientFill (areaGrad);
    g.fillPath (fill);

    g.setColour (theme::accent.withAlpha (0.28f));
    g.strokePath (path, juce::PathStrokeType (4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (theme::accentBright);
    g.strokePath (path, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    if (fixed <= 0)
    {
        for (const auto pt : { toPoint (1.0f, static_cast<float> (vMin)), toPoint (127.0f, static_cast<float> (vMax)) })
        {
            theme::drawGlow (g, pt, 7.0f, theme::accent, 0.45f);
            g.setColour (theme::accentBright);
            g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (pt));
            g.setColour (theme::bg0);
            g.drawEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (pt), 1.0f);
        }
    }
    g.setColour (theme::textSecondary);
    g.setFont (theme::monoFont (10.0f));
    const auto text = fixed > 0 ? strings::fixedVelocity + juce::String (" ") + juce::String (fixed)
                                : juce::String (juce::roundToInt (curve * 100.0f));
    g.drawText (text, a.reduced (3.0f), juce::Justification::topLeft);
}

void CurveEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto pad = context.getSelectedPad();
    const auto a = graphArea();
    const auto fixed = static_cast<int> (context.kit.getPadProperty (pad, state::kitIds::fixedVelocity));
    startY = e.position.y;
    if (fixed > 0)
    {
        target = DragTarget::fixed;
        startValue = static_cast<float> (fixed);
    }
    else if (e.position.x < a.getX() + a.getWidth() * 0.15f)
    {
        target = DragTarget::minimum;
        startValue = static_cast<float> (context.kit.getPadProperty (pad, state::kitIds::velMin));
    }
    else if (e.position.x > a.getRight() - a.getWidth() * 0.15f)
    {
        target = DragTarget::maximum;
        startValue = static_cast<float> (context.kit.getPadProperty (pad, state::kitIds::velMax));
    }
    else
    {
        target = DragTarget::curve;
        startValue = static_cast<float> (context.kit.getPadProperty (pad, state::kitIds::curve));
    }
}

void CurveEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto pad = context.getSelectedPad();
    const auto dy = (startY - e.position.y) * (e.mods.isShiftDown() ? 0.25f : 1.0f);
    const auto velocityPerPixel = 126.0f / std::max (10.0f, graphArea().getHeight());
    auto& kit = context.kit;
    switch (target)
    {
        case DragTarget::curve:
            kit.setPadProperty (pad, state::kitIds::curve, juce::jlimit (-1.0f, 1.0f, startValue + dy / 100.0f));
            break;
        case DragTarget::minimum:
        {
            const auto vMax = static_cast<int> (kit.getPadProperty (pad, state::kitIds::velMax));
            kit.setPadProperty (pad, state::kitIds::velMin,
                                juce::jlimit (1, vMax, juce::roundToInt (startValue + dy * velocityPerPixel)));
            break;
        }
        case DragTarget::maximum:
        {
            const auto vMin = static_cast<int> (kit.getPadProperty (pad, state::kitIds::velMin));
            kit.setPadProperty (pad, state::kitIds::velMax,
                                juce::jlimit (vMin, 127, juce::roundToInt (startValue + dy * velocityPerPixel)));
            break;
        }
        case DragTarget::fixed:
            kit.setPadProperty (pad, state::kitIds::fixedVelocity,
                                juce::jlimit (1, 127, juce::roundToInt (startValue + dy * velocityPerPixel)));
            break;
    }
}

std::unique_ptr<juce::AccessibilityHandler> CurveEditor::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (
        *this, juce::AccessibilityRole::slider, juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<CurveValueInterface> (context) });
}
} // namespace drumblend
