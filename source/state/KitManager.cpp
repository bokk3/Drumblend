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

std::array<bool, 8> purgedSlots (const juce::ValueTree& kitTree)
{
    std::array<bool, 8> purged {};
    for (const auto& s : kitTree.getChildWithName (kitIds::micSlots))
    {
        const auto idx = static_cast<int> (s.getProperty (kitIds::index, -1));
        if (juce::isPositiveAndBelow (idx, 8))
            purged[static_cast<size_t> (idx)] = static_cast<bool> (s.getProperty (kitIds::purged, false));
    }
    return purged;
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
    if (! newKit.hasType (kitIds::kit))
        return;

    collectGarbage();
    auto loadFormat = storageFormat.load();
    auto loadMaxRr = maxRrOverride.load();
    const auto budget = getEffectiveBudgetBytes();
    const auto newBytes = estimateLoadBytes (newKit, isNewKit, loadFormat, loadMaxRr);
    const auto projected = MemoryManager::processUsedBytes() + totalReservedBytes() + newBytes;
    // Nothing to load (an undo of a setting, for example) is never a reason to ask, however full the memory is.
    const auto budgetStatus = newBytes > 0 ? MemoryManager::evaluateBudget (projected, budget) : BudgetStatus::ok;

    if (budgetStatus != BudgetStatus::ok)
    {
        std::function<void (OverBudgetRequest)> promptCb;
        {
            std::lock_guard<std::recursive_mutex> guard (lock);
            promptCb = onOverBudget;
        }
        if (promptCb != nullptr)
        {
            // MEM-05: editor open -> non-modal dialog with 5 choices. The kit itself is applied first (D-0062): the
            // host may ask for the state before the user answers, and an unanswered dialog must not lose the kit.
            // The answer only decides how the audio of the held pads loads.
            applyStateNow (newKit, isNewKit, loadFormat, loadMaxRr, true);
            OverBudgetRequest req;
            req.projectedBytes = projected;
            req.budgetBytes = budget;
            req.hardLimitBytes = MemoryManager::hardLimitBytes();
            req.currentFormat = loadFormat;
            req.loadAnyway = [this, loadFormat, loadMaxRr] { loadHeldPads (loadFormat, loadMaxRr); };
            req.switchFormat = [this, loadMaxRr] (engine::StorageFormat fmt)
            {
                setStorageFormat (fmt);
                if (onCompactFormatChosen != nullptr)
                    onCompactFormatChosen (fmt);
                loadHeldPads (fmt, loadMaxRr);
            };
            req.purgeUnusedMics = [this, loadFormat, loadMaxRr]
            {
                if (findUnusedMicSlots != nullptr)
                    purgeMicSlots (findUnusedMicSlots());
                loadHeldPads (loadFormat, loadMaxRr);
            };
            req.limitRoundRobins = [this, loadFormat] (int maxRr)
            {
                setMaxRoundRobinsOverride (maxRr);
                loadHeldPads (loadFormat, std::max (0, maxRr));
            };
            req.cancel = [] {};
            promptCb (std::move (req));
            return;
        }

        if (budgetStatus == BudgetStatus::overHardLimit)
        {
            // MEM-06: no editor open and above hard limit (85 % physical RAM) -> apply saved policy, never drop layers.
            const auto policy = overBudgetPolicy.load();
            if (policy == engine::OverBudgetPolicy::reduceRrThenInt16)
            {
                loadMaxRr = 2;
                const auto afterRr =
                    MemoryManager::processUsedBytes() + estimateLoadBytes (newKit, isNewKit, loadFormat, loadMaxRr);
                if (afterRr > MemoryManager::hardLimitBytes())
                    loadFormat = engine::StorageFormat::int16;
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = loadFormat == engine::StorageFormat::int16
                                   ? "Memory limit reached: loaded with 2 RRs per layer and Int16 format (MEM-06)."
                                   : "Memory limit reached: loaded with 2 RRs per layer (MEM-06).";
            }
            else if (policy == engine::OverBudgetPolicy::compactFormat)
            {
                loadFormat = engine::StorageFormat::int16;
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = "Memory limit reached: loaded in Int16 Eco format (MEM-06).";
            }
            else
            {
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = "Memory usage exceeds 85 % of physical RAM (MEM-06).";
            }
        }
    }

    applyStateNow (newKit, isNewKit, loadFormat, loadMaxRr);
}

bool KitManager::keepsAudioLocked (int pad, const juce::ValueTree& previousPad, const juce::ValueTree& newPad,
                                   bool isNewKit, bool purgeChanged, engine::StorageFormat loadFormat) const
{
    if (purgeChanged || soundKey (previousPad) != soundKey (newPad))
        return false;
    const auto i = static_cast<size_t> (pad);
    // Undo and redo keep a sound that was loaded in a reduced format (MEM-06), and pads the user chose not to load.
    if (! isNewKit && held[i])
        return true;
    const bool sameFormat = ! isNewKit || loaded[i] == nullptr || loaded[i]->storageFormat == loadFormat;
    const auto state = status[i].state;
    return sameFormat && (state == PadState::ready || state == PadState::loading || state == PadState::empty);
}

