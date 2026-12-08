#include "gui/EditorContext.h"

#include "PluginProcessor.h"
#include "gui/Theme.h"

namespace drumblend
{
namespace
{
constexpr double flashSeconds = 0.12; // pad hit flash decay (§14.2)
} // namespace

EditorContext::EditorContext (DrumBlendProcessor& p)
    : processor (p)
    , kit (p.getKit())
    , parameters (p.getParameterState())
    , settings (p.getSettings())
    , registry (p.getRegistry())
{
    processor.addListener (this);
    settings.addChangeListener (this);
    registry.addChangeListener (this);
    noteNames = settings.get().noteNames;
    slots = kit.getMicSlots();
    lastKitChange = kit.getChangeCount();
    for (int pad = 0; pad < 16; ++pad)
    {
        seenTriggers[static_cast<size_t> (pad)] = processor.getEngine().getPadActivity (pad).triggers.load();
        lastLayer[static_cast<size_t> (pad)] = -1;
    }
}

EditorContext::~EditorContext()
{
    registry.removeChangeListener (this);
    settings.removeChangeListener (this);
    processor.removeListener (this);
}

void EditorContext::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &registry)
    {
        listeners.call ([] (Listener& l) { l.librariesChanged(); });
        return;
    }
    noteNames = settings.get().noteNames;
    listeners.call ([] (Listener& l) { l.settingsChanged(); });
}

void EditorContext::selectPad (int pad)
{
    pad = juce::jlimit (0, 15, pad);
    if (pad == selectedPad)
        return;
    selectedPad = pad;
    editLayer = -1;
    listeners.call ([] (Listener& l) { l.selectionChanged(); });
}

void EditorContext::setEditLayer (int layer)
{
    if (layer == editLayer)
        return;
    editLayer = layer;
    listeners.call ([] (Listener& l) { l.selectionChanged(); });
}

void EditorContext::tick()
{
    auto& engine = processor.getEngine();
    const auto now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    const auto elapsed = lastFrame > 0.0 ? std::min (0.25, now - lastFrame) : 0.0;
    lastFrame = now;

    // Meters (MXR-14): every tap is taken each frame, so the next frame shows only new audio.
    const auto rate = engine.getSampleRate();
    for (int pad = 0; pad < 16; ++pad)
        padMeters[static_cast<size_t> (pad)].update (engine.getPadMeter (pad).take(), elapsed, rate);
    masterMeter.update (engine.getMasterMeter().take(), elapsed, rate);
    loudness.update (engine.getMasterLoudness().take(), elapsed, rate);

    // Pad flashes (GUI-10, GUI-15): brightness from the velocity, 120 ms decay.
    const auto decay = static_cast<float> (elapsed / flashSeconds);
    for (int pad = 0; pad < 16; ++pad)
    {
        const auto i = static_cast<size_t> (pad);
        const auto& activity = engine.getPadActivity (pad);
        const auto triggers = activity.triggers.load();
        if (triggers != seenTriggers[i])
        {
            seenTriggers[i] = triggers;
            flash[i] = static_cast<float> (activity.velocity.load()) / 127.0f;
            layerFlash[i] = 1.0f;
            lastVelocity[i] = activity.shapedVelocity.load();
            lastLayer[i] = activity.layer.load();
            midiFlash = 1.0f;
        }
        else
        {
            flash[i] = std::max (0.0f, flash[i] - decay);
            layerFlash[i] = std::max (0.0f, layerFlash[i] - decay * 0.25f); // the played row stays lit a little longer
        }
    }
    midiFlash = std::max (0.0f, midiFlash - decay * 0.5f);

    if (const auto change = kit.getChangeCount(); change != lastKitChange)
    {
        lastKitChange = change;
        slots = kit.getMicSlots();
        listeners.call ([] (Listener& l) { l.kitChanged(); });
    }
    if (parametersDirty.exchange (false))
        listeners.call ([] (Listener& l) { l.parametersChanged(); });

    listeners.call ([] (Listener& l) { l.frame(); });
}

juce::String EditorContext::padName (int pad) const
{
    if (const auto name = kit.getPadProperty (pad, state::kitIds::padName).toString(); name.isNotEmpty())
        return name;
    if (const auto category = kit.getPadCategory (pad); category.isNotEmpty())
        return category;
    if (const auto sound = kit.getPadProperty (pad, state::kitIds::soundName).toString(); sound.isNotEmpty())
        return sound;
    return "Pad " + juce::String (pad + 1);
}

juce::Colour EditorContext::padColour (int pad) const
{
    const auto text = kit.getPadProperty (pad, state::kitIds::colour).toString();
    return text.isNotEmpty() ? juce::Colour::fromString (text) : juce::Colours::transparentBlack;
}

juce::String EditorContext::noteText (int note) const
{
    return state::noteName (note, noteNames);
}

juce::Colour EditorContext::micColour (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, 8))
        return theme::textSecondary;
    const auto& info = slots[static_cast<size_t> (slot)];
    return info.colour.isTransparent() ? theme::micFallback[slot] : info.colour;
}

void EditorContext::audition (int pad, int velocity)
{
    processor.getEngine().audition (pad, juce::jlimit (1, 127, velocity));
}
} // namespace drumblend
