#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "EngineRig.h"
#include "PluginEditor.h"
#include "gui/BrowserView.h"
#include "gui/ImportWizard.h"
#include "import/DemoLibrary.h"
#include "import/ImportSession.h"
#include "import/LibraryWriter.h"
#include "import/PatternDetector.h"
#include "import/SourceScanner.h"
#include "library/LibraryRegistry.h"
#include "library/ManifestJson.h"

#include <thread>

// M5b: the Import Wizard's model and GUI, the library registry and manager, live updates, and the M5b tests of
// SPEC §18.2 (T-IMP-9, T-IMP-10, T-LIB-1, T-LIB-2).
using namespace drumblend;
using namespace drumblend::importer;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
juce::File makeSource (const juce::File& folder, const std::vector<demo::Sound>& sounds = demo::Spec::defaultSounds())
{
    demo::Spec spec;
    spec.sounds = sounds;
    spec.naming = "{sound}_{mic}_{layer}_{rr}";
    demo::generate (spec, folder);
    return folder;
}

// Every manifest of a library, by relative path.
std::map<juce::String, juce::String> manifests (const juce::File& root)
{
    std::map<juce::String, juce::String> result;
    for (const auto& f : root.findChildFiles (juce::File::findFiles, true, "*.json"))
        result[f.getRelativePathFrom (root).replaceCharacter ('\\', '/')] = f.loadFileAsString();
    return result;
}

void writeBytes (const juce::File& file, const juce::MemoryBlock& data)
{
    REQUIRE (file.replaceWithData (data.getData(), data.getSize()));
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Wizard session = CLI: the same profile writes the same library (M5b DoD)", "[library][wizard]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");

    ImportSession session;
    session.sourceFolder = source;
    session.libraryRoot = temp / "wizard";
    REQUIRE (session.scan (true).wasOk());
    CHECK (session.getConfidence() > 0.9f);
    CHECK (session.countMapped() == static_cast<int> (session.getFiles().size()));
    CHECK (session.profile.micSetup.includedMics().size() == 3);
    const auto analysed = session.analyse (nullptr, nullptr);
    REQUIRE (analysed.error.isEmpty());
    CHECK (session.quickPathAvailable()); // GUI-60
    REQUIRE (session.write (nullptr, nullptr).written);
    CHECK (ImportSession::profileFileOf (session.libraryRoot).existsAsFile());

    // The CLI path: runImport with the profile the wizard saved.
    ImportProfile profile;
    REQUIRE (loadProfile (ImportSession::profileFileOf (session.libraryRoot), profile).wasOk());
    ImportRequest request;
    request.sourceFolder = source;
    request.libraryRoot = temp / "cli";
    request.profile = profile;
    REQUIRE (runImport (request).written);

    const auto a = manifests (temp / "wizard");
    const auto b = manifests (temp / "cli");
    REQUIRE (a.size() == b.size());
    for (const auto& [path, text] : a)
    {
        INFO (path.toStdString());
        REQUIRE (b.count (path) == 1);
        CHECK (b.at (path) == text);
    }
}

TEST_CASE ("Import sessions: manual assignments, review overrides, save and resume (GUI-51, GUI-55, IMP-05)",
           "[library][wizard]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");
    // One file the pattern cannot read.
    const auto odd = source.getChildFile ("Kick_Deep_cond_03_01.wav");
    REQUIRE (odd.existsAsFile());
    REQUIRE (odd.moveFileTo (source.getChildFile ("oddly named take.wav")));

    ImportSession session;
    session.sourceFolder = source;
    session.libraryRoot = temp / "lib";
    const auto scanned = session.scan (true);
    INFO (scanned.getErrorMessage().toStdString());
    REQUIRE (scanned.wasOk());
    const auto total = static_cast<int> (session.getFiles().size());
    CHECK (session.countMapped() == total - 1);

    session.assign ({ "oddly named take" }, { "Kick_Deep", "cond", "03", "01", {} });
    CHECK (session.countMapped() == total);

    // Review: a trim for one mic of one sound.
    REQUIRE (session.analyse (nullptr, nullptr).error.isEmpty());
    const auto kick = session.getLastResult().sounds.front().id;
    session.setOverride (kick, "calibration/dyn/trimDb", -4.5);

    // Save, resume in a new session, write.
    REQUIRE (session.save (temp / "s.dbsession").wasOk());
    ImportSession resumed;
    REQUIRE (resumed.load (temp / "s.dbsession").wasOk());
    CHECK (resumed.sourceFolder == source);
    CHECK (resumed.assignments.size() == 1);
    REQUIRE (resumed.scan (false).wasOk());
    CHECK (resumed.countMapped() == total);
    const auto result = resumed.write (nullptr, nullptr);
    REQUIRE (result.written);
    const auto written = std::find_if (result.sounds.begin(), result.sounds.end(),
                                       [&] (const library::SoundDefinition& s) { return s.id == kick; });
    REQUIRE (written != result.sounds.end());
    CHECK (written->calibration.at ("dyn").trimDb == Approx (-4.5f));
    // Every hit of the kick is complete again (the assigned file filled its gap).
    for (const auto& layer : written->layers)
        for (const auto& hit : layer.rr)
            CHECK (hit.files.size() == 3);
}

