// drumblend-import: command-line front-end of the import pipeline (SPEC IMP-15).

#include "BuildInfo.h"
#include "import/DemoLibrary.h"
#include "import/Importer.h"

#include <iostream>

using namespace drumblend::importer;

namespace
{
constexpr int exitOk = 0;
constexpr int exitIssues = 1;
constexpr int exitUsage = 2;
constexpr int exitFailure = 3;

void print (const juce::String& text)
{
    std::cout << text.toStdString() << std::endl;
}

void printUsage()
{
    print (juce::String ("drumblend-import ") + drumblend::build::versionFull + R"(

Usage:
  drumblend-import detect   <source-folder> [--write-profile <file.dbimport>]
  drumblend-import validate <source-folder> [options]
  drumblend-import import   <source-folder> --out <library-folder> [options]
  drumblend-import --profile <file.dbimport> --source <dir> --out <library-folder> [options]
  drumblend-import demo     <output-folder> [--break <name>] [--rate <hz>]

Options:
  --source <dir>              source recordings folder (alternative to positional <source-folder>)
  --profile <file>            import profile (.dbimport); without one, the naming is auto-detected
  --pattern "<pattern>"       naming pattern, e.g. "{category}/{sound}/{sound}__{mic}__v{layer}__rr{rr}"
  --name "<library name>"
  --layers token|loudness     where velocity layers come from
  --mode reference|consolidate
  --sample-rate <hz>          target rate when consolidating
  --fix <CHECK>=<action>      decide a check, e.g. --fix QA-02=resync (repeatable)
  --apply-recommended none|warnings|all   (default: warnings; errors always need a decision)
  --strict                    any warning or error fails the import (exit code 1), nothing is written
  --full                      re-analyse everything instead of reusing unchanged sounds
  --threads <n>
  --report <file.html>        also save the HTML report here (a CSV is written next to it)

Exit codes: 0 ok, 1 unresolved issues, 2 usage error, 3 failure.
Breakages for 'demo': )" +
           juce::StringArray (demo::breakageNames()).joinIntoString (", "));
}

struct Options
{
    juce::String command;
    juce::File source;
    juce::File out;
    juce::File profileFile;
    juce::File writeProfile;
    juce::File report;
    juce::String pattern, name, layers, mode, applyRecommended, breakage;
    double sampleRate = 0.0;
    int threads = 0;
    bool strict = false;
    bool full = false;
    std::map<juce::String, juce::String> fixes;
};

juce::File toFile (const juce::String& path)
{
    return juce::File::getCurrentWorkingDirectory().getChildFile (path.unquoted());
}

bool parse (int argc, char* argv[], Options& options, juce::String& error)
{
    if (argc < 2)
    {
        error = "missing arguments";
        return false;
    }
    int start = 1;
    const juce::String first (argv[1]);
    if (first.startsWith ("--"))
    {
        // SPEC IMP-15 shorthand: drumblend-import --profile ... --source <dir> --out <dir>
        options.command = "import";
    }
    else
    {
        options.command = first;
        start = 2;
        if (start < argc && ! juce::String (argv[start]).startsWith ("--"))
            options.source = toFile (juce::String::fromUTF8 (argv[start++]));
    }

    for (int i = start; i < argc; ++i)
    {
        const juce::String arg (argv[i]);
        auto value = [&]() -> juce::String
        {
            if (i + 1 >= argc)
            {
                error = arg + " needs a value";
                return {};
            }
            return juce::String::fromUTF8 (argv[++i]);
        };

        if (arg == "--source")
            options.source = toFile (value());
        else if (arg == "--out")
            options.out = toFile (value());
        else if (arg == "--profile")
            options.profileFile = toFile (value());
        else if (arg == "--write-profile")
            options.writeProfile = toFile (value());
        else if (arg == "--report")
            options.report = toFile (value());
        else if (arg == "--pattern")
            options.pattern = value();
        else if (arg == "--name")
            options.name = value();
        else if (arg == "--layers")
            options.layers = value();
        else if (arg == "--mode")
            options.mode = value();
        else if (arg == "--apply-recommended")
            options.applyRecommended = value();
        else if (arg == "--break")
            options.breakage = value();
        else if (arg == "--sample-rate" || arg == "--rate")
            options.sampleRate = value().getDoubleValue();
        else if (arg == "--threads")
            options.threads = value().getIntValue();
        else if (arg == "--strict")
            options.strict = true;
        else if (arg == "--full")
            options.full = true;
        else if (arg == "--fix")
        {
            const auto fix = value();
            if (! fix.containsChar ('='))
            {
                error = "--fix expects CHECK=action";
                return false;
            }
            options.fixes[fix.upToFirstOccurrenceOf ("=", false, false).trim().toUpperCase()] =
                fix.fromFirstOccurrenceOf ("=", false, false).trim();
        }
        else
        {
            error = "unknown option " + arg;
            return false;
        }
        if (error.isNotEmpty())
            return false;
    }
    if (options.source == juce::File())
    {
        error = "missing source folder (pass <source-folder> or --source <dir>)";
        return false;
    }
    return true;
}

