#include "library/ManifestJson.h"

namespace drumblend::library::manifest
{
namespace
{
using Object = juce::DynamicObject;

juce::var makeObject()
{
    return juce::var (new Object());
}

Object& obj (juce::var& v)
{
    return *v.getDynamicObject();
}

juce::var toArray (const juce::StringArray& strings)
{
    juce::Array<juce::var> array;
    for (const auto& s : strings)
        array.add (s);
    return array;
}

juce::StringArray stringArray (const juce::var& v)
{
    juce::StringArray result;
    if (const auto* array = v.getArray())
        for (const auto& item : *array)
            result.add (item.toString());
    return result;
}

juce::String colourToString (juce::Colour colour)
{
    return "#" + colour.toDisplayString (false).toUpperCase();
}

juce::Colour colourFromString (const juce::String& text, juce::Colour fallback)
{
    const auto hex = text.trim().trimCharactersAtStart ("#");
    if (hex.length() != 6 || ! hex.containsOnly ("0123456789abcdefABCDEF"))
        return fallback;
    return juce::Colour (static_cast<juce::uint32> (0xff000000u | static_cast<juce::uint32> (hex.getHexValue32())));
}

juce::Result checkSchema (const juce::var& data, const juce::String& what)
{
    if (! data.isObject())
        return juce::Result::fail (what + ": not a JSON object");

    const auto schema = data.getProperty ("schema", juce::var());
    if (! (schema.isInt() || schema.isInt64() || schema.isDouble()))
        return juce::Result::fail (what + ": missing \"schema\"");

    if (static_cast<int> (schema) > manifestSchemaVersion)
        return juce::Result::fail (what + " was written by a newer version (schema " + schema.toString() +
                                   "); please update the plug-in");

    return juce::Result::ok();
}

double getDouble (const juce::var& data, const juce::Identifier& key, double fallback)
{
    const auto v = data.getProperty (key, juce::var());
    return (v.isDouble() || v.isInt() || v.isInt64()) ? static_cast<double> (v) : fallback;
}

int getInt (const juce::var& data, const juce::Identifier& key, int fallback)
{
    const auto v = data.getProperty (key, juce::var());
    return (v.isDouble() || v.isInt() || v.isInt64()) ? static_cast<int> (v) : fallback;
}

juce::int64 getInt64 (const juce::var& data, const juce::Identifier& key, juce::int64 fallback)
{
    const auto v = data.getProperty (key, juce::var());
    return (v.isDouble() || v.isInt() || v.isInt64()) ? static_cast<juce::int64> (v) : fallback;
}

juce::String getString (const juce::var& data, const juce::Identifier& key, const juce::String& fallback = {})
{
    const auto v = data.getProperty (key, juce::var());
    return v.isString() ? v.toString() : fallback;
}

juce::var round (double value, int decimals)
{
    return roundTo (value, decimals);
}

// --- mics / calibration ----------------------------------------------------------------------------------------------

juce::var micToVar (const MicDefinition& mic)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("id", mic.id);
    o.setProperty ("name", mic.name);
    o.setProperty ("short", mic.shortName);
    o.setProperty ("colour", colourToString (mic.colour));
    o.setProperty ("kind", toString (mic.kind));
    o.setProperty ("channels", mic.channels);
    o.setProperty ("defaultWeight", round (mic.defaultWeight, 3));
    o.setProperty ("aliases", toArray (mic.aliases));
    return v;
}

MicDefinition micFromVar (const juce::var& v)
{
    MicDefinition mic;
    mic.id = getString (v, "id");
    mic.name = getString (v, "name", mic.id);
    mic.shortName = getString (v, "short", mic.name.substring (0, 3).toUpperCase());
    mic.colour = colourFromString (getString (v, "colour"), juce::Colour (0xff90a4ae));
    mic.kind = micKindFromString (getString (v, "kind", "close"));
    mic.channels = juce::jlimit (1, maxChannelsPerMic, getInt (v, "channels", 1));
    mic.defaultWeight = static_cast<float> (getDouble (v, "defaultWeight", 0.0));
    mic.aliases = stringArray (v.getProperty ("aliases", juce::var()));
    return mic;
}

juce::var calibrationToVar (const MicCalibration& c)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("trimDb", round (c.trimDb, 2));
    o.setProperty ("polarity", c.polarity < 0 ? -1 : 1);
    o.setProperty ("alignSamples", round (c.alignSamples, 3));
    o.setProperty ("alignConfidence", round (c.alignConfidence, 3));
    return v;
}