void KitManager::applyStateNow (const juce::ValueTree& newKit, bool isNewKit, engine::StorageFormat loadFormat,
                                int loadMaxRr, bool holdLoads)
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

    // Check if mic purge flags changed across kits so affected pads reload cleanly.
    const bool purgeChanged = purgedSlots (previous) != purgedSlots (kit);

    std::vector<int> padsToLoad;
    for (int p = 0; p < engine::numPads; ++p)
    {
        // Only pads whose sound changed (or whose format/purge changed or that are missing) load again.
        const auto i = static_cast<size_t> (p);
        const auto before = previous.getChild (p + 1);
        const auto sameSound = soundKey (before) == soundKey (padTree (p));
        if (sameSound) // a restored snapshot may lack the portable reference the loader filled in (LIB-18)
            for (const auto* id : { &kitIds::libraryName, &kitIds::fingerprint })
                if (! padTree (p).hasProperty (*id) && before.hasProperty (*id))
                    padTree (p).setProperty (*id, before.getProperty (*id), nullptr);
        if (keepsAudioLocked (p, before, padTree (p), isNewKit, purgeChanged, loadFormat))
            continue;
        status[i] = {};
        covarianceCache[i] = {};
        padsToLoad.push_back (p);
    }

    // MEM-16: load most recently triggered pads first, then by pad index.
    for (const auto p : computeLoadOrder (padsToLoad))
    {
        const auto i = static_cast<size_t> (p);
        if (! holdLoads || padTree (p).getProperty (kitIds::soundId).toString().isEmpty())
        {
            startLoading (p, loadFormat, loadMaxRr);
            continue;
        }
        ++loadTicket[i]; // a load still running for this pad is out of date
        reservedBytes[i] = 0;
        loaded[i] = nullptr;
        held[i] = true;
        status[i].state = PadState::error;
        status[i].soundName = padTree (p).getProperty (kitIds::soundName).toString();
        status[i].message = "Not loaded: over the memory budget. Load the kit again, or choose a compact format";
    }
    publishSnapshot();
}

void KitManager::loadHeldPads (engine::StorageFormat loadFormat, int loadMaxRr)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    std::vector<int> pads;
    for (int p = 0; p < engine::numPads; ++p)
        if (held[static_cast<size_t> (p)])
            pads.push_back (p);
    if (pads.empty())
        return;
    for (const auto p : computeLoadOrder (pads))
        startLoading (p, loadFormat, loadMaxRr);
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

int KitManager::slotForMic (const juce::String& libraryId, const juce::String& micId, int channels) const
{
    if (const auto exact = slotFor (micKey (libraryId, micId)); exact >= 0)
        return exact;
    // LIB-14 / MIC-09: libraries mapped onto the same mic IDs share slots when channel count matches.
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
    {
        const auto existingMic = s.getProperty (kitIds::key).toString().fromFirstOccurrenceOf (":", false, false);
        const auto existingChannels = static_cast<int> (s.getProperty (kitIds::channels, 1));
        if (existingMic == micId && (channels <= 0 || existingChannels == channels))
            return static_cast<int> (s.getProperty (kitIds::index));
    }
    return -1;
}

juce::Result KitManager::assignMicSlots (const library::LibraryDefinition& libraryDefinition,
                                         const juce::StringArray& mics)
{
    auto slots = kit.getChildWithName (kitIds::micSlots);
    // LIB-14: slots are filled in library mic order when the first sound is loaded, then extended for new mics.
    juce::StringArray ordered;
    if (slots.getNumChildren() == 0)
        for (const auto& mic : libraryDefinition.mics)
            ordered.addIfNotAlreadyThere (mic.id);
    for (const auto& micId : mics)
        ordered.addIfNotAlreadyThere (micId);

    for (const auto& micId : ordered)
    {
        const auto* mic = libraryDefinition.findMic (micId);
        const auto ch = mic != nullptr ? mic->channels : 1;
        if (slotForMic (libraryDefinition.id, micId, ch) >= 0)
            continue;

        std::array<bool, 8> used {};
        for (const auto& s : slots)
            used[static_cast<size_t> (std::clamp (static_cast<int> (s.getProperty (kitIds::index)), 0, 7))] = true;
        const auto freeSlot = std::find (used.begin(), used.end(), false);
        if (freeSlot == used.end())
            return juce::Result::fail ("All 8 mic slots of this kit are in use; this sound would need a 9th. Map the "
                                       "library's mics onto an existing mic set in the Import Wizard (MIC-09).");

        juce::ValueTree s { kitIds::slot };
        s.setProperty (kitIds::index, static_cast<int> (freeSlot - used.begin()), nullptr);
        s.setProperty (kitIds::key, micKey (libraryDefinition.id, micId), nullptr);
        s.setProperty (kitIds::name, mic != nullptr ? mic->name : micId, nullptr);
        s.setProperty (kitIds::shortName, mic != nullptr ? mic->shortName : micId.substring (0, 3).toUpperCase(),
                       nullptr);
        if (mic != nullptr && ! mic->colour.isTransparent())
            s.setProperty (kitIds::colour, mic->colour.toString(), nullptr);
        s.setProperty (kitIds::channels, ch, nullptr);
        slots.appendChild (s, nullptr);
    }
    return juce::Result::ok();
}

