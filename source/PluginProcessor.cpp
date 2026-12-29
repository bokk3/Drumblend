#include "PluginProcessor.h"

#include "BuildInfo.h"
#include "PluginEditor.h"
#include "state/Migration.h"
#include "state/Parameters.h"

namespace drumblend
{
namespace
{
const juce::Identifier stateTreeType { "DrumBlendState" };
const juce::Identifier parametersTreeType { "Parameters" };
const juce::Identifier editorTreeType { "Editor" };
const juce::Identifier librariesTreeType { "Libraries" };
const juce::Identifier presetTreeType { "Preset" };

namespace prop
{
const juce::Identifier schemaVersion { "schemaVersion" };
const juce::Identifier pluginVersion { "pluginVersion" };
const juce::Identifier width { "width" };
const juce::Identifier height { "height" };
const juce::Identifier lastLibrary { "lastLibrary" };
const juce::Identifier scale { "scale" };
const juce::Identifier name { "name" };
const juce::Identifier file { "file" };
const juce::Identifier modified { "modified" };
const juce::Identifier id { "id" };
const juce::Identifier version { "version" };
const juce::Identifier root { "root" };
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
    for (auto* p : getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            parameterList.push_back (ranged);
            rawValues.push_back (parameters.getRawParameterValue (ranged->getParameterID()));
        }
    for (auto& ch : ccParameter)
        for (auto& c : ch)
            c = -1;

    // The library folders of M5/M6 settings move into the registry once.
    if (const auto folders = settings->get().libraryFolders; ! folders.isEmpty())
    {
        for (const auto& folder : folders)
            if (! registry->findByRoot (juce::File (folder)).has_value())
                registry->addOrUpdate (juce::File (folder));
        settings->update ([] (state::SettingsData& d) { d.libraryFolders.clear(); });
    }

    applySettings();
    applyLibraries();
    kit.findUnusedMicSlots = [this]
    {
        std::vector<int> unused;
        const auto slots = kit.getMicSlots();
        for (int s = 0; s < 8; ++s)
            if (slots[static_cast<size_t> (s)].assigned && ! slots[static_cast<size_t> (s)].purged &&
                ! isMicSlotActiveOnAnyPad (s))
                unused.push_back (s);
        return unused;
    };
    kit.onCompactFormatChosen = [this] (engine::StorageFormat fmt)
    { settings->update ([fmt] (state::SettingsData& d) { d.storageFormat = fmt; }); };
    settings->addChangeListener (this);
    registry->addChangeListener (this);
    history.clear();
    history.onCheckpoint = [this] { presetModified = true; };
    startTimerHz (30);
}

DrumBlendProcessor::~DrumBlendProcessor()
{
    stopTimer();
    registry->removeChangeListener (this);
    settings->removeChangeListener (this);
}

void DrumBlendProcessor::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &registry.get())
    {
        kit.refreshLibraries();
        applyLibraries();
    }
    else
        applySettings();
}

void DrumBlendProcessor::applyLibraries()
{
    // LIB-12/18: where missing pads are looked for.
    auto folders = registry->getRoots();
    folders.addArray (settings->get().libraryFolders);
    folders.removeDuplicates (false);
    kit.setKnownLibraryFolders (folders);
}

void DrumBlendProcessor::applySettings()
{
    const auto s = settings->get();
    engine.setRealtimeQuality (s.realtimeQuality);
    engine.setOfflineQuality (s.offlineQuality);
    engine.setStealFadeMs (s.stealFadeMs);
    engine.setPanLaw (s.panLaw);
    kit.setResetRoundRobinOnPlay (s.resetRoundRobinOnPlay);
    kit.setStorageFormat (s.storageFormat);
    kit.setMemoryBudgetBytes (s.memoryBudgetMb > 0 ? static_cast<size_t> (s.memoryBudgetMb) * 1024ULL * 1024ULL : 0ULL);
    kit.setOverBudgetPolicy (s.overBudgetPolicy);
    applyLibraries();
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

    handleControllers (midi); // MIDI learn and learned CCs (ENG-23), before the notes of this block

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

bool DrumBlendProcessor::isMicSlotActiveOnAnyPad (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, 8))
        return false;
    for (int p = 0; p < engine::numPads; ++p)
    {
        if (kit.getPadProperty (p, state::kitIds::soundId).toString().isEmpty())
            continue;
        if (const auto* raw = parameters.getRawParameterValue (params::padMicId (p, slot));
            raw != nullptr && raw->load (std::memory_order_relaxed) > 0.001f)
            return true;
    }
    return false;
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

    // ST-01: the libraries the kit uses (for the user's information and for relinking), parameters, kit.
    const auto kitState = kit.getState();
    juce::ValueTree libraries { librariesTreeType };
    for (const auto& pad : kitState)
        if (const auto libraryId = pad.getProperty (state::kitIds::libraryId).toString();
            libraryId.isNotEmpty() && ! libraries.getChildWithProperty (prop::id, libraryId).isValid())
        {
            juce::ValueTree library { "Library" };
            library.setProperty (prop::id, libraryId, nullptr);
            library.setProperty (prop::name, pad.getProperty (state::kitIds::libraryName), nullptr);
            const auto libraryRoot = pad.getProperty (state::kitIds::libraryRoot).toString();
            if (const auto version = kit.getLibraryVersion (juce::File (libraryRoot)); version.isNotEmpty())
                library.setProperty (prop::version, version, nullptr);
            library.setProperty (prop::root, libraryRoot, nullptr);
            libraries.appendChild (library, nullptr);
        }
    state.appendChild (libraries, nullptr);
    state.appendChild (parameters.copyState(), nullptr);
    state.appendChild (kitState, nullptr);

    juce::ValueTree preset { presetTreeType };
    preset.setProperty (prop::name, getPresetName(), nullptr);
    preset.setProperty (prop::file, getPresetFile().getFullPathName(), nullptr);
    preset.setProperty (prop::modified, presetModified.load(), nullptr);
    state.appendChild (preset, nullptr);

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

    // ST-04: older schemas are upgraded step by step first.
    const auto state = state::migration::upgrade (juce::ValueTree::fromXml (*xml));
    if (! state.isValid())
        return;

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

    if (const auto preset = state.getChildWithName (presetTreeType); preset.isValid())
    {
        setPreset (preset.getProperty (prop::name).toString(), juce::File (preset.getProperty (prop::file).toString()));
        presetModified = static_cast<bool> (preset.getProperty (prop::modified, false));
    }
    history.requestClear(); // a new project: nothing to undo (ST-10); may run on any thread (ST-03)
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