int runDetect (const Options& options)
{
    const auto starter = makeStarterProfile (options.source);
    if (starter.error.isNotEmpty())
    {
        print ("Error: " + starter.error);
        return exitFailure;
    }

    print ("Proposed naming patterns:");
    for (const auto& p : starter.proposals)
        print ("  " + juce::String (juce::roundToInt (p.confidence * 100.0f)) + "%  " + p.pattern + "\n        (" +
               juce::String (p.matchedFiles) + " files; " + p.description + ")");

    print ("\nSuggested microphones:");
    for (const auto& mic : starter.profile.micSetup.mics)
        print ("  " + mic.id.paddedRight (' ', 8) + " " + mic.name.paddedRight (' ', 14) + " " +
               drumblend::library::toString (mic.kind).paddedRight (' ', 9) + " tokens: " +
               (mic.isSplitStereo() ? mic.leftToken + " + " + mic.rightToken : mic.tokens.joinIntoString (", ")));
    print ("\nVelocity layers from: " + toString (starter.profile.layerSetup.source));

    if (options.writeProfile != juce::File())
    {
        if (auto saved = saveProfile (starter.profile, options.writeProfile); saved.failed())
        {
            print ("Error: " + saved.getErrorMessage());
            return exitFailure;
        }
        print ("\nProfile written to " + options.writeProfile.getFullPathName() + " - review it, then run 'import'.");
    }
    return exitOk;
}

int runDemo (const Options& options)
{
    demo::Spec spec;
    if (options.breakage.isNotEmpty())
    {
        if (! demo::breakageNames().contains (options.breakage))
        {
            print ("Unknown breakage " + options.breakage);
            return exitUsage;
        }
        spec.breakage = demo::breakageFromString (options.breakage);
    }
    if (options.sampleRate > 0.0)
        spec.sampleRate = options.sampleRate;

    const auto result = demo::generate (spec, options.source);
    print ("Wrote " + juce::String (static_cast<int> (result.files.size())) + " files to " +
           options.source.getFullPathName());
    print ("Naming: " + spec.naming);
    return exitOk;
}