TEST_CASE ("Adding sounds to an existing library keeps its sounds and mic IDs (LIB-21, LIB-23)", "[library][wizard]")
{
    TempFolder temp;
    const auto sounds = demo::Spec::defaultSounds();
    const auto first = makeSource (temp / "kick", { sounds[0] });
    const auto second = makeSource (temp / "snare", { sounds[1] });

    ImportSession session;
    session.sourceFolder = first;
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    ImportSession add;
    REQUIRE (loadProfile (ImportSession::profileFileOf (temp / "lib"), add.profile).wasOk());
    add.sourceFolder = second;
    add.libraryRoot = temp / "lib";
    add.addToExisting = true;
    REQUIRE (add.scan (false).wasOk());
    const auto result = add.write (nullptr, nullptr);
    REQUIRE (result.written);
    CHECK (result.sounds.size() == 2);
    CHECK (result.library.mics.size() == 3);

    library::LibraryIndexData index;
    REQUIRE (library::manifest::readFile ((temp / "lib").getChildFile ("index.json"), index).wasOk());
    CHECK (index.sounds.size() == 2);
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Library registry: add, rename, remove, other processes, offline (LIB-19..22)", "[library][registry]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");
    ImportSession session;
    session.sourceFolder = source;
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    REQUIRE (session.write (nullptr, nullptr).written);

    library::LibraryRegistry registry (temp / "libraries.json");
    REQUIRE (registry.addOrUpdate (temp / "lib", source, "Profile").wasOk());
    auto entries = registry.getEntries();
    REQUIRE (entries.size() == 1);
    const auto id = entries[0].libraryId;
    CHECK (entries[0].soundCount == 2);
    CHECK (entries[0].mics.size() == 3);
    CHECK (entries[0].bytes > 0);
    CHECK (entries[0].online);
    CHECK (entries[0].sourceFolders == juce::StringArray { source.getFullPathName() });
    CHECK (registry.addOrUpdate (temp / "src").failed()); // not a library

    // Another process (or instance) sees the change after re-reading the file (LIB-19).
    library::LibraryRegistry other (temp / "libraries.json");
    REQUIRE (other.getEntries().size() == 1);
    REQUIRE (registry.rename (id, "Studio A").wasOk());
    REQUIRE (other.reload().wasOk());
    CHECK (other.getEntries()[0].name == "Studio A");
    library::LibraryDefinition definition;
    REQUIRE (library::manifest::readFile ((temp / "lib").getChildFile ("library.json"), definition).wasOk());
    CHECK (definition.name == "Studio A"); // kits match libraries by name (LIB-18)

    // Offline while the folder is away, back when it returns (LIB-22).
    REQUIRE ((temp / "lib").moveFileTo (temp / "away"));
    REQUIRE (other.reload().wasOk());
    CHECK_FALSE (other.getEntries()[0].online);
    REQUIRE ((temp / "away").moveFileTo (temp / "lib"));
    REQUIRE (other.reload().wasOk());
    CHECK (other.getEntries()[0].online);

    // LIB-22: a reference-in-place library also goes offline when its source recordings folder is unplugged.
    REQUIRE (source.moveFileTo (temp / "src-away"));
    REQUIRE (other.reload().wasOk());
    CHECK_FALSE (other.getEntries()[0].online);
    REQUIRE ((temp / "src-away").moveFileTo (source));
    REQUIRE (other.reload().wasOk());
    CHECK (other.getEntries()[0].online);

    registry.remove (id);
    CHECK (registry.getEntries().empty());
    CHECK ((temp / "lib").isDirectory()); // removing from the list deletes nothing
}

