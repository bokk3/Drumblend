#include "gui/SettingsPanel.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/Dialogs.h"
#include "gui/Theme.h"
#include "library/ManifestJson.h"

namespace drumblend
{
namespace
{
const int voiceChoices[] { 32, 64, 128, 256, 512 };
const float scaleChoices[] { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f }; // GUI-01
const int budgetMbChoices[] { 0, 1024, 2048, 4096, 8192, 16384, 32768 };

juce::StringArray qualityNames()
{
    return { strings::qualityEco, strings::qualityStandard, strings::qualityHigh, strings::qualityUltra };
}

juce::Label* makeCaption (juce::Component& parent, const juce::String& text,
                          std::vector<std::unique_ptr<juce::Label>>& owner)
{
    auto label = std::make_unique<juce::Label> (juce::String(), text);
    styleCaption (*label, theme::textBody);
    parent.addAndMakeVisible (*label);
    owner.push_back (std::move (label));
    return owner.back().get();
}

// Inline MIC-10 editor overlay: edit display name, short name, colour, kind, default weight, reference mic and order
// without re-importing, plus a direct jump to the Import Wizard's Mics step for ID / channel changes.
class MicMetadataEditor final : public juce::Component
{
public:
    MicMetadataEditor (EditorContext& ctx, const library::RegistryEntry& entry,
                       const library::LibraryDefinition& definition, std::function<void()> closeCb,
                       std::function<void()> reimportCb)
        : context (ctx)
        , libraryId (entry.libraryId)
        , mics (definition.mics)
        , referenceMic (definition.referenceMic)
        , onClose (std::move (closeCb))
        , onReimport (std::move (reimportCb))
    {
        setWantsKeyboardFocus (true);
        header.setText (juce::String (strings::editMicsTitle) + "  -  " + entry.name, juce::dontSendNotification);
        header.setFont (theme::font (theme::textLarge, true));
        styleCaption (subtitle, theme::textSmall);
        subtitle.setText (strings::tipLibEditMics, juce::dontSendNotification);

        viewport.setViewedComponent (&rowsHost, false);
        viewport.setScrollBarsShown (true, false);

        saveButton.setColour (juce::TextButton::buttonColourId, theme::accent);
        saveButton.setColour (juce::TextButton::textColourOffId, theme::onAccent);
        saveButton.onClick = [this]
        {
            const auto r = context.registry.updateMicMetadata (libraryId, mics, referenceMic);
            if (r.failed())
            {
                if (context.showMessage != nullptr)
                    context.showMessage (r.getErrorMessage());
                return;
            }
            if (onClose != nullptr)
                onClose();
        };
        cancelButton.onClick = [this]
        {
            if (onClose != nullptr)
                onClose();
        };
        reimportButton.onClick = [this]
        {
            if (onReimport != nullptr)
                onReimport();
        };

        for (juce::Component* c : std::initializer_list<juce::Component*> {
                 &header, &subtitle, &viewport, &reimportButton, &cancelButton, &saveButton })
            addAndMakeVisible (c);
        rebuild();
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::bg1);
        g.fillRoundedRectangle (getLocalBounds().toFloat(), theme::radius);
        g.setColour (theme::line);
        g.drawRoundedRectangle (getLocalBounds().toFloat(), theme::radius, 1.0f);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (16);
        header.setBounds (area.removeFromTop (24));
        subtitle.setBounds (area.removeFromTop (18));
        area.removeFromTop (8);
        auto bottom = area.removeFromBottom (30);
        area.removeFromBottom (10);
        reimportButton.setBounds (bottom.removeFromLeft (260));
        saveButton.setBounds (bottom.removeFromRight (88));
        bottom.removeFromRight (8);
        cancelButton.setBounds (bottom.removeFromRight (80));
        viewport.setBounds (area);
        layoutRows();
    }

private:
    class Row final : public juce::Component
    {
    public:
        Row (MicMetadataEditor& owner, size_t idx)
            : weight (ValueControl::Style::bar)
        {
            auto& mic = owner.mics[idx];
            colourButton.setTooltip (strings::tipMicColour);
            colourButton.setColour (juce::TextButton::buttonColourId,
                                    ! mic.colour.isTransparent() ? mic.colour : theme::micFallback[idx % 8]);
            colourButton.onClick = [this, &owner, idx]
            {
                auto& m = owner.mics[idx];
                size_t next = 0;
                for (size_t i = 0; i < 8; ++i)
                    if (theme::micFallback[i] == m.colour)
                        next = (i + 1) % 8;
                m.colour = theme::micFallback[next];
                colourButton.setColour (juce::TextButton::buttonColourId, m.colour);
                colourButton.repaint();
            };

            idLabel.setText (mic.id + (mic.channels == 2 ? " (2ch)" : " (1ch)"), juce::dontSendNotification);
            styleCaption (idLabel, theme::textSmall);

            nameEdit.setText (mic.name, false);
            nameEdit.setTooltip (strings::tipMicName);
            nameEdit.onTextChange = [this, &owner, idx] { owner.mics[idx].name = nameEdit.getText().trim(); };

            shortEdit.setText (mic.shortName, false);
            shortEdit.setInputRestrictions (4);
            shortEdit.setTooltip (strings::tipMicShort);
            shortEdit.onTextChange = [this, &owner, idx] { owner.mics[idx].shortName = shortEdit.getText().trim(); };

            kindBox.addItemList ({ "close", "overhead", "room", "other" }, 1);
            kindBox.setSelectedId (static_cast<int> (mic.kind) + 1, juce::dontSendNotification);
            kindBox.setTooltip (strings::tipMicKind);
            kindBox.onChange = [this, &owner, idx]
            {
                owner.mics[idx].kind = static_cast<library::MicKind> (juce::jlimit (0, 3, kindBox.getSelectedId() - 1));
            };

            FunctionSource::Spec wSpec;
            wSpec.name = strings::tipMicWeight;
            wSpec.range = { 0.0f, 1.0f, 0.01f };
            wSpec.defaultValue = mic.defaultWeight;
            wSpec.get = [&owner, idx] { return owner.mics[idx].defaultWeight; };
            wSpec.set = [&owner, idx] (float v) { owner.mics[idx].defaultWeight = v; };
            wSpec.toText = [] (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; };
            weight.setSource (std::make_unique<FunctionSource> (std::move (wSpec)));
            weight.setTooltip (strings::tipMicWeight);

            refButton.setButtonText (strings::ref);
            refButton.setClickingTogglesState (true);
            refButton.setToggleState (owner.referenceMic == mic.id, juce::dontSendNotification);
            refButton.setTooltip (strings::tipMicReference);
            refButton.onClick = [&owner, id = mic.id]
            {
                owner.referenceMic = id;
                owner.rebuild();
            };

            upButton.setButtonText ("^");
            upButton.setTooltip (strings::tipMicUp);
            upButton.setEnabled (idx > 0);
            upButton.onClick = [&owner, idx]
            {
                if (idx > 0)
                {
                    std::swap (owner.mics[idx - 1], owner.mics[idx]);
                    owner.rebuild();
                }
            };
            downButton.setButtonText ("v");
            downButton.setEnabled (idx + 1 < owner.mics.size());
            downButton.onClick = [&owner, idx]
            {
                if (idx + 1 < owner.mics.size())
                {
                    std::swap (owner.mics[idx], owner.mics[idx + 1]);
                    owner.rebuild();
                }
            };

            for (juce::Component* c :
                 std::initializer_list<juce::Component*> { &colourButton, &idLabel, &nameEdit, &shortEdit, &kindBox,
                                                           &weight, &refButton, &upButton, &downButton })
                addAndMakeVisible (c);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (0, 2);
            colourButton.setBounds (r.removeFromLeft (18).reduced (1, 3));
            r.removeFromLeft (4);
            idLabel.setBounds (r.removeFromLeft (106));
            r.removeFromLeft (4);
            downButton.setBounds (r.removeFromRight (22));
            r.removeFromRight (2);
            upButton.setBounds (r.removeFromRight (22));
            r.removeFromRight (4);
            refButton.setBounds (r.removeFromRight (36));
            r.removeFromRight (4);
            weight.setBounds (r.removeFromRight (72));
            r.removeFromRight (4);
            kindBox.setBounds (r.removeFromRight (88));
            r.removeFromRight (4);
            shortEdit.setBounds (r.removeFromRight (48));
            r.removeFromRight (4);
            nameEdit.setBounds (r);
        }

