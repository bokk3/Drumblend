#pragma once

#include <juce_graphics/juce_graphics.h>

#include <vector>

// Geometry of the blend pad (SPEC MIX-11/12), in unit coordinates: centre (0, 0), corners on the unit circle, first
// mic at the top, y pointing down (screen coordinates).
//   2 mics: a horizontal crossfader between (-1, 0) and (1, 0).
//   3 mics: a triangle with barycentric coordinates.
//   4-8 mics: a regular polygon with mean-value coordinates (corner = 100 %, edge midpoint = 50/50 of its two mics,
//   centre = equal shares). For a triangle, mean-value coordinates are the barycentric ones.
namespace drumblend::blendpad
{
std::vector<juce::Point<float>> corners (int numMics);

// Shares (any non-negative values; normalised here) -> puck position: the weighted mean of the corners.
juce::Point<float> positionForShares (const std::vector<float>& shares);

// Puck position -> shares (sum 1). Points outside the shape are moved to its nearest point first.
std::vector<float> sharesForPosition (juce::Point<float> position, int numMics);

// The nearest point on the outline (Shift-drag: a blend of two neighbouring mics, MIX-12).
juce::Point<float> nearestEdgePoint (juce::Point<float> position, int numMics);

// Inside the shape (or on its outline)?
bool contains (juce::Point<float> position, int numMics);
} // namespace drumblend::blendpad
