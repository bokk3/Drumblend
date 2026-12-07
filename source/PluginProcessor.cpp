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
const juce::Identifier lastLibrary { "lastLibrary" };
const juce::Identifier scale { "scale" };
} // namespace prop

engine::EngineParameterRefs bindParameters (juce::AudioProcessorValueTreeState& state)
{
    engine::EngineParameterRefs refs;
    for (int p = 0; p < engine::numPads; ++p)
    {
        auto& pad = refs.pads[static_cast<size_t> (p)];
        pad.level = state.getRawParameterValue (params::padId (p, params::pad::level));
        pad.pan = state.getRawParameterValue (params::padId (p, params::pad::pan));
        pad.width = state.getRawParameterValue (params::padId (p, params::pad::width));
        pad.mute = state.getRawParameterValue (params::padId (p, params::pad::mute));
        pad.solo = state.getRawParameterValue (params::padId (p, params::pad::solo));
        pad.tune = state.getRawParameterValue (params::padId (p, params::pad::tune));
        pad.fine = state.getRawParameterValue (params::padId (p, params::pad::fine));
        pad.start = state.getRawParameterValue (params::padId (p, params::pad::start));
        pad.attack = state.getRawParameterValue (params::padId (p, params::pad::attack));
        pad.decay = state.getRawParameterValue (params::padId (p, params::pad::decay));
        for (int m = 0; m < params::maxMicSlots; ++m)
            pad.micWeight[static_cast<size_t> (m)] = state.getRawParameterValue (params::padMicId (p, m));
    }
    for (int m = 0; m < params::maxMicSlots; ++m)
    {
        auto& mic = refs.mics[static_cast<size_t> (m)];
        mic.level = state.getRawParameterValue (params::micId (m, params::mic::level));
        mic.mute = state.getRawParameterValue (params::micId (m, params::mic::mute));
        mic.solo = state.getRawParameterValue (params::micId (m, params::mic::solo));
    }
    refs.masterLevel = state.getRawParameterValue (params::masterLevel);
    return refs;
}
} // namespace

DrumBlendProcessor::DrumBlendProcessor()
    : AudioProcessor (makeBusesProperties())
    , parameters (*this, nullptr, parametersTreeType, params::createLayout())
    , kit (snapshots)
    , engine (snapshots)
{
    engine.bindParameters (bindParameters (parameters));

    const auto global = settings->get();
    lastEditorWidth = global.editorWidth;
    lastEditorHeight = global.editorHeight;
    editorScale = global.guiScale;
    applySettings();
    settings->addChangeListener (this);
}

DrumBlendProcessor::~DrumBlendProcessor()
{
    settings->removeChangeListener (this);
}

void DrumBlendProcessor::applySettings()
{
    const auto s = settings->get();
    engine.setRealtimeQuality (s.realtimeQuality);
    engine.setOfflineQuality (s.offlineQuality);
    engine.setStealFadeMs (s.stealFadeMs);
    engine.setPanLaw (s.panLaw);
    kit.setResetRoundRobinOnPlay (s.resetRoundRobinOnPlay);
    previews.setRenderSettings (getSampleRate(), s.panLaw);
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

void DrumBlendProcessor::prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock)
{
    engine.prepare (sampleRate, maximumExpectedSamplesPerBlock, settings->get().maxVoices);
    loadMeasurer.reset (sampleRate, maximumExpectedSamplesPerBlock);
    previews.setRenderSettings (sampleRate, settings->get().panLaw);
}

void DrumBlendProcessor::releaseResources()
{
    engine.releaseResources();
}

double DrumBlendProcessor::getTailLengthSeconds() const
{
    return std::min (30.0, kit.getLongestSoundSeconds());
}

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
    const juce::AudioProcessLoadMeasurer::ScopedTimer loadTimer (loadMeasurer, buffer.getNumSamples());
    buffer.clear();

    // ST-09: an offline bounce waits for sounds that are still loading instead of rendering missing hits.
    const auto offline = isNonRealtime();
    if (offline && kit.isLoading())
        kit.waitUntilLoaded (30000);

    bool playing = false;
    if (auto* host = getPlayHead())
        if (const auto position = host->getPosition())
            playing = position->getIsPlaying();

    // Every bus the host has enabled; a disabled bus has no channels in the buffer (MXR-11 fallback in the engine).
    engine::OutputBuses outputs {};
    for (int bus = 0; bus < std::min (getBusCount (false), engine::numOutputBuses); ++bus)
    {
        if (! getBus (false, bus)->isEnabled())
            continue;
        const auto first = getChannelIndexInProcessBlockBuffer (false, bus, 0);
        const auto channels = getBus (false, bus)->getNumberOfChannels();
        if (channels == 0 || first + channels > buffer.getNumChannels())
            continue;
        auto& out = outputs[static_cast<size_t> (bus)];
        out.left = buffer.getWritePointer (first);
        out.right = channels > 1 ? buffer.getWritePointer (first + 1) : out.left;
    }
    engine.process (outputs, buffer.getNumSamples(), midi, playing, offline);
    previewPlayer.mix (outputs[0].left, outputs[0].right, buffer.getNumSamples(), getSampleRate()); // GUI-42
    midi.clear();
}

bool DrumBlendProcessor::isOutputBusActive (int bus) const
{
    const auto* b = getBus (false, bus);
    return b != nullptr && b->isEnabled();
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
    state.appendChild (kit.getState(), nullptr);

    juce::ValueTree editor { editorTreeType };
    editor.setProperty (prop::width, lastEditorWidth.load(), nullptr);
    editor.setProperty (prop::height, lastEditorHeight.load(), nullptr);
    editor.setProperty (prop::scale, editorScale.load(), nullptr);
    editor.setProperty (prop::lastLibrary, getLastLibraryFolder(), nullptr);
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

    if (const auto savedKit = state.getChildWithName (state::kitIds::kit); savedKit.isValid())
        kit.setState (savedKit);

    if (const auto editor = state.getChildWithName (editorTreeType); editor.isValid())
    {
        setLastEditorSize (editor.getProperty (prop::width, defaultEditorWidth),
                           editor.getProperty (prop::height, defaultEditorHeight));
        setEditorScale (static_cast<float> (editor.getProperty (prop::scale, editorScale.load())));
        setLastLibraryFolder (editor.getProperty (prop::lastLibrary).toString());
    }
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

void DrumBlendProcessor::setEditorScale (float scale) noexcept
{
    editorScale = juce::jlimit (0.75f, 2.0f, std::isfinite (scale) ? scale : 1.0f);
}
} // namespace drumblend

namespace drumblend
{
void DrumBlendProcessor::setLastLibraryFolder (const juce::String& path)
{
    const juce::SpinLock::ScopedLockType guard (folderLock);
    lastLibraryFolder = path;
}

juce::String DrumBlendProcessor::getLastLibraryFolder() const
{
    const juce::SpinLock::ScopedLockType guard (folderLock);
    return lastLibraryFolder;
}
} // namespace drumblend
