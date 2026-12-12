#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "EngineRig.h"
#include "Fixture.h"
#include "PluginEditor.h"
#include "gui/AlignView.h"
#include "gui/BlendPadMath.h"
#include "gui/BrowserView.h"
#include "gui/Controls.h"
#include "gui/Header.h"
#include "gui/ImportWizard.h"
#include "gui/KitView.h"
#include "gui/MixerView.h"
#include "gui/PadGrid.h"
#include "gui/SettingsPanel.h"
#include "gui/Theme.h"
#include "gui/VelocityMap.h"
#include "import/DemoLibrary.h"
#include "state/BlendCommands.h"

// M5 GUI (SPEC §14): blend pad geometry, the editor's views, accessibility and tooltips, and the editor's
// performance targets (§15.2).
using namespace drumblend;
using namespace drumblend::enginetest;
using Catch::Approx;

namespace
{
float sum (const std::vector<float>& v)
{
    float s = 0.0f;
    for (const auto x : v)
        s += x;
    return s;
}

template <typename Fn>
void forEachComponent (juce::Component& root, Fn&& fn)
{
    fn (root);
    for (auto* child : root.getChildren())
        forEachComponent (*child, fn);
}

template <typename T>
T* findByTitle (juce::Component& root, const juce::String& title)
{
    T* found = nullptr;
    forEachComponent (root,
                      [&] (juce::Component& c)
                      {
                          if (auto* t = dynamic_cast<T*> (&c);
                              t != nullptr && found == nullptr && c.getTitle() == title)
                              found = t;
                      });
    return found;
}

float parameterValue (DrumBlendProcessor& processor, const juce::String& id)
{
    return processor.getParameterState().getRawParameterValue (id)->load();
}

// A rig with two sounds on pads 1 and 2 and an open editor.
struct EditorRig
{
    EditorRig()
    {
        rig.put (0, "Kick_Deep");
        rig.put (1, "Snare_Brass");
        editor = std::make_unique<DrumBlendEditor> (rig.processor);
        editor->setVisible (true); // as a host shows it (not on the desktop: tests run headless)
        editor->tickForTesting();
    }
    Rig rig;
    std::unique_ptr<DrumBlendEditor> editor;
};
} // namespace

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Blend pad: corners, edge midpoints and centre (MIX-11)", "[gui][blendpad]")
{
    SECTION ("2 mics: crossfader")
    {
        CHECK (blendpad::sharesForPosition ({ -1.0f, 0.0f }, 2) == std::vector<float> { 1.0f, 0.0f });
        CHECK (blendpad::sharesForPosition ({ 0.0f, 0.0f }, 2) == std::vector<float> { 0.5f, 0.5f });
        CHECK (blendpad::sharesForPosition ({ 3.0f, 0.4f }, 2) == std::vector<float> { 0.0f, 1.0f });
    }

    for (int n = 3; n <= 8; ++n)
    {
        INFO ("mics: " << n);
        const auto corners = blendpad::corners (n);
        REQUIRE (static_cast<int> (corners.size()) == n);
        for (int i = 0; i < n; ++i)
        {
            const auto atCorner = blendpad::sharesForPosition (corners[static_cast<size_t> (i)], n);
            CHECK (atCorner[static_cast<size_t> (i)] == Approx (1.0f).margin (1e-5));

            // Edge midpoint = 50/50 of its two mics (the client's examples).
            const auto j = (i + 1) % n;
            const auto mid = (corners[static_cast<size_t> (i)] + corners[static_cast<size_t> (j)]) * 0.5f;
            const auto half = blendpad::sharesForPosition (mid, n);
            CHECK (half[static_cast<size_t> (i)] == Approx (0.5f).margin (1e-4));
            CHECK (half[static_cast<size_t> (j)] == Approx (0.5f).margin (1e-4));
        }
        // Centre = equal shares.
        for (const auto s : blendpad::sharesForPosition ({ 0.0f, 0.0f }, n))
            CHECK (s == Approx (1.0f / static_cast<float> (n)).margin (1e-4));
    }
}

TEST_CASE ("Blend pad: shares are valid everywhere and reproduce the position (MIX-11)", "[gui][blendpad]")
{
    juce::Random random (42);
    for (int n = 3; n <= 8; ++n)
        for (int k = 0; k < 500; ++k)
        {
            const juce::Point<float> p { random.nextFloat() * 2.4f - 1.2f, random.nextFloat() * 2.4f - 1.2f };
            const auto shares = blendpad::sharesForPosition (p, n);
            INFO ("mics " << n << " at " << p.x << ", " << p.y);
            CHECK (sum (shares) == Approx (1.0f).margin (1e-4));
            for (const auto s : shares)
                CHECK (s >= -1e-5f);
            // Mean-value coordinates reproduce linear functions: the weighted corners give the point back (inside).
            const auto inside = blendpad::contains (p, n) ? p : blendpad::nearestEdgePoint (p, n);
            const auto back = blendpad::positionForShares (shares);
            CHECK (back.getDistanceFrom (inside) < 1e-3f);
        }

    SECTION ("triangle: barycentric round trip shares -> position -> shares")
    {
        const std::vector<float> shares { 0.6f, 0.25f, 0.15f };
        const auto back = blendpad::sharesForPosition (blendpad::positionForShares (shares), 3);
        for (size_t i = 0; i < 3; ++i)
            CHECK (back[i] == Approx (shares[i]).margin (1e-4));
    }

    SECTION ("Shift-drag: the nearest edge point is a two-mic blend (MIX-12)")
    {
        const auto edge = blendpad::nearestEdgePoint ({ 0.1f, 0.2f }, 5);
        int nonZero = 0;
        for (const auto s : blendpad::sharesForPosition (edge, 5))
            nonZero += s > 1e-4f ? 1 : 0;
        CHECK (nonZero <= 2);
    }
}