MicCalibration calibrationFromVar (const juce::var& v)
{
    MicCalibration c;
    c.trimDb = static_cast<float> (getDouble (v, "trimDb", 0.0));
    c.polarity = getInt (v, "polarity", 1) < 0 ? -1 : 1;
    c.alignSamples = getDouble (v, "alignSamples", 0.0);
    c.alignConfidence = static_cast<float> (getDouble (v, "alignConfidence", 0.0));
    return c;
}

juce::var correctionToVar (const HitCorrection& c)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("startOffset", round (c.startOffset, 3));
    o.setProperty ("polarity", c.polarity < 0 ? -1 : 1);
    o.setProperty ("gainDb", round (c.gainDb, 2));
    o.setProperty ("dc", round (c.dc, 6));
    o.setProperty ("check", c.check);
    o.setProperty ("by", c.by);
    return v;
}

HitCorrection correctionFromVar (const juce::var& v)
{
    HitCorrection c;
    c.startOffset = getDouble (v, "startOffset", 0.0);
    c.polarity = getInt (v, "polarity", 1) < 0 ? -1 : 1;
    c.gainDb = static_cast<float> (getDouble (v, "gainDb", 0.0));
    c.dc = static_cast<float> (getDouble (v, "dc", 0.0));
    c.check = getString (v, "check");
    c.by = getString (v, "by", "auto");
    return c;
}

// --- hits / layers ---------------------------------------------------------------------------------------------------

juce::var stringMapToVar (const std::map<juce::String, juce::String>& map)
{
    auto v = makeObject();
    for (const auto& [key, value] : map)
        obj (v).setProperty (key, value);
    return v;
}

std::map<juce::String, juce::String> stringMapFromVar (const juce::var& v)
{
    std::map<juce::String, juce::String> result;
    if (const auto* o = v.getDynamicObject())
        for (const auto& property : o->getProperties())
            result[property.name.toString()] = property.value.toString();
    return result;
}

juce::var hitToVar (const HitDefinition& hit)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("index", hit.index);
    o.setProperty ("onsetSample", hit.onsetSample);
    o.setProperty ("lengthSamples", hit.lengthSamples);
    if (hit.startTrim != 0)
        o.setProperty ("startTrim", hit.startTrim);
    if (hit.endFadeSamples != 0)
        o.setProperty ("endFadeSamples", hit.endFadeSamples);
    o.setProperty ("files", stringMapToVar (hit.files));
    if (! hit.rightFiles.empty())
        o.setProperty ("rightFiles", stringMapToVar (hit.rightFiles));

    auto fingerprints = makeObject();
    for (const auto& [path, fp] : hit.fingerprints)
    {
        auto f = makeObject();
        obj (f).setProperty ("size", fp.size);
        obj (f).setProperty ("mtime", fp.mtime);
        obj (f).setProperty ("sha256", fp.sha256);
        obj (fingerprints).setProperty (path, f);
    }
    o.setProperty ("fingerprints", fingerprints);

    if (! hit.corrections.empty())
    {
        auto corrections = makeObject();
        for (const auto& [micId, correction] : hit.corrections)
            obj (corrections).setProperty (micId, correctionToVar (correction));
        o.setProperty ("corrections", corrections);
    }
    return v;
}

HitDefinition hitFromVar (const juce::var& v)
{
    HitDefinition hit;
    hit.index = getInt (v, "index", 0);
    hit.onsetSample = getInt64 (v, "onsetSample", 0);
    hit.lengthSamples = getInt64 (v, "lengthSamples", 0);
    hit.startTrim = getInt64 (v, "startTrim", 0);
    hit.endFadeSamples = getInt64 (v, "endFadeSamples", 0);
    hit.files = stringMapFromVar (v.getProperty ("files", juce::var()));
    hit.rightFiles = stringMapFromVar (v.getProperty ("rightFiles", juce::var()));

    if (const auto* fps = v.getProperty ("fingerprints", juce::var()).getDynamicObject())
        for (const auto& property : fps->getProperties())
            hit.fingerprints[property.name.toString()] =
                FileFingerprint { getInt64 (property.value, "size", 0), getInt64 (property.value, "mtime", 0),
                                  getString (property.value, "sha256") };

    if (const auto* corrections = v.getProperty ("corrections", juce::var()).getDynamicObject())
        for (const auto& property : corrections->getProperties())
            hit.corrections[property.name.toString()] = correctionFromVar (property.value);

    return hit;
}

