#include "gui/WizardPages.h"

#include "PluginProcessor.h"
#include "gui/Dialogs.h"
#include "gui/Theme.h"
#include "import/SourceScanner.h"
#include "library/ManifestJson.h"
#include "library/SafeNames.h"

namespace drumblend
{
namespace
{
void caption (juce::Label& label, const juce::String& text)
{
    label.setText (text, juce::dontSendNotification);
    styleCaption (label, theme::textBody);
}

juce::String percent (float value)
{
    return juce::String (juce::roundToInt (value * 100.0f)) + " %";
}

const importer::ImportResult& lastOf (const importer::ImportSession& s)
{
    return s.getLastResult();
}
} // namespace

// =====================================================================================================================
// 1. Source (GUI-57, GUI-58, GUI-60)
SourcePage::SourcePage (ImportWizard& w)
    : WizardPage (w)
{
    caption (intro, strings::sourceIntro);
    intro.setJustificationType (juce::Justification::topLeft);
    caption (nameCaption, strings::libraryNameLabel);
    caption (namingCaption, strings::namingLabel);
    folderLabel.setFont (theme::font (theme::textLarge, true));
    styleCaption (info, theme::textBody, juce::Justification::topLeft);
    info.setColour (juce::Label::textColourId, theme::textPrimary);
    chooseButton.setTooltip (strings::tipChooseSource);
    resumeButton.setTooltip (strings::tipResumeSession);
    profileButton.setTooltip (strings::tipLoadProfile);
    nameEditor.setTooltip (strings::libraryNameLabel);
    nameEditor.setTitle (strings::libraryNameLabel);
    namingBox.setTooltip (strings::tipNamingPreset);
    namingBox.setTitle (strings::namingLabel);
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &intro, &folderLabel, &nameCaption, &namingCaption, &info, &chooseButton, &resumeButton, &profileButton,
             &nameEditor, &namingBox })
        addAndMakeVisible (c);

    chooseButton.onClick = [this] { chooseFolder(); };
    resumeButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (strings::resumeSession, importer::defaultProfilesFolder(),
                                                       "*.dbsession");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<SourcePage> (this)] (const juce::FileChooser& fc)
                              {
                                  if (safe != nullptr && fc.getResult().existsAsFile())
                                      safe->wizard.resume (fc.getResult()); // replaces this page
                              });
    };
    profileButton.onClick = [this]
    {
        chooser =
            std::make_unique<juce::FileChooser> (strings::loadProfile, importer::defaultProfilesFolder(), "*.dbimport");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [safe = juce::Component::SafePointer<SourcePage> (this)] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || ! fc.getResult().existsAsFile())
                                      return;
                                  importer::ImportProfile profile;
                                  if (importer::loadProfile (fc.getResult(), profile).failed())
                                      return;
                                  auto& s = safe->session;
                                  const auto name = s.profile.libraryName;
                                  s.profile = profile;
                                  if (name.isNotEmpty())
                                      s.profile.libraryName = name;
                                  if (s.profile.pattern.isNotEmpty())
                                      s.setPattern (s.profile.pattern);
                                  safe->refresh();
                                  safe->wizard.updateButtons();
                              });
    };
    nameEditor.onTextChange = [this]
    {
        session.profile.libraryName = nameEditor.getText().trim();
        // A new library goes into Documents/.../Libraries/<name> unless the user chose another folder.
        if (! session.addToExisting && (session.libraryRoot == juce::File() ||
                                        session.libraryRoot.getParentDirectory() == importer::defaultLibrariesFolder()))
            session.libraryRoot = importer::defaultLibrariesFolder().getChildFile (juce::File::createLegalFileName (
                session.profile.libraryName.isNotEmpty() ? session.profile.libraryName : juce::String ("Library")));
        wizard.updateButtons();
    };
    namingBox.onChange = [this]
    {
        const auto index = namingBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (index, static_cast<int> (namingPatterns.size())))
        {
            session.setPattern (namingPatterns[static_cast<size_t> (index)]);
            session.suggestMics();
            wizard.updateButtons();
            refresh();
        }
    };
    refresh();
}

void SourcePage::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> (strings::chooseSource, session.sourceFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<SourcePage> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult().isDirectory())
                                  safe->useFolder (fc.getResult());
                          });
}

void SourcePage::useFolder (const juce::File& folder)
{
    session.sourceFolder = folder;
    if (session.profile.libraryName.isEmpty())
        session.profile.libraryName = folder.getFileName();
    if (! session.addToExisting)
        session.libraryRoot = importer::defaultLibrariesFolder().getChildFile (
            juce::File::createLegalFileName (session.profile.libraryName));
    const auto detect = ! session.addToExisting;
    auto& w = wizard;
    wizard.run (
        strings::checking,
        [detect] (importer::ImportSession& s, std::atomic<bool>& stop)
        {
            s.scan (detect, &stop);
            if (! detect && s.countMapped() == 0 && ! s.getProposals().empty())
                s.setPattern (s.getProposals().front().pattern); // new recordings, other naming: the mics stay
        },
        [&w, detect]
        {
            // GUI-60: when the naming was recognised, check everything at once so the quick path can be offered.
            if (detect && w.getSession().getConfidence() >= 0.9f)
            {
                auto progress = w.progressCallback();
                w.run (
                    strings::checking, [progress] (importer::ImportSession& s, std::atomic<bool>& stop)
                    { s.analyse (progress, &stop); }, nullptr);
            }
        });
}

void SourcePage::refresh()
{
    folderLabel.setText (session.sourceFolder != juce::File() ? session.sourceFolder.getFullPathName()
                                                              : juce::String (strings::chooseSource),
                         juce::dontSendNotification);
    if (! nameEditor.hasKeyboardFocus (true))
        nameEditor.setText (session.profile.libraryName, false);
    nameEditor.setEnabled (! session.addToExisting);

    namingBox.clear (juce::dontSendNotification);
    namingPatterns.clear();
    for (const auto& p : session.getProposals())
    {
        namingPatterns.push_back (p.pattern);
        namingBox.addItem (strings::detected + p.pattern + "  (" + strings::confidence + " " + percent (p.confidence) +
                               ")",
                           static_cast<int> (namingPatterns.size()));
    }
    if (! namingPatterns.empty())
        namingBox.addSeparator();
    for (const auto& preset : importer::namingPresets())
    {
        namingPatterns.push_back (preset.pattern);
        namingBox.addItem (preset.name + "   " + preset.pattern, static_cast<int> (namingPatterns.size()));
    }
    for (size_t i = 0; i < namingPatterns.size(); ++i)
        if (namingPatterns[i] == session.profile.pattern)
        {
            namingBox.setSelectedId (static_cast<int> (i) + 1, juce::dontSendNotification);
            break;
        }

    juce::String text;
    if (! session.getFiles().empty())
    {
        text << juce::String (static_cast<int> (session.getFiles().size())) << strings::filesFound;
        if (! session.getUnsupported().empty())
        {
            text << ", " << juce::String (static_cast<int> (session.getUnsupported().size()))
                 << strings::filesUnsupported << ":";
            for (size_t i = 0; i < std::min<size_t> (3, session.getUnsupported().size()); ++i)
                text << "\n  " << session.getUnsupported()[i].relativePath << " - "
                     << session.getUnsupported()[i].header.error;
        }
        text << "\n"
             << strings::patternLabel << ": " << session.profile.pattern << "   (" << session.countMapped() << " / "
             << juce::String (static_cast<int> (session.getFiles().size())) << ")";
    }
    info.setText (text, juce::dontSendNotification);
}

bool SourcePage::canContinue (juce::String& why)
{
    if (session.getFiles().empty())
    {
        why = strings::tipChooseSource;
        return false;
    }
    return true;
}

juce::String SourcePage::summary() const
{
    if (session.getFiles().empty())
        return strings::sourceIntro;
    juce::String text = juce::String (static_cast<int> (session.getFiles().size())) + strings::filesFound;
    if (session.getConfidence() > 0.0f)
        text << juce::String::fromUTF8 (" \xc2\xb7 ") << strings::detected << percent (session.getConfidence());
    if (session.hasResult() && lastOf (session).blockingIssues > 0)
        text << juce::String::fromUTF8 (" \xc2\xb7 ") << juce::String (lastOf (session).blockingIssues)
             << strings::blockingIssues;
    return text;
}

void SourcePage::resized()
{
    auto area = getLocalBounds();
    intro.setBounds (area.removeFromTop (44));
    auto row = area.removeFromTop (30);
    chooseButton.setBounds (row.removeFromLeft (150));
    row.removeFromLeft (8);
    resumeButton.setBounds (row.removeFromRight (150));
    row.removeFromRight (8);
    profileButton.setBounds (row.removeFromRight (150));
    area.removeFromTop (8);
    folderLabel.setBounds (area.removeFromTop (26));
    area.removeFromTop (8);
    auto name = area.removeFromTop (26);
    nameCaption.setBounds (name.removeFromLeft (120));
    nameEditor.setBounds (name.removeFromLeft (320));
    area.removeFromTop (8);
    auto naming = area.removeFromTop (26);
    namingCaption.setBounds (naming.removeFromLeft (120));
    namingBox.setBounds (naming);
    area.removeFromTop (12);
    info.setBounds (area);
}

// =====================================================================================================================
// 2. Map (GUI-51)
MapPage::MapPage (ImportWizard& w)
    : WizardPage (w)
{
    caption (patternCaption, strings::patternLabel);
    styleCaption (patternError, theme::textBody);
    patternError.setColour (juce::Label::textColourId, theme::error);
    styleCaption (countLabel, theme::textBody);
    patternEditor.setText (session.profile.pattern, false);
    patternEditor.setTooltip (strings::tipPattern);
    patternEditor.setTitle (strings::patternLabel);
    patternEditor.setFont (
        juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 14.0f, juce::Font::plain)));
    patternEditor.onTextChange = [this]
    {
        const auto text = patternEditor.getText().trim();
        regexButton.setToggleState (text.startsWithIgnoreCase ("re:"), juce::dontSendNotification);
        const auto r = session.setPattern (text);
        patternError.setText (r.failed() ? r.getErrorMessage() : juce::String(), juce::dontSendNotification);
        refresh();
        wizard.updateButtons();
    };
    regexButton.setToggleState (session.profile.pattern.trim().startsWithIgnoreCase ("re:"),
                                juce::dontSendNotification);
    regexButton.setTooltip (strings::tipRegexMode);
    regexButton.onClick = [this]
    {
        auto text = patternEditor.getText().trim();
        if (regexButton.getToggleState())
        {
            if (! text.startsWithIgnoreCase ("re:"))
                text = "re:" + text;
        }
        else if (text.startsWithIgnoreCase ("re:"))
        {
            text = text.substring (3);
        }
        patternEditor.setText (text, true);
    };
    for (const auto* token : { "{sound}", "{mic}", "{layer}", "{rr}", "{category}", "{ignore}", "*" })
    {
        auto b = std::make_unique<juce::TextButton> (token);
        b->setTooltip (strings::tipToken);
        b->onClick = [this, t = juce::String (token)]
        {
            patternEditor.insertTextAtCaret (t);
            patternEditor.grabKeyboardFocus();
        };
        addAndMakeVisible (*b);
        tokenButtons.push_back (std::move (b));
    }
    assignButton.setTooltip (strings::tipAssign);
    clearButton.setTooltip (strings::tipClearAssignment);
    assignButton.onClick = [this] { assignSelected(); };
    clearButton.onClick = [this]
    {
        session.unassign (selectedStems());
        refresh();
        wizard.updateButtons();
    };

    auto& header = table.getHeader();
    header.addColumn (strings::columnFile, 1, 340, 100, 900);
    header.addColumn (strings::columnSound, 2, 140, 60, 400);
    header.addColumn (strings::columnMic, 3, 90, 40, 300);
    header.addColumn (strings::columnLayer, 4, 70, 40, 300);
    header.addColumn (strings::columnTake, 5, 60, 40, 300);
    header.addColumn (strings::columnCategory, 6, 90, 40, 300);
    table.setModel (this);
    table.setRowHeight (20);
    table.setMultipleSelectionEnabled (true);
    table.setTitle (strings::stepMap);
    for (juce::Component* c :
         std::initializer_list<juce::Component*> { &patternCaption, &patternError, &countLabel, &patternEditor,
                                                   &regexButton, &assignButton, &clearButton, &table })
        addAndMakeVisible (c);
    refresh();
}

void MapPage::refresh()
{
    rows = session.mapping();
    mappedCount = 0;
    for (const auto& r : rows)
        mappedCount += r.parsed.has_value() ? 1 : 0;
    countLabel.setText (juce::String (mappedCount) + " / " + juce::String (static_cast<int> (rows.size())) +
                            strings::mapped,
                        juce::dontSendNotification);
    table.updateContent();
    table.repaint();
}

juce::StringArray MapPage::selectedStems() const
{
    juce::StringArray stems;
    const auto selection = table.getSelectedRows();
    for (int i = 0; i < selection.size(); ++i)
        if (const auto row = selection[i]; juce::isPositiveAndBelow (row, static_cast<int> (rows.size())))
            stems.add (session.getFiles()[static_cast<size_t> (rows[static_cast<size_t> (row)].file)].relativeStem);
    return stems;
}

void MapPage::assignSelected()
{
    const auto stems = selectedStems();
    if (stems.isEmpty())
        return;
    dialogs::askForText (this, strings::assignTitle, strings::tipAssign,
                         { strings::columnSound, strings::columnMic, strings::columnLayer, strings::columnTake,
                           strings::columnCategory },
                         {},
                         [safe = juce::Component::SafePointer<MapPage> (this), stems] (const juce::StringArray& v)
                         {
                             if (safe == nullptr)
                                 return;
                             safe->session.assign (stems, { v[0], v[1], v[2], v[3], v[4] });
                             safe->refresh();
                             safe->wizard.updateButtons();
                         });
}

bool MapPage::canContinue (juce::String& why)
{
    if (mappedCount == 0)
    {
        why = strings::tipPattern;
        return false;
    }
    return true;
}

juce::String MapPage::summary() const
{
    const auto unread = static_cast<int> (rows.size()) - mappedCount;
    return juce::String (mappedCount) + " / " + juce::String (static_cast<int> (rows.size())) + strings::mapped +
           (unread > 0 ? juce::String::fromUTF8 (" \xc2\xb7 ") + juce::String (unread) + " " + strings::notMapped
                       : juce::String());
}

int MapPage::getNumRows()
{
    return static_cast<int> (rows.size());
}

void MapPage::paintRowBackground (juce::Graphics& g, int row, int, int, bool selected)
{
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.25f));
    else if (juce::isPositiveAndBelow (row, static_cast<int> (rows.size())) &&
             ! rows[static_cast<size_t> (row)].parsed.has_value())
        g.fillAll (theme::error.withAlpha (0.12f)); // GUI-51: files the pattern cannot read
}

void MapPage::paintCell (juce::Graphics& g, int row, int column, int width, int height, bool)
{
    if (! juce::isPositiveAndBelow (row, static_cast<int> (rows.size())))
        return;
    const auto& r = rows[static_cast<size_t> (row)];
    juce::String text;
    if (column == 1)
        text = session.getFiles()[static_cast<size_t> (r.file)].relativePath;
    else if (! r.parsed.has_value())
        text = column == 2 ? juce::String (strings::notMapped) : juce::String();
    else
        switch (column)
        {
            case 2:
                text = r.parsed->sound;
                break;
            case 3:
                text = r.parsed->mic;
                break;
            case 4:
                text = r.parsed->layer;
                break;
            case 5:
                text = r.parsed->rr;
                break;
            default:
                text = r.parsed->category;
                break;
        }
    g.setColour (r.assigned && column > 1 ? theme::accent : (r.parsed.has_value() ? theme::textPrimary : theme::error));
    g.setFont (theme::font (theme::textSmall));
    g.drawText (text, 4, 0, width - 6, height, juce::Justification::centredLeft, true);
}

void MapPage::resized()
{
    auto area = getLocalBounds();
    auto row = area.removeFromTop (28);
    patternCaption.setBounds (row.removeFromLeft (70));
    regexButton.setBounds (row.removeFromRight (74));
    row.removeFromRight (6);
    patternEditor.setBounds (row);
    area.removeFromTop (6);
    auto tokens = area.removeFromTop (24);
    for (auto& b : tokenButtons)
    {
        b->setBounds (tokens.removeFromLeft (84).reduced (2, 0));
    }
    clearButton.setBounds (tokens.removeFromRight (140));
    tokens.removeFromRight (6);
    assignButton.setBounds (tokens.removeFromRight (140));
    area.removeFromTop (4);
    auto status = area.removeFromTop (20);
    countLabel.setBounds (status.removeFromLeft (260));
    patternError.setBounds (status);
    area.removeFromTop (4);
    table.setBounds (area);
}