TEST_CASE ("Theme: text contrast at least 4.5:1 (GUI-06)", "[gui][a11y]")
{
    auto luminance = [] (juce::Colour c)
    {
        auto channel = [] (float v) { return v <= 0.03928f ? v / 12.92f : std::pow ((v + 0.055f) / 1.055f, 2.4f); };
        return 0.2126f * channel (c.getFloatRed()) + 0.7152f * channel (c.getFloatGreen()) +
               0.0722f * channel (c.getFloatBlue());
    };
    auto contrast = [&] (juce::Colour a, juce::Colour b)
    {
        const auto la = luminance (a), lb = luminance (b);
        return (std::max (la, lb) + 0.05f) / (std::min (la, lb) + 0.05f);
    };
    for (const auto text : { theme::textPrimary, theme::textSecondary, theme::accent })
        for (const auto background : { theme::bg0, theme::bg1, theme::bg2 })
            CHECK (contrast (text, background) >= 4.5f);
    CHECK (contrast (theme::onAccent, theme::accent) >= 4.5f);
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Editor opens fast, shows every view and closes cleanly (GUI-03)", "[gui][editor]")
{
    Rig rig;
    rig.put (0, "Kick_Deep");

    // GUI-03 target < 250 ms (Release); CI machines are slower, so the hard limit here is looser.
    for (int i = 0; i < 5; ++i)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        auto editor = std::make_unique<DrumBlendEditor> (rig.processor);
        editor->setVisible (true);
        const auto elapsed = juce::Time::getMillisecondCounterHiRes() - start;
        UNSCOPED_INFO ("editor opened in " << elapsed << " ms");
        CHECK (elapsed < 1000.0);
        for (const auto view : { View::kit, View::mixer, View::align, View::browser })
        {
            editor->showView (view);
            editor->tickForTesting();
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
            CHECK (image.isValid());
        }
        editor->showSettings (true);
        CHECK (editor->createComponentSnapshot (editor->getLocalBounds()).isValid());
    }
}

TEST_CASE ("Editor size and scale (GUI-01)", "[gui][editor]")
{
    EditorRig r;
    auto& editor = *r.editor;
    CHECK (editor.getWidth() == 1280);
    CHECK (editor.getHeight() == 800);

    SECTION ("scale presets keep the logical layout")
    {
        for (const auto scale : { 0.75f, 1.25f, 1.5f, 2.0f })
        {
            editor.setWindowScale (scale);
            CHECK (editor.getWidth() == juce::roundToInt (1280.0f * scale));
            CHECK (editor.getContent().getWidth() == 1280);
            CHECK (editor.getContent().getHeight() == 800);
            CHECK (r.rig.processor.getEditorScale() == Approx (scale));
        }
    }

    SECTION ("the minimum size lays out every view")
    {
        editor.setSize (DrumBlendEditor::minWidth, DrumBlendEditor::minHeight);
        for (const auto view : { View::kit, View::mixer, View::align, View::browser })
        {
            editor.showView (view);
            forEachComponent (editor.getContent(),
                              [&] (juce::Component& c)
                              {
                                  // Scrolled content (mixer strips, lists) may lie outside; its viewport may not.
                                  if (! isVisibleInEditor (c) || &c == &editor.getContent() ||
                                      c.findParentComponentOfClass<juce::Viewport>() != nullptr)
                                      return;
                                  // Nothing is pushed outside the window.
                                  const auto inEditor = editor.getContent().getLocalArea (&c, c.getLocalBounds());
                                  INFO (c.getTitle() << " " << c.getName() << " at " << inEditor.toString());
                                  CHECK (editor.getContent().getLocalBounds().contains (inEditor.getTopLeft()));
                              });
        }
    }

    SECTION ("the size is remembered in the state")
    {
        editor.setSize (1400, 900);
        CHECK (r.rig.processor.getLastEditorSize() == juce::Point<int> (1400, 900));
        juce::MemoryBlock state;
        r.rig.processor.getStateInformation (state);
        Rig other;
        other.processor.setStateInformation (state.getData(), static_cast<int> (state.getSize()));
        CHECK (other.processor.getLastEditorSize() == juce::Point<int> (1400, 900));
    }
}

