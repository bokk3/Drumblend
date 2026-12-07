#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "state/Parameters.h"

using namespace drumblend;

namespace
{
juce::AudioProcessor::BusesLayout defaultLayout (const DrumBlendProcessor& processor)
{
    return processor.getBusesLayout();
}

float maxAbsSample (const juce::AudioBuffer<float>& buffer)
{
    float peak = 0.0f;
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
        peak = std::max (peak, buffer.getMagnitude (channel, 0, buffer.getNumSamples()));
    return peak;
}
} // namespace

TEST_CASE ("Default buses: stereo main, 15 disabled stereo aux, no inputs", "[processor][buses]")
{
    DrumBlendProcessor processor;

    CHECK (processor.getBusCount (true) == 0);
    REQUIRE (processor.getBusCount (false) == 1 + DrumBlendProcessor::numAuxOutputs);
    CHECK (processor.getBus (false, 0)->isEnabled());
    CHECK (processor.getBus (false, 0)->getCurrentLayout() == juce::AudioChannelSet::stereo());

    for (int bus = 1; bus < processor.getBusCount (false); ++bus)
    {
        CHECK_FALSE (processor.getBus (false, bus)->isEnabled());
        CHECK (processor.getBus (false, bus)->getDefaultLayout() == juce::AudioChannelSet::stereo());
    }

    CHECK (processor.getBus (false, 1)->getName() == "Aux 2");
    CHECK (processor.getBus (false, 15)->getName() == "Aux 16");
}

TEST_CASE ("Bus layouts supported per SPEC HOST-L02 / MXR-09", "[processor][buses]")
{
    DrumBlendProcessor processor;
    const auto stereo = juce::AudioChannelSet::stereo();
    const auto mono = juce::AudioChannelSet::mono();
    const auto disabled = juce::AudioChannelSet::disabled();

    SECTION ("main stereo or mono")
    {
        auto layout = defaultLayout (processor);
        CHECK (processor.checkBusesLayoutSupported (layout));

        layout.outputBuses.getReference (0) = mono;
        CHECK (processor.checkBusesLayoutSupported (layout));

        layout.outputBuses.getReference (0) = juce::AudioChannelSet::create5point1();
        CHECK_FALSE (processor.checkBusesLayoutSupported (layout));

        layout.outputBuses.getReference (0) = disabled;
        CHECK_FALSE (processor.checkBusesLayoutSupported (layout));
    }

    SECTION ("aux: disabled or stereo only")
    {
        auto layout = defaultLayout (processor);
        for (int bus = 1; bus < layout.outputBuses.size(); ++bus)
            layout.outputBuses.getReference (bus) = stereo;
        CHECK (processor.checkBusesLayoutSupported (layout)); // "Multi Output (16x Stereo)"

        layout.outputBuses.getReference (3) = mono;
        CHECK_FALSE (processor.checkBusesLayoutSupported (layout));
    }

    SECTION ("full multi-out layout can be applied")
    {
        auto layout = defaultLayout (processor);
        for (int bus = 1; bus < layout.outputBuses.size(); ++bus)
            layout.outputBuses.getReference (bus) = stereo;

        REQUIRE (processor.setBusesLayout (layout));
        CHECK (processor.getTotalNumOutputChannels() == 32);
    }
}

TEST_CASE ("Skeleton renders silence at any block size and survives MIDI", "[processor][rt]")
{
    DrumBlendProcessor processor;
    processor.setRateAndBufferSizeDetails (48000.0, 512);
    processor.prepareToPlay (48000.0, 512);

    juce::Random random { 1234 };

    // Includes sizes above the prepared maximum (SPEC RT-06) and zero.
    for (const int blockSize : { 0, 1, 7, 32, 64, 441, 512, 1024, 4096 })
    {
        juce::AudioBuffer<float> buffer (processor.getTotalNumOutputChannels(), blockSize);
        for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
            for (int sample = 0; sample < blockSize; ++sample)
                buffer.setSample (channel, sample, random.nextFloat() * 2.0f - 1.0f);

        juce::MidiBuffer midi;
        if (blockSize > 0)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, 38, static_cast<juce::uint8> (100)), 0);
            midi.addEvent (juce::MidiMessage::noteOff (1, 38), blockSize - 1);
        }

        processor.processBlock (buffer, midi);

        CHECK (juce::exactlyEqual (maxAbsSample (buffer), 0.0f));
        CHECK (midi.isEmpty());
    }

    processor.releaseResources();
}

