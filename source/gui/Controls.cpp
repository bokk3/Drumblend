#include "gui/Controls.h"

#include "gui/Strings.h"
#include "gui/Theme.h"

namespace drumblend
{
namespace
{
float& valueClipboard()
{
    static float value = 0.0f;
    return value;
}
bool& valueClipboardSet()
{
    static bool set = false;
    return set;
}

class ControlValueInterface final : public juce::AccessibilityRangedNumericValueInterface
{
public:
    explicit ControlValueInterface (ValueControl& c)
        : control (c)
    {
    }
    bool isReadOnly() const override { return false; }
    double getCurrentValue() const override { return control.getValue(); }
    void setValue (double newValue) override { control.setValueFromUser (static_cast<float> (newValue)); }
    AccessibleValueRange getRange() const override
    {
        if (auto* s = control.getSource())
        {
            const auto r = s->getRange();
            return { { static_cast<double> (r.start), static_cast<double> (r.end) },
                     static_cast<double> (r.end - r.start) / 100.0 };
        }
        return {};
    }

private:
    ValueControl& control;
};
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
ParameterSource::ParameterSource (juce::RangedAudioParameter& p, float step, bool isBipolarValue)
    : parameter (p)
    , value (p.convertFrom0to1 (p.getValue()))
    , wheelStep (step)
    , bipolar (isBipolarValue)
    , attachment (p,
                  [this] (float v)
                  {
                      value = v;
                      if (onChange != nullptr)
                          onChange();
                  })
{
    attachment.sendInitialUpdate();
}

// ---------------------------------------------------------------------------------------------------------------------
ValueControl::ValueControl (Style s, std::unique_ptr<ValueSource> src)
    : style (s)
    , colour (theme::accent)
{
    setWantsKeyboardFocus (true);
    setRepaintsOnMouseActivity (true);
    setSource (std::move (src));
}

ValueControl::~ValueControl() = default;

void ValueControl::setSource (std::unique_ptr<ValueSource> src)
{
    source = std::move (src);
    if (source != nullptr)
    {
        source->onChange = [this] { refresh(); };
        setTitle (source->getName());
    }
    setEnabled (source != nullptr);
    refresh();
}

void ValueControl::setLabel (const juce::String& text)
{
    label = text;
    repaint();
}

void ValueControl::setColour (juce::Colour c)
{
    colour = c;
    repaint();
}

void ValueControl::setShowValue (bool show)
{
    showValue = show;
    repaint();
}

void ValueControl::refresh()
{
    const auto v = source != nullptr ? source->get() : 0.0f;
    if (! juce::exactlyEqual (v, value))
    {
        value = v;
        repaint();
        if (auto* handler = getAccessibilityHandler())
            handler->notifyAccessibilityEvent (juce::AccessibilityEvent::valueChanged);
    }
}

void ValueControl::setValueFromUser (float newValue)
{
    if (source == nullptr)
        return;
    const auto r = source->getRange();
    source->beginGesture();
    source->set (r.snapToLegalValue (juce::jlimit (r.start, r.end, newValue)));
    source->endGesture();
    refresh();
    if (onEdited != nullptr)
        onEdited();
}

juce::Rectangle<float> ValueControl::trackArea() const
{
    auto b = getLocalBounds().toFloat();
    if (style == Style::fader)
        return b.withTrimmedBottom (showValue ? 18.0f : 0.0f).reduced (0.0f, 8.0f);
    if (style == Style::knob)
    {
        b.removeFromTop (label.isNotEmpty() ? 14.0f : 0.0f);
        b.removeFromBottom (showValue ? 14.0f : 0.0f);
        const auto d = std::min (b.getWidth(), b.getHeight());
        return b.withSizeKeepingCentre (d, d);
    }
    if (style == Style::bar)
        return b.reduced (0.0f, 2.0f);
    return b.reduced (1.0f, 1.0f);
}

float ValueControl::positionFromMouse (juce::Point<float> p) const
{
    const auto t = trackArea();
    if (style == Style::bar)
        return juce::jlimit (0.0f, 1.0f, (p.x - t.getX()) / std::max (1.0f, t.getWidth()));
    return juce::jlimit (0.0f, 1.0f, (t.getBottom() - p.y) / std::max (1.0f, t.getHeight()));
}

void ValueControl::applyNormalised (float normalised)
{
    if (source == nullptr)
        return;
    const auto r = source->getRange();
    source->set (r.snapToLegalValue (r.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, normalised))));
    refresh();
    if (onEdited != nullptr)
        onEdited();
}

