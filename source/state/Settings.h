#pragma once

#include "engine/EngineTypes.h"
#include "engine/Mixer.h"

#include <juce_events/juce_events.h>

#include <mutex>

// Global settings, per machine, shared by every instance of the plug-in (SPEC §13.4). Stored as JSON in
// %APPDATA%\<Company>\<Product>\settings.json (Windows) or ~/Library/Application Support/<Company>/<Product>/ (macOS).
// Writes are atomic (temporary file + rename); other instances pick up changes by re-reading the file when it changes
// on disk, last writer wins (ST-11). Memory budget and storage format arrive with memory management (M7).
namespace drumblend::state
{
enum class NoteNames
{
    c3, // MIDI 60 = C3 (Logic, Yamaha)
    c4, // MIDI 60 = C4 (scientific pitch)
    c5  // MIDI 60 = C5 (FL Studio)
};

struct SettingsData
{
    juce::StringArray libraryFolders; // libraries the Browser shows (M5b adds the full manager, LIB-20)
    engine::InterpolationQuality realtimeQuality = engine::InterpolationQuality::standard;
    engine::InterpolationQuality offlineQuality = engine::InterpolationQuality::ultra;
    int maxVoices = engine::defaultMaxVoices; // applies the next time the host prepares the plug-in
    float stealFadeMs = 5.0f;
    engine::PanLaw panLaw = engine::PanLaw::minus3Db;
    NoteNames noteNames = NoteNames::c3;
    float guiScale = 1.0f; // default for new editors (GUI-01)
    int editorWidth = 1280, editorHeight = 800;
    bool tooltips = true;
    bool resetRoundRobinOnPlay = true;
    bool keepBlendOnSwap = true; // GUI-43

    // Memory management (SPEC §7.7, M7).
    engine::StorageFormat storageFormat = engine::StorageFormat::float32; // MEM-02
    int memoryBudgetMb = 0;                                               // 0 = auto 50 % RAM, min 1 GB (MEM-04)
    engine::OverBudgetPolicy overBudgetPolicy = engine::OverBudgetPolicy::reduceRrThenInt16; // MEM-06

    // Offline update notification tracking (last full version seen by the editor).
    juce::String lastSeenVersion;
};

class Settings : public juce::ChangeBroadcaster, private juce::Timer
{
public:
    Settings(); // the default file, or the one set by useFileForTesting()
    explicit Settings (juce::File file);
    ~Settings() override;

    static juce::File defaultFile();
    // Tests: every Settings created afterwards uses this file (never the user's real settings).
    static void useFileForTesting (const juce::File& file);

    SettingsData get() const;
    // Changes, saves and notifies listeners (asynchronously, on the message thread).
    void update (const std::function<void (SettingsData&)>& change);

    juce::File getFile() const { return file; }
    juce::Result reload(); // re-reads the file; called automatically when another instance saved it

    static juce::var toJson (const SettingsData& data);
    static SettingsData fromJson (const juce::var& json); // missing or invalid values keep their defaults
    static bool same (const SettingsData& a, const SettingsData& b);

private:
    void timerCallback() override;
    juce::Result save (const SettingsData& data);

    const juce::File file;
    mutable std::mutex lock;
    SettingsData data;
    juce::Time lastWrite;
};

// Text of a MIDI note in the chosen convention, e.g. 36 -> "C1" (C3 = 60).
juce::String noteName (int note, NoteNames names);
} // namespace drumblend::state
