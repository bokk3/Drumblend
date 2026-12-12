#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "TestSupport.h"
#include "import/ImportPlan.h"
#include "import/ImportProfile.h"
#include "import/LayerSetup.h"
#include "import/MicSetup.h"
#include "import/PatternDetector.h"
#include "import/TokenPattern.h"

using namespace drumblend::importer;

TEST_CASE ("Token patterns map file paths (GUI-51)", "[import][pattern]")
{
    TokenPattern pattern;
    REQUIRE (TokenPattern::compile ("{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}", false, pattern).wasOk());

    const auto parsed = pattern.match ("Snare/SN_Brass_14/SN_Brass_14__c414__v03__rr02");
    REQUIRE (parsed.has_value());
    CHECK (parsed->category == "Snare");
    CHECK (parsed->sound == "SN_Brass_14");
    CHECK (parsed->mic == "c414");
    CHECK (parsed->layer == "03");
    CHECK (parsed->rr == "02");

    // A repeated token must have the same value in both places.
    CHECK_FALSE (pattern.match ("Snare/Other/SN_Brass_14__c414__v03__rr02").has_value());
    CHECK_FALSE (pattern.match ("Snare/SN_Brass_14__c414__v03__rr02").has_value());

    // Case-insensitive by default; case-sensitive on request.
    TokenPattern strict;
    REQUIRE (TokenPattern::compile ("{sound}_{mic:SM57|C414}_{layer}", true, strict).wasOk());
    CHECK (strict.match ("Kick_SM57_hard").has_value());
    CHECK_FALSE (strict.match ("Kick_sm57_hard").has_value());
    REQUIRE (TokenPattern::compile ("{sound}_{mic:SM57|C414}_{layer}", false, strict).wasOk());
    CHECK (strict.match ("Kick_sm57_hard").has_value());
}

TEST_CASE ("Custom token expressions disambiguate underscores", "[import][pattern]")
{
    TokenPattern pattern;
    REQUIRE (
        TokenPattern::compile ("{sound}_{mic:OH_L|OH_R|Kick In}_{layer:pp|mf|ff}_{rr:\\d+}", false, pattern).wasOk());
    const auto parsed = pattern.match ("Floor_Tom_16_OH_L_mf_3");
    REQUIRE (parsed.has_value());
    CHECK (parsed->sound == "Floor_Tom_16");
    CHECK (parsed->mic == "OH_L");
    CHECK (parsed->layer == "mf");
    CHECK (parsed->rr == "3");
}

TEST_CASE ("Pattern errors are reported", "[import][pattern]")
{
    TokenPattern pattern;
    CHECK (TokenPattern::compile ("{sound}_{layer}", false, pattern).failed());      // no mic
    CHECK (TokenPattern::compile ("{mic}_{layer}", false, pattern).failed());        // no sound
    CHECK (TokenPattern::compile ("{sound}_{mic}_{velo}", false, pattern).failed()); // unknown token
    CHECK (TokenPattern::compile ("{sound}_{mic", false, pattern).failed());
    CHECK (TokenPattern::compile ("re:(?<sound>[^_]+)_(?<mic>[^_]+)", false, pattern).wasOk());
    CHECK (pattern.match ("Kick_SM57").has_value());
}

TEST_CASE ("Mic suggestions: names, aliases and L/R pairs (MIC-01..04)", "[import][mics]")
{
    const auto setup = suggestMicSetup ({ { "C414", 30 },
                                          { "cond", 2 },
                                          { "Condenser", 1 },
                                          { "R121", 30 },
                                          { "OH_L", 30 },
                                          { "OH_R", 30 },
                                          { "room", 30 } });

    // "cond" and "Condenser" are both the generic condenser: one mic with two tokens.
    const auto* cond = setup.find ("cond");
    REQUIRE (cond != nullptr);
    CHECK (cond->tokens == juce::StringArray { "cond", "Condenser" });

    const auto* oh = setup.find ("oh");
    REQUIRE (oh != nullptr);
    CHECK (oh->isSplitStereo());
    CHECK (oh->kind == drumblend::library::MicKind::overhead);

    const auto* room = setup.find ("room");
    REQUIRE (room != nullptr);
    CHECK (room->kind == drumblend::library::MicKind::room);

    CHECK (setup.resolve ("oh_r").role == ChannelRole::right);
    CHECK (setup.resolve ("c414").micIndex >= 0);
    CHECK (setup.resolve ("unknown").micIndex < 0);
    CHECK (setup.validate().wasOk());
    CHECK (juce::exactlyEqual (setup.mics.front().defaultWeight, 1.0f));
}

