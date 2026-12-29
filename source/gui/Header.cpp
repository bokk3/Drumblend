#include "gui/Header.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/Dialogs.h"
#include "gui/Theme.h"
#include "state/Presets.h"

namespace drumblend
{
class Header::GearButton final : public juce::Button
{
public:
    GearButton()
        : juce::Button (strings::settingsButton)
    {
        setTooltip (strings::tipSettings);
        setTitle (strings::settingsButton);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced (4.0f);
        const auto centre = b.getCentre();
        const auto outer = std::min (b.getWidth(), b.getHeight()) * 0.5f;
        juce::Path gear;
        constexpr int teeth = 8;
        for (int i = 0; i < teeth * 2; ++i)
        {
            const auto angle = juce::MathConstants<float>::twoPi * static_cast<float> (i) / (teeth * 2);
            const auto r = (i % 2 == 0) ? outer : outer * 0.72f;
            const auto p = centre.getPointOnCircumference (r, angle);
            if (i == 0)
                gear.startNewSubPath (p);
            else
                gear.lineTo (p);
        }
        gear.closeSubPath();
        gear.addEllipse (juce::Rectangle<float> (outer * 0.7f, outer * 0.7f).withCentre (centre));
        gear.setUsingNonZeroWinding (false);
        g.setColour (down ? theme::accent
                          : (highlighted || hasKeyboardFocus (false) ? theme::textPrimary : theme::textSecondary));
        g.fillPath (gear);
    }
};

Header::Header (EditorContext& c)
    : context (c)
{
    const char* names[] { strings::viewKit, strings::viewMixer, strings::viewAlign, strings::viewBrowser };
    const char* tips[] { strings::tipViewKit, strings::tipViewMixer, strings::tipViewAlign, strings::tipViewBrowser };
    for (size_t i = 0; i < tabs.size(); ++i)
    {
        auto& tab = tabs[i];
        tab.setButtonText (names[i]);
        tab.setTooltip (tips[i]);
        tab.setRadioGroupId (1001);
        tab.setClickingTogglesState (true);
        tab.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) |
                               (i < 3 ? juce::Button::ConnectedOnRight : 0));
        tab.onClick = [this, i]
        {
            if (tabs[i].getToggleState() && onViewSelected != nullptr)
                onViewSelected (static_cast<View> (i));
        };
        addAndMakeVisible (tab);
    }
    settingsButton = std::make_unique<GearButton>();
    settingsButton->onClick = [this]
    {
        if (onSettings != nullptr)
            onSettings();
    };
    addAndMakeVisible (*settingsButton);

    for (auto* label : { &cpuLabel, &voicesLabel, &ramLabel, &outLabel })
    {
        label->setFont (theme::monoFont (10.5f));
        label->setColour (juce::Label::textColourId, theme::textSecondary);
        label->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (*label);
    }
    outLabel.setFont (theme::monoFont (9.5f, true));
    outLabel.setText ("OUT", juce::dontSendNotification);
    outLabel.setTooltip (strings::tipMasterMeter);
    cpuLabel.setTooltip (strings::tipCpu);
    voicesLabel.setTooltip (strings::tipVoices);
    ramLabel.setTooltip (strings::tipRam);
    masterMeter.setSource (&context.getMasterMeter());
    masterMeter.setTooltip (strings::tipMasterMeter);
    masterMeter.setHorizontal (true);
    addAndMakeVisible (masterMeter);

    previousButton.setTooltip (strings::tipPreviousKit);
    nextButton.setTooltip (strings::tipNextKit);
    presetButton.setTooltip (strings::tipPresetMenu);
    presetButton.setTitle (strings::tipPresetMenu);
    saveButton.setTooltip (strings::tipSave);
    undoButton.setTooltip (strings::tipUndo);
    redoButton.setTooltip (strings::tipRedo);
    previousButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    presetButton.onClick = [this] { showPresetMenu(); };
    saveButton.onClick = [this] { save(); };
    undoButton.onClick = [this] { context.processor.getHistory().undo(); };
    redoButton.onClick = [this] { context.processor.getHistory().redo(); };
    previousButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    presetButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    nextButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    undoButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    redoButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    for (auto* b : { &previousButton, &nextButton, &presetButton, &saveButton, &undoButton, &redoButton })
        addAndMakeVisible (*b);
    refreshPresetBar();

    context.addListener (this);
    setView (View::kit);
}

