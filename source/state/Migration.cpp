#include "state/Migration.h"

#include "state/KitManager.h"

namespace drumblend::state::migration
{
namespace
{
const juce::Identifier libraries { "Libraries" };
const juce::Identifier editor { "Editor" };
const juce::Identifier preset { "Preset" };
const juce::Identifier scale { "scale" };

// 1 -> 2 (M6).
void toVersion2 (juce::ValueTree& state)
{
    if (! state.getChildWithName (libraries).isValid())
        state.addChild (juce::ValueTree { libraries }, 0, nullptr);

    if (auto kit = state.getChildWithName (kitIds::kit);
        kit.isValid() && ! kit.getChildWithName (kitIds::midiLearn).isValid())
        kit.appendChild (juce::ValueTree { kitIds::midiLearn }, nullptr);

    if (auto e = state.getChildWithName (editor); e.isValid() && ! e.hasProperty (scale))
        e.setProperty (scale, 1.0f, nullptr);

    if (state.hasType ("DrumBlendState") && ! state.getChildWithName (preset).isValid())
        state.appendChild (juce::ValueTree { preset }, nullptr);
}
} // namespace

int schemaOf (const juce::ValueTree& state)
{
    return state.hasProperty (schemaVersion) ? static_cast<int> (state.getProperty (schemaVersion)) : 1;
}

juce::ValueTree upgrade (const juce::ValueTree& state, juce::StringArray* log)
{
    auto result = state.createCopy();
    auto version = schemaOf (result);
    if (version >= currentSchema)
        return result;

    if (version < 2)
    {
        toVersion2 (result);
        version = 2;
        if (log != nullptr)
            log->add ("schema 1 -> 2: libraries, MIDI learn, presets");
    }
    result.setProperty (schemaVersion, version, nullptr);
    return result;
}
} // namespace drumblend::state::migration
