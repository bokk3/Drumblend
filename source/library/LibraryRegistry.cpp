#include "library/LibraryRegistry.h"

#include "BuildInfo.h"
#include "library/ManifestJson.h"

namespace drumblend::library
{
namespace
{
juce::File& testFile()
{
    static juce::File f;
    return f;
}

juce::var toVar (const RegistryEntry& e)
{
    auto* o = new juce::DynamicObject();
    juce::var v (o);
    o->setProperty ("libraryId", e.libraryId);
    o->setProperty ("name", e.name);
    o->setProperty ("root", e.root.getFullPathName());
    juce::Array<juce::var> sources, mics;
    for (const auto& s : e.sourceFolders)
        sources.add (s);
    for (const auto& m : e.mics)
        mics.add (m);
    o->setProperty ("sourceFolders", sources);
    o->setProperty ("outputMode", e.outputMode);
    o->setProperty ("mics", mics);
    o->setProperty ("soundCount", e.soundCount);
    o->setProperty ("bytes", e.bytes);
    o->setProperty ("importDate", e.importDate);
    o->setProperty ("profile", e.profile);
    return v;
}

RegistryEntry fromVar (const juce::var& v)
{
    RegistryEntry e;
    e.libraryId = v.getProperty ("libraryId", {}).toString();
    e.name = v.getProperty ("name", {}).toString();
    e.root = juce::File (v.getProperty ("root", {}).toString());
    if (const auto* sources = v.getProperty ("sourceFolders", {}).getArray())
        for (const auto& s : *sources)
            e.sourceFolders.add (s.toString());
    e.outputMode = v.getProperty ("outputMode", "reference").toString();
    if (const auto* mics = v.getProperty ("mics", {}).getArray())
        for (const auto& m : *mics)
            e.mics.add (m.toString());
    e.soundCount = static_cast<int> (v.getProperty ("soundCount", 0));
    e.bytes = static_cast<juce::int64> (v.getProperty ("bytes", 0));
    e.importDate = v.getProperty ("importDate", {}).toString();
    e.profile = v.getProperty ("profile", {}).toString();
    return e;
}

bool holdsLibrary (const RegistryEntry& e)
{
    LibraryDefinition definition;
    if (manifest::readFile (e.root.getChildFile ("library.json"), definition).failed() || definition.id != e.libraryId)
        return false;
    // LIB-22: a reference-in-place library is offline when its source recordings folder cannot be reached.
    if (e.outputMode == "reference" && ! e.sourceFolders.isEmpty())
    {
        bool anySource = false;
        for (const auto& folder : e.sourceFolders)
            if (juce::File (folder).isDirectory())
                anySource = true;
        if (! anySource)
            return false;
    }
    return true;
}
} // namespace

juce::String RegistryEntry::describe() const
{
    return juce::String (soundCount) + (soundCount == 1 ? " sound, " : " sounds, ") + juce::String (mics.size()) +
           (mics.size() == 1 ? " mic, " : " mics, ") + juce::File::descriptionOfSizeInBytes (bytes);
}

LibraryRegistry::LibraryRegistry()
    : LibraryRegistry (testFile() != juce::File() ? testFile() : defaultFile())
{
}

LibraryRegistry::LibraryRegistry (juce::File registryFile)
    : file (std::move (registryFile))
{
    reload();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimer (2000); // LIB-19 (other processes), LIB-22 (offline libraries coming back)
}

LibraryRegistry::~LibraryRegistry()
{
    stopTimer();
}

juce::File LibraryRegistry::defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile ("Application Support")
#endif
        .getChildFile (build::companyName)
        .getChildFile (build::productName)
        .getChildFile ("libraries.json");
}

void LibraryRegistry::useFileForTesting (const juce::File& registryFile)
{
    testFile() = registryFile;
}

std::vector<RegistryEntry> LibraryRegistry::getEntries() const
{
    std::lock_guard<std::mutex> guard (lock);
    return entries;
}

std::optional<RegistryEntry> LibraryRegistry::find (const juce::String& libraryId) const
{
    std::lock_guard<std::mutex> guard (lock);
    for (const auto& e : entries)
        if (e.libraryId == libraryId)
            return e;
    return std::nullopt;
}

std::optional<RegistryEntry> LibraryRegistry::findByRoot (const juce::File& root) const
{
    std::lock_guard<std::mutex> guard (lock);
    for (const auto& e : entries)
        if (e.root == root)
            return e;
    return std::nullopt;
}

juce::StringArray LibraryRegistry::getRoots() const
{
    std::lock_guard<std::mutex> guard (lock);
    juce::StringArray roots;
    for (const auto& e : entries)
        roots.add (e.root.getFullPathName());
    return roots;
}