void Header::refreshPresetBar()
{
    auto& processor = context.processor;
    const auto text = processor.getPresetName() + (processor.isPresetModified() ? " *" : "");
    if (text != presetButton.getButtonText())
        presetButton.setButtonText (text);
    auto& history = processor.getHistory();
    undoButton.setEnabled (history.canUndo());
    redoButton.setEnabled (history.canRedo());
    undoButton.setTooltip (history.canUndo() && history.getUndoDescription().isNotEmpty()
                               ? juce::String (strings::undo) + " " + history.getUndoDescription()
                               : juce::String (strings::tipUndo));
}

namespace
{
// Starter kits first, then the saved kits: what prev / next step through.
struct KitEntry
{
    int starter = -1;
    juce::File file;
};

std::vector<KitEntry> kitEntries()
{
    std::vector<KitEntry> entries;
    for (int i = 0; i < state::presets::starterKitNames().size(); ++i)
        entries.push_back ({ i, {} });
    for (const auto& f : state::presets::list (state::presets::Kind::kit))
        entries.push_back ({ -1, f });
    return entries;
}
} // namespace

void Header::stepPreset (int direction)
{
    auto& processor = context.processor;
    const auto entries = kitEntries();
    const auto current = processor.getPresetFile();
    const auto name = processor.getPresetName();
    int index = -1;
    for (size_t i = 0; i < entries.size(); ++i)
        if ((entries[i].starter < 0 && entries[i].file == current) ||
            (entries[i].starter >= 0 && current == juce::File() &&
             state::presets::starterKitNames()[entries[i].starter] == name))
            index = static_cast<int> (i);
    const auto count = static_cast<int> (entries.size());
    const auto next = ((index < 0 ? (direction > 0 ? -1 : 0) : index) + direction + count) % count;
    const auto& entry = entries[static_cast<size_t> (next)];
    if (entry.starter >= 0)
        processor.loadStarterKit (entry.starter);
    else if (const auto result = processor.loadKitPreset (entry.file); result.failed() && onMessage != nullptr)
        onMessage (result.getErrorMessage());
    refreshPresetBar();
}

void Header::save()
{
    auto& processor = context.processor;
    const auto file = processor.getPresetFile();
    if (file.existsAsFile() && file.isAChildOf (state::presets::folder (state::presets::Kind::kit)))
    {
        if (const auto result = processor.saveKitPreset (file); result.failed() && onMessage != nullptr)
            onMessage (result.getErrorMessage());
        refreshPresetBar();
    }
    else
        saveAs();
}

void Header::saveAs()
{
    auto& processor = context.processor;
    dialogs::askForPresetFile (this, strings::saveKitTitle, state::presets::folder (state::presets::Kind::kit),
                               state::presets::extension (state::presets::Kind::kit), processor.getPresetName(),
                               [this, safe = juce::Component::SafePointer<Header> (this)] (const juce::File& file)
                               {
                                   if (safe == nullptr)
                                       return;
                                   if (const auto result = context.processor.saveKitPreset (file);
                                       result.failed() && onMessage != nullptr)
                                       onMessage (result.getErrorMessage());
                                   refreshPresetBar();
                               });
}