juce::var layerToVar (const LayerDefinition& layer)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("index", layer.index);
    o.setProperty ("name", layer.name);
    o.setProperty ("velRange", juce::Array<juce::var> { layer.velLo, layer.velHi });
    o.setProperty ("loudnessLufs", round (layer.loudnessLufs, 2));
    if (layer.gainDb != 0.0f)
        o.setProperty ("gainDb", round (layer.gainDb, 2));

    juce::Array<juce::var> rows;
    for (const auto& row : layer.covariance)
    {
        juce::Array<juce::var> cells;
        for (auto value : row)
            cells.add (round (value, 4));
        rows.add (cells);
    }
    o.setProperty ("covariance", rows);

    juce::Array<juce::var> rr;
    for (const auto& hit : layer.rr)
        rr.add (hitToVar (hit));
    o.setProperty ("rr", rr);
    return v;
}

LayerDefinition layerFromVar (const juce::var& v)
{
    LayerDefinition layer;
    layer.index = getInt (v, "index", 0);
    layer.name = getString (v, "name");

    if (const auto* range = v.getProperty ("velRange", juce::var()).getArray(); range != nullptr && range->size() == 2)
    {
        layer.velLo = juce::jlimit (1, 127, static_cast<int> ((*range)[0]));
        layer.velHi = juce::jlimit (layer.velLo, 127, static_cast<int> ((*range)[1]));
    }

    layer.loudnessLufs = static_cast<float> (getDouble (v, "loudnessLufs", 0.0));
    layer.gainDb = static_cast<float> (getDouble (v, "gainDb", 0.0));

    if (const auto* rows = v.getProperty ("covariance", juce::var()).getArray())
        for (const auto& row : *rows)
        {
            std::vector<float> cells;
            if (const auto* values = row.getArray())
                for (const auto& value : *values)
                    cells.push_back (static_cast<float> (static_cast<double> (value)));
            layer.covariance.push_back (std::move (cells));
        }

    if (const auto* rr = v.getProperty ("rr", juce::var()).getArray())
        for (const auto& hit : *rr)
            layer.rr.push_back (hitFromVar (hit));

    return layer;
}

// --- override paths --------------------------------------------------------------------------------------------------

bool setAtPath (juce::var& node, const juce::StringArray& parts, int depth, const juce::var& value)
{
    const auto& key = parts[depth];
    const bool isLeaf = depth == parts.size() - 1;

    if (auto* array = node.getArray())
    {
        if (! key.containsOnly ("0123456789"))
            return false;
        const auto index = key.getIntValue();
        if (! juce::isPositiveAndBelow (index, array->size()))
            return false;
        if (isLeaf)
        {
            array->set (index, value);
            return true;
        }
        auto child = (*array)[index];
        return setAtPath (child, parts, depth + 1, value);
    }

    if (auto* object = node.getDynamicObject())
    {
        if (isLeaf)
        {
            if (! object->hasProperty (key))
            {
                // Allow Review-step per-hit correction overrides (GUI-55) to populate fields on a correction object.
                const bool inCorrection = depth >= 2 && parts[depth - 2] == "corrections" &&
                                          (key == "startOffset" || key == "polarity" || key == "gainDb" ||
                                           key == "dc" || key == "check" || key == "by");
                if (! inCorrection)
                    return false;
            }
            object->setProperty (key, value);
            return true;
        }
        if (! object->hasProperty (key))
        {
            // Allow creating `corrections` and `corrections.<micId>` on a hit object (GUI-55) when the hit has files
            // for that mic.
            if (key == "corrections" && object->hasProperty ("files"))
            {
                object->setProperty (key, makeObject());
            }
            else if (depth >= 1 && parts[depth - 1] == "corrections")
            {
                auto entry = makeObject();
                obj (entry).setProperty ("startOffset", 0.0);
                obj (entry).setProperty ("polarity", 1);
                obj (entry).setProperty ("gainDb", 0.0);
                obj (entry).setProperty ("dc", 0.0);
                obj (entry).setProperty ("check", "GUI-55");
                obj (entry).setProperty ("by", "user");
                object->setProperty (key, entry);
            }
            else
            {
                return false;
            }
        }
        auto child = object->getProperty (key);
        return setAtPath (child, parts, depth + 1, value);
    }

    return false;
}
} // namespace