    private:
        juce::TextButton colourButton, refButton, upButton, downButton;
        juce::Label idLabel;
        juce::TextEditor nameEdit, shortEdit;
        juce::ComboBox kindBox;
        ValueControl weight;
    };

    void rebuild()
    {
        rows.clear();
        for (size_t i = 0; i < mics.size(); ++i)
        {
            auto row = std::make_unique<Row> (*this, i);
            rowsHost.addAndMakeVisible (*row);
            rows.push_back (std::move (row));
        }
        layoutRows();
    }

    void layoutRows()
    {
        const auto w = std::max (200, viewport.getWidth() - viewport.getScrollBarThickness() - 2);
        const auto h = static_cast<int> (rows.size()) * 32;
        rowsHost.setSize (w, std::max (h, viewport.getHeight()));
        for (size_t i = 0; i < rows.size(); ++i)
            rows[i]->setBounds (0, static_cast<int> (i) * 32, w, 30);
    }

    EditorContext& context;
    juce::String libraryId;
    std::vector<library::MicDefinition> mics;
    juce::String referenceMic;
    std::function<void()> onClose, onReimport;
    juce::Label header, subtitle;
    juce::Viewport viewport;
    juce::Component rowsHost;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton reimportButton { strings::editMicsReimport }, cancelButton { strings::close },
        saveButton { strings::saveMics };
};
} // namespace

