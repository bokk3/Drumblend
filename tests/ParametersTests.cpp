#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "PluginProcessor.h"
#include "state/Parameters.h"

#include <set>

using namespace drumblend;

TEST_CASE ("Parameter set matches SPEC Appendix A", "[params]")
{
    DrumBlendProcessor processor;
    const auto& all = processor.getParameters();

    REQUIRE (all.size() == params::totalParameterCount);
    REQUIRE (params::totalParameterCount == 313);

    std::set<juce::String> ids;
    for (auto* parameter : all)
    {
        auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter);
        REQUIRE (withId != nullptr);
        CHECK (withId->getVersionHint() == params::versionHint);
        CHECK (ids.insert (withId->paramID).second); // unique
    }

    CHECK (ids.count ("pad01_level") == 1);
    CHECK (ids.count ("pad16_mic8") == 1);
    CHECK (ids.count ("mic8_solo") == 1);
    CHECK (ids.count ("master_level") == 1);
    CHECK (ids.count ("pad17_level") == 0);
}

TEST_CASE ("Parameter ID helpers are 1-based and zero-padded", "[params]")
{
    CHECK (params::padId (0, params::pad::level) == "pad01_level");
    CHECK (params::padId (15, params::pad::decay) == "pad16_decay");
    CHECK (params::padMicId (1, 2) == "pad02_mic3");
    CHECK (params::micId (7, params::mic::mute) == "mic8_mute");
}

TEST_CASE ("Parameter order is stable", "[params]")
{
    // Hosts (AU in particular) may rely on order. Spot-check the documented order: pads, mics, master.
    DrumBlendProcessor processor;
    const auto& all = processor.getParameters();
    auto idAt = [&all] (int index) { return dynamic_cast<juce::AudioProcessorParameterWithID*> (all[index])->paramID; };

    CHECK (idAt (0) == "pad01_level");
    CHECK (idAt (params::numParamsPerPad) == "pad02_level");
    CHECK (idAt (params::numPads * params::numParamsPerPad) == "mic1_level");
    CHECK (idAt (params::totalParameterCount - 1) == "master_level");
}

TEST_CASE ("Fader taper: -inf at bottom, 0 dB at 75 %, max at top", "[params][fader]")
{
    using namespace params;

    CHECK (juce::exactlyEqual (faderPositionToDb (0.0f, 12.0f), faderMinDb));
    CHECK (faderPositionToDb (0.75f, 12.0f) == Catch::Approx (0.0f));
    CHECK (faderPositionToDb (1.0f, 12.0f) == Catch::Approx (12.0f));
    CHECK (faderPositionToDb (1.0f, 6.0f) == Catch::Approx (6.0f));
    CHECK (faderPositionToDb (0.375f, 12.0f) == Catch::Approx (-24.08f).margin (0.01f));

    for (float position = 0.05f; position <= 1.0f; position += 0.05f)
    {
        const auto db = faderPositionToDb (position, 12.0f);
        CHECK (faderDbToPosition (db, 12.0f) == Catch::Approx (position).margin (1.0e-4f));
    }

    // Monotonic
    float previous = faderMinDb;
    for (int i = 1; i <= 1000; ++i)
    {
        const auto db = faderPositionToDb (static_cast<float> (i) / 1000.0f, 12.0f);
        CHECK (db >= previous);
        previous = db;
    }
}

TEST_CASE ("Fader parameters default to 0 dB and print -inf", "[params][fader]")
{
    DrumBlendProcessor processor;
    auto* level = processor.getParameterState().getParameter (params::padId (0, params::pad::level));
    REQUIRE (level != nullptr);

    CHECK (level->getDefaultValue() == Catch::Approx (0.75f));
    CHECK (level->getText (0.0f, 0) == "-inf");
    CHECK (level->getText (1.0f, 0) == "+12.0");
    CHECK (level->getValueForText ("-inf") == Catch::Approx (0.0f));
}

TEST_CASE ("Decay defaults to Off; mic slot 1 defaults to 100 %", "[params]")
{
    DrumBlendProcessor processor;
    auto& state = processor.getParameterState();

    const auto decay = state.getRawParameterValue (params::padId (3, params::pad::decay))->load();
    CHECK (params::isDecayOff (decay));
    CHECK (state.getParameter (params::padId (3, params::pad::decay))->getCurrentValueAsText() == "Off");

    CHECK (state.getRawParameterValue (params::padMicId (3, 0))->load() == Catch::Approx (1.0f));
    CHECK (state.getRawParameterValue (params::padMicId (3, 1))->load() == Catch::Approx (0.0f));
}