TEST_CASE ("Mic setup validation (MIC-08)", "[import][mics]")
{
    MicSetup setup;
    for (int i = 0; i < 9; ++i)
    {
        MicConfig mic;
        mic.id = "m" + juce::String (i);
        mic.tokens.add ("t" + juce::String (i));
        setup.mics.push_back (mic);
    }
    CHECK (setup.validate().failed()); // 9 included mics
    setup.mics.back().include = false;
    CHECK (setup.validate().wasOk());
    setup.mics[1].tokens.add ("t0");
    CHECK (setup.validate().failed()); // token used twice
}

TEST_CASE ("Layer tokens (LAY-01)", "[import][layers]")
{
    const LayerSetup setup;
    CHECK (juce::exactlyEqual (parseLayerToken ("v03", setup).sortKey, 3.0));
    CHECK (parseLayerToken ("ff", setup).sortKey > parseLayerToken ("mf", setup).sortKey);
    CHECK (parseLayerToken ("Hard", setup).sortKey > parseLayerToken ("soft", setup).sortKey);
    CHECK (parseLayerToken ("vel100", setup).velocity == 100);
    CHECK (parseLayerToken ("7", setup).recognised);
    CHECK_FALSE (parseLayerToken ("banana", setup).recognised);
    CHECK (juce::exactlyEqual (parseRoundRobinToken ("rr12").value_or (0), 12.0));
    CHECK (juce::exactlyEqual (parseRoundRobinToken ("take3").value_or (0), 3.0));
}

TEST_CASE ("Loudness clustering (LAY-01)", "[import][layers]")
{
    const std::vector<float> loudness { -30.1f, -18.2f, -30.4f, -24.0f, -18.0f, -24.3f, -29.9f, -17.9f, -24.1f };
    const auto automatic = clusterByLoudness (loudness, 0);
    CHECK (automatic == std::vector<int> { 0, 2, 0, 1, 2, 1, 0, 2, 1 });

    const auto two = clusterByLoudness (loudness, 2);
    CHECK (*std::max_element (two.begin(), two.end()) == 1);
}

TEST_CASE ("Velocity ranges are contiguous and cover 1..127 (LAY-04)", "[import][layers]")
{
    for (const auto strategy : { RangeStrategy::loudness, RangeStrategy::equal, RangeStrategy::token })
        for (int n = 1; n <= 12; ++n)
        {
            std::vector<float> loudness;
            std::vector<int> velocities;
            for (int i = 0; i < n; ++i)
            {
                loudness.push_back (-40.0f + 3.0f * static_cast<float> (i * i % 7 + i));
                velocities.push_back ((i + 1) * 127 / n);
            }
            const auto ranges = velocityRanges (strategy, loudness, velocities, {});
            REQUIRE (static_cast<int> (ranges.size()) == n);
            CHECK (ranges.front().first == 1);
            CHECK (ranges.back().second == 127);
            for (size_t i = 0; i < ranges.size(); ++i)
            {
                CHECK (ranges[i].first <= ranges[i].second);
                if (i > 0)
                    CHECK (ranges[i].first == ranges[i - 1].second + 1);
            }
        }

    const auto fromToken = velocityRanges (RangeStrategy::token, { -30, -20, -10 }, { 40, 90, 127 }, {});
    CHECK (fromToken == std::vector<std::pair<int, int>> { { 1, 40 }, { 41, 90 }, { 91, 127 } });
}

