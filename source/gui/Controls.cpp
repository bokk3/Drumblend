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
    const auto active = enabled ? colour : theme::textSecondary.withAlpha (0.5f);
    const auto text = source != nullptr && showValue ? source->toText (value) : juce::String();
    const auto t = trackArea();
    const auto focus = hasKeyboardFocus (false);

    switch (style)
    {
        case Style::fader:
        {
            const auto slot = juce::Rectangle<float> (t.getCentreX() - 2.0f, t.getY(), 4.0f, t.getHeight());
            g.setColour (theme::bg0);
            g.fillRoundedRectangle (slot, 2.0f);
            // Unity mark (0 dB at 75 %, MXR-15).
            g.setColour (theme::line);
            const auto unityY = t.getBottom() - 0.75f * t.getHeight();
            g.drawHorizontalLine (juce::roundToInt (unityY), t.getX() + 2.0f, t.getRight() - 2.0f);
            const auto y = t.getBottom() - normalised * t.getHeight();
            g.setColour (active.withAlpha (0.35f));
            g.fillRoundedRectangle (slot.withTop (y), 2.0f);
            const auto cap =
                juce::Rectangle<float> (std::min (t.getWidth(), 28.0f), 12.0f).withCentre ({ t.getCentreX(), y });
            g.setColour (isMouseOverOrDragging() || focus ? theme::textPrimary : theme::textPrimary.withAlpha (0.85f));
            g.fillRoundedRectangle (cap, 3.0f);
            g.setColour (active);
            g.drawHorizontalLine (juce::roundToInt (y), cap.getX() + 3.0f, cap.getRight() - 3.0f);
            if (text.isNotEmpty())
            {
                g.setColour (theme::textPrimary);
                g.setFont (theme::font (theme::textSmall));
                g.drawText (text, getLocalBounds().removeFromBottom (16), juce::Justification::centred);
            }
            break;
        }
        case Style::knob:
        {
            if (label.isNotEmpty())
            {
                g.setColour (theme::textSecondary);
                g.setFont (theme::font (theme::textSmall));
                g.drawText (label, getLocalBounds().removeFromTop (14), juce::Justification::centred);
            }
            const auto r = t.reduced (3.0f);
            const auto start = juce::MathConstants<float>::pi * 1.25f;
            const auto end = juce::MathConstants<float>::pi * 2.75f;
            const auto radius = r.getWidth() * 0.5f;
            juce::Path back;
            back.addCentredArc (r.getCentreX(), r.getCentreY(), radius, radius, 0.0f, start, end, true);
            g.setColour (theme::bg0);
            g.strokePath (back,
                          juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto from = source != nullptr && source->isBipolar() ? (start + end) * 0.5f : start;
            const auto angle = start + normalised * (end - start);
            juce::Path arc;
            arc.addCentredArc (r.getCentreX(), r.getCentreY(), radius, radius, 0.0f, std::min (from, angle),
                               std::max (from, angle), true);
            g.setColour (active);
            g.strokePath (arc,
                          juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            const auto tip = r.getCentre().getPointOnCircumference (radius - 5.0f, angle);
            g.setColour (focus || isMouseOverOrDragging() ? theme::textPrimary : theme::textSecondary);
            g.drawLine ({ r.getCentre(), tip }, 2.0f);
            if (text.isNotEmpty())
            {
                g.setColour (theme::textPrimary);
                g.setFont (theme::font (theme::textSmall));
                g.drawText (text, getLocalBounds().removeFromBottom (14), juce::Justification::centred);
            }
            break;
        }
        case Style::bar:
        {
            g.setColour (theme::bg0);
            g.fillRoundedRectangle (t, 3.0f);
            const auto fillWidth = t.getWidth() * normalised;
            if (source != nullptr && source->isBipolar())
            {
                const auto centre = t.getCentreX();
                const auto x = t.getX() + fillWidth;
                g.setColour (active.withAlpha (0.8f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::min (centre, x), t.getY(),
                                                                        std::max (centre, x), t.getBottom()));
            }
            else
            {
                g.setColour (active.withAlpha (0.85f));
                g.fillRoundedRectangle (t.withWidth (fillWidth), 3.0f);
            }
            g.setColour (focus ? theme::accent : theme::line);
            g.drawRoundedRectangle (t, 3.0f, 1.0f);
            g.setFont (theme::font (theme::textSmall));
            g.setColour (theme::textPrimary);
            auto inner = t.reduced (6.0f, 0.0f).toNearestInt();
            if (label.isNotEmpty())
                g.drawText (label, inner, juce::Justification::centredLeft);
            if (text.isNotEmpty())
                g.drawText (text, inner, juce::Justification::centredRight);
            break;
        }
        case Style::mini:
        {
            g.setColour (theme::bg0);
            g.fillRect (t);
            g.setColour (active);
            g.fillRect (t.withTop (t.getBottom() - normalised * t.getHeight()));
            if (focus)
            {
                g.setColour (theme::accent);
                g.drawRect (t, 1.0f);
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