TEST_CASE ("Every control has an accessible title and a tooltip (GUI-06, GUI-07)", "[gui][a11y]")
{
    EditorRig r;
    auto& editor = *r.editor;
    for (const auto view : { View::kit, View::mixer, View::align, View::browser })
    {
        editor.showView (view);
        editor.tickForTesting();
        forEachComponent (editor.getContent(),
                          [&] (juce::Component& c)
                          {
                              if (! isVisibleInEditor (c))
                                  return;
                              const bool control = dynamic_cast<juce::Button*> (&c) != nullptr ||
                                                   dynamic_cast<juce::ComboBox*> (&c) != nullptr ||
                                                   dynamic_cast<ValueControl*> (&c) != nullptr;
                              if (! control)
                                  return;
                              // The title an accessibility handler reports (handlers need an on-screen window, so
                              // the test reads the same data): the title, or a button's text.
                              auto title = c.getTitle();
                              if (auto* button = dynamic_cast<juce::Button*> (&c); button != nullptr && title.isEmpty())
                                  title = button->getButtonText();
                              INFO ("view " << static_cast<int> (view) << ": " << c.getName() << " / " << c.getTitle());
                              CHECK (title.isNotEmpty());
                              auto* tip = dynamic_cast<juce::TooltipClient*> (&c);
                              CHECK ((tip != nullptr && tip->getTooltip().isNotEmpty()));
                          });
    }
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Value controls are accessible sliders (GUI-06)", "[gui][a11y]")
{
    Rig rig;
    auto& parameter = *rig.processor.getParameterState().getParameter ("pad01_pan");
    ValueControl control (ValueControl::Style::knob, std::make_unique<ParameterSource> (parameter, 0.0f, true));
    CHECK (control.getTitle() == "Pad 1 Pan");
    auto handler = control.createAccessibilityHandler();
    REQUIRE (handler != nullptr);
    CHECK (handler->getRole() == juce::AccessibilityRole::slider);
    auto* value = handler->getValueInterface();
    REQUIRE (value != nullptr);
    value->setValue (-50.0);
    CHECK (parameterValue (rig.processor, "pad01_pan") == Approx (-50.0f));
    CHECK (value->getRange().getMinimumValue() == Approx (-100.0));
}

TEST_CASE ("Selection is shared by the views (GUI-23)", "[gui][editor]")
{
    EditorRig r;
    auto& context = r.editor->getContext();
    context.selectPad (1);
    CHECK (context.getSelectedPad() == 1);
    context.setEditLayer (2);
    context.selectPad (0);
    CHECK (context.getEditLayer() == -1); // a new pad starts on its pad blend

    SECTION ("arrow keys move the selection, pad 1 bottom left (GUI-11)")
    {
        auto& grid = r.editor->getKitView().getPadGrid();
        context.selectPad (0);
        CHECK (grid.keyPressed (juce::KeyPress (juce::KeyPress::upKey)));
        CHECK (context.getSelectedPad() == 4);
        CHECK (grid.keyPressed (juce::KeyPress (juce::KeyPress::rightKey)));
        CHECK (context.getSelectedPad() == 5);
        CHECK (grid.keyPressed (juce::KeyPress (juce::KeyPress::downKey)));
        CHECK (context.getSelectedPad() == 1);
    }
}

TEST_CASE ("Mixer controls edit the parameters (GUI-22, MXR-08)", "[gui][mixer]")
{
    EditorRig r;
    auto& editor = *r.editor;
    editor.showView (View::mixer);
    editor.tickForTesting();

    SECTION ("pad fader, typed and reset")
    {
        auto* fader = findByTitle<ValueControl> (editor.getMixerView(), "Pad 1 Level");
        REQUIRE (fader != nullptr);
        fader->setValueFromUser (-6.0f);
        CHECK (parameterValue (r.rig.processor, "pad01_level") == Approx (-6.0f).margin (0.01));
        REQUIRE (fader->getSource() != nullptr);
        fader->setValueFromUser (fader->getSource()->fromText ("-inf"));
        CHECK (parameterValue (r.rig.processor, "pad01_level") <= params::faderMinDb);
        fader->setValueFromUser (fader->getSource()->getDefault());
        CHECK (parameterValue (r.rig.processor, "pad01_level") == Approx (0.0f));
    }

    SECTION ("mouse wheel moves 0.5 dB")
    {
        auto* fader = findByTitle<ValueControl> (editor.getMixerView(), "Master Level");
        REQUIRE (fader != nullptr);
        juce::MouseWheelDetails wheel {};
        wheel.deltaY = -0.1f;
        const juce::MouseEvent event (juce::Desktop::getInstance().getMainMouseSource(), {}, {}, 1.0f, 0.0f, 0.0f, 0.0f,
                                      0.0f, fader, fader, juce::Time::getCurrentTime(), {},
                                      juce::Time::getCurrentTime(), 1, false);
        fader->mouseWheelMove (event, wheel);
        CHECK (parameterValue (r.rig.processor, "master_level") == Approx (-0.5f).margin (0.01));
    }

    SECTION ("Alt-click on a solo = exclusive solo")
    {
        r.rig.set ("pad05_solo", 1.0f);
        auto* solo = findByTitle<ParameterToggle> (editor.getMixerView(), "Pad 3 Solo");
        REQUIRE (solo != nullptr);
        REQUIRE (solo->onAltClick != nullptr);
        solo->onAltClick();
        for (int p = 0; p < 16; ++p)
            CHECK (parameterValue (r.rig.processor, params::padId (p, params::pad::solo)) ==
                   Approx (p == 2 ? 1.0f : 0.0f));
    }

    SECTION ("the mixer's mic rack and the Mic Blend panel are one blend (GUI-21)")
    {
        auto& kit = r.rig.processor.getKit();
        const auto mics = kit.getPadMics (0);
        REQUIRE (mics.size() >= 2);
        const auto slot = mics[1].slot;
        const auto name = kit.getMicSlots()[static_cast<size_t> (slot)].name;
        auto* rackBar = findByTitle<ValueControl> (editor.getMixerView(), "Pad 1 " + name);
        REQUIRE (rackBar != nullptr);
        rackBar->setValueFromUser (25.0f);
        editor.tickForTesting();
        const auto shares =
            state::blend::shares (state::blend::getPadWeights (r.rig.processor.getParameterState(), 0), mics);
        CHECK (shares[static_cast<size_t> (slot)] == Approx (0.25f).margin (0.005));

        editor.showView (View::kit);
        r.editor->getContext().selectPad (0);
        editor.tickForTesting();
        auto* panelBar = findByTitle<ValueControl> (editor.getKitView(), name);
        REQUIRE (panelBar != nullptr);
        CHECK (panelBar->getValue() == Approx (25.0f).margin (0.5));
    }
}

TEST_CASE ("Velocity x Mic map follows the zones and layer blends (GUI-12..14)", "[gui][kit]")
{
    EditorRig r;
    auto& kit = r.rig.processor.getKit();
    const auto layers = kit.getPadNumLayers (0);
    REQUIRE (layers >= 2);

    VelocityMicMap map (r.editor->getContext());
    map.setSize (500, 300);
    REQUIRE (static_cast<int> (map.getRows().size()) == layers);
    CHECK (map.getRows().front().hi == 127); // top row = loudest
    CHECK (map.getRows().back().lo == 1);

    // Custom zones (VEL-04) and an override (GUI-13) show in the rows.
    auto zones = kit.getZones (0);
    zones[0].second = 20;
    zones[1].first = 21;
    kit.setZones (0, zones);
    state::blend::copyPadBlendToLayer (r.rig.processor.getParameterState(), kit, 0, 1);
    map.rebuild();
    const auto& rows = map.getRows();
    const auto row1 =
        std::find_if (rows.begin(), rows.end(), [] (const VelocityMicMap::Row& row) { return row.layer == 1; });
    REQUIRE (row1 != rows.end());
    CHECK (row1->lo == 21);
    CHECK (row1->overridden);
    float total = 0.0f;
    for (const auto s : row1->shares)
        total += s;
    CHECK (total == Approx (1.0f).margin (1e-4));

    kit.setZones (0, {}); // reset to library
    map.rebuild();
    CHECK (map.getRows().back().hi == kit.getLibraryZones (0)[0].second);
}

TEST_CASE ("Curve editor shape (VEL-01)", "[gui][kit]")
{
    CHECK (CurveEditor::shape (1, 0.0f, 1, 127) == Approx (1.0f));
    CHECK (CurveEditor::shape (127, 0.0f, 1, 127) == Approx (127.0f));
    CHECK (CurveEditor::shape (64, 0.0f, 1, 127) == Approx (64.0f));
    CHECK (CurveEditor::shape (64, 1.0f, 1, 127) > 64.0f);  // soft: louder output
    CHECK (CurveEditor::shape (64, -1.0f, 1, 127) < 64.0f); // hard
    CHECK (CurveEditor::shape (127, 0.0f, 20, 100) == Approx (100.0f));
}

TEST_CASE ("Browser lists, filters and loads sounds (GUI-40..43)", "[gui][browser]")
{
    Rig rig;
    DrumBlendEditor editor (rig.processor);
    editor.setVisible (true);
    auto& browser = editor.getBrowserView();
    REQUIRE (browser.openLibrary (demoLibrary().root));
    CHECK (browser.getNumSounds() == 2);
    CHECK (rig.processor.getRegistry().findByRoot (demoLibrary().root).has_value()); // LIB-20

    browser.setSearchText ("snare");
    REQUIRE (browser.getNumSounds() == 1);
    CHECK (browser.getSoundId (0) == "Snare_Brass");
    browser.setSearchText ({});
    browser.setCategory ("Kick");
    REQUIRE (browser.getNumSounds() == 1);
    CHECK (browser.getSoundId (0) == "Kick_Deep");
    browser.setCategory ({});

    SECTION ("load to a pad (GUI-41)")
    {
        browser.setSearchText ("kick");
        browser.selectSound (0);
        browser.loadSelectedTo (6);
        REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
        CHECK (rig.processor.getKit().getPadProperty (6, state::kitIds::soundId).toString() == "Kick_Deep");
        CHECK (editor.getContext().getSelectedPad() == 6);
    }

    SECTION ("drag description round trip (GUI-41)")
    {
        juce::File root;
        juce::String id;
        REQUIRE (
            PadGrid::parseDragDescription (PadGrid::makeDragDescription (demoLibrary().root, "Snare_Brass"), root, id));
        CHECK (root == demoLibrary().root);
        CHECK (id == "Snare_Brass");
        CHECK (PadGrid::loadSound (editor.getContext(), 3, root, id).isEmpty());
        REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
        CHECK (rig.processor.getKit().getPadStatus (3).state == state::PadState::ready);
    }

    SECTION ("keep pad blend off: the library's default blend (GUI-43)")
    {
        rig.processor.getSettings().update ([] (state::SettingsData& d) { d.keepBlendOnSwap = false; });
        for (int s = 0; s < 8; ++s)
            rig.set (params::padMicId (2, s), 0.3f);
        CHECK (PadGrid::loadSound (editor.getContext(), 2, demoLibrary().root, "Kick_Deep").isEmpty());
        REQUIRE (rig.processor.getKit().waitUntilLoaded (20000));
        state::LibraryInfo info;
        REQUIRE (rig.processor.getKit().getLibrary (demoLibrary().root, info));
        for (const auto& mic : rig.processor.getKit().getPadMics (2))
            CHECK (parameterValue (rig.processor, params::padMicId (2, mic.slot)) ==
                   Approx (info.definition.findMic (mic.id)->defaultWeight));
        rig.processor.getSettings().update ([] (state::SettingsData& d) { d.keepBlendOnSwap = true; });
    }
}

TEST_CASE ("Align view shows the mics as the engine plays them (GUI-30..32)", "[gui][align]")
{
    EditorRig r;
    auto& editor = *r.editor;
    editor.getContext().selectPad (0);
    editor.showView (View::align);
    editor.tickForTesting();
    auto& align = editor.getAlignView();
    auto& kit = r.rig.processor.getKit();

    const auto& traces = align.getTraces();
    REQUIRE (traces.size() == kit.getPadMics (0).size());
    const auto ref = align.getReferenceMic();
    CHECK (traces[static_cast<size_t> (ref)].correlation == Approx (1.0f).margin (1e-4));

    // GUI-32: moving a mic switches the pad to Custom; the trace follows the new offset.
    const auto other = ref == 0 ? 1 : 0;
    const auto before = traces[static_cast<size_t> (other)].offset;
    const auto probe = align.sampleAt (traces[static_cast<size_t> (other)], 100.0);
    kit.setMicAlignment (0, traces[static_cast<size_t> (other)].id, before + 10.0);
    editor.tickForTesting();
    CHECK (kit.getPadProperty (0, state::kitIds::alignment).toString() == "custom");
    CHECK (align.getTraces()[static_cast<size_t> (other)].offset == Approx (before + 10.0));
    // Advancing a mic by 10 samples shows its sample from 10 samples later at the same time.
    CHECK (align.sampleAt (align.getTraces()[static_cast<size_t> (other)], 90.0) == Approx (probe).margin (1e-5));

    // A user polarity flip turns the correlation around.
    const auto corr = align.getTraces()[static_cast<size_t> (other)].correlation;
    kit.setMicPolarityFlipped (0, traces[static_cast<size_t> (other)].id, true);
    editor.tickForTesting();
    CHECK (align.getTraces()[static_cast<size_t> (other)].correlation == Approx (-corr).margin (1e-4));

    // IMP-16: when a sound has asRecordedAvailable == false, the Align view disables As recorded.
    TempFolder temp;
    juce::AudioBuffer<float> pulse (1, 1024);
    pulse.clear();
    pulse.setSample (0, 64, 0.8f);
    writeFixture (temp / "no-raw", 48000.0, { { "a" }, { "b" } }, { { { pulse, pulse }, 64 } });
    library::SoundDefinition def;
    REQUIRE (library::manifest::readFile (temp / "no-raw/Test/Fixture/sound.json", def).wasOk());
    def.asRecordedAvailable = false;
    REQUIRE (library::manifest::writeJsonFile (temp / "no-raw/Test/Fixture/sound.json", library::manifest::toVar (def))
                 .wasOk());
    r.rig.put (2, temp / "no-raw", "Fixture");
    editor.getContext().selectPad (2);
    editor.tickForTesting();
    auto* asRec = findByTitle<juce::TextButton> (align, strings::alignAsRecorded);
    if (asRec == nullptr)
        forEachComponent (align,
                          [&] (juce::Component& c)
                          {
                              if (auto* b = dynamic_cast<juce::TextButton*> (&c);
                                  b != nullptr && b->getButtonText() == strings::alignAsRecorded)
                                  asRec = b;
                          });
    REQUIRE (asRec != nullptr);
    CHECK_FALSE (asRec->isEnabled());
}

TEST_CASE ("GUI cleanup: mic blend MIDI learn and KitView playback controls (GUI-22, ENG-13, ENG-17)", "[gui][kit]")
{
    EditorRig r;
    auto& editor = *r.editor;
    editor.getContext().selectPad (0);
    editor.showView (View::kit);
    editor.tickForTesting();

    // MicBlendPanel pad-level sliders expose their automatable parameter index for MIDI learn.
    int kitMicControlsWithParam = 0;
    forEachComponent (editor.getKitView(),
                      [&] (juce::Component& c)
                      {
                          if (auto* v = dynamic_cast<ValueControl*> (&c); v != nullptr && v->getSource() != nullptr &&
                                                                          v->getSource()->getParameterIndex() >= 0 &&
                                                                          v->getTooltip() == strings::tipMicShare)
                              ++kitMicControlsWithParam;
                      });
    CHECK (kitMicControlsWithParam == 3);

    // KitView exposes Release, Choke ms and Self-choke controls and wires them to KitManager.
    auto* release = findByTitle<ValueControl> (editor.getKitView(), strings::release);
    auto* chokeMs = findByTitle<ValueControl> (editor.getKitView(), strings::chokeTime);
    REQUIRE (release != nullptr);
    REQUIRE (chokeMs != nullptr);
    release->setValueFromUser (450.0f);
    chokeMs->setValueFromUser (60.0f);
    CHECK (static_cast<float> (r.rig.processor.getKit().getPadProperty (0, state::kitIds::releaseMs)) ==
           Approx (450.0f));
    CHECK (static_cast<float> (r.rig.processor.getKit().getPadProperty (0, state::kitIds::chokeMs)) == Approx (60.0f));

    juce::ToggleButton* selfChoke = nullptr;
    forEachComponent (editor.getKitView(),
                      [&] (juce::Component& c)
                      {
                          if (auto* b = dynamic_cast<juce::ToggleButton*> (&c);
                              b != nullptr && b->getButtonText() == strings::selfChoke)
                              selfChoke = b;
                      });
    REQUIRE (selfChoke != nullptr);
    selfChoke->setToggleState (true, juce::dontSendNotification);
    REQUIRE (selfChoke->onClick != nullptr);
    selfChoke->onClick();
    CHECK (static_cast<bool> (r.rig.processor.getKit().getPadProperty (0, state::kitIds::selfChoke)));

    // MixerView mic rack bars also expose their automatable parameter index for MIDI learn.
    editor.showView (View::mixer);
    editor.tickForTesting();
    int mixerMicControlsWithParam = 0;
    forEachComponent (editor.getMixerView(),
                      [&] (juce::Component& c)
                      {
                          if (auto* v = dynamic_cast<ValueControl*> (&c); v != nullptr && v->getSource() != nullptr &&
                                                                          v->getSource()->getParameterIndex() >= 0 &&
                                                                          v->getTooltip() == strings::tipMicShare)
                              ++mixerMicControlsWithParam;
                      });
    CHECK (mixerMicControlsWithParam >= 3);
}

TEST_CASE ("Settings panel and status bar", "[gui][settings]")
{
    EditorRig r;
    auto& editor = *r.editor;
    editor.showSettings (true);
    CHECK (editor.getSettingsPanel().isVisible());
    CHECK (editor.getStatusBar().getText().contains (strings::statusLibraryOk));

    // The pan law reaches the engine (§13.4).
    r.rig.processor.getSettings().update ([] (state::SettingsData& d) { d.panLaw = engine::PanLaw::minus6Db; });
    r.rig.processor.getSettings().dispatchPendingMessages();
    CHECK (r.rig.processor.getEngine().getPanLaw() == engine::PanLaw::minus6Db);
    r.rig.processor.getSettings().update ([] (state::SettingsData& d) { d.panLaw = engine::PanLaw::minus3Db; });
    r.rig.processor.getSettings().dispatchPendingMessages();
}

TEST_CASE ("Option B UI: Wizard Map regex, Layers loudness, Validate grouping, Review corrections and Edit mics",
           "[gui][wizard][settings]")
{
    TempFolder temp;
    importer::demo::Spec spec;
    spec.sounds = importer::demo::Spec::defaultSounds();
    spec.breakage = importer::demo::Breakage::dcOffset;
    importer::demo::generate (spec, temp / "src");
    importer::useDocumentsFolderForTesting (temp / "docs");

    EditorRig r;
    auto& editor = *r.editor;
    auto& wizard = editor.showImportWizard();
    wizard.startNew (temp / "src");
    REQUIRE (wizard.waitUntilIdle (60000));

    juce::Image canvas (
        juce::SoftwareImageType().create (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true));
    auto paintEditor = [&]
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, true);
    };

    // Map step: Regex toggle adds/removes re: prefix (GUI-51).
    wizard.showStep (ImportWizard::map);
    paintEditor();
    juce::ToggleButton* regexBtn = nullptr;
    forEachComponent (wizard,
                      [&] (juce::Component& c)
                      {
                          if (auto* b = dynamic_cast<juce::ToggleButton*> (&c);
                              b != nullptr && b->getButtonText() == strings::regexMode)
                              regexBtn = b;
                      });
    auto* patternEd = findByTitle<juce::TextEditor> (wizard, strings::patternLabel);
    REQUIRE (patternEd != nullptr);
    REQUIRE (regexBtn != nullptr);
    regexBtn->setToggleState (true, juce::dontSendNotification);
    REQUIRE (regexBtn->onClick != nullptr);
    regexBtn->onClick();
    CHECK (patternEd->getText().startsWith ("re:"));
    regexBtn->setToggleState (false, juce::dontSendNotification);
    regexBtn->onClick();
    CHECK_FALSE (patternEd->getText().startsWith ("re:"));
    CHECK_FALSE (wizard.getSession().profile.pattern.startsWith ("re:"));

    // Mics step paints cleanly with mono/stereo badge and drag-drop rows (GUI-52).
    wizard.showStep (ImportWizard::mics);
    paintEditor();

    // Layers step measures loudness in the background and paints scatter + velocity bar (GUI-53).
    wizard.showStep (ImportWizard::layers);
    REQUIRE (wizard.waitUntilIdle (60000));
    CHECK (wizard.getSession().hasMeasuredLoudness());
    paintEditor();

    // Validate step supports Group by sound and expandable Technical details (GUI-54, GUI-59).
    wizard.showStep (ImportWizard::validate);
    REQUIRE (wizard.waitUntilIdle (120000));
    paintEditor();
    juce::TextButton *groupByBtn = nullptr, *detailsBtn = nullptr;
    forEachComponent (wizard,
                      [&] (juce::Component& c)
                      {
                          if (auto* b = dynamic_cast<juce::TextButton*> (&c))
                          {
                              if (b->getButtonText() == strings::groupBySound)
                                  groupByBtn = b;
                              else if (b->getButtonText() == strings::techDetails)
                                  detailsBtn = b;
                          }
                      });
    REQUIRE (groupByBtn != nullptr);
    REQUIRE (detailsBtn != nullptr);
    groupByBtn->setToggleState (true, juce::dontSendNotification);
    groupByBtn->onClick();
    CHECK (groupByBtn->getButtonText() == strings::groupByCheck);
    detailsBtn->setToggleState (true, juce::dontSendNotification);
    detailsBtn->onClick();
    paintEditor();

    // Review step paints Sound x Mic availability matrix and per-hit Take correction bar (GUI-55, MIC-11).
    wizard.showStep (ImportWizard::review);
    paintEditor();
    juce::Label* corrLabel = nullptr;
    forEachComponent (wizard,
                      [&] (juce::Component& c)
                      {
                          if (auto* l = dynamic_cast<juce::Label*> (&c);
                              l != nullptr && l->getText() == strings::hitCorrectionTitle)
                              corrLabel = l;
                      });
    CHECK (corrLabel != nullptr);

    // Settings panel: Edit mics... opens inline MIC-10 editor overlay and Escape closes it cleanly.
    wizard.setVisible (false);
    editor.showSettings (true);
    auto& settings = editor.getSettingsPanel();
    REQUIRE (r.rig.processor.getRegistry().addOrUpdate (demoLibrary().root).wasOk());
    r.rig.processor.getRegistry().dispatchPendingMessages();
    editor.getContext().registry.dispatchPendingMessages();
    auto* list = findByTitle<juce::ListBox> (settings, strings::libraries);
    REQUIRE (list != nullptr);
    list->selectRow (0);
    juce::TextButton* editMicsBtn = nullptr;
    forEachComponent (settings,
                      [&] (juce::Component& c)
                      {
                          if (auto* b = dynamic_cast<juce::TextButton*> (&c);
                              b != nullptr && b->getButtonText() == strings::libEditMics)
                              editMicsBtn = b;
                      });
    REQUIRE (editMicsBtn != nullptr);
    editMicsBtn->onClick();
    paintEditor();
    bool hasMicEditorHeader = false;
    forEachComponent (settings,
                      [&] (juce::Component& c)
                      {
                          if (auto* l = dynamic_cast<juce::Label*> (&c);
                              l != nullptr && l->getText().startsWith (strings::editMicsTitle))
                              hasMicEditorHeader = true;
                      });
    CHECK (hasMicEditorHeader);
    CHECK (settings.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK (settings.isVisible());

    importer::useDocumentsFolderForTesting (
        juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("drumblend-test-docs"));
}