juce::Result KitManager::assignSound (int pad, const juce::File& libraryRoot, const juce::String& soundId)
{
    if (! juce::isPositiveAndBelow (pad, engine::numPads))
        return juce::Result::fail ("No such pad");

    collectGarbage();
    auto loadFormat = storageFormat.load();
    auto loadMaxRr = maxRrOverride.load();
    const auto budget = getEffectiveBudgetBytes();
    const auto estimatedAdd = estimateSoundLoadBytes (libraryRoot, soundId, loadFormat, loadMaxRr);
    const auto projected = MemoryManager::processUsedBytes() + totalReservedBytes() + estimatedAdd;
    const auto budgetStatus = estimatedAdd > 0 ? MemoryManager::evaluateBudget (projected, budget) : BudgetStatus::ok;

    if (budgetStatus != BudgetStatus::ok)
    {
        std::function<void (OverBudgetRequest)> promptCb;
        {
            std::lock_guard<std::recursive_mutex> guard (lock);
            promptCb = onOverBudget;
        }
        if (promptCb != nullptr)
        {
            OverBudgetRequest req;
            req.projectedBytes = projected;
            req.budgetBytes = budget;
            req.hardLimitBytes = MemoryManager::hardLimitBytes();
            req.currentFormat = loadFormat;
            req.loadAnyway = [this, pad, libraryRoot, soundId, loadFormat, loadMaxRr]
            { assignSoundNow (pad, libraryRoot, soundId, loadFormat, loadMaxRr); };
            req.switchFormat = [this, pad, libraryRoot, soundId, loadMaxRr] (engine::StorageFormat fmt)
            {
                setStorageFormat (fmt);
                if (onCompactFormatChosen != nullptr)
                    onCompactFormatChosen (fmt);
                assignSoundNow (pad, libraryRoot, soundId, fmt, loadMaxRr);
            };
            req.purgeUnusedMics = [this, pad, libraryRoot, soundId, loadFormat, loadMaxRr]
            {
                if (findUnusedMicSlots != nullptr)
                    purgeMicSlots (findUnusedMicSlots());
                assignSoundNow (pad, libraryRoot, soundId, loadFormat, loadMaxRr);
            };
            req.limitRoundRobins = [this, pad, libraryRoot, soundId, loadFormat] (int maxRr)
            {
                setMaxRoundRobinsOverride (maxRr);
                assignSoundNow (pad, libraryRoot, soundId, loadFormat, std::max (0, maxRr));
            };
            req.cancel = [] {};
            promptCb (std::move (req));
            return juce::Result::ok();
        }
        if (budgetStatus == BudgetStatus::overHardLimit)
        {
            const auto policy = overBudgetPolicy.load();
            if (policy == engine::OverBudgetPolicy::reduceRrThenInt16)
            {
                loadMaxRr = 2;
                if (MemoryManager::processUsedBytes() +
                        estimateSoundLoadBytes (libraryRoot, soundId, loadFormat, loadMaxRr) >
                    MemoryManager::hardLimitBytes())
                    loadFormat = engine::StorageFormat::int16;
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = "Memory limit reached: reduced round robins / compact format applied (MEM-06).";
            }
            else if (policy == engine::OverBudgetPolicy::compactFormat)
            {
                loadFormat = engine::StorageFormat::int16;
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = "Memory limit reached: loaded in Int16 Eco format (MEM-06).";
            }
        }
    }

    return assignSoundNow (pad, libraryRoot, soundId, loadFormat, loadMaxRr);
}

