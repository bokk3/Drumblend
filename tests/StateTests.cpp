#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "EngineRig.h"
#include "library/ManifestJson.h"
#include "state/BlendCommands.h"
#include "state/Migration.h"
#include "state/Presets.h"

#include <thread>

// M6: state save/restore (T-STATE, ST-01..03), migrations (T-MIG, ST-04), undo/redo (ST-10), presets (ST-05),
// MIDI learn (ENG-23), portable references and relink (LIB-12, LIB-18).
using namespace drumblend;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
juce::MemoryBlock saveState (DrumBlendProcessor& p)
{
    juce::MemoryBlock block;
    p.getStateInformation (block);
    return block;
}

void restore (DrumBlendProcessor& p, const juce::MemoryBlock& block)
{
    p.setStateInformation (block.getData(), static_cast<int> (block.getSize()));
}

float value (DrumBlendProcessor& p, const juce::String& id)
{
    return p.getParameterState().getRawParameterValue (id)->load();
}

// A parameter edit as the GUI makes it: one gesture.
void edit (DrumBlendProcessor& p, const juce::String& id, float v)
{
    auto* parameter = p.getParameterState().getParameter (id);
    parameter->beginChangeGesture();
    parameter->setValueNotifyingHost (parameter->convertTo0to1 (v));
    parameter->endChangeGesture();
}

// Runs what the message loop would: async updates of the undo history.
void settleHistory (DrumBlendProcessor& p)
{
    p.getHistory().checkpoint();
}

const std::vector<Event> pattern {
    { 0, noteOn (36, 127) }, { 3000, noteOn (36, 60) }, { 6000, noteOn (38, 100) }, { 9000, noteOn (36, 20) }
};

juce::File fixtures()
{
    return juce::File (DRUMBLEND_TEST_FIXTURES);
}

// A copy of the demo library in another folder, optionally with a new library ID and name (as a re-import makes).
juce::File copyLibrary (const juce::File& target, const juce::String& newId = {}, const juce::String& newName = {},
                        const juce::String& renameSound = {})
{
    REQUIRE (demoLibrary().root.copyDirectoryTo (target));
    if (newId.isNotEmpty() || newName.isNotEmpty())
    {
        auto json = target.getChildFile ("library.json").loadFileAsString();
        library::LibraryDefinition definition;
        REQUIRE (library::manifest::readFile (target.getChildFile ("library.json"), definition).wasOk());
        if (newId.isNotEmpty())
            json = json.replace ("\"" + definition.id + "\"", "\"" + newId + "\"");
        if (newName.isNotEmpty())
            json = json.replace ("\"" + definition.name + "\"", "\"" + newName + "\"");
        REQUIRE (target.getChildFile ("library.json").replaceWithText (json));
    }
    if (renameSound.isNotEmpty())
    {
        auto index = target.getChildFile ("index.json").loadFileAsString();
        index = index.replace ("\"id\": \"Kick_Deep\"", "\"id\": \"" + renameSound + "\"");
        REQUIRE (target.getChildFile ("index.json").replaceWithText (index));
    }
    return target;
}
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("T-STATE-1: everything survives save and restore, and renders identically", "[state]")
{
    Rig original;
    original.put (0, "Kick_Deep");
    original.put (1, "Snare_Brass");
    auto& kit = original.processor.getKit();
    original.weights (0, { { "cond", 0.6f }, { "ribbon", 0.4f } });
    original.set ("pad01_pan", -30.0f);
    original.set ("pad02_tune", 3.0f);
    original.set ("mic2_level", -4.0f);
    original.set ("master_level", -2.0f);
    kit.setLayerBlend (0, 1, std::array<float, 8> { 0.0f, 1.0f });
    kit.setMicPolarityFlipped (0, "dyn", true);
    kit.setMicAlignment (0, "ribbon", 7.25);
    auto zones = kit.getZones (1);
    zones[0].second -= 5;
    zones[1].first -= 5;
    kit.setZones (1, zones);
    kit.setLayerEnabled (1, 2, false);
    kit.setPadProperty (0, state::kitIds::output, 3);
    kit.setPadProperty (0, state::kitIds::padName, "Big kick");
    kit.setPadProperty (1, state::kitIds::curve, 0.4);
    kit.setPadNotes (1, { 38, 40 });
    kit.setCcMapping (21, 0, "pad01_level");
    original.processor.setLastEditorSize (1500, 950);
    original.processor.setEditorScale (1.5f);
    original.settle();

    const auto saved = saveState (original.processor);

    Rig restored;
    restore (restored.processor, saved);
    restored.settle();

    // The kit as a whole (sounds, zones, overrides, alignment, polarity, routing, names, MIDI learn) and every
    // parameter.
    CHECK (restored.processor.getKit().getState().isEquivalentTo (kit.getState()));
    const auto& a = original.processor.getParameters();
    const auto& b = restored.processor.getParameters();
    REQUIRE (a.size() == b.size());
    for (int i = 0; i < a.size(); ++i)
        CHECK (b[i]->getValue() == Approx (a[i]->getValue()));
    CHECK (restored.processor.getLastEditorSize() == juce::Point<int> (1500, 950));
    CHECK (restored.processor.getEditorScale() == Approx (1.5f));
    CHECK (restored.processor.getKit().getPadNotes (1) == juce::Array<int> { 38, 40 });

    // Same sound: the restored plug-in renders bit for bit what the original renders (Main and the aux).
    original.enableBus (3, true);
    restored.enableBus (3, true);
    CHECK (identical (original.renderAll (12000, pattern), restored.renderAll (12000, pattern)));

    // And saving again gives the same state.
    CHECK (saveState (restored.processor) == saved);
}

