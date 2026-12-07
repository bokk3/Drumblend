#include "PluginEditor.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/Theme.h"

namespace drumblend
{
DrumBlendEditor::DrumBlendEditor (DrumBlendProcessor& processorToEdit)
    : AudioProcessorEditor (processorToEdit)
    , drumBlendProcessor (processorToEdit)
    , kitView (processorToEdit)
{
    addAndMakeVisible (kitView);

    // Read the saved size first: setResizeLimits() resizes the (still 0 x 0) editor to the minimum, which calls
    // resized(). Persisting sizes only starts once the saved size has been applied.
    const auto savedSize = drumBlendProcessor.getLastEditorSize();

    setResizable (true, true);
    setResizeLimits (minWidth, minHeight, maxWidth, maxHeight);
    setSize (savedSize.x, savedSize.y);

    persistSize = true;
}

void DrumBlendEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);

    auto area = getLocalBounds().reduced (24);
    auto header = area.removeFromTop (48);

    g.setColour (theme::textPrimary);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText (build::productName, header, juce::Justification::centredLeft);

    g.setColour (theme::textSecondary);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (juce::String ("v") + build::versionFull, header, juce::Justification::centredRight);

    g.setColour (theme::line);
    g.drawHorizontalLine (header.getBottom(), static_cast<float> (area.getX()), static_cast<float> (area.getRight()));
}

void DrumBlendEditor::resized()
{
    kitView.setBounds (getLocalBounds().withTrimmedTop (72).reduced (8, 0));
    if (persistSize)
        drumBlendProcessor.setLastEditorSize (getWidth(), getHeight());
}
} // namespace drumblend