juce::Result LibraryRegistry::addOrUpdate (const juce::File& root, const juce::File& sourceFolder,
                                           const juce::String& profile)
{
    LibraryDefinition definition;
    if (auto r = manifest::readFile (root.getChildFile ("library.json"), definition); r.failed())
        return juce::Result::fail ("Not a DrumBlend library: " + root.getFullPathName());
    LibraryIndexData index;
    if (auto r = manifest::readFile (root.getChildFile ("index.json"), index); r.failed())
        return r;

    RegistryEntry entry;
    entry.libraryId = definition.id;
    entry.name = definition.name;
    entry.root = root;
    entry.outputMode =
        definition.import.outputMode.isNotEmpty() ? definition.import.outputMode : juce::String ("reference");
    for (const auto& mic : definition.mics)
        entry.mics.add (mic.id);
    entry.soundCount = static_cast<int> (index.sounds.size());
    entry.importDate = definition.import.date;
    entry.profile = profile.isNotEmpty() ? profile : definition.import.profile;

    // Size: the audio the library plays, from the file fingerprints in the manifests (no audio is read).
    juce::int64 bytes = 0;
    for (const auto& indexEntry : index.sounds)
    {
        SoundDefinition sound;
        if (manifest::readFile (root.getChildFile (indexEntry.manifestPath), sound).failed())
            continue;
        for (const auto& layer : sound.layers)
            for (const auto& hit : layer.rr)
                for (const auto& [path, fingerprint] : hit.fingerprints)
                    bytes += fingerprint.size;
    }
    entry.bytes = bytes;

    {
        std::lock_guard<std::mutex> guard (lock);
        auto it = std::find_if (entries.begin(), entries.end(), [&] (const RegistryEntry& e)
                                { return e.libraryId == entry.libraryId || e.root == root; });
        if (it != entries.end())
        {
            entry.sourceFolders = it->sourceFolders; // keep what we knew
            if (entry.profile.isEmpty())
                entry.profile = it->profile;
            *it = entry;
        }
        else
        {
            entries.push_back (entry);
            it = entries.end() - 1;
        }
        if (sourceFolder != juce::File())
            it->sourceFolders.addIfNotAlreadyThere (sourceFolder.getFullPathName());
        std::sort (entries.begin(), entries.end(),
                   [] (const RegistryEntry& a, const RegistryEntry& b) { return a.name.compareNatural (b.name) < 0; });
    }
    const auto saved = save();
    sendChangeMessage();
    return saved;
}

void LibraryRegistry::remove (const juce::String& libraryId)
{
    {
        std::lock_guard<std::mutex> guard (lock);
        entries.erase (std::remove_if (entries.begin(), entries.end(),
                                       [&] (const RegistryEntry& e) { return e.libraryId == libraryId; }),
                       entries.end());
    }
    save();
    sendChangeMessage();
}

juce::Result LibraryRegistry::rename (const juce::String& libraryId, const juce::String& newName)
{
    const auto entry = find (libraryId);
    if (! entry.has_value() || newName.trim().isEmpty())
        return juce::Result::fail ("No such library");
    // The name lives in library.json too (kits match re-imported libraries by name, LIB-18).
    const auto json = entry->root.getChildFile ("library.json");
    LibraryDefinition definition;
    if (auto r = manifest::readFile (json, definition); r.failed())
        return r;
    definition.name = newName.trim();
    if (auto r = manifest::writeJsonFile (json, manifest::toVar (definition)); r.failed())
        return r;
    return addOrUpdate (entry->root);
}