SettingsPanel::SettingsPanel (EditorContext& c)
    : context (c)
{
    setTitle (strings::settingsTitle);
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    title.setText (strings::settingsTitle, juce::dontSendNotification);
    title.setFont (theme::font (theme::textLarge, true));
    for (auto* section : { &librariesTitle, &memoryTitle, &soundTitle, &displayTitle, &aboutTitle })
    {
        section->setFont (theme::font (theme::textBody, true));
        section->setColour (juce::Label::textColourId, theme::accent);
        addAndMakeVisible (*section);
    }
    librariesTitle.setText (strings::libraries, juce::dontSendNotification);
    memoryTitle.setText (strings::memory, juce::dontSendNotification);
    soundTitle.setText (strings::sound, juce::dontSendNotification);
    displayTitle.setText (strings::display, juce::dontSendNotification);
    aboutTitle.setText (strings::about, juce::dontSendNotification);
    styleCaption (memoryText, theme::textBody);
    styleCaption (memoryBreakdownText, theme::textSmall, juce::Justification::topLeft);
    styleCaption (aboutText, theme::textBody, juce::Justification::topLeft);
    styleCaption (voicesNote, theme::textSmall);
    voicesNote.setText (juce::String ("(") + strings::restartNote + ")", juce::dontSendNotification);
    aboutText.setText (juce::String (build::productName) + " " + build::versionFull + "\n" + strings::licences,
                       juce::dontSendNotification);
    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &title,           &memoryText,     &memoryBreakdownText, &aboutText,      &voicesNote,
             &libraryList,     &addButton,      &removeButton,        &closeButton,    &importButton,
             &addSoundsButton, &reimportButton, &convertButton,       &editMicsButton, &renameButton,
             &relocateButton,  &reportButton,   &stealFade,           &resetRrButton,  &tooltipsButton })
        addAndMakeVisible (comp);

    libraryList.setModel (this);
    libraryList.setRowHeight (36);
    libraryList.setTitle (strings::libraries);
    addButton.setTooltip (strings::tipLibAddExisting);
    importButton.setTooltip (strings::tipImport);
    addSoundsButton.setTooltip (strings::tipLibAddSounds);
    reimportButton.setTooltip (strings::tipLibReimport);
    convertButton.setTooltip (strings::tipLibConvert);
    editMicsButton.setTooltip (strings::tipLibEditMics);
    renameButton.setTooltip (strings::tipLibRename);
    relocateButton.setTooltip (strings::tipLibRelocate);
    reportButton.setTooltip (strings::tipLibReport);
    importButton.onClick = [this]
    {
        if (context.startImport != nullptr)
            context.startImport ({});
    };
    auto manage = [this] (EditorContext::LibraryAction action)
    {
        if (const auto* entry = selectedLibrary(); entry != nullptr && context.manageLibrary != nullptr)
            context.manageLibrary (entry->libraryId, action);
    };
    addSoundsButton.onClick = [manage] { manage (EditorContext::LibraryAction::addSounds); };
    reimportButton.onClick = [manage] { manage (EditorContext::LibraryAction::reimport); };
    convertButton.onClick = [manage] { manage (EditorContext::LibraryAction::convert); };
    editMicsButton.onClick = [this]
    {
        if (const auto* entry = selectedLibrary(); entry != nullptr && entry->online)
            openMicEditor (*entry);
    };
    renameButton.onClick = [this]
    {
        if (const auto* entry = selectedLibrary())
            dialogs::askForText (this, strings::libRenameTitle, {}, { strings::namePrompt }, { entry->name },
                                 [this, id = entry->libraryId] (const juce::StringArray& values)
                                 {
                                     if (const auto r = context.registry.rename (id, values[0]);
                                         r.failed() && context.showMessage)
                                         context.showMessage (r.getErrorMessage());
                                 });
    };
    relocateButton.onClick = [this]
    {
        const auto* entry = selectedLibrary();
        if (entry == nullptr)
            return;
        chooser = std::make_unique<juce::FileChooser> (strings::tipLibRelocate, juce::File (entry->sourceFolders[0]));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<SettingsPanel> (this),
                               id = entry->libraryId] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || ! fc.getResult().isDirectory())
                                      return;
                                  // The recordings moved: import them again from the new folder (the manifests follow).
                                  safe->context.registry.setSourceFolder (id, fc.getResult());
                                  if (safe->context.manageLibrary != nullptr)
                                      safe->context.manageLibrary (id, EditorContext::LibraryAction::reimport);
                              });
    };
    reportButton.onClick = [this]
    {
        if (const auto* entry = selectedLibrary())
        {
            const auto report = entry->root.getChildFile ("import-report.html");
            if (report.existsAsFile())
                report.startAsProcess();
            else if (context.showMessage != nullptr)
                context.showMessage (strings::libNoReport);
        }
    };
    addButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (strings::openLibrary);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<SettingsPanel> (this)] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || ! fc.getResult().isDirectory())
                                      return;
                                  if (const auto r = safe->context.registry.addOrUpdate (fc.getResult());
                                      r.failed() && safe->context.showMessage != nullptr)
                                      safe->context.showMessage (r.getErrorMessage());
                              });
    };
    removeButton.setTooltip (strings::tipLibRemove);
    removeButton.onClick = [this]
    {
        if (const auto* entry = selectedLibrary())
            removeLibrary (*entry);
    };
    closeButton.setTooltip (strings::tipCloseSettings);
    closeButton.onClick = [this]
    {
        if (onClose != nullptr)
            onClose();
    };

    auto& settings = context.settings;
    auto add = [this] (const juce::String& caption, juce::Component& comp)
    {
        rows.emplace_back (makeCaption (*this, caption, captions), &comp);
        addAndMakeVisible (comp);
    };

    voicesBox = std::make_unique<ChoiceBox> (
        strings::maxVoices, juce::StringArray { "32", "64", "128", "256", "512" },
        [&settings]
        {
            const auto v = settings.get().maxVoices;
            for (int i = 0; i < 5; ++i)
                if (voiceChoices[i] >= v)
                    return i;
            return 4;
        },
        [&settings] (int i)
        { settings.update ([i] (state::SettingsData& d) { d.maxVoices = voiceChoices[juce::jlimit (0, 4, i)]; }); });
    voicesBox->setTooltip (strings::tipMaxVoices);
    add (strings::maxVoices, *voicesBox);

    realtimeBox = std::make_unique<ChoiceBox> (
        strings::qualityRealtime, qualityNames(),
        [&settings] { return static_cast<int> (settings.get().realtimeQuality); },
        [&settings] (int i)
        {
            settings.update ([i] (state::SettingsData& d)
                             { d.realtimeQuality = static_cast<engine::InterpolationQuality> (i); });
        });
    realtimeBox->setTooltip (strings::tipQuality);
    add (strings::qualityRealtime, *realtimeBox);
    offlineBox = std::make_unique<ChoiceBox> (
        strings::qualityOffline, qualityNames(),
        [&settings] { return static_cast<int> (settings.get().offlineQuality); },
        [&settings] (int i)
        {
            settings.update ([i] (state::SettingsData& d)
                             { d.offlineQuality = static_cast<engine::InterpolationQuality> (i); });
        });
    offlineBox->setTooltip (strings::tipQuality);
    add (strings::qualityOffline, *offlineBox);

    FunctionSource::Spec fade;
    fade.name = strings::stealFade;
    fade.range = { 1.0f, 20.0f, 0.5f };
    fade.defaultValue = 5.0f;
    fade.get = [&settings] { return settings.get().stealFadeMs; };
    fade.set = [&settings] (float v) { settings.update ([v] (state::SettingsData& d) { d.stealFadeMs = v; }); };
    fade.toText = [] (float v) { return juce::String (v, 1) + " ms"; };
    stealFade.setSource (std::make_unique<FunctionSource> (std::move (fade)));
    stealFade.setTooltip (strings::tipStealFade);
    add (strings::stealFade, stealFade);

    panLawBox = std::make_unique<ChoiceBox> (
        strings::panLaw, juce::StringArray { "0 dB", "-3 dB", "-4.5 dB", "-6 dB" },
        [&settings] { return static_cast<int> (settings.get().panLaw); }, [&settings] (int i)
        { settings.update ([i] (state::SettingsData& d) { d.panLaw = static_cast<engine::PanLaw> (i); }); });
    panLawBox->setTooltip (strings::tipPanLaw);
    add (strings::panLaw, *panLawBox);

    resetRrButton.setTooltip (strings::tipResetRr);
    resetRrButton.onClick = [this]
    {
        const auto on = resetRrButton.getToggleState();
        context.settings.update ([on] (state::SettingsData& d) { d.resetRoundRobinOnPlay = on; });
    };

    noteNamesBox = std::make_unique<ChoiceBox> (
        strings::noteNames, juce::StringArray { "C3 = 60 (Logic)", "C4 = 60", "C5 = 60 (FL Studio)" },
        [&settings] { return static_cast<int> (settings.get().noteNames); }, [&settings] (int i)
        { settings.update ([i] (state::SettingsData& d) { d.noteNames = static_cast<state::NoteNames> (i); }); });
    noteNamesBox->setTooltip (strings::tipNoteNames);
    add (strings::noteNames, *noteNamesBox);

    scaleBox = std::make_unique<ChoiceBox> (
        strings::guiScale, juce::StringArray { "75 %", "100 %", "125 %", "150 %", "200 %" },
        [this]
        {
            const auto s = context.processor.getEditorScale();
            for (int i = 0; i < 5; ++i)
                if (juce::approximatelyEqual (scaleChoices[i], s))
                    return i;
            return 1;
        },
        [this] (int i)
        {
            const auto scale = scaleChoices[juce::jlimit (0, 4, i)];
            context.settings.update ([scale] (state::SettingsData& d) { d.guiScale = scale; });
            if (onScaleChanged != nullptr)
                onScaleChanged (scale);
        });
    scaleBox->setTooltip (strings::tipGuiScale);
    add (strings::guiScale, *scaleBox);

    tooltipsButton.setTooltip (strings::tipTooltips);
    tooltipsButton.onClick = [this]
    {
        const auto on = tooltipsButton.getToggleState();
        context.settings.update ([on] (state::SettingsData& d) { d.tooltips = on; });
    };

    // Memory settings (SPEC MEM-02, MEM-04, MEM-06).
    auto addMem = [this] (const juce::String& caption, juce::Component& comp)
    {
        memoryRows.emplace_back (makeCaption (*this, caption, captions), &comp);
        addAndMakeVisible (comp);
    };
    storageFormatBox = std::make_unique<ChoiceBox> (
        strings::storageFormat,
        juce::StringArray { strings::formatFloat32, strings::formatInt24, strings::formatInt16 },
        [&settings] { return static_cast<int> (settings.get().storageFormat); },
        [&settings] (int i)
        {
            settings.update ([i] (state::SettingsData& d)
                             { d.storageFormat = static_cast<engine::StorageFormat> (juce::jlimit (0, 2, i)); });
        });
    storageFormatBox->setTooltip (strings::tipStorageFormat);
    addMem (strings::storageFormat, *storageFormatBox);

    budgetBox = std::make_unique<ChoiceBox> (
        strings::memoryBudget,
        juce::StringArray { strings::budgetAuto, "1 GB", "2 GB", "4 GB", "8 GB", "16 GB", "32 GB" },
        [&settings]
        {
            const auto mb = settings.get().memoryBudgetMb;
            for (int i = 0; i < 7; ++i)
                if (budgetMbChoices[i] == mb)
                    return i;
            return 0;
        },
        [&settings] (int i)
        {
            settings.update ([i] (state::SettingsData& d)
                             { d.memoryBudgetMb = budgetMbChoices[juce::jlimit (0, 6, i)]; });
        });
    budgetBox->setTooltip (strings::tipMemoryBudget);
    addMem (strings::memoryBudget, *budgetBox);

    overBudgetBox = std::make_unique<ChoiceBox> (
        strings::overBudgetPolicy,
        juce::StringArray { strings::policyReduceRr, strings::policyCompact, strings::policyLoadAnyway },
        [&settings] { return static_cast<int> (settings.get().overBudgetPolicy); },
        [&settings] (int i)
        {
            settings.update ([i] (state::SettingsData& d)
                             { d.overBudgetPolicy = static_cast<engine::OverBudgetPolicy> (juce::jlimit (0, 2, i)); });
        });
    overBudgetBox->setTooltip (strings::tipOverBudgetPolicy);
    addMem (strings::overBudgetPolicy, *overBudgetBox);

    context.addListener (this);
    refresh();
}