// =====================================================================================================================
// 3. Mics (GUI-52, MIC-01..10)
namespace
{
class TokenRow final : public juce::Component, public juce::DragAndDropTarget
{
public:
    TokenRow (const juce::String& t, int count, const importer::MicSetup& setup,
              const std::vector<library::MicDefinition>& mappedMics, std::function<void (int)> onChoice,
              std::function<void (const juce::String&, const juce::String&)> onPair)
        : token (t)
        , onPairDrop (std::move (onPair))
    {
        label.setText (t + "   " + juce::String (count) + " files", juce::dontSendNotification);
        styleCaption (label, theme::textBody);
        label.setColour (juce::Label::textColourId, theme::textPrimary);
        label.setInterceptsMouseClicks (false, false);
        box.setTooltip (strings::tipTokenTarget);
        box.setTitle (t);
        int selected = 0;
        for (size_t i = 0; i < setup.mics.size(); ++i)
        {
            const auto& mic = setup.mics[i];
            if (! mic.include)
                continue;
            const auto base = static_cast<int> (i) * 3 + 1;
            box.addItem (mic.id, base);
            box.addItem (mic.id + " (L)", base + 1);
            box.addItem (mic.id + " (R)", base + 2);
            if (mic.tokens.contains (t, true))
                selected = base;
            if (mic.leftToken.equalsIgnoreCase (t))
                selected = base + 1;
            if (mic.rightToken.equalsIgnoreCase (t))
                selected = base + 2;
        }
        // MIC-09: allow mapping any token onto a mic ID of the selected existing library.
        bool addedLibraryHeader = false;
        for (size_t i = 0; i < mappedMics.size(); ++i)
        {
            if (setup.find (mappedMics[i].id) != nullptr)
                continue;
            if (! addedLibraryHeader)
            {
                box.addSeparator();
                addedLibraryHeader = true;
            }
            box.addItem ("-> " + mappedMics[i].id + " (" + mappedMics[i].name + ")", 2000 + static_cast<int> (i));
        }
        box.addSeparator();
        box.addItem (strings::newMic, 1000);
        box.addItem (strings::excluded, 1001);
        for (const auto& mic : setup.mics)
            if (! mic.include && mic.tokens.contains (t, true))
                selected = 1001;
        box.setSelectedId (selected, juce::dontSendNotification);
        box.onChange = [this, onChoice] { onChoice (box.getSelectedId()); };
        addAndMakeVisible (label);
        addAndMakeVisible (box);
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (e.getDistanceFromDragStart() < 4)
            return;
        if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
            container->startDragging ("mic-token:" + token, this);
    }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        const auto s = details.description.toString();
        return s.startsWith ("mic-token:") && ! s.substring (10).equalsIgnoreCase (token);
    }
    void itemDragEnter (const SourceDetails&) override
    {
        dropHighlight = true;
        repaint();
    }
    void itemDragExit (const SourceDetails&) override
    {
        dropHighlight = false;
        repaint();
    }
    void itemDropped (const SourceDetails& details) override
    {
        dropHighlight = false;
        repaint();
        const auto other = details.description.toString().substring (10);
        if (onPairDrop != nullptr && other.isNotEmpty() && ! other.equalsIgnoreCase (token))
            onPairDrop (other, token); // GUI-52 / MIC-04: drop token onto token -> stereo pair
    }

    void paint (juce::Graphics& g) override
    {
        if (dropHighlight)
        {
            g.setColour (theme::accent.withAlpha (0.2f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 2);
        box.setBounds (r.removeFromRight (150));
        label.setBounds (r);
    }
    const juce::String token;

private:
    std::function<void (const juce::String&, const juce::String&)> onPairDrop;
    bool dropHighlight = false;
    juce::Label label;
    juce::ComboBox box;
};

class MicRow final : public juce::Component, public juce::DragAndDropTarget
{
public:
    MicRow (importer::ImportSession& s, size_t i, int numChannels, std::function<void()> changed,
            std::function<void (const juce::String&, int)> onTokenDrop)
        : session (s)
        , index (i)
        , channels (numChannels)
        , onChanged (std::move (changed))
        , onDropAlias (std::move (onTokenDrop))
        , weight (ValueControl::Style::bar)
    {
        auto& mic = this->mic();
        include.setToggleState (mic.include, juce::dontSendNotification);
        include.setTooltip (strings::tipMicInclude);
        include.setTitle (strings::tipMicInclude);
        include.onClick = [this]
        {
            this->mic().include = include.getToggleState();
            onChanged();
        };
        colourButton.setColour (juce::TextButton::buttonColourId,
                                mic.colour.isTransparent() ? theme::micFallback[index % 8] : mic.colour);
        colourButton.setTooltip (strings::tipMicColour);
        colourButton.setTitle (strings::tipMicColour);
        colourButton.onClick = [this]
        {
            // Cycle through the fallback mic colours (§14.2).
            auto& m = this->mic();
            int next = 0;
            for (int c = 0; c < 8; ++c)
                if (theme::micFallback[c] == m.colour)
                    next = (c + 1) % 8;
            m.colour = theme::micFallback[next];
            colourButton.setColour (juce::TextButton::buttonColourId, m.colour);
        };
        for (const auto& [editor, text, tip] : { std::tuple { &idEditor, mic.id, strings::tipMicId },
                                                 std::tuple { &nameEditor, mic.name, strings::tipMicName },
                                                 std::tuple { &shortEditor, mic.shortName, strings::tipMicShort } })
        {
            editor->setText (text, false);
            editor->setTooltip (tip);
            editor->setTitle (tip);
            addAndMakeVisible (*editor);
        }
        idEditor.onTextChange = [this]
        {
            this->mic().id = library::makeSafeId (idEditor.getText()).toLowerCase();
            onChanged();
        };
        nameEditor.onTextChange = [this] { this->mic().name = nameEditor.getText().trim(); };
        shortEditor.onTextChange = [this] { this->mic().shortName = shortEditor.getText().trim().substring (0, 4); };
        kindBox.addItemList ({ "close", "overhead", "room", "other" }, 1);
        kindBox.setSelectedId (static_cast<int> (mic.kind) + 1, juce::dontSendNotification);
        kindBox.setTooltip (strings::tipMicKind);
        kindBox.setTitle (strings::tipMicKind);
        kindBox.onChange = [this] { this->mic().kind = static_cast<library::MicKind> (kindBox.getSelectedId() - 1); };
        FunctionSource::Spec spec;
        spec.name = strings::tipMicWeight;
        spec.range = { 0.0f, 100.0f, 1.0f };
        spec.get = [this] { return this->mic().defaultWeight * 100.0f; };
        spec.set = [this] (float v) { this->mic().defaultWeight = v / 100.0f; };
        spec.toText = [] (float v) { return juce::String (juce::roundToInt (v)) + " %"; };
        weight.setSource (std::make_unique<FunctionSource> (std::move (spec)));
        weight.setTooltip (strings::tipMicWeight);
        referenceButton.setButtonText ("ref");
        referenceButton.setClickingTogglesState (true);
        referenceButton.setToggleState (session.profile.micSetup.referenceMic == mic.id, juce::dontSendNotification);
        referenceButton.setTooltip (strings::tipMicReference);
        referenceButton.onClick = [this]
        {
            session.profile.micSetup.referenceMic =
                referenceButton.getToggleState() ? this->mic().id : juce::String ("auto");
            onChanged();
        };
        upButton.setTooltip (strings::tipMicUp);
        upButton.setEnabled (index > 0);
        upButton.onClick = [this]
        {
            auto& mics = session.profile.micSetup.mics;
            std::swap (mics[index], mics[index - 1]); // MIC-07: the order of mixer and blend
            onChanged();
        };
        for (juce::Component* c : std::initializer_list<juce::Component*> { &include, &colourButton, &kindBox, &weight,
                                                                            &referenceButton, &upButton })
            addAndMakeVisible (c);
    }

    importer::MicConfig& mic() { return session.profile.micSetup.mics[index]; }

    bool isInterestedInDragSource (const SourceDetails& details) override
    {
        return details.description.toString().startsWith ("mic-token:");
    }
    void itemDragEnter (const SourceDetails&) override
    {
        dropHighlight = true;
        repaint();
    }
    void itemDragExit (const SourceDetails&) override
    {
        dropHighlight = false;
        repaint();
    }
    void itemDropped (const SourceDetails& details) override
    {
        dropHighlight = false;
        repaint();
        const auto token = details.description.toString().substring (10);
        if (onDropAlias != nullptr && token.isNotEmpty())
            onDropAlias (token, static_cast<int> (index) * 3 + 1); // GUI-52 / MIC-03: drop token -> alias
    }

    void paint (juce::Graphics& g) override
    {
        if (dropHighlight)
        {
            g.setColour (theme::accent.withAlpha (0.18f));
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
        }
        g.setColour (theme::textSecondary);
        g.setFont (theme::font (theme::textSmall));
        auto tokens = mic().tokens.joinIntoString (", ");
        if (mic().isSplitStereo())
            tokens << (tokens.isNotEmpty() ? ", " : "") << mic().leftToken << " + " << mic().rightToken
                   << " (stereo pair)";
        else
            tokens << (tokens.isNotEmpty() ? "  " : "") << (channels > 1 ? "(stereo)" : "(mono)");
        g.drawText (tokens, getLocalBounds().removeFromBottom (14).withTrimmedLeft (54),
                    juce::Justification::centredLeft, true);
    }

    void resized() override
    {
        auto r = getLocalBounds().withTrimmedBottom (14).reduced (0, 2);
        include.setBounds (r.removeFromLeft (26));
        colourButton.setBounds (r.removeFromLeft (24));
        r.removeFromLeft (4);
        idEditor.setBounds (r.removeFromLeft (80));
        r.removeFromLeft (4);
        nameEditor.setBounds (r.removeFromLeft (120));
        r.removeFromLeft (4);
        shortEditor.setBounds (r.removeFromLeft (50));
        r.removeFromLeft (4);
        kindBox.setBounds (r.removeFromLeft (96));
        r.removeFromLeft (4);
        upButton.setBounds (r.removeFromRight (30));
        r.removeFromRight (4);
        referenceButton.setBounds (r.removeFromRight (44));
        r.removeFromRight (4);
        weight.setBounds (r);
    }

private:
    importer::ImportSession& session;
    const size_t index;
    int channels = 1;
    bool dropHighlight = false;
    std::function<void()> onChanged;
    std::function<void (const juce::String&, int)> onDropAlias;
    juce::ToggleButton include;
    juce::TextButton colourButton, referenceButton, upButton { "^" };
    juce::TextEditor idEditor, nameEditor, shortEditor;
    juce::ComboBox kindBox;
    ValueControl weight;
};
} // namespace

MicsPage::MicsPage (ImportWizard& w)
    : WizardPage (w)
{
    caption (tokensTitle, strings::tokensTitle);
    caption (micsTitle, strings::micsTitle);
    caption (referenceLabel, {});
    caption (existingCaption, strings::mapToExisting);
    existingBox.setTooltip (strings::tipMapToExisting);
    existingBox.setTitle (strings::mapToExisting);
    suggestButton.setTooltip (strings::tipResuggestMics);
    existingBox.addItem (strings::none, 1);
    libraries = wizard.getContext().registry.getEntries();
    for (size_t i = 0; i < libraries.size(); ++i)
        existingBox.addItem (libraries[i].name, static_cast<int> (i) + 2);
    existingBox.setSelectedId (1, juce::dontSendNotification);
    existingBox.onChange = [this] { mapToLibrary (existingBox.getSelectedId() - 2); };
    suggestButton.onClick = [this]
    {
        session.suggestMics();
        rebuild();
    };
    tokenView.setViewedComponent (&tokenHolder, false);
    micView.setViewedComponent (&micHolder, false);
    for (juce::Component* c :
         std::initializer_list<juce::Component*> { &tokensTitle, &micsTitle, &referenceLabel, &existingCaption,
                                                   &existingBox, &suggestButton, &tokenView, &micView })
        addAndMakeVisible (c);
    if (session.profile.micSetup.mics.empty())
        session.suggestMics();
    rebuild();
}

int MicsPage::channelsForMic (const importer::MicConfig& mic) const
{
    if (mic.isSplitStereo())
        return 2;
    const auto& files = session.getFiles();
    for (const auto& mapped : session.mapping())
        if (mapped.parsed.has_value() && mic.tokens.contains (mapped.parsed->mic, true))
            if (const auto ch = files[static_cast<size_t> (mapped.file)].header.channels; ch > 0)
                return ch;
    return 1;
}

void MicsPage::rebuild()
{
    tokenRows.clear();
    micRows.clear();
    for (const auto& candidate : session.micCandidates())
    {
        auto row = std::make_unique<TokenRow> (
            candidate.token, candidate.fileCount, session.profile.micSetup, mappedLibraryMics,
            [this, t = candidate.token] (int choice) { setTarget (t, choice); },
            [this] (const juce::String& l, const juce::String& r) { pairTokens (l, r); });
        tokenHolder.addAndMakeVisible (*row);
        tokenRows.push_back (std::move (row));
    }
    for (size_t i = 0; i < session.profile.micSetup.mics.size(); ++i)
        if (session.profile.micSetup.mics[i].include)
        {
            auto row = std::make_unique<MicRow> (
                session, i, channelsForMic (session.profile.micSetup.mics[i]),
                [this]
                {
                    juce::MessageManager::callAsync (
                        [safe = juce::Component::SafePointer<MicsPage> (this)]
                        {
                            if (safe != nullptr)
                                safe->rebuild();
                        });
                },
                [this] (const juce::String& t, int choice) { setTarget (t, choice); });
            micHolder.addAndMakeVisible (*row);
            micRows.push_back (std::move (row));
        }
    referenceLabel.setText (session.profile.micSetup.referenceMic == "auto"
                                ? juce::String (strings::referenceAuto)
                                : "Reference: " + session.profile.micSetup.referenceMic,
                            juce::dontSendNotification);
    resized();
    wizard.updateButtons();
}

void MicsPage::pairTokens (const juce::String& leftToken, const juce::String& rightToken)
{
    auto& mics = session.profile.micSetup.mics;
    for (auto& m : mics)
    {
        m.tokens.removeString (leftToken, true);
        m.tokens.removeString (rightToken, true);
        if (m.leftToken.equalsIgnoreCase (leftToken) || m.leftToken.equalsIgnoreCase (rightToken))
            m.leftToken = {};
        if (m.rightToken.equalsIgnoreCase (leftToken) || m.rightToken.equalsIgnoreCase (rightToken))
            m.rightToken = {};
    }
    juce::StringArray taken;
    for (const auto& m : mics)
        taken.add (m.id);
    importer::MicConfig pair;
    pair.id = library::makeUnique (library::makeSafeId (leftToken).toLowerCase(), taken);
    pair.name = leftToken + " / " + rightToken;
    pair.shortName = pair.id.substring (0, 3).toUpperCase();
    pair.colour = theme::micFallback[mics.size() % 8];
    pair.leftToken = leftToken;
    pair.rightToken = rightToken;
    pair.include = true;
    mics.push_back (pair);
    mics.erase (std::remove_if (mics.begin(), mics.end(), [] (const importer::MicConfig& m)
                                { return m.tokens.isEmpty() && m.leftToken.isEmpty() && m.rightToken.isEmpty(); }),
                mics.end());
    rebuild();
}

void MicsPage::setTarget (const juce::String& token, int choice)
{
    auto& mics = session.profile.micSetup.mics;
    // Take the token away from every mic first.
    for (auto& m : mics)
    {
        m.tokens.removeString (token, true);
        if (m.leftToken.equalsIgnoreCase (token))
            m.leftToken = {};
        if (m.rightToken.equalsIgnoreCase (token))
            m.rightToken = {};
    }
    if (choice >= 2000 && choice - 2000 < static_cast<int> (mappedLibraryMics.size()))
    {
        // MIC-09: map this token onto a mic from the selected existing library.
        const auto& target = mappedLibraryMics[static_cast<size_t> (choice - 2000)];
        importer::MicConfig mic;
        mic.id = target.id;
        mic.name = target.name;
        mic.shortName = target.shortName;
        mic.colour = target.colour;
        mic.kind = target.kind;
        mic.defaultWeight = target.defaultWeight;
        mic.tokens.add (token);
        mic.include = true;
        mics.push_back (mic);
    }
    else if (choice == 1000 || choice == 1001)
    {
        importer::MicConfig mic;
        juce::StringArray taken;
        for (const auto& m : mics)
            taken.add (m.id);
        mic.id = library::makeUnique (library::makeSafeId (token).toLowerCase(), taken);
        mic.name = token;
        mic.shortName = token.substring (0, 3).toUpperCase();
        mic.colour = theme::micFallback[mics.size() % 8];
        mic.tokens.add (token);
        mic.include = choice == 1000;
        mics.push_back (mic);
    }
    else if (choice > 0)
    {
        const auto index = static_cast<size_t> ((choice - 1) / 3);
        const auto role = (choice - 1) % 3;
        if (index < mics.size())
        {
            if (role == 0)
                mics[index].tokens.add (token); // an alias (MIC-03)
            else if (role == 1)
                mics[index].leftToken = token; // stereo from two files (MIC-04)
            else
                mics[index].rightToken = token;
        }
    }
    // Mics without any file name left go away.
    mics.erase (std::remove_if (mics.begin(), mics.end(), [] (const importer::MicConfig& m)
                                { return m.tokens.isEmpty() && m.leftToken.isEmpty() && m.rightToken.isEmpty(); }),
                mics.end());
    juce::MessageManager::callAsync (
        [safe = juce::Component::SafePointer<MicsPage> (this)]
        {
            if (safe != nullptr)
                safe->rebuild();
        });
}

void MicsPage::mapToLibrary (int index)
{
    // MIC-09: take the IDs (and names, colours, kinds) of the same mics in an existing library, and expose the rest
    // in the token dropdowns so unmatched tokens can be mapped onto them manually too.
    mappedLibraryMics.clear();
    if (! juce::isPositiveAndBelow (index, static_cast<int> (libraries.size())))
    {
        rebuild();
        return;
    }
    library::LibraryDefinition existing;
    if (library::manifest::readFile (libraries[static_cast<size_t> (index)].root.getChildFile ("library.json"),
                                     existing)
            .failed())
        return;
    mappedLibraryMics = existing.mics;
    for (auto& mic : session.profile.micSetup.mics)
        for (const auto& old : existing.mics)
        {
            bool same = old.id.equalsIgnoreCase (mic.id) || old.name.equalsIgnoreCase (mic.name);
            for (const auto& token : mic.tokens)
                same = same || old.aliases.contains (token, true);
            if (same)
            {
                mic.id = old.id;
                mic.name = old.name;
                mic.shortName = old.shortName;
                mic.colour = old.colour;
                mic.kind = old.kind;
                break;
            }
        }
    rebuild();
}

void MicsPage::refresh()
{
    rebuild();
}

bool MicsPage::canContinue (juce::String& why)
{
    const auto r = session.profile.micSetup.validate();
    why = r.getErrorMessage();
    return r.wasOk();
}

juce::String MicsPage::summary() const
{
    const auto r = session.profile.micSetup.validate();
    if (r.failed())
        return r.getErrorMessage();
    return juce::String (static_cast<int> (session.profile.micSetup.includedMics().size())) + " / 8 " +
           strings::micsTitle;
}

void MicsPage::paint (juce::Graphics& g)
{
    if (micHeaderArea.isEmpty())
        return;
    auto r = micHeaderArea;
    r.removeFromLeft (54); // include checkbox (26) + colour button (24) + gap (4)
    g.setColour (theme::textSecondary.withAlpha (0.85f));
    g.setFont (theme::font (10.5f));
    auto drawCol =
        [&g] (juce::Rectangle<int> col, const char* text, juce::Justification just = juce::Justification::centredLeft)
    { g.drawText (text, col, just, true); };
    drawCol (r.removeFromLeft (80), "ID");
    r.removeFromLeft (4);
    drawCol (r.removeFromLeft (120), "Name");
    r.removeFromLeft (4);
    drawCol (r.removeFromLeft (50), "Short");
    r.removeFromLeft (4);
    drawCol (r.removeFromLeft (96), "Role");
    r.removeFromLeft (4);
    r.removeFromRight (30); // up button
    r.removeFromRight (4);
    drawCol (r.removeFromRight (44), "Ref", juce::Justification::centred);
    r.removeFromRight (4);
    drawCol (r, "Default blend");
}

void MicsPage::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (26);
    existingCaption.setBounds (top.removeFromLeft (110));
    existingBox.setBounds (top.removeFromLeft (220));
    top.removeFromLeft (8);
    suggestButton.setBounds (top.removeFromLeft (140));
    top.removeFromLeft (12);
    referenceLabel.setBounds (top);
    area.removeFromTop (8);
    auto left = area.removeFromLeft (area.getWidth() * 2 / 5);
    area.removeFromLeft (16);
    tokensTitle.setBounds (left.removeFromTop (20));
    tokenView.setBounds (left);
    micsTitle.setBounds (area.removeFromTop (20));
    micHeaderArea = area.removeFromTop (16).withTrimmedRight (micView.getScrollBarThickness());
    micView.setBounds (area);

