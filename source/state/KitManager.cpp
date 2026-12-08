#include "state/KitManager.h"

#include "engine/Mixer.h"

#include "import/SourceScanner.h"
#include "library/ManifestJson.h"

#include <cmath>

namespace drumblend::state
{
namespace
{
juce::String micKey (const juce::String& libraryId, const juce::String& micId)
{
    return libraryId + ":" + micId;
}

juce::ValueTree makeDefaultPad (int index)
{
    using namespace kitIds;
    juce::ValueTree p { kitIds::pad };
    p.setProperty (kitIds::index, index, nullptr);
    p.setProperty (notes, juce::String (36 + index), nullptr); // chromatic 36-51 (Appendix B)
    p.setProperty (midiChannel, 0, nullptr);
    p.setProperty (chokeGroup, 0, nullptr);
    p.setProperty (selfChoke, false, nullptr);
    p.setProperty (chokeMs, 20.0, nullptr);
    p.setProperty (polyphony, 8, nullptr);
    p.setProperty (trigger, "oneShot", nullptr);
    p.setProperty (roundRobin, "cycle", nullptr);
    p.setProperty (alignment, "library", nullptr);
    p.setProperty (curve, 0.0, nullptr);
    p.setProperty (fixedVelocity, 0, nullptr);
    p.setProperty (intraLayerDb, -1.0, nullptr);
    p.setProperty (extraRangeDb, 0.0, nullptr);
    p.setProperty (lockedLayer, -1, nullptr);
    p.setProperty (holdMs, 0.0, nullptr);
    p.setProperty (releaseMs, 200.0, nullptr);
    p.setProperty (blendMode, "linked", nullptr);
    p.setProperty (blendLaw, "library", nullptr);
    p.setProperty (polarity, false, nullptr);
    p.setProperty (tightTiming, false, nullptr);
    p.setProperty (preRollMs, 1.0, nullptr);
    p.setProperty (crossfade, 0, nullptr);
    p.setProperty (output, 0, nullptr);
    p.setProperty (velMin, 1, nullptr);
    p.setProperty (velMax, 127, nullptr);
    return p;
}

juce::ValueTree makeDefaultKit()
{
    juce::ValueTree kit { kitIds::kit };
    kit.setProperty (kitIds::seed, 1, nullptr);
    kit.setProperty (kitIds::resetRoundRobinOnPlay, true, nullptr);
    kit.appendChild (juce::ValueTree { kitIds::micSlots }, nullptr);
    for (int p = 0; p < engine::numPads; ++p)
        kit.appendChild (makeDefaultPad (p), nullptr);
    kit.appendChild (juce::ValueTree { kitIds::midiLearn }, nullptr);
    return kit;
}

juce::String soundKey (const juce::ValueTree& pad)
{
    return pad.getProperty (kitIds::libraryRoot).toString() + "|" + pad.getProperty (kitIds::libraryId).toString() +
           "|" + pad.getProperty (kitIds::soundId).toString();
}

// LIB-18: SHA-256 of the reference mic's file of the loudest layer, RR 1 (from the sound manifest; no audio read).
juce::String fingerprintOf (const library::SoundDefinition& sound, const juce::String& referenceMic)
{
    const library::LayerDefinition* loudest = nullptr;
    for (const auto& layer : sound.layers)
        if (! layer.rr.empty() && (loudest == nullptr || layer.velHi > loudest->velHi))
            loudest = &layer;
    if (loudest == nullptr)
        return {};
    const auto& hit = loudest->rr.front();
    auto mic = hit.files.find (referenceMic);
    if (mic == hit.files.end())
        mic = hit.files.begin();
    if (mic == hit.files.end())
        return {};
    const auto fp = hit.fingerprints.find (mic->second);
    return fp != hit.fingerprints.end() ? fp->second.sha256 : juce::String();
}

// Copies the source's properties over the destination's (keeping defaults the source lacks) and replaces children.
void mergeInto (juce::ValueTree destination, const juce::ValueTree& source)
{
    for (int i = 0; i < source.getNumProperties(); ++i)
    {
        const auto name = source.getPropertyName (i);
        destination.setProperty (name, source.getProperty (name), nullptr);
    }
    destination.removeAllChildren (nullptr);
    for (const auto& child : source)
        destination.appendChild (child.createCopy(), nullptr);
}

juce::String weightsToString (const std::array<float, 8>& raw)
{
    juce::StringArray parts;
    for (const auto w : raw)
        parts.add (juce::String (w, 6));
    return parts.joinIntoString (" ");
}

std::array<float, 8> weightsFromString (const juce::String& text)
{
    std::array<float, 8> raw {};
    const auto parts = juce::StringArray::fromTokens (text, " ", "");
    for (int i = 0; i < std::min (parts.size(), 8); ++i)
        raw[static_cast<size_t> (i)] = juce::jlimit (0.0f, 1.0f, parts[i].getFloatValue());
    return raw;
}

// "lo-hi lo-hi ..." -> zones; anything malformed or of the wrong length = none (library ranges).
std::vector<std::pair<int, int>> zonesFromString (const juce::String& text, size_t numLayers)
{
    std::vector<std::pair<int, int>> zones;
    for (const auto& part : juce::StringArray::fromTokens (text, " ", ""))
    {
        const auto lo = part.upToFirstOccurrenceOf ("-", false, false).getIntValue();
        const auto hi = part.fromFirstOccurrenceOf ("-", false, false).getIntValue();
        if (lo < 1 || hi > 127 || hi < lo)
            return {};
        zones.emplace_back (lo, hi);
    }
    return zones.size() == numLayers ? zones : std::vector<std::pair<int, int>> {};
}

std::vector<bool> enabledFromString (const juce::String& disabled, size_t numLayers)
{
    std::vector<bool> enabled (numLayers, true);
    for (const auto& part : juce::StringArray::fromTokens (disabled, " ", ""))
        if (const auto l = part.getIntValue(); juce::isPositiveAndBelow (l, static_cast<int> (numLayers)))
            enabled[static_cast<size_t> (l)] = false;
    if (std::none_of (enabled.begin(), enabled.end(), [] (bool e) { return e; }))
        std::fill (enabled.begin(), enabled.end(), true); // never all disabled
    return enabled;
}

// Largest custom alignment: the room-mic search range of the import (D-0009). See DECISIONS D-0026.
constexpr double maxCustomAlignMs = 20.0;

template <typename Enum>
Enum enumFrom (const juce::var& value, std::initializer_list<std::pair<const char*, Enum>> options, Enum fallback)
{
    for (const auto& [text, e] : options)
        if (value.toString() == text)
            return e;
    return fallback;
}
} // namespace

KitManager::KitManager (engine::SnapshotStore& snapshotStore)
    : store (snapshotStore)
    , kit (makeDefaultKit())
{
    publishSnapshot();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimerHz (4); // ENG-30 reclaimer
}

KitManager::~KitManager()
{
    stopTimer();
    loader.removeAllJobs (true, 10000);
}

juce::ValueTree KitManager::getState() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return kit.createCopy();
}