SettingsPanel::~SettingsPanel()
{
    context.removeListener (this);
}

void SettingsPanel::refresh()
{
    const auto s = context.settings.get();
    entries = context.registry.getEntries();
    libraryList.updateContent();
    libraryList.repaint();
    for (auto* box : { storageFormatBox.get(), budgetBox.get(), overBudgetBox.get(), voicesBox.get(), realtimeBox.get(),
                       offlineBox.get(), panLawBox.get(), noteNamesBox.get(), scaleBox.get() })
        box->refresh();
    stealFade.refresh();
    resetRrButton.setToggleState (s.resetRoundRobinOnPlay, juce::dontSendNotification);
    tooltipsButton.setToggleState (s.tooltips, juce::dontSendNotification);

    const auto mem = context.kit.getMemoryBreakdown();
    auto fmtBytes = [] (size_t b) -> juce::String
    {
        const auto mb = static_cast<double> (b) / (1024.0 * 1024.0);
        return mb >= 1024.0 ? juce::String (mb / 1024.0, 2) + " GB" : juce::String (mb, 1) + " MB";
    };
    memoryText.setText (strings::memoryUsed + fmtBytes (mem.processUsedBytes) + " / " + fmtBytes (mem.budgetBytes) +
                            (mem.pagingWarning ? "  (!)" : ""),
                        juce::dontSendNotification);
    memoryText.setColour (juce::Label::textColourId, mem.pagingWarning ? theme::warning : theme::textSecondary);

    // MEM-04: breakdown per pad and per mic.
    juce::StringArray padParts, micParts;
    for (int p = 0; p < engine::numPads; ++p)
        if (mem.padBytes[static_cast<size_t> (p)] > 0)
            padParts.add (context.padName (p) + " " + fmtBytes (mem.padBytes[static_cast<size_t> (p)]));
    const auto slots = context.micSlots();
    for (int m = 0; m < 8; ++m)
        if (mem.micSlotBytes[static_cast<size_t> (m)] > 0)
            micParts.add (slots[static_cast<size_t> (m)].shortName + " " +
                          fmtBytes (mem.micSlotBytes[static_cast<size_t> (m)]));
    juce::String breakdown;
    if (! padParts.isEmpty())
        breakdown << "Pads: " << padParts.joinIntoString (", ") << "\n";
    if (! micParts.isEmpty())
        breakdown << "Mics: " << micParts.joinIntoString (", ");
    if (breakdown.isEmpty())
        breakdown = "No sounds loaded in this kit.";
    memoryBreakdownText.setText (breakdown, juce::dontSendNotification);
}

