#pragma once

#include "gui/Controls.h"
#include "gui/EditorContext.h"
#include "gui/Strings.h"

// The Mic Blend panel of the Kit view (SPEC §14.4.1, §9): blend pad (MIX-11/12), one row per mic (share or level,
// polarity), blend mode and law, which blend is edited (pad or a layer, GUI-14), copy/paste (MIX-09/10).
namespace drumblend
{
class BlendPad final : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit BlendPad (EditorContext& context);

    // The mics on the pad, in display order (kit slots), and their current shares (sum 1).
    void setMics (const std::vector<int>& slots, const std::vector<float>& shares);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    std::function<void (const std::vector<float>& shares)> onSharesChanged;

private:
    juce::Rectangle<float> padArea() const;
    juce::Point<float> toScreen (juce::Point<float> unit) const;
    juce::Point<float> toUnit (juce::Point<float> screen) const;
    void moveTo (juce::Point<float> screen, bool constrainToEdge);

    EditorContext& context;
    std::vector<int> slots;
    std::vector<float> shares;
    bool dragging = false;
};

class MicBlendPanel final : public juce::Component, private EditorContext::Listener
{
public:
    explicit MicBlendPanel (EditorContext& context);
    ~MicBlendPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void selectionChanged() override { rebuild(); }
    void kitChanged() override { rebuild(); }
    void parametersChanged() override { refreshValues(); }
    void rebuild();
    void refreshValues();
    void showBlendMenu();

    EditorContext& context;
    BlendPad blendPad;
    juce::Label title, padNote;
    juce::TextButton editingButton, blendMenuButton { strings::blendMenu };
    std::unique_ptr<ChoiceBox> modeBox, lawBox;

    struct MicRow
    {
        int slot = -1;
        juce::String micId;
        std::unique_ptr<ValueControl> value;
        std::unique_ptr<juce::TextButton> polarity;
    };
    std::vector<MicRow> rows;
    std::vector<int> shownSlots;
    bool freeMode = false;
};
} // namespace drumblend
