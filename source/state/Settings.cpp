#include "state/Settings.h"

#include "BuildInfo.h"

#include <juce_audio_basics/juce_audio_basics.h>

namespace drumblend::state
{
namespace
{
juce::File& testFile()
{
    static juce::File file;
    return file;
}

template <typename Enum>
juce::String enumText (Enum value, std::initializer_list<std::pair<const char*, Enum>> options)
{
    for (const auto& [text, e] : options)
        if (e == value)
            return text;
    return {};
}

template <typename Enum>
Enum enumValue (const juce::var& value, std::initializer_list<std::pair<const char*, Enum>> options, Enum fallback)
{
    for (const auto& [text, e] : options)
        if (value.toString() == text)
            return e;
    return fallback;
}

const std::initializer_list<std::pair<const char*, engine::InterpolationQuality>> qualities {
    { "eco", engine::InterpolationQuality::eco },
    { "standard", engine::InterpolationQuality::standard },
    { "high", engine::InterpolationQuality::high },
    { "ultra", engine::InterpolationQuality::ultra }
};
const std::initializer_list<std::pair<const char*, engine::PanLaw>> panLaws { { "0dB", engine::PanLaw::zeroDb },
                                                                              { "-3dB", engine::PanLaw::minus3Db },
                                                                              { "-4.5dB", engine::PanLaw::minus4_5Db },
                                                                              { "-6dB", engine::PanLaw::minus6Db } };
const std::initializer_list<std::pair<const char*, NoteNames>> noteConventions { { "C3", NoteNames::c3 },
                                                                                 { "C4", NoteNames::c4 },
                                                                                 { "C5", NoteNames::c5 } };
const std::initializer_list<std::pair<const char*, engine::StorageFormat>> storageFormats {
    { "float32", engine::StorageFormat::float32 },
    { "int24", engine::StorageFormat::int24 },
    { "int16", engine::StorageFormat::int16 }
};
const std::initializer_list<std::pair<const char*, engine::OverBudgetPolicy>> overBudgetPolicies {
    { "reduceRrThenInt16", engine::OverBudgetPolicy::reduceRrThenInt16 },
    { "compactFormat", engine::OverBudgetPolicy::compactFormat },
    { "loadAnyway", engine::OverBudgetPolicy::loadAnyway }
};

template <typename T>
T number (const juce::var& json, const char* name, T fallback, T lo, T hi)
{
    const auto value = json.getProperty (name, {});
    if (! (value.isInt() || value.isInt64() || value.isDouble()))
        return fallback;
    const auto v = static_cast<double> (value);
    if (! std::isfinite (v))
        return fallback;
    return static_cast<T> (juce::jlimit (static_cast<double> (lo), static_cast<double> (hi), v));
}

bool flag (const juce::var& json, const char* name, bool fallback)
{
    const auto value = json.getProperty (name, {});
    return value.isBool() ? static_cast<bool> (value) : fallback;
}
} // namespace

Settings::Settings()
    : Settings (testFile() != juce::File() ? testFile() : defaultFile())
{
}

Settings::Settings (juce::File settingsFile)
    : file (std::move (settingsFile))
{
    reload();
    if (juce::MessageManager::getInstanceWithoutCreating() != nullptr)
        startTimer (2000); // other instances may save (ST-11)
}

Settings::~Settings()
{
    stopTimer();
}

juce::File Settings::defaultFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
#if JUCE_MAC
        .getChildFile ("Application Support")
#endif
        .getChildFile (build::companyName)
        .getChildFile (build::productName)
        .getChildFile ("settings.json");
}

void Settings::useFileForTesting (const juce::File& settingsFile)
{
    testFile() = settingsFile;
}

SettingsData Settings::get() const
{
    std::lock_guard<std::mutex> guard (lock);
    return data;
}

void Settings::update (const std::function<void (SettingsData&)>& change)
{
    SettingsData copy;
    {
        std::lock_guard<std::mutex> guard (lock);
        copy = data;
        change (copy);
        if (same (copy, data))
            return;
        data = copy;
    }
    save (copy);
    sendChangeMessage();
}

juce::Result Settings::reload()
{
    lastWrite = file.getLastModificationTime();
    if (! file.existsAsFile())
        return juce::Result::ok(); // defaults
    juce::var json;
    if (const auto result = juce::JSON::parse (file.loadFileAsString(), json); result.failed())
        return result; // a damaged file keeps the current values (and is overwritten by the next change)
    const auto loaded = fromJson (json);
    {
        std::lock_guard<std::mutex> guard (lock);
        if (same (loaded, data))
            return juce::Result::ok();
        data = loaded;
    }
    sendChangeMessage();
    return juce::Result::ok();
}

void Settings::timerCallback()
{
    if (file.getLastModificationTime() != lastWrite)
        reload();
}