void SettingsPanel::visibilityChanged()
{
    if (isVisible())
    {
        refresh();
        grabKeyboardFocus();
    }
    else
    {
        micEditor.reset();
    }
}

void SettingsPanel::openMicEditor (const library::RegistryEntry& entry)
{
    library::LibraryDefinition definition;
    if (const auto r = library::manifest::readFile (entry.root.getChildFile ("library.json"), definition); r.failed())
    {
        if (context.showMessage != nullptr)
            context.showMessage (r.getErrorMessage());
        return;
    }
    const auto id = entry.libraryId;
    micEditor = std::make_unique<MicMetadataEditor> (
        context, entry, definition,
        [safe = juce::Component::SafePointer<SettingsPanel> (this)]
        {
            if (safe == nullptr)
                return;
            safe->micEditor.reset();
            safe->refresh();
        },
        [safe = juce::Component::SafePointer<SettingsPanel> (this), id]
        {
            if (safe == nullptr)
                return;
            safe->micEditor.reset();
            if (safe->onClose != nullptr)
                safe->onClose();
            if (safe->context.manageLibrary != nullptr)
                safe->context.manageLibrary (id, EditorContext::LibraryAction::editMics);
        });
    addAndMakeVisible (*micEditor);
    micEditor->toFront (true);
    resized();
}

