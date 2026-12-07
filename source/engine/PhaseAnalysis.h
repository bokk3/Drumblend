#pragma once

#include "engine/Blend.h"
#include "engine/SoundData.h"

#include <vector>

// Phase analysis on a loaded sound (SPEC §10.5, MIX-07). Runs on a non-audio thread; works on the audio in RAM,
// with every per-hit import correction (LIB-16) applied, so it measures what the engine plays.
namespace drumblend::engine
{
enum class AlignBy
{
    correlation, // PH-12 default: maximises low/mid coherence
    onset        // aligns detected transients
};

struct MicAlignment
{
    double offset = 0.0; // proposed start offset vs the reference mic, source samples (PH-10 convention)
    double spread = 0.0; // max - min over the hits (feeds the confidence display, QA-02)
    float confidence = 0.0f;
    bool flipPolarity = false; // the mic plays inverted against the reference with its library polarity
    bool applied = false;      // confident enough to use (confidence >= 0.3, peak inside the search range)
};

struct AlignmentAnalysis
{
    int layer = -1;
    int referenceMic = 0;
    std::vector<MicAlignment> mics; // sound mic order; the reference mic is offset 0, applied
};

// §10.5 on the hits of one layer (-1 = loudest), all round robins. Search range +-maxLagMs.
// referenceMic: sound mic index to align to; -1 = the library's reference mic.
AlignmentAnalysis analyseAlignment (const SoundData& sound, int layer, AlignBy by, double maxLagMs = 5.0,
                                    int referenceMic = -1);

// MIX-07: normalised covariance of the K-weighted mics as the engine plays them with the given start offsets
// (source samples per sound mic) and the library polarity, window onset .. onset + 300 ms, mean over the round robins
// of one layer (-1 = loudest).
MicCovariance measureCovariance (const SoundData& sound, const std::array<double, maxMicsPerSound>& offsets,
                                 int layer = -1);
} // namespace drumblend::engine