    const auto tokenWidth = tokenView.getWidth() - tokenView.getScrollBarThickness();
    tokenHolder.setSize (tokenWidth, static_cast<int> (tokenRows.size()) * 30);
    for (size_t i = 0; i < tokenRows.size(); ++i)
        tokenRows[i]->setBounds (0, static_cast<int> (i) * 30, tokenWidth, 30);
    const auto micWidth = micView.getWidth() - micView.getScrollBarThickness();
    micHolder.setSize (micWidth, static_cast<int> (micRows.size()) * 46);
    for (size_t i = 0; i < micRows.size(); ++i)
        micRows[i]->setBounds (0, static_cast<int> (i) * 46, micWidth, 44);
}

// =====================================================================================================================
// 4. Layers (GUI-53, LAY-01..07)
namespace
{
juce::String wordsOf (const importer::LayerSetup& setup)
{
    std::map<int, juce::StringArray> byRank;
    for (const auto& [word, rank] : setup.dynamicNames)
        byRank[rank].add (word);
    juce::StringArray parts;
    for (const auto& [rank, words] : byRank)
        parts.add (words.joinIntoString ("/"));
    return parts.joinIntoString (" ");
}
} // namespace

LayersPage::LayersPage (ImportWizard& w)
    : WizardPage (w)
{
    caption (soundCaption, strings::columnSound);
    caption (scopeCaption, strings::applyScope);
    caption (sourceCaption, strings::layerSource);
    caption (rangesCaption, strings::rangesLabel);
    caption (templateCaption, strings::templateLabel);
    caption (wordsCaption, strings::dynamicNames);
    caption (clustersCaption, strings::clusters);
    caption (takesCaption, strings::maxTakes);
    styleCaption (planInfo, theme::textSmall);

    soundBox.setTooltip (strings::columnSound);
    soundBox.setTitle (strings::columnSound);
    soundBox.onChange = [this]
    {
        const auto idx = soundBox.getSelectedId() - 1;
        if (juce::isPositiveAndBelow (idx, static_cast<int> (plan.sounds.size())))
        {
            selectedSoundId = plan.sounds[static_cast<size_t> (idx)].id;
            selectedHitKey = {};
            syncControlsToSelection();
            list.updateContent();
            if (list.getSelectedRow() < 0 && getNumRows() > 0)
                list.selectRow (0);
            repaint();
        }
    };

    scopeBox.setTooltip (strings::tipApplyScope);
    scopeBox.setTitle (strings::applyScope);
    scopeBox.onChange = [this] { syncControlsToSelection(); };

    sourceBox.addItemList ({ strings::layerFromToken, strings::layerFromFolder, strings::layerFromLoudness }, 1);
    sourceBox.setTooltip (strings::tipLayerSource);
    sourceBox.setTitle (strings::layerSource);
    rangesBox.addItemList ({ strings::rangeLoudness, strings::rangeEqual, strings::rangeToken, strings::rangeCustom },
                           1);
    rangesBox.setTooltip (strings::tipRanges);
    rangesBox.setTitle (strings::rangesLabel);
    templateBox.setTooltip (strings::tipTemplate);
    templateBox.setTitle (strings::templateLabel);
    templateBox.onChange = [this] { applySelectedTemplate(); };
    saveTemplateButton.setTooltip (strings::tipSaveTemplate);
    saveTemplateButton.onClick = [this] { saveCurrentTemplate(); };

    wordsEditor.setTooltip (strings::tipDynamicNames);
    wordsEditor.setTitle (strings::dynamicNames);
    clustersEditor.setTooltip (strings::tipClusters);
    clustersEditor.setTitle (strings::clusters);
    clustersEditor.setInputRestrictions (2, "0123456789");
    takesEditor.setTooltip (strings::tipMaxTakes);
    takesEditor.setTitle (strings::maxTakes);
    takesEditor.setInputRestrictions (2, "0123456789");

    sourceBox.onChange = [this] { applyEdits(); };
    rangesBox.onChange = [this] { applyEdits(); };
    for (auto* e : { &wordsEditor, &clustersEditor, &takesEditor })
    {
        e->onReturnKey = [this] { applyEdits(); };
        e->onFocusLost = [this] { applyEdits(); };
    }

    mergeButton.setTooltip (strings::tipMergeLayers);
    mergeButton.onClick = [this] { mergeSelectedLayer(); };
    splitButton.setTooltip (strings::tipSplitLayer);
    splitButton.onClick = [this] { splitSelectedLayer(); };
    renameButton.setTooltip (strings::tipRenameLayer);
    renameButton.onClick = [this] { renameSelectedLayer(); };
    orderButton.setTooltip (strings::tipOrderByLoudness);
    orderButton.onClick = [this] { reorderSelectedByLoudness(); };
    excludeHitButton.setTooltip (strings::tipExcludeHit);
    excludeHitButton.onClick = [this] { toggleExcludeSelectedHit(); };
    moveHitButton.setTooltip (strings::tipMoveHit);
    moveHitButton.onClick = [this] { moveSelectedHit(); };

    list.setModel (this);
    list.setRowHeight (24);
    list.setTitle (strings::stepLayers);

    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &soundCaption,   &scopeCaption,    &sourceCaption,      &rangesCaption, &templateCaption,
             &wordsCaption,   &clustersCaption, &takesCaption,       &planInfo,      &soundBox,
             &scopeBox,       &sourceBox,       &rangesBox,          &templateBox,   &wordsEditor,
             &clustersEditor, &takesEditor,     &saveTemplateButton, &mergeButton,   &splitButton,
             &renameButton,   &orderButton,     &excludeHitButton,   &moveHitButton, &list })
        addAndMakeVisible (c);

    refresh();
}

void LayersPage::entered()
{
    if (! session.hasMeasuredLoudness())
    {
        auto progress = wizard.progressCallback();
        wizard.run (
            strings::measuringLoudness, [progress] (importer::ImportSession& s, std::atomic<bool>& stop)
            { s.measureLoudness (progress, &stop); }, [this] { refresh(); });
    }
    else
    {
        refresh();
    }
}

const importer::PlanSound* LayersPage::selectedSound() const
{
    for (const auto& s : plan.sounds)
        if (s.id == selectedSoundId)
            return &s;
    return plan.sounds.empty() ? nullptr : &plan.sounds.front();
}

importer::SoundLayerOverride& LayersPage::soundOverride (const juce::String& soundId)
{
    return session.profile.layerSetup.soundOverrides[soundId];
}

void LayersPage::rebuildSoundAndTemplateBoxes()
{
    const auto prevScope = scopeBox.getSelectedId();
    soundBox.clear (juce::dontSendNotification);
    int soundSel = 1;
    for (size_t i = 0; i < plan.sounds.size(); ++i)
    {
        const auto& s = plan.sounds[i];
        const auto edited = session.profile.layerSetup.soundOverrides.count (s.id) > 0;
        soundBox.addItem (s.sourceName + " (" + s.category + ")" + (edited ? " *" : ""), static_cast<int> (i) + 1);
        if (s.id == selectedSoundId)
            soundSel = static_cast<int> (i) + 1;
    }
    if (selectedSoundId.isEmpty() && ! plan.sounds.empty())
        selectedSoundId = plan.sounds.front().id;
    soundBox.setSelectedId (soundSel, juce::dontSendNotification);

    scopeBox.clear (juce::dontSendNotification);
    scopeBox.addItem (strings::scopeAll, 1);
    scopeBox.addItem (strings::scopeSound, 2);
    juce::StringArray categories;
    for (const auto& s : plan.sounds)
        if (s.category.isNotEmpty())
            categories.addIfNotAlreadyThere (s.category);
    categories.sortNatural();
    for (int i = 0; i < categories.size(); ++i)
        scopeBox.addItem (categories[i], 10 + i);
    scopeBox.setSelectedId (prevScope > 0 ? prevScope : 1, juce::dontSendNotification);

    availableTemplates = importer::LayerSetup::builtInTemplates();
    for (const auto& t : session.profile.layerSetup.templates)
        availableTemplates.push_back (t);
    templateBox.clear (juce::dontSendNotification);
    templateBox.addItem (strings::none, 1);
    for (size_t i = 0; i < availableTemplates.size(); ++i)
        templateBox.addItem (availableTemplates[i].name, static_cast<int> (i) + 2);
    templateBox.setSelectedId (1, juce::dontSendNotification);
}

void LayersPage::syncControlsToSelection()
{
    const auto& setup = session.profile.layerSetup;
    const auto* sound = selectedSound();
    const bool perSound = scopeBox.getSelectedId() == 2 && sound != nullptr;
    const auto ovIt = sound != nullptr ? setup.soundOverrides.find (sound->id) : setup.soundOverrides.end();
    const importer::SoundLayerOverride* ov = ovIt != setup.soundOverrides.end() ? &ovIt->second : nullptr;

    const auto src = (perSound && ov != nullptr && ov->source.has_value()) ? *ov->source : setup.source;
    sourceBox.setSelectedId (src == importer::LayerSource::folder     ? 2
                             : src == importer::LayerSource::loudness ? 3
                                                                      : 1,
                             juce::dontSendNotification);

    const auto rs =
        (perSound && ov != nullptr && ov->rangeStrategy.has_value()) ? *ov->rangeStrategy : setup.rangeStrategy;
    rangesBox.setSelectedId (rs == importer::RangeStrategy::equal    ? 2
                             : rs == importer::RangeStrategy::token  ? 3
                             : rs == importer::RangeStrategy::custom ? 4
                                                                     : 1,
                             juce::dontSendNotification);

    const auto clusters = (perSound && ov != nullptr && ov->clusterCount >= 0) ? ov->clusterCount : setup.clusterCount;
    wordsEditor.setText (wordsOf (setup), false);
    wordsEditor.moveCaretToTop (false);
    clustersEditor.setText (juce::String (clusters), false);
    takesEditor.setText (juce::String (setup.maxRoundRobins), false);

    // Update hit-action button text based on selected hit.
    bool isExcluded = false;
    if (sound != nullptr && selectedHitKey.isNotEmpty() && ov != nullptr)
        isExcluded =
            std::find (ov->excludedHits.begin(), ov->excludedHits.end(), selectedHitKey) != ov->excludedHits.end();
    excludeHitButton.setButtonText (isExcluded ? strings::includeHit : strings::excludeHit);
    excludeHitButton.setEnabled (sound != nullptr && selectedHitKey.isNotEmpty());
    moveHitButton.setEnabled (sound != nullptr && selectedHitKey.isNotEmpty() && ! isExcluded);
    const auto numLayers = sound != nullptr ? static_cast<int> (sound->layers.size()) : 0;
    const auto selLayer = list.getSelectedRow();
    mergeButton.setEnabled (numLayers >= 2 && juce::isPositiveAndBelow (selLayer, numLayers));
    splitButton.setEnabled (sound != nullptr && juce::isPositiveAndBelow (selLayer, numLayers) &&
                            sound->layers[static_cast<size_t> (selLayer)].hits.size() >= 2);
    renameButton.setEnabled (juce::isPositiveAndBelow (selLayer, numLayers));
    orderButton.setEnabled (numLayers >= 2 && session.hasMeasuredLoudness());
}

void LayersPage::applyEdits()
{
    auto& setup = session.profile.layerSetup;
    const auto chosenSource = sourceBox.getSelectedId() == 2   ? importer::LayerSource::folder
                              : sourceBox.getSelectedId() == 3 ? importer::LayerSource::loudness
                                                               : importer::LayerSource::token;
    const auto chosenRange = rangesBox.getSelectedId() == 2   ? importer::RangeStrategy::equal
                             : rangesBox.getSelectedId() == 3 ? importer::RangeStrategy::token
                             : rangesBox.getSelectedId() == 4 ? importer::RangeStrategy::custom
                                                              : importer::RangeStrategy::loudness;
    const auto chosenClusters = juce::jlimit (0, 32, clustersEditor.getText().getIntValue());
    setup.maxRoundRobins = juce::jlimit (1, 16, takesEditor.getText().getIntValue());

    std::vector<std::pair<juce::String, int>> words;
    int rank = 0;
    for (const auto& group : juce::StringArray::fromTokens (wordsEditor.getText(), " ", ""))
    {
        ++rank;
        for (const auto& word : juce::StringArray::fromTokens (group, "/", ""))
            if (word.isNotEmpty())
                words.emplace_back (word.toLowerCase(), rank);
    }
    if (! words.empty())
        setup.dynamicNames = words;

    const auto scopeId = scopeBox.getSelectedId();
    if (scopeId == 2)
    {
        if (const auto* s = selectedSound())
        {
            auto& ov = soundOverride (s->id);
            if (! ov.source.has_value() || *ov.source != chosenSource || ov.clusterCount != chosenClusters)
            {
                ov.loudnessBoundaries.clear();
                ov.hitLayerOverride.clear();
            }
            ov.source = chosenSource;
            ov.clusterCount = chosenClusters;
            ov.rangeStrategy = chosenRange;
        }
    }
    else if (scopeId >= 10)
    {
        const auto category = scopeBox.getText();
        for (const auto& s : plan.sounds)
            if (s.category.equalsIgnoreCase (category))
            {
                auto& ov = soundOverride (s.id);
                ov.source = chosenSource;
                ov.clusterCount = chosenClusters;
                ov.loudnessBoundaries.clear();
                ov.hitLayerOverride.clear();
                ov.rangeStrategy = chosenRange;
            }
    }
    else
    {
        setup.source = chosenSource;
        setup.clusterCount = chosenClusters;
        setup.rangeStrategy = chosenRange;
        for (auto& [id, ov] : setup.soundOverrides)
        {
            ov.source.reset();
            ov.clusterCount = -1;
            ov.loudnessBoundaries.clear();
            ov.rangeStrategy.reset();
        }
    }
    session.invalidateAnalysis();
    refresh();
}

