#include "state/Parameters.h"

namespace drumblend::params
{
namespace
{
// Below 0 dB the fader follows an amplitude curve gain = (pos / unity)^4, i.e. dB = 80 * log10 (pos / unity).
// This gives roughly -8 dB at 60 % and -24 dB at 37.5 % travel, which feels like a console fader.
constexpr float lowerCurveDbFactor = 80.0f;

juce::String twoDigits (int oneBased)
{
    return juce::String (oneBased).paddedLeft ('0', 2);
}

juce::ParameterID makeId (const juce::String& id)
{
    return juce::ParameterID { id, versionHint };
}

std::unique_ptr<juce::AudioParameterFloat> makeFader (const juce::String& id, const juce::String& name, float maxDb)
{
    return std::make_unique<juce::AudioParameterFloat> (
        makeId (id), name, makeFaderRange (maxDb), 0.0f,
        juce::AudioParameterFloatAttributes()
            .withLabel ("dB")
            .withStringFromValueFunction ([] (float value, int maxLength) { return formatDb (value, maxLength); })
            .withValueFromStringFunction (
                [] (const juce::String& text)
                {
                    const auto trimmed = text.trim();
                    if (trimmed.startsWithIgnoreCase ("-inf"))
                        return faderMinDb;
                    return juce::jmax (faderMinDb, trimmed.getFloatValue());
                }));
}

std::unique_ptr<juce::AudioParameterBool> makeToggle (const juce::String& id, const juce::String& name)
{
    return std::make_unique<juce::AudioParameterBool> (makeId (id), name, false);
}

std::unique_ptr<juce::AudioProcessorParameterGroup> makePadGroup (int padIndex)
{
    const auto padName = "Pad " + juce::String (padIndex + 1);
    auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("pad" + twoDigits (padIndex + 1), padName, "|");

    group->addChild (makeFader (padId (padIndex, pad::level), padName + " Level", padFaderMaxDb));

    group->addChild (std::make_unique<juce::AudioParameterFloat> (
        makeId (padId (padIndex, pad::pan)), padName + " Pan", juce::NormalisableRange<float> (-100.0f, 100.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float value, int)
            {
                const auto rounded = juce::roundToInt (value);
                if (rounded == 0)
                    return juce::String ("C");
                return (rounded < 0 ? "L" : "R") + juce::String (std::abs (rounded));
            })));

    group->addChild (std::make_unique<juce::AudioParameterFloat> (
        makeId (padId (padIndex, pad::width)), padName + " Width", juce::NormalisableRange<float> (0.0f, 200.0f),
        100.0f,
        juce::AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (
            [] (float value, int) { return juce::String (juce::roundToInt (value)); })));

    group->addChild (std::make_unique<juce::AudioParameterInt> (makeId (padId (padIndex, pad::tune)), padName + " Tune",
                                                                -24, 24, 0,
                                                                juce::AudioParameterIntAttributes().withLabel ("st")));

    group->addChild (std::make_unique<juce::AudioParameterFloat> (
        makeId (padId (padIndex, pad::fine)), padName + " Fine", juce::NormalisableRange<float> (-100.0f, 100.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ct").withStringFromValueFunction (
            [] (float value, int)
            {
                const auto rounded = juce::roundToInt (value);
                return (rounded > 0 ? "+" : "") + juce::String (rounded);
            })));

    group->addChild (std::make_unique<juce::AudioParameterFloat> (
        makeId (padId (padIndex, pad::start)), padName + " Start", juce::NormalisableRange<float> (0.0f, 50.0f), 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (
            [] (float value, int) { return juce::String (value, 1); })));

    auto attackRange = juce::NormalisableRange<float> (0.0f, 200.0f);
    attackRange.setSkewForCentre (20.0f);
    group->addChild (std::make_unique<juce::AudioParameterFloat> (
        makeId (padId (padIndex, pad::attack)), padName + " Attack", attackRange, 0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (
            [] (float value, int)
            { return value < 10.0f ? juce::String (value, 1) : juce::String (juce::roundToInt (value)); })));

    auto decayRange = juce::NormalisableRange<float> (decayMinSeconds, decayOffSeconds);
    decayRange.setSkewForCentre (1.0f);
    group->addChild (std::make_unique<juce::AudioParameterFloat> (
        makeId (padId (padIndex, pad::decay)), padName + " Decay", decayRange, decayOffSeconds,
        juce::AudioParameterFloatAttributes().withStringFromValueFunction (
            [] (float seconds, int)
            {
                if (isDecayOff (seconds))
                    return juce::String ("Off");
                if (seconds < 1.0f)
                    return juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms";
                return juce::String (seconds, 2) + " s";
            })));

