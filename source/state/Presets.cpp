#include "state/Presets.h"

#include "BuildInfo.h"
#include "state/BlendCommands.h"
#include "state/Migration.h"
#include "state/Parameters.h"

namespace drumblend::state::presets
{
namespace
{
const juce::Identifier kitType { "DrumBlendKit" };
const juce::Identifier mixType { "DrumBlendMix" };
const juce::Identifier blendType { "DrumBlendBlend" };
const juce::Identifier parametersType { "Parameters" };
const juce::Identifier nameId { "name" };
const juce::Identifier padType { "Pad" };
const juce::Identifier micType { "Mic" };
const juce::Identifier masterType { "Master" };
const juce::Identifier weightType { "Weight" };
const juce::Identifier layerType { "Layer" };
const juce::Identifier valueId { "value" };
const juce::Identifier indexId { "index" };
const juce::Identifier micId { "mic" };

juce::File& testRoot()
{
    static juce::File root;
    return root;
}

juce::File root()
{
    if (testRoot() != juce::File())
        return testRoot();
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile (build::companyName)
        .getChildFile (build::productName)
        .getChildFile ("Presets");
}

void setParameter (juce::AudioProcessorValueTreeState& parameters, const juce::String& id, float value)
{
    if (auto* p = parameters.getParameter (id))
    {
        const auto normalised = p->convertTo0to1 (value);
        if (juce::exactlyEqual (p->getValue(), normalised))
            return;
        p->beginChangeGesture();
        p->setValueNotifyingHost (normalised);
        p->endChangeGesture();
    }
}

float getParameter (juce::AudioProcessorValueTreeState& parameters, const juce::String& id)
{
    auto* value = parameters.getRawParameterValue (id);
    return value != nullptr ? value->load() : 0.0f;
}

// Mic ID of a kit mic slot ("libraryId:micId" -> "micId").
juce::String micOfSlot (const juce::ValueTree& kit, int slot)
{
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
        if (static_cast<int> (s.getProperty (kitIds::index)) == slot)
            return s.getProperty (kitIds::key).toString().fromFirstOccurrenceOf (":", false, false);
    return {};
}

int slotOfMic (const juce::ValueTree& kit, const juce::String& mic)
{
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
        if (s.getProperty (kitIds::key).toString().fromFirstOccurrenceOf (":", false, false) == mic)
            return static_cast<int> (s.getProperty (kitIds::index));
    return -1;
}

// Weights by mic ID for the slots in `slots` (the mics the pad's sound uses).
juce::ValueTree weightsNode (const juce::Identifier& type, const std::array<float, 8>& raw, const juce::ValueTree& kit,
                             const std::vector<KitManager::PadMic>& mics)
{
    juce::ValueTree node { type };
    for (const auto& mic : mics)
        if (juce::isPositiveAndBelow (mic.slot, 8))
        {
            juce::ValueTree w { weightType };
            w.setProperty (micId, micOfSlot (kit, mic.slot), nullptr);
            w.setProperty (valueId, raw[static_cast<size_t> (mic.slot)], nullptr);
            node.appendChild (w, nullptr);
        }
    return node;
}

// Weights from a node onto the pad's mics; nullopt when none of the node's mics is on the pad.
std::optional<std::array<float, 8>> weightsFrom (const juce::ValueTree& node, const juce::ValueTree& kit,
                                                 const std::vector<KitManager::PadMic>& mics)
{
    std::array<float, 8> raw {};
    bool any = false;
    for (const auto& w : node)
        if (w.hasType (weightType))
        {
            const auto slot = slotOfMic (kit, w.getProperty (micId).toString());
            const auto onPad =
                std::any_of (mics.begin(), mics.end(), [slot] (const KitManager::PadMic& m) { return m.slot == slot; });
            if (juce::isPositiveAndBelow (slot, 8) && onPad)
            {
                raw[static_cast<size_t> (slot)] =
                    juce::jlimit (0.0f, 1.0f, static_cast<float> (w.getProperty (valueId)));
                any = true;
            }
        }
    return any ? std::optional<std::array<float, 8>> (raw) : std::nullopt;
}

juce::ValueTree withHeader (juce::ValueTree preset, const juce::String& name)
{
    preset.setProperty (migration::schemaVersion, migration::currentSchema, nullptr);
    preset.setProperty (nameId, name, nullptr);
    preset.setProperty ("pluginVersion", juce::String (build::versionFull), nullptr);
    return preset;
}

struct StarterPad
{
    const char* name;
    int note, altNote; // altNote 0 = none
    int choke;
};
} // namespace

juce::String extension (Kind kind)
{
    switch (kind)
    {
        case Kind::kit:
            return ".dbkit";
        case Kind::mix:
            return ".dbmix";
        case Kind::blend:
            return ".dbblend";
    }
    return {};
}

juce::File folder (Kind kind)
{
    const auto sub = kind == Kind::kit ? "Kits" : (kind == Kind::mix ? "Mixes" : "Blends");
    auto f = root().getChildFile (sub);
    f.createDirectory();
    return f;
}

void useRootForTesting (const juce::File& rootFolder)
{
    testRoot() = rootFolder;
}

juce::Array<juce::File> list (Kind kind)
{
    auto files = folder (kind).findChildFiles (juce::File::findFiles, true, "*" + extension (kind));
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
               { return a.getFullPathName().compareNatural (b.getFullPathName()) < 0; });
    return files;
}