int KitManager::assignSounds (const juce::File& libraryRoot,
                              const std::vector<std::pair<int, juce::String>>& assignments)
{
    if (assignments.empty())
        return 0;

    collectGarbage();
    auto loadFormat = storageFormat.load();
    auto loadMaxRr = maxRrOverride.load();
    const auto budget = getEffectiveBudgetBytes();

    // Estimate the combined RAM footprint of all unique sounds in this batch once (AUD-5).
    auto estimateBatch = [&] (engine::StorageFormat fmt, int maxRr) -> size_t
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        const auto* info = cachedLibrary (libraryRoot);
        if (info == nullptr)
            return 0;
        const auto purgedMics = purgedMicsForLibraryLocked (info->definition.id);
        const auto purgedSig = SoundCacheKey::makePurgedSignature (purgedMics);
        size_t total = 0;
        std::vector<SoundCacheKey> counted;
        for (const auto& [pad, soundId] : assignments)
        {
            if (! juce::isPositiveAndBelow (pad, engine::numPads) || soundId.isEmpty())
                continue;
            const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                             [&] (const library::IndexEntry& e) { return e.id == soundId; });
            if (entry == info->index.sounds.end())
                continue;
            const SoundCacheKey key {
                libraryRoot.getFullPathName(), info->definition.id, soundId, fmt, purgedSig, maxRr
            };
            if (memoryManager->contains (key) ||
                std::any_of (counted.begin(), counted.end(),
                             [&] (const SoundCacheKey& k) { return ! (k < key) && ! (key < k); }))
                continue;
            counted.push_back (key);
            if (const auto* def = cachedSoundDefinitionLocked (libraryRoot, *entry, true))
                total += engine::estimateSoundBytes (info->definition, *def, fmt, purgedMics, maxRr);
        }
        return total;
    };

    const auto estimatedAdd = estimateBatch (loadFormat, loadMaxRr);
    const auto projected = MemoryManager::processUsedBytes() + totalReservedBytes() + estimatedAdd;
    const auto budgetStatus = estimatedAdd > 0 ? MemoryManager::evaluateBudget (projected, budget) : BudgetStatus::ok;

    bool holdLoads = false;
    std::function<void (OverBudgetRequest)> promptCb;
    if (budgetStatus != BudgetStatus::ok)
    {
        {
            std::lock_guard<std::recursive_mutex> guard (lock);
            promptCb = onOverBudget;
        }
        if (promptCb != nullptr)
        {
            holdLoads = true;
        }
        else if (budgetStatus == BudgetStatus::overHardLimit)
        {
            const auto policy = overBudgetPolicy.load();
            if (policy == engine::OverBudgetPolicy::reduceRrThenInt16)
            {
                loadMaxRr = 2;
                if (MemoryManager::processUsedBytes() + totalReservedBytes() + estimateBatch (loadFormat, loadMaxRr) >
                    MemoryManager::hardLimitBytes())
                    loadFormat = engine::StorageFormat::int16;
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = "Memory limit reached: reduced round robins / compact format applied (MEM-06).";
            }
            else if (policy == engine::OverBudgetPolicy::compactFormat)
            {
                loadFormat = engine::StorageFormat::int16;
                std::lock_guard<std::recursive_mutex> guard (lock);
                memoryBanner = "Memory limit reached: loaded in Int16 Eco format (MEM-06).";
            }
        }
    }

    int assignedCount = 0;
    {
        std::lock_guard<std::recursive_mutex> guard (lock);
        const auto* info = cachedLibrary (libraryRoot);
        if (info == nullptr)
            return 0;

        std::vector<int> padsToLoad;
        for (const auto& [pad, soundId] : assignments)
        {
            if (! juce::isPositiveAndBelow (pad, engine::numPads) || soundId.isEmpty())
                continue;
            const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                             [&] (const library::IndexEntry& e) { return e.id == soundId; });
            if (entry == info->index.sounds.end())
                continue;
            if (assignMicSlots (info->definition, entry->mics).failed())
                continue;

            auto p = padTree (pad);
            if (p.getProperty (kitIds::soundId).toString() != soundId ||
                p.getProperty (kitIds::libraryId).toString() != info->definition.id)
                p.removeAllChildren (nullptr);
            p.setProperty (kitIds::libraryRoot, libraryRoot.getFullPathName(), nullptr);
            p.setProperty (kitIds::libraryId, info->definition.id, nullptr);
            p.setProperty (kitIds::soundId, soundId, nullptr);
            p.setProperty (kitIds::soundName, entry->name, nullptr);
            covarianceCache[static_cast<size_t> (pad)] = {};
            padsToLoad.push_back (pad);
            ++assignedCount;
        }

        if (assignedCount == 0)
            return 0;

        for (const auto pad : computeLoadOrder (padsToLoad))
        {
            const auto i = static_cast<size_t> (pad);
            if (holdLoads)
            {
                ++loadTicket[i];
                reservedBytes[i] = 0;
                loaded[i] = nullptr;
                held[i] = true;
                status[i].state = PadState::error;
                status[i].soundName = padTree (pad).getProperty (kitIds::soundName).toString();
                status[i].message =
                    "Not loaded: over the memory budget. Load the kit again, or choose a compact format";
            }
            else
            {
                startLoading (pad, loadFormat, loadMaxRr);
            }
        }
        publishSnapshot();
    }

    userEdit();

    if (holdLoads && promptCb != nullptr)
    {
        OverBudgetRequest req;
        req.projectedBytes = projected;
        req.budgetBytes = budget;
        req.hardLimitBytes = MemoryManager::hardLimitBytes();
        req.currentFormat = loadFormat;
        req.loadAnyway = [this, loadFormat, loadMaxRr] { loadHeldPads (loadFormat, loadMaxRr); };
        req.switchFormat = [this, loadMaxRr] (engine::StorageFormat fmt)
        {
            setStorageFormat (fmt);
            if (onCompactFormatChosen != nullptr)
                onCompactFormatChosen (fmt);
            loadHeldPads (fmt, loadMaxRr);
        };
        req.purgeUnusedMics = [this, loadFormat, loadMaxRr]
        {
            if (findUnusedMicSlots != nullptr)
                purgeMicSlots (findUnusedMicSlots());
            loadHeldPads (loadFormat, loadMaxRr);
        };
        req.limitRoundRobins = [this, loadFormat] (int maxRr)
        {
            setMaxRoundRobinsOverride (maxRr);
            loadHeldPads (loadFormat, std::max (0, maxRr));
        };
        req.cancel = [] {};
        promptCb (std::move (req));
    }

    return assignedCount;
}

juce::Result KitManager::assignSoundNow (int pad, const juce::File& libraryRoot, const juce::String& soundId,
                                         engine::StorageFormat loadFormat, int loadMaxRr)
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

    startLoading (pad, loadFormat, loadMaxRr);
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
    reservedBytes[static_cast<size_t> (pad)] = 0;
    status[static_cast<size_t> (pad)] = {};
    held[static_cast<size_t> (pad)] = false;
    ++loadTicket[static_cast<size_t> (pad)];
    publishSnapshot();
    userEdit();
}