    group->addChild (makeToggle (padId (padIndex, pad::mute), padName + " Mute"));
    group->addChild (makeToggle (padId (padIndex, pad::solo), padName + " Solo"));

    // Raw mic weights (SPEC MIX-03). Slot 1 defaults to 100 % so a freshly loaded pad is audible.
    for (int slot = 0; slot < maxMicSlots; ++slot)
    {
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            makeId (padMicId (padIndex, slot)), padName + " Mic " + juce::String (slot + 1),
            juce::NormalisableRange<float> (0.0f, 1.0f), slot == 0 ? 1.0f : 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("%").withStringFromValueFunction (
                [] (float value, int) { return juce::String (juce::roundToInt (value * 100.0f)); })));
    }

    return group;
}

std::unique_ptr<juce::AudioProcessorParameterGroup> makeMicGroup()
{
    auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("mics", "Mics", "|");

    for (int slot = 0; slot < maxMicSlots; ++slot)
    {
        const auto micName = "Mic " + juce::String (slot + 1);
        group->addChild (makeFader (micId (slot, mic::level), micName + " Level", micFaderMaxDb));
        group->addChild (makeToggle (micId (slot, mic::mute), micName + " Mute"));
        group->addChild (makeToggle (micId (slot, mic::solo), micName + " Solo"));
    }

    return group;
}
} // namespace

juce::String padId (int padIndex, const char* name)
{
    jassert (juce::isPositiveAndBelow (padIndex, numPads));
    return "pad" + twoDigits (padIndex + 1) + "_" + name;
}

juce::String padMicId (int padIndex, int micSlot)
{
    jassert (juce::isPositiveAndBelow (padIndex, numPads));
    jassert (juce::isPositiveAndBelow (micSlot, maxMicSlots));
    return "pad" + twoDigits (padIndex + 1) + "_mic" + juce::String (micSlot + 1);
}

juce::String micId (int micSlot, const char* name)
{
    jassert (juce::isPositiveAndBelow (micSlot, maxMicSlots));
    return "mic" + juce::String (micSlot + 1) + "_" + name;
}

float faderPositionToDb (float position, float maxDb) noexcept
{
    position = juce::jlimit (0.0f, 1.0f, position);

    if (position >= faderUnityPosition)
        return (position - faderUnityPosition) / (1.0f - faderUnityPosition) * maxDb;

    if (position <= 0.0f)
        return faderMinDb;

    return juce::jmax (faderMinDb, lowerCurveDbFactor * std::log10 (position / faderUnityPosition));
}

float faderDbToPosition (float db, float maxDb) noexcept
{
    if (db <= faderMinDb)
        return 0.0f;

    if (db >= 0.0f)
        return juce::jmin (1.0f, faderUnityPosition + (1.0f - faderUnityPosition) * db / maxDb);

    return faderUnityPosition * std::pow (10.0f, db / lowerCurveDbFactor);
}

juce::NormalisableRange<float> makeFaderRange (float maxDb)
{
    return juce::NormalisableRange<float> (
        faderMinDb, maxDb, [maxDb] (float, float, float position) { return faderPositionToDb (position, maxDb); },
        [maxDb] (float, float, float db) { return faderDbToPosition (db, maxDb); },
        [] (float, float end, float db) { return juce::jlimit (faderMinDb, end, db); });
}

juce::String formatDb (float db, int maximumStringLength)
{
    auto text = db <= faderMinDb + 0.05f ? juce::String ("-inf") : juce::String (db, 1);

    if (db > 0.05f)
        text = "+" + text;

    return maximumStringLength > 0 ? text.substring (0, maximumStringLength) : text;
}

bool isDecayOff (float seconds) noexcept
{
    return seconds >= decayOffSeconds - 0.001f;
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    for (int padIndex = 0; padIndex < numPads; ++padIndex)
        layout.add (makePadGroup (padIndex));

    layout.add (makeMicGroup());

    auto masterGroup = std::make_unique<juce::AudioProcessorParameterGroup> ("master", "Master", "|");
    masterGroup->addChild (makeFader (masterLevel, "Master Level", masterFaderMaxDb));
    layout.add (std::move (masterGroup));

    return layout;
}
} // namespace drumblend::params