TEST_CASE ("T-STATE-2: saving is fast (ST-02)", "[state][perf]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.put (1, "Snare_Brass");
    std::vector<double> times;
    for (int i = 0; i < 30; ++i)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto block = saveState (rig.processor);
        times.push_back (juce::Time::getMillisecondCounterHiRes() - start);
        CHECK (block.getSize() > 0);
    }
    std::sort (times.begin(), times.end());
    UNSCOPED_INFO ("getStateInformation median " << times[15] << " ms");
    CHECK (times[15] < 5.0);
}

TEST_CASE ("T-STATE-3: restore from another thread before prepareToPlay (ST-03)", "[state]")
{
    Rig original;
    original.put (2, "Snare_Brass");
    original.set ("pad03_level", -9.0f);
    const auto saved = saveState (original.processor);

    DrumBlendProcessor fresh; // never prepared
    std::thread loader ([&] { restore (fresh, saved); });
    loader.join();
    REQUIRE (fresh.getKit().waitUntilLoaded (20000));
    CHECK (fresh.getKit().getPadStatus (2).state == state::PadState::ready);
    CHECK (value (fresh, "pad03_level") == Approx (-9.0f));
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("T-MIG-1: a schema 1 state loads completely and saves as schema 2 (ST-04)", "[state][migration]")
{
    state::LibraryInfo info;
    {
        Rig probe;
        REQUIRE (probe.processor.getKit().getLibrary (demoLibrary().root, info));
    }
    auto text = fixtures().getChildFile ("state-v1.xml").loadFileAsString();
    REQUIRE (text.isNotEmpty());
    text =
        text.replace ("${LIBRARY_ID}", info.definition.id).replace ("${LIBRARY}", demoLibrary().root.getFullPathName());
    const auto xml = juce::parseXML (text);
    REQUIRE (xml != nullptr);
    juce::MemoryBlock block;
    juce::AudioProcessor::copyXmlToBinary (*xml, block);

    Rig rig;
    restore (rig.processor, block);
    rig.settle();
    auto& kit = rig.processor.getKit();

    CHECK (value (rig.processor, "pad01_level") == Approx (-6.0f));
    CHECK (value (rig.processor, "pad01_pan") == Approx (-25.0f));
    CHECK (value (rig.processor, "mic2_level") == Approx (-3.0f));
    CHECK (value (rig.processor, "master_level") == Approx (-1.5f));
    CHECK (kit.getPadStatus (0).state == state::PadState::ready);
    CHECK (kit.getPadProperty (0, state::kitIds::alignment).toString() == "custom");
    CHECK (static_cast<int> (kit.getPadProperty (0, state::kitIds::output)) == 2);
    CHECK (kit.isMicPolarityFlipped (0, "ribbon"));
    CHECK (kit.getLayerBlend (0, 2).has_value());
    const auto mics = kit.getPadMics (0);
    const auto ribbon =
        std::find_if (mics.begin(), mics.end(), [] (const state::KitManager::PadMic& m) { return m.id == "ribbon"; });
    REQUIRE (ribbon != mics.end());
    CHECK (kit.getEffectiveAlignment (0)[static_cast<size_t> (ribbon - mics.begin())] == Approx (12.5));
    CHECK (rig.processor.getLastEditorSize() == juce::Point<int> (1400, 900));
    CHECK (rig.processor.getEditorScale() == Approx (1.25f));

    // Saved again: the current schema, with the new parts.
    const auto again = juce::AudioProcessor::getXmlFromBinary (saveState (rig.processor).getData(),
                                                               static_cast<int> (saveState (rig.processor).getSize()));
    REQUIRE (again != nullptr);
    const auto tree = juce::ValueTree::fromXml (*again);
    CHECK (static_cast<int> (tree.getProperty ("schemaVersion")) == state::migration::currentSchema);
    CHECK (tree.getChildWithName ("Libraries").getChildWithProperty ("id", info.definition.id).isValid());
    CHECK (tree.getChildWithName (state::kitIds::kit).getChildWithName (state::kitIds::midiLearn).isValid());
    // The portable reference (LIB-18) was filled in by the load.
    const auto pad = tree.getChildWithName (state::kitIds::kit).getChild (1);
    CHECK (pad.getProperty (state::kitIds::libraryName).toString() == info.definition.name);
    CHECK (pad.getProperty (state::kitIds::fingerprint).toString().length() == 64);
}

TEST_CASE ("T-MIG-2: migration steps are pure and stop at the current schema", "[state][migration]")
{
    juce::ValueTree v1 { "DrumBlendState" };
    v1.appendChild (juce::ValueTree { state::kitIds::kit }, nullptr);
    v1.appendChild (juce::ValueTree { "Editor" }, nullptr);
    juce::StringArray log;
    const auto v2 = state::migration::upgrade (v1, &log);
    CHECK (state::migration::schemaOf (v1) == 1); // the input is untouched
    CHECK (state::migration::schemaOf (v2) == 2);
    CHECK (log.size() == 1);
    CHECK (v2.getChildWithName ("Libraries").isValid());
    CHECK (v2.getChildWithName ("Preset").isValid());
    CHECK (v2.getChildWithName (state::kitIds::kit).getChildWithName (state::kitIds::midiLearn).isValid());
    CHECK (static_cast<float> (v2.getChildWithName ("Editor").getProperty ("scale")) == Approx (1.0f));

    // Already current: unchanged. From a newer build: left as it is.
    CHECK (state::migration::upgrade (v2).isEquivalentTo (v2));
    auto future = v2.createCopy();
    future.setProperty (state::migration::schemaVersion, 99, nullptr);
    CHECK (state::migration::upgrade (future).isEquivalentTo (future));
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Undo and redo of parameter and kit edits (ST-10)", "[state][undo]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    auto& history = rig.processor.getHistory();
    auto& kit = rig.processor.getKit();
    history.clear();
    const auto sound = kit.getPadSound (0);

    edit (rig.processor, "pad01_level", -12.0f);
    settleHistory (rig.processor);
    kit.setPadProperty (0, state::kitIds::chokeGroup, 4);
    settleHistory (rig.processor);
    kit.setLayerBlend (0, 0, std::array<float, 8> { 1.0f });
    settleHistory (rig.processor);
    CHECK (history.getNumSteps() == 3);

    REQUIRE (history.undo());
    CHECK_FALSE (kit.getLayerBlend (0, 0).has_value());
    REQUIRE (history.undo());
    CHECK (static_cast<int> (kit.getPadProperty (0, state::kitIds::chokeGroup)) == 0);
    REQUIRE (history.undo());
    CHECK (value (rig.processor, "pad01_level") == Approx (0.0f));
    CHECK_FALSE (history.canUndo());

    REQUIRE (history.redo());
    CHECK (value (rig.processor, "pad01_level") == Approx (-12.0f));
    REQUIRE (history.redo());
    CHECK (static_cast<int> (kit.getPadProperty (0, state::kitIds::chokeGroup)) == 4);
    CHECK (kit.getPadSound (0) == sound); // a restore does not reload unchanged sounds

    SECTION ("host automation is not an undo step")
    {
        const auto steps = history.getNumSteps();
        auto* p = rig.processor.getParameterState().getParameter ("pad01_pan");
        p->setValueNotifyingHost (0.2f); // no gesture: automation
        CHECK_FALSE (history.isCheckpointPending());
        CHECK (history.getNumSteps() == steps);
    }

    SECTION ("at most 100 steps")
    {
        history.clear();
        for (int i = 0; i < 130; ++i)
        {
            edit (rig.processor, "pad02_level", static_cast<float> (-i % 40));
            settleHistory (rig.processor);
        }
        int undone = 0;
        while (history.undo())
            ++undone;
        CHECK (undone == state::UndoHistory::maxSteps);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Kit presets: save, load, modified mark, starter kits, auto-fill (ST-05, ST-06)", "[state][presets]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    rig.set ("pad01_level", -7.0f);
    rig.processor.getKit().setPadProperty (0, state::kitIds::padName, "Kick A");
    auto& p = rig.processor;
    TempFolder temp;
    const auto file = temp / "My kit.dbkit";
    REQUIRE (p.saveKitPreset (file).wasOk());
    CHECK (p.getPresetName() == "My kit");
    CHECK_FALSE (p.isPresetModified());

    // Human-readable XML with a schema version (ST-05).
    const auto xml = juce::parseXML (file);
    REQUIRE (xml != nullptr);
    CHECK (xml->getIntAttribute ("schemaVersion") == state::migration::currentSchema);

    p.loadStarterKit (2); // GM kit (Appendix B)
    rig.settle();
    auto& kit = p.getKit();
    CHECK (p.getPresetName() == "GM Kit");
    CHECK (kit.getPadNotes (1) == juce::Array<int> { 38, 40 });
    CHECK (kit.getPadNotes (15) == juce::Array<int> { 55 });
    for (const auto hat : { 4, 5, 6 })
        CHECK (static_cast<int> (kit.getPadProperty (hat, state::kitIds::chokeGroup)) == 1);
    CHECK (kit.getPadProperty (0, state::kitIds::soundId).toString().isEmpty()); // no audio
    CHECK (value (p, "pad01_level") == Approx (0.0f));                           // parameters at their defaults

    // Auto-fill from the library: the first sound of the matching category per pad.
    state::LibraryInfo library;
    REQUIRE (kit.getLibrary (demoLibrary().root, library));
    CHECK (state::presets::autoFill (kit, library) == 2);
    rig.settle();
    CHECK (kit.getPadProperty (0, state::kitIds::soundId).toString() == "Kick_Deep");
    CHECK (kit.getPadProperty (1, state::kitIds::soundId).toString() == "Snare_Brass");

    // Back to the saved kit.
    REQUIRE (p.loadKitPreset (file).wasOk());
    rig.settle();
    CHECK (value (p, "pad01_level") == Approx (-7.0f));
    CHECK (kit.getPadProperty (0, state::kitIds::padName).toString() == "Kick A");
    CHECK (kit.getPadProperty (1, state::kitIds::soundId).toString().isEmpty());
    CHECK_FALSE (p.isPresetModified());

    // A user edit marks it modified; the mark is saved with the project.
    edit (p, "pad01_level", -3.0f);
    settleHistory (p);
    CHECK (p.isPresetModified());
    Rig other;
    restore (other.processor, saveState (p));
    CHECK (other.processor.getPresetName() == "My kit");
    CHECK (other.processor.isPresetModified());

    // Loading a kit can be undone.
    REQUIRE (p.getHistory().undo());
    rig.settle();
    CHECK (value (p, "pad01_level") == Approx (-7.0f));
}

TEST_CASE ("Mix and blend presets apply by pad index and by mic (ST-05)", "[state][presets]")
{
    Rig a;
    a.put (0, "Kick_Deep");
    a.put (1, "Snare_Brass");
    a.weights (0, { { "cond", 0.2f }, { "dyn", 0.8f } });
    a.set ("pad02_pan", 40.0f);
    a.set ("mic3_level", -6.0f); // the dyn mic's VCA (slot of "dyn")
    a.set ("master_level", -3.0f);
    a.processor.getKit().setPadProperty (1, state::kitIds::output, 5);
    std::array<float, 8> dynOnly {};
    dynOnly[static_cast<size_t> (a.slotOf (0, "dyn"))] = 1.0f;
    a.processor.getKit().setLayerBlend (0, 2, dynOnly);
    auto& pa = a.processor.getParameterState();
    const auto mix = state::presets::makeMix (pa, a.processor.getKit(), "Mix");
    const auto blend = state::presets::makeBlend (pa, a.processor.getKit(), 0, "Blend");

    // Another kit with the sounds the other way round: the mix follows the pad index, the blend the mics.
    Rig b;
    b.put (0, "Snare_Brass");
    b.put (1, "Kick_Deep");
    auto& kitB = b.processor.getKit();
    auto& pb = b.processor.getParameterState();
    REQUIRE (state::presets::applyMix (pb, kitB, mix).wasOk());
    CHECK (value (b.processor, "pad02_pan") == Approx (40.0f));
    CHECK (value (b.processor, "master_level") == Approx (-3.0f));
    CHECK (static_cast<int> (kitB.getPadProperty (1, state::kitIds::output)) == 5);
    const auto dynSlot = b.slotOf (0, "dyn");
    CHECK (value (b.processor, params::micId (dynSlot, params::mic::level)) ==
           Approx (value (a.processor, params::micId (a.slotOf (0, "dyn"), params::mic::level))));
    const auto shares = state::blend::shares (state::blend::getPadWeights (pb, 0), kitB.getPadMics (0));
    CHECK (shares[static_cast<size_t> (b.slotOf (0, "dyn"))] == Approx (0.8f));

    REQUIRE (state::presets::applyBlend (pb, kitB, 1, blend).wasOk());
    const auto blendShares = state::blend::shares (state::blend::getPadWeights (pb, 1), kitB.getPadMics (1));
    CHECK (blendShares[static_cast<size_t> (b.slotOf (1, "cond"))] == Approx (0.2f));
    CHECK (blendShares[static_cast<size_t> (b.slotOf (1, "dyn"))] == Approx (0.8f));
    REQUIRE (kitB.getLayerBlend (1, 2).has_value());
    CHECK ((*kitB.getLayerBlend (1, 2))[static_cast<size_t> (b.slotOf (1, "dyn"))] == Approx (1.0f));

    SECTION ("files round trip")
    {
        TempFolder temp;
        REQUIRE (state::presets::save (blend, temp / "b.dbblend").wasOk());
        juce::String error;
        const auto loaded = state::presets::load (temp / "b.dbblend", error);
        REQUIRE (loaded.isValid());
        CHECK (loaded.isEquivalentTo (blend));
        (temp / "bad.dbkit").replaceWithText ("<NotAPreset/>");
        CHECK_FALSE (state::presets::load (temp / "bad.dbkit", error).isValid());
        CHECK (error.isNotEmpty());
    }
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("MIDI learn: CC to parameter and note to pad (ENG-23)", "[state][midi]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");
    auto& p = rig.processor;
    const auto index = p.getParameterState().getParameter ("pad01_level")->getParameterIndex();

    p.learnParameter (index);
    rig.render (512, { { 10, juce::MidiMessage::controllerEvent (1, 21, 100) } });
    p.handleMidiEvents();
    CHECK (p.getLearningParameter() == -1);
    CHECK (p.getCcForParameter (index) == 21);
    REQUIRE (p.getKit().getCcMappings().size() == 1);
    CHECK (p.getKit().getCcMappings()[0].parameterId == "pad01_level");

    // The mapped CC moves the parameter in the same block (the engine reads it at once), the host hears of it after.
    const auto expected = p.getParameterState().getParameter ("pad01_level")->convertFrom0to1 (64.0f / 127.0f);
    rig.render (512, { { 0, juce::MidiMessage::controllerEvent (1, 21, 64) } });
    CHECK (value (p, "pad01_level") == Approx (expected));
    p.handleMidiEvents();
    CHECK (p.getParameterState().getParameter ("pad01_level")->getValue() == Approx (64.0f / 127.0f));

    // The mapping is kit state: saved and restored.
    Rig other;
    restore (other.processor, saveState (p));
    other.processor.handleMidiEvents();
    CHECK (other.processor.getCcForParameter (index) == 21);

    // Note learn: the next note plays the pad from now on.
    p.learnPadNote (3);
    rig.render (512, { { 0, noteOn (61, 90) } });
    p.handleMidiEvents();
    CHECK (p.getKit().getPadNotes (3) == juce::Array<int> { 61 });

    p.getKit().removeCcMapping ("pad01_level");
    p.handleMidiEvents();
    CHECK (p.getCcForParameter (index) == -1);
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Moved, renamed and re-imported libraries resolve (LIB-12, LIB-18, T-LIB-1)", "[state][relink]")
{
    TempFolder temp;
    const auto first = copyLibrary (temp / "first");
    Rig original;
    original.put (0, first, "Kick_Deep");
    original.put (1, first, "Snare_Brass");
    original.weights (0, { { "cond", 0.5f }, { "dyn", 0.5f } });
    const auto saved = saveState (original.processor);
    const auto reference = original.render (9000, pattern);

    SECTION ("moved: missing, then found through Locate library (relink)")
    {
        REQUIRE (first.moveFileTo (temp / "moved"));
        Rig rig;
        restore (rig.processor, saved);
        rig.settle();
        CHECK (rig.processor.getKit().getPadStatus (0).state == state::PadState::missing);
        rig.processor.getKit().setKnownLibraryFolders ({ (temp / "moved").getFullPathName() });
        rig.settle();
        CHECK (rig.processor.getKit().getPadStatus (0).state == state::PadState::ready);
        CHECK (rig.processor.getKit().getPadProperty (0, state::kitIds::libraryRoot).toString() ==
               (temp / "moved").getFullPathName());
        CHECK (identical (rig.render (9000, pattern), reference));
    }

    SECTION ("imported again: new library ID, same name and sounds")
    {
        first.deleteRecursively();
        const auto again = copyLibrary (temp / "again", "re-imported-id");
        Rig rig;
        rig.processor.getKit().setKnownLibraryFolders ({ again.getFullPathName() });
        restore (rig.processor, saved);
        rig.settle();
        auto& kit = rig.processor.getKit();
        CHECK (kit.getPadStatus (0).state == state::PadState::ready);
        CHECK (kit.getPadStatus (1).state == state::PadState::ready);
        CHECK (kit.getPadProperty (0, state::kitIds::libraryId).toString() == "re-imported-id");
        CHECK (kit.getResolveMessage().contains ("2 pads were matched"));
        CHECK (identical (rig.render (9000, pattern), reference)); // mic slots follow the new ID
    }

    SECTION ("renamed library and sound: found by fingerprint")
    {
        first.deleteRecursively();
        const auto renamed = copyLibrary (temp / "renamed", "other-id", "Other name", "Kick_Renamed");
        Rig rig;
        rig.processor.getKit().setKnownLibraryFolders ({ renamed.getFullPathName() });
        restore (rig.processor, saved);
        rig.settle();
        auto& kit = rig.processor.getKit();
        CHECK (kit.getPadStatus (0).state == state::PadState::ready);
        CHECK (kit.getPadProperty (0, state::kitIds::soundId).toString() == "Kick_Renamed");
    }
}

TEST_CASE ("LIB-14 and MIC-09: shared mic IDs share slots across libraries, ST-01 writes library version",
           "[state][kit]")
{
    TempFolder temp;
    const auto libA = copyLibrary (temp / "lib-a", "lib-a-id", "Library A");
    const auto libB = copyLibrary (temp / "lib-b", "lib-b-id", "Library B");

    Rig rig;
    rig.put (0, libA, "Kick_Deep");
    rig.put (1, libB, "Snare_Brass");
    auto& kit = rig.processor.getKit();

    // Shared mic IDs across lib-a and lib-b map to the exact same kit mic slots.
    CHECK (kit.getMicSlot ("lib-a-id", "cond") >= 0);
    CHECK (kit.getMicSlot ("lib-a-id", "cond") == kit.getMicSlot ("lib-b-id", "cond"));
    CHECK (kit.getMicSlot ("lib-a-id", "ribbon") == kit.getMicSlot ("lib-b-id", "ribbon"));
    CHECK (kit.getMicSlot ("lib-a-id", "dyn") == kit.getMicSlot ("lib-b-id", "dyn"));

    int assigned = 0;
    for (const auto& s : kit.getMicSlots())
        assigned += s.assigned ? 1 : 0;
    CHECK (assigned == 3);

    // ST-01: project state XML records library version alongside ID and name.
    const auto saved = saveState (rig.processor);
    const auto xml = juce::AudioProcessor::getXmlFromBinary (saved.getData(), static_cast<int> (saved.getSize()));
    REQUIRE (xml != nullptr);
    const auto* libs = xml->getChildByName ("Libraries");
    REQUIRE (libs != nullptr);
    REQUIRE (libs->getNumChildElements() == 2);
    for (const auto* child : libs->getChildIterator())
        CHECK (child->getStringAttribute ("version").isNotEmpty());
}

TEST_CASE ("ENG-23: CC learn preserves MIDI channel and supports same CC on different channels", "[state][midi]")
{
    Rig rig;
    auto& p = rig.processor;
    const auto pad1Level = p.getParameterState().getParameter ("pad01_level")->getParameterIndex();
    const auto pad2Level = p.getParameterState().getParameter ("pad02_level")->getParameterIndex();

    p.learnParameter (pad1Level);
    rig.render (256, { { 0, juce::MidiMessage::controllerEvent (1, 21, 100) } });
    p.handleMidiEvents();

    p.learnParameter (pad2Level);
    rig.render (256, { { 0, juce::MidiMessage::controllerEvent (2, 21, 100) } });
    p.handleMidiEvents();

    const auto mappings = p.getKit().getCcMappings();
    REQUIRE (mappings.size() == 2);
    CHECK (mappings[0].channel == 1);
    CHECK (mappings[1].channel == 2);

    const auto before2 = value (p, "pad02_level");
    rig.render (256, { { 0, juce::MidiMessage::controllerEvent (1, 21, 32) } });
    p.handleMidiEvents();
    CHECK (p.getParameterState().getParameter ("pad01_level")->getValue() == Approx (32.0f / 127.0f));
    CHECK (value (p, "pad02_level") == Approx (before2));

    rig.render (256, { { 0, juce::MidiMessage::controllerEvent (2, 21, 96) } });
    p.handleMidiEvents();
    CHECK (p.getParameterState().getParameter ("pad02_level")->getValue() == Approx (96.0f / 127.0f));
}

TEST_CASE ("ST-09: offline render waits for pending sample loads", "[state][engine]")
{
    Rig rig;
    rig.processor.setNonRealtime (true);
    // Assign without calling settle(), then immediately render a note in offline mode.
    REQUIRE (rig.processor.getKit().assignSound (0, demoLibrary().root, "Kick_Deep").wasOk());
    const auto out = rig.render (2048, { { 0, noteOn (36, 127) } });
    CHECK (rig.processor.getKit().getPadStatus (0).state == state::PadState::ready);
    CHECK (maxAbs (out, 0, 2048) > 0.05f);
    rig.processor.setNonRealtime (false);
}

TEST_CASE ("Settings round-trip lastSeenVersion for offline upgrade notices", "[state]")
{
    state::SettingsData d;
    d.lastSeenVersion = "0.2.0-studio.1";
    const auto restored = state::Settings::fromJson (state::Settings::toJson (d));
    CHECK (restored.lastSeenVersion == "0.2.0-studio.1");
    CHECK (state::Settings::same (d, restored));
}