void KitManager::startLoading (int pad, engine::StorageFormat loadFormat, int loadMaxRr)
{
    const auto p = padTree (pad);
    const auto soundId = p.getProperty (kitIds::soundId).toString();
    const auto ticket = ++loadTicket[static_cast<size_t> (pad)];
    reservedBytes[static_cast<size_t> (pad)] = 0;
    held[static_cast<size_t> (pad)] = false;
    // The same sound in another form (storage format, purged mics, RR limit) keeps playing from the old data until
    // the new data is ready, so a reload is never a dropout (P-10). Another sound leaves the pad at once.
    if (const auto& current = loaded[static_cast<size_t> (pad)];
        current != nullptr &&
        (current->soundId != soundId || current->libraryId != p.getProperty (kitIds::libraryId).toString()))
        loaded[static_cast<size_t> (pad)] = nullptr;
    if (soundId.isEmpty())
    {
        status[static_cast<size_t> (pad)] = {};
        return;
    }

    status[static_cast<size_t> (pad)] = {
        PadState::loading, p.getProperty (kitIds::soundName).toString(), {}, false, 0, 0.0f
    };
    const juce::File storedRoot (p.getProperty (kitIds::libraryRoot).toString());
    if (const auto* info =
            libraries.count (storedRoot.getFullPathName()) > 0 ? &libraries.at (storedRoot.getFullPathName()) : nullptr)
    {
        const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                         [&] (const library::IndexEntry& e) { return e.id == soundId; });
        if (entry != info->index.sounds.end())
        {
            const auto purgedMics = purgedMicsForLibraryLocked (info->definition.id);
            const SoundCacheKey key { storedRoot.getFullPathName(),
                                      info->definition.id,
                                      soundId,
                                      loadFormat,
                                      SoundCacheKey::makePurgedSignature (purgedMics),
                                      loadMaxRr };
            if (! memoryManager->contains (key))
                if (const auto* def = cachedSoundDefinitionLocked (storedRoot, *entry, false))
                    reservedBytes[static_cast<size_t> (pad)] =
                        engine::estimateSoundBytes (info->definition, *def, loadFormat, purgedMics, loadMaxRr);
        }
    }
    const auto libraryId = p.getProperty (kitIds::libraryId).toString();
    const auto libraryName = p.getProperty (kitIds::libraryName).toString();
    const auto storedFingerprint = p.getProperty (kitIds::fingerprint).toString();

    beginJob();
    loader.addJob (
        [this, pad, ticket, storedRoot, soundId, libraryId, libraryName, storedFingerprint, loadFormat, loadMaxRr]
        {
            engine::SoundData::Ptr sound;
            juce::Result result = juce::Result::ok();
            library::LibraryDefinition libraryDefinition;
            library::SoundDefinition definition;
            juce::StringArray purgedMics;
            auto root = storedRoot;
            SoundCacheKey cacheKey;
            bool cacheHit = false;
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
                    purgedMics = purgedMicsForLibraryLocked (libraryDefinition.id);
                    cacheKey = { root.getFullPathName(),
                                 libraryDefinition.id,
                                 resolvedId,
                                 loadFormat,
                                 SoundCacheKey::makePurgedSignature (purgedMics),
                                 loadMaxRr };
                    if (auto cached = memoryManager->find (cacheKey); cached != nullptr)
                    {
                        sound = cached;
                        cacheHit = true;
                    }
                    const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                                     [&] (const library::IndexEntry& e) { return e.id == resolvedId; });
                    if (entry == info->index.sounds.end())
                        result = juce::Result::fail ("Sound " + resolvedId + " not found");
                    else
                    {
                        result = library::manifest::readFile (root.getChildFile (entry->manifestPath), definition);
                        if (result.wasOk())
                            soundDefinitions[root.getFullPathName() + "|" + resolvedId] = definition;
                    }
                }
            }

            if (result.wasOk() && ! cacheHit)
            {
                juce::AudioFormatManager formats;
                importer::registerImportFormats (formats);
                engine::LoadOptions opts;
                opts.format = loadFormat;
                opts.purgedMics = purgedMics;
                opts.maxRoundRobins = loadMaxRr;
                opts.onProgress = [this, pad, ticket] (int done, int total)
                {
                    std::lock_guard<std::recursive_mutex> guard (lock);
                    if (loadTicket[static_cast<size_t> (pad)] == ticket)
                    {
                        status[static_cast<size_t> (pad)].loadProgress =
                            static_cast<float> (done) / static_cast<float> (std::max (1, total));
                        ++changeCount;
                    }
                };
                result = engine::loadSound (root, libraryDefinition, definition, formats, sound, opts);
                if (result.wasOk() && sound != nullptr && ! sound->partiallyLoaded)
                    memoryManager->store (cacheKey, sound);
            }

            {
                std::lock_guard<std::recursive_mutex> guard (lock);
                if (loadTicket[static_cast<size_t> (pad)] == ticket) // still the sound this pad wants
                {
                    reservedBytes[static_cast<size_t> (pad)] = 0;
                    auto& s = status[static_cast<size_t> (pad)];
                    if (result.wasOk() && sound != nullptr)
                    {
                        loaded[static_cast<size_t> (pad)] = sound;
                        s.state = sound->partiallyLoaded ? PadState::partial : PadState::ready;
                        s.filesChanged = sound->filesChanged;
                        s.failedHits = sound->failedHits;
                        s.loadProgress = 1.0f;
                        if (sound->partiallyLoaded)
                            s.message = "Partially loaded (" + juce::String (sound->failedHits) + " hits failed)";
                        else if (sound->filesChanged)
                            s.message = "Changed - re-import recommended";
                        else
                            s.message = {};
                        // Portable reference (LIB-18), kept up to date for the next session.
                        auto tree = padTree (pad);
                        tree.setProperty (kitIds::libraryName, libraryDefinition.name, nullptr);
                        if (const auto fp = fingerprintOf (definition, libraryDefinition.referenceMic); fp.isNotEmpty())
                            tree.setProperty (kitIds::fingerprint, fp, nullptr);
                        // The library's recommendations become the pad's defaults when the pad has none yet (ENG-15).
                        if (sound->recommendedChokeGroup > 0 &&
                            static_cast<int> (tree.getProperty (kitIds::chokeGroup)) == 0)
                            tree.setProperty (kitIds::chokeGroup, sound->recommendedChokeGroup, nullptr);
                        if (sound->recommendedPolyphony > 0 &&
                            static_cast<int> (tree.getProperty (kitIds::polyphony)) == 8)
                            tree.setProperty (kitIds::polyphony, sound->recommendedPolyphony, nullptr);
                    }
                    else
                    {
                        loaded[static_cast<size_t> (pad)] = nullptr;
                        s.state =
                            root.getChildFile ("library.json").existsAsFile() ? PadState::error : PadState::missing;
                        s.message = result.getErrorMessage();
                        s.loadProgress = 0.0f;
                    }
                    publishSnapshot();
                }
            }

            endJob();
        });
}

void KitManager::beginJob()
{
    std::lock_guard<std::mutex> guard (idleLock);
    pendingLoads.fetch_add (1, std::memory_order_relaxed);
}