TEST_CASE ("T-LIB-1: a project resolves after its library is removed and imported again", "[library][relink]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");
    auto import = [&] (const juce::File& root, const juce::String& name)
    {
        ImportSession s;
        s.sourceFolder = source;
        s.libraryRoot = root;
        REQUIRE (s.scan (true).wasOk());
        s.profile.libraryName = name;
        REQUIRE (s.write (nullptr, nullptr).written);
    };
    import (temp / "first", "First Import");

    juce::MemoryBlock saved;
    juce::AudioBuffer<float> reference;
    const std::vector<Event> notes { { 0, noteOn (36, 120) }, { 4000, noteOn (37, 70) }, { 8000, noteOn (36, 40) } };
    juce::String originalId;
    {
        Rig rig;
        rig.put (0, temp / "first", "Kick_Deep");
        rig.put (1, temp / "first", "Snare_Brass");
        originalId = rig.processor.getKit().getPadProperty (0, state::kitIds::libraryId).toString();
        reference = rig.render (12000, notes);
        rig.processor.getStateInformation (saved);
    }

    // The library goes, the same recordings are imported again under a different name -> genuinely different libraryId.
    (temp / "first").deleteRecursively();
    import (temp / "again", "Reimported Elsewhere");
    library::LibraryDefinition againDef;
    REQUIRE (library::manifest::readFile ((temp / "again").getChildFile ("library.json"), againDef).wasOk());
    REQUIRE (againDef.id != originalId);
    {
        Rig probe;
        REQUIRE (probe.processor.getRegistry().addOrUpdate (temp / "again", source).wasOk());
    }

    Rig rig;
    rig.processor.setStateInformation (saved.getData(), static_cast<int> (saved.getSize()));
    rig.settle();
    CHECK (rig.processor.getKit().getPadStatus (0).state == state::PadState::ready);
    CHECK (rig.processor.getKit().getPadStatus (1).state == state::PadState::ready);
    CHECK (rig.processor.getKit().getPadProperty (0, state::kitIds::libraryId).toString() == againDef.id);
    CHECK (identical (rig.render (12000, notes), reference));
}

