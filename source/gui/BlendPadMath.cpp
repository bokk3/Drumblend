#include "gui/BlendPadMath.h"

#include <cmath>
#include <limits>
#include <numbers>

namespace drumblend::blendpad
{
namespace
{
constexpr float epsilon = 1.0e-6f;

float cross (juce::Point<float> a, juce::Point<float> b) noexcept
{
    return a.x * b.y - a.y * b.x;
}

float dot (juce::Point<float> a, juce::Point<float> b) noexcept
{
    return a.x * b.x + a.y * b.y;
}

juce::Point<float> closestOnSegment (juce::Point<float> p, juce::Point<float> a, juce::Point<float> b, float& t)
{
    const auto ab = b - a;
    const auto lengthSquared = dot (ab, ab);
    t = lengthSquared > epsilon ? juce::jlimit (0.0f, 1.0f, dot (p - a, ab) / lengthSquared) : 0.0f;
    return a + ab * t;
}
} // namespace

std::vector<juce::Point<float>> corners (int numMics)
{
    std::vector<juce::Point<float>> result;
    if (numMics == 2)
        return { { -1.0f, 0.0f }, { 1.0f, 0.0f } };
    for (int i = 0; i < numMics; ++i)
    {
        const auto angle = -std::numbers::pi_v<float> * 0.5f +
                           2.0f * std::numbers::pi_v<float> * static_cast<float> (i) / static_cast<float> (numMics);
        result.emplace_back (std::cos (angle), std::sin (angle));
    }
    return result;
}

juce::Point<float> positionForShares (const std::vector<float>& shares)
{
    const auto c = corners (static_cast<int> (shares.size()));
    float total = 0.0f;
    juce::Point<float> sum;
    for (size_t i = 0; i < shares.size(); ++i)
    {
        const auto w = std::max (0.0f, shares[i]);
        sum += c[i] * w;
        total += w;
    }
    return total > epsilon ? sum / total : juce::Point<float>();
}

bool contains (juce::Point<float> p, int numMics)
{
    if (numMics < 3)
        return std::abs (p.y) < epsilon && std::abs (p.x) <= 1.0f;
    const auto c = corners (numMics);
    // Corners run clockwise on screen (y down): inside = on the same side of every edge.
    for (size_t i = 0; i < c.size(); ++i)
        if (cross (c[(i + 1) % c.size()] - c[i], p - c[i]) < -epsilon)
            return false;
    return true;
}

juce::Point<float> nearestEdgePoint (juce::Point<float> p, int numMics)
{
    const auto c = corners (numMics);
    if (c.size() < 2)
        return {};
    if (numMics == 2)
    {
        float t = 0.0f;
        return closestOnSegment (p, c[0], c[1], t);
    }
    auto best = c[0];
    auto bestDistance = std::numeric_limits<float>::max();
    for (size_t i = 0; i < c.size(); ++i)
    {
        float t = 0.0f;
        const auto q = closestOnSegment (p, c[i], c[(i + 1) % c.size()], t);
        if (const auto d = q.getDistanceSquaredFrom (p); d < bestDistance)
        {
            bestDistance = d;
            best = q;
        }
    }
    return best;
}

std::vector<float> sharesForPosition (juce::Point<float> p, int numMics)
{
    std::vector<float> shares (static_cast<size_t> (std::max (0, numMics)), 0.0f);
    if (numMics <= 0)
        return shares;
    if (numMics == 1)
        return { 1.0f };
    if (numMics == 2)
    {
        const auto t = juce::jlimit (0.0f, 1.0f, (p.x + 1.0f) * 0.5f);
        return { 1.0f - t, t };
    }

    if (! contains (p, numMics))
        p = nearestEdgePoint (p, numMics);

    const auto c = corners (numMics);
    const auto n = c.size();
    std::vector<juce::Point<float>> s (n);
    std::vector<float> r (n);
    for (size_t i = 0; i < n; ++i)
    {
        s[i] = c[i] - p;
        r[i] = s[i].getDistanceFromOrigin();
        if (r[i] < 1.0e-5f)
        {
            shares[i] = 1.0f; // on a corner
            return shares;
        }
    }
    // On an edge: linear between its two corners.
    for (size_t i = 0; i < n; ++i)
    {
        const auto j = (i + 1) % n;
        if (std::abs (cross (s[i], s[j])) < 1.0e-6f && dot (s[i], s[j]) < 0.0f)
        {
            const auto t = r[i] / (r[i] + r[j]);
            shares[i] = 1.0f - t;
            shares[j] = t;
            return shares;
        }
    }

    // Mean-value coordinates (Floater): w_i = (tan(a_{i-1}/2) + tan(a_i/2)) / r_i, a_i = angle between s_i, s_{i+1}.
    std::vector<float> tanHalf (n);
    for (size_t i = 0; i < n; ++i)
    {
        const auto j = (i + 1) % n;
        const auto area = std::abs (cross (s[i], s[j]));
        tanHalf[i] = (r[i] * r[j] - dot (s[i], s[j])) / area;
    }
    float total = 0.0f;
    for (size_t i = 0; i < n; ++i)
    {
        shares[i] = (tanHalf[(i + n - 1) % n] + tanHalf[i]) / r[i];
        total += shares[i];
    }
    for (auto& w : shares)
        w /= total;
    return shares;
}
} // namespace drumblend::blendpad