void KitManager::endJob()
{
    std::lock_guard<std::mutex> guard (idleLock);
    if (pendingLoads.fetch_sub (1, std::memory_order_acq_rel) == 1)
        idleCv.notify_all();
}

void KitManager::publishSnapshot()
{
    ++changeCount;
    engine::KitSnapshot::Ptr snapshot (new engine::KitSnapshot());
    snapshot->seed = static_cast<std::uint32_t> (static_cast<int> (kit.getProperty (kitIds::seed, 1))) * 2654435761u +
                     loadGeneration;
    snapshot->resetRoundRobinOnPlay = static_cast<bool> (kit.getProperty (kitIds::resetRoundRobinOnPlay, true));
    snapshot->purgedMicSlots = 0;
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
        if (static_cast<bool> (s.getProperty (kitIds::purged, false)))
            if (const auto idx = static_cast<int> (s.getProperty (kitIds::index, -1));
                juce::isPositiveAndBelow (idx, 8))
                snapshot->purgedMicSlots |= 1u << idx;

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
        {
            covarianceCache[static_cast<size_t> (p)] = {}; // it knows its sound by address, which may be used again
            continue;
        }
        config.sound = sound;
        longest = std::max (longest, sound->longestSeconds);

        for (size_t m = 0; m < sound->mics.size(); ++m)
        {
            config.micSlot[m] = slotForMic (sound->libraryId, sound->mics[m].id);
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
    return slotForMic (libraryId, micId);
}

juce::String KitManager::getLibraryVersion (const juce::File& root) const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    if (const auto it = libraries.find (root.getFullPathName()); it != libraries.end())
        return it->second.definition.version;
    return {};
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
        info.purged = static_cast<bool> (s.getProperty (kitIds::purged, false));
    }
    for (const auto& sound : loaded)
        if (sound != nullptr)
            for (const auto& mic : sound->mics)
                if (const auto slot = slotForMic (sound->libraryId, mic.id); juce::isPositiveAndBelow (slot, 8))
                    result[static_cast<size_t> (slot)].used = true;
    return result;
}

bool KitManager::waitUntilLoaded (int timeoutMs)
{
    std::unique_lock<std::mutex> guard (idleLock);
    return idleCv.wait_for (guard, std::chrono::milliseconds (std::max (0, timeoutMs)),
                            [this] { return pendingLoads.load (std::memory_order_acquire) == 0; });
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
            mics.push_back ({ info.id, slotForMic (sound->libraryId, info.id), info.alignSamples });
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

MemoryBreakdown KitManager::getMemoryBreakdown() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    MemoryBreakdown b;
    b.processUsedBytes = MemoryManager::processUsedBytes();
    b.budgetBytes = getEffectiveBudgetBytes();
    b.physicalBytes = MemoryManager::physicalRamBytes();
    b.pagingWarning = MemoryManager::isPagingWarning();

    std::vector<const engine::SoundData*> seen;
    for (int p = 0; p < engine::numPads; ++p)
    {
        const auto& sound = loaded[static_cast<size_t> (p)];
        if (sound == nullptr)
            continue;
        b.padBytes[static_cast<size_t> (p)] = sound->bytes;
        if (std::find (seen.begin(), seen.end(), sound.get()) != seen.end())
            continue;
        seen.push_back (sound.get());
        b.kitUsedBytes += sound->bytes;
        for (size_t m = 0; m < sound->mics.size() && m < engine::maxMicsPerSound; ++m)
        {
            const auto slot = slotForMic (sound->libraryId, sound->mics[m].id);
            if (juce::isPositiveAndBelow (slot, 8))
                b.micSlotBytes[static_cast<size_t> (slot)] += sound->micBytes[m];
        }
    }
    return b;
}

juce::StringArray KitManager::purgedMicsForLibraryLocked (const juce::String& libraryId) const
{
    juce::StringArray purged;
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
    {
        if (! static_cast<bool> (s.getProperty (kitIds::purged, false)))
            continue;
        const auto key = s.getProperty (kitIds::key).toString();
        const auto micId = key.fromFirstOccurrenceOf (":", false, false);
        if (micId.isNotEmpty() && (key.startsWith (libraryId + ":") ||
                                   slotForMic (libraryId, micId) == static_cast<int> (s.getProperty (kitIds::index))))
            purged.addIfNotAlreadyThere (micId);
    }
    return purged;
}

void KitManager::reloadAllAssignedPadsLocked()
{
    std::vector<int> pads;
    for (int p = 0; p < engine::numPads; ++p)
        if (padTree (p).getProperty (kitIds::soundId).toString().isNotEmpty())
            pads.push_back (p);
    for (const auto p : computeLoadOrder (pads))
        startLoading (p, storageFormat.load(), maxRrOverride.load());
}

void KitManager::setMicSlotPurged (int slot, bool isPurged)
{
    if (! juce::isPositiveAndBelow (slot, 8))
        return;
    std::lock_guard<std::recursive_mutex> guard (lock);
    bool changed = false;
    for (auto s : kit.getChildWithName (kitIds::micSlots))
        if (static_cast<int> (s.getProperty (kitIds::index, -1)) == slot)
        {
            if (static_cast<bool> (s.getProperty (kitIds::purged, false)) == isPurged)
                return;
            s.setProperty (kitIds::purged, isPurged, nullptr);
            changed = true;
        }
    if (! changed)
        return;
    // Publish immediately so the audio thread silences purged mics without waiting for reloads (MEM-11).
    publishSnapshot();
    reloadAllAssignedPadsLocked();
    userEdit();
}

