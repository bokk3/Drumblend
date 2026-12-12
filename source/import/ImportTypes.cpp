#include "import/ImportTypes.h"

#include <map>

namespace drumblend::importer
{
juce::String toString (Severity severity)
{
    return severity == Severity::error ? "error" : "warning";
}

const std::vector<CheckInfo>& allChecks()
{
    static const std::vector<CheckInfo> checks {
        { "QA-01",
          "Mic files of one hit have different lengths",
          "All microphones recorded the same hit at the same moment, so their files should be equally long. Different "
          "lengths usually mean the files were trimmed one by one.",
          Severity::error,
          { "pad", "exclude" } },
        { "QA-02",
          "Timing between the mics changes from hit to hit",
          "The delay between the microphones should be the same on every hit. Here it varies, which happens when files "
          "were cut separately. Without repair, the mic blend sounds different on every hit.",
          Severity::error,
          { "resync", "onset-align", "exclude", "accept" } },
        { "QA-03",
          "A mic flips polarity on some hits",
          "A microphone is upside down (inverted) on some hits but not on others. Mixed with the other mics this "
          "cancels "
          "low end on those hits.",
          Severity::error,
          { "correct", "exclude" } },
        { "QA-04",
          "Levels look normalised per file, or layers are out of order",
          "The level difference between soft and hard hits, or between microphones, does not look natural. Files may "
          "have been normalised one by one, or the velocity layers are named in the wrong order.",
          Severity::warning,
          { "reorder", "restore-step", "accept" } },
        { "QA-05",
          "File formats don't match",
          "Files of the same microphone use different sample rates, bit depths or channel counts. They need to be "
          "converted to one format (choose 'Consolidate' as output).",
          Severity::error,
          { "convert", "exclude" } },
        { "QA-06",
          "Clipping",
          "The recording contains clipped samples (digital distortion).",
          Severity::warning,
          { "accept", "exclude" } },
        { "QA-07",
          "DC offset",
          "The waveform sits slightly above or below zero, which can cause clicks.",
          Severity::warning,
          { "subtract", "accept" } },
        { "QA-08",
          "Start of the hit is cut off, or starts very late",
          "The file starts in the middle of the hit (the attack is missing), or there is a long silence before the "
          "hit.",
          Severity::warning,
          { "trim", "accept", "exclude" } },
        { "QA-09",
          "End of the hit is cut off",
          "The sound is still ringing at the very end of the file. A short fade avoids a click.",
          Severity::warning,
          { "fade", "accept" } },
        { "QA-10",
          "Missing microphone file",
          "This hit has no file for a microphone that the other hits do have.",
          Severity::error,
          { "absent", "exclude" } },
        { "QA-11",
          "Natural timing between the mics is lost",
          "The files seem to have been trimmed to their own transients, so the natural delay between the microphones "
          "is gone. 'As recorded' will sound the same as 'Aligned'.",
          Severity::warning,
          { "acknowledge" } },
        { "QA-12",
          "Silent file",
          "This microphone file is (almost) silent.",
          Severity::warning,
          { "absent", "exclude" } },
        { "QA-13",
          "Duplicate audio",
          "Two files contain exactly the same audio.",
          Severity::warning,
          { "keep-first", "accept" } },
        { "QA-14",
          "File can't be read",
          "The file is damaged, empty or in an unsupported format.",
          Severity::error,
          { "exclude" } },
        { "QA-15",
          "Unusual file length",
          "The file is very long or very short for a drum hit.",
          Severity::warning,
          { "accept", "exclude" } },
        { "QA-16",
          "File not recognised",
          "The file name doesn't match the naming pattern or uses an unknown mic name, so it is not imported.",
          Severity::warning,
          { "ignore" } },
        { "QA-17",
          "Problematic file name",
          "The name contains characters or a length that not every operating system handles. Consolidated copies get "
          "safe names.",
          Severity::warning,
          { "acknowledge" } },
        { "QA-18",
          "Mics seem to have moved between takes",
          "The timing between the microphones falls into separate groups, as if the mics were moved during the "
          "session.",
          Severity::warning,
          { "keep-majority", "accept" } },
    };
    return checks;
}

const CheckInfo* findCheck (const juce::String& id)
{
    for (const auto& check : allChecks())
        if (check.id == id)
            return &check;
    return nullptr;
}

juce::String describeAction (const juce::String& action)
{
    static const std::map<juce::String, juce::String> descriptions {
        { "pad", "Pad shorter files with silence" },
        { "exclude", "Leave out" },
        { "resync", "Re-sync timing (metadata only)" },
        { "accept", "Keep as is" },
        { "correct", "Correct polarity (metadata only)" },
        { "reorder", "Order layers by loudness" },
        { "restore-step", "Restore the level step between layers" },
        { "convert", "Convert while consolidating" },
        { "subtract", "Remove DC offset (metadata only)" },
        { "trim", "Trim the silence before the hit" },
        { "fade", "Add a short fade at the end" },
        { "absent", "Treat this mic as absent for this hit" },
        { "acknowledge", "Acknowledged" },
        { "keep-first", "Keep the first copy only" },
        { "ignore", "Ignore" },
        { "keep-majority", "Keep the largest group, leave out the rest" },
        { "onset-align", "Align each hit on its transients" },
    };
    const auto it = descriptions.find (action);
    return it != descriptions.end() ? it->second : action;
}
} // namespace drumblend::importer