TEST_CASE ("T-LIB-2: a second import into the same library is refused with a clear message", "[library][write]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");
    const auto root = temp / "lib";

    // Another instance holds the library's import lock (as during its Write step), in this process (two instances in
    // one DAW) and, through it, for other processes.
    auto other = std::make_unique<ImportLock> (root);
    REQUIRE (other->isHeld());
    temp.dir.getChildFile (".lib.import-lock").replaceWithText ("Logic Pro on Studio-Mac, started now");

    ImportSession session;
    session.sourceFolder = source;
    session.libraryRoot = root;
    REQUIRE (session.scan (true).wasOk());
    const auto refused = session.write (nullptr, nullptr);
    CHECK_FALSE (refused.written);
    CHECK (refused.error.contains ("Another import is writing to this library"));
    CHECK (refused.error.contains ("Logic Pro on Studio-Mac")); // IMP-12: who is importing
    CHECK_FALSE (root.exists());                                // nothing half-written

    other.reset();
    CHECK (session.write (nullptr, nullptr).written);
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("T-IMP-9: damaged audio files are reported, never crash or allocate their claims", "[library][import][fuzz]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src", { demo::Spec::defaultSounds()[0] });
    const auto good = source.getChildFile ("Kick_Deep_cond_01_01.wav");
    juce::MemoryBlock wav;
    REQUIRE (good.loadFileAsData (wav));
    REQUIRE (wav.getSize() > 100);

    auto patched = [&] (std::function<void (juce::MemoryBlock&)> change)
    {
        auto copy = wav;
        change (copy);
        return copy;
    };
    auto put32 = [] (juce::MemoryBlock& b, size_t offset, juce::uint32 value)
    {
        for (size_t i = 0; i < 4; ++i)
            static_cast<juce::uint8*> (b.getData())[offset + i] = static_cast<juce::uint8> (value >> (8 * i));
    };
    auto put16 = [] (juce::MemoryBlock& b, size_t offset, juce::uint16 value)
    {
        static_cast<juce::uint8*> (b.getData())[offset] = static_cast<juce::uint8> (value);
        static_cast<juce::uint8*> (b.getData())[offset + 1] = static_cast<juce::uint8> (value >> 8);
    };
    juce::MemoryBlock random (4096);
    juce::Random rng (7);
    rng.fillBitsRandomly (random.getData(), random.getSize());

    // Canonical 44-byte header: channels at 22, data size at 40.
    const std::vector<std::pair<juce::String, juce::MemoryBlock>> damaged {
        { "truncated header", juce::MemoryBlock (wav.getData(), 20) },
        { "absurd length", patched ([&] (juce::MemoryBlock& b) { put32 (b, 40, 0x7ffffff0u); }) },
        { "wrong RIFF size", patched ([&] (juce::MemoryBlock& b) { put32 (b, 4, 12); }) },
        { "absurd channels", patched ([&] (juce::MemoryBlock& b) { put16 (b, 22, 60000); }) },
        { "zero length", juce::MemoryBlock() },
        { "random bytes", random },
        { "cut in the middle", juce::MemoryBlock (wav.getData(), wav.getSize() / 3) },
    };
    int index = 0;
    for (const auto& [name, data] : damaged)
    {
        writeBytes (source.getChildFile ("Kick_Deep_ribbon_0" + juce::String (2 + index / 3) + "_0" +
                                         juce::String (1 + index % 3) + ".wav"),
                    data);
        ++index;
    }

    const auto started = juce::Time::getMillisecondCounterHiRes();
    ImportSession session;
    session.sourceFolder = source;
    session.libraryRoot = temp / "lib";
    REQUIRE (session.scan (true).wasOk());
    const auto result = session.analyse (nullptr, nullptr);
    const auto seconds = (juce::Time::getMillisecondCounterHiRes() - started) / 1000.0;
    UNSCOPED_INFO ("analysis of the damaged set took " << seconds << " s");
    CHECK (seconds < 60.0); // no hang, no decoding of claimed gigabytes

    // Every file the scan could not use (empty, unreadable, claims more than it holds) is reported as QA-14.
    int corruptReported = 0;
    for (const auto& issue : result.issues)
        corruptReported += issue.check == "QA-14" ? 1 : 0;
    INFO (result.error.toStdString());
    CHECK (corruptReported >= 4);
}