bool KitManager::isMicSlotPurged (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, 8))
        return false;
    std::lock_guard<std::recursive_mutex> guard (lock);
    for (const auto& s : kit.getChildWithName (kitIds::micSlots))
        if (static_cast<int> (s.getProperty (kitIds::index, -1)) == slot)
            return static_cast<bool> (s.getProperty (kitIds::purged, false));
    return false;
}

void KitManager::purgeMicSlots (const std::vector<int>& slotsToPurge)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    bool changed = false;
    for (auto s : kit.getChildWithName (kitIds::micSlots))
    {
        const auto idx = static_cast<int> (s.getProperty (kitIds::index, -1));
        if (std::find (slotsToPurge.begin(), slotsToPurge.end(), idx) != slotsToPurge.end() &&
            ! static_cast<bool> (s.getProperty (kitIds::purged, false)))
        {
            s.setProperty (kitIds::purged, true, nullptr);
            changed = true;
        }
    }
    if (! changed)
        return;
    publishSnapshot();
    reloadAllAssignedPadsLocked();
    userEdit();
}

void KitManager::setStorageFormat (engine::StorageFormat format)
{
    if (storageFormat.exchange (format) == format)
        return;
    std::lock_guard<std::recursive_mutex> guard (lock);
    reloadAllAssignedPadsLocked();
    publishSnapshot();
}

void KitManager::setMemoryBudgetBytes (size_t bytes)
{
    memoryBudgetBytes.store (bytes);
    ++changeCount;
}

size_t KitManager::getEffectiveBudgetBytes() const noexcept
{
    const auto configured = memoryBudgetBytes.load();
    return configured > 0 ? configured : MemoryManager::defaultBudgetBytes();
}

void KitManager::setMaxRoundRobinsOverride (int maxRr)
{
    const auto clamped = std::max (0, maxRr);
    if (maxRrOverride.exchange (clamped) == clamped)
        return;
    std::lock_guard<std::recursive_mutex> guard (lock);
    reloadAllAssignedPadsLocked();
    publishSnapshot();
}

size_t KitManager::totalReservedBytesLocked() const noexcept
{
    size_t sum = 0;
    for (const auto bytes : reservedBytes)
        sum += bytes;
    return sum;
}

size_t KitManager::totalReservedBytes() const noexcept
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return totalReservedBytesLocked();
}

const library::SoundDefinition*
KitManager::cachedSoundDefinitionLocked (const juce::File& root, const library::IndexEntry& entry, bool allowDiskRead)
{
    const auto key = root.getFullPathName() + "|" + entry.id;
    if (const auto it = soundDefinitions.find (key); it != soundDefinitions.end())
        return &it->second;
    if (! allowDiskRead)
        return nullptr;
    library::SoundDefinition def;
    if (library::manifest::readFile (root.getChildFile (entry.manifestPath), def).failed())
        return nullptr;
    return &(soundDefinitions[key] = std::move (def));
}

size_t KitManager::estimateSoundLoadBytes (const juce::File& root, const juce::String& soundId,
                                           engine::StorageFormat fmt, int maxRr)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const auto* info = cachedLibrary (root);
    if (info == nullptr)
        return 0;
    const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                     [&] (const library::IndexEntry& e) { return e.id == soundId; });
    if (entry == info->index.sounds.end())
        return 0;
    const auto purgedMics = purgedMicsForLibraryLocked (info->definition.id);
    const SoundCacheKey key { root.getFullPathName(),
                              info->definition.id,
                              soundId,
                              fmt,
                              SoundCacheKey::makePurgedSignature (purgedMics),
                              maxRr };
    if (memoryManager->contains (key))
        return 0; // already in process-wide shared cache (MEM-08, MEM-12)
    const auto* def = cachedSoundDefinitionLocked (root, *entry, true);
    return def != nullptr ? engine::estimateSoundBytes (info->definition, *def, fmt, purgedMics, maxRr) : 0;
}

size_t KitManager::estimateKitSwitchPeakBytes (const juce::ValueTree& targetKit, engine::StorageFormat fmt, int maxRr)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return MemoryManager::processUsedBytes() + estimateNewBytesLocked (targetKit, fmt, maxRr, {}, true);
}

// What setState() would load on top of the memory in use: pads that keep their audio do not count.
size_t KitManager::estimateLoadBytes (const juce::ValueTree& newKit, bool isNewKit, engine::StorageFormat fmt,
                                      int maxRr)
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    const bool purgeChanged = purgedSlots (kit) != purgedSlots (newKit);
    std::array<bool, engine::numPads> skip {};
    for (const auto& child : newKit)
        if (const auto index = static_cast<int> (child.getProperty (kitIds::index, -1));
            child.hasType (kitIds::pad) && juce::isPositiveAndBelow (index, engine::numPads))
            skip[static_cast<size_t> (index)] =
                keepsAudioLocked (index, padTree (index), child, isNewKit, purgeChanged, fmt);
    // D-0047 / AUD-7: undo/redo uses in-memory cached sound manifests only (never blocks on disk I/O).
    return estimateNewBytesLocked (newKit, fmt, maxRr, skip, isNewKit);
}

