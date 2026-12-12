#include "gui/Theme.h"

#include "DrumBlendAssets.h"

namespace drumblend::theme
{
juce::Typeface::Ptr uiTypeface (bool bold, bool semiBold)
{
    if (bold)
    {
        static const juce::Typeface::Ptr face =
            juce::Typeface::createSystemTypefaceFor (assets::InterBold_ttf, assets::InterBold_ttfSize);
        return face;
    }
    if (semiBold)
    {
        static const juce::Typeface::Ptr face =
            juce::Typeface::createSystemTypefaceFor (assets::InterSemiBold_ttf, assets::InterSemiBold_ttfSize);
        return face;
    }
    static const juce::Typeface::Ptr face =
        juce::Typeface::createSystemTypefaceFor (assets::InterRegular_ttf, assets::InterRegular_ttfSize);
    return face;
}

juce::Typeface::Ptr monoTypeface (bool semiBold)
{
    if (semiBold)
    {
        static const juce::Typeface::Ptr face = juce::Typeface::createSystemTypefaceFor (
            assets::JetBrainsMonoSemiBold_ttf, assets::JetBrainsMonoSemiBold_ttfSize);
        return face;
    }
    static const juce::Typeface::Ptr face = juce::Typeface::createSystemTypefaceFor (
        assets::JetBrainsMonoRegular_ttf, assets::JetBrainsMonoRegular_ttfSize);
    return face;
}

juce::FontOptions font (float size, bool bold)
{
    return juce::FontOptions (uiTypeface (bold, false)).withHeight (size);
}

juce::FontOptions semiBoldFont (float size)
{
    return juce::FontOptions (uiTypeface (false, true)).withHeight (size);
}

juce::FontOptions monoFont (float size, bool semiBold)
{
    return juce::FontOptions (monoTypeface (semiBold)).withHeight (size);
}

void drawCard (juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius, bool accentBorder)
{
    const auto r = bounds.reduced (0.5f);
    juce::ColourGradient fill (bg1Top, r.getX(), r.getY(), bg1, r.getX(), r.getBottom(), false);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (r, cornerRadius);

    // Subtle 1 px top-edge glass specular catch.
    g.setColour (specular);
    g.drawHorizontalLine (juce::roundToInt (r.getY() + 1.0f), r.getX() + cornerRadius * 0.8f,
                          r.getRight() - cornerRadius * 0.8f);

    g.setColour (accentBorder ? accent.withAlpha (0.85f) : line);
    g.drawRoundedRectangle (r, cornerRadius, accentBorder ? 1.5f : 1.0f);
}

void drawWell (juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius)
{
    const auto r = bounds.reduced (0.5f);
    juce::ColourGradient well (bg0.darker (0.25f), r.getX(), r.getY(), bg0.brighter (0.04f), r.getX(), r.getBottom(),
                               false);
    g.setGradientFill (well);
    g.fillRoundedRectangle (r, cornerRadius);

    // Recessed inner rim.
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawRoundedRectangle (r.reduced (0.5f), std::max (1.0f, cornerRadius - 0.5f), 1.0f);
    g.setColour (line.withAlpha (0.7f));
    g.drawRoundedRectangle (r, cornerRadius, 1.0f);
}

void drawGlow (juce::Graphics& g, juce::Point<float> centre, float glowRadius, juce::Colour colour, float peakAlpha)
{
    if (glowRadius <= 0.5f || peakAlpha <= 0.001f)
        return;
    juce::ColourGradient glow (colour.withAlpha (peakAlpha), centre.x, centre.y, colour.withAlpha (0.0f),
                               centre.x + glowRadius, centre.y, true);
    glow.addColour (0.45, colour.withAlpha (peakAlpha * 0.35f));
    g.setGradientFill (glow);
    g.fillEllipse (centre.x - glowRadius, centre.y - glowRadius, glowRadius * 2.0f, glowRadius * 2.0f);
}

void drawBrandMark (juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto c = bounds.getCentre();
    const auto r = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;

    // Ambient warm amber aura behind the obsidian badge.
    drawGlow (g, c, r * 1.55f, accent, 0.28f);

    // Machined obsidian tile with amber rim.
    juce::ColourGradient tile (bg2Top, bounds.getX(), bounds.getY(), bg0, bounds.getX(), bounds.getBottom(), false);
    g.setGradientFill (tile);
    g.fillRoundedRectangle (bounds, 7.0f);
    juce::ColourGradient rim (accentBright, bounds.getX(), bounds.getY(), accentDim, bounds.getRight(),
                              bounds.getBottom(), false);
    g.setGradientFill (rim);
    g.drawRoundedRectangle (bounds.reduced (0.75f), 6.5f, 1.5f);

    // Three layered multi-mic resonance arcs + luminous core node.
    const float rads[] { r * 0.64f, r * 0.42f };
    const juce::Colour arcCols[] { micFallback[0].withAlpha (0.85f), accentBright };
    for (int i = 0; i < 2; ++i)
    {
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, rads[i], rads[i], 0.0f, -juce::MathConstants<float>::pi * 0.68f,
                           juce::MathConstants<float>::pi * 0.68f, true);
        g.setColour (arcCols[i]);
        g.strokePath (arc, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (accent);
    g.fillEllipse (juce::Rectangle<float> (5.4f, 5.4f).withCentre (c));
    g.setColour (accentBright);
    g.fillEllipse (juce::Rectangle<float> (2.4f, 2.4f).withCentre (c.translated (-0.6f, -0.6f)));
}
} // namespace drumblend::theme
