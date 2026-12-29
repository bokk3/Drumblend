#include "gui/BrowserView.h"

#include "PluginProcessor.h"
#include "gui/Dialogs.h"
#include "gui/PadGrid.h"
#include "gui/Theme.h"

namespace drumblend
{
namespace
{
enum Column
{
    name = 1,
    categoryColumn,
    tagsColumn,
    layersColumn,
    rrColumn,
    micsColumn
};
} // namespace

BrowserView::BrowserView (EditorContext& c)
    : context (c)
{
    setTitle (strings::viewBrowser);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);

    libraryBox = std::make_unique<ChoiceBox> (
        strings::library, juce::StringArray {}, [this] { return libraryIndex; }, [this] (int i) { showLibrary (i); });
    libraryBox->setTooltip (strings::tipLibrary);
    addAndMakeVisible (*libraryBox);
    addLibraryButton.setTooltip (strings::tipOpenLibrary);
    addLibraryButton.onClick = [this] { chooseLibraryFolder(); };
    removeLibraryButton.setTooltip (strings::tipRemoveLibrary);
    removeLibraryButton.onClick = [this]
    {
        if (! juce::isPositiveAndBelow (libraryIndex, folders.size()))
            return;
        const auto entry = context.registry.findByRoot (juce::File (folders[libraryIndex]));
        if (! entry.has_value())
            return;
        // LIB-21: confirm before removing, naming any pads in this kit that use the library.
        juce::StringArray pads;
        for (int p = 0; p < 16; ++p)
            if (context.kit.getPadProperty (p, state::kitIds::libraryId).toString() == entry->libraryId)
                pads.add (context.padName (p));
        auto message = juce::String (strings::libRemovePrompt);
        if (! pads.isEmpty())
            message << "\n\n" << strings::libUsedBy << pads.joinIntoString (", ");
        dialogs::confirm (this, strings::libRemoveTitle, message, strings::remove,
                          [this, id = entry->libraryId] { context.registry.remove (id); });
    };
    addAndMakeVisible (addLibraryButton);
    addAndMakeVisible (removeLibraryButton);
    importButton.setTooltip (strings::tipImport);
    importButton.onClick = [this]
    {
        if (context.startImport != nullptr)
            context.startImport ({});
    };
    addAndMakeVisible (importButton);

    for (auto* label : { &categoriesTitle, &tagsTitle, &previewTitle })
    {
        styleCaption (*label, theme::textSmall);
        addAndMakeVisible (*label);
    }
    categoriesTitle.setText (strings::categories, juce::dontSendNotification);
    tagsTitle.setText (strings::tags, juce::dontSendNotification);
    previewTitle.setText (strings::preview, juce::dontSendNotification);
    styleCaption (libraryMessage, theme::textSmall);
    libraryMessage.setColour (juce::Label::textColourId, theme::warning);
    addAndMakeVisible (libraryMessage);
    previewName.setFont (theme::font (theme::textLarge, true));
    styleCaption (previewInfo, theme::textSmall, juce::Justification::topLeft);
    addAndMakeVisible (previewName);
    addAndMakeVisible (previewInfo);

    categoryList.setModel (&categoryModel);
    categoryList.setRowHeight (22);
    categoryList.setTitle (strings::categories);
    categoryList.setTooltip (strings::tipCategories);
    addAndMakeVisible (categoryList);
    addAndMakeVisible (tagHolder);

    searchBox.setTextToShowWhenEmpty (strings::search, theme::textSecondary);
    searchBox.setTooltip (strings::tipSearch);
    searchBox.setTitle (strings::search);
    searchBox.onTextChange = [this] { applyFilter(); };
    addAndMakeVisible (searchBox);