void ValueControl::resetToDefault()
{
    if (source != nullptr)
        setValueFromUser (source->getDefault());
}

void ValueControl::mouseDown (const juce::MouseEvent& e)
{
    if (source == nullptr)
        return;
    if (e.mods.isPopupMenu())
    {
        showMenu();
        return;
    }
    if (e.mods.isCommandDown())
    {
        showTextEntry(); // GUI-22: Ctrl/Cmd-click = type a value
        return;
    }
    if (e.mods.isAltDown())
    {
        resetToDefault(); // GUI-22: Alt/Option-click = reset
        return;
    }

    dragging = true;
    source->beginGesture();
    dragNormalised = source->getRange().convertTo0to1 (value);
    lastDrag = e.position;
    if (style == Style::bar && ! e.mods.isShiftDown())
    {
        dragNormalised = positionFromMouse (e.position); // bars jump to the click
        applyNormalised (dragNormalised);
    }
}

void ValueControl::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || source == nullptr)
        return;
    const auto delta = e.position - lastDrag;
    lastDrag = e.position;
    const auto fine = e.mods.isShiftDown() ? 0.1f : 1.0f; // GUI-22: Shift = fine
    const auto t = trackArea();
    float change = 0.0f;
    switch (style)
    {
        case Style::fader:
        case Style::mini:
            change = -delta.y / std::max (20.0f, t.getHeight());
            break;
        case Style::knob:
            change = (delta.x - delta.y) / 200.0f;
            break;
        case Style::bar:
            change = delta.x / std::max (20.0f, t.getWidth());
            break;
    }
    dragNormalised = juce::jlimit (0.0f, 1.0f, dragNormalised + change * fine);
    applyNormalised (dragNormalised);
}

void ValueControl::mouseUp (const juce::MouseEvent&)
{
    if (dragging && source != nullptr)
        source->endGesture();
    dragging = false;
}

void ValueControl::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        resetToDefault(); // GUI-22: double-click = reset
}

void ValueControl::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (source == nullptr || juce::exactlyEqual (wheel.deltaY, 0.0f))
        return;
    const auto direction = (wheel.deltaY > 0.0f) != wheel.isReversed ? 1.0f : -1.0f;
    const auto r = source->getRange();
    if (const auto step = source->getWheelStep(); step > 0.0f)
    {
        // GUI-22: 0.5 dB per notch on faders; from -inf the first notch goes to the bottom of the dB scale.
        auto v = value <= r.start ? (direction > 0.0f ? -60.0f : r.start) : value + direction * step;
        if (v < -60.0f && direction < 0.0f)
            v = r.start;
        setValueFromUser (v);
    }
    else
        setValueFromUser (r.convertFrom0to1 (
            juce::jlimit (0.0f, 1.0f, r.convertTo0to1 (value) + direction * (e.mods.isShiftDown() ? 0.002f : 0.01f))));
}

bool ValueControl::keyPressed (const juce::KeyPress& key)
{
    if (source == nullptr)
        return false;
    const auto r = source->getRange();
    const auto normalised = r.convertTo0to1 (value);
    const auto step = key.getModifiers().isShiftDown() ? 0.002f : 0.02f;
    if (key == juce::KeyPress::upKey || key == juce::KeyPress::rightKey)
        setValueFromUser (r.convertFrom0to1 (juce::jmin (1.0f, normalised + step)));
    else if (key == juce::KeyPress::downKey || key == juce::KeyPress::leftKey)
        setValueFromUser (r.convertFrom0to1 (juce::jmax (0.0f, normalised - step)));
    else if (key == juce::KeyPress::returnKey)
        showTextEntry();
    else
        return false;
    return true;
}