// ---------------------------------------------------------------------------------------------------------------------
TEST_CASE ("Editor frame cost with meters active (SPEC 15.2)", "[gui][perf]")
{
    EditorRig r;
    auto& editor = *r.editor;
    editor.showView (View::mixer);
    editor.tickForTesting();

    // What repaints each frame while audio plays in the Mixer view: the meters (§14.2: nothing else animates).
    std::vector<juce::Component*> meters;
    forEachComponent (editor.getContent(),
                      [&] (juce::Component& c)
                      {
                          if (isVisibleInEditor (c) && (dynamic_cast<LevelMeter*> (&c) != nullptr ||
                                                        dynamic_cast<CorrelationMeter*> (&c) != nullptr))
                              meters.push_back (&c);
                      });
    REQUIRE (meters.size() >= 18); // 16 pads, master, correlation (+ header)

    auto& engine = r.rig.processor.getEngine();
    std::vector<float> noise (800);
    juce::Random random (1);
    constexpr int frames = 300;
    // One software canvas and one graphics context per frame, as a window repaints its dirty regions (a new Direct2D
    // image per paint would cost far more than the drawing).
    juce::Image window (
        juce::SoftwareImageType().create (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true));
    double frameMs = 0.0, tickMs = 0.0;
    for (int f = 0; f < frames; ++f)
    {
        // A block of new audio on every pad and the master between two frames.
        for (auto& x : noise)
            x = (random.nextFloat() * 2.0f - 1.0f) * (0.1f + 0.4f * static_cast<float> ((f / 10) % 3));
        for (int p = 0; p < 16; ++p)
            engine.getPadMeter (p).add (noise.data(), noise.data(), static_cast<int> (noise.size()));
        engine.getMasterMeter().add (noise.data(), noise.data(), static_cast<int> (noise.size()));

        const auto start = juce::Time::getMillisecondCounterHiRes();
        editor.tickForTesting();
        tickMs += juce::Time::getMillisecondCounterHiRes() - start;
        juce::Graphics g (window);
        for (auto* meter : meters)
        {
            // What refresh() repaints (the moving part), as the window does.
            auto moving = meter->getLocalBounds();
            if (auto* level = dynamic_cast<LevelMeter*> (meter))
                moving = level->getMovingArea();
            else if (auto* correlation = dynamic_cast<CorrelationMeter*> (meter))
                moving = correlation->getMovingArea();
            const juce::Graphics::ScopedSaveState save (g);
            const auto origin = editor.getContent().getLocalPoint (meter, juce::Point<int>());
            g.setOrigin (origin);
            g.reduceClipRegion (moving);
            meter->paintEntireComponent (g, true);
        }
        frameMs += juce::Time::getMillisecondCounterHiRes() - start;
    }
    const auto perFrame = frameMs / frames;

    UNSCOPED_INFO ("of which frame updates: " << tickMs / frames << " ms");
    UNSCOPED_INFO ("mixer frame with all meters moving: " << perFrame << " ms (60 fps budget for 5 % CPU: 0.83 ms)");
    // Target (§15.2): <= 5 % of a core at 60 fps = 0.83 ms per frame on the target machines. Shared CI runners are
    // several times slower and noisy, so there the limit only catches gross regressions; the value is in the log.
    const auto ci = juce::SystemStats::getEnvironmentVariable ("CI", {}).isNotEmpty();
    CHECK (perFrame < 0.83 * (ci ? 6.0 : 2.0));

    // For reference: repainting the whole editor (never needed while only meters move).
    juce::Image canvas (
        juce::SoftwareImageType().create (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true));
    const auto start = juce::Time::getMillisecondCounterHiRes();
    for (int f = 0; f < 10; ++f)
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, true);
    }
    UNSCOPED_INFO ("full editor repaint: " << (juce::Time::getMillisecondCounterHiRes() - start) / 10.0 << " ms");
}