juce::Result save (const juce::ValueTree& preset, const juce::File& file)
{
    const auto xml = preset.createXml();
    if (xml == nullptr)
        return juce::Result::fail ("Nothing to save");
    file.getParentDirectory().createDirectory();
    if (! file.replaceWithText (xml->toString())) // temporary file + rename (atomic)
        return juce::Result::fail ("Cannot write " + file.getFullPathName());
    return juce::Result::ok();
}

juce::ValueTree load (const juce::File& file, juce::String& error)
{
    const auto xml = juce::parseXML (file);
    if (xml == nullptr)
    {
        error = "Not a preset: " + file.getFileName();
        return {};
    }
    const auto tree = juce::ValueTree::fromXml (*xml);
    if (! (tree.hasType (kitType) || tree.hasType (mixType) || tree.hasType (blendType)))
    {
        error = "Not a preset: " + file.getFileName();
        return {};
    }
    auto upgraded = migration::upgrade (tree);
    if (nameOf (upgraded).isEmpty())
        upgraded.setProperty (nameId, file.getFileNameWithoutExtension(), nullptr);
    return upgraded;
}

juce::String nameOf (const juce::ValueTree& preset)
{
    return preset.getProperty (nameId).toString();
}

// ---------------------------------------------------------------------------------------------------------------------
juce::ValueTree makeKit (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit,
                         const juce::String& name)
{
    auto preset = withHeader (juce::ValueTree { kitType }, name);
    preset.appendChild (parameters.copyState(), nullptr);
    auto kitTree = kit.getState();
    preset.appendChild (kitTree, nullptr);
    return preset;
}

juce::Result applyKit (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, const juce::ValueTree& preset)
{
    if (! preset.hasType (kitType))
        return juce::Result::fail ("Not a kit preset");
    const auto saved = preset.getChildWithName (parametersType);
    for (auto* p : parameters.processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto node = saved.getChildWithProperty ("id", ranged->getParameterID());
            const auto value = node.isValid() ? static_cast<float> (node.getProperty (valueId))
                                              : ranged->convertFrom0to1 (ranged->getDefaultValue());
            setParameter (parameters, ranged->getParameterID(), value);
        }
    const auto kitTree = preset.getChildWithName (kitIds::kit);
    kit.setState (kitTree.isValid() ? kitTree : KitManager::makeDefaultKitTree(), true);
    return juce::Result::ok();
}

// ---------------------------------------------------------------------------------------------------------------------
juce::ValueTree makeMix (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit,
                         const juce::String& name)
{
    auto preset = withHeader (juce::ValueTree { mixType }, name);
    const auto kitTree = kit.getState();
    for (int p = 0; p < engine::numPads; ++p)
    {
        juce::ValueTree pad { padType };
        pad.setProperty (indexId, p, nullptr);
        for (const auto* parameter :
             { params::pad::level, params::pad::pan, params::pad::width, params::pad::mute, params::pad::solo })
            pad.setProperty (parameter, getParameter (parameters, params::padId (p, parameter)), nullptr);
        for (const auto* property : { &kitIds::blendMode, &kitIds::blendLaw, &kitIds::output, &kitIds::polarity })
            pad.setProperty (*property, kit.getPadProperty (p, *property), nullptr);
        auto weights = weightsNode (weightType, blend::getPadWeights (parameters, p), kitTree, kit.getPadMics (p));
        for (int i = 0; i < weights.getNumChildren(); ++i)
            pad.appendChild (weights.getChild (i).createCopy(), nullptr);
        preset.appendChild (pad, nullptr);
    }
    for (int s = 0; s < params::maxMicSlots; ++s)
        if (const auto mic = micOfSlot (kitTree, s); mic.isNotEmpty())
        {
            juce::ValueTree node { micType };
            node.setProperty (micId, mic, nullptr);
            for (const auto* parameter : { params::mic::level, params::mic::mute, params::mic::solo })
                node.setProperty (parameter, getParameter (parameters, params::micId (s, parameter)), nullptr);
            preset.appendChild (node, nullptr);
        }
    juce::ValueTree master { masterType };
    master.setProperty (valueId, getParameter (parameters, params::masterLevel), nullptr);
    preset.appendChild (master, nullptr);
    return preset;
}