TEST_CASE ("T-IMP-10: naming auto-detection on real-world schemes (GUI-58)", "[library][import][detect]")
{
    struct Scheme
    {
        juce::String format; // {s} sound, {m} mic, {l} layer, {r} take, {c} category
        juce::StringArray sounds, mics, layers;
        int takes;
    };
    const std::vector<Scheme> schemes {
        { "{s}_{m}_{l}_{r}", { "Kick01", "Snare02" }, { "C414", "SM57", "R121" }, { "pp", "mf", "ff" }, 3 },
        { "{s}__{m}__v{l}__rr{r}", { "SN_Brass", "BD_Deep" }, { "cond", "dyn" }, { "01", "02" }, 2 },
        { "Kit/{s}/{m}/{s}-{l}-{r}", { "Tom1", "Tom2" }, { "OH", "Room" }, { "soft", "hard" }, 2 },
        { "{s} {m} {l} {r}", { "Ride", "Crash" }, { "Cond", "Ribbon" }, { "v1", "v2", "v3" }, 2 },
        { "{m}/{s}_{l}_{r}", { "Kick", "Snare" }, { "Kick In", "Kick Out", "OH" }, { "p", "f" }, 3 }, // folder per mic
        { "{l}/{s}_{m}_{r}",
          { "Snare", "Rim" },
          { "Top", "Bottom" },
          { "Soft", "Medium", "Hard" },
          2 },                                                               // folder per velocity
        { "{s}-{m}-{r}", { "Hat", "Clap" }, { "SM81", "C414" }, { "" }, 4 }, // numbered takes
        { "{c}/{s}/{s}_{m}_{l}_{r}",
          { "Kick", "Snare" },
          { "D112", "SM57" },
          { "1", "2", "3" },
          2 }, // category folders
        { "{s}.{m}.{l}.{r}", { "Floor", "Rack" }, { "MD421", "OH" }, { "pp", "ff" }, 2 },
        { "{m}_{s}_{l}_{r}",
          { "Kick", "Snare" },
          { "Close", "Room" },
          { "vel40", "vel100", "vel127" },
          2 }, // mic first
        { "{s}_{m}_take{r}", { "Cowbell", "Tamb" }, { "Close", "Overhead" }, { "" }, 3 },
        { "{s}/{l}/{m}_{r}", { "Snare", "Kick" }, { "Top", "OH" }, { "ghost", "accent" }, 2 },
    };

    int correct = 0;
    for (const auto& scheme : schemes)
    {
        std::vector<juce::String> stems;
        for (const auto& s : scheme.sounds)
            for (const auto& m : scheme.mics)
                for (const auto& l : scheme.layers)
                    for (int r = 1; r <= scheme.takes; ++r)
                        stems.push_back (scheme.format.replace ("{s}", s)
                                             .replace ("{m}", m)
                                             .replace ("{l}", l)
                                             .replace ("{c}", s == "Kick" ? "Kicks" : "Snares")
                                             .replace ("{r}", juce::String (r).paddedLeft ('0', 2)));
        const auto proposals = detectPatterns (stems);
        bool ok = false;
        if (! proposals.empty())
        {
            TokenPattern pattern;
            if (TokenPattern::compile (proposals.front().pattern, false, pattern).wasOk())
            {
                ok = true;
                for (const auto& s : scheme.sounds)
                    for (const auto& m : scheme.mics)
                    {
                        const auto stem = scheme.format.replace ("{s}", s)
                                              .replace ("{m}", m)
                                              .replace ("{l}", scheme.layers[0])
                                              .replace ("{c}", s == "Kick" ? "Kicks" : "Snares")
                                              .replace ("{r}", "01");
                        const auto parsed = pattern.match (stem);
                        ok = ok && parsed.has_value() && parsed->sound == s && parsed->mic == m;
                    }
            }
        }
        UNSCOPED_INFO (scheme.format << " -> "
                                     << (proposals.empty() ? juce::String ("(none)") : proposals.front().pattern)
                                     << (ok ? "  ok" : "  WRONG"));
        correct += ok ? 1 : 0;
    }
    UNSCOPED_INFO (correct << " of " << schemes.size() << " schemes detected");
    CHECK (correct >= 8); // SPEC T-IMP-10: >= 8 of >= 10
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Import Wizard: every step, then the library is in the registry and the Browser (GUI-50..60)",
           "[library][wizard][gui]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");
    importer::useDocumentsFolderForTesting (temp / "docs");

    Rig rig;
    DrumBlendEditor editor (rig.processor);
    editor.setVisible (true);
    auto& wizard = editor.showImportWizard();
    wizard.startNew (source);
    REQUIRE (wizard.waitUntilIdle (60000));
    CHECK (wizard.getSession().getConfidence() > 0.9f);
    CHECK (wizard.getSession().quickPathAvailable());

    // Step through every page (and render it once).
    juce::Image canvas (
        juce::SoftwareImageType().create (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true));
    for (int step = ImportWizard::source; step < ImportWizard::write; ++step)
    {
        INFO ("step " << step);
        CHECK (wizard.getStep() == step);
        {
            juce::Graphics g (canvas);
            editor.paintEntireComponent (g, true);
        }
        wizard.next();
        REQUIRE (wizard.waitUntilIdle (120000));
    }
    REQUIRE (wizard.getStep() == ImportWizard::write);
    CHECK (wizard.getSession().libraryRoot == (temp / "docs").getChildFile ("Libraries").getChildFile ("src"));

    // Write (as the Start button does).
    auto& session = wizard.getSession();
    auto result = session.write (nullptr, nullptr);
    INFO (result.error.toStdString() << " blocking " << result.blockingIssues);
    REQUIRE (result.written);
    rig.processor.getRegistry().addOrUpdate (session.libraryRoot, session.sourceFolder, session.profile.libraryName);

    // LIB-19: the registry tells the Browser.
    rig.processor.getRegistry().dispatchPendingMessages();
    editor.getContext().registry.dispatchPendingMessages();
    auto& browser = editor.getBrowserView();
    browser.openLibrary (session.libraryRoot);
    CHECK (browser.getNumSounds() == 2);

    SECTION ("the quick path writes in one go (GUI-60)")
    {
        wizard.startNew (makeSource (temp / "src2"));
        REQUIRE (wizard.waitUntilIdle (60000));
        INFO ("confidence " << wizard.getSession().getConfidence() << " has " << wizard.getSession().hasResult()
                            << " error " << wizard.getSession().getLastResult().error.toStdString() << " blocking "
                            << wizard.getSession().getLastResult().blockingIssues);
        REQUIRE (wizard.getSession().quickPathAvailable());
        wizard.quickImport();
        REQUIRE (wizard.waitUntilIdle (120000));
        CHECK (wizard.getSession().getLastResult().written);
        CHECK (rig.processor.getRegistry().findByRoot (wizard.getSession().libraryRoot).has_value());
    }
    importer::useDocumentsFolderForTesting (
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("drumblend-test-docs"));
}

