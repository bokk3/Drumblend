#pragma once

#include <juce_graphics/juce_graphics.h>

// Design tokens (SPEC §14.2). All UI colours come from here; never hard-code colours in components.
namespace drumblend::theme
{
inline const juce::Colour bg0 { 0xff111317 };  // window background
inline const juce::Colour bg1 { 0xff181b20 };  // panels
inline const juce::Colour bg2 { 0xff20242b };  // raised controls, strips
inline const juce::Colour line { 0xff2c313a }; // dividers, outlines
inline const juce::Colour textPrimary { 0xffe7e9ec };
inline const juce::Colour textSecondary { 0xff9aa3ae };
inline const juce::Colour accent { 0xfff2a93b }; // replace with client brand colour

inline const juce::Colour meterGreen { 0xff4caf50 };
inline const juce::Colour meterYellow { 0xffffc107 };
inline const juce::Colour meterRed { 0xfff44336 };

// Fallback mic colours when a library does not define its own.
inline const juce::Colour micFallback[] { juce::Colour { 0xff4fc3f7 }, juce::Colour { 0xffffb74d },
                                          juce::Colour { 0xfff06292 }, juce::Colour { 0xff81c784 },
                                          juce::Colour { 0xffba68c8 }, juce::Colour { 0xff4dd0e1 },
                                          juce::Colour { 0xffffd54f }, juce::Colour { 0xff90a4ae } };
} // namespace drumblend::theme
