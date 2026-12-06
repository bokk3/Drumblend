#include "PluginProcessor.h"

#include "BuildInfo.h"
#include "PluginEditor.h"
#include "state/Parameters.h"

namespace drumblend
{
namespace
{
const juce::Identifier stateTreeType { "DrumBlendState" };
const juce::Identifier parametersTreeType { "Parameters" };
const juce::Identifier editorTreeType { "Editor" };

namespace prop
{
const juce::Identifier schemaVersion { "schemaVersion" };
const juce::Identifier pluginVersion { "pluginVersion" };
const juce::Identifier width { "width" };
const juce::Identifier height { "height" };
} // namespace prop
} // namespace

DrumBlendProcessor::DrumBlendProcessor()
    : AudioProcessor (makeBusesProperties())
    , parameters (*this, nullptr, parametersTreeType, params::createLayout())
{
}

DrumBlendProcessor::BusesProperties DrumBlendProcessor::makeBusesProperties()
{
    auto properties = BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true);

    // Aux buses are disabled until the host enables them (Logic "Multi Output", FL wrapper outputs).
    for (int aux = 0; aux < numAuxOutputs; ++aux)
        properties = properties.withOutput ("Aux " + juce::String (aux + 2), juce::AudioChannelSet::stereo(), false);

    return properties;
}

const juce::String DrumBlendProcessor::getName() const
{
    return build::productName;
}

void DrumBlendProcessor::prepareToPlay (double, int) {}

void DrumBlendProcessor::releaseResources() {}

bool DrumBlendProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    for (const auto& input : layouts.inputBuses)
        if (! input.isDisabled())
            return false;

    if (layouts.outputBuses.isEmpty())
        return false;

    const auto main = layouts.getMainOutputChannelSet();
    if (main != juce::AudioChannelSet::mono() && main != juce::AudioChannelSet::stereo())
        return false;

    for (int bus = 1; bus < layouts.outputBuses.size(); ++bus)
    {
        const auto& aux = layouts.outputBuses.getReference (bus);
        if (! aux.isDisabled() && aux != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void DrumBlendProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // M0 skeleton: the engine arrives in M2. Output silence on every bus, consume MIDI.
    buffer.clear();
    midi.clear();
}

juce::AudioProcessorEditor* DrumBlendProcessor::createEditor()
{
    return new DrumBlendEditor (*this);
}

void DrumBlendProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::ValueTree state { stateTreeType };
    state.setProperty (prop::schemaVersion, stateSchemaVersion, nullptr);
    state.setProperty (prop::pluginVersion, juce::String (build::versionFull), nullptr);
    state.appendChild (parameters.copyState(), nullptr);

    juce::ValueTree editor { editorTreeType };
    editor.setProperty (prop::width, lastEditorWidth.load(), nullptr);
    editor.setProperty (prop::height, lastEditorHeight.load(), nullptr);
    state.appendChild (editor, nullptr);

    if (const auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void DrumBlendProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    // Never trust host-provided data: anything unreadable leaves the current state untouched.
    const auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (stateTreeType.toString()))
        return;

    const auto state = juce::ValueTree::fromXml (*xml);
    if (! state.isValid())
        return;

    // Schema migrations (SPEC ST-04) will hook in here once there is more than one schema version.
    if (const auto savedParameters = state.getChildWithName (parametersTreeType); savedParameters.isValid())
        parameters.replaceState (savedParameters);

    if (const auto editor = state.getChildWithName (editorTreeType); editor.isValid())
        setLastEditorSize (editor.getProperty (prop::width, defaultEditorWidth),
                           editor.getProperty (prop::height, defaultEditorHeight));
}

void DrumBlendProcessor::setLastEditorSize (int width, int height) noexcept
{
    lastEditorWidth = juce::jlimit (DrumBlendEditor::minWidth, DrumBlendEditor::maxWidth, width);
    lastEditorHeight = juce::jlimit (DrumBlendEditor::minHeight, DrumBlendEditor::maxHeight, height);
}

juce::Point<int> DrumBlendProcessor::getLastEditorSize() const noexcept
{
    return { lastEditorWidth.load(), lastEditorHeight.load() };
}
} // namespace drumblend