    auto& header = table.getHeader();
    const auto columnFlags = juce::TableHeaderComponent::defaultFlags;
    header.addColumn (strings::columnName, name, 220, 80, 600, columnFlags);
    header.addColumn (strings::columnCategory, categoryColumn, 100, 60, 300, columnFlags);
    header.addColumn (strings::columnTags, tagsColumn, 150, 60, 400, columnFlags);
    header.addColumn (strings::columnLayers, layersColumn, 56, 40, 100, columnFlags);
    header.addColumn (strings::columnRr, rrColumn, 40, 30, 100, columnFlags);
    header.addColumn (strings::columnMics, micsColumn, 150, 60, 400, columnFlags);
    header.setSortColumnId (name, true);
    table.setModel (this);
    table.setRowHeight (22);
    table.setTitle (strings::viewBrowser);
    addAndMakeVisible (table);

    // Preview panel (GUI-40).
    FunctionSource::Spec spec;
    spec.name = strings::velocity;
    spec.range = { 1.0f, 127.0f, 1.0f };
    spec.defaultValue = 100.0f;
    spec.get = [this] { return static_cast<float> (previewVelocity); };
    spec.set = [this] (float v)
    {
        previewVelocity = juce::roundToInt (v);
        previewLayer = -1;
        updatePreviewPanel();
    };
    spec.toText = [] (float v) { return juce::String (juce::roundToInt (v)); };
    velocity.setSource (std::make_unique<FunctionSource> (std::move (spec)));
    velocity.setLabel (strings::velocity);
    velocity.setTooltip (strings::tipPreviewVelocity);
    addAndMakeVisible (velocity);
    playButton.setTooltip (strings::tipPlay);
    playButton.onClick = [this] { playPreview(); };
    loadButton.setTooltip (strings::tipLoadToPad);
    loadButton.onClick = [this]
    {
        juce::PopupMenu menu;
        menu.addItem (juce::String (strings::loadToSelected) + " (" + juce::String (context.getSelectedPad() + 1) + ")",
                      [this] { loadSelectedTo (context.getSelectedPad()); });
        menu.addSeparator();
        for (int p = 0; p < 16; ++p)
            menu.addItem (juce::String (p + 1) + "  " + context.padName (p), [this, p] { loadSelectedTo (p); });
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton));
    };
    keepBlendButton.setTooltip (strings::tipKeepBlend);
    keepBlendButton.onClick = [this]
    {
        const auto keep = keepBlendButton.getToggleState();
        context.settings.update ([keep] (state::SettingsData& d) { d.keepBlendOnSwap = keep; });
    };
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &playButton, &loadButton, &keepBlendButton })
        addAndMakeVisible (comp);

    emptyTitle.setText (strings::emptyKitTitle, juce::dontSendNotification);
    emptyTitle.setFont (theme::font (theme::textTitle, true));
    emptyTitle.setJustificationType (juce::Justification::centred);
    emptyText.setText (strings::emptyKitText, juce::dontSendNotification);
    styleCaption (emptyText, theme::textBody, juce::Justification::centredTop);
    emptyButton.setTooltip (strings::tipImport);
    emptyButton.onClick = [this]
    {
        if (context.startImport != nullptr)
            context.startImport ({}); // GUI-57
    };
    emptyOpenButton.setTooltip (strings::tipOpenLibrary);
    emptyOpenButton.onClick = [this] { chooseLibraryFolder(); };
    addChildComponent (emptyTitle);
    addChildComponent (emptyText);
    addChildComponent (emptyButton);
    addChildComponent (emptyOpenButton);

    context.addListener (this);
    folders = context.registry.getRoots(); // the empty state is known without touching the disk
    triggerAsyncUpdate();
}

BrowserView::~BrowserView()
{
    cancelPendingUpdate();
    context.removeListener (this);
}

void BrowserView::handleAsyncUpdate()
{
    // The library folder of earlier versions (processor state) joins the list.
    if (const juce::File last (context.processor.getLastLibraryFolder()); last.isDirectory())
        if (! context.registry.findByRoot (last).has_value())
            context.registry.addOrUpdate (last);
    refreshLibraries();
}

