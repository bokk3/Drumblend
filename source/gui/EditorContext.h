#pragma once

#include "engine/Metering.h"
#include "library/LibraryRegistry.h"
#include "state/KitManager.h"
#include "state/Settings.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <cstddef>

// State shared by every view of one editor (SPEC §14): the selection (GUI-23), the frame clock that drives meters and
// animations (GUI-04), change notifications from the kit and the parameters, meter ballistics, and small helpers.
// The GUI reads engine data only through atomics (meters, pad activity) and edits through the kit and the
// parameters (GUI-05).
namespace drumblend
{
class DrumBlendProcessor;

// True when the component and all its parents are visible: the active view (the frame clock only runs while the
// editor's window is on screen, so this is all a view needs to know before animating).
inline bool isVisibleInEditor (const juce::Component& component)
{
    for (auto* c = &component; c != nullptr; c = c->getParentComponent())
        if (! c->isVisible())
            return false;
    return true;
}

enum class View
{
    kit,
    mixer,
    align,
    browser
};

class EditorContext : private juce::AudioProcessorListener, private juce::ChangeListener
{
public:
    explicit EditorContext (DrumBlendProcessor& processor);
    ~EditorContext() override;

    DrumBlendProcessor& processor;
    state::KitManager& kit;
    juce::AudioProcessorValueTreeState& parameters;
    state::Settings& settings;
    library::LibraryRegistry& registry;

    struct Listener
    {
        virtual ~Listener() = default;
        virtual void selectionChanged() {}
        virtual void kitChanged() {}        // kit state or a pad's load state changed
        virtual void parametersChanged() {} // any automatable parameter changed (host automation included)
        virtual void settingsChanged() {}
        virtual void librariesChanged() {} // the library registry changed (import, removal, rename, LIB-19)
        virtual void frame() {}            // once per display frame while the editor is open
    };
    void addListener (Listener* l) { listeners.add (l); }
    void removeListener (Listener* l) { listeners.remove (l); }

    // Called by the editor once per display frame.
    void tick();

    // Selection (GUI-23): one pad, and which blend the Mic Blend panel edits (-1 = the pad's, else a layer).
    int getSelectedPad() const noexcept { return selectedPad; }
    void selectPad (int pad);
    int getEditLayer() const noexcept { return editLayer; }
    void setEditLayer (int layer);

    // Live data, updated in tick().
    engine::MeterBallistics& getPadMeter (int pad) { return padMeters[static_cast<size_t> (pad)]; }
    engine::MeterBallistics& getMasterMeter() { return masterMeter; }
    float getMomentaryLoudness() const noexcept { return loudness.getMomentaryLufs(); }
    float getPadFlash (int pad) const noexcept { return flash[static_cast<size_t> (pad)]; } // 0..1, GUI-10
    int getLastLayer (int pad) const noexcept { return lastLayer[static_cast<size_t> (pad)]; }
    float getLastVelocity (int pad) const noexcept { return lastVelocity[static_cast<size_t> (pad)]; }
    float getLayerFlash (int pad) const noexcept { return layerFlash[static_cast<size_t> (pad)]; }
    bool hadMidiRecently() const noexcept { return midiFlash > 0.0f; }

    // Helpers.
    juce::String padName (int pad) const;   // user name, else the sound's category, else its name, else "Pad n"
    juce::Colour padColour (int pad) const; // transparent = none chosen
    juce::String noteText (int note) const;
    const std::array<state::KitManager::MicSlotInfo, 8>& micSlots() const noexcept { return slots; }
    juce::Colour micColour (int slot) const;
    void audition (int pad, int velocity);

    // Navigation, set by the editor.
    std::function<void (View)> showView;
    std::function<void()> showSettings;
    std::function<void (const juce::String&)> showMessage; // a short message in the status bar
    // The Import Wizard (§14.4.7): a new import (source may be empty), adding sounds to / re-importing / converting a
    // registered library.
    std::function<void (const juce::File& source)> startImport;
    enum class LibraryAction
    {
        addSounds,
        reimport,
        convert,
        editMics
    };
    std::function<void (const juce::String& libraryId, LibraryAction action)> manageLibrary;

    // Clipboards shared by the views.
    juce::ValueTree padClipboard;
    std::optional<std::array<float, 8>> blendClipboard;

private:
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override { parametersDirty = true; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    juce::ListenerList<Listener> listeners;
    int selectedPad = 0;
    int editLayer = -1;

    std::atomic<bool> parametersDirty { false };
    std::uint32_t lastKitChange = 0;
    std::array<state::KitManager::MicSlotInfo, 8> slots {};
    state::NoteNames noteNames = state::NoteNames::c3;

    std::array<engine::MeterBallistics, 16> padMeters;
    engine::MeterBallistics masterMeter;
    engine::LoudnessMeter loudness;
    double lastFrame = 0.0;

    std::array<std::uint32_t, 16> seenTriggers {};
    std::array<float, 16> flash {}, layerFlash {}, lastVelocity {};
    std::array<int, 16> lastLayer {};
    float midiFlash = 0.0f;
};
} // namespace drumblend