void Header::showPresetMenu()
{
    auto& processor = context.processor;
    juce::PopupMenu menu;

    juce::PopupMenu starters;
    const auto starterNames = state::presets::starterKitNames();
    for (int i = 0; i < starterNames.size(); ++i)
        starters.addItem (starterNames[i],
                          [this, i]
                          {
                              context.processor.loadStarterKit (i);
                              refreshPresetBar();
                          });
    menu.addSubMenu (strings::menuStarterKits, starters);

    // Saved kits, by folder (ST-06).
    const auto kitFolder = state::presets::folder (state::presets::Kind::kit);
    std::map<juce::String, juce::PopupMenu> subfolders;
    juce::PopupMenu yours;
    for (const auto& file : state::presets::list (state::presets::Kind::kit))
    {
        auto action = [this, file]
        {
            if (const auto result = context.processor.loadKitPreset (file); result.failed() && onMessage != nullptr)
                onMessage (result.getErrorMessage());
            refreshPresetBar();
        };
        const auto ticked = file == processor.getPresetFile();
        const auto relative = file.getParentDirectory().getRelativePathFrom (kitFolder);
        if (file.getParentDirectory() == kitFolder)
            yours.addItem (file.getFileNameWithoutExtension(), true, ticked, action);
        else
            subfolders[relative].addItem (file.getFileNameWithoutExtension(), true, ticked, action);
    }
    for (auto& [folderName, sub] : subfolders)
        yours.addSubMenu (folderName, sub);
    if (yours.getNumItems() == 0)
        yours.addItem (strings::menuNoKits, false, false, [] {});
    menu.addSubMenu (strings::menuYourKits, yours);
    menu.addSeparator();
    menu.addItem (strings::menuSaveKitAs, [this] { saveAs(); });
    menu.addItem (strings::menuAutoFill,
                  [this]
                  {
                      state::LibraryInfo library;
                      const juce::File folder (context.processor.getLastLibraryFolder());
                      if (folder == juce::File() || ! context.kit.getLibrary (folder, library))
                      {
                          if (onMessage != nullptr)
                              onMessage (strings::autoFillNoLibrary);
                          return;
                      }
                      const auto filled = state::presets::autoFill (context.kit, library);
                      if (onMessage != nullptr)
                          onMessage (juce::String (filled) + strings::autoFillDone + library.definition.name);
                  });

    // Mixes (ST-05).
    juce::PopupMenu mixes;
    mixes.addItem (strings::menuSaveMixAs,
                   [this]
                   {
                       dialogs::askForPresetFile (
                           this, strings::saveMixTitle, state::presets::folder (state::presets::Kind::mix),
                           state::presets::extension (state::presets::Kind::mix), {},
                           [this] (const juce::File& file)
                           {
                               auto& p = context.processor;
                               state::presets::save (state::presets::makeMix (p.getParameterState(), p.getKit(),
                                                                              file.getFileNameWithoutExtension()),
                                                     file);
                           });
                   });
    const auto mixFiles = state::presets::list (state::presets::Kind::mix);
    if (! mixFiles.isEmpty())
        mixes.addSeparator();
    for (const auto& file : mixFiles)
        mixes.addItem (file.getFileNameWithoutExtension(),
                       [this, file]
                       {
                           if (const auto result = context.processor.loadMixPreset (file);
                               result.failed() && onMessage != nullptr)
                               onMessage (result.getErrorMessage());
                       });
    menu.addSubMenu (strings::menuMixes, mixes);
    menu.addSeparator();
    menu.addItem (strings::menuShowPresets,
                  [] { state::presets::folder (state::presets::Kind::kit).getParentDirectory().startAsProcess(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetButton));
}

Header::~Header()
{
    context.removeListener (this);
}

void Header::setView (View view)
{
    tabs[static_cast<size_t> (view)].setToggleState (true, juce::dontSendNotification);
}

void Header::frame()
{
    masterMeter.refresh();
    if (frameCounter % 5 == 0)
        refreshPresetBar();
    if (++frameCounter % 15 != 0) // the numbers change four times a second
        return;
    auto& processor = context.processor;
    cpuLabel.setText ("CPU " + juce::String (juce::roundToInt (processor.getCpuLoad() * 100.0)) + "%",
                      juce::dontSendNotification);
    voicesLabel.setText ("Voices " + juce::String (processor.getEngine().getActiveVoiceCount()) + "/" +
                             juce::String (context.settings.get().maxVoices),
                         juce::dontSendNotification);
    const auto mem = context.kit.getMemoryBreakdown();
    auto formatMem = [] (size_t bytes) -> juce::String
    {
        const auto mb = static_cast<double> (bytes) / (1024.0 * 1024.0);
        return mb >= 1024.0 ? juce::String (mb / 1024.0, 1) + " GB" : juce::String (juce::roundToInt (mb)) + " MB";
    };
    // MEM-04 / MEM-10: process-wide used / budget, warning tint above 70 % physical RAM or over budget.
    ramLabel.setText ("RAM " + formatMem (mem.processUsedBytes) + "/" + formatMem (mem.budgetBytes),
                      juce::dontSendNotification);
    ramLabel.setColour (juce::Label::textColourId, mem.pagingWarning || mem.processUsedBytes > mem.budgetBytes
                                                       ? theme::warning
                                                       : theme::textSecondary);
}

void Header::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    juce::ColourGradient grad (theme::bg1Top, 0.0f, 0.0f, theme::bg1, 0.0f, b.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (b);

    // Subtle 1 px top glass sheen + bottom hairline.
    g.setColour (theme::specular);
    g.drawHorizontalLine (0, 0.0f, b.getWidth());
    g.setColour (theme::line);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, b.getWidth());

    // Custom vector DrumBlend brand mark + wordmark.
    theme::drawBrandMark (g, { 14.0f, 17.0f, 28.0f, 28.0f });
    if (getWidth() >= 1200)
    {
        g.setColour (theme::textPrimary);
        g.setFont (theme::font (theme::textTitle, true));
        g.drawText (build::productName, 50, 0, 146, getHeight(), juce::Justification::centredLeft);
    }

    // Recessed obsidian pill housing behind the 4 view tabs.
    const auto tabHousing = tabs.front().getBounds().getUnion (tabs.back().getBounds()).toFloat().expanded (3.0f, 3.0f);
    if (! tabHousing.isEmpty())
    {
        g.setColour (theme::bg0);
        g.fillRoundedRectangle (tabHousing, theme::controlRadius + 2.0f);
        g.setColour (theme::line.withAlpha (0.85f));
        g.drawRoundedRectangle (tabHousing, theme::controlRadius + 2.0f, 1.0f);
    }
}

