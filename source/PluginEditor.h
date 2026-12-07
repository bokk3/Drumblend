#pragma once

#include "gui/DebugKitView.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace drumblend
{
class DrumBlendProcessor;

class DrumBlendEditor final : public juce::AudioProcessorEditor
{
public:
    static constexpr int minWidth = 1000;
    static constexpr int minHeight = 640;
    static constexpr int maxWidth = 3840;
    static constexpr int maxHeight = 2400;

    explicit DrumBlendEditor (DrumBlendProcessor& processorToEdit);
    ~DrumBlendEditor() override = default;

    void paint (juce::Graphics& g) override;
    void resized() override;

private:
    DrumBlendProcessor& drumBlendProcessor;
    bool persistSize = false;
    DebugKitView kitView;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumBlendEditor)
};
} // namespace drumblend
