#include "library/LibraryModel.h"

namespace drumblend::library
{
juce::String toString (MicKind kind)
{
    switch (kind)
    {
        case MicKind::close:
            return "close";
        case MicKind::overhead:
            return "overhead";
        case MicKind::room:
            return "room";
        case MicKind::other:
            break;
    }
    return "other";
}

MicKind micKindFromString (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (t == "close")
        return MicKind::close;
    if (t == "overhead")
        return MicKind::overhead;
    if (t == "room")
        return MicKind::room;
    return MicKind::other;
}

const MicDefinition* LibraryDefinition::findMic (const juce::String& micId) const
{
    for (const auto& mic : mics)
        if (mic.id == micId)
            return &mic;
    return nullptr;
}

int LibraryDefinition::indexOfMic (const juce::String& micId) const
{
    for (size_t i = 0; i < mics.size(); ++i)
        if (mics[i].id == micId)
            return static_cast<int> (i);
    return -1;
}

bool HitCorrection::isIdentity() const noexcept
{
    return startOffset == 0.0 && polarity == 1 && gainDb == 0.0f && dc == 0.0f;
}

int SoundDefinition::numRoundRobinsMax() const noexcept
{
    int result = 0;
    for (const auto& layer : layers)
        result = std::max (result, static_cast<int> (layer.rr.size()));
    return result;
}
} // namespace drumblend::library