void LayersPage::applySelectedTemplate()
{
    const auto idx = templateBox.getSelectedId() - 2;
    if (! juce::isPositiveAndBelow (idx, static_cast<int> (availableTemplates.size())))
        return;
    const auto& tmpl = availableTemplates[static_cast<size_t> (idx)];
    const auto scopeId = scopeBox.getSelectedId();
    if (scopeId == 2)
    {
        if (const auto* s = selectedSound())
        {
            auto& ov = soundOverride (s->id);
            ov.source = tmpl.source;
            ov.clusterCount = tmpl.clusterCount;
            ov.loudnessBoundaries.clear();
            ov.hitLayerOverride.clear();
            ov.rangeStrategy = tmpl.rangeStrategy;
            ov.customRanges.clear();
            ov.layerNames = tmpl.layerNames;
            session.invalidateAnalysis();
        }
    }
    else
    {
        const auto category = scopeId >= 10 ? scopeBox.getText() : juce::String();
        session.applyLayerTemplate (tmpl, category);
    }
    templateBox.setSelectedId (1, juce::dontSendNotification);
    refresh();
}

void LayersPage::saveCurrentTemplate()
{
    dialogs::askForText (
        this, strings::saveTemplateTitle, strings::namePrompt, { strings::namePrompt }, { "Custom layers" },
        [safe = juce::Component::SafePointer<LayersPage> (this)] (const juce::StringArray& v)
        {
            if (safe == nullptr || v.isEmpty() || v[0].trim().isEmpty())
                return;
            importer::LayerTemplate tmpl;
            tmpl.name = v[0].trim();
            tmpl.category = safe->scopeBox.getSelectedId() >= 10 ? safe->scopeBox.getText() : juce::String();
            const auto& setup = safe->session.profile.layerSetup;
            tmpl.source = safe->sourceBox.getSelectedId() == 2   ? importer::LayerSource::folder
                          : safe->sourceBox.getSelectedId() == 3 ? importer::LayerSource::loudness
                                                                 : importer::LayerSource::token;
            tmpl.dynamicNames = setup.dynamicNames;
            tmpl.clusterCount = juce::jlimit (0, 32, safe->clustersEditor.getText().getIntValue());
            tmpl.rangeStrategy = safe->rangesBox.getSelectedId() == 2   ? importer::RangeStrategy::equal
                                 : safe->rangesBox.getSelectedId() == 3 ? importer::RangeStrategy::token
                                 : safe->rangesBox.getSelectedId() == 4 ? importer::RangeStrategy::custom
                                                                        : importer::RangeStrategy::loudness;
            tmpl.maxRoundRobins = setup.maxRoundRobins;
            if (const auto* s = safe->selectedSound())
                for (const auto& layer : s->layers)
                    tmpl.layerNames.push_back (layer.name);
            safe->session.profile.layerSetup.templates.push_back (std::move (tmpl));
            safe->refresh();
        });
}

void LayersPage::mergeSelectedLayer()
{
    const auto* s = selectedSound();
    if (s == nullptr || s->layers.size() < 2)
        return;
    const auto sel = list.getSelectedRow();
    if (! juce::isPositiveAndBelow (sel, static_cast<int> (s->layers.size())))
        return;
    const auto target = sel > 0 ? sel - 1 : sel;
    const auto removed = sel > 0 ? sel : sel + 1;
    auto& ov = soundOverride (s->id);
    ov.hitLayerOverride.clear();
    ov.loudnessBoundaries.clear();
    std::vector<juce::String> names;
    for (size_t l = 0; l < s->layers.size(); ++l)
    {
        const auto li = static_cast<int> (l);
        const auto dst = li == removed ? target : (li > removed ? li - 1 : li);
        for (const auto h : s->layers[l].hits)
            ov.hitLayerOverride[plan.hits[static_cast<size_t> (h)].key] = dst;
        if (li != removed)
            names.push_back (s->layers[l].name);
    }
    ov.layerNames = std::move (names);
    ov.customRanges.clear();
    session.invalidateAnalysis();
    refresh();
    list.selectRow (target);
}

void LayersPage::splitSelectedLayer()
{
    const auto* s = selectedSound();
    if (s == nullptr)
        return;
    const auto sel = list.getSelectedRow();
    if (! juce::isPositiveAndBelow (sel, static_cast<int> (s->layers.size())))
        return;
    auto hits = s->layers[static_cast<size_t> (sel)].hits;
    if (hits.size() < 2)
        return;
    std::stable_sort (
        hits.begin(), hits.end(),
        [this] (int a, int b)
        {
            const auto la = a < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (a)] : -120.0f;
            const auto lb = b < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (b)] : -120.0f;
            return la < lb;
        });
    const auto mid = hits.size() / 2;
    auto& ov = soundOverride (s->id);
    ov.hitLayerOverride.clear();
    ov.loudnessBoundaries.clear();
    std::vector<juce::String> names;
    for (size_t l = 0; l < s->layers.size(); ++l)
    {
        const auto li = static_cast<int> (l);
        if (li < sel)
        {
            for (const auto h : s->layers[l].hits)
                ov.hitLayerOverride[plan.hits[static_cast<size_t> (h)].key] = li;
            names.push_back (s->layers[l].name);
        }
        else if (li == sel)
        {
            for (size_t k = 0; k < hits.size(); ++k)
                ov.hitLayerOverride[plan.hits[static_cast<size_t> (hits[k])].key] = k < mid ? sel : sel + 1;
            names.push_back (s->layers[l].name + "a");
            names.push_back (s->layers[l].name + "b");
        }
        else
        {
            for (const auto h : s->layers[l].hits)
                ov.hitLayerOverride[plan.hits[static_cast<size_t> (h)].key] = li + 1;
            names.push_back (s->layers[l].name);
        }
    }
    ov.layerNames = std::move (names);
    ov.customRanges.clear();
    session.invalidateAnalysis();
    refresh();
    list.selectRow (sel);
}

void LayersPage::renameSelectedLayer()
{
    const auto* s = selectedSound();
    if (s == nullptr)
        return;
    const auto sel = list.getSelectedRow();
    if (! juce::isPositiveAndBelow (sel, static_cast<int> (s->layers.size())))
        return;
    const auto soundId = s->id;
    const auto currentName = s->layers[static_cast<size_t> (sel)].name;
    const auto numLayers = s->layers.size();
    std::vector<juce::String> existing;
    for (const auto& l : s->layers)
        existing.push_back (l.name);
    dialogs::askForText (this, strings::renameLayer, strings::namePrompt, { strings::namePrompt }, { currentName },
                         [safe = juce::Component::SafePointer<LayersPage> (this), soundId, sel, numLayers,
                          existing] (const juce::StringArray& v)
                         {
                             if (safe == nullptr || v.isEmpty() || v[0].trim().isEmpty())
                                 return;
                             auto& ov = safe->soundOverride (soundId);
                             if (ov.layerNames.size() < numLayers)
                                 ov.layerNames = existing;
                             ov.layerNames[static_cast<size_t> (sel)] = v[0].trim();
                             safe->session.invalidateAnalysis();
                             safe->refresh();
                         });
}

void LayersPage::toggleExcludeSelectedHit()
{
    const auto* s = selectedSound();
    if (s == nullptr || selectedHitKey.isEmpty())
        return;
    auto& ov = soundOverride (s->id);
    const auto it = std::find (ov.excludedHits.begin(), ov.excludedHits.end(), selectedHitKey);
    if (it != ov.excludedHits.end())
        ov.excludedHits.erase (it);
    else
        ov.excludedHits.push_back (selectedHitKey);
    session.invalidateAnalysis();
    refresh();
}

void LayersPage::moveSelectedHit()
{
    const auto* s = selectedSound();
    if (s == nullptr || selectedHitKey.isEmpty())
        return;
    juce::PopupMenu menu;
    for (size_t l = 0; l < s->layers.size(); ++l)
        menu.addItem (static_cast<int> (l) + 1,
                      "L" + juce::String (static_cast<int> (l) + 1) + "  " + s->layers[l].name);
    menu.addSeparator();
    const auto newLayerId = static_cast<int> (s->layers.size()) + 1;
    menu.addItem (newLayerId, "L" + juce::String (newLayerId) + " (new layer)");
    const auto soundId = s->id;
    const auto hitKey = selectedHitKey;
    std::map<juce::String, int> snapshot;
    for (size_t l = 0; l < s->layers.size(); ++l)
        for (const auto h : s->layers[l].hits)
            snapshot[plan.hits[static_cast<size_t> (h)].key] = static_cast<int> (l);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moveHitButton),
                        [safe = juce::Component::SafePointer<LayersPage> (this), soundId, hitKey, snapshot] (int chosen)
                        {
                            if (safe == nullptr || chosen <= 0)
                                return;
                            auto& ov = safe->soundOverride (soundId);
                            ov.loudnessBoundaries.clear();
                            ov.hitLayerOverride = snapshot;
                            ov.hitLayerOverride[hitKey] = chosen - 1;
                            safe->session.invalidateAnalysis();
                            safe->refresh();
                        });
}

void LayersPage::reorderSelectedByLoudness()
{
    const auto* s = selectedSound();
    if (s == nullptr)
        return;
    auto& ov = soundOverride (s->id);
    ov.orderByLoudness = true;
    session.invalidateAnalysis();
    refresh();
}

std::vector<std::pair<int, int>> LayersPage::currentRanges (const importer::PlanSound& sound) const
{
    const auto& setup = session.profile.layerSetup;
    auto strategy = setup.rangeStrategy;
    const auto* custom = &setup.customRanges;
    if (const auto ov = setup.soundOverrides.find (sound.id); ov != setup.soundOverrides.end())
    {
        if (ov->second.rangeStrategy.has_value())
            strategy = *ov->second.rangeStrategy;
        if (! ov->second.customRanges.empty())
            custom = &ov->second.customRanges;
    }
    std::vector<float> layerLufs;
    std::vector<int> tokenVels;
    for (const auto& layer : sound.layers)
    {
        std::vector<float> vals;
        for (const auto h : layer.hits)
            if (h < static_cast<int> (hitLoudness.size()))
                vals.push_back (hitLoudness[static_cast<size_t> (h)]);
        std::sort (vals.begin(), vals.end());
        layerLufs.push_back (vals.empty() ? -40.0f : vals[vals.size() / 2]);
        tokenVels.push_back (layer.tokenVelocity);
    }
    return importer::velocityRanges (strategy, layerLufs, tokenVels, *custom);
}

std::vector<float> LayersPage::currentBoundaries (const importer::PlanSound& sound) const
{
    const auto& setup = session.profile.layerSetup;
    if (const auto ov = setup.soundOverrides.find (sound.id);
        ov != setup.soundOverrides.end() && ! ov->second.loudnessBoundaries.empty())
        return ov->second.loudnessBoundaries;
    std::vector<float> vals;
    for (const auto h : sound.hits)
        if (! plan.hits[static_cast<size_t> (h)].excluded && h < static_cast<int> (hitLoudness.size()))
            vals.push_back (hitLoudness[static_cast<size_t> (h)]);
    int clusters = setup.clusterCount;
    if (const auto ov = setup.soundOverrides.find (sound.id);
        ov != setup.soundOverrides.end() && ov->second.clusterCount >= 0)
        clusters = ov->second.clusterCount;
    return importer::defaultClusterBoundaries (vals, clusters);
}

void LayersPage::refresh()
{
    const auto r = session.planWithLoudness (plan, hitLoudness);
    planError = r.getErrorMessage();
    rebuildSoundAndTemplateBoxes();
    syncControlsToSelection();

    juce::String text;
    if (r.failed())
        text = planError;
    else
    {
        text << juce::String (static_cast<int> (plan.sounds.size())) << " sounds, "
             << juce::String (static_cast<int> (plan.hits.size())) << " hits";
        if (! plan.unparsedFiles.empty())
            text << juce::String::fromUTF8 (" \xc2\xb7 ") << juce::String (static_cast<int> (plan.unparsedFiles.size()))
                 << " " << strings::notMapped;
        if (! plan.unknownMicFiles.empty())
            text << juce::String::fromUTF8 (" \xc2\xb7 ")
                 << juce::String (static_cast<int> (plan.unknownMicFiles.size())) << " " << strings::excluded;
    }
    planInfo.setText (text, juce::dontSendNotification);
    list.updateContent();
    if (list.getSelectedRow() < 0 && getNumRows() > 0)
        list.selectRow (0);
    list.repaint();
    repaint();
}

juce::String LayersPage::summary() const
{
    return planInfo.getText();
}

int LayersPage::getNumRows()
{
    const auto* s = selectedSound();
    return s != nullptr ? static_cast<int> (s->layers.size()) : 0;
}

void LayersPage::selectedRowsChanged (int)
{
    syncControlsToSelection();
    repaint();
}

void LayersPage::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto* s = selectedSound();
    if (s == nullptr || ! juce::isPositiveAndBelow (row, static_cast<int> (s->layers.size())))
        return;
    const auto& layer = s->layers[static_cast<size_t> (row)];
    const auto ranges = currentRanges (*s);
    const auto colour = theme::micFallback[static_cast<size_t> (row) % 8];
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.22f));
    g.setColour (colour);
    g.fillRoundedRectangle (4.0f, 5.0f, 8.0f, static_cast<float> (height - 10), 2.0f);
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textBody, true));
    const auto label = "L" + juce::String (row + 1) + "  " + (layer.name.isNotEmpty() ? layer.name : layer.token);
    g.drawText (label, 18, 0, 120, height, juce::Justification::centredLeft, true);
    g.setColour (theme::textSecondary);
    g.setFont (theme::font (theme::textSmall));
    g.drawText ("RR " + juce::String (static_cast<int> (layer.hits.size())), 140, 0, 44, height,
                juce::Justification::centredLeft);
    if (row < static_cast<int> (ranges.size()))
    {
        const auto [lo, hi] = ranges[static_cast<size_t> (row)];
        g.drawText ("vel " + juce::String (lo) + "-" + juce::String (hi), 186, 0, 74, height,
                    juce::Justification::centredLeft);
        const auto barX = 264;
        const auto barW = std::max (20, width - barX - 8);
        g.setColour (theme::bg0);
        g.fillRoundedRectangle (static_cast<float> (barX), 7.0f, static_cast<float> (barW),
                                static_cast<float> (height - 14), 2.0f);
        const auto x0 = barX + barW * (lo - 1) / 127;
        const auto x1 = barX + barW * hi / 127;
        g.setColour (colour.withAlpha (0.85f));
        g.fillRoundedRectangle (static_cast<float> (x0), 7.0f, static_cast<float> (std::max (2, x1 - x0)),
                                static_cast<float> (height - 14), 2.0f);
    }
}

juce::Rectangle<int> LayersPage::scatterArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (64 + 22);
    return area.removeFromLeft (std::max (260, area.getWidth() * 46 / 100));
}

juce::Rectangle<int> LayersPage::rangeBarArea() const
{
    auto area = getLocalBounds();
    area.removeFromTop (64 + 22);
    area.removeFromLeft (std::max (260, area.getWidth() * 46 / 100) + 12);
    area.removeFromBottom (34);
    return area.removeFromBottom (26);
}