void ValueControl::showTextEntry()
{
    if (source == nullptr)
        return;
    textEntry = std::make_unique<juce::TextEditor>();
    auto* editor = textEntry.get();
    editor->setFont (theme::font (theme::textBody));
    editor->setJustification (juce::Justification::centred);
    editor->setText (source->toText (value), false);
    editor->selectAll();
    editor->setTitle (getTitle());
    const auto h = 22;
    auto area = getLocalBounds().withSizeKeepingCentre (std::max (getWidth(), 56), h);
    if (style == Style::fader)
        area = area.withY (getHeight() - h);
    editor->setBounds (area);
    addAndMakeVisible (editor);
    editor->grabKeyboardFocus();

    auto commit = [this]
    {
        if (textEntry == nullptr)
            return;
        const auto text = textEntry->getText();
        juce::MessageManager::callAsync (
            [safe = juce::Component::SafePointer<ValueControl> (this)]
            {
                if (safe != nullptr)
                    safe->textEntry.reset();
            });
        textEntry->setVisible (false);
        if (text.trim().isNotEmpty())
            setValueFromUser (source->fromText (text));
    };
    editor->onReturnKey = commit;
    editor->onFocusLost = commit;
    editor->onEscapeKey = [this]
    {
        textEntry->setVisible (false);
        juce::MessageManager::callAsync (
            [safe = juce::Component::SafePointer<ValueControl> (this)]
            {
                if (safe != nullptr)
                    safe->textEntry.reset();
            });
    };
}

void ValueControl::showMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (source->getName() + ": " + source->toText (value));
    menu.addItem (strings::resetValue, [this] { resetToDefault(); });
    menu.addItem (strings::copyValue,
                  [this]
                  {
                      valueClipboard() = value;
                      valueClipboardSet() = true;
                  });
    menu.addItem (strings::pasteValue, valueClipboardSet(), false, [this] { setValueFromUser (valueClipboard()); });
    if (const auto index = source->getParameterIndex(); index >= 0)
        if (auto* host = findParentComponentOfClass<ControlMenuHost>())
        {
            menu.addSeparator();
            host->addParameterMenuItems (menu, index);
        }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
}

