#include "import/DemoLibrary.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>
#include <complex>
#include <numbers>

namespace drumblend::importer::demo
{
namespace
{
struct Partial
{
    double frequency;
    double amplitude;
    double decay;
    double phase;
    bool modal;
};

std::vector<Partial> partialsFor (const Spec& spec, int sound, int rr)
{
    const auto& s = spec.sounds[static_cast<size_t> (sound)];
    juce::Random layout (static_cast<juce::int64> (spec.seed) * 7919 + sound * 104729);
    juce::Random take (static_cast<juce::int64> (spec.seed) * 15485863 + sound * 1299709 + rr * 2750159);

    static constexpr double ratios[] { 1.0, 1.59, 2.14, 2.30, 2.65, 2.92, 3.16, 3.50 };
    std::vector<Partial> partials;
    for (int p = 0; p < 40; ++p)
    {
        Partial partial {};
        partial.modal = p < 8;
        if (partial.modal)
        {
            partial.frequency = s.fundamentalHz * ratios[p];
            partial.amplitude = 1.0 / (1.0 + p * 0.6);
            partial.decay = s.decaySeconds * (1.0 - p / 12.0);
        }
        else
        {
            partial.frequency = 800.0 * std::pow (14000.0 / 800.0, layout.nextDouble());
            partial.amplitude = 0.22 * s.brightness / (1.0 + (p - 8) * 0.08);
            partial.decay = std::min (0.012 + 0.03 * layout.nextDouble(), 4.0 * s.decaySeconds);
        }
        partial.phase = layout.nextDouble() * juce::MathConstants<double>::twoPi;

        // Round-robin variation: a slightly different strike every take.
        partial.amplitude *= 1.0 + 0.08 * (take.nextDouble() * 2.0 - 1.0);
        partial.decay *= 1.0 + 0.05 * (take.nextDouble() * 2.0 - 1.0);
        partial.phase += 0.3 * (take.nextDouble() * 2.0 - 1.0);
        partials.push_back (partial);
    }

    double sum = 0.0;
    for (const auto& p : partials)
        sum += p.amplitude;
    for (auto& p : partials)
        p.amplitude *= 0.45 / sum;
    return partials;
}

double micResponse (const Mic& mic, double f)
{
    double magnitude = 1.0;
    if (mic.lowpassHz > 0.0)
        magnitude /= std::sqrt (1.0 + (f / mic.lowpassHz) * (f / mic.lowpassHz));
    const auto octaves = std::log2 (f / 4000.0);
    magnitude *= std::pow (10.0, mic.presenceDb / 20.0 * std::exp (-octaves * octaves));
    magnitude *= std::pow (10.0, mic.brightDb / 20.0 * (f * f) / (f * f + 8000.0 * 8000.0));
    return magnitude;
}

void addSource (juce::AudioBuffer<float>& out, const std::vector<Partial>& partials, double velocity,
                double startSeconds, double gain, double sampleRate)
{
    const auto numSamples = out.getNumSamples();
    const auto firstSample = static_cast<int> (std::ceil (startSeconds * sampleRate));
    if (firstSample >= numSamples)
        return;

    std::vector<double> sum (static_cast<size_t> (numSamples), 0.0);
    const auto brightnessScale = std::pow (velocity, 0.6);

    for (const auto& p : partials)
    {
        if (p.frequency >= sampleRate * 0.45)
            continue;
        const auto amplitude = p.amplitude * (p.modal ? 1.0 : brightnessScale);
        const auto omega = juce::MathConstants<double>::twoPi * p.frequency;
        const auto t0 = static_cast<double> (std::max (0, firstSample)) / sampleRate - startSeconds;
        std::complex<double> value =
            amplitude * std::exp (-t0 / p.decay) * std::exp (std::complex<double> (0.0, omega * t0 + p.phase));
        const auto rotator =
            std::exp (-1.0 / (p.decay * sampleRate)) * std::exp (std::complex<double> (0.0, omega / sampleRate));
        for (int n = std::max (0, firstSample); n < numSamples; ++n)
        {
            sum[static_cast<size_t> (n)] += value.imag();
            value *= rotator;
        }
    }

    constexpr double attackSeconds = 0.0005;
    for (int n = std::max (0, firstSample); n < numSamples; ++n)
    {
        const auto t = static_cast<double> (n) / sampleRate - startSeconds;
        const auto envelope = t < attackSeconds ? 0.5 * (1.0 - std::cos (std::numbers::pi * t / attackSeconds)) : 1.0;
        for (int ch = 0; ch < out.getNumChannels(); ++ch)
            out.addSample (ch, n, static_cast<float> (sum[static_cast<size_t> (n)] * envelope * gain * velocity));
    }
}

bool hasColouration (const Mic& mic)
{
    return mic.lowpassHz > 0.0 || std::abs (mic.presenceDb) > 1.0e-9 || std::abs (mic.brightDb) > 1.0e-9;
}

// Mic colouration as a real zero-phase (symmetric, centred) FIR filter: it shapes the spectrum like a microphone
// without moving the sound in time, so the mic delays of the demo stay exact ground truth.
void applyColouration (juce::AudioBuffer<float>& audio, const Mic& mic, double sampleRate)
{
    constexpr int halfLength = 128;
    constexpr int gridSize = 4096;
    std::vector<double> response (gridSize / 2 + 1);
    for (int k = 0; k <= gridSize / 2; ++k)
        response[static_cast<size_t> (k)] = micResponse (mic, std::max (1.0, k * sampleRate / gridSize));

    std::vector<double> taps (2 * halfLength + 1);
    for (int n = -halfLength; n <= halfLength; ++n)
    {
        double sum = response.front() + response.back() * std::cos (std::numbers::pi * n);
        for (int k = 1; k < gridSize / 2; ++k)
            sum += 2.0 * response[static_cast<size_t> (k)] * std::cos (2.0 * std::numbers::pi * k * n / gridSize);
        const auto window = 0.5 + 0.5 * std::cos (std::numbers::pi * n / (halfLength + 1));
        taps[static_cast<size_t> (n + halfLength)] = sum / gridSize * window;
    }

    const auto numSamples = audio.getNumSamples();
    std::vector<float> input (audio.getReadPointer (0), audio.getReadPointer (0) + numSamples);
    for (int i = 0; i < numSamples; ++i)
    {
        double y = 0.0;
        for (int k = -halfLength; k <= halfLength; ++k)
        {
            const auto j = i - k;
            if (j >= 0 && j < numSamples)
                y += taps[static_cast<size_t> (k + halfLength)] * input[static_cast<size_t> (j)];
        }
        audio.setSample (0, i, static_cast<float> (y));
    }
}

bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate, int bits)
{
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file);
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (
        stream, juce::AudioFormatWriterOptions {}
                    .withSampleRate (sampleRate)
                    .withNumChannels (audio.getNumChannels())
                    .withBitsPerSample (bits)
                    .withSampleFormat (bits == 32 ? juce::AudioFormatWriterOptions::SampleFormat::floatingPoint
                                                  : juce::AudioFormatWriterOptions::SampleFormat::integral));
    return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

juce::String key (int s, int l, int r, int m)
{
    return juce::String (s) + "|" + juce::String (l) + "|" + juce::String (r) + "|" + juce::String (m);
}
} // namespace

