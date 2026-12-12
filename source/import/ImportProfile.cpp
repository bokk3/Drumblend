#include "import/ImportProfile.h"

#include "import/ImportTypes.h"

#include "library/ManifestJson.h"

namespace drumblend::importer
{
namespace
{
juce::var makeObject()
{
    return juce::var (new juce::DynamicObject());
}

juce::var strings (const juce::StringArray& values)
{
    juce::Array<juce::var> array;
    for (const auto& v : values)
        array.add (v);
    return array;
}

juce::StringArray strings (const juce::var& v)
{
    juce::StringArray result;
    if (const auto* array = v.getArray())
        for (const auto& item : *array)
            result.add (item.toString());
    return result;
}

double number (const juce::var& data, const char* key, double fallback)
{
    const auto v = data.getProperty (key, juce::var());
    return (v.isDouble() || v.isInt() || v.isInt64()) ? static_cast<double> (v) : fallback;
}

juce::String text (const juce::var& data, const char* key, const juce::String& fallback = {})
{
    const auto v = data.getProperty (key, juce::var());
    return v.isString() ? v.toString() : fallback;
}

bool flag (const juce::var& data, const char* key, bool fallback)
{
    const auto v = data.getProperty (key, juce::var());
    return v.isBool() ? static_cast<bool> (v) : fallback;
}

juce::String colourText (juce::Colour c)
{
    return "#" + c.toDisplayString (false).toUpperCase();
}

juce::Colour colourFrom (const juce::String& s, juce::Colour fallback)
{
    const auto hex = s.trim().trimCharactersAtStart ("#");
    if (hex.length() != 6 || ! hex.containsOnly ("0123456789abcdefABCDEF"))
        return fallback;
    return juce::Colour (static_cast<juce::uint32> (0xff000000u | static_cast<juce::uint32> (hex.getHexValue32())));
}
} // namespace

juce::String toString (OutputMode mode)
{
    return mode == OutputMode::consolidate ? "consolidate" : "reference";
}

juce::var toVar (const ImportProfile& profile)
{
    auto root = makeObject();
    auto& o = *root.getDynamicObject();
    o.setProperty ("schema", profileSchemaVersion);
    o.setProperty ("libraryName", profile.libraryName);
    o.setProperty ("pattern", profile.pattern);
    o.setProperty ("caseSensitive", profile.caseSensitive);

    juce::Array<juce::var> mics;
    for (const auto& mic : profile.micSetup.mics)
    {
        auto m = makeObject();
        auto& mo = *m.getDynamicObject();
        mo.setProperty ("id", mic.id);
        mo.setProperty ("name", mic.name);
        mo.setProperty ("short", mic.shortName);
        mo.setProperty ("colour", colourText (mic.colour));
        mo.setProperty ("kind", library::toString (mic.kind));
        mo.setProperty ("defaultWeight", mic.defaultWeight);
        mo.setProperty ("include", mic.include);
        mo.setProperty ("tokens", strings (mic.tokens));
        if (mic.isSplitStereo())
        {
            mo.setProperty ("leftToken", mic.leftToken);
            mo.setProperty ("rightToken", mic.rightToken);
        }
        mics.add (m);
    }
    o.setProperty ("mics", mics);
    o.setProperty ("referenceMic", profile.micSetup.referenceMic);

    auto layers = makeObject();
    auto& lo = *layers.getDynamicObject();
    lo.setProperty ("source", toString (profile.layerSetup.source));
    auto names = makeObject();
    for (const auto& [word, rank] : profile.layerSetup.dynamicNames)
        names.getDynamicObject()->setProperty (word, rank);
    lo.setProperty ("dynamicNames", names);
    lo.setProperty ("clusterCount", profile.layerSetup.clusterCount);
    lo.setProperty ("rangeStrategy", toString (profile.layerSetup.rangeStrategy));
    juce::Array<juce::var> custom;
    for (const auto& [low, high] : profile.layerSetup.customRanges)
        custom.add (juce::Array<juce::var> { low, high });
    lo.setProperty ("customRanges", custom);
    lo.setProperty ("maxRoundRobins", profile.layerSetup.maxRoundRobins);
    if (! profile.layerSetup.soundOverrides.empty())
    {
        auto overridesObj = makeObject();
        for (const auto& [soundId, ov] : profile.layerSetup.soundOverrides)
        {
            if (ov.isEmpty())
                continue;
            auto so = makeObject();
            auto& o2 = *so.getDynamicObject();
            if (ov.source.has_value())
                o2.setProperty ("source", toString (*ov.source));
            if (ov.clusterCount >= 0)
                o2.setProperty ("clusterCount", ov.clusterCount);
            if (! ov.loudnessBoundaries.empty())
            {
                juce::Array<juce::var> b;
                for (const auto v : ov.loudnessBoundaries)
                    b.add (static_cast<double> (v));
                o2.setProperty ("loudnessBoundaries", b);
            }
            if (ov.rangeStrategy.has_value())
                o2.setProperty ("rangeStrategy", toString (*ov.rangeStrategy));
            if (! ov.customRanges.empty())
            {
                juce::Array<juce::var> r;
                for (const auto& [low, high] : ov.customRanges)
                    r.add (juce::Array<juce::var> { low, high });
                o2.setProperty ("customRanges", r);
            }
            if (! ov.layerNames.empty())
            {
                juce::Array<juce::var> ln;
                for (const auto& n : ov.layerNames)
                    ln.add (n);
                o2.setProperty ("layerNames", ln);
            }
            if (! ov.hitLayerOverride.empty())
            {
                auto hl = makeObject();
                for (const auto& [hitKey, layerIdx] : ov.hitLayerOverride)
                    hl.getDynamicObject()->setProperty (hitKey, layerIdx);
                o2.setProperty ("hitLayerOverride", hl);
            }
            if (! ov.excludedHits.empty())
            {
                juce::Array<juce::var> ex;
                for (const auto& hitKey : ov.excludedHits)
                    ex.add (hitKey);
                o2.setProperty ("excludedHits", ex);
            }
            if (ov.orderByLoudness)
                o2.setProperty ("orderByLoudness", true);
            overridesObj.getDynamicObject()->setProperty (soundId, so);
        }
        if (! overridesObj.getDynamicObject()->getProperties().isEmpty())
            lo.setProperty ("soundOverrides", overridesObj);
    }
    if (! profile.layerSetup.templates.empty())
    {
        juce::Array<juce::var> tmpls;
        for (const auto& tmpl : profile.layerSetup.templates)
        {
            auto to2 = makeObject();
            auto& to3 = *to2.getDynamicObject();
            to3.setProperty ("name", tmpl.name);
            if (tmpl.category.isNotEmpty())
                to3.setProperty ("category", tmpl.category);
            to3.setProperty ("source", toString (tmpl.source));
            to3.setProperty ("clusterCount", tmpl.clusterCount);
            to3.setProperty ("rangeStrategy", toString (tmpl.rangeStrategy));
            to3.setProperty ("maxRoundRobins", tmpl.maxRoundRobins);
            if (! tmpl.layerNames.empty())
            {
                juce::Array<juce::var> ln;
                for (const auto& n : tmpl.layerNames)
                    ln.add (n);
                to3.setProperty ("layerNames", ln);
            }
            if (! tmpl.dynamicNames.empty())
            {
                auto dn = makeObject();
                for (const auto& [word, rank] : tmpl.dynamicNames)
                    dn.getDynamicObject()->setProperty (word, rank);
                to3.setProperty ("dynamicNames", dn);
            }
            tmpls.add (to2);
        }
        lo.setProperty ("templates", tmpls);
    }
    o.setProperty ("layers", layers);

    const auto& t = profile.thresholds;
    auto thresholds = makeObject();
    auto& to = *thresholds.getDynamicObject();
    to.setProperty ("maxLagMs", t.maxLagMs);
    to.setProperty ("maxLagRoomMs", t.maxLagRoomMs);
    to.setProperty ("lagWarnMs", t.lagWarnMs);
    to.setProperty ("lagErrorMs", t.lagErrorMs);
    to.setProperty ("zeroLagMs", t.zeroLagMs);
    to.setProperty ("levelRatioSpreadDb", t.levelRatioSpreadDb);
    to.setProperty ("dcDb", t.dcDb);
    to.setProperty ("silentDb", t.silentDb);
    to.setProperty ("truncatedDb", t.truncatedDb);
    to.setProperty ("tailDb", t.tailDb);
    to.setProperty ("maxPreRollMs", t.maxPreRollMs);
    to.setProperty ("preRollTargetMs", t.preRollTargetMs);
    to.setProperty ("longFileSeconds", t.longFileSeconds);
    to.setProperty ("shortFileMs", t.shortFileMs);
    to.setProperty ("resyncMinConfidence", t.resyncMinConfidence);
    to.setProperty ("alignMinConfidence", t.alignMinConfidence);
    to.setProperty ("endFadeMs", t.endFadeMs);
    o.setProperty ("thresholds", thresholds);

    auto fixes = makeObject();
    for (const auto& [check, action] : profile.fixes)
        fixes.getDynamicObject()->setProperty (check, action);
    o.setProperty ("fixes", fixes);
    o.setProperty ("applyRecommended", profile.applyRecommended);
    o.setProperty ("restoreLayerStepDb", profile.restoreLayerStepDb);

    auto output = makeObject();
    output.getDynamicObject()->setProperty ("mode", toString (profile.outputMode));
    output.getDynamicObject()->setProperty ("sampleRate", profile.targetSampleRate);
    output.getDynamicObject()->setProperty ("monoFromIdenticalStereo", profile.monoFromIdenticalStereo);
    o.setProperty ("output", output);
    return root;
}

juce::Result fromVar (const juce::var& data, ImportProfile& profile)
{
    if (! data.isObject())
        return juce::Result::fail ("Import profile: not a JSON object");
    if (static_cast<int> (number (data, "schema", 0)) > profileSchemaVersion)
        return juce::Result::fail ("Import profile was written by a newer version");

    profile = {};
    profile.libraryName = text (data, "libraryName");
    profile.pattern = text (data, "pattern");
    profile.caseSensitive = flag (data, "caseSensitive", false);

    if (const auto* mics = data.getProperty ("mics", juce::var()).getArray())
        for (const auto& m : *mics)
        {
            MicConfig mic;
            mic.id = text (m, "id");
            mic.name = text (m, "name", mic.id);
            mic.shortName = text (m, "short", mic.name.substring (0, 3).toUpperCase());
            mic.colour = colourFrom (text (m, "colour"), juce::Colour (0xff90a4ae));
            mic.kind = library::micKindFromString (text (m, "kind", "close"));
            mic.defaultWeight = static_cast<float> (number (m, "defaultWeight", 0.0));
            mic.include = flag (m, "include", true);
            mic.tokens = strings (m.getProperty ("tokens", juce::var()));
            mic.leftToken = text (m, "leftToken");
            mic.rightToken = text (m, "rightToken");
            profile.micSetup.mics.push_back (std::move (mic));
        }
    profile.micSetup.referenceMic = text (data, "referenceMic", "auto");

    const auto layers = data.getProperty ("layers", juce::var());
    profile.layerSetup.source = layerSourceFromString (text (layers, "source", "token"));
    if (const auto* names = layers.getProperty ("dynamicNames", juce::var()).getDynamicObject())
    {
        profile.layerSetup.dynamicNames.clear();
        for (const auto& property : names->getProperties())
            profile.layerSetup.dynamicNames.emplace_back (property.name.toString(), static_cast<int> (property.value));
    }
    profile.layerSetup.clusterCount = static_cast<int> (number (layers, "clusterCount", 0));
    profile.layerSetup.rangeStrategy = rangeStrategyFromString (text (layers, "rangeStrategy", "loudness"));
    if (const auto* custom = layers.getProperty ("customRanges", juce::var()).getArray())
        for (const auto& range : *custom)
            if (const auto* pair = range.getArray(); pair != nullptr && pair->size() == 2)
                profile.layerSetup.customRanges.emplace_back (static_cast<int> ((*pair)[0]),
                                                              static_cast<int> ((*pair)[1]));
    profile.layerSetup.maxRoundRobins =
        juce::jlimit (1, library::maxRoundRobins, static_cast<int> (number (layers, "maxRoundRobins", 16)));
    if (const auto* overridesObj = layers.getProperty ("soundOverrides", juce::var()).getDynamicObject())
        for (const auto& property : overridesObj->getProperties())
        {
            const auto& v = property.value;
            SoundLayerOverride ov;
            if (const auto s = text (v, "source"); s.isNotEmpty())
                ov.source = layerSourceFromString (s);
            if (v.hasProperty ("clusterCount"))
                ov.clusterCount =
                    juce::jlimit (0, library::maxLayers, static_cast<int> (number (v, "clusterCount", 0)));
            if (const auto* b = v.getProperty ("loudnessBoundaries", juce::var()).getArray())
                for (const auto& x : *b)
                    ov.loudnessBoundaries.push_back (static_cast<float> (static_cast<double> (x)));
            if (const auto rs = text (v, "rangeStrategy"); rs.isNotEmpty())
                ov.rangeStrategy = rangeStrategyFromString (rs);
            if (const auto* r = v.getProperty ("customRanges", juce::var()).getArray())
                for (const auto& range : *r)
                    if (const auto* pair = range.getArray(); pair != nullptr && pair->size() == 2)
                        ov.customRanges.emplace_back (static_cast<int> ((*pair)[0]), static_cast<int> ((*pair)[1]));
            if (const auto* ln = v.getProperty ("layerNames", juce::var()).getArray())
                for (const auto& n : *ln)
                    ov.layerNames.push_back (n.toString());
            if (const auto* hl = v.getProperty ("hitLayerOverride", juce::var()).getDynamicObject())
                for (const auto& hp : hl->getProperties())
                    ov.hitLayerOverride[hp.name.toString()] = static_cast<int> (hp.value);
            if (const auto* ex = v.getProperty ("excludedHits", juce::var()).getArray())
                for (const auto& k : *ex)
                    ov.excludedHits.push_back (k.toString());
            ov.orderByLoudness = flag (v, "orderByLoudness", false);
            if (! ov.isEmpty())
                profile.layerSetup.soundOverrides[property.name.toString()] = std::move (ov);
        }
    if (const auto* tmpls = layers.getProperty ("templates", juce::var()).getArray())
        for (const auto& item : *tmpls)
        {
            LayerTemplate tmpl;
            tmpl.name = text (item, "name");
            tmpl.category = text (item, "category");
            tmpl.source = layerSourceFromString (text (item, "source", "token"));
            tmpl.clusterCount =
                juce::jlimit (0, library::maxLayers, static_cast<int> (number (item, "clusterCount", 0)));
            tmpl.rangeStrategy = rangeStrategyFromString (text (item, "rangeStrategy", "loudness"));
            tmpl.maxRoundRobins =
                juce::jlimit (1, library::maxRoundRobins, static_cast<int> (number (item, "maxRoundRobins", 16)));
            if (const auto* ln = item.getProperty ("layerNames", juce::var()).getArray())
                for (const auto& n : *ln)
                    tmpl.layerNames.push_back (n.toString());
            if (const auto* dn = item.getProperty ("dynamicNames", juce::var()).getDynamicObject())
                for (const auto& dp : dn->getProperties())
                    tmpl.dynamicNames.emplace_back (dp.name.toString(), static_cast<int> (dp.value));
            if (tmpl.name.isNotEmpty())
                profile.layerSetup.templates.push_back (std::move (tmpl));
        }

    const auto t = data.getProperty ("thresholds", juce::var());
    auto& th = profile.thresholds;
    th.maxLagMs = number (t, "maxLagMs", th.maxLagMs);
    th.maxLagRoomMs = number (t, "maxLagRoomMs", th.maxLagRoomMs);
    th.lagWarnMs = number (t, "lagWarnMs", th.lagWarnMs);
    th.lagErrorMs = number (t, "lagErrorMs", th.lagErrorMs);
    th.zeroLagMs = number (t, "zeroLagMs", th.zeroLagMs);
    th.levelRatioSpreadDb = static_cast<float> (number (t, "levelRatioSpreadDb", th.levelRatioSpreadDb));
    th.dcDb = static_cast<float> (number (t, "dcDb", th.dcDb));
    th.silentDb = static_cast<float> (number (t, "silentDb", th.silentDb));
    th.truncatedDb = static_cast<float> (number (t, "truncatedDb", th.truncatedDb));
    th.tailDb = static_cast<float> (number (t, "tailDb", th.tailDb));
    th.maxPreRollMs = number (t, "maxPreRollMs", th.maxPreRollMs);
    th.preRollTargetMs = number (t, "preRollTargetMs", th.preRollTargetMs);
    th.longFileSeconds = number (t, "longFileSeconds", th.longFileSeconds);
    th.shortFileMs = number (t, "shortFileMs", th.shortFileMs);
    th.resyncMinConfidence = static_cast<float> (number (t, "resyncMinConfidence", th.resyncMinConfidence));
    th.alignMinConfidence = static_cast<float> (number (t, "alignMinConfidence", th.alignMinConfidence));
    th.endFadeMs = number (t, "endFadeMs", th.endFadeMs);

    if (const auto* fixes = data.getProperty ("fixes", juce::var()).getDynamicObject())
        for (const auto& property : fixes->getProperties())
            profile.fixes[property.name.toString()] = property.value.toString();
    profile.applyRecommended = text (data, "applyRecommended", "warnings");
    profile.restoreLayerStepDb = static_cast<float> (number (data, "restoreLayerStepDb", 6.0));

    const auto output = data.getProperty ("output", juce::var());
    profile.outputMode =
        text (output, "mode", "reference") == "consolidate" ? OutputMode::consolidate : OutputMode::reference;
    profile.targetSampleRate = number (output, "sampleRate", 0.0);
    profile.monoFromIdenticalStereo = flag (output, "monoFromIdenticalStereo", true);

    for (const auto& [check, action] : profile.fixes)
    {
        const auto* info = findCheck (check);
        if (info == nullptr)
            return juce::Result::fail ("Import profile: unknown check " + check);
        if (! info->actions.contains (action) && ! (check == "QA-02" && action == "onset-align"))
            return juce::Result::fail ("Import profile: \"" + action + "\" is not a valid action for " + check);
    }
    return juce::Result::ok();
}

juce::Result saveProfile (const ImportProfile& profile, const juce::File& file)
{
    return library::manifest::writeJsonFile (file, toVar (profile));
}

juce::Result loadProfile (const juce::File& file, ImportProfile& profile)
{
    juce::var data;
    if (auto result = library::manifest::readJsonFile (file, data); result.failed())
        return result;
    return fromVar (data, profile);
}
} // namespace drumblend::importer