void ValueControl::paint (juce::Graphics& g)
{
    const auto enabled = isEnabled() && source != nullptr;
    const auto normalised = source != nullptr ? source->getRange().convertTo0to1 (value) : 0.0f;
    const auto active = enabled ? colour : theme::textSecondary.withAlpha (0.45f);
    const auto text = source != nullptr && showValue ? source->toText (value) : juce::String();
    const auto t = trackArea();
    const auto focus = hasKeyboardFocus (false);
    const auto hovered = isMouseOverOrDragging() && enabled;

    switch (style)
    {
        case Style::fader:
        {
            // Machined recessed fader track with flanking calibrated unity ticks.
            const auto slot = juce::Rectangle<float> (t.getCentreX() - 2.5f, t.getY(), 5.0f, t.getHeight());
            g.setColour (theme::bg0);
            g.fillRoundedRectangle (slot, 2.5f);
            g.setColour (theme::line.withAlpha (0.75f));
            g.drawRoundedRectangle (slot, 2.5f, 0.8f);

            // Calibrated scale ticks beside track; prominent unity (0 dB at 75 %, MXR-15).
            for (const float p : { 0.15f, 0.35f, 0.55f, 0.75f, 0.90f })
            {
                const auto ty = t.getBottom() - p * t.getHeight();
                const auto isUnity = juce::exactlyEqual (p, 0.75f);
                const auto tickW = isUnity ? 7.0f : 3.5f;
                g.setColour (isUnity ? theme::textSecondary.withAlpha (0.7f) : theme::line.withAlpha (0.7f));
                g.drawHorizontalLine (juce::roundToInt (ty), slot.getX() - tickW - 2.0f, slot.getX() - 2.0f);
                g.drawHorizontalLine (juce::roundToInt (ty), slot.getRight() + 2.0f, slot.getRight() + tickW + 2.0f);
            }

            // Luminous vertical level fill.
            const auto y = t.getBottom() - normalised * t.getHeight();
            if (y < slot.getBottom() - 1.0f)
            {
                juce::ColourGradient fillGrad (active.withAlpha (0.85f), slot.getX(), y, active.withAlpha (0.18f),
                                               slot.getX(), slot.getBottom(), false);
                g.setGradientFill (fillGrad);
                g.fillRoundedRectangle (slot.withTop (y).reduced (0.8f, 0.0f), 1.8f);
            }

            // Sculpted studio fader cap with drop shadow, metallic body, specular top, and amber notch.
            const auto cap = juce::Rectangle<float> (std::min (t.getWidth() - 2.0f, 30.0f), 14.0f)
                                 .withCentre ({ t.getCentreX(), y });
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRoundedRectangle (cap.translated (0.0f, 2.0f), 3.5f);

            const auto capTop = hovered || focus ? juce::Colour (0xff4a556a) : juce::Colour (0xff3c4557);
            const auto capBot = hovered || focus ? juce::Colour (0xff2c3442) : juce::Colour (0xff232935);
            juce::ColourGradient capGrad (capTop, cap.getX(), cap.getY(), capBot, cap.getX(), cap.getBottom(), false);
            g.setGradientFill (capGrad);
            g.fillRoundedRectangle (cap, 3.5f);

            g.setColour (juce::Colours::white.withAlpha (0.22f));
            g.drawHorizontalLine (juce::roundToInt (cap.getY() + 1.0f), cap.getX() + 3.0f, cap.getRight() - 3.0f);
            g.setColour (focus ? theme::accentBright : theme::lineBright);
            g.drawRoundedRectangle (cap, 3.5f, 1.0f);

            // Luminous center indicator line across the cap.
            theme::drawGlow (g, { cap.getCentreX(), y }, 9.0f, active, hovered ? 0.35f : 0.18f);
            g.setColour (active.brighter (0.2f));
            g.fillRoundedRectangle (cap.getX() + 3.5f, y - 1.0f, cap.getWidth() - 7.0f, 2.0f, 1.0f);

            if (text.isNotEmpty())
            {
                g.setColour (hovered || focus ? theme::textPrimary : theme::textSecondary);
                g.setFont (theme::monoFont (10.5f));
                g.drawText (text, getLocalBounds().removeFromBottom (16), juce::Justification::centred);
            }
            break;
        }
        case Style::knob:
        {
            if (label.isNotEmpty())
            {
                g.setColour (hovered || focus ? theme::textPrimary : theme::textSecondary);
                g.setFont (theme::font (theme::textSmall));
                g.drawText (label, getLocalBounds().removeFromTop (14), juce::Justification::centred);
            }
            const auto r = t.reduced (3.0f);
            const auto centre = r.getCentre();
            const auto radius = r.getWidth() * 0.5f;
            const auto start = juce::MathConstants<float>::pi * 1.25f;
            const auto end = juce::MathConstants<float>::pi * 2.75f;

            // Outer recessed arc track.
            juce::Path back;
            back.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, start, end, true);
            g.setColour (theme::bg0);
            g.strokePath (back,
                          juce::PathStrokeType (3.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (theme::line.withAlpha (0.7f));
            g.strokePath (back,
                          juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            // Machined inner encoder cap with soft radial depth & specular rim.
            const auto capR = std::max (4.0f, radius - 4.2f);
            const auto capBounds = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);
            juce::ColourGradient capFill (hovered || focus ? theme::bg2Hover : theme::bg2Top, centre.x,
                                          capBounds.getY(), theme::bg0.brighter (0.06f), centre.x,
                                          capBounds.getBottom(), false);
            g.setGradientFill (capFill);
            g.fillEllipse (capBounds);
            g.setColour (focus ? theme::accentBright : (hovered ? theme::lineBright : theme::line));
            g.drawEllipse (capBounds, 1.0f);

            // Luminous value arc + subtle outer bloom (suppressed when the parameter reads "Off", e.g. Decay = Off).
            const auto from = source != nullptr && source->isBipolar() ? (start + end) * 0.5f : start;
            const auto angle = start + normalised * (end - start);
            const auto isOff = text.equalsIgnoreCase ("Off");
            if (! isOff && std::abs (angle - from) > 0.005f)
            {
                juce::Path arc;
                arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, std::min (from, angle),
                                   std::max (from, angle), true);
                g.setColour (active.withAlpha (hovered ? 0.28f : 0.16f));
                g.strokePath (arc,
                              juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (active.brighter (hovered ? 0.15f : 0.0f));
                g.strokePath (arc,
                              juce::PathStrokeType (2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            }

            // Precision pointer line + tip dot.
            const auto innerTip = centre.getPointOnCircumference (capR * 0.25f, angle);
            const auto outerTip = centre.getPointOnCircumference (std::max (2.0f, capR - 2.2f), angle);
            g.setColour (hovered || focus ? theme::accentBright : theme::textPrimary.withAlpha (0.88f));
            g.drawLine ({ innerTip, outerTip }, 1.8f);

            if (text.isNotEmpty())
            {
                g.setColour (hovered || focus ? theme::textPrimary : theme::textPrimary.withAlpha (0.88f));
                g.setFont (theme::monoFont (10.5f));
                g.drawText (text, getLocalBounds().removeFromBottom (14), juce::Justification::centred);
            }
            break;
        }
        case Style::bar:
        {
            const auto cr = 4.0f;
            g.setColour (theme::bg0);
            g.fillRoundedRectangle (t, cr);

            const auto fillWidth = t.getWidth() * normalised;
            if (source != nullptr && source->isBipolar())
            {
                const auto centre = t.getCentreX();
                const auto x = t.getX() + fillWidth;
                if (std::abs (x - centre) > 0.5f)
                {
                    const auto seg = juce::Rectangle<float>::leftTopRightBottom (
                        std::min (centre, x), t.getY() + 1.0f, std::max (centre, x), t.getBottom() - 1.0f);
                    g.setColour (active.darker (0.36f).withAlpha (0.92f));
                    g.fillRoundedRectangle (seg, 2.5f);
                    g.setColour (active.withAlpha (0.85f));
                    g.drawHorizontalLine (juce::roundToInt (seg.getY()), seg.getX() + 1.5f,
                                          std::max (seg.getX() + 1.5f, seg.getRight() - 1.5f));
                }
                // Crisp centre zero-reference tick for bipolar controls.
                g.setColour (theme::lineBright.withAlpha (0.85f));
                g.drawVerticalLine (juce::roundToInt (centre), t.getY() + 2.0f, t.getBottom() - 2.0f);
            }
            else if (fillWidth > 1.0f)
            {
                const auto seg = t.withWidth (fillWidth).reduced (0.5f);
                juce::ColourGradient grad (active.darker (0.44f).withAlpha (0.94f), seg.getX(), seg.getY(),
                                           active.darker (0.28f).withAlpha (0.96f), seg.getRight(), seg.getY(), false);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (seg, cr - 0.5f);
                // Luminous top rim preserves the studio amber/mic glow while keeping white text high-contrast.
                g.setColour (active.brighter (0.18f).withAlpha (0.85f));
                g.drawHorizontalLine (juce::roundToInt (seg.getY() + 0.5f), seg.getX() + 2.0f,
                                      std::max (seg.getX() + 2.0f, seg.getRight() - 2.0f));
            }

            g.setColour (focus ? theme::accent : (hovered ? theme::lineBright : theme::line));
            g.drawRoundedRectangle (t, cr, 1.0f);

            auto inner = t.reduced (7.0f, 0.0f).toNearestInt();
            // Subtle dark legibility shadow behind text over bright fills.
            if (label.isNotEmpty())
            {
                g.setFont (theme::semiBoldFont (theme::textSmall));
                g.setColour (theme::bg0.withAlpha (0.78f));
                g.drawText (label, inner.translated (0, 1), juce::Justification::centredLeft);
                g.setColour (theme::textPrimary);
                g.drawText (label, inner, juce::Justification::centredLeft);
            }
            if (text.isNotEmpty())
            {
                g.setFont (theme::monoFont (10.5f, true));
                g.setColour (theme::bg0.withAlpha (0.78f));
                g.drawText (text, inner.translated (0, 1), juce::Justification::centredRight);
                g.setColour (theme::textPrimary);
                g.drawText (text, inner, juce::Justification::centredRight);
            }
            break;
        }
        case Style::mini:
        {
            g.setColour (theme::bg0);
            g.fillRoundedRectangle (t, 2.0f);
            g.setColour (active);
            g.fillRoundedRectangle (t.withTop (t.getBottom() - normalised * t.getHeight()), 2.0f);
            if (focus)
            {
                g.setColour (theme::accent);
                g.drawRoundedRectangle (t, 2.0f, 1.0f);
            }
            break;
        }
    }
}

std::unique_ptr<juce::AccessibilityHandler> ValueControl::createAccessibilityHandler()
{
    return std::make_unique<juce::AccessibilityHandler> (
        *this, juce::AccessibilityRole::slider, juce::AccessibilityActions {},
        juce::AccessibilityHandler::Interfaces { std::make_unique<ControlValueInterface> (*this) });
}

// ---------------------------------------------------------------------------------------------------------------------
ParameterToggle::ParameterToggle (const juce::String& text, juce::Colour onColour)
    : juce::TextButton (text)
{
    setClickingTogglesState (true);
    setColour (juce::TextButton::buttonOnColourId, onColour);
    setColour (juce::TextButton::textColourOnId, theme::onAccent);
}

void ParameterToggle::bind (juce::RangedAudioParameter* parameter)
{
    attachment.reset();
    if (parameter != nullptr)
    {
        attachment = std::make_unique<juce::ButtonParameterAttachment> (*parameter, *this);
        setTitle (parameter->getName (64));
    }
    bound = parameter;
    setEnabled (parameter != nullptr);
}

void ParameterToggle::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || bound == nullptr)
    {
        juce::TextButton::mouseDown (e);
        return;
    }
    if (auto* host = findParentComponentOfClass<ControlMenuHost>())
    {
        juce::PopupMenu menu;
        menu.addSectionHeader (bound->getName (64));
        host->addParameterMenuItems (menu, bound->getParameterIndex());
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }
}

void ParameterToggle::clicked (const juce::ModifierKeys& modifiers)
{
    if (modifiers.isAltDown() && onAltClick != nullptr)
        onAltClick();
    else
        juce::TextButton::clicked (modifiers);
}

// ---------------------------------------------------------------------------------------------------------------------
ChoiceBox::ChoiceBox (const juce::String& title, const juce::StringArray& items, std::function<int()> get,
                      std::function<void (int)> set)
    : getIndex (std::move (get))
    , setIndex (std::move (set))
{
    setTitle (title);
    addItemList (items, 1);
    onChange = [this]
    {
        if (setIndex != nullptr && getSelectedId() > 0)
            setIndex (getSelectedId() - 1);
    };
    refresh();
}

void ChoiceBox::refresh()
{
    if (getIndex != nullptr)
        setSelectedId (getIndex() + 1, juce::dontSendNotification);
}

void styleCaption (juce::Label& label, float size, juce::Justification j)
{
    label.setColour (juce::Label::textColourId, theme::textSecondary);
    label.setFont (theme::font (size));
    label.setJustificationType (j);
    label.setInterceptsMouseClicks (false, false);
}
} // namespace drumblend
