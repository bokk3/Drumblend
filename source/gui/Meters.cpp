#include "gui/Meters.h"

#include "gui/Strings.h"
#include "gui/Theme.h"

namespace drumblend
{
namespace
{
constexpr float ticks[] { 0.0f, -6.0f, -12.0f, -18.0f, -24.0f, -36.0f, -48.0f }; // MXR-13
constexpr int clipHeight = 6;

// Zone colours pre-blended over the meter background: opaque fills are the cheapest to draw at frame rate.
const juce::Colour greenFill = theme::bg0.interpolatedWith (theme::meterGreen, 0.85f);
const juce::Colour yellowFill = theme::bg0.interpolatedWith (theme::meterYellow, 0.85f);
const juce::Colour redFill = theme::bg0.interpolatedWith (theme::meterRed, 0.85f);
} // namespace

LevelMeter::LevelMeter()
{
    setTooltip (strings::tipMeter);
    setTitle (strings::tipMeter);
    setOpaque (true); // the strip behind it is not redrawn with every meter frame
}

void LevelMeter::setSource (engine::MeterBallistics* ballistics)
{
    source = ballistics;
    shown = {};
    repaint();
}

void LevelMeter::setShowScale (bool show)
{
    showScale = show;
    repaint();
}

float LevelMeter::dbToProportion (float db) noexcept
{
    return juce::jlimit (0.0f, 1.0f, (db - theme::meterMinDb) / (theme::meterMaxDb - theme::meterMinDb));
}

void LevelMeter::refresh()
{
    if (source == nullptr)
        return;
    // Quantised to half a pixel step of a tall meter: below that nobody sees a difference.
    auto q = [] (float db) { return juce::roundToInt (dbToProportion (db) * 400.0f); };
    const std::array<int, 5> now { q (source->getPeakDb (0)), q (source->getPeakDb (1)), q (source->getRmsDb (0)),
                                   q (source->getRmsDb (1)), source->isClipped() ? 1 : 0 };
    if (now != shown)
    {
        shown = now;
        repaint (getMovingArea());
    }
}

void LevelMeter::setHorizontal (bool h)
{
    horizontal = h;
    repaint();
}

namespace
{
constexpr float tickColumn = 4.0f; // tick marks beside the bars (static: not part of the moving area)
}

juce::Rectangle<int> LevelMeter::getMovingArea() const
{
    // Bars and LED. The ticks and the scale beside them never change, so they are not repainted every frame.
    if (horizontal)
        return getLocalBounds();
    auto r = getLocalBounds().toFloat();
    if (showScale)
        r.removeFromRight (std::min (18.0f, r.getWidth() * 0.45f));
    r.removeFromRight (tickColumn);
    return r.toNearestInt();
}

void LevelMeter::paint (juce::Graphics& g)
{
    // Laid out upright; a horizontal meter maps each upright rectangle to the screen (bottom -> left). Every fill is a
    // whole-pixel rectangle without transparency: at most ten draw calls per meter and frame (GUI-04, §15.2).
    const auto w = static_cast<float> (getWidth()), h = static_cast<float> (getHeight());
    auto area = horizontal ? juce::Rectangle<float> (0.0f, 0.0f, h, w) : juce::Rectangle<float> (0.0f, 0.0f, w, h);
    auto fill = [&g, this, w] (juce::Rectangle<float> r, juce::Colour colour)
    {
        if (horizontal)
            r = { w - r.getBottom(), r.getX(), r.getHeight(), r.getWidth() };
        g.setColour (colour);
        g.fillRect (r.toNearestInt());
    };

    juce::Rectangle<float> scaleArea, tickArea;
    if (! horizontal)
    {
        if (showScale)
            scaleArea = area.removeFromRight (std::min (18.0f, area.getWidth() * 0.45f));
        tickArea = area.removeFromRight (tickColumn);
    }
    auto clip = area.removeFromTop (static_cast<float> (clipHeight));
    const auto gap = area.removeFromTop (2.0f);

    const auto clipped = source != nullptr && source->isClipped();
    fill (clip, clipped ? theme::meterRed : theme::bg0.brighter (0.06f));
    fill (gap, theme::bg1);
    fill (area, theme::bg0);

    const auto barWidth = (area.getWidth() - 1.0f) * 0.5f;
    const float zoneDb[] { theme::meterMinDb, theme::meterYellowDb, theme::meterRedDb, theme::meterMaxDb };
    const juce::Colour zoneColour[] { greenFill, yellowFill, redFill };
    for (int ch = 0; ch < 2 && source != nullptr; ++ch)
    {
        const auto bar = juce::Rectangle<float> (area.getX() + static_cast<float> (ch) * (barWidth + 1.0f), area.getY(),
                                                 barWidth, area.getHeight());
        // RMS: solid in the zone colours; peak: a 2 px line in its zone's colour.
        const auto top = bar.getBottom() - dbToProportion (source->getRmsDb (ch)) * bar.getHeight();
        for (int z = 0; z < 3; ++z)
        {
            const auto zoneTop = bar.getBottom() - dbToProportion (zoneDb[z + 1]) * bar.getHeight();
            const auto zoneBottom = bar.getBottom() - dbToProportion (zoneDb[z]) * bar.getHeight();
            if (const auto y0 = std::max (top, zoneTop); y0 < zoneBottom)
                fill (juce::Rectangle<float>::leftTopRightBottom (bar.getX(), y0, bar.getRight(), zoneBottom),
                      zoneColour[z]);
        }
        if (const auto peakDb = source->getPeakDb (ch); peakDb > theme::meterMinDb)
        {
            const auto y = bar.getBottom() - dbToProportion (peakDb) * bar.getHeight();
            fill ({ bar.getX(), y - 1.0f, bar.getWidth(), 2.0f }, theme::meterColour (peakDb));
        }
    }

    // Ticks at 0, -6, -12, -18, -24, -36, -48 (MXR-13) and the scale: only when this part is repainted.
    if (tickArea.isEmpty() || ! g.clipRegionIntersects (tickArea.getUnion (scaleArea).toNearestInt()))
        return;
    g.setColour (theme::bg1);
    g.fillRect (tickArea.getUnion (scaleArea).toNearestInt());
    g.setFont (theme::monoFont (8.5f));
    for (const auto db : ticks)
    {
        const auto y = std::round (area.getBottom() - dbToProportion (db) * area.getHeight());
        g.setColour (juce::exactlyEqual (db, 0.0f) ? theme::textPrimary : theme::textSecondary);
        g.fillRect (
            juce::Rectangle<float> (tickArea.getX() + 1.0f, y, tickArea.getWidth() - 1.0f, 1.0f).toNearestInt());
        if (! scaleArea.isEmpty())
        {
            g.setColour (theme::textSecondary);
            g.drawText (juce::String (juce::roundToInt (-db)),
                        scaleArea.withY (y - 5.0f).withHeight (10.0f).toNearestInt(),
                        juce::Justification::centredRight);
        }
    }
}

void LevelMeter::mouseDown (const juce::MouseEvent&)
{
    if (source != nullptr && source->isClipped())
    {
        source->clearClip(); // MXR-13: latched until clicked
        refresh();
    }
}

CorrelationMeter::CorrelationMeter()
{
    setTooltip (strings::tipCorrelation);
    setTitle (strings::tipCorrelation);
    setOpaque (true);
}

void CorrelationMeter::refresh()
{
    const auto now = source != nullptr ? juce::roundToInt (source->getCorrelation() * 100.0f) : 0;
    if (now != shown)
    {
        shown = now;
        repaint (getMovingArea());
    }
}

juce::Rectangle<int> CorrelationMeter::getMovingArea() const
{
    return getLocalBounds().withTrimmedBottom (11); // the -1 / 0 / +1 labels stay
}

void CorrelationMeter::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg1);
    auto area = getLocalBounds().toFloat();
    auto labels = area.removeFromBottom (11.0f);
    g.setColour (theme::bg0);
    g.fillRoundedRectangle (area, 2.0f);
    g.setColour (theme::line);
    g.drawVerticalLine (juce::roundToInt (area.getCentreX()), area.getY() + 1.0f, area.getBottom() - 1.0f);

    const auto value = static_cast<float> (shown) / 100.0f;
    const auto x = area.getX() + (value + 1.0f) * 0.5f * area.getWidth();
    g.setColour (value < 0.0f ? theme::meterRed : theme::meterGreen);
    g.fillRoundedRectangle (
        juce::Rectangle<float>::leftTopRightBottom (std::min (x, area.getCentreX()), area.getY() + 2.0f,
                                                    std::max (x, area.getCentreX()), area.getBottom() - 2.0f),
        1.5f);
    g.setColour (theme::line.withAlpha (0.8f));
    g.drawRoundedRectangle (area.reduced (0.5f), 2.0f, 1.0f);
    if (! g.clipRegionIntersects (labels.toNearestInt()))
        return;
    g.setColour (theme::textSecondary);
    g.setFont (theme::monoFont (8.5f));
    g.drawText ("-1", labels, juce::Justification::centredLeft);
    g.drawText ("0", labels, juce::Justification::centred);
    g.drawText ("+1", labels, juce::Justification::centredRight);
}
} // namespace drumblend
