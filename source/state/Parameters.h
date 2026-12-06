#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// Automatable parameters (SPEC §12, Appendix A). The set, the IDs and the order are frozen (SPEC P-6, PAR-01/02):
// never rename, remove or reorder; only append with a higher version hint.
namespace drumblend::params
{
inline constexpr int numPads = 16;
inline constexpr int maxMicSlots = 8;
inline constexpr int versionHint = 1;

inline constexpr int numParamsPerPad = 10 + maxMicSlots; // 18
inline constexpr int numParamsPerMicSlot = 3;            // level, mute, solo
inline constexpr int totalParameterCount = numPads * numParamsPerPad + maxMicSlots * numParamsPerMicSlot + 1; // 313

// Per-pad parameter names (suffix after "padNN_").
namespace pad
{
inline constexpr const char* level = "level";
inline constexpr const char* pan = "pan";
inline constexpr const char* width = "width";
inline constexpr const char* tune = "tune";
inline constexpr const char* fine = "fine";
inline constexpr const char* start = "start";
inline constexpr const char* attack = "attack";
inline constexpr const char* decay = "decay";
inline constexpr const char* mute = "mute";
inline constexpr const char* solo = "solo";
} // namespace pad

// Per-mic-slot parameter names (suffix after "micN_").
namespace mic
{
inline constexpr const char* level = "level";
inline constexpr const char* mute = "mute";
inline constexpr const char* solo = "solo";
} // namespace mic

inline constexpr const char* masterLevel = "master_level";

// IDs. Indices are 0-based in code; IDs are 1-based for humans: padId (0, "level") == "pad01_level".
juce::String padId (int padIndex, const char* name);
juce::String padMicId (int padIndex, int micSlot);  // "pad01_mic1"
juce::String micId (int micSlot, const char* name); // "mic1_level"

// Fader taper (SPEC MXR-15): -inf at 0, 0 dB at 75 % travel, maxDb at the top.
// -inf is stored as faderMinDb; anything at or below it is silence.
inline constexpr float faderMinDb = -100.0f;
inline constexpr float faderUnityPosition = 0.75f;
inline constexpr float padFaderMaxDb = 12.0f;
inline constexpr float micFaderMaxDb = 12.0f;
inline constexpr float masterFaderMaxDb = 6.0f;

float faderPositionToDb (float position, float maxDb) noexcept;
float faderDbToPosition (float db, float maxDb) noexcept;
juce::NormalisableRange<float> makeFaderRange (float maxDb);
juce::String formatDb (float db, int maximumStringLength = 0);

// Decay: 10 ms ... 20 s; the top value means "Off" (no decay). See DECISIONS D-0003.
inline constexpr float decayMinSeconds = 0.01f;
inline constexpr float decayOffSeconds = 20.0f;
bool isDecayOff (float seconds) noexcept;

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
} // namespace drumblend::params