std::vector<Mic> Spec::defaultMics()
{
    // Condenser (reference), ribbon (darker, farther), dynamic (presence bump, slightly farther).
    return { { "cond", 0.0, 1.0f, 1, 0.0, 0.0, 2.0 },
             { "ribbon", 0.42, 0.55f, 1, 6000.0, 0.0, 0.0 },
             { "dyn", 0.10, 0.7f, 1, 9000.0, 4.0, 0.0 } };
}

std::vector<Sound> Spec::defaultSounds()
{
    return { { "Kick_Deep", "Kick", 55.0, 0.09, 0.6 }, { "Snare_Brass", "Snare", 190.0, 0.07, 1.4 } };
}

juce::String fileNameFor (const Spec& spec, int sound, int layer, int rr, int mic)
{
    const auto& s = spec.sounds[static_cast<size_t> (sound)];
    return spec.naming.replace ("{category}", s.category)
               .replace ("{sound}", s.name)
               .replace ("{mic}", spec.mics[static_cast<size_t> (mic)].token)
               .replace ("{layer}", juce::String (layer + 1).paddedLeft ('0', 2))
               .replace ("{rr}", juce::String (rr + 1).paddedLeft ('0', 2)) +
           ".wav";
}

juce::AudioBuffer<float> renderHit (const Spec& spec, int sound, int layer, int rr, int mic, double sampleRate,
                                    double extraDelaySamples, double preRollMs)
{
    const auto& m = spec.mics[static_cast<size_t> (mic)];
    const auto preRoll = (preRollMs >= 0.0 ? preRollMs : spec.preRollMs) / 1000.0;
    const auto start = preRoll + m.delayMs / 1000.0 + extraDelaySamples / sampleRate;
    const auto velocity =
        spec.layers > 1 ? 0.25 * std::pow (4.0, static_cast<double> (layer) / (spec.layers - 1)) : 1.0;

    const auto length = static_cast<int> (std::round (spec.lengthSeconds * sampleRate + extraDelaySamples));
    juce::AudioBuffer<float> out (1, std::max (1, length));
    out.clear();

    const auto partials = partialsFor (spec, sound, rr);
    const auto gain = static_cast<double> (m.gain) * m.polarity;
    addSource (out, partials, velocity, start, gain, sampleRate);
    addSource (out, partials, velocity, start + 0.009, gain * 0.25, sampleRate); // reflection
    if (hasColouration (m))
        applyColouration (out, m, sampleRate);

    // Natural ending: 30 ms fade (at most a quarter of the file) so every file decays to silence.
    const auto fade = std::max (1, std::min (static_cast<int> (0.03 * sampleRate), out.getNumSamples() / 4));
    for (int i = 0; i < fade && i < out.getNumSamples(); ++i)
    {
        const auto n = out.getNumSamples() - 1 - i;
        const auto g = 0.5 * (1.0 - std::cos (std::numbers::pi * i / fade));
        out.setSample (0, n, static_cast<float> (out.getSample (0, n) * g));
    }
    return out;
}