void KitManager::resetToDefault()
{
    setState (makeDefaultKit());
}

juce::ValueTree KitManager::makeDefaultKitTree()
{
    return makeDefaultKit();
}

void KitManager::setState (const juce::ValueTree& newKit, bool isNewKit)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (! newKit.hasType (kitIds::kit))
        return;

    // Start from defaults so missing properties (older states) get sensible values.
    auto merged = makeDefaultKit();
    for (int i = 0; i < newKit.getNumProperties(); ++i)
        merged.setProperty (newKit.getPropertyName (i), newKit.getProperty (newKit.getPropertyName (i)), nullptr);
    if (const auto slots = newKit.getChildWithName (kitIds::micSlots); slots.isValid())
        merged.getChildWithName (kitIds::micSlots).copyPropertiesAndChildrenFrom (slots, nullptr);
    for (const auto& p : newKit)
        if (p.hasType (kitIds::pad))
        {
            const auto index = static_cast<int> (p.getProperty (kitIds::index, -1));
            if (juce::isPositiveAndBelow (index, engine::numPads))
                mergeInto (merged.getChild (index + 1), p);
        }
    if (const auto learn = newKit.getChildWithName (kitIds::midiLearn); learn.isValid())
        merged.getChildWithName (kitIds::midiLearn).copyPropertiesAndChildrenFrom (learn, nullptr);

    const auto previous = kit;
    kit = merged;
    kit.setProperty (kitIds::resetRoundRobinOnPlay, resetRoundRobinSetting.load(), nullptr);
    if (isNewKit)
    {
        ++loadGeneration; // VEL-11: a kit load resets round robins
        resolveMessage = {};
        resolvedCounts.clear();
    }
    for (int p = 0; p < engine::numPads; ++p)
    {
        // Only pads whose sound changed (or that are missing) load again; the others keep their audio.
        const auto i = static_cast<size_t> (p);
        const auto before = previous.getChild (p + 1);
        const auto sameSound = soundKey (before) == soundKey (padTree (p));
        if (sameSound) // a restored snapshot may lack the portable reference the loader filled in (LIB-18)
            for (const auto* id : { &kitIds::libraryName, &kitIds::fingerprint })
                if (! padTree (p).hasProperty (*id) && before.hasProperty (*id))
                    padTree (p).setProperty (*id, before.getProperty (*id), nullptr);
        const auto state = status[i].state;
        if (sameSound && (state == PadState::ready || state == PadState::loading || state == PadState::empty))
            continue;
        loaded[i] = nullptr;
        status[i] = {};
        covarianceCache[i] = {};
        startLoading (p);
    }
    publishSnapshot();
}

juce::ValueTree KitManager::padTree (int pad) const
{
    return kit.getChild (pad + 1); // child 0 = MicSlots
}

const LibraryInfo* KitManager::cachedLibrary (const juce::File& root)
{
    const auto key = root.getFullPathName();
    if (const auto it = libraries.find (key); it != libraries.end())
        return &it->second;

    LibraryInfo info;
    if (openLibrary (root, info).failed())
        return nullptr;
    return &(libraries[key] = std::move (info));
}

juce::Result KitManager::openLibrary (const juce::File& root, LibraryInfo& info)
{
    info.root = root;
    if (auto result = library::manifest::readFile (root.getChildFile ("library.json"), info.definition);
        result.failed())
        return result;
    return library::manifest::readFile (root.getChildFile ("index.json"), info.index);
}

int KitManager::slotFor (const juce::String& key) const
{
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
        if (s.getProperty (kitIds::key).toString() == key)
            return static_cast<int> (s.getProperty (kitIds::index));
    return -1;
}

juce::Result KitManager::assignMicSlots (const library::LibraryDefinition& libraryDefinition,
                                         const juce::StringArray& mics)
{
    auto slots = kit.getChildWithName (kitIds::micSlots);
    for (const auto& micId : mics)
    {
        const auto key = micKey (libraryDefinition.id, micId);
        if (slotFor (key) >= 0)
            continue;

        std::array<bool, 8> used {};
        for (const auto& s : slots)
            used[static_cast<size_t> (std::clamp (static_cast<int> (s.getProperty (kitIds::index)), 0, 7))] = true;
        const auto freeSlot = std::find (used.begin(), used.end(), false);
        if (freeSlot == used.end())
            return juce::Result::fail ("All 8 mic slots of this kit are in use; this sound would need a 9th (LIB-14)");

        const auto* mic = libraryDefinition.findMic (micId);
        juce::ValueTree s { kitIds::slot };
        s.setProperty (kitIds::index, static_cast<int> (freeSlot - used.begin()), nullptr);
        s.setProperty (kitIds::key, key, nullptr);
        s.setProperty (kitIds::name, mic != nullptr ? mic->name : micId, nullptr);
        s.setProperty (kitIds::shortName, mic != nullptr ? mic->shortName : micId.substring (0, 3).toUpperCase(),
                       nullptr);
        if (mic != nullptr && ! mic->colour.isTransparent())
            s.setProperty (kitIds::colour, mic->colour.toString(), nullptr);
        s.setProperty (kitIds::channels, mic != nullptr ? mic->channels : 1, nullptr);
        slots.appendChild (s, nullptr);
    }
    return juce::Result::ok();
}

