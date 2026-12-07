#pragma once

#include "import/LayerSetup.h"
#include "import/MicSetup.h"

#include <map>

// Import profile (SPEC IMP-14): every choice of an import, reusable for the next recording session.
namespace drumblend::importer
{
struct Thresholds
{
    double maxLagMs = 5.0;            // search range for close/overhead mics (§10.5)
    double maxLagRoomMs = 20.0;       // room mics are further away (DECISIONS D-0009)
    double lagWarnMs = 0.05;          // QA-02
    double lagErrorMs = 0.25;         // QA-02
    double zeroLagMs = 0.02;          // QA-11
    float levelRatioSpreadDb = 1.5f;  // QA-04
    float dcDb = -60.0f;              // QA-07
    float silentDb = -60.0f;          // QA-12
    float truncatedDb = -40.0f;       // QA-08
    float tailDb = -60.0f;            // QA-09
    double maxPreRollMs = 20.0;       // QA-08
    double preRollTargetMs = 1.0;     // QA-08 trim target
    double longFileSeconds = 60.0;    // QA-15
    double shortFileMs = 10.0;        // QA-15
    float resyncMinConfidence = 0.5f; // IMP-16
    float alignMinConfidence = 0.3f;  // §10.5 step 6
    double endFadeMs = 5.0;           // QA-09
};

enum class OutputMode
{
    reference,  // manifests point to the original files (default)
    consolidate // copy/convert audio into the library folder
};

juce::String toString (OutputMode mode);

struct ImportProfile
{
    juce::String libraryName;
    juce::String pattern;
    bool caseSensitive = false;
    MicSetup micSetup;
    LayerSetup layerSetup;
    Thresholds thresholds;

    std::map<juce::String, juce::String> fixes;   // check id -> action, chosen explicitly (IMP-08)
    juce::String applyRecommended { "warnings" }; // none | warnings | all
    float restoreLayerStepDb = 6.0f;              // used by the QA-04 "restore-step" fix

    OutputMode outputMode = OutputMode::reference;
    double targetSampleRate = 0.0;       // consolidate only; 0 = keep
    bool monoFromIdenticalStereo = true; // MIC-05
};

juce::var toVar (const ImportProfile& profile);
juce::Result fromVar (const juce::var& data, ImportProfile& profile);
juce::Result saveProfile (const ImportProfile& profile, const juce::File& file);
juce::Result loadProfile (const juce::File& file, ImportProfile& profile);

inline constexpr int profileSchemaVersion = 1;
} // namespace drumblend::importer
