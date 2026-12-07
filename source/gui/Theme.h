#pragma once

#include <juce_graphics/juce_graphics.h>

// Design tokens (SPEC §14.2). All UI colours, fonts and metrics come from here; never hard-code them in components.
namespace drumblend::theme
{
inline const juce::Colour bg0 { 0xff111317 };  // window background
inline const juce::Colour bg1 { 0xff181b20 };  // panels
inline const juce::Colour bg2 { 0xff20242b };  // raised controls, strips
inline const juce::Colour line { 0xff2c313a }; // dividers, outlines
inline const juce::Colour textPrimary { 0xffe7e9ec };
inline const juce::Colour textSecondary { 0xff9aa3ae };
inline const juce::Colour accent { 0xfff2a93b };   // replace with client brand colour
inline const juce::Colour onAccent { 0xff111317 }; // text on accent fills

inline const juce::Colour meterGreen { 0xff4caf50 };
inline const juce::Colour meterYellow { 0xffffc107 };
inline const juce::Colour meterRed { 0xfff44336 };
inline const juce::Colour warning { 0xffffc107 };
inline const juce::Colour error { 0xfff44336 };
inline const juce::Colour mute { 0xffe57373 };
inline const juce::Colour solo { 0xffffd54f };

// Fallback mic colours when a library does not define its own.
inline const juce::Colour micFallback[] { juce::Colour { 0xff4fc3f7 }, juce::Colour { 0xffffb74d },
                                          juce::Colour { 0xfff06292 }, juce::Colour { 0xff81c784 },
                                          juce::Colour { 0xffba68c8 }, juce::Colour { 0xff4dd0e1 },
                                          juce::Colour { 0xffffd54f }, juce::Colour { 0xff90a4ae } };

// Pad colours offered in the pad context menu (and the default: none = neutral strip).
inline const juce::Colour padPalette[] { juce::Colour { 0xffef5350 }, juce::Colour { 0xffffa726 },
                                         juce::Colour { 0xffffee58 }, juce::Colour { 0xff66bb6a },
                                         juce::Colour { 0xff26c6da }, juce::Colour { 0xff42a5f5 },
                                         juce::Colour { 0xff7e57c2 }, juce::Colour { 0xffec407a },
                                         juce::Colour { 0xff8d6e63 }, juce::Colour { 0xff78909c } };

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

// Typography: 11 / 13 / 15 / 20 px (§14.2). Inter is not embedded yet (see DECISIONS D-0039): the platform UI font.
inline constexpr float textSmall = 11.0f;
inline constexpr float textBody = 13.0f;
inline constexpr float textLarge = 15.0f;
inline constexpr float textTitle = 20.0f;

inline juce::FontOptions font (float size, bool bold = false)
{
    return juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain);
}

// Metrics: 4 px grid, 6 px radius, 1 px lines.
inline constexpr int grid = 4;
inline constexpr float radius = 6.0f;
inline constexpr int headerHeight = 64;
inline constexpr int statusHeight = 24;
inline constexpr int stripWidth = 64;       // GUI-20
inline constexpr int narrowStripWidth = 48; // GUI-20
} // namespace drumblend::theme
