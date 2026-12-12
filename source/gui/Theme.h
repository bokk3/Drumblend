#pragma once

#include <juce_graphics/juce_graphics.h>

// Design tokens & drawing primitives (SPEC §14.2, DECISIONS D-0061: Studio Obsidian & Luminous Amber).
// All UI colours, fonts, surfaces and metrics come from here; never hard-code them in components.
namespace drumblend::theme
{
// Deep obsidian surface hierarchy (darkest well -> elevated cards -> raised controls -> hover).
inline const juce::Colour bg0 { 0xff0b0d12 };        // window canvas, recessed wells, meters
inline const juce::Colour bg1 { 0xff12161f };        // card / panel base
inline const juce::Colour bg1Top { 0xff171c27 };     // subtle top sheen for card gradients
inline const juce::Colour bg2 { 0xff1c222e };        // raised controls, pads, strips
inline const juce::Colour bg2Top { 0xff232a38 };     // subtle top highlight for raised controls
inline const juce::Colour bg2Hover { 0xff283142 };   // hovered interactive surface
inline const juce::Colour line { 0xff2a3242 };       // crisp borders, dividers
inline const juce::Colour lineBright { 0xff3b465c }; // active/hovered outline
inline const juce::Colour specular { 0x16ffffff };   // 1 px top-edge glass/anodised specular highlight

inline const juce::Colour textPrimary { 0xffeef2f7 };
inline const juce::Colour textSecondary { 0xff8d98ab };
inline const juce::Colour accent { 0xfff5a623 };       // luminous studio amber
inline const juce::Colour accentBright { 0xffffc45c }; // specular amber highlight
inline const juce::Colour accentDim { 0xffb87412 };    // deep amber gradient floor
inline const juce::Colour onAccent { 0xff0b0d12 };     // dark text on luminous amber fills

inline const juce::Colour meterGreen { 0xff2ee58b };
inline const juce::Colour meterYellow { 0xfff5b923 };
inline const juce::Colour meterRed { 0xffff4d5e };
inline const juce::Colour warning { 0xfff5b923 };
inline const juce::Colour error { 0xffff4d5e };
inline const juce::Colour mute { 0xffff5c70 };
inline const juce::Colour solo { 0xffffd24c };

// Fallback mic colours when a library does not define its own.
inline const juce::Colour micFallback[] { juce::Colour { 0xff38bdf8 }, juce::Colour { 0xfff5a623 },
                                          juce::Colour { 0xfff45b97 }, juce::Colour { 0xff34d399 },
                                          juce::Colour { 0xffa78bfa }, juce::Colour { 0xff22d3ee },
                                          juce::Colour { 0xfffacc15 }, juce::Colour { 0xff94a3b8 } };

// Pad colours offered in the pad context menu (and the default: none = neutral strip).
inline const juce::Colour padPalette[] { juce::Colour { 0xffff5c6c }, juce::Colour { 0xfff59e2b },
                                         juce::Colour { 0xfffacc15 }, juce::Colour { 0xff34d399 },
                                         juce::Colour { 0xff22d3ee }, juce::Colour { 0xff38bdf8 },
                                         juce::Colour { 0xff818cf8 }, juce::Colour { 0xfff45b97 },
                                         juce::Colour { 0xffa88b73 }, juce::Colour { 0xff7b8fa6 } };

// Meter scale (MXR-13).
inline constexpr float meterMinDb = -60.0f;
inline constexpr float meterMaxDb = 6.0f;
inline constexpr float meterYellowDb = -18.0f;
inline constexpr float meterRedDb = -3.0f;

inline juce::Colour meterColour (float db) noexcept
{
    if (db >= meterRedDb)
        return meterRed;
    if (db >= meterYellowDb)
        return meterYellow;
    return meterGreen;
}

// Typography: embedded Inter 4.1 (UI) + JetBrains Mono (tabular numeric readouts), D-0061.
inline constexpr float textSmall = 11.0f;
inline constexpr float textBody = 13.0f;
inline constexpr float textLarge = 15.0f;
inline constexpr float textTitle = 20.0f;

juce::Typeface::Ptr uiTypeface (bool bold = false, bool semiBold = false);
juce::Typeface::Ptr monoTypeface (bool semiBold = false);

juce::FontOptions font (float size, bool bold = false);
juce::FontOptions semiBoldFont (float size);
juce::FontOptions monoFont (float size, bool semiBold = false);

// Metrics: 4 px grid, 8 px card radius, 1 px lines.
inline constexpr int grid = 4;
inline constexpr float radius = 8.0f;
inline constexpr float controlRadius = 5.0f;
inline constexpr int headerHeight = 64;
inline constexpr int statusHeight = 24;
inline constexpr int stripWidth = 64;       // GUI-20
inline constexpr int narrowStripWidth = 48; // GUI-20

// Shared 2027 Studio Obsidian surface & glow primitives (GPU-friendly vector gradients, zero blur passes).
void drawCard (juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius = radius,
               bool accentBorder = false);
void drawWell (juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius = controlRadius);
void drawGlow (juce::Graphics& g, juce::Point<float> centre, float glowRadius, juce::Colour colour,
               float peakAlpha = 0.35f);
void drawBrandMark (juce::Graphics& g, juce::Rectangle<float> bounds);
} // namespace drumblend::theme
