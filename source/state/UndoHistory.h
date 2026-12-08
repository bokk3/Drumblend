#pragma once

#include "state/KitManager.h"

#include <juce_audio_processors/juce_audio_processors.h>

// Undo/redo for kit edits and GUI parameter changes (SPEC ST-10), 100 steps, with juce::UndoManager.
//
// A step is the difference between two snapshots of the user state (kit tree + every parameter value). A snapshot is
// taken after each user action: the end of a parameter gesture (every GUI edit of a parameter is a gesture; host
// automation is not) or a kit edit through the KitManager API. While a mouse button is down the step waits, so one drag
// is one step. Undo/redo restores the parameters (notifying the host) and the kit without reloading unchanged sounds.
namespace drumblend::state
{
class UndoHistory final : private juce::AudioProcessorListener, private juce::AsyncUpdater, private juce::Timer
{
public:
    static constexpr int maxSteps = 100;

    UndoHistory (juce::AudioProcessor& processor, KitManager& kit);
    ~UndoHistory() override;

    bool canUndo() const { return manager.canUndo(); }
    bool canRedo() const { return manager.canRedo(); }
    bool undo();
    bool redo();
    juce::String getUndoDescription() const { return manager.getUndoDescription(); }
    juce::String getRedoDescription() const { return manager.getRedoDescription(); }

    // Records a step now if the state changed since the last one (also called after a preset load, with its name).
    void checkpoint (const juce::String& description = {});
    // Forgets every step and takes the current state as the start (a new project or host state).
    void clear();
    void requestClear();                // any thread: clear() on the message thread (setStateInformation, ST-03)
    std::function<void()> onCheckpoint; // after a user step was recorded (the preset's "modified" mark)

    int getNumSteps() const { return numSteps; }
    bool isCheckpointPending() const { return isUpdatePending() || isTimerRunning(); }

    struct Snapshot
    {
        juce::ValueTree kit;
        std::vector<float> parameters; // normalised, in parameter index order

        bool sameAs (const Snapshot& other) const;
    };
    Snapshot capture() const;
    void apply (const Snapshot& snapshot);

private:
    class Step;

    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int) override { requestCheckpoint(); }
    void handleAsyncUpdate() override;
    void timerCallback() override;
    void requestCheckpoint();

    juce::AudioProcessor& processor;
    KitManager& kit;
    juce::UndoManager manager { maxSteps, maxSteps };
    Snapshot current;
    bool applying = false;
    int numSteps = 0;
    std::atomic<bool> clearRequested { false };
};
} // namespace drumblend::state