TEST_CASE ("State round-trips parameters and editor size", "[processor][state]")
{
    DrumBlendProcessor original;
    auto& state = original.getParameterState();

    state.getParameter (params::padId (1, params::pad::level))->setValueNotifyingHost (0.5f);
    state.getParameter (params::padMicId (4, 2))->setValueNotifyingHost (0.25f);
    state.getParameter (params::micId (2, params::mic::mute))->setValueNotifyingHost (1.0f);
    state.getParameter (params::masterLevel)->setValueNotifyingHost (0.9f);
    original.setLastEditorSize (1440, 900);

    juce::MemoryBlock saved;
    original.getStateInformation (saved);
    REQUIRE (saved.getSize() > 0);

    DrumBlendProcessor restored;
    restored.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));

    auto& restoredState = restored.getParameterState();
    CHECK (restoredState.getParameter (params::padId (1, params::pad::level))->getValue() == Catch::Approx (0.5f));
    CHECK (restoredState.getParameter (params::padMicId (4, 2))->getValue() == Catch::Approx (0.25f));
    CHECK (restoredState.getParameter (params::micId (2, params::mic::mute))->getValue() == Catch::Approx (1.0f));
    CHECK (restoredState.getParameter (params::masterLevel)->getValue() == Catch::Approx (0.9f));
    CHECK (restored.getLastEditorSize() == juce::Point<int> (1440, 900));

    juce::MemoryBlock savedAgain;
    restored.getStateInformation (savedAgain);
    CHECK (savedAgain == saved);
}

TEST_CASE ("Corrupt or foreign state is ignored without side effects", "[processor][state]")
{
    DrumBlendProcessor processor;
    auto* level = processor.getParameterState().getParameter (params::padId (0, params::pad::level));
    const auto before = level->getValue();

    juce::Random random { 42 };
    juce::MemoryBlock garbage (2048);
    for (size_t i = 0; i < garbage.getSize(); ++i)
        garbage[i] = static_cast<char> (random.nextInt (256));

    processor.setStateInformation (garbage.getData(), static_cast<int> (garbage.getSize()));
    processor.setStateInformation (nullptr, 0);

    juce::MemoryBlock foreign;
    juce::AudioProcessor::copyXmlToBinary (juce::XmlElement ("SomeOtherPlugin"), foreign);
    processor.setStateInformation (foreign.getData(), static_cast<int> (foreign.getSize()));

    CHECK (level->getValue() == Catch::Approx (before));
}

namespace
{
// Mimics a plug-in wrapper: create the editor, and call editorBeingDeleted() before deleting it.
struct HostedEditor
{
    explicit HostedEditor (juce::AudioProcessor& p)
        : processor (p)
        , editor (p.createEditorAndMakeActive())
    {
    }

    ~HostedEditor()
    {
        if (editor != nullptr)
            processor.editorBeingDeleted (editor.get());
    }

    juce::AudioProcessor& processor;
    std::unique_ptr<juce::AudioProcessorEditor> editor;
};
} // namespace

TEST_CASE ("Editor can be created and destroyed repeatedly", "[processor][editor]")
{
    DrumBlendProcessor processor;

    for (int i = 0; i < 5; ++i)
    {
        HostedEditor hosted (processor);
        REQUIRE (hosted.editor != nullptr);
        CHECK (processor.getActiveEditor() == hosted.editor.get());
    }

    CHECK (processor.getActiveEditor() == nullptr);
}

TEST_CASE ("Editor restores the saved size and remembers resizes", "[processor][editor]")
{
    DrumBlendProcessor processor;

    {
        HostedEditor hosted (processor);
        CHECK (hosted.editor->getWidth() == DrumBlendProcessor::defaultEditorWidth);
        CHECK (hosted.editor->getHeight() == DrumBlendProcessor::defaultEditorHeight);
        hosted.editor->setSize (1500, 950);
    }

    CHECK (processor.getLastEditorSize() == juce::Point<int> (1500, 950));

    HostedEditor reopened (processor);
    CHECK (reopened.editor->getWidth() == 1500);
    CHECK (reopened.editor->getHeight() == 950);

    // Out-of-range sizes are clamped to the editor limits.
    reopened.editor->setSize (100, 100);
    CHECK (processor.getLastEditorSize().x >= DrumBlendEditor::minWidth);
    CHECK (processor.getLastEditorSize().y >= DrumBlendEditor::minHeight);
}