void Header::resized()
{
    auto area = getLocalBounds().reduced (12, 0);
    settingsButton->setBounds (area.removeFromRight (36).withSizeKeepingCentre (32, 32));
    area.removeFromRight (12);
    auto stats = area.removeFromRight (std::min (256, std::max (238, area.getWidth() - 920)));
    area.removeFromRight (12);

    // Logo (name only when there is room), preset bar, tabs.
    area.removeFromLeft (getWidth() >= 1200 ? 190 : 40);
    const auto barWidth = std::min (380, area.getWidth() / 2);
    auto bar = area.removeFromLeft (barWidth).withSizeKeepingCentre (barWidth, 28);
    previousButton.setBounds (bar.removeFromLeft (26));
    redoButton.setBounds (bar.removeFromRight (46));
    undoButton.setBounds (bar.removeFromRight (46));
    bar.removeFromRight (6);
    saveButton.setBounds (bar.removeFromRight (48));
    bar.removeFromRight (6);
    nextButton.setBounds (bar.removeFromRight (26));
    presetButton.setBounds (bar);
    area.removeFromLeft (12);

    auto statsTop = stats.removeFromTop (getHeight() / 2).withTrimmedTop (8);
    auto statsBottom = stats.withTrimmedBottom (8);
    masterMeter.setBounds (statsBottom.removeFromRight (90).withSizeKeepingCentre (90, 12));
    statsBottom.removeFromRight (4);
    outLabel.setBounds (statsBottom.removeFromRight (28));
    ramLabel.setBounds (statsTop.removeFromRight (std::max (112, statsTop.getWidth() * 47 / 100)));
    voicesLabel.setBounds (statsTop.removeFromRight (std::max (74, statsTop.getWidth() * 58 / 100)));
    cpuLabel.setBounds (statsTop);

    auto tabArea = area.withSizeKeepingCentre (std::min (area.getWidth(), 4 * 88), 30);
    const auto w = tabArea.getWidth() / 4;
    for (auto& tab : tabs)
        tab.setBounds (tabArea.removeFromLeft (w));
}

// ---------------------------------------------------------------------------------------------------------------------
StatusBar::StatusBar (EditorContext& c)
    : context (c)
{
    context.addListener (this);
    updateStatus();
}

StatusBar::~StatusBar()
{
    context.removeListener (this);
}

void StatusBar::updateStatus()
{
    juce::StringArray parts;
    int loading = -1, problems = 0, assigned = 0;
    float loadingProgress = 0.0f;
    for (int p = 0; p < 16; ++p)
    {
        const auto s = context.kit.getPadStatus (p);
        assigned += s.state != state::PadState::empty ? 1 : 0;
        if (s.state == state::PadState::loading && loading < 0)
        {
            loading = p;
            loadingProgress = s.loadProgress;
        }
        problems += (s.state == state::PadState::missing || s.state == state::PadState::error ||
                     s.state == state::PadState::partial || s.filesChanged)
                        ? 1
                        : 0;
    }
    parts.add (assigned == 0 && context.registry.getEntries().empty() ? strings::statusNoLibrary
                                                                      : strings::statusLibraryOk);
    if (loading >= 0)
        parts.add (juce::String (strings::statusLoading) + " " + context.padName (loading) + " " +
                   juce::String (juce::roundToInt (loadingProgress * 100.0f)) + "%");
    parts.add (juce::String (strings::statusWarnings) + ": " + juce::String (problems));
    if (const auto resolved = context.kit.getResolveMessage(); resolved.isNotEmpty())
        parts.add (resolved); // LIB-18: pads matched by name or fingerprint, reported once
    if (const auto mem = context.kit.getMemoryBreakdown(); mem.pagingWarning)
        parts.add (strings::memoryPagingWarning); // MEM-10
    status = parts.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 "));
    repaint();
}