juce::Result KitManager::assignSound (int pad, const juce::File& libraryRoot, const juce::String& soundId)
{
    if (! juce::isPositiveAndBelow (pad, engine::numPads))
        return juce::Result::fail ("No such pad");

    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto* info = cachedLibrary (libraryRoot);
    if (info == nullptr)
        return juce::Result::fail ("Not a DrumBlend library: " + libraryRoot.getFullPathName());

    const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                     [&] (const library::IndexEntry& e) { return e.id == soundId; });
    if (entry == info->index.sounds.end())
        return juce::Result::fail ("Sound " + soundId + " is not in this library");

    if (auto slots = assignMicSlots (info->definition, entry->mics); slots.failed())
        return slots;

    auto p = padTree (pad);
    if (p.getProperty (kitIds::soundId).toString() != soundId ||
        p.getProperty (kitIds::libraryId).toString() != info->definition.id)
        p.removeAllChildren (nullptr); // mic and layer settings belong to the previous sound
    p.setProperty (kitIds::libraryRoot, libraryRoot.getFullPathName(), nullptr);
    p.setProperty (kitIds::libraryId, info->definition.id, nullptr);
    p.setProperty (kitIds::soundId, soundId, nullptr);
    p.setProperty (kitIds::soundName, entry->name, nullptr);

    startLoading (pad);
    publishSnapshot();
    userEdit();
    return juce::Result::ok();
}

void KitManager::clearPad (int pad)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    auto p = padTree (pad);
    for (const auto* id : { &kitIds::libraryRoot, &kitIds::libraryId, &kitIds::soundId, &kitIds::soundName })
        p.removeProperty (*id, nullptr);
    p.removeAllChildren (nullptr);
    loaded[static_cast<size_t> (pad)] = nullptr;
    status[static_cast<size_t> (pad)] = {};
    ++loadTicket[static_cast<size_t> (pad)];
    publishSnapshot();
    userEdit();
}

void KitManager::startLoading (int pad)
{
    const auto p = padTree (pad);
    const auto soundId = p.getProperty (kitIds::soundId).toString();
    const auto ticket = ++loadTicket[static_cast<size_t> (pad)];
    loaded[static_cast<size_t> (pad)] = nullptr;
    if (soundId.isEmpty())
    {
        status[static_cast<size_t> (pad)] = {};
        return;
    }

    status[static_cast<size_t> (pad)] = { PadState::loading, p.getProperty (kitIds::soundName).toString(), {} };
    const juce::File storedRoot (p.getProperty (kitIds::libraryRoot).toString());
    const auto libraryId = p.getProperty (kitIds::libraryId).toString();
    const auto libraryName = p.getProperty (kitIds::libraryName).toString();
    const auto storedFingerprint = p.getProperty (kitIds::fingerprint).toString();

    beginJob();
    loader.addJob (
        [this, pad, ticket, storedRoot, soundId, libraryId, libraryName, storedFingerprint]
        {
            engine::SoundData::Ptr sound;
            juce::Result result = juce::Result::ok();
            library::LibraryDefinition libraryDefinition;
            library::SoundDefinition definition;
            auto root = storedRoot;
            {
                std::lock_guard<std::recursive_mutex> guard (lock);
                // LIB-18: the stored folder, else the same library ID, name + sound ID, or fingerprint elsewhere.
                const auto resolved = resolveSound (storedRoot, libraryId, libraryName, soundId, storedFingerprint);
                if (resolved.has_value() && loadTicket[static_cast<size_t> (pad)] == ticket &&
                    (resolved->root != storedRoot || resolved->libraryId != libraryId || resolved->soundId != soundId))
                {
                    auto tree = padTree (pad);
                    tree.setProperty (kitIds::libraryRoot, resolved->root.getFullPathName(), nullptr);
                    tree.setProperty (kitIds::libraryId, resolved->libraryId, nullptr);
                    tree.setProperty (kitIds::soundId, resolved->soundId, nullptr);
                    if (resolved->libraryId != libraryId)
                    {
                        remapMicSlots (libraryId, resolved->libraryId);
                        const auto* info = cachedLibrary (resolved->root);
                        const auto name = info != nullptr ? info->definition.name : resolved->libraryId;
                        resolvedCounts[name]++;
                        juce::StringArray parts;
                        for (const auto& [n, count] : resolvedCounts)
                            parts.add (juce::String (count) + (count == 1 ? " pad was" : " pads were") +
                                       " matched to library '" + n + "'");
                        resolveMessage = parts.joinIntoString ("; ");
                    }
                }
                if (resolved.has_value())
                    root = resolved->root;
                const auto* info = resolved.has_value() ? cachedLibrary (root) : nullptr;
                if (info == nullptr)
                    result = juce::Result::fail ("Library not found: " + storedRoot.getFullPathName());
                else
                {
                    const auto resolvedId = resolved->soundId; // may differ from the stored ID (LIB-18)
                    libraryDefinition = info->definition;
                    const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                                     [&] (const library::IndexEntry& e) { return e.id == resolvedId; });
                    if (entry == info->index.sounds.end())
                        result = juce::Result::fail ("Sound " + resolvedId + " not found");
                    else
                        result = library::manifest::readFile (root.getChildFile (entry->manifestPath), definition);
                }
            }

            if (result.wasOk())
            {
                juce::AudioFormatManager formats;
                importer::registerImportFormats (formats);
                result = engine::loadSound (root, libraryDefinition, definition, formats, sound);
            }

            {
                std::lock_guard<std::recursive_mutex> guard (lock);
                if (loadTicket[static_cast<size_t> (pad)] == ticket) // still the sound this pad wants
                {
                    auto& s = status[static_cast<size_t> (pad)];
                    if (result.wasOk())
                    {
                        loaded[static_cast<size_t> (pad)] = sound;
                        s.state = PadState::ready;
                        s.message = {};
                        // Portable reference (LIB-18), kept up to date for the next session.
                        auto tree = padTree (pad);
                        tree.setProperty (kitIds::libraryName, libraryDefinition.name, nullptr);
                        if (const auto fp = fingerprintOf (definition, libraryDefinition.referenceMic); fp.isNotEmpty())
                            tree.setProperty (kitIds::fingerprint, fp, nullptr);
                        // The library's recommendations become the pad's defaults when the pad has none yet.
                        if (sound->recommendedChokeGroup > 0 &&
                            static_cast<int> (padTree (pad).getProperty (kitIds::chokeGroup)) == 0)
                            padTree (pad).setProperty (kitIds::chokeGroup, sound->recommendedChokeGroup, nullptr);
                    }
                    else
                    {
                        s.state =
                            root.getChildFile ("library.json").existsAsFile() ? PadState::error : PadState::missing;
                        s.message = result.getErrorMessage();
                    }
                    publishSnapshot();
                }
            }

            endJob();
        });
}

void KitManager::beginJob()
{
    if (pendingLoads.fetch_add (1) == 0)
        idle.reset();
}