double roundTo (double value, int decimals) noexcept
{
    const auto scale = std::pow (10.0, decimals);
    const auto rounded = std::round (value * scale) / scale;
    return rounded == 0.0 ? 0.0 : rounded; // avoid "-0"
}

// --- library ---------------------------------------------------------------------------------------------------------

juce::var toVar (const LibraryDefinition& library)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("schema", library.schema);
    o.setProperty ("id", library.id);
    o.setProperty ("name", library.name);
    o.setProperty ("version", library.version);
    o.setProperty ("sampleRate", library.sampleRate);
    o.setProperty ("referenceMic", library.referenceMic);

    juce::Array<juce::var> mics;
    for (const auto& mic : library.mics)
        mics.add (micToVar (mic));
    o.setProperty ("mics", mics);

    auto defaults = makeObject();
    obj (defaults).setProperty ("alignmentMode", library.defaultAlignmentMode);
    obj (defaults).setProperty ("blendLaw", library.defaultBlendLaw);
    o.setProperty ("defaults", defaults);

    auto importInfo = makeObject();
    obj (importInfo).setProperty ("tool", library.import.tool);
    obj (importInfo).setProperty ("profile", library.import.profile);
    obj (importInfo).setProperty ("date", library.import.date);
    obj (importInfo).setProperty ("outputMode", library.import.outputMode);
    o.setProperty ("import", importInfo);
    return v;
}

juce::Result fromVar (const juce::var& data, LibraryDefinition& library)
{
    if (auto result = checkSchema (data, "library.json"); result.failed())
        return result;

    library = {};
    library.id = getString (data, "id");
    library.name = getString (data, "name");
    library.version = getString (data, "version");
    library.sampleRate = getDouble (data, "sampleRate", 0.0);
    library.referenceMic = getString (data, "referenceMic");

    if (const auto* mics = data.getProperty ("mics", juce::var()).getArray())
        for (const auto& mic : *mics)
            library.mics.push_back (micFromVar (mic));

    const auto defaults = data.getProperty ("defaults", juce::var());
    library.defaultAlignmentMode = getString (defaults, "alignmentMode", "library");
    library.defaultBlendLaw = getString (defaults, "blendLaw", "smart");

    const auto importInfo = data.getProperty ("import", juce::var());
    library.import = ImportInfo { getString (importInfo, "tool"), getString (importInfo, "profile"),
                                  getString (importInfo, "date"), getString (importInfo, "outputMode") };

    if (library.id.isEmpty())
        return juce::Result::fail ("library.json: missing \"id\"");
    if (library.mics.empty() || static_cast<int> (library.mics.size()) > maxMics)
        return juce::Result::fail ("library.json: a library needs 1 to " + juce::String (maxMics) + " mics");

    return juce::Result::ok();
}

// --- sound -----------------------------------------------------------------------------------------------------------

