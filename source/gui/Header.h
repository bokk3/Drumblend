#pragma once

#include "gui/EditorContext.h"
#include "gui/Meters.h"
#include "gui/Strings.h"

// Header and status bar (SPEC §14.3). Presets, Save and Undo/Redo join the header with state & workflow (M6).
namespace drumblend
{
class Header final : public juce::Component, private EditorContext::Listener
{
public:
    explicit Header (EditorContext& context);
    ~Header() override;

    void setView (View view);
    void paint (juce::Graphics&) override;
    void resized() override;

    std::function<void (View)> onViewSelected;
    std::function<void()> onSettings;
    std::function<void (const juce::String&)> onMessage; // for the status bar

    // Preset bar (ST-06) and undo/redo (ST-10).
    void showPresetMenu();
    void stepPreset (int direction); // prev / next through starter kits and saved kits
    void save();
    void saveAs();
    void refreshPresetBar();

private:
    void frame() override;

    class GearButton;
    EditorContext& context;
    std::array<juce::TextButton, 4> tabs;
    juce::TextButton previousButton { strings::previousKit }, nextButton { strings::nextKit }, presetButton,
        saveButton { strings::save }, undoButton { strings::undo }, redoButton { strings::redo };
    std::unique_ptr<juce::Button> settingsButton;
    juce::Label cpuLabel, voicesLabel, ramLabel, outLabel;
    LevelMeter masterMeter;
    int frameCounter = 14; // the first frame fills in the numbers
};

class StatusBar final : public juce::Component, private EditorContext::Listener
{
public:
    explicit StatusBar (EditorContext& context);
    ~StatusBar() override;
    void paint (juce::Graphics&) override;

    juce::String getText() const { return status + "   " + help; }
    void showMessage (const juce::String& text); // shown for a few seconds instead of the help text

private:
    void frame() override;
    void kitChanged() override { updateStatus(); }
    void updateStatus();

    EditorContext& context;
    juce::String status, help, message;
    double messageUntil = 0.0;
    bool midiLit = false;
};
} // namespace drumblend