TEST_CASE ("Naming auto-detection on common schemes (GUI-58)", "[import][detect]")
{
    struct Scheme
    {
        std::vector<juce::String> stems;
        juce::String expectSound, expectMic, expectLayer;
    };

    auto make = [] (const juce::String& format, const juce::StringArray& sounds, const juce::StringArray& mics,
                    const juce::StringArray& layers, int rrs)
    {
        std::vector<juce::String> stems;
        for (const auto& s : sounds)
            for (const auto& m : mics)
                for (const auto& l : layers)
                    for (int r = 1; r <= rrs; ++r)
                        stems.push_back (format.replace ("{s}", s).replace ("{m}", m).replace ("{l}", l).replace (
                            "{r}", juce::String (r).paddedLeft ('0', 2)));
        return stems;
    };

    const std::vector<Scheme> schemes {
        { make ("{s}_{m}_{l}_{r}", { "Kick01", "Snare02" }, { "C414", "SM57", "R121" }, { "pp", "mf", "ff" }, 3),
          "Snare02", "R121", "ff" },
        { make ("{s}__{m}__v{l}__rr{r}", { "SN_Brass", "BD_Deep" }, { "cond", "dyn" }, { "01", "02" }, 2), "BD_Deep",
          "dyn", "02" },
        { make ("Kit/{s}/{m}/{s}-{l}-{r}", { "Tom1", "Tom2" }, { "OH", "Room" }, { "soft", "hard" }, 2), "Tom2", "Room",
          "hard" },
        { make ("{s} {m} {l} {r}", { "Ride", "Crash" }, { "Cond", "Ribbon" }, { "v1", "v2", "v3" }, 2), "Crash",
          "Ribbon", "3" },
    };

    for (const auto& scheme : schemes)
    {
        const auto proposals = detectPatterns (scheme.stems);
        REQUIRE_FALSE (proposals.empty());
        INFO (proposals.front().pattern.toStdString());
        CHECK (proposals.front().confidence > 0.99f);

        TokenPattern pattern;
        REQUIRE (TokenPattern::compile (proposals.front().pattern, false, pattern).wasOk());
        const auto parsed = pattern.match (scheme.stems.back());
        REQUIRE (parsed.has_value());
        CHECK (parsed->sound == scheme.expectSound);
        CHECK (parsed->mic == scheme.expectMic);
        CHECK (parsed->layer.endsWith (scheme.expectLayer));
    }
}