void LayersPage::paint (juce::Graphics& g)
{
    const auto scatter = scatterArea();
    theme::drawWell (g, scatter.toFloat(), 6.0f);

    const auto* s = selectedSound();
    if (s == nullptr || s->hits.empty())
        return;

    // Loudness scatter plot (GUI-53): x = hit sorted by loudness, y = measured LUFS, draggable cluster boundaries.
    const auto ovIt = session.profile.layerSetup.soundOverrides.find (s->id);
    const auto effectiveSource =
        (ovIt != session.profile.layerSetup.soundOverrides.end() && ovIt->second.source.has_value())
            ? *ovIt->second.source
            : session.profile.layerSetup.source;
    auto plot = scatter.reduced (8, 8);
    auto hintArea = plot.removeFromBottom (16);
    plot.removeFromBottom (10);
    plot.removeFromTop (6);
    g.setColour (theme::textSecondary);
    g.setFont (theme::font (theme::textSmall));
    const auto hintText =
        effectiveSource == importer::LayerSource::loudness
            ? juce::String (strings::scatterHint)
            : juce::String::fromUTF8 ("Click a hit to select \xc2\xb7 drag velocity ranges on the right");
    g.drawText (hintText, hintArea, juce::Justification::centredLeft, true);

    auto axis = plot.removeFromLeft (46);
    float minDb = 1.0e9f, maxDb = -1.0e9f;
    for (const auto h : s->hits)
        if (h < static_cast<int> (hitLoudness.size()) && hitLoudness[static_cast<size_t> (h)] > -119.0f)
        {
            minDb = std::min (minDb, hitLoudness[static_cast<size_t> (h)]);
            maxDb = std::max (maxDb, hitLoudness[static_cast<size_t> (h)]);
        }
    if (minDb > maxDb)
    {
        minDb = -48.0f;
        maxDb = -6.0f;
    }
    minDb = std::floor (minDb / 5.0f) * 5.0f - 4.0f;
    maxDb = std::ceil (maxDb / 5.0f) * 5.0f + 4.0f;
    auto yForDb = [&] (float db) -> float
    {
        const auto norm = (db - minDb) / std::max (1.0f, maxDb - minDb);
        return static_cast<float> (plot.getBottom()) -
               std::clamp (norm, 0.0f, 1.0f) * static_cast<float> (plot.getHeight());
    };

    for (int step = 0; step <= 4; ++step)
    {
        const auto db = minDb + (maxDb - minDb) * static_cast<float> (step) / 4.0f;
        const auto y = yForDb (db);
        g.setColour (theme::line.withAlpha (0.5f));
        g.drawHorizontalLine (juce::roundToInt (y), static_cast<float> (plot.getX()),
                              static_cast<float> (plot.getRight()));
        g.setColour (theme::textSecondary);
        g.setFont (theme::monoFont (10.0f));
        g.drawText (juce::String (juce::roundToInt (db)) + " dB", axis.getX(), juce::roundToInt (y) - 7,
                    axis.getWidth() - 4, 14, juce::Justification::centredRight);
    }

    // Build hit -> layer map and sort hits by loudness for clear scatter display.
    std::map<int, int> layerOfHit;
    for (size_t l = 0; l < s->layers.size(); ++l)
        for (const auto h : s->layers[l].hits)
            layerOfHit[h] = static_cast<int> (l);

    auto ordered = s->hits;
    std::stable_sort (
        ordered.begin(), ordered.end(),
        [this] (int a, int b)
        {
            const auto la = a < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (a)] : -120.0f;
            const auto lb = b < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (b)] : -120.0f;
            return la < lb;
        });

    // Draggable horizontal cluster boundaries (loudness mode).
    if (effectiveSource == importer::LayerSource::loudness && session.hasMeasuredLoudness())
    {
        const auto bounds = currentBoundaries (*s);
        const float dashes[] { 5.0f, 4.0f };
        for (size_t b = 0; b < bounds.size(); ++b)
        {
            const auto y = yForDb (bounds[b]);
            g.setColour (static_cast<int> (b) == dragBoundary ? theme::accent : theme::textSecondary.withAlpha (0.85f));
            g.drawDashedLine ({ static_cast<float> (plot.getX()), y, static_cast<float> (plot.getRight()), y }, dashes,
                              2, static_cast<int> (b) == dragBoundary ? 2.0f : 1.0f);
        }
    }

    for (size_t i = 0; i < ordered.size(); ++i)
    {
        const auto h = ordered[i];
        const auto& hit = plan.hits[static_cast<size_t> (h)];
        const auto lufs = h < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (h)] : minDb;
        const auto x = static_cast<float> (plot.getX()) + (static_cast<float> (i) + 0.5f) /
                                                              static_cast<float> (ordered.size()) *
                                                              static_cast<float> (plot.getWidth());
        const auto y = yForDb (lufs);
        const auto isSel = hit.key == selectedHitKey;
        if (hit.excluded)
        {
            g.setColour (theme::textSecondary.withAlpha (0.6f));
            g.drawLine (x - 4.0f, y - 4.0f, x + 4.0f, y + 4.0f, 1.5f);
            g.drawLine (x + 4.0f, y - 4.0f, x - 4.0f, y + 4.0f, 1.5f);
        }
        else
        {
            const auto layer = layerOfHit.count (h) > 0 ? layerOfHit[h] : 0;
            const auto col = theme::micFallback[static_cast<size_t> (layer) % 8];
            theme::drawGlow (g, { x, y }, 9.0f, col, 0.32f);
            g.setColour (col);
            g.fillEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f);
            g.setColour (theme::bg0);
            g.drawEllipse (x - 4.5f, y - 4.5f, 9.0f, 9.0f, 1.0f);
        }
        if (isSel)
        {
            g.setColour (theme::textPrimary);
            g.drawEllipse (x - 7.0f, y - 7.0f, 14.0f, 14.0f, 1.6f);
        }
    }

    // 1-127 velocity range preview bar (LAY-04 / GUI-53).
    const auto bar = rangeBarArea();
    g.setColour (theme::bg0);
    g.fillRoundedRectangle (bar.toFloat(), 4.0f);
    const auto ranges = currentRanges (*s);
    for (size_t l = 0; l < ranges.size(); ++l)
    {
        const auto [lo, hi] = ranges[l];
        const auto x0 = bar.getX() + bar.getWidth() * (lo - 1) / 127;
        const auto x1 = bar.getX() + bar.getWidth() * hi / 127;
        const auto r = juce::Rectangle<int> (x0, bar.getY(), std::max (2, x1 - x0), bar.getHeight());
        g.setColour (theme::micFallback[l % 8].withAlpha (0.75f));
        g.fillRect (r.reduced (1));
        if (r.getWidth() >= 34)
        {
            g.setColour (theme::bg0);
            g.setFont (theme::font (theme::textSmall, true));
            g.drawText (juce::String (lo) + "-" + juce::String (hi), r, juce::Justification::centred);
        }
    }
    g.setColour (theme::line);
    g.drawRoundedRectangle (bar.toFloat(), 4.0f, 1.0f);
}

void LayersPage::mouseDown (const juce::MouseEvent& e)
{
    dragBoundary = -1;
    dragRangeBoundary = -1;
    const auto* s = selectedSound();
    if (s == nullptr || s->hits.empty())
        return;

    const auto bar = rangeBarArea();
    if (bar.contains (e.getPosition()))
    {
        const auto ranges = currentRanges (*s);
        for (size_t l = 0; l + 1 < ranges.size(); ++l)
        {
            const auto bx = bar.getX() + bar.getWidth() * ranges[l].second / 127;
            if (std::abs (e.x - bx) <= 8)
            {
                dragRangeBoundary = static_cast<int> (l);
                auto& ov = soundOverride (s->id);
                ov.rangeStrategy = importer::RangeStrategy::custom;
                ov.customRanges = ranges;
                return;
            }
        }
        return;
    }

    const auto scatter = scatterArea();
    if (! scatter.contains (e.getPosition()))
        return;
    auto plot = scatter.reduced (8, 8);
    plot.removeFromBottom (26);
    plot.removeFromTop (6);
    plot.removeFromLeft (46);

    float minDb = 1.0e9f, maxDb = -1.0e9f;
    for (const auto h : s->hits)
        if (h < static_cast<int> (hitLoudness.size()) && hitLoudness[static_cast<size_t> (h)] > -119.0f)
        {
            minDb = std::min (minDb, hitLoudness[static_cast<size_t> (h)]);
            maxDb = std::max (maxDb, hitLoudness[static_cast<size_t> (h)]);
        }
    if (minDb > maxDb)
    {
        minDb = -48.0f;
        maxDb = -6.0f;
    }
    minDb = std::floor (minDb / 5.0f) * 5.0f - 4.0f;
    maxDb = std::ceil (maxDb / 5.0f) * 5.0f + 4.0f;
    auto yForDb = [&] (float db) -> float
    {
        const auto norm = (db - minDb) / std::max (1.0f, maxDb - minDb);
        return static_cast<float> (plot.getBottom()) -
               std::clamp (norm, 0.0f, 1.0f) * static_cast<float> (plot.getHeight());
    };

    // Check draggable cluster boundaries first (loudness mode).
    const auto ovIt = session.profile.layerSetup.soundOverrides.find (s->id);
    const auto effectiveSource =
        (ovIt != session.profile.layerSetup.soundOverrides.end() && ovIt->second.source.has_value())
            ? *ovIt->second.source
            : session.profile.layerSetup.source;
    if (effectiveSource == importer::LayerSource::loudness && session.hasMeasuredLoudness())
    {
        const auto bounds = currentBoundaries (*s);
        for (size_t b = 0; b < bounds.size(); ++b)
            if (std::abs (static_cast<float> (e.y) - yForDb (bounds[b])) <= 7.0f)
            {
                auto& ov = soundOverride (s->id);
                ov.source = importer::LayerSource::loudness;
                ov.hitLayerOverride.clear();
                ov.loudnessBoundaries = bounds;
                dragBoundary = static_cast<int> (b);
                repaint();
                return;
            }
    }

    // Otherwise select nearest hit dot.
    auto ordered = s->hits;
    std::stable_sort (
        ordered.begin(), ordered.end(),
        [this] (int a, int b)
        {
            const auto la = a < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (a)] : -120.0f;
            const auto lb = b < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (b)] : -120.0f;
            return la < lb;
        });
    float bestDist = 18.0f;
    juce::String bestKey;
    for (size_t i = 0; i < ordered.size(); ++i)
    {
        const auto h = ordered[i];
        const auto lufs = h < static_cast<int> (hitLoudness.size()) ? hitLoudness[static_cast<size_t> (h)] : minDb;
        const auto x = static_cast<float> (plot.getX()) + (static_cast<float> (i) + 0.5f) /
                                                              static_cast<float> (ordered.size()) *
                                                              static_cast<float> (plot.getWidth());
        const auto y = yForDb (lufs);
        const auto d = std::hypot (static_cast<float> (e.x) - x, static_cast<float> (e.y) - y);
        if (d < bestDist)
        {
            bestDist = d;
            bestKey = plan.hits[static_cast<size_t> (h)].key;
        }
    }
    if (bestKey.isNotEmpty())
    {
        selectedHitKey = bestKey;
        syncControlsToSelection();
        repaint();
    }
}

void LayersPage::mouseDrag (const juce::MouseEvent& e)
{
    const auto* s = selectedSound();
    if (s == nullptr)
        return;

    if (dragRangeBoundary >= 0)
    {
        const auto bar = rangeBarArea();
        auto& ov = soundOverride (s->id);
        if (juce::isPositiveAndBelow (dragRangeBoundary, static_cast<int> (ov.customRanges.size()) - 1))
        {
            const auto vel = juce::jlimit (1, 126, 1 + (e.x - bar.getX()) * 127 / std::max (1, bar.getWidth()));
            const auto i = static_cast<size_t> (dragRangeBoundary);
            const auto lo = ov.customRanges[i].first;
            const auto hi = ov.customRanges[i + 1].second - 1;
            const auto clamped = juce::jlimit (lo, std::max (lo, hi), vel);
            ov.customRanges[i].second = clamped;
            ov.customRanges[i + 1].first = clamped + 1;
            session.invalidateAnalysis();
            list.repaint();
            repaint();
        }
        return;
    }

    if (dragBoundary >= 0)
    {
        auto plot = scatterArea().reduced (8, 8);
        plot.removeFromBottom (26);
        plot.removeFromTop (6);
        plot.removeFromLeft (46);
        float minDb = 1.0e9f, maxDb = -1.0e9f;
        for (const auto h : s->hits)
            if (h < static_cast<int> (hitLoudness.size()) && hitLoudness[static_cast<size_t> (h)] > -119.0f)
            {
                minDb = std::min (minDb, hitLoudness[static_cast<size_t> (h)]);
                maxDb = std::max (maxDb, hitLoudness[static_cast<size_t> (h)]);
            }
        minDb = std::floor (minDb / 5.0f) * 5.0f - 4.0f;
        maxDb = std::ceil (maxDb / 5.0f) * 5.0f + 4.0f;
        const auto norm = std::clamp (static_cast<float> (plot.getBottom() - e.y) /
                                          static_cast<float> (std::max (1, plot.getHeight())),
                                      0.0f, 1.0f);
        const auto db = minDb + norm * (maxDb - minDb);
        auto& ov = soundOverride (s->id);
        if (juce::isPositiveAndBelow (dragBoundary, static_cast<int> (ov.loudnessBoundaries.size())))
        {
            const auto b = static_cast<size_t> (dragBoundary);
            const auto lowLimit = b > 0 ? ov.loudnessBoundaries[b - 1] + 0.5f : minDb + 0.5f;
            const auto highLimit =
                b + 1 < ov.loudnessBoundaries.size() ? ov.loudnessBoundaries[b + 1] - 0.5f : maxDb - 0.5f;
            ov.loudnessBoundaries[b] = juce::jlimit (lowLimit, std::max (lowLimit, highLimit), db);
            session.invalidateAnalysis();
            refresh();
        }
    }
}

void LayersPage::mouseUp (const juce::MouseEvent&)
{
    dragBoundary = -1;
    dragRangeBoundary = -1;
    repaint();
}

void LayersPage::resized()
{
    auto area = getLocalBounds();
    auto row1 = area.removeFromTop (28);
    soundCaption.setBounds (row1.removeFromLeft (46));
    soundBox.setBounds (row1.removeFromLeft (180));
    row1.removeFromLeft (8);
    scopeCaption.setBounds (row1.removeFromLeft (56));
    scopeBox.setBounds (row1.removeFromLeft (120));
    row1.removeFromLeft (8);
    sourceCaption.setBounds (row1.removeFromLeft (118));
    sourceBox.setBounds (row1.removeFromLeft (115));
    row1.removeFromLeft (8);
    rangesCaption.setBounds (row1.removeFromLeft (96));
    rangesBox.setBounds (row1);
    area.removeFromTop (6);

    auto row2 = area.removeFromTop (26);
    templateCaption.setBounds (row2.removeFromLeft (60));
    templateBox.setBounds (row2.removeFromLeft (146));
    row2.removeFromLeft (4);
    saveTemplateButton.setBounds (row2.removeFromLeft (56));
    row2.removeFromLeft (8);
    wordsCaption.setBounds (row2.removeFromLeft (98));
    takesEditor.setBounds (row2.removeFromRight (42));
    takesCaption.setBounds (row2.removeFromRight (66));
    row2.removeFromRight (8);
    clustersEditor.setBounds (row2.removeFromRight (42));
    clustersCaption.setBounds (row2.removeFromRight (104));
    row2.removeFromRight (8);
    wordsEditor.setBounds (row2);
    area.removeFromTop (4);

    planInfo.setBounds (area.removeFromTop (22));
    const auto scatterWidth = std::max (260, area.getWidth() * 46 / 100);
    area.removeFromLeft (scatterWidth + 12);

    auto actions = area.removeFromBottom (28);
    area.removeFromBottom (6);
    area.removeFromBottom (26); // rangeBarArea
    area.removeFromBottom (6);
    list.setBounds (area);

    // Give "Order by loudness" extra width so its label never crowds the button edges.
    const auto totalW = actions.getWidth();
    const auto orderW = std::max (118, totalW * 24 / 100);
    const auto otherW = (totalW - orderW) / 5;
    mergeButton.setBounds (actions.removeFromLeft (otherW).reduced (2, 0));
    splitButton.setBounds (actions.removeFromLeft (otherW).reduced (2, 0));
    renameButton.setBounds (actions.removeFromLeft (otherW).reduced (2, 0));
    orderButton.setBounds (actions.removeFromLeft (orderW).reduced (2, 0));
    excludeHitButton.setBounds (actions.removeFromLeft (otherW).reduced (2, 0));
    moveHitButton.setBounds (actions.reduced (2, 0));
}

// =====================================================================================================================
// 5. Validate (GUI-54, GUI-59, IMP-08)
ValidatePage::ValidatePage (ImportWizard& w)
    : WizardPage (w)
{
    groupList.setModel (this);
    groupList.setRowHeight (40);
    groupList.setTitle (strings::stepValidate);
    instanceList.setModel (&instanceModel);
    instanceList.setRowHeight (20);
    instanceList.setTitle (strings::stepValidate);
    checkTitle.setFont (theme::font (theme::textLarge, true));
    styleCaption (checkText, theme::textBody, juce::Justification::topLeft);
    caption (actionCaption, strings::tipIssueAction);
    styleCaption (resultLabel, theme::textBody);
    actionBox.setTooltip (strings::tipIssueAction);
    actionBox.setTitle (strings::tipIssueAction);
    againButton.setTooltip (strings::tipRunAgain);
    recommendedButton.setTooltip (strings::tipApplyRecommended);
    showSoundButton.setTooltip (strings::tipShowSound);
    groupByButton.setTooltip (strings::tipGroupBy);
    groupByButton.setClickingTogglesState (true);
    detailsButton.setTooltip (strings::tipTechDetails);
    detailsButton.setClickingTogglesState (true);
    againButton.onClick = [this] { analyseAgain(); };
    recommendedButton.onClick = [this]
    {
        // GUI-59: the recommended fix for every warning; errors always need an explicit choice.
        juce::StringArray seen;
        for (const auto& issue : lastOf (session).issues)
        {
            if (issue.severity == importer::Severity::error || seen.contains (issue.check))
                continue;
            seen.add (issue.check);
            if (const auto* info = importer::findCheck (issue.check); info != nullptr && ! info->actions.isEmpty())
                session.setFix (issue.check, info->actions[0]);
        }
        analyseAgain();
    };
    groupByButton.onClick = [this]
    {
        groupBySound = groupByButton.getToggleState();
        groupByButton.setButtonText (groupBySound ? strings::groupByCheck : strings::groupBySound);
        refresh();
    };
    detailsButton.onClick = [this]
    {
        showDetails = detailsButton.getToggleState();
        showGroup();
    };
    actionBox.onChange = [this]
    {
        const auto row = groupList.getSelectedRow();
        if (! juce::isPositiveAndBelow (row, static_cast<int> (groups.size())))
            return;
        const auto& group = groups[static_cast<size_t> (row)];
        juce::String targetCheck = group.check;
        if (groupBySound && ! group.issues.empty())
        {
            const auto inst =
                juce::jlimit (0, static_cast<int> (group.issues.size()) - 1, instanceList.getSelectedRow());
            targetCheck = group.issues[static_cast<size_t> (inst)]->check;
        }
        const auto index = actionBox.getSelectedId() - 2; // 1 = automatic (the profile's policy)
        session.setFix (targetCheck,
                        juce::isPositiveAndBelow (index, actions.size()) ? actions[index] : juce::String());
        analyseAgain();
    };
    showSoundButton.onClick = [this]
    {
        const auto row = groupList.getSelectedRow();
        const auto instance = instanceList.getSelectedRow();
        if (! juce::isPositiveAndBelow (row, static_cast<int> (groups.size())))
            return;
        const auto& issues = groups[static_cast<size_t> (row)].issues;
        if (issues.empty())
            return;
        openSoundForIssue (
            issues[static_cast<size_t> (juce::jlimit (0, static_cast<int> (issues.size()) - 1, instance))]);
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &groupList, &instanceList, &checkTitle, &checkText, &actionCaption, &resultLabel, &actionBox, &againButton,
             &recommendedButton, &showSoundButton, &groupByButton, &detailsButton })
        addAndMakeVisible (c);
    instanceList.setVisible (false);
}