juce::Result LibraryRegistry::updateMicMetadata (const juce::String& libraryId,
                                                 const std::vector<MicDefinition>& updatedMics,
                                                 const juce::String& referenceMic)
{
    const auto entry = find (libraryId);
    if (! entry.has_value())
        return juce::Result::fail ("No such library");

    const auto json = entry->root.getChildFile ("library.json");
    LibraryDefinition definition;
    if (auto r = manifest::readFile (json, definition); r.failed())
        return r;

    // MIC-10: only metadata and order may change without re-importing; IDs and channel counts must stay identical.
    if (updatedMics.size() != definition.mics.size())
        return juce::Result::fail ("Changing mic IDs or channel counts requires re-importing the library (MIC-10).");

    juce::StringArray seenIds;
    std::vector<MicDefinition> validated;
    validated.reserve (updatedMics.size());
    for (const auto& candidate : updatedMics)
    {
        const auto* existing = definition.findMic (candidate.id);
        if (existing == nullptr || seenIds.contains (candidate.id) || existing->channels != candidate.channels)
            return juce::Result::fail (
                "Changing mic IDs or channel counts requires re-importing the library (MIC-10).");
        seenIds.add (candidate.id);
        auto cleaned = candidate;
        cleaned.id = existing->id;
        cleaned.channels = existing->channels;
        cleaned.name = cleaned.name.trim().isNotEmpty() ? cleaned.name.trim() : existing->name;
        cleaned.shortName =
            cleaned.shortName.trim().isNotEmpty() ? cleaned.shortName.trim().substring (0, 4) : existing->shortName;
        cleaned.defaultWeight = juce::jlimit (0.0f, 1.0f, cleaned.defaultWeight);
        validated.push_back (std::move (cleaned));
    }

    auto refMic = referenceMic.trim();
    if (refMic.isEmpty())
        refMic = definition.referenceMic;
    if (! seenIds.contains (refMic) && ! validated.empty())
        refMic = validated.front().id;

    definition.mics = validated;
    definition.referenceMic = refMic;
    if (auto r = manifest::writeJsonFile (json, manifest::toVar (definition)); r.failed())
        return r;

    // Keep import-profile.dbimport in sync if present so future re-imports preserve the edited metadata.
    const auto profileFile = entry->root.getChildFile ("import-profile.dbimport");
    if (profileFile.existsAsFile())
    {
        juce::var parsed;
        if (juce::JSON::parse (profileFile.loadFileAsString(), parsed).wasOk())
        {
            if (auto* rootObj = parsed.getDynamicObject())
            {
                if (const auto* existingMics = rootObj->getProperty ("mics").getArray())
                {
                    std::map<juce::String, juce::var> byId;
                    std::vector<juce::var> excludedMics;
                    for (const auto& m : *existingMics)
                    {
                        const auto id = m.getProperty ("id", {}).toString();
                        if (seenIds.contains (id))
                            byId[id] = m;
                        else
                            excludedMics.push_back (m);
                    }
                    juce::Array<juce::var> reordered;
                    for (const auto& mic : validated)
                    {
                        auto it = byId.find (mic.id);
                        juce::var item = it != byId.end() ? it->second : juce::var (new juce::DynamicObject());
                        if (auto* mo = item.getDynamicObject())
                        {
                            mo->setProperty ("id", mic.id);
                            mo->setProperty ("name", mic.name);
                            mo->setProperty ("short", mic.shortName);
                            mo->setProperty ("colour", "#" + mic.colour.toDisplayString (false).toUpperCase());
                            mo->setProperty ("kind", toString (mic.kind));
                            mo->setProperty ("defaultWeight", static_cast<double> (mic.defaultWeight));
                        }
                        reordered.add (item);
                    }
                    for (const auto& ex : excludedMics)
                        reordered.add (ex);
                    rootObj->setProperty ("mics", reordered);
                }
                rootObj->setProperty ("referenceMic", refMic);
                manifest::writeJsonFile (profileFile, parsed);
            }
        }
    }

    return addOrUpdate (entry->root);
}

void LibraryRegistry::setSourceFolder (const juce::String& libraryId, const juce::File& sourceFolder)
{
    {
        std::lock_guard<std::mutex> guard (lock);
        for (auto& e : entries)
            if (e.libraryId == libraryId)
            {
                e.sourceFolders.removeString (sourceFolder.getFullPathName());
                e.sourceFolders.insert (0, sourceFolder.getFullPathName());
            }
    }
    save();
    sendChangeMessage();
}

juce::Result LibraryRegistry::reload()
{
    lastWrite = file.getLastModificationTime();
    std::vector<RegistryEntry> loaded;
    if (file.existsAsFile())
    {
        juce::var json;
        if (auto r = juce::JSON::parse (file.loadFileAsString(), json); r.failed())
            return r; // a damaged file keeps the current list (and is overwritten by the next change)
        if (const auto* list = json.getProperty ("libraries", {}).getArray())
            for (const auto& item : *list)
                if (auto e = fromVar (item); e.libraryId.isNotEmpty())
                    loaded.push_back (e);
    }
    for (auto& e : loaded)
        e.online = holdsLibrary (e);
    {
        std::lock_guard<std::mutex> guard (lock);
        entries = std::move (loaded);
    }
    sendChangeMessage();
    return juce::Result::ok();
}

bool LibraryRegistry::refreshOnline()
{
    std::lock_guard<std::mutex> guard (lock);
    bool changed = false;
    for (auto& e : entries)
        if (const auto online = holdsLibrary (e); online != e.online)
        {
            e.online = online;
            changed = true;
        }
    return changed;
}

void LibraryRegistry::timerCallback()
{
    if (file.getLastModificationTime() != lastWrite)
        reload();
    else if (refreshOnline())
        sendChangeMessage();
}

juce::Result LibraryRegistry::save()
{
    auto* o = new juce::DynamicObject();
    juce::var json (o);
    o->setProperty ("schemaVersion", 1);
    juce::Array<juce::var> list;
    {
        std::lock_guard<std::mutex> guard (lock);
        for (const auto& e : entries)
            list.add (toVar (e));
    }
    o->setProperty ("libraries", list);
    file.getParentDirectory().createDirectory();
    if (! file.replaceWithText (juce::JSON::toString (json))) // temporary file + rename (ST-11)
        return juce::Result::fail ("Cannot write " + file.getFullPathName());
    lastWrite = file.getLastModificationTime();
    return juce::Result::ok();
}
} // namespace drumblend::library
