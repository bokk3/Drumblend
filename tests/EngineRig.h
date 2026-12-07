#pragma once

// Shared by the engine render tests: the demo library (imported once with the M1 pipeline), a processor rig that
// renders MIDI at any block size, and comparison helpers.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "PluginProcessor.h"
#include "TestSupport.h"
#include "import/DemoLibrary.h"
#include "import/Importer.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"
#include "state/Parameters.h"

#include <cstring>
#include <functional>
#include <stdexcept>

namespace drumblend::enginetest
{
// The demo library, imported once with the M1 pipeline and shared by all engine tests.
struct DemoLibrary
{
    DemoLibrary()
    {
        importer::demo::generate (spec, temp / "src");
        importer::ImportRequest request;
        request.sourceFolder = temp / "src";
        request.libraryRoot = temp / "lib";
        request.profile.libraryName = "Engine Test";
        request.profile.pattern = "{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}";
        if (! importer::runImport (request).written)
            throw std::runtime_error ("demo library import failed");
        root = temp / "lib";
    }

    library::SoundDefinition sound (const juce::String& id) const
    {
        library::LibraryIndexData index;
        library::manifest::readFile (root.getChildFile ("index.json"), index);
        for (const auto& entry : index.sounds)
            if (entry.id == id)
            {
                library::SoundDefinition definition;
                library::manifest::readFile (root.getChildFile (entry.manifestPath), definition);
                return definition;
            }
        throw std::runtime_error ("no such sound");
    }

    TempFolder temp;
    importer::demo::Spec spec;
    juce::File root;
};

inline const DemoLibrary& demoLibrary()
{
    static const DemoLibrary library;
    return library;
}

struct Event
{
    int time;
    juce::MidiMessage message;
};

inline juce::MidiMessage noteOn (int note, int velocity)
{
    return juce::MidiMessage::noteOn (1, note, static_cast<juce::uint8> (velocity));
}

struct TestPlayHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo info;
        info.setIsPlaying (playing);
        return info;
    }
    bool playing = false;
};

struct Rig
{
    explicit Rig (double rate = 48000.0, int block = 512)
        : sampleRate (rate)
        , blockSize (block)
    {
        // The render tests' conditions (SPEC 18.2, T-NULL-1): pan law 0 dB, so a centred mono mic plays at unity.
        processor.getEngine().setPanLaw (engine::PanLaw::zeroDb);
        processor.setRateAndBufferSizeDetails (rate, block);
        processor.prepareToPlay (rate, block);
    }

    // Enables or disables an output bus as a host would (0 = Main, k = Aux k+1), then prepares again.
    void enableBus (int bus, bool enabled)
    {
        auto layout = processor.getBusesLayout();
        layout.outputBuses.getReference (bus) =
            enabled ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
        REQUIRE (processor.setBusesLayout (layout));
        processor.prepareToPlay (sampleRate, blockSize);
    }

    void put (int pad, const juce::String& soundId) { put (pad, demoLibrary().root, soundId); }

    void put (int pad, const juce::File& libraryRoot, const juce::String& soundId)
    {
        REQUIRE (processor.getKit().assignSound (pad, libraryRoot, soundId).wasOk());
        REQUIRE (processor.getKit().waitUntilLoaded (20000));
    }

    void set (const juce::String& id, float value)
    {
        auto* parameter = processor.getParameterState().getParameter (id);
        REQUIRE (parameter != nullptr);
        parameter->setValueNotifyingHost (parameter->convertTo0to1 (value));
    }

    // Waits for background work a kit edit may start (e.g. the Smart covariance, MIX-07), so renders are repeatable.
    void padProperty (int pad, const juce::Identifier& property, const juce::var& value)
    {
        processor.getKit().setPadProperty (pad, property, value);
        REQUIRE (processor.getKit().waitUntilLoaded (20000));
    }

    void settle() { REQUIRE (processor.getKit().waitUntilLoaded (20000)); }

    // Kit mic slot of a mic of the sound on `pad`.
    int slotOf (int pad, const juce::String& micId)
    {
        int slot = -1;
        for (const auto& mic : processor.getKit().getPadMics (pad))
            if (mic.id == micId)
                slot = mic.slot;
        INFO ("mic " << micId.toStdString());
        REQUIRE (slot >= 0);
        return slot;
    }

    // Sets the pad's raw weights by mic id; every other slot 0.
    void weights (int pad, std::initializer_list<std::pair<const char*, float>> values)
    {
        for (int s = 0; s < params::maxMicSlots; ++s)
            set (params::padMicId (pad, s), 0.0f);
        for (const auto& [mic, value] : values)
            set (params::padMicId (pad, slotOf (pad, mic)), value);
    }

    // Main bus (first two channels).
    juce::AudioBuffer<float> render (
        int total, const std::vector<Event>& events,
        const std::function<int (int)>& blockSizes = [] (int) { return 512; })
    {
        const auto all = renderAll (total, events, blockSizes);
        juce::AudioBuffer<float> out (2, total);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, 0, all, std::min (ch, all.getNumChannels() - 1), 0, total);
        return out;
    }

    // Every channel of every enabled bus, in the host buffer's order.
    juce::AudioBuffer<float> renderAll (
        int total, const std::vector<Event>& events,
        const std::function<int (int)>& blockSizes = [] (int) { return 512; })
    {
        juce::AudioBuffer<float> out (processor.getTotalNumOutputChannels(), total);
        out.clear();
        int position = 0;
        for (int b = 0; position < total; ++b)
        {
            const auto n = std::min (std::max (1, blockSizes (b)), total - position);
            juce::AudioBuffer<float> block (processor.getTotalNumOutputChannels(), n);
            juce::MidiBuffer midi;
            for (const auto& e : events)
                if (e.time >= position && e.time < position + n)
                    midi.addEvent (e.message, e.time - position);
            processor.processBlock (block, midi);
            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.copyFrom (ch, position, block, ch, 0, n);
            position += n;
        }
        return out;
    }

    double sampleRate;
    int blockSize;
    DrumBlendProcessor processor;
};

inline juce::AudioBuffer<float> readFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    REQUIRE (reader != nullptr);
    juce::AudioBuffer<float> audio (static_cast<int> (reader->numChannels), static_cast<int> (reader->lengthInSamples));
    reader->read (audio.getArrayOfWritePointers(), audio.getNumChannels(), 0, audio.getNumSamples());
    return audio;
}

inline bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch),
                         sizeof (float) * static_cast<size_t> (a.getNumSamples())) != 0)
            return false;
    return true;
}

inline float maxAbs (const juce::AudioBuffer<float>& a, int start, int length)
{
    float peak = 0.0f;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        peak = std::max (peak, a.getMagnitude (ch, start, length));
    return peak;
}
} // namespace drumblend::enginetest