void ValidatePage::openSoundForIssue (const importer::Issue* issue)
{
    if (issue == nullptr)
        return;
    for (const auto& sound : lastOf (session).sounds)
        if (sound.name == issue->sound || sound.id == issue->sound)
        {
            wizard.setReviewSound (sound.id);
            wizard.showStep (ImportWizard::review); // GUI-54: an issue opens its sound in Review
            return;
        }
}

void ValidatePage::entered()
{
    if (! session.hasResult())
        analyseAgain();
    else
        refresh();
}

void ValidatePage::analyseAgain()
{
    auto progress = wizard.progressCallback();
    wizard.run (
        strings::analysing,
        [progress] (importer::ImportSession& s, std::atomic<bool>& stop) { s.analyse (progress, &stop); }, nullptr);
}

void ValidatePage::refresh()
{
    groups.clear();
    if (session.hasResult())
    {
        const auto& issues = lastOf (session).issues;
        if (! groupBySound)
        {
            juce::StringArray covered;
            for (const auto& info : importer::allChecks())
            {
                covered.add (info.id);
                Group group;
                group.check = info.id;
                for (const auto& issue : issues)
                    if (issue.check == info.id)
                    {
                        group.issues.push_back (&issue);
                        group.blocking = group.blocking || issue.isBlocking();
                        group.error = group.error || issue.severity == importer::Severity::error;
                    }
                if (! group.issues.empty())
                    groups.push_back (std::move (group));
            }
            for (const auto& issue : issues)
                if (! covered.contains (issue.check))
                {
                    covered.add (issue.check);
                    Group group;
                    group.check = issue.check;
                    for (const auto& other : issues)
                        if (other.check == issue.check)
                        {
                            group.issues.push_back (&other);
                            group.blocking = group.blocking || other.isBlocking();
                            group.error = group.error || other.severity == importer::Severity::error;
                        }
                    if (! group.issues.empty())
                        groups.push_back (std::move (group));
                }
        }
        else
        {
            std::map<juce::String, size_t> indexBySound;
            for (const auto& issue : issues)
            {
                const auto key = issue.sound.isNotEmpty() ? issue.sound : juce::String ("(library)");
                auto it = indexBySound.find (key);
                if (it == indexBySound.end())
                {
                    indexBySound[key] = groups.size();
                    Group group;
                    group.check = key;
                    groups.push_back (std::move (group));
                    it = indexBySound.find (key);
                }
                auto& group = groups[it->second];
                group.issues.push_back (&issue);
                group.blocking = group.blocking || issue.isBlocking();
                group.error = group.error || issue.severity == importer::Severity::error;
            }
        }
    }
    const auto& last = lastOf (session);
    resultLabel.setText (! session.hasResult()     ? juce::String()
                         : last.error.isNotEmpty() ? last.error
                         : groups.empty()          ? juce::String (strings::noIssues)
                         : last.blockingIssues > 0
                             ? juce::String (last.blockingIssues) + strings::blockingIssues
                             : juce::String (static_cast<int> (last.issues.size())) + " " + strings::acknowledge,
                         juce::dontSendNotification);
    resultLabel.setColour (juce::Label::textColourId,
                           last.error.isNotEmpty() || last.blockingIssues > 0
                               ? theme::error
                               : (groups.empty() && session.hasResult() ? theme::meterGreen : theme::textSecondary));
    recommendedButton.setEnabled (! groups.empty());
    groupList.setVisible (! groups.empty());
    groupList.updateContent();
    groupList.repaint();
    if (! groups.empty() && ! juce::isPositiveAndBelow (groupList.getSelectedRow(), static_cast<int> (groups.size())))
        groupList.selectRow (0);
    showGroup();
    repaint();
    wizard.updateButtons();
}

void ValidatePage::selectedRowsChanged (int)
{
    showGroup();
}

void ValidatePage::showGroup()
{
    const auto row = groupList.getSelectedRow();
    const auto valid = juce::isPositiveAndBelow (row, static_cast<int> (groups.size()));
    for (juce::Component* c : std::initializer_list<juce::Component*> { &checkTitle, &checkText, &actionCaption,
                                                                        &actionBox, &showSoundButton, &detailsButton })
        c->setVisible (valid);
    instanceList.setVisible (valid && showDetails);
    if (! valid)
        return;
    const auto& group = groups[static_cast<size_t> (row)];
    const auto activeCheck = groupBySound && ! group.issues.empty() ? group.issues.front()->check : group.check;
    const auto* info = importer::findCheck (activeCheck);
    if (! groupBySound)
    {
        checkTitle.setText (group.check + "  " + (info != nullptr ? info->title : juce::String()),
                            juce::dontSendNotification);
        juce::String summaryText = info != nullptr ? info->explanation : juce::String();
        if (! showDetails && ! group.issues.empty())
            summaryText << "\n"
                        << juce::String (static_cast<int> (group.issues.size())) << " finding"
                        << (group.issues.size() == 1 ? "" : "s") << "  (" << strings::techDetails
                        << " to inspect per-file measurements)";
        checkText.setText (summaryText, juce::dontSendNotification);
    }
    else
    {
        checkTitle.setText (group.check + "  (" + juce::String (static_cast<int> (group.issues.size())) + ")",
                            juce::dontSendNotification);
        juce::StringArray checksFound;
        for (const auto* issue : group.issues)
            checksFound.addIfNotAlreadyThere (issue->check);
        juce::StringArray lines;
        for (const auto& cid : checksFound)
        {
            const auto* ci = importer::findCheck (cid);
            lines.add (cid + (ci != nullptr ? " - " + ci->title : juce::String()));
        }
        checkText.setText (lines.joinIntoString ("\n"), juce::dontSendNotification);
    }
    actions = info != nullptr ? info->actions : juce::StringArray();
    const bool activeIsError = info != nullptr && info->severity == importer::Severity::error;
    if (! activeIsError)
        actions.addIfNotAlreadyThere ("acknowledge");
    actionBox.clear (juce::dontSendNotification);
    actionBox.addItem (activeIsError || actions.isEmpty() ? juce::String ("-")
                                                          : "Automatic (" + importer::describeAction (actions[0]) + ")",
                       1);
    for (int i = 0; i < actions.size(); ++i)
        actionBox.addItem (importer::describeAction (actions[i]) + (i == 0 ? " (recommended)" : ""), i + 2);
    const auto fix = session.profile.fixes.find (activeCheck);
    actionBox.setSelectedId (fix != session.profile.fixes.end() ? std::max (1, actions.indexOf (fix->second) + 2) : 1,
                             juce::dontSendNotification);
    instanceList.updateContent();
    instanceList.repaint();
}

bool ValidatePage::canContinue (juce::String& why)
{
    if (! session.hasResult())
    {
        why = strings::analysing;
        return false;
    }
    const auto& last = lastOf (session);
    if (last.error.isNotEmpty())
    {
        why = last.error;
        return false;
    }
    if (last.blockingIssues > 0)
    {
        why = juce::String (last.blockingIssues) + strings::blockingIssues;
        return false;
    }
    return true;
}

juce::String ValidatePage::summary() const
{
    return resultLabel.getText();
}

int ValidatePage::getNumRows()
{
    return static_cast<int> (groups.size());
}

void ValidatePage::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, static_cast<int> (groups.size())))
        return;
    const auto& group = groups[static_cast<size_t> (row)];
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.2f));
    // Severity: red = needs a decision, yellow = warning, green = resolved (GUI-54).
    g.setColour (group.blocking ? theme::error : (group.error ? theme::meterGreen : theme::warning));
    g.fillEllipse (8.0f, static_cast<float> (height) * 0.5f - 5.0f, 10.0f, 10.0f);
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textBody, true));
    if (! groupBySound)
    {
        const auto* info = importer::findCheck (group.check);
        g.drawText (group.check + "  " + (info != nullptr ? info->title : juce::String()) + "  (" +
                        juce::String (static_cast<int> (group.issues.size())) + ")",
                    26, 2, width - 30, height / 2, juce::Justification::centredLeft, true);
        g.setColour (theme::textSecondary);
        g.setFont (theme::font (theme::textSmall));
        const auto action = group.issues.front()->action;
        g.drawText (action.isNotEmpty() ? importer::describeAction (action)
                                        : juce::String (strings::tipIssueAction) + "?",
                    26, height / 2, width - 30, height / 2 - 2, juce::Justification::centredLeft, true);
    }
    else
    {
        g.drawText (group.check + "  (" + juce::String (static_cast<int> (group.issues.size())) + ")", 26, 2,
                    width - 30, height / 2, juce::Justification::centredLeft, true);
        juce::StringArray checksFound;
        for (const auto* issue : group.issues)
            checksFound.addIfNotAlreadyThere (issue->check);
        g.setColour (theme::textSecondary);
        g.setFont (theme::font (theme::textSmall));
        g.drawText (checksFound.joinIntoString (", "), 26, height / 2, width - 30, height / 2 - 2,
                    juce::Justification::centredLeft, true);
    }
}

int ValidatePage::InstanceModel::getNumRows()
{
    const auto row = page.groupList.getSelectedRow();
    return juce::isPositiveAndBelow (row, static_cast<int> (page.groups.size()))
               ? std::min (500, static_cast<int> (page.groups[static_cast<size_t> (row)].issues.size()))
               : 0;
}

void ValidatePage::InstanceModel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto group = page.groupList.getSelectedRow();
    if (! juce::isPositiveAndBelow (group, static_cast<int> (page.groups.size())))
        return;
    const auto& issues = page.groups[static_cast<size_t> (group)].issues;
    if (! juce::isPositiveAndBelow (row, static_cast<int> (issues.size())))
        return;
    const auto& issue = *issues[static_cast<size_t> (row)];
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.2f));
    juce::StringArray where;
    if (page.groupBySound)
        where.add (issue.check);
    for (const auto& part :
         { issue.sound, issue.layer >= 0 ? "L" + juce::String (issue.layer + 1) : juce::String(),
           issue.rr >= 0 ? "RR" + juce::String (issue.rr + 1) : juce::String(), issue.mic, issue.file })
        if (part.isNotEmpty())
            where.add (part);
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textSmall));
    g.drawText (where.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 ")) + "   " + issue.message, 6, 0, width - 8,
                height, juce::Justification::centredLeft, true);
}

void ValidatePage::InstanceModel::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    const auto group = page.groupList.getSelectedRow();
    if (! juce::isPositiveAndBelow (group, static_cast<int> (page.groups.size())))
        return;
    const auto& issues = page.groups[static_cast<size_t> (group)].issues;
    if (juce::isPositiveAndBelow (row, static_cast<int> (issues.size())))
        page.openSoundForIssue (issues[static_cast<size_t> (row)]);
}

void ValidatePage::paint (juce::Graphics& g)
{
    if (! groups.empty() || ! session.hasResult())
        return;
    const auto& last = lastOf (session);
    if (last.error.isNotEmpty())
        return;
    auto body = getLocalBounds().withTrimmedTop (36);
    const auto card = body.withSizeKeepingCentre (std::min (body.getWidth() - 32, 460), 96).toFloat();
    theme::drawWell (g, card, 8.0f);
    g.setColour (theme::meterGreen.withAlpha (0.45f));
    g.drawRoundedRectangle (card, 8.0f, 1.0f);
    g.setColour (theme::meterGreen);
    g.setFont (theme::font (theme::textLarge, true));
    g.drawText (juce::String::fromUTF8 ("\xe2\x9c\x93  ") + strings::noIssues,
                card.reduced (16.0f, 12.0f).removeFromTop (32.0f), juce::Justification::centred);
    g.setColour (theme::textSecondary);
    g.setFont (theme::font (theme::textBody));
    g.drawText ("All scanned audio files passed validation. Click Next to analyse.",
                card.reduced (16.0f, 12.0f).withTrimmedTop (36.0f), juce::Justification::centred);
}

void ValidatePage::resized()
{
    auto area = getLocalBounds();
    auto top = area.removeFromTop (28);
    againButton.setBounds (top.removeFromLeft (115));
    top.removeFromLeft (6);
    recommendedButton.setBounds (top.removeFromLeft (185));
    top.removeFromLeft (6);
    groupByButton.setBounds (top.removeFromLeft (90));
    top.removeFromLeft (10);
    resultLabel.setBounds (top);
    area.removeFromTop (8);
    groupList.setBounds (area.removeFromLeft (std::min (420, area.getWidth() * 44 / 100)));
    area.removeFromLeft (16);
    checkTitle.setBounds (area.removeFromTop (26));
    checkText.setBounds (area.removeFromTop (64));
    auto action = area.removeFromTop (26);
    actionCaption.setBounds (action.removeFromLeft (120));
    detailsButton.setBounds (action.removeFromRight (126));
    action.removeFromRight (6);
    showSoundButton.setBounds (action.removeFromRight (96));
    action.removeFromRight (6);
    actionBox.setBounds (action);
    area.removeFromTop (8);
    instanceList.setBounds (area);
}

// =====================================================================================================================
// 6. Analyse: what was measured (§6.9) and which mics each sound has (MIC-11).
AnalysePage::AnalysePage (ImportWizard& w)
    : WizardPage (w)
{
    list.setModel (this);
    list.setRowHeight (44);
    list.setTitle (strings::stepAnalyse);
    styleCaption (header, theme::textBody);
    addAndMakeVisible (list);
    addAndMakeVisible (header);
    refresh();
}

void AnalysePage::refresh()
{
    const auto& last = lastOf (session);
    juce::String text;
    if (session.hasResult() && last.error.isEmpty())
        text << last.library.name << juce::String::fromUTF8 (" \xc2\xb7 ")
             << juce::String (static_cast<int> (last.sounds.size())) << " sounds"
             << juce::String::fromUTF8 (" \xc2\xb7 ") << juce::String (last.library.sampleRate, 0) << " Hz"
             << juce::String::fromUTF8 (" \xc2\xb7 ") << strings::refMic << ": " << last.library.referenceMic
             << juce::String::fromUTF8 (" \xc2\xb7 ") << juce::String (last.stats.hitsExcluded) << " hits left out";
    header.setText (text, juce::dontSendNotification);
    list.updateContent();
    list.repaint();
}

int AnalysePage::getNumRows()
{
    return session.hasResult() ? static_cast<int> (lastOf (session).sounds.size()) : 0;
}

void AnalysePage::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto& last = lastOf (session);
    if (! juce::isPositiveAndBelow (row, static_cast<int> (last.sounds.size())))
        return;
    const auto& s = last.sounds[static_cast<size_t> (row)];
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.2f));
    int takes = 0;
    for (const auto& layer : s.layers)
        takes = std::max (takes, static_cast<int> (layer.rr.size()));
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textBody, true));
    g.drawText (s.name, 6, 2, 220, height / 2, juce::Justification::centredLeft, true);
    g.setColour (theme::textSecondary);
    g.setFont (theme::font (theme::textSmall));
    g.drawText (s.category + "   " + juce::String (static_cast<int> (s.layers.size())) + " layers x " +
                    juce::String (takes) + " takes",
                230, 2, width - 236, height / 2, juce::Justification::centredLeft, true);
    // Per library mic: trim, offset, polarity, confidence; "-" where the sound has no such mic (MIC-11).
    juce::StringArray mics;
    for (const auto& mic : last.library.mics)
    {
        const auto it = s.calibration.find (mic.id);
        if (! s.mics.contains (mic.id) || it == s.calibration.end())
            mics.add (mic.shortName + " -");
        else
            mics.add (mic.shortName + " " + juce::String (it->second.trimDb, 1) + " dB " +
                      juce::String (it->second.alignSamples, 1) + " smp" + (it->second.polarity < 0 ? " inv" : "") +
                      " (" + juce::String (it->second.alignConfidence, 2) + ")");
    }
    g.drawText (mics.joinIntoString ("   "), 6, height / 2, width - 12, height / 2 - 2,
                juce::Justification::centredLeft, true);
}

