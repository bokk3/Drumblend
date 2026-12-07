#pragma once

#include "engine/Metering.h"

#include "state/KitManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

// Minimal debug interface for M2/M3: open a library, put sounds on pads, play pads, edit the core parameters, the mic
// blend and the phase settings of the selected pad. Replaced by the real interface in M5 (SPEC §14).
namespace drumblend
{
class DrumBlendProcessor;

class DebugKitView final : public juce::Component, private juce::Timer, private juce::ListBoxModel
{
public:
    explicit DebugKitView (DrumBlendProcessor& processor);
    ~DebugKitView() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& event) override;

private:
    void timerCallback() override;

    // ListBoxModel
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;

    void chooseLibrary();
    void loadLibrary (const juce::File& root);
    void assignSelected();
    void selectPad (int pad);
    void runAutoAlign();
    juce::String micIdForSlot (int slot) const;
    juce::Rectangle<int> padBounds (int pad) const;

    DrumBlendProcessor& processor;
    state::KitManager& kit;

    juce::TextButton openButton { "Open library..." };
    juce::TextButton assignButton { "Put on pad" };
    juce::TextButton clearButton { "Clear pad" };
    juce::Label libraryLabel;
    juce::ListBox soundList { "sounds", this };
    std::unique_ptr<juce::FileChooser> chooser;
    state::LibraryInfo library;

    int selectedPad = 0;
    juce::Rectangle<int> padArea;
    std::array<std::uint32_t, 16> seenTriggers {};
    std::array<float, 16> flash {};

    struct LabelledSlider
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };
    std::array<LabelledSlider, 6> padSliders; // level, tune, fine, start, attack, decay
    std::array<LabelledSlider, 8> micSliders; // mic slots
    juce::ComboBox chokeBox, triggerBox, roundRobinBox, alignmentBox;
    juce::ComboBox blendModeBox, blendLawBox, crossfadeBox;
    juce::ToggleButton tightButton { "Tight timing" };
    juce::TextButton autoAlignButton { "Auto-align" };
    std::array<juce::ToggleButton, 8> polarityButtons; // per kit mic slot (PH-11)
    // Mixer (M4): output routing, pan, width, mute, solo of the selected pad; meters as text.
    juce::ComboBox outputBox;
    juce::Slider panSlider, widthSlider;
    juce::ToggleButton muteButton { "Mute" }, soloButton { "Solo" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> panAttachment, widthAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAttachment, soloAttachment;
    std::array<engine::MeterBallistics, 16> padMeters;
    engine::MeterBallistics masterMeter;
    double lastMeterTime = 0.0;
    juce::Label meterLabel;

    juce::Label settingsLabel;
    juce::Label statusLabel;
    juce::String errorText;
};
} // namespace drumblend