void BrowserView::refreshLibraries()
{
    const auto settings = context.settings.get();
    keepBlendButton.setToggleState (settings.keepBlendOnSwap, juce::dontSendNotification);
    const auto previous =
        juce::isPositiveAndBelow (libraryIndex, folders.size()) ? folders[libraryIndex] : juce::String();
    folders.clear();
    libraryBox->clear (juce::dontSendNotification);
    for (const auto& entry : context.registry.getEntries())
    {
        folders.add (entry.root.getFullPathName());
        libraryBox->addItem (entry.name + (entry.online ? juce::String() : juce::String (" ") + strings::offline),
                             folders.size());
    }

    auto index = folders.indexOf (previous);
    if (index < 0)
        index = folders.indexOf (context.processor.getLastLibraryFolder());
    if (index < 0 && ! folders.isEmpty())
        index = 0;
    libraryIndex = -1;
    showLibrary (index);
    resized();
}

void BrowserView::showLibrary (int index)
{
    libraryMessage.setText ({}, juce::dontSendNotification);
    if (! juce::isPositiveAndBelow (index, folders.size()))
    {
        libraryIndex = -1;
        library = {};
        libraryBox->refresh();
        applyFilter();
        return;
    }
    if (index == libraryIndex)
        return;
    libraryIndex = index;
    libraryBox->refresh();
    const juce::File folder (folders[index]);
    state::LibraryInfo info;
    if (! context.kit.getLibrary (folder, info))
    {
        library = {};
        libraryMessage.setText (strings::notALibrary + folder.getFullPathName(), juce::dontSendNotification);
    }
    else
    {
        library = std::move (info);
        context.processor.setLastLibraryFolder (folder.getFullPathName());
    }

    categories.clear();
    juce::StringArray tags;
    for (const auto& entry : library.index.sounds)
    {
        if (entry.category.isNotEmpty())
            categories.addIfNotAlreadyThere (entry.category);
        for (const auto& tag : entry.tags)
            tags.addIfNotAlreadyThere (tag);
    }
    categories.sort (true);
    tags.sort (true);
    category = {};
    activeTags.clear();
    categoryList.updateContent();
    categoryList.selectRow (0);

    tagButtons.clear();
    for (const auto& tag : tags)
    {
        auto button = std::make_unique<juce::TextButton> (tag);
        button->setClickingTogglesState (true);
        button->setTooltip (strings::tipTag);
        button->onClick = [this, tag, b = button.get()]
        {
            if (b->getToggleState())
                activeTags.addIfNotAlreadyThere (tag);
            else
                activeTags.removeString (tag);
            applyFilter();
        };
        tagHolder.addAndMakeVisible (*button);
        tagButtons.push_back (std::move (button));
    }
    applyFilter();
    resized();
}

bool BrowserView::openLibrary (const juce::File& folder)
{
    handleUpdateNowIfNeeded();
    state::LibraryInfo info;
    if (! context.kit.getLibrary (folder, info))
    {
        libraryMessage.setText (strings::notALibrary + folder.getFullPathName(), juce::dontSendNotification);
        return false;
    }
    if (const auto r = context.registry.addOrUpdate (folder); r.failed())
    {
        libraryMessage.setText (r.getErrorMessage(), juce::dontSendNotification);
        return false;
    }
    context.processor.setLastLibraryFolder (folder.getFullPathName());
    libraryIndex = -1;
    refreshLibraries();
    showLibrary (folders.indexOf (folder.getFullPathName()));
    return true;
}

void BrowserView::chooseLibraryFolder()
{
    chooser = std::make_unique<juce::FileChooser> (strings::openLibrary,
                                                   juce::File (context.processor.getLastLibraryFolder()));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [safe = juce::Component::SafePointer<BrowserView> (this)] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult().isDirectory())
                                  safe->openLibrary (fc.getResult());
                          });
}

void BrowserView::setSearchText (const juce::String& text)
{
    searchBox.setText (text, true);
    applyFilter();
}

void BrowserView::setCategory (const juce::String& newCategory)
{
    category = newCategory;
    categoryList.selectRow (newCategory.isEmpty() ? 0 : categories.indexOf (newCategory) + 1);
    applyFilter();
}

