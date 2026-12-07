#include "state/KitManager.h"

#include "import/SourceScanner.h"
#include "library/ManifestJson.h"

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
    return kit;
}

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

void KitManager::setState (const juce::ValueTree& newKit)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (! newKit.hasType (kitIds::kit))
        return;

    // Start from defaults so missing properties (older states) get sensible values.
    auto merged = makeDefaultKit();
    merged.copyPropertiesFrom (newKit, nullptr);
    if (const auto slots = newKit.getChildWithName (kitIds::micSlots); slots.isValid())
        merged.getChildWithName (kitIds::micSlots).copyPropertiesAndChildrenFrom (slots, nullptr);
    for (const auto& p : newKit)
        if (p.hasType (kitIds::pad))
        {
            const auto index = static_cast<int> (p.getProperty (kitIds::index, -1));
            if (juce::isPositiveAndBelow (index, engine::numPads))
                merged.getChild (index + 1).copyPropertiesFrom (p, nullptr);
        }

    kit = merged;
    ++loadGeneration; // VEL-11: a kit load resets round robins
    for (int p = 0; p < engine::numPads; ++p)
    {
        loaded[static_cast<size_t> (p)] = nullptr;
        status[static_cast<size_t> (p)] = {};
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
    p.setProperty (kitIds::libraryRoot, libraryRoot.getFullPathName(), nullptr);
    p.setProperty (kitIds::libraryId, info->definition.id, nullptr);
    p.setProperty (kitIds::soundId, soundId, nullptr);
    p.setProperty (kitIds::soundName, entry->name, nullptr);

    startLoading (pad);
    publishSnapshot();
    return juce::Result::ok();
}

void KitManager::clearPad (int pad)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    auto p = padTree (pad);
    for (const auto* id : { &kitIds::libraryRoot, &kitIds::libraryId, &kitIds::soundId, &kitIds::soundName })
        p.removeProperty (*id, nullptr);
    loaded[static_cast<size_t> (pad)] = nullptr;
    status[static_cast<size_t> (pad)] = {};
    ++loadTicket[static_cast<size_t> (pad)];
    publishSnapshot();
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
    const juce::File root (p.getProperty (kitIds::libraryRoot).toString());

    if (pendingLoads.fetch_add (1) == 0)
        idle.reset();

    loader.addJob (
        [this, pad, ticket, root, soundId]
        {
            engine::SoundData::Ptr sound;
            juce::Result result = juce::Result::ok();
            library::LibraryDefinition libraryDefinition;
            library::SoundDefinition definition;
            {
                std::lock_guard<std::recursive_mutex> guard (lock);
                const auto* info = cachedLibrary (root);
                if (info == nullptr)
                    result = juce::Result::fail ("Library not found: " + root.getFullPathName());
                else
                {
                    libraryDefinition = info->definition;
                    const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                                     [&] (const library::IndexEntry& e) { return e.id == soundId; });
                    if (entry == info->index.sounds.end())
                        result = juce::Result::fail ("Sound " + soundId + " not found");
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
                        // The library's recommendations become the pad's defaults when the pad has none yet.
                        if (sound->recommendedChokeGroup > 0 &&
                            static_cast<int> (padTree (pad).getProperty (kitIds::chokeGroup)) == 0)
                            padTree (pad).setProperty (kitIds::chokeGroup, sound->recommendedChokeGroup, nullptr);
                    }
                    else
                    {
                        s.state = root.isDirectory() ? PadState::error : PadState::missing;
                        s.message = result.getErrorMessage();
                    }
                    publishSnapshot();
                }
            }

            if (pendingLoads.fetch_sub (1) == 1)
                idle.signal();
        });
}

void KitManager::publishSnapshot()
{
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
        config.alignment = enumFrom (
            tree.getProperty (kitIds::alignment),
            { { "library", engine::AlignmentMode::library }, { "asRecorded", engine::AlignmentMode::asRecorded } },
            engine::AlignmentMode::library);
        config.holdMs = juce::jmax (0.0f, static_cast<float> (tree.getProperty (kitIds::holdMs, 0.0)));
        config.releaseMs =
            juce::jlimit (1.0f, 5000.0f, static_cast<float> (tree.getProperty (kitIds::releaseMs, 200.0)));

        const auto& sound = loaded[static_cast<size_t> (p)];
        if (sound == nullptr)
            continue;
        config.sound = sound;
        longest = std::max (longest, sound->longestSeconds);

        for (size_t m = 0; m < sound->mics.size(); ++m)
            config.micSlot[m] = slotFor (micKey (sound->libraryId, sound->mics[m].id));

        engine::VelocitySettings velocity;
        velocity.curve = static_cast<float> (tree.getProperty (kitIds::curve, 0.0));
        velocity.fixedVelocity = static_cast<int> (tree.getProperty (kitIds::fixedVelocity, 0));
        velocity.intraLayerDb = static_cast<float> (tree.getProperty (kitIds::intraLayerDb, -1.0));
        velocity.extraRangeDb = static_cast<float> (tree.getProperty (kitIds::extraRangeDb, 0.0));
        velocity.lockedLayer = static_cast<int> (tree.getProperty (kitIds::lockedLayer, -1));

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
    padTree (pad).setProperty (property, value, nullptr);
    publishSnapshot();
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

bool KitManager::waitUntilLoaded (int timeoutMs)
{
    return pendingLoads.load() == 0 || idle.wait (timeoutMs);
}
} // namespace drumblend::state
