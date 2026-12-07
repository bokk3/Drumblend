#include "PluginEditor.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/Theme.h"

namespace drumblend
{
DrumBlendEditor::DrumBlendEditor (DrumBlendProcessor& processorToEdit)
    : AudioProcessorEditor (processorToEdit)
    , drumBlendProcessor (processorToEdit)
{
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

    g.setColour (theme::textSecondary);
    g.setFont (juce::FontOptions (15.0f));
    g.drawText ("Skeleton build (M0). The sampler engine and interface arrive in later milestones.", area,
                juce::Justification::centred);
}

void DrumBlendEditor::resized()
{
    if (persistSize)
        drumBlendProcessor.setLastEditorSize (getWidth(), getHeight());
}
} // namespace drumblend
