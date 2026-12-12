#pragma once

#include "gui/Controls.h"
#include "gui/EditorContext.h"
#include "gui/Strings.h"

// Settings overlay (SPEC §14.4.6): per-machine settings (§13.4). Memory budget, storage format and over-budget policy
// arrive with memory management (M7); relink and rescan with the library manager (M5b).
namespace drumblend
{
class SettingsPanel final : public juce::Component, private EditorContext::Listener, private juce::ListBoxModel
{
public:
    explicit SettingsPanel (EditorContext& context);
    ~SettingsPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override; // a click outside the panel closes it
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override;

    std::function<void()> onClose;
    std::function<void (float)> onScaleChanged;

private:
    void settingsChanged() override { refresh(); }
    void librariesChanged() override { refresh(); }
    const library::RegistryEntry* selectedLibrary() const;
    void openMicEditor (const library::RegistryEntry& entry);
    void removeLibrary (const library::RegistryEntry& entry);
    void refresh();
    juce::Rectangle<int> panelBounds() const;

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;

    EditorContext& context;
    juce::Label title, librariesTitle, memoryTitle, memoryText, memoryBreakdownText, soundTitle, displayTitle,
        aboutTitle, aboutText, voicesNote;
    juce::ListBox libraryList { "libraries", nullptr };
    juce::TextButton addButton { strings::libAddExisting }, removeButton { strings::libRemove },
        closeButton { strings::close }, importButton { strings::importButton },
        addSoundsButton { strings::libAddSounds }, reimportButton { strings::libReimport },
        convertButton { strings::libConvert }, editMicsButton { strings::libEditMics },
        renameButton { strings::libRename }, relocateButton { strings::libRelocate },
        reportButton { strings::libReport };
    std::unique_ptr<ChoiceBox> storageFormatBox, budgetBox, overBudgetBox, voicesBox, realtimeBox, offlineBox,
        panLawBox, noteNamesBox, scaleBox;
    std::vector<std::pair<juce::Label*, juce::Component*>> memoryRows;
    ValueControl stealFade { ValueControl::Style::bar };
    juce::ToggleButton resetRrButton { strings::resetRr }, tooltipsButton { strings::tooltips };
    std::vector<std::pair<juce::Label*, juce::Component*>> rows;
    std::vector<std::unique_ptr<juce::Label>> captions;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<library::RegistryEntry> entries;
    std::unique_ptr<juce::Component> micEditor;
};
} // namespace drumblend