juce::var toVar (const SoundDefinition& sound)
{
    auto v = makeObject();
    auto& o = obj (v);
    o.setProperty ("schema", sound.schema);
    o.setProperty ("id", sound.id);
    o.setProperty ("name", sound.name);
    o.setProperty ("category", sound.category);
    o.setProperty ("tags", toArray (sound.tags));
    o.setProperty ("mics", toArray (sound.mics));

    auto calibration = makeObject();
    for (const auto& micId : sound.mics)
        if (const auto it = sound.calibration.find (micId); it != sound.calibration.end())
            obj (calibration).setProperty (micId, calibrationToVar (it->second));
    o.setProperty ("calibration", calibration);

    o.setProperty ("interLayerStepDb", round (sound.interLayerStepDb, 2));
    o.setProperty ("asRecordedAvailable", sound.asRecordedAvailable);

    juce::Array<juce::var> layers;
    for (const auto& layer : sound.layers)
        layers.add (layerToVar (layer));
    o.setProperty ("layers", layers);

    auto recommended = makeObject();
    obj (recommended).setProperty ("chokeGroup", sound.recommendedChokeGroup);
    obj (recommended).setProperty ("polyphony", sound.recommendedPolyphony);
    o.setProperty ("recommended", recommended);

    juce::Array<juce::var> excluded;
    for (const auto& e : sound.excluded)
    {
        auto x = makeObject();
        obj (x).setProperty ("path", e.path);
        obj (x).setProperty ("check", e.check);
        obj (x).setProperty ("by", e.by);
        excluded.add (x);
    }
    o.setProperty ("excluded", excluded);

    o.setProperty ("overrides", sound.overrides.isObject() ? sound.overrides : makeObject());
    return v;
}

juce::Result fromVar (const juce::var& data, SoundDefinition& sound)
{
    if (auto result = checkSchema (data, "sound.json"); result.failed())
        return result;

    sound = {};
    sound.id = getString (data, "id");
    sound.name = getString (data, "name", sound.id);
    sound.category = getString (data, "category");
    sound.tags = stringArray (data.getProperty ("tags", juce::var()));
    sound.mics = stringArray (data.getProperty ("mics", juce::var()));

    if (const auto* calibration = data.getProperty ("calibration", juce::var()).getDynamicObject())
        for (const auto& property : calibration->getProperties())
            sound.calibration[property.name.toString()] = calibrationFromVar (property.value);

    sound.interLayerStepDb = static_cast<float> (getDouble (data, "interLayerStepDb", 0.0));
    sound.asRecordedAvailable = static_cast<bool> (data.getProperty ("asRecordedAvailable", true));

    bool anyExplicitRange = false;
    if (const auto* layers = data.getProperty ("layers", juce::var()).getArray())
        for (const auto& layer : *layers)
        {
            if (const auto* range = layer.getProperty ("velRange", juce::var()).getArray();
                range != nullptr && range->size() == 2)
                anyExplicitRange = true;
            sound.layers.push_back (layerFromVar (layer));
        }

    // VEL-03: fallback to equal velocity splits when no layer carries a velRange.
    if (! anyExplicitRange && sound.layers.size() > 1)
    {
        const auto n = static_cast<int> (sound.layers.size());
        for (int i = 0; i < n; ++i)
        {
            sound.layers[static_cast<size_t> (i)].velLo = 1 + (127 * i) / n;
            sound.layers[static_cast<size_t> (i)].velHi =
                i + 1 == n ? 127 : std::max (sound.layers[static_cast<size_t> (i)].velLo, (127 * (i + 1)) / n);
        }
    }

    const auto recommended = data.getProperty ("recommended", juce::var());
    sound.recommendedChokeGroup = juce::jlimit (0, 16, getInt (recommended, "chokeGroup", 0));
    sound.recommendedPolyphony = juce::jlimit (1, 32, getInt (recommended, "polyphony", 8));

    if (const auto* excluded = data.getProperty ("excluded", juce::var()).getArray())
        for (const auto& e : *excluded)
            sound.excluded.push_back (
                ExcludedFile { getString (e, "path"), getString (e, "check"), getString (e, "by", "auto") });

    const auto overrides = data.getProperty ("overrides", juce::var());
    sound.overrides = overrides.isObject() ? overrides : makeObject();

    if (sound.id.isEmpty())
        return juce::Result::fail ("sound.json: missing \"id\"");
    if (sound.layers.empty())
        return juce::Result::fail ("sound.json (" + sound.id + "): no velocity layers");
    if (static_cast<int> (sound.layers.size()) > maxLayers)
        return juce::Result::fail ("sound.json (" + sound.id + "): more than " + juce::String (maxLayers) + " layers");

    return juce::Result::ok();
}

// --- index -----------------------------------------------------------------------------------------------------------