void KitManager::endJob()
{
    if (pendingLoads.fetch_sub (1) == 1)
        idle.signal();
}

void KitManager::publishSnapshot()
{
    ++changeCount;
    engine::KitSnapshot::Ptr snapshot (new engine::KitSnapshot());
    snapshot->seed = static_cast<std::uint32_t> (static_cast<int> (kit.getProperty (kitIds::seed, 1))) * 2654435761u +
                     loadGeneration;
    snapshot->resetRoundRobinOnPlay = static_cast<bool> (kit.getProperty (kitIds::resetRoundRobinOnPlay, true));

    double longest = 0.0;
    for (int p = 0; p < engine::numPads; ++p)
    {
        const auto tree = padTree (p);
        auto& config = snapshot->pads[static_cast<size_t> (p)];

        const auto noteList = juce::StringArray::fromTokens (tree.getProperty (kitIds::notes).toString(), ", ", "");
        for (int n = 0; n < std::min (noteList.size(), engine::maxNotesPerPad); ++n)
            config.notes[static_cast<size_t> (n)] = juce::jlimit (-1, 127, noteList[n].getIntValue());

        config.midiChannel = juce::jlimit (0, 16, static_cast<int> (tree.getProperty (kitIds::midiChannel, 0)));
        config.chokeGroup = juce::jlimit (0, 16, static_cast<int> (tree.getProperty (kitIds::chokeGroup, 0)));
        config.selfChoke = static_cast<bool> (tree.getProperty (kitIds::selfChoke, false));
        config.chokeMs = juce::jlimit (1.0f, 500.0f, static_cast<float> (tree.getProperty (kitIds::chokeMs, 20.0)));
        config.polyphony = juce::jlimit (1, 32, static_cast<int> (tree.getProperty (kitIds::polyphony, 8)));
        config.trigger =
            enumFrom (tree.getProperty (kitIds::trigger),
                      { { "oneShot", engine::TriggerMode::oneShot }, { "gate", engine::TriggerMode::gate } },
                      engine::TriggerMode::oneShot);
        config.roundRobin = enumFrom (tree.getProperty (kitIds::roundRobin),
                                      { { "cycle", engine::RoundRobinMode::cycle },
                                        { "random", engine::RoundRobinMode::random },
                                        { "off", engine::RoundRobinMode::off } },
                                      engine::RoundRobinMode::cycle);
        config.alignment = enumFrom (tree.getProperty (kitIds::alignment),
                                     { { "library", engine::AlignmentMode::library },
                                       { "asRecorded", engine::AlignmentMode::asRecorded },
                                       { "custom", engine::AlignmentMode::custom } },
                                     engine::AlignmentMode::library);
        config.blendMode = enumFrom (tree.getProperty (kitIds::blendMode),
                                     { { "linked", engine::BlendMode::linked }, { "free", engine::BlendMode::free } },
                                     engine::BlendMode::linked);
        config.tightTiming = static_cast<bool> (tree.getProperty (kitIds::tightTiming, false));
        config.preRollMs = juce::jlimit (0.0f, 10.0f, static_cast<float> (tree.getProperty (kitIds::preRollMs, 1.0)));
        config.holdMs = juce::jmax (0.0f, static_cast<float> (tree.getProperty (kitIds::holdMs, 0.0)));
        config.releaseMs =
            juce::jlimit (1.0f, 5000.0f, static_cast<float> (tree.getProperty (kitIds::releaseMs, 200.0)));
        config.output =
            juce::jlimit (0, engine::numOutputBuses - 1, static_cast<int> (tree.getProperty (kitIds::output, 0)));

        const auto& sound = loaded[static_cast<size_t> (p)];
        if (sound == nullptr)
            continue;
        config.sound = sound;
        longest = std::max (longest, sound->longestSeconds);

        for (size_t m = 0; m < sound->mics.size(); ++m)
        {
            config.micSlot[m] = slotFor (micKey (sound->libraryId, sound->mics[m].id));
            if (config.micSlot[m] >= 0)
                snapshot->usedMicSlots |= 1u << config.micSlot[m];
        }

        // Blend (§9): law "library" = the library's default (library.json).
        config.blendLaw =
            engine::blendLawFromString (tree.getProperty (kitIds::blendLaw).toString(), sound->defaultBlendLaw);
        for (const auto& child : tree)
            if (child.hasType (kitIds::layer))
            {
                const auto l = static_cast<int> (child.getProperty (kitIds::index, -1));
                if (juce::isPositiveAndBelow (l, engine::maxLayers) &&
                    static_cast<bool> (child.getProperty (kitIds::overridden, false)))
                {
                    config.layerBlend[static_cast<size_t> (l)].overridden = true;
                    config.layerBlend[static_cast<size_t> (l)].raw =
                        weightsFromString (child.getProperty (kitIds::weights).toString());
                }
            }

        // Phase (§10): polarity flips, custom offsets, and the covariance Smart needs for this timing (MIX-07).
        const auto padSign = static_cast<bool> (tree.getProperty (kitIds::polarity, false)) ? -1.0f : 1.0f;
        const auto offsets = effectiveAlignmentLocked (p);
        for (size_t m = 0; m < sound->mics.size(); ++m)
        {
            const auto node = tree.getChildWithProperty (kitIds::id, sound->mics[m].id);
            const bool flipped = node.isValid() && static_cast<bool> (node.getProperty (kitIds::flip, false));
            config.polarity[m] = padSign * (flipped ? -1.0f : 1.0f);
            config.customAlign[m] = offsets[m];
        }
        updateCovariance (p, config);

        engine::VelocitySettings velocity;
        velocity.curve = static_cast<float> (tree.getProperty (kitIds::curve, 0.0));
        velocity.fixedVelocity = static_cast<int> (tree.getProperty (kitIds::fixedVelocity, 0));
        velocity.intraLayerDb = static_cast<float> (tree.getProperty (kitIds::intraLayerDb, -1.0));
        velocity.extraRangeDb = static_cast<float> (tree.getProperty (kitIds::extraRangeDb, 0.0));
        velocity.lockedLayer = static_cast<int> (tree.getProperty (kitIds::lockedLayer, -1));
        velocity.crossfadeWidth = static_cast<int> (tree.getProperty (kitIds::crossfade, 0));
        velocity.minVelocity = static_cast<int> (tree.getProperty (kitIds::velMin, 1));
        velocity.maxVelocity = static_cast<int> (tree.getProperty (kitIds::velMax, 127));
        velocity.zones = zonesFromString (tree.getProperty (kitIds::zones).toString(), sound->layers.size());
        velocity.layerEnabled =
            enabledFromString (tree.getProperty (kitIds::disabledLayers).toString(), sound->layers.size());

        std::vector<std::pair<int, int>> ranges;
        std::vector<float> gains;
        for (const auto& layer : sound->layers)
        {
            ranges.emplace_back (layer.velLo, layer.velHi);
            gains.push_back (layer.gainDb);
        }
        config.velocity = engine::VelocityMap::build (velocity, ranges, gains, sound->interLayerStepDb);
    }

    longestSeconds.store (longest);
    store.publish (snapshot);
}

