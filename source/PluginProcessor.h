#pragma once

#include "engine/DrumEngine.h"
#include "engine/Preview.h"
#include "state/KitManager.h"
#include "state/PreviewService.h"
#include "state/Settings.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

namespace drumblend
{
class DrumBlendProcessor final : public juce::AudioProcessor, private juce::ChangeListener
{
public:
    static constexpr int numAuxOutputs = 15; // Main + 15 stereo aux = 16 outputs (SPEC MXR-09)
    static_assert (numAuxOutputs + 1 == engine::numOutputBuses);
    static constexpr int stateSchemaVersion = 1;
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
    // Share of the real-time budget the last blocks used, 0..1 (header CPU display).
    double getCpuLoad() const { return loadMeasurer.getLoadAsProportion(); }

    // Whether the host has enabled output bus k (0 = Main, k = Aux k+1). Pads routed to an inactive aux play on
    // Main (MXR-11); the GUI shows a warning.
    bool isOutputBusActive (int bus) const;

    void setLastLibraryFolder (const juce::String& path);
    juce::String getLastLibraryFolder() const;

    void setLastEditorSize (int width, int height) noexcept;
    juce::Point<int> getLastEditorSize() const noexcept;
    void setEditorScale (float scale) noexcept;
    float getEditorScale() const noexcept { return editorScale.load(); }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { applySettings(); }
    void applySettings();

    juce::SharedResourcePointer<state::Settings> settings;
    juce::AudioProcessorValueTreeState parameters;
    engine::SnapshotStore snapshots;
    state::KitManager kit;
    engine::DrumEngine engine;
    engine::PreviewPlayer previewPlayer;
    state::PreviewService previews { kit, parameters, previewPlayer };
    juce::AudioProcessLoadMeasurer loadMeasurer;

    mutable juce::SpinLock folderLock;
    juce::String lastLibraryFolder;

    std::atomic<int> lastEditorWidth { defaultEditorWidth };
    std::atomic<int> lastEditorHeight { defaultEditorHeight };
    std::atomic<float> editorScale { 1.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumBlendProcessor)
};
} // namespace drumblend
