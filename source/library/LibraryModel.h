#pragma once

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

#include <map>
#include <vector>

// In-memory model of a library manifest (SPEC §6.1, §6.4). Plain data; JSON mapping lives in ManifestJson.
namespace drumblend::library
{
inline constexpr int manifestSchemaVersion = 1;
inline constexpr int maxMics = 8;           // P-7
inline constexpr int maxLayers = 32;        // P-7
inline constexpr int maxRoundRobins = 16;   // P-7
inline constexpr int maxChannelsPerMic = 2; // LIB-02: mono or stereo

enum class MicKind
{
    close,
    overhead,
    room,
    other
};

juce::String toString (MicKind kind);
MicKind micKindFromString (const juce::String& text);

struct MicDefinition
{
    juce::String id;        // stable, lowercase (MIC-02)
    juce::String name;      // display name
    juce::String shortName; // 3-4 chars for strips
    juce::Colour colour;
    MicKind kind = MicKind::close;
    int channels = 1;
    float defaultWeight = 0.0f;
    juce::StringArray aliases; // source tokens that map to this mic (MIC-03)
};

struct ImportInfo
{
    juce::String tool;
    juce::String profile;
    juce::String date;
    juce::String outputMode; // "reference" | "consolidate"
};

struct LibraryDefinition
{
    int schema = manifestSchemaVersion;
    juce::String id; // UUID created at first import (LIB-20)
    juce::String name;
    juce::String version;
    double sampleRate = 0.0;
    juce::String referenceMic;
    std::vector<MicDefinition> mics;
    juce::String defaultAlignmentMode { "library" };
    juce::String defaultBlendLaw { "smart" };
    ImportInfo import;

    const MicDefinition* findMic (const juce::String& micId) const;
    int indexOfMic (const juce::String& micId) const;
};

struct MicCalibration
{
    float trimDb = 0.0f;
    int polarity = 1;
    double alignSamples = 0.0; // start offset: positive = mic hears the hit later and is advanced (LIB-05)
    float alignConfidence = 0.0f;
};

// Per-hit, per-mic repair written by an import fix (LIB-16). Always applied, in every alignment mode.
struct HitCorrection
{
    double startOffset = 0.0; // samples; positive = skip
    int polarity = 1;
    float gainDb = 0.0f;
    float dc = 0.0f; // constant subtracted at load (QA-07)
    juce::String check;
    juce::String by { "auto" };

    bool isIdentity() const noexcept;
};

struct FileFingerprint
{
    juce::int64 size = 0;
    juce::int64 mtime = 0; // ms since epoch
    juce::String sha256;
};

// One round robin = one hit group (all mic files of one strike).
struct HitDefinition
{
    int index = 0;
    juce::int64 onsetSample = 0;                // reference mic onset, in file samples
    juce::int64 lengthSamples = 0;              // longest mic file
    juce::int64 startTrim = 0;                  // pre-roll trimmed from every mic equally (QA-08)
    juce::int64 endFadeSamples = 0;             // engine end fade for cut tails (QA-09)
    std::map<juce::String, juce::String> files; // micId -> path ('/' separators; relative to library root or absolute)
    std::map<juce::String, juce::String> rightFiles; // micId -> right-channel file for stereo mics built from L/R files
    std::map<juce::String, FileFingerprint> fingerprints; // keyed by path
    std::map<juce::String, HitCorrection> corrections;    // micId -> correction (identity ones omitted)
};

struct LayerDefinition
{
    int index = 0;
    juce::String name;
    int velLo = 1;
    int velHi = 127;
    float loudnessLufs = 0.0f;
    float gainDb = 0.0f;                        // restored step for per-file normalised libraries (QA-04)
    std::vector<std::vector<float>> covariance; // order = SoundDefinition::mics (LIB-06)
    std::vector<HitDefinition> rr;
};

struct ExcludedFile
{
    juce::String path;
    juce::String check;
    juce::String by { "auto" };
};

struct SoundDefinition
{
    int schema = manifestSchemaVersion;
    juce::String id;
    juce::String name;
    juce::String category;
    juce::StringArray tags;
    juce::StringArray mics; // available mics, in library order
    std::map<juce::String, MicCalibration> calibration;
    float interLayerStepDb = 0.0f;
    std::vector<LayerDefinition> layers;
    int recommendedChokeGroup = 0;
    int recommendedPolyphony = 8;
    bool asRecordedAvailable = true; // false when inter-mic timing could not be recovered (IMP-16)
    std::vector<ExcludedFile> excluded;
    juce::var overrides; // user overrides from Review: { "path/to/field": value }, preserved on re-import (IMP-04)

    int numRoundRobinsMax() const noexcept;
};

struct IndexEntry
{
    juce::String id;
    juce::String name;
    juce::String category;
    juce::StringArray tags;
    juce::String manifestPath; // relative to library root
    int numLayers = 0;
    int maxRoundRobins = 0;
    juce::StringArray mics;
};

struct LibraryIndexData
{
    int schema = manifestSchemaVersion;
    juce::String libraryId;
    std::vector<IndexEntry> sounds;
};
} // namespace drumblend::library