int runImportCommand (const Options& options, bool dryRun)
{
    ImportRequest request;
    request.sourceFolder = options.source;
    request.libraryRoot = options.out;
    request.dryRun = dryRun;
    request.incremental = ! options.full;
    request.numThreads = options.threads;

    if (options.profileFile != juce::File())
        if (auto loaded = loadProfile (options.profileFile, request.profile); loaded.failed())
        {
            print ("Error: " + loaded.getErrorMessage());
            return exitFailure;
        }

    auto& profile = request.profile;
    if (options.pattern.isNotEmpty())
        profile.pattern = options.pattern;
    if (options.name.isNotEmpty())
        profile.libraryName = options.name;
    if (profile.libraryName.isEmpty())
        profile.libraryName = dryRun ? options.source.getFileName() : options.out.getFileName();
    if (options.layers.isNotEmpty())
        profile.layerSetup.source = layerSourceFromString (options.layers);
    if (options.mode.isNotEmpty())
        profile.outputMode = options.mode == "consolidate" ? OutputMode::consolidate : OutputMode::reference;
    if (options.sampleRate > 0.0)
        profile.targetSampleRate = options.sampleRate;
    if (options.applyRecommended.isNotEmpty())
        profile.applyRecommended = options.applyRecommended;
    for (const auto& [check, action] : options.fixes)
    {
        const auto* info = findCheck (check);
        if (info == nullptr || ! (info->actions.contains (action) || (check == "QA-02" && action == "onset-align")))
        {
            print ("Error: \"" + action + "\" is not a valid action for " + check);
            return exitUsage;
        }
        profile.fixes[check] = action;
    }

    juce::String lastStage;
    int lastPercent = -1;
    request.progress = [&] (const Progress& p)
    {
        const auto percent = p.total > 0 ? p.done * 100 / p.total : 0;
        if (p.stage != lastStage || percent >= lastPercent + 10)
        {
            print ("  " + p.stage + (p.total > 0 ? " " + juce::String (percent) + "%" : juce::String()));
            lastStage = p.stage;
            lastPercent = percent;
        }
    };

    auto writeReport = [&] (const ImportResult& r)
    {
        if (options.report != juce::File())
        {
            options.report.replaceWithText (r.reportHtml, false, false, "\n");
            options.report.withFileExtension ("csv").replaceWithText (r.reportCsv, false, false, "\n");
        }
    };

    if (options.strict && ! dryRun)
    {
        auto check = request;
        check.dryRun = true;
        check.profile.applyRecommended = "none";
        const auto checked = runImport (check);
        if (! checked.error.isEmpty() || ! checked.issues.empty())
        {
            writeReport (checked);
            print ("Strict mode: " + juce::String (static_cast<int> (checked.issues.size())) +
                   " issue(s) found, nothing written." +
                   (checked.error.isNotEmpty() ? " Error: " + checked.error : juce::String()));
            for (const auto& issue : checked.issues)
                print ("  " + issue.check + " " + toString (issue.severity) + "  " + issue.sound + " " + issue.file +
                       "  " + issue.message);
            return checked.error.isNotEmpty() ? exitFailure : exitIssues;
        }
    }

    const auto result = runImport (request);
    writeReport (result);

    if (result.error.isNotEmpty())
    {
        print ("Error: " + result.error);
        return exitFailure;
    }

    const auto& s = result.stats;
    print ("\nPattern: " + result.effectiveProfile.pattern);
    print (juce::String (s.filesFound) + " files found, " + juce::String (s.filesMapped) + " used, " +
           juce::String (s.sounds) + " sounds (" + juce::String (s.soundsAnalysed) + " analysed, " +
           juce::String (s.soundsReused) + " unchanged), " + juce::String (s.hitsExcluded) + " hits left out, " +
           juce::String (s.seconds, 1) + " s");

    int errors = 0, warnings = 0;
    for (const auto& issue : result.issues)
        (issue.severity == Severity::error ? errors : warnings)++;
    print (juce::String (errors) + " error(s), " + juce::String (warnings) + " warning(s), " +
           juce::String (result.blockingIssues) + " need a decision");

    int shown = 0;
    for (const auto& issue : result.issues)
        if (issue.isBlocking() && shown++ < 25)
            print ("  " + issue.check + "  " + issue.sound + (issue.mic.isNotEmpty() ? " [" + issue.mic + "]" : "") +
                   "  " + issue.message + "  -> recommended: --fix " + issue.check + "=" + issue.recommended);

    if (result.written)
        print ("Library written to " + options.out.getFullPathName() + " (report: import-report.html)");
    else if (! dryRun)
        print ("Nothing written: decide the checks above (--fix, profile \"fixes\" or --apply-recommended all).");

    if (options.strict && ! result.issues.empty())
        return exitIssues;
    return result.blockingIssues > 0 ? exitIssues : exitOk;
}
} // namespace

int main (int argc, char* argv[])
{
    Options options;
    juce::String error;
    if (argc >= 2 && (juce::String (argv[1]) == "--help" || juce::String (argv[1]) == "-h"))
    {
        printUsage();
        return exitOk;
    }
    if (! parse (argc, argv, options, error))
    {
        print ("Error: " + error + "\n");
        printUsage();
        return exitUsage;
    }

    if (options.command == "detect")
        return runDetect (options);
    if (options.command == "demo")
        return runDemo (options);
    if (options.command == "validate")
        return runImportCommand (options, true);
    if (options.command == "import")
    {
        if (options.out == juce::File())
        {
            print ("Error: import needs --out <library-folder>");
            return exitUsage;
        }
        return runImportCommand (options, false);
    }

    print ("Error: unknown command " + options.command + "\n");
    printUsage();
    return exitUsage;
}