PadStatus KitManager::getPadStatus (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return status[static_cast<size_t> (pad)];
}

juce::Array<int> KitManager::getPadNotes (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    juce::Array<int> result;
    for (const auto& n : juce::StringArray::fromTokens (padTree (pad).getProperty (kitIds::notes).toString(), ", ", ""))
        if (n.isNotEmpty())
            result.add (n.getIntValue());
    return result;
}

void KitManager::setPadProperty (int pad, const juce::Identifier& property, const juce::var& value)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (padTree (pad).getProperty (property) == value)
        return;
    padTree (pad).setProperty (property, value, nullptr);
    publishSnapshot();
    userEdit();
}

juce::var KitManager::getPadProperty (int pad, const juce::Identifier& property) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return padTree (pad).getProperty (property);
}

juce::StringArray KitManager::getMicSlotNames() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    juce::StringArray names;
    for (int i = 0; i < 8; ++i)
        names.add ({});
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
        names.set (juce::jlimit (0, 7, static_cast<int> (s.getProperty (kitIds::index))),
                   s.getProperty (kitIds::name).toString());
    return names;
}

int KitManager::getMicSlot (const juce::String& libraryId, const juce::String& micId) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return slotFor (micKey (libraryId, micId));
}

std::array<KitManager::MicSlotInfo, 8> KitManager::getMicSlots() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    std::array<MicSlotInfo, 8> result {};
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
    {
        auto& info =
            result[static_cast<size_t> (juce::jlimit (0, 7, static_cast<int> (s.getProperty (kitIds::index))))];
        info.assigned = true;
        info.name = s.getProperty (kitIds::name).toString();
        info.shortName = s.getProperty (kitIds::shortName).toString();
        if (info.shortName.isEmpty())
            info.shortName = info.name.substring (0, 3).toUpperCase();
        if (const auto colour = s.getProperty (kitIds::colour).toString(); colour.isNotEmpty())
            info.colour = juce::Colour::fromString (colour);
        info.stereo = static_cast<int> (s.getProperty (kitIds::channels, 1)) > 1;
    }
    for (const auto& sound : loaded)
        if (sound != nullptr)
            for (const auto& mic : sound->mics)
                if (const auto slot = slotFor (micKey (sound->libraryId, mic.id)); juce::isPositiveAndBelow (slot, 8))
                    result[static_cast<size_t> (slot)].used = true;
    return result;
}

bool KitManager::waitUntilLoaded (int timeoutMs)
{
    return pendingLoads.load() == 0 || idle.wait (timeoutMs);
}
// ---------------------------------------------------------------------------------------------------------------------
// Sound mics, phase and per-layer blends (M3)

juce::ValueTree KitManager::micNode (int pad, const juce::String& micId, bool create)
{
    auto tree = padTree (pad);
    for (const auto& child : tree)
        if (child.hasType (kitIds::mic) && child.getProperty (kitIds::id).toString() == micId)
            return child;
    if (! create)
        return {};
    juce::ValueTree node { kitIds::mic };
    node.setProperty (kitIds::id, micId, nullptr);
    tree.appendChild (node, nullptr);
    return node;
}

juce::ValueTree KitManager::layerNode (int pad, int layer, bool create)
{
    auto tree = padTree (pad);
    for (const auto& child : tree)
        if (child.hasType (kitIds::layer) && static_cast<int> (child.getProperty (kitIds::index, -1)) == layer)
            return child;
    if (! create)
        return {};
    juce::ValueTree node { kitIds::layer };
    node.setProperty (kitIds::index, layer, nullptr);
    tree.appendChild (node, nullptr);
    return node;
}

std::array<double, engine::maxMicsPerSound> KitManager::effectiveAlignmentLocked (int pad) const
{
    std::array<double, engine::maxMicsPerSound> offsets {};
    const auto& sound = loaded[static_cast<size_t> (pad)];
    if (sound == nullptr)
        return offsets;

    const auto tree = padTree (pad);
    const auto mode = tree.getProperty (kitIds::alignment).toString();
    const auto rate = sound->layers.empty() || sound->layers.front().rr.empty()
                          ? 48000.0
                          : sound->layers.front().rr.front().sampleRate;
    const auto limit = maxCustomAlignMs * 0.001 * rate;

    for (size_t m = 0; m < std::min (sound->mics.size(), offsets.size()); ++m)
    {
        const auto& info = sound->mics[m];
        if (mode == "asRecorded")
            offsets[m] = 0.0;
        else if (mode == "custom")
        {
            double value = info.alignSamples;
            for (const auto& child : tree)
                if (child.hasType (kitIds::mic) && child.getProperty (kitIds::id).toString() == info.id &&
                    child.hasProperty (kitIds::align))
                    value = static_cast<double> (child.getProperty (kitIds::align));
            offsets[m] = std::isfinite (value) ? juce::jlimit (-limit, limit, value) : 0.0;
        }
        else
            offsets[m] = info.alignSamples;
    }
    return offsets;
}