// Not run by default: renders every view of a loaded kit to PNG files for visual review against the wireframes
// (SPEC §14). Run with: DrumBlendTests "[.screenshots]" (files go to DRUMBLEND_SCREENSHOTS or the temp folder).
TEST_CASE ("Screenshots of every view", "[.screenshots]")
{
    const auto folder = juce::SystemStats::getEnvironmentVariable (
        "DRUMBLEND_SCREENSHOTS", juce::File::getSpecialLocation (juce::File::tempDirectory)
                                     .getChildFile ("drumblend-screenshots")
                                     .getFullPathName());
    const juce::File out (folder);
    out.createDirectory();

    EditorRig r;
    auto& kit = r.rig.processor.getKit();
    kit.setPadProperty (0, state::kitIds::colour, theme::padPalette[0].toString());
    kit.setPadProperty (1, state::kitIds::colour, theme::padPalette[3].toString());
    r.rig.put (4, "Snare_Brass");
    kit.setPadProperty (4, state::kitIds::output, 3);
    state::blend::copyPadBlendToLayer (r.rig.processor.getParameterState(), kit, 1, 2);
    r.rig.weights (1, { { "cond", 0.5f }, { "dyn", 0.3f }, { "ribbon", 0.2f } });
    r.editor->getBrowserView().openLibrary (demoLibrary().root);
    r.editor->getBrowserView().selectSound (1);
    auto& editor = *r.editor;
    editor.getContext().selectPad (1);

    // Some audio in the meters.
    r.rig.render (24000, { { 0, noteOn (36, 120) }, { 2000, noteOn (37, 90) } });
    editor.tickForTesting();

    auto save = [&] (const juce::String& name)
    {
        editor.tickForTesting();
        juce::Image image (
            juce::SoftwareImageType().create (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true));
        juce::Graphics g (image);
        editor.paintEntireComponent (g, true);
        juce::PNGImageFormat png;
        const auto file = out.getChildFile (name + ".png");
        file.deleteFile();
        juce::FileOutputStream stream (file);
        REQUIRE (png.writeImageToStream (image, stream));
    };
    for (const auto& [view, name] : { std::pair { View::kit, "kit" }, std::pair { View::mixer, "mixer" },
                                      std::pair { View::align, "align" }, std::pair { View::browser, "browser" } })
    {
        editor.showView (view);
        save (name);
    }
    editor.getContext().setEditLayer (2);
    editor.showView (View::kit);
    save ("kit-layer");
    editor.showSettings (true);
    save ("settings");
    editor.showSettings (false);
    editor.setSize (DrumBlendEditor::minWidth, DrumBlendEditor::minHeight);
    editor.showView (View::kit);
    save ("kit-min");
    editor.showView (View::mixer);
    save ("mixer-min");

    // The Import Wizard on a fresh demo source, one picture per step.
    editor.setSize (1280, 800);
    TempFolder temp;
    importer::demo::Spec spec;
    spec.naming = "{sound}_{mic}_{layer}_{rr}";
    importer::demo::generate (spec, temp / "My recordings");
    auto& wizard = editor.showImportWizard();
    wizard.startNew (temp / "My recordings");
    REQUIRE (wizard.waitUntilIdle (60000));
    const char* names[] { "wizard-1-source",   "wizard-2-map",     "wizard-3-mics",   "wizard-4-layers",
                          "wizard-5-validate", "wizard-6-analyse", "wizard-7-review", "wizard-8-write" };
    for (int step = 0; step < ImportWizard::numSteps; ++step)
    {
        save (names[step]);
        wizard.next();
        REQUIRE (wizard.waitUntilIdle (120000));
    }
}
