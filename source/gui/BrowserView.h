#pragma once

#include "gui/Controls.h"
#include "gui/EditorContext.h"
#include "gui/Strings.h"

// Browser view (SPEC §14.4.5, GUI-40..43): libraries, categories and tags on the left, the searchable sound list in the
// centre, preview on the right. Sounds load by drag-and-drop onto a pad, double-click (selected pad) or "Load to pad".
namespace drumblend
{
class BrowserView final : public juce::Component,
                          private EditorContext::Listener,
                          private juce::TableListBoxModel,
                          private juce::AsyncUpdater
{
public:
    explicit BrowserView (EditorContext& context);
    ~BrowserView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // For tests: the library shown, the filtered list, loading.
    bool openLibrary (const juce::File& folder);
    int getNumSounds() const noexcept { return static_cast<int> (filtered.size()); }
    juce::String getSoundId (int row) const;
    void setSearchText (const juce::String& text);
    void setCategory (const juce::String& category); // "" = all
    void selectSound (int row);
    void loadSelectedTo (int pad);

private:
    void settingsChanged() override
    {
        keepBlendButton.setToggleState (context.settings.get().keepBlendOnSwap, juce::dontSendNotification);
    }
    void librariesChanged() override { refreshLibraries(); }
    void handleAsyncUpdate() override; // opens the libraries after the editor is up (GUI-03: no file I/O before)
    void selectionChanged() override { updatePreviewPanel(); }
    void frame() override;
    void refreshLibraries();
    void showLibrary (int index);
    void chooseLibraryFolder();
    void applyFilter();
    void updatePreviewPanel();
    void playPreview();
    const library::IndexEntry* selectedEntry() const;

    // TableListBoxModel (sounds)
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void cellDoubleClicked (int row, int column, const juce::MouseEvent&) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void sortOrderChanged (int column, bool forwards) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;
    juce::String getCellTooltip (int row, int column) override;

    // Categories list (its own model: TableListBoxModel and ListBoxModel share method names).
    struct CategoryModel final : juce::ListBoxModel
    {
        explicit CategoryModel (BrowserView& b)
            : browser (b)
        {
        }
        int getNumRows() override { return browser.categories.size() + 1; }
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;
        BrowserView& browser;
    };
    CategoryModel categoryModel { *this };

    EditorContext& context;
    std::unique_ptr<ChoiceBox> libraryBox;
    juce::TextButton addLibraryButton { strings::addLibrary }, removeLibraryButton { strings::removeLibrary },
        importButton { strings::importButton };
    juce::Label categoriesTitle, tagsTitle, libraryMessage, previewTitle, previewName, previewInfo;
    juce::ListBox categoryList { "categories", nullptr };
    juce::Component tagHolder;
    std::vector<std::unique_ptr<juce::TextButton>> tagButtons;
    juce::TextEditor searchBox;
    juce::TableListBox table { "sounds", nullptr };

    // Preview panel.
    ValueControl velocity { ValueControl::Style::bar };
    std::vector<std::unique_ptr<juce::TextButton>> layerButtons, micButtons;
    juce::TextButton playButton { strings::play }, loadButton { strings::loadToPad };
    juce::ToggleButton keepBlendButton { strings::keepBlend };
    juce::Rectangle<int> waveformArea;
    std::uint32_t shownClip = 0;

    // Empty state (GUI-57).
    juce::Label emptyTitle, emptyText;
    juce::TextButton emptyButton { strings::importRecordings }, emptyOpenButton { strings::openLibrary };

    juce::StringArray folders;
    int libraryIndex = -1;
    state::LibraryInfo library;
    std::vector<int> filtered; // indices into library.index.sounds
    juce::StringArray categories;
    juce::String category;
    juce::StringArray activeTags;
    int sortColumn = 1;
    bool sortForwards = true;
    int previewVelocity = 100;
    int previewLayer = -1;
    int previewMic = -1;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace drumblend