void KitManager::updateCovariance (int pad, engine::PadConfig& config)
{
    auto& cache = covarianceCache[static_cast<size_t> (pad)];
    const auto* sound = config.sound.get();
    if (cache.sound != sound)
    {
        cache = {};
        cache.sound = sound;
    }

    // Only Smart in Linked mode uses the covariance (MIX-08). With the library's timing and no polarity change, the
    // library's per-layer measurement applies (polarity flips are folded in by the engine).
    if (sound == nullptr || config.blendMode != engine::BlendMode::linked || config.blendLaw != engine::BlendLaw::smart)
        return;
    bool libraryTiming = true;
    for (size_t m = 0; m < sound->mics.size(); ++m)
        libraryTiming = libraryTiming && juce::exactlyEqual (config.customAlign[m], sound->mics[m].alignSamples);
    if (libraryTiming)
        return;

    juce::StringArray parts;
    for (size_t m = 0; m < sound->mics.size(); ++m)
        parts.add (juce::String (config.customAlign[m], 4));
    const auto key = parts.joinIntoString (" ");

    if (cache.key == key)
    {
        config.covariance = cache.covariance;
        return;
    }
    if (cache.covariance.valid)
        config.covariance = cache.covariance; // the previous measurement stays in use until the new one is ready
    if (cache.pendingKey == key)
        return;

    cache.pendingKey = key;
    beginJob();
    loader.addJob (
        [this, pad, key, keep = config.sound, offsets = config.customAlign]
        {
            const auto covariance = engine::measureCovariance (*keep, offsets);
            {
                std::lock_guard<std::recursive_mutex> guard (lock);
                auto& c = covarianceCache[static_cast<size_t> (pad)];
                if (c.sound == keep.get() && c.pendingKey == key)
                {
                    c.key = key;
                    c.pendingKey = {};
                    c.covariance = covariance;
                    publishSnapshot();
                }
            }
            endJob();
        });
}

std::vector<KitManager::PadMic> KitManager::getPadMics (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    std::vector<PadMic> mics;
    if (const auto& sound = loaded[static_cast<size_t> (pad)]; sound != nullptr)
        for (const auto& info : sound->mics)
            mics.push_back ({ info.id, slotFor (micKey (sound->libraryId, info.id)), info.alignSamples });
    return mics;
}

int KitManager::getPadNumLayers (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto& sound = loaded[static_cast<size_t> (pad)];
    return sound != nullptr ? static_cast<int> (sound->layers.size()) : 0;
}

juce::String KitManager::getPadCategory (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto& sound = loaded[static_cast<size_t> (pad)];
    return sound != nullptr ? sound->category : juce::String();
}

void KitManager::setMicPolarityFlipped (int pad, const juce::String& micId, bool flipped)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    micNode (pad, micId, true).setProperty (kitIds::flip, flipped, nullptr);
    publishSnapshot();
    userEdit();
}

bool KitManager::isMicPolarityFlipped (int pad, const juce::String& micId) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    for (const auto& child : padTree (pad))
        if (child.hasType (kitIds::mic) && child.getProperty (kitIds::id).toString() == micId)
            return static_cast<bool> (child.getProperty (kitIds::flip, false));
    return false;
}

void KitManager::setMicAlignment (int pad, const juce::String& micId, double sourceSamples)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    auto tree = padTree (pad);
    if (tree.getProperty (kitIds::alignment).toString() != "custom")
    {
        // Switching to Custom starts every mic from the offset it has now, so only the edited mic moves.
        const auto current = effectiveAlignmentLocked (pad);
        if (const auto& sound = loaded[static_cast<size_t> (pad)]; sound != nullptr)
            for (size_t m = 0; m < sound->mics.size(); ++m)
                micNode (pad, sound->mics[m].id, true).setProperty (kitIds::align, current[m], nullptr);
        tree.setProperty (kitIds::alignment, "custom", nullptr);
    }
    micNode (pad, micId, true).setProperty (kitIds::align, sourceSamples, nullptr);
    publishSnapshot();
    userEdit();
}

std::array<double, engine::maxMicsPerSound> KitManager::getEffectiveAlignment (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return effectiveAlignmentLocked (pad);
}

engine::AlignmentAnalysis KitManager::autoAlign (int pad, int layer, engine::AlignBy by, int referenceMic)
{
    engine::SoundData::Ptr sound;
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        sound = loaded[static_cast<size_t> (pad)];
    }
    if (sound == nullptr)
        return {};

    // Without the lock: may take a moment.
    const auto analysis = engine::analyseAlignment (*sound, layer, by, 5.0, referenceMic);

    std::lock_guard<std::recursive_mutex> guard (lock);
    if (loaded[static_cast<size_t> (pad)] != sound)
        return analysis; // the pad changed meanwhile

    const auto current = effectiveAlignmentLocked (pad);
    for (size_t m = 0; m < analysis.mics.size(); ++m)
    {
        const auto& result = analysis.mics[m];
        auto node = micNode (pad, sound->mics[m].id, true);
        node.setProperty (kitIds::align, result.applied ? result.offset : current[m], nullptr);
        if (result.applied && by == engine::AlignBy::correlation)
            node.setProperty (kitIds::flip, result.flipPolarity, nullptr);
    }
    padTree (pad).setProperty (kitIds::alignment, "custom", nullptr);
    publishSnapshot();
    userEdit();
    return analysis;
}

void KitManager::setLayerBlend (int pad, int layer, const std::optional<std::array<float, 8>>& raw)
{
    if (! juce::isPositiveAndBelow (layer, engine::maxLayers))
        return;
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (raw.has_value())
    {
        auto node = layerNode (pad, layer, true);
        node.setProperty (kitIds::overridden, true, nullptr);
        node.setProperty (kitIds::weights, weightsToString (*raw), nullptr);
    }
    else if (auto node = layerNode (pad, layer, false); node.isValid())
        padTree (pad).removeChild (node, nullptr);
    publishSnapshot();
    userEdit();
}

std::optional<std::array<float, 8>> KitManager::getLayerBlend (int pad, int layer) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    for (const auto& child : padTree (pad))
        if (child.hasType (kitIds::layer) && static_cast<int> (child.getProperty (kitIds::index, -1)) == layer &&
            static_cast<bool> (child.getProperty (kitIds::overridden, false)))
            return weightsFromString (child.getProperty (kitIds::weights).toString());
    return std::nullopt;
}
// ---------------------------------------------------------------------------------------------------------------------
// Velocity zones, sound access, pad copy/paste (M5 GUI)

std::vector<std::pair<int, int>> KitManager::getLibraryZones (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    std::vector<std::pair<int, int>> zones;
    if (const auto& sound = loaded[static_cast<size_t> (pad)]; sound != nullptr)
        for (const auto& layer : sound->layers)
            zones.emplace_back (layer.velLo, layer.velHi);
    return zones;
}

std::vector<std::pair<int, int>> KitManager::getZones (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto& sound = loaded[static_cast<size_t> (pad)];
    if (sound == nullptr)
        return {};
    auto zones = zonesFromString (padTree (pad).getProperty (kitIds::zones).toString(), sound->layers.size());
    return zones.empty() ? getLibraryZones (pad) : zones;
}