void BrowserView::applyFilter()
{
    filtered.clear();
    const auto text = searchBox.getText().trim();
    const auto& sounds = library.index.sounds;
    for (size_t i = 0; i < sounds.size(); ++i)
    {
        const auto& e = sounds[i];
        if (category.isNotEmpty() && e.category != category)
            continue;
        bool tagsOk = true;
        for (const auto& tag : activeTags)
            tagsOk = tagsOk && e.tags.contains (tag);
        if (! tagsOk)
            continue;
        if (text.isNotEmpty() && ! e.name.containsIgnoreCase (text) && ! e.category.containsIgnoreCase (text) &&
            ! e.tags.joinIntoString (" ").containsIgnoreCase (text))
            continue;
        filtered.push_back (static_cast<int> (i));
    }
    std::sort (filtered.begin(), filtered.end(),
               [this, &sounds] (int a, int b)
               {
                   const auto& x = sounds[static_cast<size_t> (a)];
                   const auto& y = sounds[static_cast<size_t> (b)];
                   int order = 0;
                   switch (sortColumn)
                   {
                       case categoryColumn:
                           order = x.category.compareNatural (y.category);
                           break;
                       case tagsColumn:
                           order = x.tags.joinIntoString (" ").compareNatural (y.tags.joinIntoString (" "));
                           break;
                       case layersColumn:
                           order = x.numLayers - y.numLayers;
                           break;
                       case rrColumn:
                           order = x.maxRoundRobins - y.maxRoundRobins;
                           break;
                       case micsColumn:
                           order = x.mics.size() - y.mics.size();
                           break;
                       default:
                           break;
                   }
                   if (order == 0)
                       order = x.name.compareNatural (y.name);
                   return sortForwards ? order < 0 : order > 0;
               });
    table.updateContent();
    table.repaint();
    updatePreviewPanel();
}

juce::String BrowserView::getSoundId (int row) const
{
    if (! juce::isPositiveAndBelow (row, static_cast<int> (filtered.size())))
        return {};
    return library.index.sounds[static_cast<size_t> (filtered[static_cast<size_t> (row)])].id;
}

void BrowserView::selectSound (int row)
{
    table.selectRow (row);
}

const library::IndexEntry* BrowserView::selectedEntry() const
{
    const auto row = table.getSelectedRow();
    if (! juce::isPositiveAndBelow (row, static_cast<int> (filtered.size())))
        return nullptr;
    return &library.index.sounds[static_cast<size_t> (filtered[static_cast<size_t> (row)])];
}

void BrowserView::loadSelectedTo (int pad)
{
    if (const auto* entry = selectedEntry())
    {
        const auto error = PadGrid::loadSound (context, pad, library.root, entry->id);
        libraryMessage.setText (error, juce::dontSendNotification);
    }
}