int SettingsPanel::getNumRows()
{
    return static_cast<int> (entries.size());
}

void SettingsPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, static_cast<int> (entries.size())))
        return;
    const auto& e = entries[static_cast<size_t> (row)];
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.25f));
    g.setColour (e.online ? theme::textPrimary : theme::textSecondary);
    g.setFont (theme::font (theme::textBody, true));
    g.drawText (e.name + (e.online ? juce::String() : juce::String (" ") + strings::offline), 6, 2, width - 12,
                height / 2, juce::Justification::centredLeft, true);
    g.setColour (theme::textSecondary);
    g.setFont (theme::font (theme::textSmall));
    g.drawText (e.describe() + juce::String::fromUTF8 (" \xc2\xb7 ") + e.root.getFullPathName(), 6, height / 2,
                width - 12, height / 2 - 2, juce::Justification::centredLeft, true);
}

const library::RegistryEntry* SettingsPanel::selectedLibrary() const
{
    const auto row = libraryList.getSelectedRow();
    return juce::isPositiveAndBelow (row, static_cast<int> (entries.size())) ? &entries[static_cast<size_t> (row)]
                                                                             : nullptr;
}

void SettingsPanel::removeLibrary (const library::RegistryEntry& entry)
{
    // LIB-21: confirm, naming the pads that use it; the folder only after a second confirmation, never the recordings.
    juce::StringArray pads;
    for (int p = 0; p < 16; ++p)
        if (context.kit.getPadProperty (p, state::kitIds::libraryId).toString() == entry.libraryId)
            pads.add (context.padName (p));
    auto message = juce::String (strings::libRemovePrompt);
    if (! pads.isEmpty())
        message << "\n\n" << strings::libUsedBy << pads.joinIntoString (", ");
    dialogs::confirm (this, strings::libRemoveTitle, message, strings::remove,
                      [this, entry]
                      {
                          context.registry.remove (entry.libraryId);
                          // Never offer to delete a folder that is (or is inside, or contains) the recordings.
                          bool holdsSources = false;
                          for (const auto& source : entry.sourceFolders)
                          {
                              const juce::File s (source);
                              holdsSources = holdsSources || s == entry.root || s.isAChildOf (entry.root) ||
                                             entry.root.isAChildOf (s);
                          }
                          if (holdsSources || ! entry.root.isDirectory())
                              return;
                          dialogs::confirm (this, strings::libDeleteTitle, strings::libDeletePrompt, strings::libDelete,
                                            [root = entry.root] { root.deleteRecursively(); });
                      });
}