TEST_CASE ("Layer overrides, folder source, clustering boundaries and templates (LAY-01, LAY-03, LAY-04, LAY-07)",
           "[import][layers]")
{
    // Built-in templates exist and cover standard drum workflows (LAY-07).
    const auto templates = LayerSetup::builtInTemplates();
    REQUIRE (templates.size() >= 3);
    CHECK (templates.front().name.isNotEmpty());

    // Boundary clustering and default boundaries.
    const std::vector<float> vals { -36.0f, -35.0f, -24.0f, -23.0f, -12.0f, -11.0f };
    const auto autoBounds = defaultClusterBoundaries (vals, 3);
    REQUIRE (autoBounds.size() == 2);
    CHECK (autoBounds[0] < autoBounds[1]);
    const auto clustered = clusterByBoundaries (vals, autoBounds);
    REQUIRE (clustered.size() == vals.size());
    CHECK (clustered[0] == 0);
    CHECK (clustered[1] == 0);
    CHECK (clustered[2] == 1);
    CHECK (clustered[3] == 1);
    CHECK (clustered[4] == 2);
    CHECK (clustered[5] == 2);

    // ImportProfile JSON round-trip preserves LayerSource::folder, per-sound overrides and templates.
    ImportProfile profile;
    profile.libraryName = "LayerTest";
    profile.pattern = "{category}/{sound}/{sound}_{mic}_{rr}";
    profile.layerSetup.source = LayerSource::folder;
    SoundLayerOverride ov;
    ov.source = LayerSource::loudness;
    ov.clusterCount = 3;
    ov.loudnessBoundaries = { -28.5f, -16.5f };
    ov.rangeStrategy = RangeStrategy::custom;
    ov.customRanges = { { 1, 40 }, { 41, 90 }, { 91, 127 } };
    ov.layerNames = { "Ghost", "Main", "Rimshot" };
    ov.hitLayerOverride["Snare/a.wav"] = 2;
    ov.excludedHits.push_back ("Snare/bad.wav");
    ov.orderByLoudness = true;
    profile.layerSetup.soundOverrides["Snare"] = ov;
    profile.layerSetup.templates.push_back (templates.front());

    ImportProfile loaded;
    REQUIRE (fromVar (toVar (profile), loaded).wasOk());
    CHECK (loaded.layerSetup.source == LayerSource::folder);
    REQUIRE (loaded.layerSetup.soundOverrides.count ("Snare") == 1);
    const auto& lov = loaded.layerSetup.soundOverrides.at ("Snare");
    REQUIRE (lov.source.has_value());
    CHECK (*lov.source == LayerSource::loudness);
    CHECK (lov.clusterCount == 3);
    REQUIRE (lov.loudnessBoundaries.size() == 2);
    CHECK (lov.loudnessBoundaries[0] == Catch::Approx (-28.5f));
    CHECK (lov.loudnessBoundaries[1] == Catch::Approx (-16.5f));
    REQUIRE (lov.rangeStrategy.has_value());
    CHECK (*lov.rangeStrategy == RangeStrategy::custom);
    CHECK (lov.customRanges == ov.customRanges);
    CHECK (lov.layerNames == ov.layerNames);
    CHECK (lov.hitLayerOverride.at ("Snare/a.wav") == 2);
    CHECK (std::find (lov.excludedHits.begin(), lov.excludedHits.end(), juce::String ("Snare/bad.wav")) !=
           lov.excludedHits.end());
    CHECK (lov.orderByLoudness);
    REQUIRE (loaded.layerSetup.templates.size() == 1);
    CHECK (loaded.layerSetup.templates.front().name == templates.front().name);

    // LayerSource::folder builds layers from sub-folders without a {layer} token (LAY-01).
    std::vector<SourceFile> files;
    auto addFile = [&] (const juce::String& rel)
    {
        SourceFile f;
        f.relativePath = rel;
        f.relativeStem = rel.upToLastOccurrenceOf (".", false, false);
        f.file = juce::File ("/tmp/" + rel);
        files.push_back (f);
    };
    addFile ("Snare/soft/Snare_c414_01.wav");
    addFile ("Snare/soft/Snare_c414_02.wav");
    addFile ("Snare/hard/Snare_c414_01.wav");
    addFile ("Snare/hard/Snare_c414_02.wav");

    TokenPattern folderPat;
    REQUIRE (TokenPattern::compile ("{sound}/*/{sound}_{mic}_{rr}", false, folderPat).wasOk());
    MicSetup micSetup;
    MicConfig slot;
    slot.id = "c414";
    slot.name = "C414";
    slot.shortName = "C414";
    slot.tokens = { "c414" };
    micSetup.mics.push_back (slot);

    LayerSetup folderLayers;
    folderLayers.source = LayerSource::folder;
    ImportPlan plan;
    REQUIRE (buildPlan (files, folderPat, micSetup, folderLayers, plan).wasOk());
    REQUIRE (plan.sounds.size() == 1);
    CHECK (plan.sounds[0].layers.size() == 2);

    // applyLayerOverrides: exclude a hit, rename layers, move a hit and order by loudness (LAY-03).
    std::vector<float> hitLufs { -12.0f, -11.0f, -30.0f, -29.0f }; // first layer louder than second!
    SoundLayerOverride edit;
    edit.excludedHits.push_back (plan.hits[0].key);
    edit.orderByLoudness = true;
    edit.layerNames = { "Soft", "Loud" };
    folderLayers.soundOverrides[plan.sounds[0].id] = edit;
    applyLayerOverrides (plan, hitLufs, folderLayers);

    CHECK (plan.hits[0].excluded);
    CHECK (plan.hits[0].excludedCheck == "LAY-03");
    REQUIRE (plan.sounds[0].layers.size() == 2);
    CHECK (plan.sounds[0].layers[0].name == "Soft");
    CHECK (plan.sounds[0].layers[1].name == "Loud");
    // Ordered softest first: the 2 soft hits (-30, -29) are in layer 0, remaining 1 loud hit (-11) in layer 1.
    CHECK (plan.sounds[0].layers[0].hits.size() == 2);
    CHECK (plan.sounds[0].layers[1].hits.size() == 1);
}
