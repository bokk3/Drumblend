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
    void refresh();
    juce::Rectangle<int> panelBounds() const;

    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;

    EditorContext& context;
    juce::Label title, librariesTitle, memoryTitle, memoryText, soundTitle, displayTitle, aboutTitle, aboutText,
        voicesNote;
    juce::ListBox libraryList { "libraries", nullptr };
    juce::TextButton addButton { strings::addLibrary }, removeButton { strings::removeLibrary },
        closeButton { strings::close };
    std::unique_ptr<ChoiceBox> voicesBox, realtimeBox, offlineBox, panLawBox, noteNamesBox, scaleBox;
    ValueControl stealFade { ValueControl::Style::bar };
    juce::ToggleButton resetRrButton { strings::resetRr }, tooltipsButton { strings::tooltips };
    std::vector<std::pair<juce::Label*, juce::Component*>> rows;
    std::vector<std::unique_ptr<juce::Label>> captions;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::StringArray folders;
};
} // namespace drumblend
