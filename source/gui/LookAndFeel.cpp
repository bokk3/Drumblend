#include "gui/LookAndFeel.h"

#include "gui/Theme.h"

namespace drumblend
{
DrumBlendLookAndFeel::DrumBlendLookAndFeel()
{
    using namespace theme;
    setColourScheme ({ bg0, bg1, bg2, line, textPrimary, bg2, textPrimary, accent, textPrimary });

    setColour (juce::ResizableWindow::backgroundColourId, bg0);
    setColour (juce::TextButton::buttonColourId, bg2);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, textPrimary);
    setColour (juce::TextButton::textColourOnId, onAccent);
    setColour (juce::ToggleButton::textColourId, textPrimary);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::tickDisabledColourId, textSecondary);
    setColour (juce::ComboBox::backgroundColourId, bg2);
    setColour (juce::ComboBox::outlineColourId, line);
    setColour (juce::ComboBox::textColourId, textPrimary);
    setColour (juce::ComboBox::arrowColourId, textSecondary);
    setColour (juce::PopupMenu::backgroundColourId, bg1);
    setColour (juce::PopupMenu::textColourId, textPrimary);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.22f));
    setColour (juce::PopupMenu::highlightedTextColourId, textPrimary);
    setColour (juce::PopupMenu::headerTextColourId, textSecondary);
    setColour (juce::Label::textColourId, textPrimary);
    setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textWhenEditingColourId, textPrimary);
    setColour (juce::Label::backgroundWhenEditingColourId, bg0);
    setColour (juce::Label::outlineWhenEditingColourId, accent);
    setColour (juce::TextEditor::backgroundColourId, bg0);
    setColour (juce::TextEditor::textColourId, textPrimary);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.35f));
    setColour (juce::CaretComponent::caretColourId, accentBright);
    setColour (juce::ListBox::backgroundColourId, bg1);
    setColour (juce::ListBox::outlineColourId, line);
    setColour (juce::ScrollBar::thumbColourId, lineBright);
    setColour (juce::TooltipWindow::backgroundColourId, bg2Top);
    setColour (juce::TooltipWindow::textColourId, textPrimary);
    setColour (juce::TooltipWindow::outlineColourId, lineBright);
    setColour (juce::Slider::thumbColourId, accent);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, bg0);
    setColour (juce::Slider::textBoxTextColourId, textPrimary);
    setColour (juce::Slider::textBoxOutlineColourId, line);
    setColour (juce::Slider::textBoxBackgroundColourId, bg0);
    setColour (juce::AlertWindow::backgroundColourId, bg1);
    setColour (juce::AlertWindow::textColourId, textPrimary);
    setColour (juce::AlertWindow::outlineColourId, lineBright);
    setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, accent.withAlpha (0.22f));
    setColour (juce::TableHeaderComponent::textColourId, textSecondary);
    setColour (juce::TableHeaderComponent::backgroundColourId, bg1Top);
    setColour (juce::TableHeaderComponent::outlineColourId, line);
    setColour (juce::TableHeaderComponent::highlightColourId, bg2Hover);
}

juce::Typeface::Ptr DrumBlendLookAndFeel::getTypefaceForFont (const juce::Font& f)
{
    if (f.getTypefaceName().containsIgnoreCase ("JetBrains"))
        return theme::monoTypeface (f.isBold());
    return theme::uiTypeface (f.isBold(), false);
}

void DrumBlendLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                 const juce::Colour& background, bool highlighted, bool down)
{
    const auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto on = button.getToggleState();
    const auto enabled = button.isEnabled();
    const auto r = theme::controlRadius;

    const auto flatLeft = button.isConnectedOnLeft();
    const auto flatRight = button.isConnectedOnRight();
    const auto flatTop = button.isConnectedOnTop();
    const auto flatBottom = button.isConnectedOnBottom();

    juce::Path shape;
    shape.addRoundedRectangle (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(), r, r,
                               ! (flatLeft || flatTop), ! (flatRight || flatTop), ! (flatLeft || flatBottom),
                               ! (flatRight || flatBottom));

    auto base = on ? button.findColour (juce::TextButton::buttonOnColourId) : background;
    if (! enabled)
        base = base.withMultipliedAlpha (0.42f);
    else if (down)
        base = base.brighter (0.12f);
    else if (highlighted)
        base = on ? base.brighter (0.08f) : theme::bg2Hover;

    const auto topCol = on ? base.brighter (0.14f) : base.brighter (0.08f);
    const auto botCol = on ? base.darker (0.12f) : base.darker (0.06f);
    juce::ColourGradient grad (topCol, bounds.getX(), bounds.getY(), botCol, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill (grad);
    g.fillPath (shape);

    // Subtle specular top catch on enabled buttons.
    if (enabled && bounds.getWidth() > 14.0f)
    {
        g.setColour (on ? juce::Colours::white.withAlpha (0.28f) : theme::specular);
        g.drawHorizontalLine (juce::roundToInt (bounds.getY() + 1.0f), bounds.getX() + (flatLeft ? 1.0f : r * 0.7f),
                              bounds.getRight() - (flatRight ? 1.0f : r * 0.7f));
    }

    const auto border = on ? base.brighter (0.28f) : (highlighted && enabled ? theme::lineBright : theme::line);
    g.setColour (enabled ? border : border.withAlpha (0.45f));
    g.strokePath (shape, juce::PathStrokeType (1.0f));

    if (button.hasKeyboardFocus (false))
    {
        g.setColour (theme::accentBright.withAlpha (0.85f));
        g.strokePath (shape, juce::PathStrokeType (1.4f));
    }
}

juce::Font DrumBlendLookAndFeel::getTextButtonFont (juce::TextButton& button, int buttonHeight)
{
    const auto sz = std::min (theme::textBody, static_cast<float> (buttonHeight) * 0.56f);
    return juce::Font (button.getToggleState() ? theme::semiBoldFont (sz) : theme::font (sz));
}

void DrumBlendLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    // Small indents, so short labels (M, S, Ø) fit in narrow mixer strips.
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.setColour (
        button
            .findColour (button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
            .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.45f));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (2, 1), juce::Justification::centred, 1,
                      0.82f);
}

void DrumBlendLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    const auto box =
        juce::Rectangle<float> (2.0f, (static_cast<float> (button.getHeight()) - 16.0f) * 0.5f, 16.0f, 16.0f);
    const auto checked = button.getToggleState();
    if (checked)
    {
        juce::ColourGradient fill (theme::accentBright, box.getX(), box.getY(), theme::accent, box.getX(),
                                   box.getBottom(), false);
        g.setGradientFill (fill);
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (theme::accentBright.withAlpha (0.7f));
        g.drawRoundedRectangle (box, 4.0f, 1.0f);

        juce::Path tick;
        tick.startNewSubPath (box.getX() + 4.0f, box.getCentreY() + 0.3f);
        tick.lineTo (box.getX() + 7.0f, box.getBottom() - 4.0f);
        tick.lineTo (box.getRight() - 3.5f, box.getY() + 4.2f);
        g.setColour (theme::onAccent);
        g.strokePath (tick, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else
    {
        g.setColour (highlighted ? theme::bg2Hover : theme::bg0);
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (highlighted ? theme::lineBright : theme::line);
        g.drawRoundedRectangle (box, 4.0f, 1.0f);
    }

    g.setColour (button.isEnabled() ? theme::textPrimary : theme::textSecondary);
    g.setFont (theme::font (theme::textBody));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().withTrimmedLeft (24),
                      juce::Justification::centredLeft, 1);
}

void DrumBlendLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int,
                                         juce::ComboBox& box)
{
    const auto bounds =
        juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height)).reduced (0.5f);
    const auto enabled = box.isEnabled();
    const auto hovered = box.isMouseOver() && enabled;
    const auto base = hovered ? theme::bg2Hover : box.findColour (juce::ComboBox::backgroundColourId);
    juce::ColourGradient grad (base.brighter (0.06f).withMultipliedAlpha (enabled ? 1.0f : 0.45f), bounds.getX(),
                               bounds.getY(), base.darker (0.08f).withMultipliedAlpha (enabled ? 1.0f : 0.45f),
                               bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (bounds, theme::controlRadius);

    if (enabled)
    {
        g.setColour (theme::specular);
        g.drawHorizontalLine (1, bounds.getX() + 4.0f, bounds.getRight() - 4.0f);
    }

    g.setColour (box.hasKeyboardFocus (true)
                     ? theme::accent
                     : (hovered ? theme::lineBright : box.findColour (juce::ComboBox::outlineColourId)));
    g.drawRoundedRectangle (bounds, theme::controlRadius, 1.0f);

    // Refined thin vector chevron.
    const auto arrowX = static_cast<float> (width) - 11.5f;
    const auto arrowY = static_cast<float> (height) * 0.5f;
    juce::Path chevron;
    chevron.startNewSubPath (arrowX - 3.6f, arrowY - 1.6f);
    chevron.lineTo (arrowX, arrowY + 2.2f);
    chevron.lineTo (arrowX + 3.6f, arrowY - 1.6f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (enabled ? 0.9f : 0.35f));
    g.strokePath (chevron, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font DrumBlendLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::Font (theme::font (std::min (theme::textBody, static_cast<float> (box.getHeight()) * 0.58f)));
}

void DrumBlendLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (7, 1, box.getWidth() - 23, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font DrumBlendLookAndFeel::getPopupMenuFont()
{
    return juce::Font (theme::font (theme::textBody));
}

void DrumBlendLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    juce::ColourGradient grad (theme::bg1Top, 0.0f, 0.0f, theme::bg1, 0.0f, r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (theme::lineBright);
    g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.0f);
}

void DrumBlendLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                          bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x + 2, thumbStart + 1, width - 4, std::max (8, thumbSize - 2))
                                : juce::Rectangle<int> (thumbStart + 1, y + 2, std::max (8, thumbSize - 2), height - 4);
    g.setColour (over || down ? theme::accent.withAlpha (0.75f) : theme::lineBright.withAlpha (0.75f));
    g.fillRoundedRectangle (thumb.toFloat(), 3.0f);
}

void DrumBlendLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    juce::ColourGradient grad (theme::bg2Top, 0.0f, 0.0f, theme::bg1, 0.0f, bounds.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (bounds, 6.0f);
    g.setColour (theme::lineBright);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textBody));
    g.drawFittedText (text, bounds.reduced (9.0f, 5.0f).toNearestInt(), juce::Justification::centredLeft, 4);
}

juce::Rectangle<int> DrumBlendLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> screenPos,
                                                             juce::Rectangle<int> parentArea)
{
    const juce::Font f (theme::font (theme::textBody));
    const auto textWidth = juce::GlyphArrangement::getStringWidthInt (f, text);
    const auto w = std::min (360, textWidth + 20);
    const auto lines = std::max (1, (textWidth + 19) / 340 + 1);
    const auto h = static_cast<int> (static_cast<float> (lines) * f.getHeight()) + 12;
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
        .constrainedWithin (parentArea);
}

void DrumBlendLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float pos, float,
                                             float, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, pos, 0.0f, 0.0f, style, slider);
        return;
    }
    const auto track = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y + height / 2 - 2),
                                               static_cast<float> (width), 4.0f);
    g.setColour (theme::bg0);
    g.fillRoundedRectangle (track, 2.0f);
    const auto col = slider.isEnabled() ? theme::accent : theme::textSecondary;
    juce::ColourGradient fill (theme::accentDim, track.getX(), track.getY(), col, pos, track.getY(), false);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (track.withRight (pos), 2.0f);
    theme::drawGlow (g, { pos, track.getCentreY() }, 9.0f, col, 0.3f);
    g.setColour (theme::textPrimary);
    g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ pos, track.getCentreY() }));
    g.setColour (col);
    g.drawEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ pos, track.getCentreY() }), 1.5f);
}

juce::Label* DrumBlendLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (theme::monoFont (theme::textSmall));
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return label;
}

void DrumBlendLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (theme::bg0);
    g.fillRoundedRectangle (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height), theme::controlRadius);
}

void DrumBlendLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    const auto focused = editor.hasKeyboardFocus (true);
    g.setColour (focused ? theme::accent : theme::line);
    g.drawRoundedRectangle (0.5f, 0.5f, static_cast<float> (width) - 1.0f, static_cast<float> (height) - 1.0f,
                            theme::controlRadius, focused ? 1.4f : 1.0f);
}

void DrumBlendLookAndFeel::drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& header)
{
    const auto r = header.getLocalBounds().toFloat();
    juce::ColourGradient grad (theme::bg2, 0.0f, 0.0f, theme::bg1, 0.0f, r.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (r);
    g.setColour (theme::line);
    g.drawHorizontalLine (header.getHeight() - 1, 0.0f, r.getWidth());
}

void DrumBlendLookAndFeel::drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent&,
                                                  const juce::String& columnName, int, int width, int height,
                                                  bool isMouseOver, bool, int columnFlags)
{
    if (isMouseOver)
    {
        g.setColour (theme::bg2Hover.withAlpha (0.5f));
        g.fillRect (0, 0, width, height);
    }
    auto area = juce::Rectangle<int> (width, height).reduced (8, 0);
    if ((columnFlags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0)
    {
        const auto asc = (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
        const auto ax = static_cast<float> (area.removeFromRight (12).getCentreX());
        const auto ay = static_cast<float> (height) * 0.5f;
        juce::Path tri;
        if (asc)
            tri.addTriangle (ax - 3.0f, ay + 2.0f, ax + 3.0f, ay + 2.0f, ax, ay - 2.5f);
        else
            tri.addTriangle (ax - 3.0f, ay - 2.0f, ax + 3.0f, ay - 2.0f, ax, ay + 2.5f);
        g.setColour (theme::accent);
        g.fillPath (tri);
    }
    g.setColour (theme::textSecondary);
    g.setFont (theme::semiBoldFont (theme::textSmall));
    g.drawFittedText (columnName.toUpperCase(), area, juce::Justification::centredLeft, 1);
}
} // namespace drumblend
