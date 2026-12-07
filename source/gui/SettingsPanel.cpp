#include "gui/SettingsPanel.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/Theme.h"

namespace drumblend
{
namespace
{
const int voiceChoices[] { 32, 64, 128, 256, 512 };
const float scaleChoices[] { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f }; // GUI-01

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
    styleCaption (aboutText, theme::textBody, juce::Justification::topLeft);
    styleCaption (voicesNote, theme::textSmall);
    voicesNote.setText (juce::String ("(") + strings::restartNote + ")", juce::dontSendNotification);
    aboutText.setText (juce::String (build::productName) + " " + build::versionFull + "\n" + strings::licences,
                       juce::dontSendNotification);
    for (juce::Component* comp : std::initializer_list<juce::Component*> {
             &title, &memoryText, &aboutText, &voicesNote, &libraryList, &addButton, &removeButton, &closeButton,
             &stealFade, &resetRrButton, &tooltipsButton })
        addAndMakeVisible (comp);

    libraryList.setModel (this);
    libraryList.setRowHeight (22);
    libraryList.setTitle (strings::libraries);
    addButton.setTooltip (strings::tipOpenLibrary);
    addButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> (strings::openLibrary);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<SettingsPanel> (this)] (const juce::FileChooser& fc)
                              {
                                  if (safe != nullptr && fc.getResult().isDirectory())
                                      safe->context.settings.update (
                                          [path = fc.getResult().getFullPathName()] (state::SettingsData& d)
                                          { d.libraryFolders.addIfNotAlreadyThere (path); });
                              });
    };
    removeButton.setTooltip (strings::tipRemoveLibrary);
    removeButton.onClick = [this]
    {
        const auto row = libraryList.getSelectedRow();
        if (juce::isPositiveAndBelow (row, folders.size()))
            context.settings.update ([folder = folders[row]] (state::SettingsData& d)
                                     { d.libraryFolders.removeString (folder); });
    };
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

    tooltipsButton.onClick = [this]
    {
        const auto on = tooltipsButton.getToggleState();
        context.settings.update ([on] (state::SettingsData& d) { d.tooltips = on; });
    };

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
    folders = s.libraryFolders;
    libraryList.updateContent();
    libraryList.repaint();
    for (auto* box :
         { voicesBox.get(), realtimeBox.get(), offlineBox.get(), panLawBox.get(), noteNamesBox.get(), scaleBox.get() })
        box->refresh();
    stealFade.refresh();
    resetRrButton.setToggleState (s.resetRoundRobinOnPlay, juce::dontSendNotification);
    tooltipsButton.setToggleState (s.tooltips, juce::dontSendNotification);
    const auto mb = static_cast<double> (context.kit.getLoadedBytes()) / (1024.0 * 1024.0);
    memoryText.setText (strings::memoryUsed +
                            (mb >= 1024.0 ? juce::String (mb / 1024.0, 2) + " GB" : juce::String (mb, 1) + " MB"),
                        juce::dontSendNotification);
}

void SettingsPanel::visibilityChanged()
{
    if (isVisible())
    {
        refresh();
        grabKeyboardFocus();
    }
}

int SettingsPanel::getNumRows()
{
    return folders.size();
}

void SettingsPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.25f));
    const juce::File folder (folders[row]);
    g.setColour (folder.isDirectory() ? theme::textPrimary : theme::error);
    g.setFont (theme::font (theme::textBody));
    g.drawText (folders[row], 6, 0, width - 12, height, juce::Justification::centredLeft, true);
}

juce::Rectangle<int> SettingsPanel::panelBounds() const
{
    return getLocalBounds().withSizeKeepingCentre (std::min (getWidth() - 40, 640), std::min (getHeight() - 40, 600));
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

    librariesTitle.setBounds (left.removeFromTop (22));
    libraryList.setBounds (left.removeFromTop (110));
    left.removeFromTop (4);
    auto buttons = left.removeFromTop (24);
    addButton.setBounds (buttons.removeFromLeft (buttons.getWidth() * 3 / 5).withTrimmedRight (2));
    removeButton.setBounds (buttons.withTrimmedLeft (2));
    left.removeFromTop (12);
    memoryTitle.setBounds (left.removeFromTop (22));
    memoryText.setBounds (left.removeFromTop (22));
    left.removeFromTop (12);
    aboutTitle.setBounds (left.removeFromTop (22));
    aboutText.setBounds (left.removeFromTop (80));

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
}

void SettingsPanel::mouseDown (const juce::MouseEvent& e)
{
    if (! panelBounds().contains (e.getPosition()) && onClose != nullptr)
        onClose();
}

bool SettingsPanel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey && onClose != nullptr)
    {
        onClose();
        return true;
    }
    return false;
}
} // namespace drumblend