juce::Result applyMix (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, const juce::ValueTree& preset)
{
    if (! preset.hasType (mixType))
        return juce::Result::fail ("Not a mix preset");
    const auto kitTree = kit.getState();
    for (const auto& node : preset)
    {
        if (node.hasType (padType))
        {
            const auto p = static_cast<int> (node.getProperty (indexId, -1));
            if (! juce::isPositiveAndBelow (p, engine::numPads))
                continue;
            for (const auto* parameter :
                 { params::pad::level, params::pad::pan, params::pad::width, params::pad::mute, params::pad::solo })
                if (node.hasProperty (parameter))
                    setParameter (parameters, params::padId (p, parameter),
                                  static_cast<float> (node.getProperty (parameter)));
            for (const auto* property : { &kitIds::blendMode, &kitIds::blendLaw, &kitIds::output, &kitIds::polarity })
                if (node.hasProperty (*property))
                    kit.setPadProperty (p, *property, node.getProperty (*property));
            if (const auto raw = weightsFrom (node, kitTree, kit.getPadMics (p)))
                blend::setPadWeights (parameters, p, *raw);
        }
        else if (node.hasType (micType))
        {
            const auto slot = slotOfMic (kitTree, node.getProperty (micId).toString());
            if (juce::isPositiveAndBelow (slot, params::maxMicSlots))
                for (const auto* parameter : { params::mic::level, params::mic::mute, params::mic::solo })
                    if (node.hasProperty (parameter))
                        setParameter (parameters, params::micId (slot, parameter),
                                      static_cast<float> (node.getProperty (parameter)));
        }
        else if (node.hasType (masterType))
            setParameter (parameters, params::masterLevel, static_cast<float> (node.getProperty (valueId)));
    }
    return juce::Result::ok();
}

// ---------------------------------------------------------------------------------------------------------------------
juce::ValueTree makeBlend (juce::AudioProcessorValueTreeState& parameters, const KitManager& kit, int pad,
                           const juce::String& name)
{
    auto preset = withHeader (juce::ValueTree { blendType }, name);
    const auto kitTree = kit.getState();
    const auto mics = kit.getPadMics (pad);
    preset.setProperty (kitIds::blendMode, kit.getPadProperty (pad, kitIds::blendMode), nullptr);
    preset.setProperty (kitIds::blendLaw, kit.getPadProperty (pad, kitIds::blendLaw), nullptr);
    auto weights = weightsNode (weightType, blend::getPadWeights (parameters, pad), kitTree, mics);
    for (int i = 0; i < weights.getNumChildren(); ++i)
        preset.appendChild (weights.getChild (i).createCopy(), nullptr);
    for (int l = 0; l < kit.getPadNumLayers (pad); ++l)
        if (const auto raw = kit.getLayerBlend (pad, l))
        {
            auto layer = weightsNode (layerType, *raw, kitTree, mics);
            layer.setProperty (indexId, l, nullptr);
            preset.appendChild (layer, nullptr);
        }
    return preset;
}

juce::Result applyBlend (juce::AudioProcessorValueTreeState& parameters, KitManager& kit, int pad,
                         const juce::ValueTree& preset)
{
    if (! preset.hasType (blendType))
        return juce::Result::fail ("Not a blend preset");
    const auto kitTree = kit.getState();
    const auto mics = kit.getPadMics (pad);
    const auto raw = weightsFrom (preset, kitTree, mics);
    if (! raw.has_value())
        return juce::Result::fail ("None of this blend's mics is on the pad");
    kit.setPadProperty (pad, kitIds::blendMode, preset.getProperty (kitIds::blendMode, "linked"));
    kit.setPadProperty (pad, kitIds::blendLaw, preset.getProperty (kitIds::blendLaw, "library"));
    blend::setPadWeights (parameters, pad, *raw);
    for (int l = 0; l < kit.getPadNumLayers (pad); ++l)
        kit.setLayerBlend (pad, l, std::nullopt);
    for (const auto& node : preset)
        if (node.hasType (layerType))
        {
            const auto l = static_cast<int> (node.getProperty (indexId, -1));
            if (juce::isPositiveAndBelow (l, kit.getPadNumLayers (pad)))
                if (const auto layerRaw = weightsFrom (node, kitTree, mics))
                    kit.setLayerBlend (pad, l, *layerRaw);
        }
    return juce::Result::ok();
}