size_t KitManager::estimateNewBytesLocked (const juce::ValueTree& targetKit, engine::StorageFormat fmt, int maxRr,
                                           const std::array<bool, engine::numPads>& skipPads, bool allowDiskRead)
{
    size_t additional = 0;
    std::vector<SoundCacheKey> counted;

    // Collect purged mic IDs from the target kit's MicSlots.
    auto targetPurgedFor = [&] (const juce::String& libraryId)
    {
        juce::StringArray purged;
        for (const auto& s : targetKit.getChildWithName (kitIds::micSlots))
            if (static_cast<bool> (s.getProperty (kitIds::purged, false)))
            {
                const auto k = s.getProperty (kitIds::key).toString();
                if (k.startsWith (libraryId + ":"))
                    purged.addIfNotAlreadyThere (k.fromFirstOccurrenceOf (":", false, false));
            }
        return purged;
    };

    for (const auto& child : targetKit)
    {
        if (! child.hasType (kitIds::pad))
            continue;
        if (const auto index = static_cast<int> (child.getProperty (kitIds::index, -1));
            juce::isPositiveAndBelow (index, engine::numPads) && skipPads[static_cast<size_t> (index)])
            continue;
        const auto soundId = child.getProperty (kitIds::soundId).toString();
        if (soundId.isEmpty())
            continue;
        const juce::File root (child.getProperty (kitIds::libraryRoot).toString());
        const auto* info =
            allowDiskRead
                ? cachedLibrary (root)
                : (libraries.count (root.getFullPathName()) > 0 ? &libraries.at (root.getFullPathName()) : nullptr);
        if (info == nullptr)
            continue;
        const auto entry = std::find_if (info->index.sounds.begin(), info->index.sounds.end(),
                                         [&] (const library::IndexEntry& e) { return e.id == soundId; });
        if (entry == info->index.sounds.end())
            continue;
        const auto purgedMics = targetPurgedFor (info->definition.id);
        const SoundCacheKey key { root.getFullPathName(),
                                  info->definition.id,
                                  soundId,
                                  fmt,
                                  SoundCacheKey::makePurgedSignature (purgedMics),
                                  maxRr };
        if (memoryManager->contains (key) || std::any_of (counted.begin(), counted.end(), [&] (const SoundCacheKey& k)
                                                          { return ! (k < key) && ! (key < k); }))
            continue; // count shared sounds once (MEM-08)
        counted.push_back (key);
        if (const auto* def = cachedSoundDefinitionLocked (root, *entry, allowDiskRead))
            additional += engine::estimateSoundBytes (info->definition, *def, fmt, purgedMics, maxRr);
    }

    return additional;
}

juce::String KitManager::getMemoryBanner() const
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    return memoryBanner;
}

void KitManager::clearMemoryBanner()
{
    std::lock_guard<std::recursive_mutex> guard (lock);
    memoryBanner = {};
}

void KitManager::notePadTriggered (int pad) noexcept
{
    if (juce::isPositiveAndBelow (pad, engine::numPads))
        lastTriggerSeq[static_cast<size_t> (pad)].store (triggerCounter.fetch_add (1, std::memory_order_relaxed) + 1,
                                                         std::memory_order_relaxed);
}

std::vector<int> KitManager::computeLoadOrder (const std::vector<int>& pads) const
{
    auto ordered = pads;
    std::stable_sort (ordered.begin(), ordered.end(),
                      [this] (int a, int b)
                      {
                          const auto sa = juce::isPositiveAndBelow (a, engine::numPads)
                                              ? lastTriggerSeq[static_cast<size_t> (a)].load (std::memory_order_relaxed)
                                              : 0ULL;
                          const auto sb = juce::isPositiveAndBelow (b, engine::numPads)
                                              ? lastTriggerSeq[static_cast<size_t> (b)].load (std::memory_order_relaxed)
                                              : 0ULL;
                          if (sa != sb)
                              return sa > sb; // most recently triggered first (MEM-16)
                          return a < b;       // then by pad index
                      });
    return ordered;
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
        if (! held[static_cast<size_t> (p)] && (state == PadState::missing || state == PadState::error))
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
        soundDefinitions.clear();
        fingerprints.clear();
        memoryManager->invalidateAll();

        // MIC-10: propagate edited mic display names, short names and colours into active kit mic slots without
        // reloading audio.
        std::map<juce::String, library::LibraryDefinition> freshDefs;
        for (int p = 0; p < engine::numPads; ++p)
        {
            const juce::File root (padTree (p).getProperty (kitIds::libraryRoot).toString());
            if (root != juce::File())
                if (const auto* info = cachedLibrary (root))
                    freshDefs[info->definition.id] = info->definition;
        }
        for (const auto& folder : knownFolders)
            if (const auto* info = cachedLibrary (juce::File (folder)))
                freshDefs.try_emplace (info->definition.id, info->definition);

        bool slotsUpdated = false;
        for (auto slot : kit.getChildWithName (kitIds::micSlots))
        {
            const auto key = slot.getProperty (kitIds::key).toString();
            const auto libId = key.upToFirstOccurrenceOf (":", false, false);
            const auto micId = key.fromFirstOccurrenceOf (":", false, false);
            const auto it = freshDefs.find (libId);
            if (it == freshDefs.end())
                continue;
            const auto* mic = it->second.findMic (micId);
            if (mic == nullptr)
                continue;
            if (slot.getProperty (kitIds::name).toString() != mic->name)
            {
                slot.setProperty (kitIds::name, mic->name, nullptr);
                slotsUpdated = true;
            }
            if (slot.getProperty (kitIds::shortName).toString() != mic->shortName)
            {
                slot.setProperty (kitIds::shortName, mic->shortName, nullptr);
                slotsUpdated = true;
            }
            const auto colourStr = mic->colour.isTransparent() ? juce::String() : mic->colour.toString();
            if (slot.getProperty (kitIds::colour).toString() != colourStr)
            {
                if (colourStr.isNotEmpty())
                    slot.setProperty (kitIds::colour, colourStr, nullptr);
                else
                    slot.removeProperty (kitIds::colour, nullptr);
                slotsUpdated = true;
            }
        }
        if (slotsUpdated)
            publishSnapshot();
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