Result generate (const Spec& input, const juce::File& folder)
{
    auto spec = input;
    Result result;
    result.root = folder;
    folder.createDirectory();

    juce::Random random (static_cast<juce::int64> (spec.seed) * 31337);
    const auto b = spec.breakage;

    if (b == Breakage::movedMics)
        spec.roundRobins = std::max (spec.roundRobins, 4);
    if (b == Breakage::problematicName)
        spec.sounds[0].name = juce::String::fromUTF8 ("Sn\xc3\xa4re #1");
    if (b == Breakage::tooShort)
        spec.sounds.push_back ({ "Click", "Percussion", 3000.0, 0.0004, 1.0 });
    if (b == Breakage::trimmedToTransient)
        for (auto& m : spec.mics)
            m.delayMs = 0.0;

    const auto numSounds = static_cast<int> (spec.sounds.size());
    const auto numMics = static_cast<int> (spec.mics.size());

    for (int s = 0; s < numSounds; ++s)
        for (int l = 0; l < spec.layers; ++l)
            for (int r = 0; r < spec.roundRobins; ++r)
                for (int m = 0; m < numMics; ++m)
                {
                    const bool first = s == 0;
                    const bool firstHit = first && l == 0 && r == 0;
                    auto rate = spec.sampleRate;
                    auto extra = 0.0;
                    auto preRoll = -1.0;
                    auto localSpec = spec;

                    if (first && b == Breakage::individuallyTrimmed && m > 0)
                        extra = std::round (random.nextDouble() * 60.0 - 30.0);
                    if (first && b == Breakage::mixedSampleRates && m == 2)
                        rate = 44100.0;
                    if (firstHit && b == Breakage::longPreRoll)
                        preRoll = 40.0;
                    if (first && b == Breakage::trimmedToTransient)
                        preRoll = 0.0;
                    if (first && b == Breakage::movedMics && m == 1 && r >= 2)
                        localSpec.mics[1].delayMs += 1.5;
                    if (s == numSounds - 1 && b == Breakage::tooShort)
                    {
                        localSpec.lengthSeconds = 0.006;
                        preRoll = 0.5;
                    }

                    auto audio = renderHit (localSpec, s, l, r, m, rate, extra, preRoll);
                    if (extra != 0.0)
                        result.extraOffsets[key (s, l, r, m)] = extra;

                    if (firstHit && b == Breakage::polarityFlip && m == 1)
                        audio.applyGain (-1.0f);
                    if (first && l == spec.layers - 1 && r == 0 && b == Breakage::clipping && m == 0)
                    {
                        audio.applyGain (6.0f);
                        for (int i = 0; i < audio.getNumSamples(); ++i)
                            audio.setSample (0, i, juce::jlimit (-1.0f, 1.0f, audio.getSample (0, i)));
                    }
                    if (firstHit && b == Breakage::dcOffset && m == 1)
                        for (int i = 0; i < audio.getNumSamples(); ++i)
                            audio.setSample (0, i, audio.getSample (0, i) + 0.01f);
                    if (firstHit && b == Breakage::truncatedAttack)
                    {
                        const auto cut = static_cast<int> ((spec.preRollMs + 0.6) * rate / 1000.0);
                        juce::AudioBuffer<float> cutAudio (1, audio.getNumSamples() - cut);
                        cutAudio.copyFrom (0, 0, audio, 0, cut, cutAudio.getNumSamples());
                        audio = std::move (cutAudio);
                    }
                    if (first && l == spec.layers - 1 && r == 0 && b == Breakage::cutTail)
                        audio.setSize (1, static_cast<int> (0.08 * rate), true);
                    if (firstHit && b == Breakage::silentFile && m == 2)
                        audio.applyGain (0.0001f);
                    if (first && b == Breakage::normalisedPerFile)
                        audio.applyGain (0.9886f /
                                         std::max (1.0e-6f, audio.getMagnitude (0, 0, audio.getNumSamples())));

                    const auto file = folder.getChildFile (fileNameFor (spec, s, l, r, m));
                    if (firstHit && b == Breakage::missingMicFile && m == 2)
                        continue;
                    if (firstHit && b == Breakage::corruptFile && m == 1)
                    {
                        file.getParentDirectory().createDirectory();
                        juce::MemoryBlock garbage (4096);
                        juce::Random noise (99);
                        for (size_t i = 0; i < garbage.getSize(); ++i)
                            garbage[i] = static_cast<char> (noise.nextInt (256));
                        std::memcpy (garbage.getData(), "RIFF", 4);
                        file.replaceWithData (garbage.getData(), garbage.getSize());
                        result.files.push_back (file);
                        continue;
                    }

                    writeWav (file, audio, rate, spec.bitsPerSample);
                    result.files.push_back (file);
                }

    if (b == Breakage::duplicateFile && spec.layers > 1 && spec.roundRobins > 1)
    {
        const auto original = folder.getChildFile (fileNameFor (spec, 0, 1, 0, 0));
        const auto copy = folder.getChildFile (fileNameFor (spec, 0, 1, 1, 0));
        copy.deleteFile();
        original.copyFileTo (copy);
    }

    if (b == Breakage::unparsedName)
    {
        const auto notes = folder.getChildFile ("notes.wav");
        writeWav (notes, renderHit (spec, 0, 0, 0, 0, spec.sampleRate), spec.sampleRate, spec.bitsPerSample);
        result.files.push_back (notes);
    }

    return result;
}

juce::StringArray breakageNames()
{
    return { "none",          "individually-trimmed",
             "polarity-flip", "normalised",
             "mixed-rates",   "clipping",
             "dc-offset",     "truncated",
             "long-preroll",  "cut-tail",
             "missing-mic",   "trimmed-to-transient",
             "silent",        "duplicate",
             "corrupt",       "too-short",
             "unparsed-name", "bad-name",
             "moved-mics" };
}

Breakage breakageFromString (const juce::String& name)
{
    const auto index = breakageNames().indexOf (name.trim().toLowerCase());
    return index < 0 ? Breakage::none : static_cast<Breakage> (index);
}
} // namespace drumblend::importer::demo