TEST_CASE ("IMP-15: CLI supports --source, validate --strict, and writes report on strict failure", "[import][cli]")
{
    const auto testExe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
    const auto configDir = testExe.getParentDirectory().getFileName();
    const auto cli = testExe.getParentDirectory()
                         .getParentDirectory()
                         .getParentDirectory()
                         .getChildFile ("drumblend-import_artefacts")
                         .getChildFile (configDir)
                         .getChildFile ("drumblend-import" + testExe.getFileExtension());
    if (! cli.existsAsFile())
        return; // only runs when drumblend-import is built alongside DrumBlendTests

    TempFolder temp;
    const auto cleanSrc = makeSource (temp / "clean");
    const auto outLib = temp / "lib";

    // SPEC IMP-15 shorthand: --source + --out without subcommand.
    {
        juce::ChildProcess proc;
        REQUIRE (proc.start (juce::StringArray { cli.getFullPathName(), "--source", cleanSrc.getFullPathName(), "--out",
                                                 outLib.getFullPathName(), "--strict" }));
        REQUIRE (proc.waitForProcessToFinish (60000));
        CHECK (proc.getExitCode() == 0);
        CHECK (outLib.getChildFile ("library.json").existsAsFile());
    }

    // Generate a source with a warning (DC offset) to verify --strict on validate and report output on import --strict.
    demo::Spec warnSpec;
    warnSpec.sounds.resize (1);
    warnSpec.breakage = demo::Breakage::dcOffset;
    demo::generate (warnSpec, temp / "warn-src");

    {
        juce::ChildProcess proc;
        REQUIRE (proc.start (juce::StringArray { cli.getFullPathName(), "validate",
                                                 (temp / "warn-src").getFullPathName(), "--strict" }));
        REQUIRE (proc.waitForProcessToFinish (60000));
        CHECK (proc.getExitCode() == 1);
    }
    {
        const auto report = temp / "strict-report.html";
        juce::ChildProcess proc;
        REQUIRE (proc.start (juce::StringArray {
            cli.getFullPathName(), "--source", (temp / "warn-src").getFullPathName(), "--out",
            (temp / "strict-lib").getFullPathName(), "--report", report.getFullPathName(), "--strict" }));
        REQUIRE (proc.waitForProcessToFinish (60000));
        CHECK (proc.getExitCode() == 1);
        CHECK_FALSE ((temp / "strict-lib").exists());
        CHECK (report.existsAsFile());
        CHECK (report.withFileExtension ("csv").existsAsFile());
    }
}