juce::var toVar (const LibraryIndexData& index)
{
    auto v = makeObject();
    obj (v).setProperty ("schema", index.schema);
    obj (v).setProperty ("libraryId", index.libraryId);

    juce::Array<juce::var> sounds;
    for (const auto& entry : index.sounds)
    {
        auto e = makeObject();
        auto& o = obj (e);
        o.setProperty ("id", entry.id);
        o.setProperty ("name", entry.name);
        o.setProperty ("category", entry.category);
        o.setProperty ("tags", toArray (entry.tags));
        o.setProperty ("manifest", entry.manifestPath);
        o.setProperty ("layers", entry.numLayers);
        o.setProperty ("maxRoundRobins", entry.maxRoundRobins);
        o.setProperty ("mics", toArray (entry.mics));
        sounds.add (e);
    }
    obj (v).setProperty ("sounds", sounds);
    return v;
}

juce::Result fromVar (const juce::var& data, LibraryIndexData& index)
{
    if (auto result = checkSchema (data, "index.json"); result.failed())
        return result;

    index = {};
    index.libraryId = getString (data, "libraryId");

    if (const auto* sounds = data.getProperty ("sounds", juce::var()).getArray())
        for (const auto& s : *sounds)
        {
            IndexEntry entry;
            entry.id = getString (s, "id");
            entry.name = getString (s, "name", entry.id);
            entry.category = getString (s, "category");
            entry.tags = stringArray (s.getProperty ("tags", juce::var()));
            entry.manifestPath = getString (s, "manifest");
            entry.numLayers = getInt (s, "layers", 0);
            entry.maxRoundRobins = getInt (s, "maxRoundRobins", 0);
            entry.mics = stringArray (s.getProperty ("mics", juce::var()));
            if (entry.id.isNotEmpty() && entry.manifestPath.isNotEmpty())
                index.sounds.push_back (std::move (entry));
        }

    return juce::Result::ok();
}

// --- files -----------------------------------------------------------------------------------------------------------

juce::String toJsonText (const juce::var& data)
{
    const auto options =
        juce::JSON::FormatOptions {}.withSpacing (juce::JSON::Spacing::multiLine).withMaxDecimalPlaces (6);
    return juce::JSON::toString (data, options).replace ("\r\n", "\n") + "\n";
}

juce::Result writeJsonFile (const juce::File& file, const juce::var& data)
{
    if (file.getParentDirectory().createDirectory().failed())
        return juce::Result::fail ("Cannot create folder " + file.getParentDirectory().getFullPathName());

    // Atomic replace: write a temporary sibling, then move it over the target.
    juce::TemporaryFile temp (file);
    if (! temp.getFile().replaceWithText (toJsonText (data), false, false, "\n"))
        return juce::Result::fail ("Cannot write " + file.getFullPathName());
    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Cannot replace " + file.getFullPathName());
    return juce::Result::ok();
}

juce::Result readJsonFile (const juce::File& file, juce::var& data)
{
    if (! file.existsAsFile())
        return juce::Result::fail ("Missing file " + file.getFullPathName());

    constexpr juce::int64 maxManifestBytes = 64 * 1024 * 1024;
    if (file.getSize() > maxManifestBytes)
        return juce::Result::fail ("File too large to be a manifest: " + file.getFullPathName());

    if (auto result = juce::JSON::parse (file.loadFileAsString(), data); result.failed())
        return juce::Result::fail (file.getFileName() + ": " + result.getErrorMessage());

    return juce::Result::ok();
}

juce::StringArray applyOverrides (SoundDefinition& sound)
{
    juce::StringArray skipped;
    const auto overrides = sound.overrides;
    const auto* object = overrides.getDynamicObject();
    if (object == nullptr || object->getProperties().isEmpty())
        return skipped;

    auto tree = toVar (sound);
    for (const auto& property : object->getProperties())
    {
        const auto parts = juce::StringArray::fromTokens (property.name.toString(), "/", "");
        if (parts.isEmpty() || parts[0] == "id" || parts[0] == "schema" || parts[0] == "overrides" ||
            ! setAtPath (tree, parts, 0, property.value))
            skipped.add (property.name.toString());
    }

    SoundDefinition updated;
    if (fromVar (tree, updated).wasOk())
    {
        updated.overrides = overrides;
        sound = std::move (updated);
    }
    return skipped;
}
} // namespace drumblend::library::manifest
