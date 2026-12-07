#include "gui/LookAndFeel.h"

#include "gui/Theme.h"

namespace drumblend
{
DrumBlendLookAndFeel::DrumBlendLookAndFeel()
{
#if JUCE_WINDOWS
    setDefaultSansSerifTypefaceName ("Segoe UI");
#endif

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
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.25f));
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
    setColour (juce::CaretComponent::caretColourId, accent);
    setColour (juce::ListBox::backgroundColourId, bg1);
    setColour (juce::ListBox::outlineColourId, line);
    setColour (juce::ScrollBar::thumbColourId, line.brighter (0.3f));
    setColour (juce::TooltipWindow::backgroundColourId, bg2);
    setColour (juce::TooltipWindow::textColourId, textPrimary);
    setColour (juce::TooltipWindow::outlineColourId, line);
    setColour (juce::Slider::thumbColourId, accent);
    setColour (juce::Slider::trackColourId, accent);
    setColour (juce::Slider::backgroundColourId, bg0);
    setColour (juce::Slider::textBoxTextColourId, textPrimary);
    setColour (juce::Slider::textBoxOutlineColourId, line);
    setColour (juce::Slider::textBoxBackgroundColourId, bg0);
    setColour (juce::AlertWindow::backgroundColourId, bg1);
    setColour (juce::AlertWindow::textColourId, textPrimary);
    setColour (juce::AlertWindow::outlineColourId, line);
    setColour (juce::DirectoryContentsDisplayComponent::highlightColourId, accent.withAlpha (0.25f));
    setColour (juce::TableHeaderComponent::textColourId, textSecondary);
    setColour (juce::TableHeaderComponent::backgroundColourId, bg2);
    setColour (juce::TableHeaderComponent::outlineColourId, line);
    setColour (juce::TableHeaderComponent::highlightColourId, bg2.brighter (0.1f));
}

void DrumBlendLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                                 const juce::Colour& background, bool highlighted, bool down)
{
    auto bounds = button.getLocalBounds().toFloat().reduced (0.5f);
    const auto on = button.getToggleState();
    auto fill = on ? button.findColour (juce::TextButton::buttonOnColourId) : background;
    if (! button.isEnabled())
        fill = fill.withMultipliedAlpha (0.4f);
    else if (down)
        fill = fill.brighter (0.15f);
    else if (highlighted)
        fill = fill.brighter (0.08f);

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, theme::radius - 2.0f);
    g.setColour (on ? fill.brighter (0.2f) : theme::line);
    g.drawRoundedRectangle (bounds, theme::radius - 2.0f, 1.0f);

    if (button.hasKeyboardFocus (false))
    {
        g.setColour (theme::accent.withAlpha (0.8f));
        g.drawRoundedRectangle (bounds.reduced (1.0f), theme::radius - 3.0f, 1.0f);
    }
}

juce::Font DrumBlendLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (theme::font (std::min (theme::textBody, static_cast<float> (buttonHeight) * 0.6f)));
}

void DrumBlendLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool)
{
    // Small indents, so short labels (M, S, Ø) fit in narrow mixer strips.
    g.setFont (getTextButtonFont (button, button.getHeight()));
    g.setColour (
        button
            .findColour (button.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId)
            .withMultipliedAlpha (button.isEnabled() ? 1.0f : 0.5f));
    g.drawFittedText (button.getButtonText(), button.getLocalBounds().reduced (2, 1), juce::Justification::centred, 1,
                      0.8f);
}

void DrumBlendLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
{
    const auto box =
        juce::Rectangle<float> (2.0f, (static_cast<float> (button.getHeight()) - 16.0f) * 0.5f, 16.0f, 16.0f);
    g.setColour (highlighted ? theme::bg2.brighter (0.1f) : theme::bg2);
    g.fillRoundedRectangle (box, 3.0f);
    g.setColour (button.getToggleState() ? theme::accent : theme::line);
    g.drawRoundedRectangle (box, 3.0f, 1.0f);
    if (button.getToggleState())
    {
        juce::Path tick;
        tick.startNewSubPath (box.getX() + 4.0f, box.getCentreY());
        tick.lineTo (box.getX() + 7.0f, box.getBottom() - 4.0f);
        tick.lineTo (box.getRight() - 3.5f, box.getY() + 4.0f);
        g.strokePath (tick, juce::PathStrokeType (2.0f));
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
    g.setColour (
        box.findColour (juce::ComboBox::backgroundColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.5f));
    g.fillRoundedRectangle (bounds, theme::radius - 2.0f);
    g.setColour (box.hasKeyboardFocus (true) ? theme::accent : box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (bounds, theme::radius - 2.0f, 1.0f);

    const auto arrowX = static_cast<float> (width) - 12.0f;
    const auto arrowY = static_cast<float> (height) * 0.5f;
    juce::Path arrow;
    arrow.addTriangle (arrowX - 4.0f, arrowY - 2.0f, arrowX + 4.0f, arrowY - 2.0f, arrowX, arrowY + 3.0f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.fillPath (arrow);
}

juce::Font DrumBlendLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return juce::Font (theme::font (std::min (theme::textBody, static_cast<float> (box.getHeight()) * 0.62f)));
}

void DrumBlendLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font DrumBlendLookAndFeel::getPopupMenuFont()
{
    return juce::Font (theme::font (theme::textBody));
}

void DrumBlendLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (theme::bg1);
    g.setColour (theme::line);
    g.drawRect (0, 0, width, height);
}

void DrumBlendLookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int width, int height,
                                          bool vertical, int thumbStart, int thumbSize, bool over, bool down)
{
    const auto thumb = vertical ? juce::Rectangle<int> (x + 2, thumbStart, width - 4, thumbSize)
                                : juce::Rectangle<int> (thumbStart, y + 2, thumbSize, height - 4);
    g.setColour (theme::line.brighter (over || down ? 0.6f : 0.3f));
    g.fillRoundedRectangle (thumb.toFloat(), 3.0f);
}

void DrumBlendLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    g.setColour (theme::bg2);
    g.fillRoundedRectangle (bounds, 4.0f);
    g.setColour (theme::line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 4.0f, 1.0f);
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textBody));
    g.drawFittedText (text, bounds.reduced (8.0f, 4.0f).toNearestInt(), juce::Justification::centredLeft, 4);
}

juce::Rectangle<int> DrumBlendLookAndFeel::getTooltipBounds (const juce::String& text, juce::Point<int> screenPos,
                                                             juce::Rectangle<int> parentArea)
{
    const juce::Font f (theme::font (theme::textBody));
    const auto textWidth = juce::GlyphArrangement::getStringWidthInt (f, text);
    const auto w = std::min (360, textWidth + 18);
    const auto lines = std::max (1, (textWidth + 17) / 342 + 1);
    const auto h = static_cast<int> (static_cast<float> (lines) * f.getHeight()) + 10;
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
    g.setColour (slider.isEnabled() ? theme::accent : theme::textSecondary);
    g.fillRoundedRectangle (track.withRight (pos), 2.0f);
    g.fillEllipse (juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ pos, track.getCentreY() }));
}

juce::Label* DrumBlendLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (theme::font (theme::textSmall));
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return label;
}

void DrumBlendLookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor&)
{
    g.setColour (theme::bg0);
    g.fillRoundedRectangle (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height), 4.0f);
}

void DrumBlendLookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    g.setColour (editor.hasKeyboardFocus (true) ? theme::accent : theme::line);
    g.drawRoundedRectangle (0.5f, 0.5f, static_cast<float> (width) - 1.0f, static_cast<float> (height) - 1.0f, 4.0f,
                            1.0f);
}
} // namespace drumblend