void KitManager::setZones (int pad, const std::vector<std::pair<int, int>>& zones)
{
    juce::StringArray parts;
    for (const auto& [lo, hi] : zones)
        parts.add (juce::String (lo) + "-" + juce::String (hi));
    setPadProperty (pad, kitIds::zones, parts.joinIntoString (" "));
}

std::vector<bool> KitManager::getLayerEnabled (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto& sound = loaded[static_cast<size_t> (pad)];
    return enabledFromString (padTree (pad).getProperty (kitIds::disabledLayers).toString(),
                              sound != nullptr ? sound->layers.size() : 0);
}

void KitManager::setLayerEnabled (int pad, int layer, bool enabled)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    auto flags = getLayerEnabled (pad);
    if (! juce::isPositiveAndBelow (layer, static_cast<int> (flags.size())))
        return;
    flags[static_cast<size_t> (layer)] = enabled;
    if (std::none_of (flags.begin(), flags.end(), [] (bool e) { return e; }))
        return; // the last enabled layer stays (VEL-05)
    juce::StringArray disabled;
    for (size_t l = 0; l < flags.size(); ++l)
        if (! flags[l])
            disabled.add (juce::String (static_cast<int> (l)));
    setPadProperty (pad, kitIds::disabledLayers, disabled.joinIntoString (" "));
}

juce::StringArray KitManager::getLayerNames (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    juce::StringArray names;
    if (const auto& sound = loaded[static_cast<size_t> (pad)]; sound != nullptr)
        for (const auto& layer : sound->layers)
            names.add (layer.name);
    return names;
}

engine::SoundData::Ptr KitManager::getPadSound (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return loaded[static_cast<size_t> (pad)];
}

engine::MicCovariance KitManager::getCovariance (int pad, int layer) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto& sound = loaded[static_cast<size_t> (pad)];
    if (sound == nullptr)
        return {};
    const auto& cache = covarianceCache[static_cast<size_t> (pad)];
    if (cache.sound == sound.get() && cache.covariance.valid)
    {
        // The measured covariance applies only while the timing differs from the library's (MIX-07).
        const auto offsets = effectiveAlignmentLocked (pad);
        bool libraryTiming = true;
        for (size_t m = 0; m < sound->mics.size(); ++m)
            libraryTiming = libraryTiming && juce::exactlyEqual (offsets[m], sound->mics[m].alignSamples);
        if (! libraryTiming)
            return cache.covariance;
    }
    if (juce::isPositiveAndBelow (layer, static_cast<int> (sound->layers.size())))
        return sound->layers[static_cast<size_t> (layer)].covariance;
    return {};
}

size_t KitManager::getLoadedBytes() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    std::vector<const engine::SoundData*> seen;
    size_t total = 0;
    for (const auto& sound : loaded)
        if (sound != nullptr && std::find (seen.begin(), seen.end(), sound.get()) == seen.end())
        {
            seen.push_back (sound.get());
            total += sound->bytes;
        }
    return total;
}

juce::ValueTree KitManager::copyPad (int pad) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return padTree (pad).createCopy();
}

void KitManager::pastePad (int pad, const juce::ValueTree& source)
{
    if (! source.hasType (kitIds::pad) || ! juce::isPositiveAndBelow (pad, engine::numPads))
        return;
    std::lock_guard<std::recursive_mutex> guard (lock);
    auto copy = source.createCopy();
    copy.setProperty (kitIds::index, pad, nullptr);
    copy.setProperty (kitIds::notes, padTree (pad).getProperty (kitIds::notes), nullptr); // MIDI map stays

    // Mic slots for the pasted sound (it may come from another library).
    if (const auto root = copy.getProperty (kitIds::libraryRoot).toString(); root.isNotEmpty())
        if (const auto* info = cachedLibrary (juce::File (root)))
        {
            const auto soundId = copy.getProperty (kitIds::soundId).toString();
            for (const auto& entry : info->index.sounds)
                if (entry.id == soundId && assignMicSlots (info->definition, entry.mics).failed())
                    return;
        }

    mergeInto (padTree (pad), copy);
    covarianceCache[static_cast<size_t> (pad)] = {};
    startLoading (pad);
    publishSnapshot();
    userEdit();
}

void KitManager::setResetRoundRobinOnPlay (bool reset)
{
    resetRoundRobinSetting = reset;
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (static_cast<bool> (kit.getProperty (kitIds::resetRoundRobinOnPlay, true)) == reset)
        return;
    kit.setProperty (kitIds::resetRoundRobinOnPlay, reset, nullptr);
    publishSnapshot();
}

bool KitManager::getLibrary (const juce::File& root, LibraryInfo& info)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (const auto* cached = cachedLibrary (root))
    {
        info = *cached;
        return true;
    }
    return false;
}

engine::SoundData::Ptr KitManager::loadSound (const juce::File& root, const juce::String& soundId)
{
    library::LibraryDefinition libraryDefinition;
    library::SoundDefinition definition;
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        const auto* info = cachedLibrary (root);
        if (info == nullptr)
            return nullptr;
        const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                         [&] (const library::IndexEntry& e) { return e.id == soundId; });
        if (entry == info->index.sounds.end())
            return nullptr;
        libraryDefinition = info->definition;
        if (library::manifest::readFile (root.getChildFile (entry->manifestPath), definition).failed())
            return nullptr;
    }
    juce::AudioFormatManager formats;
    importer::registerImportFormats (formats);
    engine::SoundData::Ptr sound;
    if (engine::loadSound (root, libraryDefinition, definition, formats, sound).failed())
        return nullptr;
    return sound;
}

// ---------------------------------------------------------------------------------------------------------------------
// M6: portable references and relink (LIB-12, LIB-18), MIDI learn (ENG-23), user-edit notification (ST-10)

void KitManager::userEdit()
{
    if (onUserEdit != nullptr)
        onUserEdit();
}

juce::ValueTree KitManager::midiLearnTree() const
{
    auto tree = kit.getChildWithName (kitIds::midiLearn);
    if (! tree.isValid())
    {
        tree = juce::ValueTree { kitIds::midiLearn };
        juce::ValueTree (kit).appendChild (tree, nullptr);
    }
    return tree;
}

void KitManager::setKnownLibraryFolders (const juce::StringArray& folders)
{
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        if (folders == knownFolders)
            return;
        knownFolders = folders;
    }
    retryMissing();
}