TEST_CASE ("Post-import mic metadata edit updates library.json, profile and live kit slots (MIC-10)", "[library][mics]")
{
    TempFolder temp;
    const auto source = makeSource (temp / "src");
    const auto libRoot = temp / "lib";

    ImportSession session;
    session.sourceFolder = source;
    session.libraryRoot = libRoot;
    REQUIRE (session.scan (true).wasOk());
    const auto written = session.write (nullptr, nullptr);
    REQUIRE (written.written);

    // Register library in a live processor's registry and load a sound onto pad 0.
    Rig rig;
    auto& registry = rig.processor.getRegistry();
    REQUIRE (registry.addOrUpdate (libRoot, source, session.profile.libraryName).wasOk());
    const auto entry = registry.findByRoot (libRoot);
    REQUIRE (entry.has_value());

    rig.put (0, libRoot, "Snare_Brass");

    // Read current library.json mics, reverse order, edit names/colours/kinds/weights/ref.
    library::LibraryDefinition before;
    REQUIRE (library::manifest::readFile (libRoot.getChildFile ("library.json"), before).wasOk());
    REQUIRE (before.mics.size() >= 2);

    auto edited = before.mics;
    std::reverse (edited.begin(), edited.end());
    edited[0].name = "Renamed Mic Zero";
    edited[0].shortName = "RM0";
    edited[0].colour = juce::Colour (0xff112233u);
    edited[0].kind = library::MicKind::room;
    edited[0].defaultWeight = 0.72f;
    const auto newRef = edited[0].id;

    REQUIRE (registry.updateMicMetadata (entry->libraryId, edited, newRef).wasOk());

    // 1. library.json updated on disk.
    library::LibraryDefinition after;
    REQUIRE (library::manifest::readFile (libRoot.getChildFile ("library.json"), after).wasOk());
    REQUIRE (after.mics.size() == edited.size());
    CHECK (after.mics[0].id == edited[0].id);
    CHECK (after.mics[0].name == "Renamed Mic Zero");
    CHECK (after.mics[0].shortName == "RM0");
    CHECK (after.mics[0].colour == juce::Colour (0xff112233u));
    CHECK (after.mics[0].kind == library::MicKind::room);
    CHECK (after.mics[0].defaultWeight == Approx (0.72f));
    CHECK (after.referenceMic == newRef);

    // 2. import-profile.dbimport kept in sync.
    ImportProfile savedProfile;
    REQUIRE (loadProfile (ImportSession::profileFileOf (libRoot), savedProfile).wasOk());
    REQUIRE (savedProfile.micSetup.mics.size() >= edited.size());
    CHECK (savedProfile.micSetup.mics[0].id == edited[0].id);
    CHECK (savedProfile.micSetup.mics[0].name == "Renamed Mic Zero");
    CHECK (savedProfile.micSetup.mics[0].shortName == "RM0");
    CHECK (savedProfile.micSetup.referenceMic == newRef);

    // 3. Registry entry mic order updated + live KitManager slots updated without reloading audio.
    const auto refreshedEntry = registry.find (entry->libraryId);
    REQUIRE (refreshedEntry.has_value());
    CHECK (refreshedEntry->mics[0] == edited[0].id);

    registry.dispatchPendingMessages();
    const auto slots = rig.processor.getKit().getMicSlots();
    const auto slotIdx = rig.processor.getKit().getMicSlot (entry->libraryId, edited[0].id);
    REQUIRE (juce::isPositiveAndBelow (slotIdx, 8));
    CHECK (slots[static_cast<size_t> (slotIdx)].name == "Renamed Mic Zero");
    CHECK (slots[static_cast<size_t> (slotIdx)].shortName == "RM0");
    CHECK (slots[static_cast<size_t> (slotIdx)].colour == juce::Colour (0xff112233u));

    // 4. Negative checks: changing ID, channel count or mic count is rejected (MIC-10).
    auto badId = edited;
    badId[0].id = "brand_new_id";
    CHECK (registry.updateMicMetadata (entry->libraryId, badId, newRef).failed());

    auto badChannels = edited;
    badChannels[0].channels = badChannels[0].channels == 1 ? 2 : 1;
    CHECK (registry.updateMicMetadata (entry->libraryId, badChannels, newRef).failed());

    auto badCount = edited;
    badCount.pop_back();
    CHECK (registry.updateMicMetadata (entry->libraryId, badCount, newRef).failed());
}