void StatusBar::showMessage (const juce::String& text)
{
    message = text;
    messageUntil = juce::Time::getMillisecondCounterHiRes() + 6000.0;
    repaint();
}

void StatusBar::frame()
{
    // MIDI learn in progress, a recent message, or (GUI-07) the hovered control's help text.
    juce::String text;
    auto& processor = context.processor;
    if (processor.getLearningParameter() >= 0)
        text = strings::statusLearningCc;
    else if (const auto pad = processor.getLearningPad(); pad >= 0)
        text = strings::statusLearningNote + context.padName (pad);
    else if (juce::Time::getMillisecondCounterHiRes() < messageUntil)
        text = message;
    else if (auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
        for (auto* comp = under; comp != nullptr; comp = comp->getParentComponent())
            if (auto* client = dynamic_cast<juce::TooltipClient*> (comp))
                if (text = client->getTooltip(); text.isNotEmpty())
                    break;
    const auto lit = context.hadMidiRecently();
    if (text != help || lit != midiLit)
    {
        help = text;
        midiLit = lit;
        repaint();
    }
    if (context.kit.isLoading())
        updateStatus();
}

void StatusBar::paint (juce::Graphics& g)
{
    const auto b = getLocalBounds().toFloat();
    juce::ColourGradient grad (theme::bg1, 0.0f, 0.0f, theme::bg0, 0.0f, b.getBottom(), false);
    g.setGradientFill (grad);
    g.fillRect (b);
    g.setColour (theme::line);
    g.drawHorizontalLine (0, 0.0f, b.getWidth());

    auto area = getLocalBounds().reduced (12, 0);
    g.setFont (theme::font (theme::textSmall));
    g.setColour (theme::textSecondary);
    const auto statusWidth =
        juce::GlyphArrangement::getStringWidthInt (juce::Font (theme::font (theme::textSmall)), status) + 8;
    g.drawText (status, area.removeFromLeft (statusWidth), juce::Justification::centredLeft);
    auto midi = area.removeFromLeft (70);
    g.drawText (juce::String::fromUTF8 ("\xc2\xb7 ") + strings::statusMidi, midi.removeFromLeft (44),
                juce::Justification::centredLeft);
    const auto led = midi.removeFromLeft (12).withSizeKeepingCentre (7, 7).toFloat();
    if (midiLit)
        theme::drawGlow (g, led.getCentre(), 9.0f, theme::meterGreen, 0.55f);
    g.setColour (midiLit ? theme::meterGreen : theme::lineBright.withAlpha (0.6f));
    g.fillEllipse (led);

    // Subtle tabular mono version badge pinned to the right edge (clear of the resize corner).
    area.removeFromRight (16);
    const auto verText = juce::String ("v") + build::versionFull;
    const juce::Font verFont (theme::monoFont (10.0f));
    const auto verWidth = juce::GlyphArrangement::getStringWidthInt (verFont, verText) + 12;
    const auto verArea = area.removeFromRight (verWidth).withSizeKeepingCentre (verWidth, 16).toFloat();
    g.setColour (theme::bg2.withAlpha (0.65f));
    g.fillRoundedRectangle (verArea, 4.0f);
    g.setColour (theme::line.withAlpha (0.75f));
    g.drawRoundedRectangle (verArea, 4.0f, 0.75f);
    g.setColour (theme::textSecondary);
    g.setFont (verFont);
    g.drawText (verText, verArea, juce::Justification::centred, false);
    area.removeFromRight (8);

    g.setFont (theme::font (theme::textSmall));
    g.setColour (theme::textPrimary);
    g.drawText (help, area, juce::Justification::centredLeft, true);
}
} // namespace drumblend
