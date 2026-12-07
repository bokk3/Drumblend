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

private:
    void frame() override;

    class GearButton;
    EditorContext& context;
    std::array<juce::TextButton, 4> tabs;
    std::unique_ptr<juce::Button> settingsButton;
    juce::Label cpuLabel, voicesLabel, ramLabel;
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

private:
    void frame() override;
    void kitChanged() override { updateStatus(); }
    void updateStatus();

    EditorContext& context;
    juce::String status, help;
    bool midiLit = false;
};
} // namespace drumblend