void BrowserView::updatePreviewPanel()
{
    const auto* entry = selectedEntry();
    previewName.setText (entry != nullptr ? entry->name : juce::String(), juce::dontSendNotification);
    previewInfo.setText (entry != nullptr ? entry->category + juce::String::fromUTF8 (" \xc2\xb7 ") +
                                                juce::String (entry->numLayers) + " " + strings::columnLayers +
                                                juce::String::fromUTF8 (" \xc2\xb7 ") +
                                                juce::String (entry->maxRoundRobins) + " " + strings::columnRr
                                          : juce::String(),
                         juce::dontSendNotification);
    for (auto* b : { &playButton, &loadButton })
        b->setEnabled (entry != nullptr);

    const auto numLayers = entry != nullptr ? entry->numLayers : 0;
    if (static_cast<int> (layerButtons.size()) != numLayers)
    {
        layerButtons.clear();
        for (int l = 0; l < numLayers; ++l)
        {
            auto b = std::make_unique<juce::TextButton> ("L" + juce::String (l + 1));
            b->setClickingTogglesState (false);
            b->setTooltip (strings::tipPreviewVelocity);
            b->onClick = [this, l]
            {
                previewLayer = previewLayer == l ? -1 : l;
                updatePreviewPanel();
                playPreview();
            };
            addAndMakeVisible (*b);
            layerButtons.push_back (std::move (b));
        }
    }
    for (int l = 0; l < static_cast<int> (layerButtons.size()); ++l)
        layerButtons[static_cast<size_t> (l)]->setToggleState (l == previewLayer, juce::dontSendNotification);

    const auto numMics = entry != nullptr ? entry->mics.size() : 0;
    if (static_cast<int> (micButtons.size()) != numMics + 1)
    {
        micButtons.clear();
        for (int m = -1; m < numMics; ++m)
        {
            juce::String text = strings::blend;
            if (m >= 0)
            {
                const auto* mic = library.definition.findMic (entry->mics[m]);
                text = mic != nullptr && mic->shortName.isNotEmpty() ? mic->shortName : entry->mics[m];
            }
            auto b = std::make_unique<juce::TextButton> (text);
            b->setTooltip (strings::tipPreviewMic);
            b->onClick = [this, m]
            {
                previewMic = m;
                updatePreviewPanel();
                playPreview();
            };
            addAndMakeVisible (*b);
            micButtons.push_back (std::move (b));
        }
        previewMic = -1;
    }
    for (int i = 0; i < static_cast<int> (micButtons.size()); ++i)
        micButtons[static_cast<size_t> (i)]->setToggleState (i - 1 == previewMic, juce::dontSendNotification);
    velocity.refresh();
    resized();
}

void BrowserView::playPreview()
{
    const auto* entry = selectedEntry();
    if (entry == nullptr)
        return;
    state::SoundPreview preview;
    preview.libraryRoot = library.root;
    preview.soundId = entry->id;
    preview.velocity = previewVelocity;
    preview.layer = previewLayer;
    preview.soloMic = previewMic;
    context.processor.getPreviews().previewSound (preview);
}

void BrowserView::frame()
{
    if (! isVisibleInEditor (*this))
        return;
    if (const auto count = context.processor.getPreviews().getClipCount(); count != shownClip)
    {
        shownClip = count;
        repaint (waveformArea);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
int BrowserView::getNumRows()
{
    return static_cast<int> (filtered.size());
}

void BrowserView::paintRowBackground (juce::Graphics& g, int row, int width, int height, bool selected)
{
    if (selected)
    {
        g.setColour (theme::accent.withAlpha (0.18f));
        g.fillRect (0, 0, width, height);
        g.setColour (theme::accent);
        g.fillRect (0, 0, 3, height);
    }
    else
    {
        g.fillAll (row % 2 == 0 ? theme::bg1 : theme::bg1Top);
    }
}

void BrowserView::paintCell (juce::Graphics& g, int row, int column, int width, int height, bool)
{
    if (! juce::isPositiveAndBelow (row, static_cast<int> (filtered.size())))
        return;
    const auto& e = library.index.sounds[static_cast<size_t> (filtered[static_cast<size_t> (row)])];
    juce::String text;
    switch (column)
    {
        case name:
            text = e.name;
            break;
        case categoryColumn:
            text = e.category;
            break;
        case tagsColumn:
            text = e.tags.joinIntoString (", ");
            break;
        case layersColumn:
            text = juce::String (e.numLayers);
            break;
        case rrColumn:
            text = juce::String (e.maxRoundRobins);
            break;
        case micsColumn:
        {
            juce::StringArray shortNames;
            for (const auto& id : e.mics)
            {
                const auto* mic = library.definition.findMic (id);
                shortNames.add (mic != nullptr && mic->shortName.isNotEmpty() ? mic->shortName : id);
            }
            text = shortNames.joinIntoString (" ");
            break;
        }
        default:
            break;
    }
    g.setColour (column == name ? theme::textPrimary : theme::textSecondary);
    g.setFont (theme::font (theme::textBody));
    g.drawText (text, 6, 0, width - 8, height, juce::Justification::centredLeft, true);
}

juce::String BrowserView::getCellTooltip (int row, int)
{
    juce::ignoreUnused (row);
    return strings::tipLoadToPad;
}

void BrowserView::cellDoubleClicked (int row, int, const juce::MouseEvent&)
{
    table.selectRow (row);
    loadSelectedTo (context.getSelectedPad()); // GUI-41
}

void BrowserView::selectedRowsChanged (int)
{
    previewLayer = -1;
    updatePreviewPanel();
}

void BrowserView::sortOrderChanged (int column, bool forwards)
{
    sortColumn = column;
    sortForwards = forwards;
    applyFilter();
}

juce::var BrowserView::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    if (rows.isEmpty())
        return {};
    const auto row = rows[0];
    if (! juce::isPositiveAndBelow (row, static_cast<int> (filtered.size())))
        return {};
    return PadGrid::makeDragDescription (
        library.root, library.index.sounds[static_cast<size_t> (filtered[static_cast<size_t> (row)])].id);
}

void BrowserView::CategoryModel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.25f));
    juce::String text = row == 0 ? juce::String (strings::allCategories) : browser.categories[row - 1];
    int count = 0;
    for (const auto& e : browser.library.index.sounds)
        count += (row == 0 || e.category == text) ? 1 : 0;
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textBody));
    g.drawText (text, 8, 0, width - 40, height, juce::Justification::centredLeft, true);
    g.setColour (theme::textSecondary);
    g.drawText (juce::String (count), width - 36, 0, 30, height, juce::Justification::centredRight);
}