void AnalysePage::listBoxItemDoubleClicked (int row, const juce::MouseEvent&)
{
    const auto& last = lastOf (session);
    if (juce::isPositiveAndBelow (row, static_cast<int> (last.sounds.size())))
    {
        wizard.setReviewSound (last.sounds[static_cast<size_t> (row)].id);
        wizard.showStep (ImportWizard::review);
    }
}

void AnalysePage::paint (juce::Graphics&) {}

void AnalysePage::resized()
{
    auto area = getLocalBounds();
    header.setBounds (area.removeFromTop (22));
    area.removeFromTop (6);
    list.setBounds (area);
}

// =====================================================================================================================
// 7. Review (GUI-55, MIC-11): Sound x Mic matrix, listen per hit and mic, overlay of the mics,
//    edit per-mic trim / offset / polarity / confidence and per-hit corrections.
namespace
{
int reviewMatrixColWidth (int totalWidth, int numMics)
{
    if (numMics <= 0)
        return 0;
    return juce::jlimit (14, 24, (totalWidth - 116) / numMics);
}

int reviewMatrixNameWidth (int totalWidth, int numMics)
{
    return std::max (80, totalWidth - numMics * reviewMatrixColWidth (totalWidth, numMics) - 6);
}

class ReviewMicRow final : public juce::Component
{
public:
    ReviewMicRow (importer::ImportSession& s, const library::SoundDefinition& sound, const library::MicDefinition& mic,
                  int micIndex, std::function<void (int solo)> play, std::function<void()> changed)
        : trim (ValueControl::Style::bar)
        , offset (ValueControl::Style::bar)
        , confidence (ValueControl::Style::bar)
    {
        const auto& cal = sound.calibration.at (mic.id);
        auto overrideOf = [&s, id = sound.id] (const juce::String& path, float fallback)
        {
            const auto it = s.overrides.find (id);
            if (it == s.overrides.end())
                return fallback;
            const auto v = it->second.getProperty (juce::Identifier (path), {});
            return v.isVoid() ? fallback : static_cast<float> (v);
        };
        const auto base = "calibration/" + mic.id + "/";
        label.setText (mic.shortName + "  " + mic.name, juce::dontSendNotification);
        styleCaption (label, theme::textBody);
        label.setColour (juce::Label::textColourId, theme::textPrimary);
        FunctionSource::Spec trimSpec;
        trimSpec.name = strings::trimLabel;
        trimSpec.range = { -18.0f, 18.0f, 0.1f };
        trimSpec.defaultValue = cal.trimDb;
        trimSpec.bipolar = true;
        trimSpec.get = [overrideOf, base, value = cal.trimDb] { return overrideOf (base + "trimDb", value); };
        trimSpec.set = [&s, id = sound.id, base, changed] (float v)
        {
            s.setOverride (id, base + "trimDb", static_cast<double> (v));
            changed();
        };
        trimSpec.toText = [] (float v) { return juce::String (v, 1) + " dB"; };
        trim.setSource (std::make_unique<FunctionSource> (std::move (trimSpec)));
        trim.setLabel (strings::trimLabel);
        trim.setTooltip (strings::tipReviewTrim);

        FunctionSource::Spec offsetSpec;
        offsetSpec.name = strings::offsetLabel;
        offsetSpec.range = { -480.0f, 480.0f, 0.01f };
        offsetSpec.defaultValue = static_cast<float> (cal.alignSamples);
        offsetSpec.bipolar = true;
        offsetSpec.get = [overrideOf, base, value = static_cast<float> (cal.alignSamples)]
        { return overrideOf (base + "alignSamples", value); };
        offsetSpec.set = [&s, id = sound.id, base, changed] (float v)
        {
            s.setOverride (id, base + "alignSamples", static_cast<double> (v));
            changed();
        };
        offsetSpec.toText = [] (float v) { return juce::String (v, 2) + " smp"; };
        offset.setSource (std::make_unique<FunctionSource> (std::move (offsetSpec)));
        offset.setLabel (strings::offsetLabel);
        offset.setTooltip (strings::tipReviewOffset);

        FunctionSource::Spec confSpec;
        confSpec.name = strings::confidence;
        confSpec.range = { 0.0f, 1.0f, 0.01f };
        confSpec.defaultValue = cal.alignConfidence;
        confSpec.get = [overrideOf, base, value = cal.alignConfidence]
        { return overrideOf (base + "alignConfidence", value); };
        confSpec.set = [&s, id = sound.id, base, changed] (float v)
        {
            s.setOverride (id, base + "alignConfidence", static_cast<double> (v));
            changed();
        };
        confSpec.toText = [] (float v) { return juce::String (v, 2); };
        confidence.setSource (std::make_unique<FunctionSource> (std::move (confSpec)));
        confidence.setLabel ("Conf");
        confidence.setTooltip (strings::tipReviewConfidence);

        polarity.setButtonText (strings::polarityShort);
        polarity.setClickingTogglesState (true);
        polarity.setToggleState (overrideOf (base + "polarity", static_cast<float> (cal.polarity)) < 0.0f,
                                 juce::dontSendNotification);
        polarity.setTooltip (strings::tipReviewPolarity);
        polarity.onClick = [this, &s, id = sound.id, base, changed]
        {
            s.setOverride (id, base + "polarity", polarity.getToggleState() ? -1 : 1);
            changed();
        };
        solo.setButtonText (strings::play);
        solo.setTooltip (strings::tipPlayHit);
        solo.onClick = [play, micIndex] { play (micIndex); };
        for (juce::Component* c :
             std::initializer_list<juce::Component*> { &label, &trim, &offset, &confidence, &polarity, &solo })
            addAndMakeVisible (c);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 2);
        label.setBounds (r.removeFromLeft (124));
        solo.setBounds (r.removeFromRight (46));
        r.removeFromRight (4);
        polarity.setBounds (r.removeFromRight (28));
        r.removeFromRight (4);
        confidence.setBounds (r.removeFromRight (76));
        r.removeFromRight (4);
        const auto half = r.getWidth() / 2;
        trim.setBounds (r.removeFromLeft (half).reduced (2, 0));
        offset.setBounds (r.reduced (2, 0));
    }

private:
    juce::Label label;
    ValueControl trim, offset, confidence;
    juce::TextButton polarity, solo;
};
} // namespace

ReviewPage::ReviewPage (ImportWizard& w)
    : WizardPage (w)
{
    list.setModel (this);
    list.setRowHeight (22);
    list.setTitle (strings::soundsLabel);
    matrixHeader.setInterceptsMouseClicks (false, false);
    soundTitle.setFont (theme::font (theme::textLarge, true));
    styleCaption (soundInfo, theme::textSmall);
    caption (hitCorrLabel, strings::hitCorrectionTitle);
    hitCorrMicBox.setTooltip (strings::tipHitCorrection);
    hitCorrMicBox.setTitle (strings::hitCorrectionTitle);
    hitCorrMicBox.onChange = [this] { refreshHitCorrection(); };
    hitCorrOffset.setLabel (strings::hitOffsetLabel);
    hitCorrOffset.setTooltip (strings::tipHitCorrection);
    hitCorrGain.setLabel (strings::hitGainLabel);
    hitCorrGain.setTooltip (strings::tipHitCorrection);
    hitCorrDc.setLabel (strings::hitDcLabel);
    hitCorrDc.setTooltip (strings::tipHitCorrection);
    hitCorrPolarity.setClickingTogglesState (true);
    hitCorrPolarity.setTooltip (strings::tipReviewPolarity);

    layerBox.setTooltip (strings::tipAlignLayer);
    layerBox.setTitle (strings::layer);
    takeBox.setTooltip (strings::tipAlignTake);
    takeBox.setTitle (strings::take);
    layerBox.onChange = [this]
    {
        takeBox.clear (juce::dontSendNotification);
        if (const auto* s = current())
            if (const auto l = layerBox.getSelectedId() - 1;
                juce::isPositiveAndBelow (l, static_cast<int> (s->layers.size())))
                for (size_t r = 0; r < s->layers[static_cast<size_t> (l)].rr.size(); ++r)
                    takeBox.addItem (strings::take + juce::String (" ") + juce::String (static_cast<int> (r) + 1),
                                     static_cast<int> (r) + 1);
        takeBox.setSelectedId (1, juce::dontSendNotification);
        refreshHitCorrection();
        repaint();
    };
    takeBox.onChange = [this]
    {
        refreshHitCorrection();
        repaint();
    };
    playButton.setTooltip (strings::tipPlayHit);
    playButton.onClick = [this]
    {
        if (loaded != nullptr)
            wizard.getContext().processor.getPreviews().previewLoaded (loaded, layerBox.getSelectedId() - 1,
                                                                       takeBox.getSelectedId() - 1, -1);
    };
    resetButton.setTooltip (strings::tipResetSound);
    resetButton.onClick = [this]
    {
        if (const auto* s = current())
            session.clearOverrides (s->id);
        rebuildMics();
        refreshHitCorrection();
        load();
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &list, &matrixHeader, &soundTitle, &soundInfo, &layerBox, &takeBox, &playButton, &resetButton,
             &hitCorrLabel, &hitCorrMicBox, &hitCorrOffset, &hitCorrGain, &hitCorrDc, &hitCorrPolarity })
        addAndMakeVisible (c);
}

ReviewPage::~ReviewPage()
{
    loader.removeAllJobs (true, 10000);
}

void ReviewPage::entered()
{
    list.updateContent();
    const auto& sounds = lastOf (session).sounds;
    int row = 0;
    for (size_t i = 0; i < sounds.size(); ++i)
        if (sounds[i].id == wizard.getReviewSound())
            row = static_cast<int> (i);
    if (! sounds.empty())
        list.selectRow (row);
    repaint();
}

void ReviewPage::refresh()
{
    list.updateContent();
    repaint();
}

const library::SoundDefinition* ReviewPage::current() const
{
    const auto& sounds = lastOf (session).sounds;
    const auto row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, static_cast<int> (sounds.size())) ? &sounds[static_cast<size_t> (row)]
                                                                            : nullptr;
}

void ReviewPage::selectedRowsChanged (int)
{
    const auto* s = current();
    if (s == nullptr)
        return;
    wizard.setReviewSound (s->id);
    soundTitle.setText (s->name, juce::dontSendNotification);
    int takes = 0;
    for (const auto& layer : s->layers)
        takes += static_cast<int> (layer.rr.size());
    soundInfo.setText (s->category + "   " + juce::String (static_cast<int> (s->layers.size())) + " layers, " +
                           juce::String (takes) + " hits   " + strings::availability + ": " +
                           s->mics.joinIntoString (" "),
                       juce::dontSendNotification);
    hitCorrMicBox.clear (juce::dontSendNotification);
    const auto& lib = lastOf (session).library;
    for (int m = 0; m < s->mics.size(); ++m)
    {
        const auto* micDef = lib.findMic (s->mics[m]);
        hitCorrMicBox.addItem (micDef != nullptr ? micDef->shortName : s->mics[m], m + 1);
    }
    if (s->mics.size() > 0)
        hitCorrMicBox.setSelectedId (1, juce::dontSendNotification);

    layerBox.clear (juce::dontSendNotification);
    for (size_t l = 0; l < s->layers.size(); ++l)
        layerBox.addItem ("L" + juce::String (static_cast<int> (l) + 1) + " " + s->layers[l].name + "  (" +
                              juce::String (s->layers[l].velLo) + "-" + juce::String (s->layers[l].velHi) + ")",
                          static_cast<int> (l) + 1);
    layerBox.setSelectedId (static_cast<int> (s->layers.size()), juce::sendNotificationSync); // the loudest
    rebuildMics();
    refreshHitCorrection();
    load();
}

void ReviewPage::rebuildMics()
{
    micRows.clear();
    const auto* s = current();
    if (s == nullptr)
        return;
    const auto& lib = lastOf (session).library;
    int index = 0;
    for (const auto& micId : s->mics)
    {
        const auto* mic = lib.findMic (micId);
        if (mic == nullptr || s->calibration.count (micId) == 0)
        {
            ++index;
            continue;
        }
        auto row = std::make_unique<ReviewMicRow> (
            session, *s, *mic, index,
            [this] (int solo)
            {
                if (loaded != nullptr)
                    wizard.getContext().processor.getPreviews().previewLoaded (loaded, layerBox.getSelectedId() - 1,
                                                                               takeBox.getSelectedId() - 1, solo);
            },
            [safe = juce::Component::SafePointer<ReviewPage> (this)]
            {
                if (safe != nullptr)
                    safe->load();
            });
        addAndMakeVisible (*row);
        micRows.push_back (std::move (row));
        ++index;
    }
    resized();
}

void ReviewPage::refreshHitCorrection()
{
    const auto* s = current();
    const auto l = layerBox.getSelectedId() - 1;
    const auto r = takeBox.getSelectedId() - 1;
    const auto m = hitCorrMicBox.getSelectedId() - 1;
    const bool valid = s != nullptr && juce::isPositiveAndBelow (l, static_cast<int> (s->layers.size())) &&
                       juce::isPositiveAndBelow (r, static_cast<int> (s->layers[static_cast<size_t> (l)].rr.size())) &&
                       juce::isPositiveAndBelow (m, s->mics.size());
    for (juce::Component* c : std::initializer_list<juce::Component*> { &hitCorrMicBox, &hitCorrOffset, &hitCorrGain,
                                                                        &hitCorrDc, &hitCorrPolarity })
        c->setEnabled (valid);
    if (! valid)
        return;

    const auto micId = s->mics[m];
    const auto& hit = s->layers[static_cast<size_t> (l)].rr[static_cast<size_t> (r)];
    library::HitCorrection baseline;
    if (const auto it = hit.corrections.find (micId); it != hit.corrections.end())
        baseline = it->second;

    const auto soundId = s->id;
    const auto base = "layers/" + juce::String (l) + "/rr/" + juce::String (r) + "/corrections/" + micId + "/";
    auto overrideOf = [this, soundId] (const juce::String& path, float fallback) -> float
    {
        const auto it = session.overrides.find (soundId);
        if (it == session.overrides.end())
            return fallback;
        const auto v = it->second.getProperty (juce::Identifier (path), {});
        return v.isVoid() ? fallback : static_cast<float> (v);
    };
    auto changed = [safe = juce::Component::SafePointer<ReviewPage> (this)]
    {
        if (safe != nullptr)
            safe->load();
    };

    FunctionSource::Spec offSpec;
    offSpec.name = strings::hitOffsetLabel;
    offSpec.range = { -480.0f, 480.0f, 0.1f };
    offSpec.defaultValue = static_cast<float> (baseline.startOffset);
    offSpec.bipolar = true;
    offSpec.get = [overrideOf, base, value = static_cast<float> (baseline.startOffset)]
    { return overrideOf (base + "startOffset", value); };
    offSpec.set = [this, soundId, base, changed] (float v)
    {
        session.setOverride (soundId, base + "startOffset", static_cast<double> (v));
        session.setOverride (soundId, base + "by", juce::String ("user"));
        changed();
    };
    offSpec.toText = [] (float v) { return juce::String (v, 1) + " smp"; };
    hitCorrOffset.setSource (std::make_unique<FunctionSource> (std::move (offSpec)));

    FunctionSource::Spec gainSpec;
    gainSpec.name = strings::hitGainLabel;
    gainSpec.range = { -12.0f, 12.0f, 0.1f };
    gainSpec.defaultValue = baseline.gainDb;
    gainSpec.bipolar = true;
    gainSpec.get = [overrideOf, base, value = baseline.gainDb] { return overrideOf (base + "gainDb", value); };
    gainSpec.set = [this, soundId, base, changed] (float v)
    {
        session.setOverride (soundId, base + "gainDb", static_cast<double> (v));
        session.setOverride (soundId, base + "by", juce::String ("user"));
        changed();
    };
    gainSpec.toText = [] (float v) { return juce::String (v, 1) + " dB"; };
    hitCorrGain.setSource (std::make_unique<FunctionSource> (std::move (gainSpec)));

    FunctionSource::Spec dcSpec;
    dcSpec.name = strings::hitDcLabel;
    dcSpec.range = { -0.5f, 0.5f, 0.001f };
    dcSpec.defaultValue = baseline.dc;
    dcSpec.bipolar = true;
    dcSpec.get = [overrideOf, base, value = baseline.dc] { return overrideOf (base + "dc", value); };
    dcSpec.set = [this, soundId, base, changed] (float v)
    {
        session.setOverride (soundId, base + "dc", static_cast<double> (v));
        session.setOverride (soundId, base + "by", juce::String ("user"));
        changed();
    };
    dcSpec.toText = [] (float v) { return juce::String (v, 3); };
    hitCorrDc.setSource (std::make_unique<FunctionSource> (std::move (dcSpec)));

    hitCorrPolarity.setToggleState (overrideOf (base + "polarity", static_cast<float> (baseline.polarity)) < 0.0f,
                                    juce::dontSendNotification);
    hitCorrPolarity.onClick = [this, soundId, base, changed]
    {
        session.setOverride (soundId, base + "polarity", hitCorrPolarity.getToggleState() ? -1 : 1);
        session.setOverride (soundId, base + "by", juce::String ("user"));
        changed();
    };
}