// ---------------------------------------------------------------------------------------------------------------------
juce::StringArray starterKitNames()
{
    return { "Empty", "Chromatic 16", "GM Kit" };
}

juce::ValueTree makeStarterKit (int index)
{
    auto kitTree = KitManager::makeDefaultKitTree();
    if (index == 1)
        for (int p = 0; p < engine::numPads; ++p)
            kitTree.getChild (p + 1).setProperty (kitIds::padName, "Pad " + juce::String (p + 1), nullptr);
    if (index == 2)
    {
        // Appendix B: GM drum map; hi-hats share choke group 1.
        const StarterPad pads[] { { "Kick", 36, 0, 0 },      { "Snare", 38, 40, 0 },    { "Rim", 37, 0, 0 },
                                  { "Clap", 39, 0, 0 },      { "HH Closed", 42, 0, 1 }, { "HH Pedal", 44, 0, 1 },
                                  { "HH Open", 46, 0, 1 },   { "Tom Low", 41, 43, 0 },  { "Tom Mid", 45, 47, 0 },
                                  { "Tom High", 48, 50, 0 }, { "Crash 1", 49, 0, 0 },   { "Ride", 51, 0, 0 },
                                  { "Ride Bell", 53, 0, 0 }, { "Crash 2", 57, 0, 0 },   { "China", 52, 0, 0 },
                                  { "Splash", 55, 0, 0 } };
        for (int p = 0; p < engine::numPads; ++p)
        {
            const auto& def = pads[static_cast<size_t> (p)];
            auto pad = kitTree.getChild (p + 1);
            pad.setProperty (kitIds::padName, def.name, nullptr);
            pad.setProperty (kitIds::notes,
                             juce::String (def.note) +
                                 (def.altNote > 0 ? " " + juce::String (def.altNote) : juce::String()),
                             nullptr);
            pad.setProperty (kitIds::chokeGroup, def.choke, nullptr);
        }
    }
    auto preset = withHeader (juce::ValueTree { kitType }, starterKitNames()[index]);
    preset.appendChild (kitTree, nullptr); // no parameters: everything at its default
    return preset;
}

juce::StringArray categoryKeywords (const juce::String& padName)
{
    const auto n = padName.toLowerCase();
    if (n.contains ("kick") || n.contains ("bass drum"))
        return { "kick", "bd" };
    if (n.contains ("snare"))
        return { "snare", "sd" };
    if (n.contains ("rim") || n.contains ("stick"))
        return { "rim", "stick", "xstick" };
    if (n.contains ("clap"))
        return { "clap" };
    if (n.contains ("hh") || n.contains ("hat"))
        return { "hat", "hh", "hihat" };
    if (n.contains ("tom"))
        return { "tom" };
    if (n.contains ("ride"))
        return { "ride" };
    if (n.contains ("crash"))
        return { "crash" };
    if (n.contains ("china"))
        return { "china" };
    if (n.contains ("splash"))
        return { "splash" };
    if (n.contains ("perc") || n.contains ("cowbell") || n.contains ("tamb"))
        return { "perc", "cowbell", "tamb" };
    return {};
}

int autoFill (KitManager& kit, const LibraryInfo& library)
{
    auto sounds = library.index.sounds;
    std::sort (sounds.begin(), sounds.end(), [] (const library::IndexEntry& a, const library::IndexEntry& b)
               { return a.name.compareNatural (b.name) < 0; });
    juce::StringArray used;
    for (int p = 0; p < engine::numPads; ++p)
        used.add (kit.getPadProperty (p, kitIds::soundId).toString());

    auto matches = [] (const library::IndexEntry& e, const juce::StringArray& keywords)
    {
        const auto category = e.category.toLowerCase();
        for (const auto& k : keywords)
            if (category.contains (k))
                return true;
        return false;
    };

    std::vector<std::pair<int, juce::String>> assignments;
    for (int p = 0; p < engine::numPads; ++p)
    {
        if (kit.getPadProperty (p, kitIds::soundId).toString().isNotEmpty())
            continue;
        const auto keywords = categoryKeywords (kit.getPadProperty (p, kitIds::padName).toString());
        if (keywords.isEmpty())
            continue;
        const library::IndexEntry* choice = nullptr;
        for (const auto& e : sounds) // unused sounds first, then any
            if (matches (e, keywords) && ! used.contains (e.id))
            {
                choice = &e;
                break;
            }
        if (choice == nullptr)
            for (const auto& e : sounds)
                if (matches (e, keywords))
                {
                    choice = &e;
                    break;
                }
        if (choice != nullptr)
        {
            used.add (choice->id);
            assignments.emplace_back (p, choice->id);
        }
    }
    return kit.assignSounds (library.root, assignments);
}
} // namespace drumblend::state::presets
