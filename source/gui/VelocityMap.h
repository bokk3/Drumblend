#pragma once

#include "gui/EditorContext.h"

#include <juce_gui_basics/juce_gui_basics.h>

// The Velocity x Mic map (SPEC §14.4.2, GUI-12..15) and the velocity curve editor (GUI-16).
namespace drumblend
{
class VelocityMicMap final : public juce::Component, public juce::SettableTooltipClient, private EditorContext::Listener
{
public:
    explicit VelocityMicMap (EditorContext& context);
    ~VelocityMicMap() override;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    // Model (public for tests): one row per layer, top = highest velocities.
    struct Row
    {
        int layer = 0;
        int lo = 1, hi = 127;
        juce::String name;
        bool enabled = true, overridden = false, locked = false;
        std::array<float, 8> shares {}; // per kit slot
    };
    const std::vector<Row>& getRows() const noexcept { return rows; }
    void rebuild();

private:
    void selectionChanged() override { rebuild(); }
    void kitChanged() override { rebuild(); }
    void parametersChanged() override { rebuild(); }
    void frame() override;

    juce::Rectangle<float> mapArea() const;
    float velocityToY (float velocity) const; // the top edge of `velocity`
    int rowAt (float y) const;                // index into rows, -1 = none
    int boundaryAt (float y) const;           // boundary below rows[i] (between i and i + 1), -1 = none
    juce::Rectangle<float> tagArea (const Row& row) const;
    void showRowMenu (int rowIndex);
    void editBoundary (int boundary);
    void setBoundary (int boundary, int lowOfUpper);

    EditorContext& context;
    std::vector<Row> rows;
    std::vector<std::pair<int, int>> zones; // per layer, as stored (custom or library)
    int dragBoundary = -1;
    float dragStartY = 0.0f;
    int dragStartValue = 0;
    int hoverBoundary = -1;
    float shownMarker = -1.0f, shownFlash = 0.0f;
    int shownLayer = -1;
};

class CurveEditor final : public juce::Component, public juce::SettableTooltipClient, private EditorContext::Listener
{
public:
    explicit CurveEditor (EditorContext& context);
    ~CurveEditor() override;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

    // VEL-01: shaped velocity for input v.
    static float shape (int v, float curve, int vMin, int vMax);

private:
    void selectionChanged() override { repaint(); }
    void kitChanged() override { repaint(); }
    juce::Rectangle<float> graphArea() const;

    EditorContext& context;
    enum class DragTarget
    {
        curve,
        minimum,
        maximum,
        fixed
    };
    DragTarget target = DragTarget::curve;
    float startValue = 0.0f;
    float startY = 0.0f;
};
} // namespace drumblend