void ReviewPage::load()
{
    // The sound as it will be written: the measured values plus the user's edits, straight from the source files.
    const auto* s = current();
    if (s == nullptr)
        return;
    auto definition = *s;
    if (const auto it = session.overrides.find (s->id); it != session.overrides.end())
    {
        definition.overrides = it->second;
        library::manifest::applyOverrides (definition);
    }
    const auto library = lastOf (session).library;
    const auto root = session.sourceFolder;
    const auto ticket = ++loadTicket;
    loader.addJob (
        [definition, library, root, ticket, safe = juce::Component::SafePointer<ReviewPage> (this)]
        {
            juce::AudioFormatManager formats;
            importer::registerImportFormats (formats);
            engine::SoundData::Ptr sound;
            engine::loadSound (root, library, definition, formats, sound);
            juce::MessageManager::callAsync (
                [safe, sound, ticket]
                {
                    if (safe == nullptr || ticket != safe->loadTicket.load())
                        return;
                    safe->loaded = sound;
                    safe->repaint();
                });
        });
}

int ReviewPage::getNumRows()
{
    return session.hasResult() ? static_cast<int> (lastOf (session).sounds.size()) : 0;
}

void ReviewPage::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    const auto& last = lastOf (session);
    const auto& sounds = last.sounds;
    if (! juce::isPositiveAndBelow (row, static_cast<int> (sounds.size())))
        return;
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.25f));
    const auto& s = sounds[static_cast<size_t> (row)];
    const auto numMics = static_cast<int> (last.library.mics.size());
    const auto nameW = reviewMatrixNameWidth (width, numMics);
    const auto colW = reviewMatrixColWidth (width, numMics);

    g.setColour (session.overrides.count (s.id) > 0 ? theme::accent : theme::textPrimary);
    g.setFont (theme::font (theme::textBody));
    g.drawText (s.name, 6, 0, nameW - 8, height, juce::Justification::centredLeft, true);

    // Sound x Mic availability matrix dots (MIC-11 / GUI-55).
    for (int m = 0; m < numMics; ++m)
    {
        const auto& mic = last.library.mics[static_cast<size_t> (m)];
        const auto cx = static_cast<float> (nameW + m * colW + colW / 2);
        const auto cy = static_cast<float> (height) * 0.5f;
        if (s.mics.contains (mic.id))
        {
            const auto col =
                ! mic.colour.isTransparent() ? mic.colour : theme::micFallback[static_cast<size_t> (m) % 8];
            g.setColour (col);
            g.fillEllipse (cx - 3.5f, cy - 3.5f, 7.0f, 7.0f);
        }
        else
        {
            g.setColour (theme::textSecondary.withAlpha (0.4f));
            g.drawHorizontalLine (juce::roundToInt (cy), cx - 3.0f, cx + 3.0f);
        }
    }
}

juce::Rectangle<int> ReviewPage::waveArea() const
{
    auto area = getLocalBounds().withTrimmedLeft (276);
    area.removeFromTop (26 + 18 + 32 + static_cast<int> (micRows.size()) * 30 + 38);
    return area;
}

void ReviewPage::paint (juce::Graphics& g)
{
    // Sound x Mic matrix column header (MIC-11).
    if (session.hasResult())
    {
        const auto hdr = matrixHeader.getBounds();
        const auto& mics = lastOf (session).library.mics;
        const auto numMics = static_cast<int> (mics.size());
        const auto nameW = reviewMatrixNameWidth (hdr.getWidth(), numMics);
        const auto colW = reviewMatrixColWidth (hdr.getWidth(), numMics);
        g.setColour (theme::textSecondary);
        g.setFont (theme::font (theme::textSmall, true));
        g.drawText (strings::soundsLabel, hdr.getX() + 6, hdr.getY(), nameW - 8, hdr.getHeight(),
                    juce::Justification::centredLeft);
        for (int m = 0; m < numMics; ++m)
        {
            const auto& mic = mics[static_cast<size_t> (m)];
            const auto col =
                ! mic.colour.isTransparent() ? mic.colour : theme::micFallback[static_cast<size_t> (m) % 8];
            g.setColour (col);
            g.drawText (mic.shortName.substring (0, 3), hdr.getX() + nameW + m * colW, hdr.getY(), colW,
                        hdr.getHeight(), juce::Justification::centred, false);
        }
        g.setColour (theme::line);
        g.drawHorizontalLine (hdr.getBottom() - 1, static_cast<float> (hdr.getX()),
                              static_cast<float> (hdr.getRight()));
    }

    // Overlay of the first 30 ms after the onset of every mic, as the engine plays them (GUI-55, Align-view style).
    const auto area = waveArea();
    g.setColour (theme::bg0);
    g.fillRect (area);
    if (loaded == nullptr || loaded->layers.empty() || area.getWidth() < 20)
        return;
    const auto l = juce::jlimit (0, static_cast<int> (loaded->layers.size()) - 1, layerBox.getSelectedId() - 1);
    const auto& layer = loaded->layers[static_cast<size_t> (l)];
    if (layer.rr.empty())
        return;
    const auto& hit = layer.rr[static_cast<size_t> (
        juce::jlimit (0, static_cast<int> (layer.rr.size()) - 1, takeBox.getSelectedId() - 1))];
    const auto window = 0.032 * hit.sampleRate;
    const auto pre = 0.002 * hit.sampleRate;
    const auto ref =
        static_cast<size_t> (juce::jlimit (0, static_cast<int> (loaded->mics.size()) - 1, loaded->referenceMic));
    const auto refOrigin = hit.mics[ref].correctionOffset + loaded->mics[ref].alignSamples;
    float peak = 1.0e-6f;
    for (size_t m = 0; m < loaded->mics.size(); ++m)
        if (hit.mics[m].present)
            peak = std::max (peak, hit.mics[m].peakMagnitude() * loaded->mics[m].trimGain);
    const auto mid = static_cast<float> (area.getCentreY());
    const auto half = static_cast<float> (area.getHeight()) * 0.45f;
    for (size_t m = 0; m < loaded->mics.size(); ++m)
    {
        const auto& mic = hit.mics[m];
        if (! mic.present)
            continue;
        const auto origin =
            mic.correctionOffset + loaded->mics[m].alignSamples - refOrigin + static_cast<double> (hit.onset) - pre;
        const auto gain =
            loaded->mics[m].trimGain * static_cast<float> (loaded->mics[m].polarity) * mic.correctionGain / peak;
        juce::Path path;
        for (int x = 0; x < area.getWidth(); ++x)
        {
            const auto position = origin + window * x / area.getWidth();
            const auto i = static_cast<juce::int64> (std::floor (position));
            const auto v = i >= 0 && i < mic.length ? mic.sample (0, i) * gain : 0.0f;
            const auto p =
                juce::Point<float> (static_cast<float> (area.getX() + x), mid - juce::jlimit (-1.0f, 1.0f, v) * half);
            if (x == 0)
                path.startNewSubPath (p);
            else
                path.lineTo (p);
        }
        const auto& definition = lastOf (session).library;
        const auto* micDef = definition.findMic (loaded->mics[m].id);
        g.setColour (micDef != nullptr && ! micDef->colour.isTransparent() ? micDef->colour
                                                                           : theme::micFallback[m % 8]);
        g.strokePath (path, juce::PathStrokeType (1.3f));
    }
    g.setColour (theme::textSecondary.withAlpha (0.5f));
    g.drawVerticalLine (area.getX() + juce::roundToInt (pre / window * area.getWidth()),
                        static_cast<float> (area.getY()), static_cast<float> (area.getBottom()));
}

void ReviewPage::resized()
{
    auto area = getLocalBounds();
    auto left = area.removeFromLeft (260);
    matrixHeader.setBounds (left.removeFromTop (22));
    list.setBounds (left);
    area.removeFromLeft (16);
    soundTitle.setBounds (area.removeFromTop (26));
    soundInfo.setBounds (area.removeFromTop (18));
    auto controls = area.removeFromTop (32).reduced (0, 3);
    layerBox.setBounds (controls.removeFromLeft (200));
    controls.removeFromLeft (6);
    takeBox.setBounds (controls.removeFromLeft (96));
    controls.removeFromLeft (6);
    playButton.setBounds (controls.removeFromLeft (86));
    resetButton.setBounds (controls.removeFromRight (146));
    for (auto& row : micRows)
        row->setBounds (area.removeFromTop (30));
    area.removeFromTop (4);
    auto corr = area.removeFromTop (28).reduced (0, 2);
    hitCorrLabel.setBounds (corr.removeFromLeft (98));
    hitCorrMicBox.setBounds (corr.removeFromLeft (82));
    corr.removeFromLeft (6);
    hitCorrPolarity.setBounds (corr.removeFromRight (28));
    corr.removeFromRight (6);
    const auto third = corr.getWidth() / 3;
    hitCorrOffset.setBounds (corr.removeFromLeft (third).reduced (2, 0));
    hitCorrGain.setBounds (corr.removeFromLeft (third).reduced (2, 0));
    hitCorrDc.setBounds (corr.reduced (2, 0));
}

// =====================================================================================================================
// 8. Write (GUI-56, IMP-11..13)
WritePage::WritePage (ImportWizard& w)
    : WizardPage (w)
{
    caption (modeCaption, strings::outputModeLabel);
    caption (targetCaption, strings::targetFolder);
    caption (rateCaption, strings::sampleRateLabel);
    caption (formatLabel, strings::formatNote);
    caption (estimateLabel, {});
    styleCaption (resultLabel, theme::textLarge);
    targetLabel.setFont (theme::font (theme::textBody, true));
    modeBox.addItemList ({ strings::outputReference, strings::outputConsolidate }, 1);
    modeBox.setTooltip (strings::tipOutputMode);
    modeBox.setTitle (strings::outputModeLabel);
    modeBox.onChange = [this]
    {
        session.profile.outputMode =
            modeBox.getSelectedId() == 2 ? importer::OutputMode::consolidate : importer::OutputMode::reference;
        refresh();
    };
    rateBox.addItemList ({ strings::keepRate, "44100 Hz", "48000 Hz" }, 1);
    rateBox.setTooltip (strings::tipSampleRate);
    rateBox.setTitle (strings::sampleRateLabel);
    rateBox.onChange = [this]
    {
        const double rates[] { 0.0, 44100.0, 48000.0 };
        session.profile.targetSampleRate = rates[juce::jlimit (0, 2, rateBox.getSelectedId() - 1)];
        refresh();
    };
    targetButton.setTooltip (strings::tipTargetFolder);
    targetButton.onClick = [this] { chooseTarget(); };
    profileButton.setTooltip (strings::tipSaveProfile);
    profileButton.onClick = [this]
    {
        dialogs::askForPresetFile (this, strings::saveProfile, importer::defaultProfilesFolder(), ".dbimport",
                                   session.profile.libraryName,
                                   [this] (const juce::File& file)
                                   {
                                       importer::defaultProfilesFolder().createDirectory();
                                       importer::saveProfile (session.profile, file);
                                   });
    };
    startButton.setTooltip (strings::tipStartImport);
    startButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    startButton.setColour (juce::TextButton::textColourOffId, theme::onAccent);
    startButton.onClick = [this] { start(); };
    reportButton.setTooltip (strings::tipLibReport);
    reportButton.onClick = [this] { session.libraryRoot.getChildFile ("import-report.html").startAsProcess(); };
    doneButton.setTooltip (strings::done);
    doneButton.onClick = [this]
    {
        auto& context = wizard.getContext();
        if (context.showView != nullptr)
            context.showView (View::browser);
        if (wizard.onClose != nullptr)
            wizard.onClose(); // last: may delete the wizard
    };
    for (juce::Component* c : std::initializer_list<juce::Component*> {
             &modeCaption, &targetCaption, &targetLabel, &rateCaption, &formatLabel, &estimateLabel, &modeBox, &rateBox,
             &targetButton, &profileButton, &startButton })
        addAndMakeVisible (c);
    addChildComponent (resultLabel);
    addChildComponent (reportButton);
    addChildComponent (doneButton);
    refresh();
}

void WritePage::chooseTarget()
{
    chooser = std::make_unique<juce::FileChooser> (strings::targetFolder, session.libraryRoot.getParentDirectory());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<WritePage> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe == nullptr || ! fc.getResult().isDirectory())
                                  return;
                              auto& s = safe->session;
                              s.libraryRoot =
                                  fc.getResult().getChildFile (juce::File::createLegalFileName (s.profile.libraryName));
                              safe->refresh();
                          });
}

void WritePage::refresh()
{
    const auto consolidate = session.profile.outputMode == importer::OutputMode::consolidate;
    modeBox.setSelectedId (consolidate ? 2 : 1, juce::dontSendNotification);
    rateBox.setEnabled (consolidate);
    rateBox.setSelectedId (juce::exactlyEqual (session.profile.targetSampleRate, 44100.0)   ? 2
                           : juce::exactlyEqual (session.profile.targetSampleRate, 48000.0) ? 3
                                                                                            : 1,
                           juce::dontSendNotification);
    targetLabel.setText (session.libraryRoot.getFullPathName(), juce::dontSendNotification);
    // The folder of a library that is already registered stays (re-import, add sounds, convert).
    targetButton.setEnabled (! wizard.getContext().registry.findByRoot (session.libraryRoot).has_value());
    estimateLabel.setText (strings::diskEstimate + juce::File::descriptionOfSizeInBytes (session.estimateDiskBytes()) +
                               "     " + strings::ramEstimate +
                               juce::File::descriptionOfSizeInBytes (session.estimateRamBytes()),
                           juce::dontSendNotification);
    // MEM-13: suggest 48 kHz consolidation when sources are 96/192 kHz.
    bool highRateSource = false;
    for (const auto& f : session.getFiles())
        if (f.header.sampleRate > 48000.5)
        {
            highRateSource = true;
            break;
        }
    const bool suggestConsolidate48k = highRateSource && (! consolidate || session.profile.targetSampleRate <= 0.0 ||
                                                          session.profile.targetSampleRate > 48000.5);
    formatLabel.setText (suggestConsolidate48k ? juce::String (strings::highRateHint)
                                               : juce::String (strings::formatNote),
                         juce::dontSendNotification);
    formatLabel.setColour (juce::Label::textColourId, suggestConsolidate48k ? theme::warning : theme::textSecondary);
}

void WritePage::start()
{
    auto progress = wizard.progressCallback();
    startButton.setEnabled (false);
    wizard.run (
        strings::writing,
        [progress] (importer::ImportSession& s, std::atomic<bool>& stop) { s.write (progress, &stop); },
        [safe = juce::Component::SafePointer<WritePage> (this)]
        {
            if (safe != nullptr)
                safe->finished();
        });
}

void WritePage::finished()
{
    const auto& last = lastOf (session);
    startButton.setEnabled (true);
    resultLabel.setVisible (true);
    if (last.written)
    {
        // LIB-20/19: into the registry; every instance's Browser shows it and missing pads are looked for again.
        auto& context = wizard.getContext();
        context.registry.addOrUpdate (session.libraryRoot, session.sourceFolder, session.profile.libraryName);
        context.processor.setLastLibraryFolder (session.libraryRoot.getFullPathName());
        resultLabel.setText (juce::String (strings::written) + "  " +
                                 juce::String (last.stats.soundsAnalysed + last.stats.soundsReused) + " sounds.",
                             juce::dontSendNotification);
        resultLabel.setColour (juce::Label::textColourId, theme::meterGreen);
        reportButton.setVisible (true);
        doneButton.setVisible (true);
        startButton.setVisible (false);
    }
    else
    {
        resultLabel.setText (last.error.isNotEmpty() ? last.error
                                                     : juce::String (last.blockingIssues) + strings::blockingIssues,
                             juce::dontSendNotification);
        resultLabel.setColour (juce::Label::textColourId, theme::error);
    }
    wizard.updateButtons();
}

bool WritePage::canContinue (juce::String& why)
{
    why = {};
    return false; // the last step
}

juce::String WritePage::summary() const
{
    return estimateLabel.getText();
}

void WritePage::resized()
{
    auto area = getLocalBounds();
    auto row = [&area] (juce::Label& label, int height = 26)
    {
        auto r = area.removeFromTop (height);
        label.setBounds (r.removeFromLeft (160));
        area.removeFromTop (8);
        return r;
    };
    modeBox.setBounds (row (modeCaption).removeFromLeft (360));
    auto target = row (targetCaption);
    targetButton.setBounds (target.removeFromRight (110));
    targetLabel.setBounds (target);
    rateBox.setBounds (row (rateCaption).removeFromLeft (200));
    formatLabel.setBounds (area.removeFromTop (22));
    estimateLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (16);
    auto buttons = area.removeFromTop (32);
    profileButton.setBounds (buttons.removeFromLeft (160));
    buttons.removeFromLeft (12);
    startButton.setBounds (buttons.removeFromLeft (160));
    area.removeFromTop (16);
    resultLabel.setBounds (area.removeFromTop (28));
    auto after = area.removeFromTop (32);
    reportButton.setBounds (after.removeFromLeft (160));
    after.removeFromLeft (12);
    doneButton.setBounds (after.removeFromLeft (160));
}
} // namespace drumblend
