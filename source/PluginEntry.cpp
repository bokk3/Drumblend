#include "PluginProcessor.h"

// Plug-in format entry point. Only compiled into the plug-in target, never into tests or tools.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new drumblend::DrumBlendProcessor();
}
