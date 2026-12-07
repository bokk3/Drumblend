#include "import/ImportReport.h"

namespace drumblend::importer
{
namespace
{
juce::String esc (const juce::String& s)
{
    return s.replace ("&", "&amp;").replace ("<", "&lt;").replace (">", "&gt;").replace ("\"", "&quot;");
}

juce::String csvField (const juce::String& s)
{
    if (s.containsAnyOf (",\"\n"))
        return "\"" + s.replace ("\"", "\"\"") + "\"";
    return s;
}

juce::String location (const Issue& issue)
{
    juce::StringArray parts;
    if (issue.sound.isNotEmpty())
        parts.add (issue.sound);
    if (issue.layer >= 0)
        parts.add ("layer " + juce::String (issue.layer + 1));
    if (issue.rr >= 0)
        parts.add ("rr " + juce::String (issue.rr + 1));
    if (issue.mic.isNotEmpty())
        parts.add ("mic " + issue.mic);
    return parts.joinIntoString (" / ");
}
} // namespace

juce::String renderCsvReport (const std::vector<Issue>& issues)
{
    juce::String csv { "check,severity,sound,layer,rr,mic,file,message,action,by,blocking\n" };
    for (const auto& i : issues)
    {
        juce::StringArray row { i.check,
                                toString (i.severity),
                                i.sound,
                                i.layer >= 0 ? juce::String (i.layer + 1) : juce::String(),
                                i.rr >= 0 ? juce::String (i.rr + 1) : juce::String(),
                                i.mic,
                                i.file,
                                i.message,
                                i.action,
                                i.by,
                                i.isBlocking() ? "yes" : "no" };
        for (auto& field : row)
            field = csvField (field);
        csv << row.joinIntoString (",") << "\n";
    }
    return csv;
}

juce::String renderHtmlReport (const ReportSummary& summary, const std::vector<Issue>& issues,
                               const library::LibraryDefinition& library,
                               const std::vector<library::SoundDefinition>& sounds)
{
    int errors = 0, warnings = 0, blocking = 0;
    for (const auto& i : issues)
    {
        (i.severity == Severity::error ? errors : warnings)++;
        blocking += i.isBlocking() ? 1 : 0;
    }

    juce::String html;
    html << "<!doctype html><html><head><meta charset=\"utf-8\"><title>Import report - " << esc (summary.libraryName)
         << "</title><style>"
         << "body{font:14px/1.45 -apple-system,Segoe UI,Inter,sans-serif;background:#111317;color:#e7e9ec;margin:24px}"
         << "h1{font-size:22px}h2{font-size:17px;margin-top:28px;border-bottom:1px solid #2c313a;padding-bottom:6px}"
         << "table{border-collapse:collapse;width:100%;margin:8px 0}td,th{border-bottom:1px solid #2c313a;"
         << "padding:4px 8px;text-align:left;vertical-align:top}th{color:#9aa3ae;font-weight:600}"
         << ".error{color:#f44336}.warning{color:#ffc107}.ok{color:#4caf50}.muted{color:#9aa3ae}"
         << ".pill{display:inline-block;padding:1px 8px;border-radius:10px;background:#20242b;margin-right:6px}"
         << "</style></head><body>";

    html << "<h1>Import report: " << esc (summary.libraryName) << "</h1>";
    html << "<p class=\"muted\">Source: " << esc (summary.sourceFolder) << "<br>Pattern: <code>"
         << esc (summary.pattern) << "</code><br>Output: " << esc (summary.outputMode) << "</p>";

    html << "<p>";
    html << "<span class=\"pill\">" << summary.filesFound << " files found</span>";
    html << "<span class=\"pill\">" << summary.filesMapped << " files used</span>";
    html << "<span class=\"pill\">" << static_cast<int> (sounds.size()) << " sounds</span>";
    html << "<span class=\"pill\">" << summary.hitsExcluded << " hits left out</span>";
    html << "<span class=\"pill error\">" << errors << " errors</span>";
    html << "<span class=\"pill warning\">" << warnings << " warnings</span>";
    html << "</p>";

    if (summary.error.isNotEmpty())
        html << "<p class=\"error\">Import failed: " << esc (summary.error) << "</p>";
    else if (blocking > 0)
        html << "<p class=\"error\">" << blocking
             << " error(s) need a decision before the library can be written. Choose a fix for each check below "
                "(profile \"fixes\" or --fix CHECK=ACTION) or leave the affected files out.</p>";
    else if (summary.written)
        html << "<p class=\"ok\">The library was written.</p>";
    else
        html << "<p class=\"muted\">Dry run: nothing was written.</p>";

    // Issues grouped by check, in catalogue order.
    html << "<h2>Checks</h2>";
    for (const auto& check : allChecks())
    {
        std::vector<const Issue*> found;
        for (const auto& i : issues)
            if (i.check == check.id)
                found.push_back (&i);
        if (found.empty())
            continue;

        html << "<h3>" << esc (check.id) << " - " << esc (check.title) << " <span class=\"muted\">("
             << static_cast<int> (found.size()) << ")</span></h3><p class=\"muted\">" << esc (check.explanation)
             << "</p><table><tr><th>Where</th><th>File</th><th>Details</th><th>Action</th></tr>";
        for (const auto* i : found)
        {
            const auto cls = i->isBlocking() ? "error" : (i->action.isEmpty() ? "warning" : "muted");
            html << "<tr><td>" << esc (location (*i)) << "</td><td>" << esc (i->file) << "</td><td>" << esc (i->message)
                 << "</td><td class=\"" << cls << "\">"
                 << (i->action.isNotEmpty()
                         ? esc (describeAction (i->action)) + " <span class=\"muted\">(" + i->by + ")</span>"
                         : juce::String ("needs a decision (recommended: ") + esc (describeAction (i->recommended)) +
                               ")")
                 << "</td></tr>";
        }
        html << "</table>";
    }

    // Calibration per sound.
    html << "<h2>Sounds</h2><p class=\"muted\">Reference mic: " << esc (library.referenceMic) << ", "
         << juce::String (library.sampleRate, 0) << " Hz</p>";
    for (const auto& sound : sounds)
    {
        html << "<h3>" << esc (sound.name) << " <span class=\"muted\">" << esc (sound.category) << " - "
             << static_cast<int> (sound.layers.size()) << " layers, up to " << sound.numRoundRobinsMax()
             << " round robins"
             << (sound.asRecordedAvailable ? "" : ", <span class=\"warning\">As recorded unavailable</span>")
             << "</span></h3>";
        html << "<table><tr><th>Mic</th><th>Trim</th><th>Polarity</th><th>Alignment</th><th>Confidence</th></tr>";
        for (const auto& micId : sound.mics)
        {
            const auto c =
                sound.calibration.count (micId) > 0 ? sound.calibration.at (micId) : library::MicCalibration {};
            const auto ms = library.sampleRate > 0.0 ? c.alignSamples * 1000.0 / library.sampleRate : 0.0;
            html << "<tr><td>" << esc (micId) << "</td><td>" << juce::String (c.trimDb, 1) << " dB</td><td>"
                 << (c.polarity < 0 ? "inverted" : "normal") << "</td><td>" << juce::String (c.alignSamples, 2)
                 << " samples (" << juce::String (ms, 3) << " ms)</td><td>" << juce::String (c.alignConfidence, 2)
                 << "</td></tr>";
        }
        html << "</table><table><tr><th>Layer</th><th>Velocity</th><th>Loudness</th><th>Round robins</th></tr>";
        for (const auto& layer : sound.layers)
            html << "<tr><td>" << esc (layer.name) << "</td><td>" << layer.velLo << "-" << layer.velHi << "</td><td>"
                 << juce::String (layer.loudnessLufs, 1) << " LUFS</td><td>" << static_cast<int> (layer.rr.size())
                 << "</td></tr>";
        html << "</table>";
    }

    html << "</body></html>\n";
    return html;
}
} // namespace drumblend::importer
