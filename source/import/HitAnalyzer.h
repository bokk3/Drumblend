#pragma once

#include "dsp/LagEstimator.h"
#include "import/ImportPlan.h"
#include "import/ImportProfile.h"

#include <juce_audio_formats/juce_audio_formats.h>

// Stage 5/6 measurement pass: decodes one hit group (all mics of one strike) and measures everything that the
// checks (§6.8) and the calibration (§6.9) need. Memory stays bounded to one hit group (IMP-06).
namespace drumblend::importer
{
struct MicMeasurement
{
    bool present = false;
    bool readable = false;
    juce::String error;
    double sampleRate = 0.0;
    int channels = 0;
    int bitsPerSample = 0;
    bool isFloat = false;
    juce::int64 length = 0;

    float peakDb = -120.0f;
    float firstSampleDb = -120.0f;
    float tailDb = -120.0f;
    float dc = 0.0f;
    int clipRuns = 0;
    bool identicalStereo = false;

    juce::int64 ownOnset = 0; // onset of this mic in its own file
    float loudness = -120.0f; // K-weighted, [reference onset, +300 ms]
    dsp::LagEstimate lag;     // vs the measurement reference mic

    juce::String sha256;
    juce::String rightSha256;
};

struct HitMeasurement
{
    bool analysed = false;
    juce::String measurementReference; // mic id
    juce::int64 referenceOnset = 0;
    double referenceRate = 0.0;
    std::map<juce::String, MicMeasurement> mics;
    std::vector<std::vector<float>>
        correlation; // K-weighted, aligned + polarity-corrected; order = sound mics; NaN = n/a

    const MicMeasurement* find (const juce::String& micId) const;
};

HitMeasurement analyseHit (const PlanHit& hit, const PlanSound& sound, const std::vector<SourceFile>& files,
                           const MicSetup& micSetup, const Thresholds& thresholds, juce::AudioFormatManager& formats);

// Decodes a mic of a hit (whole file, or L+R files combined) into `audio`. Used by measurement and consolidation.
juce::Result loadMicAudio (const MicFiles& micFiles, const std::vector<SourceFile>& files,
                           juce::AudioFormatManager& formats, juce::AudioBuffer<float>& audio, double& sampleRate);

double maxLagMsFor (library::MicKind kind, const Thresholds& thresholds);
} // namespace drumblend::importer