juce::Result Settings::save (const SettingsData& toSave)
{
    if (! file.getParentDirectory().createDirectory())
        return juce::Result::fail ("Cannot create " + file.getParentDirectory().getFullPathName());
    // replaceWithText writes a temporary file next to the target and renames it over the target (atomic).
    if (! file.replaceWithText (juce::JSON::toString (toJson (toSave))))
        return juce::Result::fail ("Cannot write " + file.getFullPathName());
    lastWrite = file.getLastModificationTime();
    return juce::Result::ok();
}

juce::var Settings::toJson (const SettingsData& d)
{
    auto* object = new juce::DynamicObject();
    juce::var json (object);
    object->setProperty ("schemaVersion", 1);
    juce::Array<juce::var> folders;
    for (const auto& f : d.libraryFolders)
        folders.add (f);
    object->setProperty ("libraryFolders", folders);
    object->setProperty ("realtimeQuality", enumText (d.realtimeQuality, qualities));
    object->setProperty ("offlineQuality", enumText (d.offlineQuality, qualities));
    object->setProperty ("maxVoices", d.maxVoices);
    object->setProperty ("stealFadeMs", d.stealFadeMs);
    object->setProperty ("panLaw", enumText (d.panLaw, panLaws));
    object->setProperty ("noteNames", enumText (d.noteNames, noteConventions));
    object->setProperty ("guiScale", d.guiScale);
    object->setProperty ("editorWidth", d.editorWidth);
    object->setProperty ("editorHeight", d.editorHeight);
    object->setProperty ("tooltips", d.tooltips);
    object->setProperty ("resetRoundRobinOnPlay", d.resetRoundRobinOnPlay);
    object->setProperty ("keepBlendOnSwap", d.keepBlendOnSwap);
    object->setProperty ("storageFormat", enumText (d.storageFormat, storageFormats));
    object->setProperty ("memoryBudgetMb", d.memoryBudgetMb);
    object->setProperty ("overBudgetPolicy", enumText (d.overBudgetPolicy, overBudgetPolicies));
    if (d.lastSeenVersion.isNotEmpty())
        object->setProperty ("lastSeenVersion", d.lastSeenVersion);
    return json;
}

SettingsData Settings::fromJson (const juce::var& json)
{
    SettingsData d;
    if (const auto* folders = json.getProperty ("libraryFolders", {}).getArray())
        for (const auto& f : *folders)
            if (f.isString() && f.toString().isNotEmpty())
                d.libraryFolders.addIfNotAlreadyThere (f.toString());
    d.realtimeQuality = enumValue (json.getProperty ("realtimeQuality", {}), qualities, d.realtimeQuality);
    d.offlineQuality = enumValue (json.getProperty ("offlineQuality", {}), qualities, d.offlineQuality);
    d.maxVoices = number (json, "maxVoices", d.maxVoices, 8, 512);
    d.stealFadeMs = number (json, "stealFadeMs", d.stealFadeMs, 1.0f, 20.0f);
    d.panLaw = enumValue (json.getProperty ("panLaw", {}), panLaws, d.panLaw);
    d.noteNames = enumValue (json.getProperty ("noteNames", {}), noteConventions, d.noteNames);
    d.guiScale = number (json, "guiScale", d.guiScale, 0.75f, 2.0f);
    d.editorWidth = number (json, "editorWidth", d.editorWidth, 1000, 3840);
    d.editorHeight = number (json, "editorHeight", d.editorHeight, 640, 2400);
    d.tooltips = flag (json, "tooltips", d.tooltips);
    d.resetRoundRobinOnPlay = flag (json, "resetRoundRobinOnPlay", d.resetRoundRobinOnPlay);
    d.keepBlendOnSwap = flag (json, "keepBlendOnSwap", d.keepBlendOnSwap);
    d.storageFormat = enumValue (json.getProperty ("storageFormat", {}), storageFormats, d.storageFormat);
    d.memoryBudgetMb = number (json, "memoryBudgetMb", d.memoryBudgetMb, 0, 131072);
    d.overBudgetPolicy = enumValue (json.getProperty ("overBudgetPolicy", {}), overBudgetPolicies, d.overBudgetPolicy);
    if (const auto v = json.getProperty ("lastSeenVersion", {}); v.isString())
        d.lastSeenVersion = v.toString();
    return d;
}

bool Settings::same (const SettingsData& a, const SettingsData& b)
{
    return juce::JSON::toString (toJson (a)) == juce::JSON::toString (toJson (b));
}

juce::String noteName (int note, NoteNames names)
{
    const auto octaveForMiddleC = names == NoteNames::c5 ? 5 : (names == NoteNames::c4 ? 4 : 3);
    return juce::MidiMessage::getMidiNoteName (note, true, true, octaveForMiddleC);
}
} // namespace drumblend::state