void BrowserView::CategoryModel::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    browser.category = row == 0 ? juce::String() : browser.categories[row - 1];
    browser.applyFilter();
}

// ---------------------------------------------------------------------------------------------------------------------
void BrowserView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);
    if (folders.isEmpty())
        return;

    // Preview waveform of the last clip in a recessed obsidian scope well.
    theme::drawWell (g, waveformArea.toFloat(), 6.0f);
    g.setColour (theme::line.withAlpha (0.5f));
    g.drawHorizontalLine (waveformArea.getCentreY(), static_cast<float> (waveformArea.getX() + 2),
                          static_cast<float> (waveformArea.getRight() - 2));
    if (const auto clip = context.processor.getPreviews().getLastClip();
        clip != nullptr && clip->audio.getNumSamples() > 0)
    {
        const auto& audio = clip->audio;
        const auto w = waveformArea.getWidth() - 4;
        const auto mid = static_cast<float> (waveformArea.getCentreY());
        const auto half = static_cast<float> (waveformArea.getHeight()) * 0.42f;
        const auto perPixel = std::max (1, audio.getNumSamples() / std::max (1, w));
        float peak = 1.0e-6f;
        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            peak = std::max (peak, audio.getMagnitude (ch, 0, audio.getNumSamples()));
        g.setColour (theme::accentBright);
        for (int x = 0; x < w; ++x)
        {
            const auto start = x * perPixel;
            if (start >= audio.getNumSamples())
                break;
            const auto n = std::min (perPixel, audio.getNumSamples() - start);
            const auto range = audio.findMinMax (0, start, n);
            g.drawVerticalLine (waveformArea.getX() + 2 + x, mid - range.getEnd() / peak * half,
                                mid - range.getStart() / peak * half + 1.0f);
        }
    }
    else
    {
        g.setColour (theme::textSecondary.withAlpha (0.65f));
        g.setFont (theme::font (theme::textSmall));
        g.drawText ("Click Play to preview waveform", waveformArea, juce::Justification::centred, true);
    }
}