// ---------------------------------------------------------------------------------------------------------------------
// Presets (ST-05, ST-06)
namespace drumblend
{
void DrumBlendProcessor::setPreset (const juce::String& newName, const juce::File& newFile)
{
    const juce::SpinLock::ScopedLockType guard (presetLock);
    presetName = newName;
    presetFile = newFile;
}

juce::String DrumBlendProcessor::getPresetName() const
{
    const juce::SpinLock::ScopedLockType guard (presetLock);
    return presetName;
}

juce::File DrumBlendProcessor::getPresetFile() const
{
    const juce::SpinLock::ScopedLockType guard (presetLock);
    return presetFile;
}

juce::Result DrumBlendProcessor::loadKitPreset (const juce::File& presetFileToLoad)
{
    juce::String error;
    const auto preset = state::presets::load (presetFileToLoad, error);
    if (! preset.isValid())
        return juce::Result::fail (error);
    if (const auto result = state::presets::applyKit (parameters, kit, preset); result.failed())
        return result;
    setPreset (state::presets::nameOf (preset), presetFileToLoad);
    history.checkpoint ("Load kit"); // a preset load can be undone
    presetModified = false;
    return juce::Result::ok();
}

void DrumBlendProcessor::loadStarterKit (int index)
{
    const auto preset = state::presets::makeStarterKit (index);
    state::presets::applyKit (parameters, kit, preset);
    setPreset (state::presets::nameOf (preset), {});
    history.checkpoint ("Load kit");
    presetModified = false;
}

juce::Result DrumBlendProcessor::saveKitPreset (const juce::File& target)
{
    const auto newName = target.getFileNameWithoutExtension();
    const auto result = state::presets::save (state::presets::makeKit (parameters, kit, newName), target);
    if (result.wasOk())
    {
        setPreset (newName, target);
        presetModified = false;
    }
    return result;
}

juce::Result DrumBlendProcessor::loadMixPreset (const juce::File& presetFileToLoad)
{
    juce::String error;
    const auto preset = state::presets::load (presetFileToLoad, error);
    if (! preset.isValid())
        return juce::Result::fail (error);
    const auto result = state::presets::applyMix (parameters, kit, preset);
    history.checkpoint ("Load mix");
    return result;
}

juce::Result DrumBlendProcessor::loadBlendPreset (const juce::File& presetFileToLoad, int pad)
{
    juce::String error;
    const auto preset = state::presets::load (presetFileToLoad, error);
    if (! preset.isValid())
        return juce::Result::fail (error);
    const auto result = state::presets::applyBlend (parameters, kit, pad, preset);
    history.checkpoint ("Load blend");
    return result;
}

// ---------------------------------------------------------------------------------------------------------------------
// MIDI learn (ENG-23)

void DrumBlendProcessor::pushMidiEvent (const MidiEvent& event) noexcept
{
    const auto scope = midiFifo.write (1);
    if (scope.blockSize1 > 0)
        midiEvents[static_cast<size_t> (scope.startIndex1)] = event;
    else if (scope.blockSize2 > 0)
        midiEvents[static_cast<size_t> (scope.startIndex2)] = event;
    // A full FIFO drops the event: the next CC of the same controller carries the newer value anyway.
}

void DrumBlendProcessor::handleControllers (const juce::MidiBuffer& midi) noexcept
{
    for (const auto metadata : midi)
    {
        // RT-01: MidiMessageMetadata::getMessage() calls malloc for messages > 8 bytes (SysEx).
        if (metadata.numBytes <= 0 || metadata.numBytes > 3)
            continue;
        const auto message = metadata.getMessage();
        if (message.isController())
        {
            const auto number = message.getControllerNumber();
            const auto channel = message.getChannel();
            if (const auto learn = learningParameter.exchange (-1); learn >= 0)
            {
                pushMidiEvent ({ MidiEvent::Type::learnedCc, number, channel, learn, 0.0f });
                continue;
            }
            int parameter = juce::isPositiveAndBelow (channel, 17)
                                ? ccParameter[static_cast<size_t> (channel)][static_cast<size_t> (number)].load (
                                      std::memory_order_relaxed)
                                : -1;
            if (parameter < 0)
                parameter = ccParameter[0][static_cast<size_t> (number)].load (std::memory_order_relaxed);
            if (parameter < 0 || parameter >= static_cast<int> (parameterList.size()))
                continue;
            // The engine reads the value at once (deterministic bounces); the host and GUI hear of it from the message
            // thread, since notifying the host may take locks (RT-02).
            const auto normalised = static_cast<float> (message.getControllerValue()) / 127.0f;
            auto* p = parameterList[static_cast<size_t> (parameter)];
            if (auto* raw = rawValues[static_cast<size_t> (parameter)])
                raw->store (p->convertFrom0to1 (normalised), std::memory_order_relaxed);
            pushMidiEvent ({ MidiEvent::Type::ccValue, parameter, 0, 0, normalised });
        }
        else if (message.isNoteOn())
            if (const auto pad = learningPad.exchange (-1); pad >= 0)
                pushMidiEvent ({ MidiEvent::Type::learnedNote, pad, message.getNoteNumber(), 0, 0.0f });
    }
}

void DrumBlendProcessor::handleMidiEvents()
{
    const auto scope = midiFifo.read (midiFifo.getNumReady());
    for (const auto [start, size] :
         { std::pair { scope.startIndex1, scope.blockSize1 }, std::pair { scope.startIndex2, scope.blockSize2 } })
        for (int i = start; i < start + size; ++i)
        {
            const auto& e = midiEvents[static_cast<size_t> (i)];
            switch (e.type)
            {
                case MidiEvent::Type::learnedCc:
                    if (juce::isPositiveAndBelow (e.c, static_cast<int> (parameterList.size())))
                        kit.setCcMapping (e.a, juce::jlimit (0, 16, e.b),
                                          parameterList[static_cast<size_t> (e.c)]->getParameterID());
                    break;
                case MidiEvent::Type::ccValue:
                    if (juce::isPositiveAndBelow (e.a, static_cast<int> (parameterList.size())))
                        parameterList[static_cast<size_t> (e.a)]->setValueNotifyingHost (e.value);
                    break;
                case MidiEvent::Type::learnedNote:
                    kit.setPadNotes (e.a, { e.b });
                    break;
            }
        }
    syncCcMap();
}

void DrumBlendProcessor::syncCcMap()
{
    if (const auto change = kit.getChangeCount(); change == syncedKitChange)
        return;
    else
        syncedKitChange = change;
    std::array<std::array<int, 128>, 17> parameter {};
    for (auto& ch : parameter)
        ch.fill (-1);
    for (const auto& mapping : kit.getCcMappings())
        for (size_t i = 0; i < parameterList.size(); ++i)
            if (parameterList[i]->getParameterID() == mapping.parameterId)
                parameter[static_cast<size_t> (juce::jlimit (0, 16, mapping.channel))]
                         [static_cast<size_t> (juce::jlimit (0, 127, mapping.cc))] = static_cast<int> (i);
    for (size_t ch = 0; ch < 17; ++ch)
        for (size_t i = 0; i < 128; ++i)
            ccParameter[ch][i].store (parameter[ch][i], std::memory_order_relaxed);
}

int DrumBlendProcessor::getCcForParameter (int parameterIndex) const
{
    for (size_t ch = 0; ch < 17; ++ch)
        for (size_t i = 0; i < 128; ++i)
            if (ccParameter[ch][i].load (std::memory_order_relaxed) == parameterIndex)
                return static_cast<int> (i);
    return -1;
}

void DrumBlendProcessor::timerCallback()
{
    handleMidiEvents();
    // MEM-16: remember recently triggered pads so subsequent kit reloads prioritise them.
    for (int p = 0; p < engine::numPads; ++p)
    {
        const auto count = engine.getPadActivity (p).triggers.load (std::memory_order_relaxed);
        if (count != lastObservedTriggers[static_cast<size_t> (p)])
        {
            lastObservedTriggers[static_cast<size_t> (p)] = count;
            kit.notePadTriggered (p);
        }
    }
}
} // namespace drumblend
