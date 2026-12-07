#pragma once

#include <array>
#include <atomic>

// Metering (SPEC MXR-13/14). The audio thread adds every rendered block to a MeterTap (atomics only, no locks, no
// FIFOs of audio). The GUI takes the accumulated values at frame rate and feeds them to MeterBallistics, which does
// peak hold/fall, the RMS window, the correlation and the clip latch.
namespace drumblend::engine
{
// What a MeterTap gathered since the last take().
struct MeterReading
{
    std::array<float, 2> peak {};       // linear, max |x|
    std::array<float, 2> sumSquares {}; // sum of x^2
    float sumProduct = 0.0f;            // sum of L * R (correlation)
    int samples = 0;
    bool clipped = false; // a sample above 0 dBFS
};

class MeterTap
{
public:
    // Audio thread. right may equal left (mono).
    void add (const float* left, const float* right, int numSamples) noexcept;

    // GUI thread: returns everything since the last take and starts over.
    MeterReading take() noexcept;

private:
    std::array<std::atomic<float>, 2> peak {};
    std::array<std::atomic<float>, 2> sumSquares {};
    std::atomic<float> sumProduct { 0.0f };
    std::atomic<int> samples { 0 };
    std::atomic<bool> clipped { false };
};

class MeterBallistics
{
public:
    static constexpr float floorDb = -100.0f;
    static constexpr double holdSeconds = 1.0;      // MXR-13
    static constexpr float fallDbPerSecond = 20.0f; // MXR-13
    static constexpr double rmsWindowSeconds = 0.3; // MXR-13

    // elapsedSeconds: time since the previous update. sampleRate: to size the RMS window.
    void update (const MeterReading& reading, double elapsedSeconds, double sampleRate) noexcept;
    void reset() noexcept;

    float getPeakDb (int channel) const noexcept { return peakDb[static_cast<size_t> (channel & 1)]; }
    float getRmsDb (int channel) const noexcept { return rmsDb[static_cast<size_t> (channel & 1)]; }
    // -1 ... +1 over the RMS window; 0 while silent.
    float getCorrelation() const noexcept { return correlation; }
    // Latched until clearClip() (the user clicks the LED).
    bool isClipped() const noexcept { return clip; }
    void clearClip() noexcept { clip = false; }

private:
    struct Frame
    {
        double sumL = 0.0, sumR = 0.0, sumLR = 0.0;
        long long samples = 0;
    };
    static constexpr int maxFrames = 128;

    std::array<float, 2> peakDb { floorDb, floorDb };
    std::array<double, 2> holdLeft {};
    std::array<float, 2> rmsDb { floorDb, floorDb };
    float correlation = 0.0f;
    bool clip = false;

    std::array<Frame, maxFrames> frames {};
    int firstFrame = 0, numFrames = 0;
    Frame total;
};

// Momentary loudness of the master (§11.1, a Should; ITU-R BS.1770 / EBU R 128): the audio thread K-weights the Main
// bus and accumulates the mean square; the GUI keeps a 400 ms window.
class LoudnessTap
{
public:
    void prepare (double sampleRate) noexcept; // non-audio thread, before processing
    void reset() noexcept;                     // filter state (audio thread or before processing)

    // Audio thread. right may equal left (mono content counts on both channels, as BS.1770 sums channels).
    void add (const float* left, const float* right, int numSamples) noexcept;

    struct Reading
    {
        double sumSquares = 0.0; // K-weighted, summed over both channels
        int samples = 0;
    };
    Reading take() noexcept; // GUI thread

private:
    struct Biquad
    {
        double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    };
    struct State
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    };
    static double run (const Biquad& f, State& s, double x) noexcept;

    Biquad shelf, highPass;
    std::array<std::array<State, 2>, 2> state {}; // [channel][stage]
    std::atomic<float> sumSquares { 0.0f };
    std::atomic<int> samples { 0 };
};

class LoudnessMeter
{
public:
    static constexpr double windowSeconds = 0.4; // momentary (EBU R 128)
    static constexpr float floorLufs = -100.0f;

    void update (const LoudnessTap::Reading& reading, double elapsedSeconds, double sampleRate) noexcept;
    void reset() noexcept;
    float getMomentaryLufs() const noexcept { return lufs; }

private:
    struct Frame
    {
        double sum = 0.0;
        long long samples = 0;
    };
    static constexpr int maxFrames = 128;
    std::array<Frame, maxFrames> frames {};
    int firstFrame = 0, numFrames = 0;
    Frame total;
    float lufs = floorLufs;
};
} // namespace drumblend::engine
