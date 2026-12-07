#pragma once

#include "gui/Controls.h"
#include "gui/EditorContext.h"
#include "gui/Meters.h"
#include "gui/Strings.h"

// Mixer view (SPEC §14.4.3, GUI-20..23): 16 pad strips that scroll horizontally, mic VCA strips and the master
// pinned on the right.
namespace drumblend
{
class PadStrip;
class MicStrip;
class MasterStrip;

class MixerView final : public juce::Component, private EditorContext::Listener
{
public:
    explicit MixerView (EditorContext& context);
    ~MixerView() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    PadStrip* getPadStrip (int pad) const { return padStrips[static_cast<size_t> (pad)].get(); }

private:
    void selectionChanged() override;
    void kitChanged() override;
    void parametersChanged() override;
    void frame() override;
    void layoutStrips();

    EditorContext& context;
    juce::Label padTitle, micTitle, masterTitle;
    juce::TextButton rackButton { strings::micRack }, narrowButton { strings::narrow };
    juce::Viewport viewport;
    juce::Component stripHolder;
    std::array<std::unique_ptr<PadStrip>, 16> padStrips;
    std::array<std::unique_ptr<MicStrip>, 8> micStrips;
    std::unique_ptr<MasterStrip> masterStrip;
    bool showRack = true, narrow = false;
    int numMicStripsShown = 0;
};
} // namespace drumblend
