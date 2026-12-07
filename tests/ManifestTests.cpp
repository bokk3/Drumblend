#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestSupport.h"
#include "library/ManifestJson.h"
#include "library/SafeNames.h"

using namespace drumblend::library;

namespace
{
SoundDefinition sampleSound()
{
    SoundDefinition sound;
    sound.id = "SN_Brass";
    sound.name = "Brass 14x6.5";
    sound.category = "Snare";
    sound.tags = { "snare", "bright" };
    sound.mics = { "cond", "ribbon" };
    sound.calibration["cond"] = { 0.0f, 1, 0.0, 1.0f };
    sound.calibration["ribbon"] = { 4.7f, -1, 21.3, 0.86f };
    sound.interLayerStepDb = 3.8f;

    LayerDefinition layer;
    layer.index = 0;
    layer.name = "pp";
    layer.velLo = 1;
    layer.velHi = 64;
    layer.loudnessLufs = -31.2f;
    layer.covariance = { { 1.0f, 0.62f }, { 0.62f, 1.0f } };

    HitDefinition hit;
    hit.onsetSample = 96;
    hit.lengthSamples = 88213;
    hit.files["cond"] = "Sounds/Snare/SN_Brass/SN_Brass__cond__v01__rr01.wav";
    hit.files["ribbon"] = "Sounds/Snare/SN_Brass/SN_Brass__ribbon__v01__rr01.wav";
    hit.fingerprints[hit.files["cond"]] = { 529278, 1764511331000, "9f3a" };
    hit.corrections["ribbon"] = { 3.0, 1, 0.0f, 0.0f, "QA-02", "auto" };
    layer.rr.push_back (hit);
    sound.layers.push_back (layer);

    auto second = layer;
    second.index = 1;
    second.name = "ff";
    second.velLo = 65;
    second.velHi = 127;
    sound.layers.push_back (second);
    return sound;
}
} // namespace

TEST_CASE ("Sound manifest round-trips through JSON", "[manifest]")
{
    const auto original = sampleSound();
    const auto text = manifest::toJsonText (manifest::toVar (original));

    SoundDefinition parsed;
    REQUIRE (manifest::fromVar (juce::JSON::parse (text), parsed).wasOk());
    CHECK (manifest::toJsonText (manifest::toVar (parsed)) == text);

    CHECK (parsed.calibration["ribbon"].polarity == -1);
    CHECK (parsed.calibration["ribbon"].alignSamples == Catch::Approx (21.3));
    CHECK (parsed.layers[0].rr[0].corrections["ribbon"].startOffset == Catch::Approx (3.0));
    CHECK (parsed.layers[1].velLo == 65);
    CHECK_FALSE (text.contains ("\r"));
}

TEST_CASE ("Manifests reject newer schemas and ignore unknown fields (LIB-04)", "[manifest]")
{
    auto data = manifest::toVar (sampleSound());
    data.getDynamicObject()->setProperty ("someFutureField", "whatever");

    SoundDefinition parsed;
    CHECK (manifest::fromVar (data, parsed).wasOk());

    data.getDynamicObject()->setProperty ("schema", manifest::toVar (sampleSound())["schema"].operator int() + 1);
    const auto result = manifest::fromVar (data, parsed);
    CHECK (result.failed());
    CHECK (result.getErrorMessage().contains ("newer version"));

    CHECK (manifest::fromVar (juce::var ("not an object"), parsed).failed());
}

TEST_CASE ("User overrides apply by path and survive (IMP-04)", "[manifest]")
{
    auto sound = sampleSound();
    auto overrides = juce::var (new juce::DynamicObject());
    overrides.getDynamicObject()->setProperty ("calibration/ribbon/trimDb", 9.5);
    overrides.getDynamicObject()->setProperty ("layers/1/velRange/0", 80);
    overrides.getDynamicObject()->setProperty ("layers/7/name", "gone");
    sound.overrides = overrides;

    const auto skipped = manifest::applyOverrides (sound);
    CHECK (sound.calibration["ribbon"].trimDb == Catch::Approx (9.5f));
    CHECK (sound.layers[1].velLo == 80);
    CHECK (skipped == juce::StringArray { "layers/7/name" });
    CHECK (sound.overrides.getDynamicObject()->getProperties().size() == 3);
}

TEST_CASE ("JSON files are written atomically and read back", "[manifest]")
{
    TempFolder temp;
    const auto file = temp / "a/b/sound.json";
    REQUIRE (manifest::writeJsonFile (file, manifest::toVar (sampleSound())).wasOk());

    SoundDefinition parsed;
    REQUIRE (manifest::readFile (file, parsed).wasOk());
    CHECK (parsed.id == "SN_Brass");

    file.replaceWithText ("{ broken json");
    CHECK (manifest::readFile (file, parsed).failed());
}

TEST_CASE ("Safe names (QA-17)", "[names]")
{
    CHECK (makeSafeId ("Snare 14x6.5 (bright)") == "Snare_14x6_5_bright");
    CHECK (makeSafeId ("a__b") == "a_b"); // "__" is reserved as separator
    CHECK (makeSafeId ("???") == "sound");
    CHECK (makeSafeMicId ("SM-57") == "sm_57");

    juce::StringArray taken;
    CHECK (makeUnique ("Kick", taken) == "Kick");
    CHECK (makeUnique ("kick", taken) == "kick_2");

    CHECK (portabilityProblem ("Kick/Kick_01.wav").isEmpty());
    CHECK (portabilityProblem ("Kick/CON.wav").isNotEmpty());
    CHECK (portabilityProblem ("Kick/a?.wav").isNotEmpty());
    CHECK (portabilityProblem (juce::String::fromUTF8 ("Sn\xc3\xa4re.wav")).isNotEmpty());
}