void BrowserView::resized()
{
    auto area = getLocalBounds().reduced (12);
    const auto empty = folders.isEmpty();
    for (auto* comp :
         std::initializer_list<juce::Component*> { &emptyTitle, &emptyText, &emptyButton, &emptyOpenButton })
        comp->setVisible (empty);
    for (auto* comp : std::initializer_list<juce::Component*> {
             libraryBox.get(), &addLibraryButton, &removeLibraryButton, &importButton, &categoriesTitle, &tagsTitle,
             &categoryList, &tagHolder, &searchBox, &table, &previewTitle, &previewName, &previewInfo, &velocity,
             &playButton, &loadButton, &keepBlendButton })
        comp->setVisible (! empty);
    for (auto& b : layerButtons)
        b->setVisible (! empty);
    for (auto& b : micButtons)
        b->setVisible (! empty);
    if (empty)
    {
        auto centre = area.withSizeKeepingCentre (std::min (area.getWidth(), 520), 200);
        emptyTitle.setBounds (centre.removeFromTop (36));
        emptyText.setBounds (centre.removeFromTop (100));
        emptyButton.setBounds (centre.removeFromTop (32).withSizeKeepingCentre (240, 32));
        centre.removeFromTop (8);
        emptyOpenButton.setBounds (centre.removeFromTop (28).withSizeKeepingCentre (240, 28));
        libraryMessage.setBounds (area.removeFromBottom (20));
        return;
    }

    // Left column: library, categories, tags.
    auto left = area.removeFromLeft (200);
    libraryBox->setBounds (left.removeFromTop (24));
    left.removeFromTop (4);
    importButton.setBounds (left.removeFromTop (24));
    left.removeFromTop (4);
    addLibraryButton.setBounds (left.removeFromTop (24));
    left.removeFromTop (4);
    removeLibraryButton.setBounds (left.removeFromTop (24));
    left.removeFromTop (10);
    categoriesTitle.setBounds (left.removeFromTop (18));
    categoryList.setBounds (left.removeFromTop (std::min (left.getHeight() / 2, (categories.size() + 1) * 22 + 2)));
    left.removeFromTop (10);
    tagsTitle.setBounds (left.removeFromTop (18));
    tagHolder.setBounds (left);
    {
        int x = 0, y = 0;
        for (auto& b : tagButtons)
        {
            const auto w = juce::GlyphArrangement::getStringWidthInt (juce::Font (theme::font (theme::textBody)),
                                                                      b->getButtonText()) +
                           16;
            if (x + w > tagHolder.getWidth() && x > 0)
            {
                x = 0;
                y += 26;
            }
            b->setBounds (x, y, std::min (w, tagHolder.getWidth()), 22);
            x += w + 4;
        }
    }
    area.removeFromLeft (12);

    // Right column: preview.
    auto right = area.removeFromRight (260);
    area.removeFromRight (12);
    previewTitle.setBounds (right.removeFromTop (18));
    previewName.setBounds (right.removeFromTop (24));
    previewInfo.setBounds (right.removeFromTop (18));
    right.removeFromTop (8);
    velocity.setBounds (right.removeFromTop (24));
    right.removeFromTop (6);
    if (! layerButtons.empty())
    {
        auto row = right.removeFromTop (24);
        const auto w = std::max (24, row.getWidth() / static_cast<int> (layerButtons.size()));
        for (auto& b : layerButtons)
            b->setBounds (row.removeFromLeft (w).reduced (1, 0));
        right.removeFromTop (6);
    }
    if (! micButtons.empty())
    {
        auto row = right.removeFromTop (24);
        const auto w = std::max (32, row.getWidth() / static_cast<int> (micButtons.size()));
        for (auto& b : micButtons)
            b->setBounds (row.removeFromLeft (w).reduced (1, 0));
        right.removeFromTop (6);
    }
    playButton.setBounds (right.removeFromTop (28));
    right.removeFromTop (8);
    waveformArea = right.removeFromTop (90);
    right.removeFromTop (8);
    loadButton.setBounds (right.removeFromTop (28));
    right.removeFromTop (6);
    keepBlendButton.setBounds (right.removeFromTop (24));
    right.removeFromTop (6);
    libraryMessage.setBounds (right.removeFromTop (60));

    // Centre: search and list.
    searchBox.setBounds (area.removeFromTop (26));
    area.removeFromTop (6);
    table.setBounds (area);
}
} // namespace drumblend