juce::Rectangle<int> SettingsPanel::panelBounds() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (getWidth() - 40, 680), std::min (getHeight() - 32, 608));
}

void SettingsPanel::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    const auto panel = panelBounds().toFloat();
    g.setColour (theme::bg1);
    g.fillRoundedRectangle (panel, theme::radius);
    g.setColour (theme::line);
    g.drawRoundedRectangle (panel, theme::radius, 1.0f);
}

void SettingsPanel::resized()
{
    auto area = panelBounds().reduced (16);
    auto top = area.removeFromTop (26);
    closeButton.setBounds (top.removeFromRight (80));
    title.setBounds (top);
    area.removeFromTop (8);

    auto columns = area;
    auto left = columns.removeFromLeft (columns.getWidth() / 2 - 8);
    columns.removeFromLeft (16);
    auto right = columns;

    librariesTitle.setBounds (left.removeFromTop (20));
    libraryList.setBounds (left.removeFromTop (116));
    left.removeFromTop (4);
    for (const auto& row : { std::array<juce::Component*, 3> { &importButton, &addButton, &addSoundsButton },
                             std::array<juce::Component*, 3> { &reimportButton, &convertButton, &relocateButton } })
    {
        auto buttons = left.removeFromTop (23);
        const auto w = buttons.getWidth() / 3;
        for (auto* b : row)
            b->setBounds (buttons.removeFromLeft (w).reduced (1, 0));
        left.removeFromTop (3);
    }
    for (const auto& row : { std::array<juce::Component*, 2> { &editMicsButton, &renameButton },
                             std::array<juce::Component*, 2> { &reportButton, &removeButton } })
    {
        auto buttons = left.removeFromTop (23);
        const auto w = buttons.getWidth() / 2;
        for (auto* b : row)
            b->setBounds (buttons.removeFromLeft (w).reduced (1, 0));
        left.removeFromTop (3);
    }
    left.removeFromTop (8);
    memoryTitle.setBounds (left.removeFromTop (20));
    memoryText.setBounds (left.removeFromTop (20));
    for (auto& [cap, comp] : memoryRows)
    {
        auto row = left.removeFromTop (25).reduced (0, 1);
        cap->setBounds (row.removeFromLeft (112));
        comp->setBounds (row);
        left.removeFromTop (2);
    }
    memoryBreakdownText.setBounds (left.removeFromTop (60));
    left.removeFromTop (6);
    aboutTitle.setBounds (left.removeFromTop (20));
    aboutText.setBounds (left);

    soundTitle.setBounds (right.removeFromTop (22));
    auto placeRow = [&right] (juce::Label* caption, juce::Component* comp)
    {
        auto row = right.removeFromTop (26).reduced (0, 1);
        caption->setBounds (row.removeFromLeft (120));
        comp->setBounds (row);
        right.removeFromTop (4);
    };
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (rows[i].second == noteNamesBox.get())
        {
            resetRrButton.setBounds (right.removeFromTop (24));
            right.removeFromTop (12);
            displayTitle.setBounds (right.removeFromTop (22));
        }
        placeRow (rows[i].first, rows[i].second);
        if (rows[i].second == voicesBox.get())
            voicesNote.setBounds (right.removeFromTop (14).withTrimmedLeft (120));
    }
    tooltipsButton.setBounds (right.removeFromTop (24));
    if (micEditor != nullptr)
        micEditor->setBounds (panelBounds());
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! panelBounds().contains (e.getPosition()))
    {
        if (micEditor != nullptr)
            micEditor.reset();
        else if (onClose != nullptr)
            onClose();
    }
}

bool SettingsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        if (micEditor != nullptr)
        {
            micEditor.reset();
            return true;
        }
        if (onClose != nullptr)
        {
            onClose();
            return true;
        }
    }
    return false;
}
} // namespace drumblend
