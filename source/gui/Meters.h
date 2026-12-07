#pragma once

#include "engine/Metering.h"

#include <juce_gui_basics/juce_gui_basics.h>

// Meter drawing (SPEC MXR-13): stereo peak + RMS bars on a -60 ... +6 dBFS scale with a latching clip LED, and the
// correlation meter (PH-16). The ballistics live in the EditorContext; these components only draw them and repaint
// when what they show has changed (nothing redraws while idle, §14.2).
namespace drumblend
{
class LevelMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    LevelMeter();
    void setSource (engine::MeterBallistics* ballistics);
    void setShowScale (bool show);
    void setHorizontal (bool horizontal);       // left = quiet, right = loud, clip LED on the right
    void refresh();                             // once per frame
    juce::Rectangle<int> getMovingArea() const; // what refresh() repaints: bars and LED, not the scale

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override; // a click clears the clip LED

    static float dbToProportion (float db) noexcept; // 0 at the bottom of the scale, 1 at the top

private:
    engine::MeterBallistics* source = nullptr;
    bool showScale = false;
    bool horizontal = false;
    std::array<int, 5> shown {}; // quantised peak L/R, RMS L/R, clip: repaint only when they change
};

class CorrelationMeter final : public juce::Component, public juce::SettableTooltipClient
{
public:
    CorrelationMeter();
    void setSource (const engine::MeterBallistics* ballistics) { source = ballistics; }
    void refresh();
    juce::Rectangle<int> getMovingArea() const; // the bar, not the labels
    void paint (juce::Graphics&) override;

private:
    const engine::MeterBallistics* source = nullptr;
    int shown = 0;
};
} // namespace drumblend
