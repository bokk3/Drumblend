#pragma once

#include "gui/Controls.h"
#include "gui/MicBlendPanel.h"
#include "gui/PadGrid.h"
#include "gui/VelocityMap.h"

// Kit view (SPEC §14.4.1): pad grid, the selected pad's Velocity x Mic map, velocity settings, Mic Blend panel and
// playback settings. With no sound anywhere it shows the first-run empty state (GUI-57).
namespace drumblend
{
class KitView final : public juce::Component, private EditorContext::Listener
{
public:
    explicit KitView (EditorContext& context);
    ~KitView() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    PadGrid& getPadGrid() noexcept { return padGrid; }

private:
    void selectionChanged() override { bindPad(); }
    void kitChanged() override;
    void settingsChanged() override { refreshChoices(); }
    void librariesChanged() override { kitChanged(); }
    void frame() override;
    void bindPad();
    void refreshChoices();
    ValueControl& addKnob (const juce::String& label, const juce::String& tooltip);
    std::unique_ptr<ValueSource> kitNumber (const char* name, const juce::Identifier& id,
                                            juce::NormalisableRange<float> range, float defaultValue,
                                            std::function<juce::String (float)> toText);
    ChoiceBox& addChoice (const juce::String& title, const juce::StringArray& items, std::function<int()> get,
                          std::function<void (int)> set, const juce::String& tooltip);

    EditorContext& context;
    PadGrid padGrid;
    juce::Label padsTitle, padHint, padTitle, mapTitle, mapHint, velocityTitle, playbackTitle, crossfadeWarning;
    juce::TextButton browseButton { strings::browse };
    VelocityMicMap velocityMap;
    CurveEditor curveEditor;
    juce::TextButton fixedButton { strings::fixedVelocity };
    MicBlendPanel blendPanel;

    std::vector<std::unique_ptr<ValueControl>> knobs;
    std::vector<std::unique_ptr<ChoiceBox>> choices;
    std::vector<std::unique_ptr<juce::Label>> captions;           // one per choice
    void placeChoice (ChoiceBox* box, juce::Rectangle<int> area); // caption above the box
    ValueControl *tuneKnob = nullptr, *fineKnob = nullptr, *startKnob = nullptr, *attackKnob = nullptr,
                 *holdKnob = nullptr, *decayKnob = nullptr, *releaseKnob = nullptr, *chokeTimeKnob = nullptr,
                 *dynKnob = nullptr, *rangeKnob = nullptr, *polyKnob = nullptr;
    ChoiceBox *lockBox = nullptr, *rrBox = nullptr, *xfadeBox = nullptr, *triggerBox = nullptr, *chokeBox = nullptr,
              *outputBox = nullptr, *alignBox = nullptr;
    juce::ToggleButton tightButton { strings::tight };
    juce::ToggleButton selfChokeButton { strings::selfChoke };
    juce::Label outputWarning;

    // First-run empty state (GUI-57).
    juce::Label emptyTitle, emptyText;
    juce::TextButton emptyButton { strings::importRecordings };
    bool kitEmpty = false;
    juce::Rectangle<int> mapBox, playbackBox, velocityBox;
    int shownLayerCount = -1;
};
} // namespace drumblend
