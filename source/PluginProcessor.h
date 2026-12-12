#pragma once

#include "engine/DrumEngine.h"
#include "engine/Preview.h"
#include "library/LibraryRegistry.h"
#include "state/KitManager.h"
#include "state/Presets.h"
#include "state/PreviewService.h"
#include "state/Settings.h"
#include "state/UndoHistory.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace drumblend
{
class DrumBlendProcessor final : public juce::AudioProcessor, private juce::ChangeListener, private juce::Timer
{
public:
    static constexpr int numAuxOutputs = 15; // Main + 15 stereo aux = 16 outputs (SPEC MXR-09)
    static_assert (numAuxOutputs + 1 == engine::numOutputBuses);
    static constexpr int stateSchemaVersion = 2; // state/Migration.h
    static constexpr int defaultEditorWidth = 1280;
    static constexpr int defaultEditorHeight = 800;

    DrumBlendProcessor();
    ~DrumBlendProcessor() override;

    static BusesProperties makeBusesProperties();

    // juce::AudioProcessor
    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override;
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override;

    // One program only; presets are handled inside the plug-in (SPEC ST-07).
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Product API
    juce::AudioProcessorValueTreeState& getParameterState() noexcept { return parameters; }
    state::KitManager& getKit() noexcept { return kit; }
    engine::DrumEngine& getEngine() noexcept { return engine; }
    state::Settings& getSettings() noexcept { return *settings; }
    state::PreviewService& getPreviews() noexcept { return previews; }
    state::UndoHistory& getHistory() noexcept { return history; }
    library::LibraryRegistry& getRegistry() noexcept { return *registry; }

    // Presets (ST-05, ST-06). The current kit preset's name and whether it was edited since loading or saving.
    juce::Result loadKitPreset (const juce::File& file);
    void loadStarterKit (int index);
    juce::Result saveKitPreset (const juce::File& file);
    juce::Result loadMixPreset (const juce::File& file);
    juce::Result loadBlendPreset (const juce::File& file, int pad);
    juce::String getPresetName() const;
    juce::File getPresetFile() const;
    bool isPresetModified() const noexcept { return presetModified.load(); }

    // MIDI learn (ENG-23): the next CC moves this parameter / the next note plays this pad. -1 = stop learning.
    void learnParameter (int parameterIndex) noexcept { learningParameter = parameterIndex; }
    void learnPadNote (int pad) noexcept { learningPad = pad; }
    int getLearningParameter() const noexcept { return learningParameter.load(); }
    int getLearningPad() const noexcept { return learningPad.load(); }
    int getCcForParameter (int parameterIndex) const; // -1 = none
    // Applies what the audio thread learned or received (message thread; a timer calls it, tests call it directly).
    void handleMidiEvents();
    // Share of the real-time budget the last blocks used, 0..1 (header CPU display).
    double getCpuLoad() const { return loadMeasurer.getLoadAsProportion(); }

    // Whether the host has enabled output bus k (0 = Main, k = Aux k+1). Pads routed to an inactive aux play on
    // Main (MXR-11); the GUI shows a warning.
    bool isOutputBusActive (int bus) const;
    // MXR-06: true when any assigned pad uses mic `slot` above 0 % weight.
    bool isMicSlotActiveOnAnyPad (int slot) const;

    void setLastLibraryFolder (const juce::String& path);
    juce::String getLastLibraryFolder() const;

    void setLastEditorSize (int width, int height) noexcept;
    juce::Point<int> getLastEditorSize() const noexcept;
    void setEditorScale (float scale) noexcept;
    float getEditorScale() const noexcept { return editorScale.load(); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;
    void applySettings();
    void applyLibraries();
    void timerCallback() override;
    void syncCcMap();
    void handleControllers (const juce::MidiBuffer& midi) noexcept; // audio thread
    void setPreset (const juce::String& name, const juce::File& file);

    struct MidiEvent
    {
        enum class Type
        {
            learnedCc,
            ccValue,
            learnedNote
        } type = Type::ccValue;
        int a = 0, b = 0, c = 0; // learnedCc: cc, channel, parameter; ccValue: parameter; learnedNote: pad, note
        float value = 0.0f;
    };
    juce::SharedResourcePointer<state::Settings> settings;
    juce::SharedResourcePointer<library::LibraryRegistry> registry; // LIB-20, shared by every instance (LIB-19)
    juce::AudioProcessorValueTreeState parameters;
    engine::SnapshotStore snapshots;
    state::KitManager kit;
    engine::DrumEngine engine;
    engine::PreviewPlayer previewPlayer;
    state::PreviewService previews { kit, parameters, previewPlayer };
    juce::AudioProcessLoadMeasurer loadMeasurer;
    state::UndoHistory history { *this, kit };

    mutable juce::SpinLock presetLock;
    juce::String presetName { "Empty" };
    juce::File presetFile;
    std::atomic<bool> presetModified { false };

    // MIDI learn: parameters by index for the audio thread, the CC map (channel 0 = Omni, 1..16 = MIDI channel), and a
    // FIFO back to the message thread.
    std::vector<juce::RangedAudioParameter*> parameterList;
    std::vector<std::atomic<float>*> rawValues;
    std::array<std::array<std::atomic<int>, 128>, 17> ccParameter;
    std::atomic<int> learningParameter { -1 }, learningPad { -1 };
    juce::AbstractFifo midiFifo { 256 };
    std::array<MidiEvent, 256> midiEvents {};
    std::uint32_t syncedKitChange = 0;
    std::array<std::uint32_t, engine::numPads> lastObservedTriggers {};
    void pushMidiEvent (const MidiEvent& event) noexcept;

    mutable juce::SpinLock folderLock;
    juce::String lastLibraryFolder;

    std::atomic<int> lastEditorWidth { defaultEditorWidth };
    std::atomic<int> lastEditorHeight { defaultEditorHeight };
    std::atomic<float> editorScale { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumBlendProcessor)
};
} // namespace drumblend