void KitManager::retryMissing()
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    bool any = false;
    for (int p = 0; p < engine::numPads; ++p)
    {
        const auto state = status[static_cast<size_t> (p)].state;
        if (state == PadState::missing || state == PadState::error)
        {
            libraries.erase (padTree (p).getProperty (kitIds::libraryRoot).toString()); // read the folder again
            startLoading (p);
            any = true;
        }
    }
    if (any)
        publishSnapshot();
}

void KitManager::refreshLibraries()
{
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        libraries.clear();
        fingerprints.clear();
    }
    retryMissing();
}

juce::String KitManager::getResolveMessage() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return resolveMessage;
}

const std::map<juce::String, juce::String>& KitManager::fingerprintIndex (const juce::File& root)
{
    const auto key = root.getFullPathName();
    if (const auto it = fingerprints.find (key); it != fingerprints.end())
        return it->second;
    auto& index = fingerprints[key];
    if (const auto* info = cachedLibrary (root))
        for (const auto& entry : info->index.sounds)
        {
            library::SoundDefinition definition;
            if (library::manifest::readFile (root.getChildFile (entry.manifestPath), definition).wasOk())
                if (const auto fp = fingerprintOf (definition, info->definition.referenceMic); fp.isNotEmpty())
                    index[fp] = entry.id;
        }
    return index;
}

std::optional<KitManager::Resolved> KitManager::resolveSound (const juce::File& root, const juce::String& libraryId,
                                                              const juce::String& libraryName,
                                                              const juce::String& soundId,
                                                              const juce::String& fingerprint)
{
    auto hasSound = [] (const LibraryInfo& info, const juce::String& id)
    {
        return std::any_of (info.index.sounds.begin(), info.index.sounds.end(),
                            [&] (const library::IndexEntry& e) { return e.id == id; });
    };

    // 1. The stored folder, if it still holds this library (or the kit predates library IDs).
    if (const auto* info = cachedLibrary (root);
        info != nullptr && (libraryId.isEmpty() || info->definition.id == libraryId) && hasSound (*info, soundId))
        return Resolved { root, info->definition.id, soundId };

    juce::Array<juce::File> candidates { root };
    for (const auto& folder : knownFolders)
        if (juce::File f (folder); ! candidates.contains (f))
            candidates.add (f);

    // 2. The same library ID in another folder (a moved library; another machine, LIB-09).
    for (const auto& folder : candidates)
        if (const auto* info = cachedLibrary (folder);
            info != nullptr && libraryId.isNotEmpty() && info->definition.id == libraryId && hasSound (*info, soundId))
            return Resolved { folder, info->definition.id, soundId };

    // 3. The same library name and sound ID (the recordings imported again, LIB-18).
    for (const auto& folder : candidates)
        if (const auto* info = cachedLibrary (folder); info != nullptr && libraryName.isNotEmpty() &&
                                                       info->definition.name == libraryName &&
                                                       hasSound (*info, soundId))
            return Resolved { folder, info->definition.id, soundId };

    // 4. The same audio fingerprint in any known library.
    if (fingerprint.isNotEmpty())
        for (const auto& folder : candidates)
        {
            const auto& index = fingerprintIndex (folder);
            if (const auto it = index.find (fingerprint); it != index.end())
                if (const auto* info = cachedLibrary (folder))
                    return Resolved { folder, info->definition.id, it->second };
        }
    return std::nullopt;
}

void KitManager::remapMicSlots (const juce::String& fromLibrary, const juce::String& toLibrary)
{
    if (fromLibrary.isEmpty() || fromLibrary == toLibrary)
        return;
    for (auto slot : kit.getChildWithName (kitIds::micSlots))
    {
        const auto key = slot.getProperty (kitIds::key).toString();
        if (! key.startsWith (fromLibrary + ":"))
            continue;
        const auto newKey = toLibrary + ":" + key.fromFirstOccurrenceOf (":", false, false);
        if (slotFor (newKey) < 0)
            slot.setProperty (kitIds::key, newKey, nullptr);
    }
}

std::vector<KitManager::CcMapping> KitManager::getCcMappings() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    std::vector<CcMapping> result;
    for (const auto& node : kit.getChildWithName (kitIds::midiLearn))
        if (node.hasType (kitIds::cc))
            result.push_back ({ juce::jlimit (0, 127, static_cast<int> (node.getProperty (kitIds::ccNumber, 0))),
                                juce::jlimit (0, 16, static_cast<int> (node.getProperty (kitIds::midiChannel, 0))),
                                node.getProperty (kitIds::parameter).toString() });
    return result;
}

void KitManager::setCcMapping (int ccNumber, int channel, const juce::String& parameterId)
{
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        auto tree = midiLearnTree();
        for (int i = tree.getNumChildren(); --i >= 0;)
        {
            const auto node = tree.getChild (i);
            if (node.getProperty (kitIds::parameter).toString() == parameterId ||
                (static_cast<int> (node.getProperty (kitIds::ccNumber, -1)) == ccNumber &&
                 static_cast<int> (node.getProperty (kitIds::midiChannel, 0)) == channel))
                tree.removeChild (i, nullptr);
        }
        juce::ValueTree node { kitIds::cc };
        node.setProperty (kitIds::ccNumber, juce::jlimit (0, 127, ccNumber), nullptr);
        node.setProperty (kitIds::midiChannel, juce::jlimit (0, 16, channel), nullptr);
        node.setProperty (kitIds::parameter, parameterId, nullptr);
        tree.appendChild (node, nullptr);
        publishSnapshot();
    }
    userEdit();
}

void KitManager::removeCcMapping (const juce::String& parameterId)
{
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        auto tree = midiLearnTree();
        for (int i = tree.getNumChildren(); --i >= 0;)
            if (tree.getChild (i).getProperty (kitIds::parameter).toString() == parameterId)
                tree.removeChild (i, nullptr);
        publishSnapshot();
    }
    userEdit();
}

void KitManager::setPadNotes (int pad, const juce::Array<int>& notes)
{
    juce::StringArray parts;
    for (int i = 0; i < std::min (notes.size(), engine::maxNotesPerPad); ++i)
        if (juce::isPositiveAndBelow (notes[i], 128))
            parts.addIfNotAlreadyThere (juce::String (notes[i]));
    setPadProperty (pad, kitIds::notes, parts.joinIntoString (" "));
}
} // namespace drumblend::state
