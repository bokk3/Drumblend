#pragma once

#include "engine/PhaseAnalysis.h"
#include "gui/Controls.h"
#include "gui/EditorContext.h"
#include "gui/Strings.h"

// Align view (SPEC §14.4.4, GUI-30..33, PH-14): the first milliseconds of every mic of one take, as the engine plays
// them with the pad's current offsets and polarity; drag a waveform to change its offset; correlation against the
// reference mic; the blend sum; auto-align in the background; A/B against As recorded.
namespace drumblend
{
class AlignView final : public juce::Component, public juce::SettableTooltipClient, private EditorContext::Listener
{
public:
    explicit AlignView (EditorContext& context);
    ~AlignView() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    // Model (public for tests).
    struct Trace
    {
        int mic = 0;   // sound mic index
        int slot = -1; // kit mic slot
        juce::String id, name;
        juce::Colour colour;
        std::vector<float> samples; // trim, library polarity and the per-hit corrections applied; no user polarity
        double firstSample = 0.0;   // file sample index of samples[0]
        double correction = 0.0;    // per-hit start correction (LIB-16)
        double offset = 0.0;        // alignment in effect (source samples)
        float sign = 1.0f;          // user polarity (mic flip x pad switch)
        float correlation = 0.0f;   // GUI-31, vs the reference at the current offsets
    };
    const std::vector<Trace>& getTraces() const noexcept { return traces; }
    int getReferenceMic() const noexcept { return referenceMic; }
    float getSmartGainDb() const noexcept { return smartGainDb; }

    // Sample of trace t at time tau (samples after the reference onset), as played (GUI-30).
    float sampleAt (const Trace& t, double tau) const;

private:
    void selectionChanged() override { reload(); }
    void kitChanged() override;
    void parametersChanged() override { updateDerived(); }
    void settingsChanged() override {}

    void reload();        // the take's audio
    void updateOffsets(); // offsets and polarity from the kit
    void updateDerived(); // correlations, sum, Smart gain
    void refreshControls();
    void ensureCustom(); // GUI-32: any change in this view switches the pad to Custom
    void runAutoAlign();
    int displayedLayer() const;

    juce::Rectangle<int> rowsArea() const;
    juce::Rectangle<int> rowBounds (int row) const; // row = trace index, traces.size() = sum
    juce::Rectangle<int> waveArea (juce::Rectangle<int> row) const;
    int traceAt (juce::Point<int> p) const;
    double pixelsPerSample() const;

    EditorContext& context;
    std::unique_ptr<ChoiceBox> padBox, layerBox, takeBox, refBox, alignByBox;
    juce::TextButton asRecordedButton { strings::alignAsRecorded }, libraryButton { strings::alignLibrary },
        customButton { strings::alignCustom };
    juce::TextButton autoAlignButton { strings::autoAlign }, resetButton { strings::resetToLibrary },
        overlayButton { strings::overlay }, playSumButton { strings::auditionSum }, playRefButton { strings::refOnly },
        playAButton { strings::abAligned }, playBButton { strings::abRaw };
    ValueControl zoom { ValueControl::Style::bar };
    juce::Label smartLabel, confidenceLabel, emptyLabel;
    std::vector<std::unique_ptr<juce::TextButton>> polarityButtons;

    engine::SoundData::Ptr sound;
    std::vector<Trace> traces;
    std::vector<float> sum;
    int referenceMic = 0;
    int layerChoice = -1; // -1 = loudest
    int take = 0;
    float zoomMs = 15.0f;
    float smartGainDb = 0.0f;
    bool smartActive = false;
    bool overlay = false;
    double rate = 48000.0;

    int dragTrace = -1;
    double dragStartOffset = 0.0;
    float dragStartX = 0.0f;

    juce::String confidenceText;
    bool aligning = false;
    juce::ThreadPool pool { juce::ThreadPoolOptions {}.withThreadName ("DrumBlend align").withNumberOfThreads (1) };
};
} // namespace drumblend
