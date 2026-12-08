#include "state/UndoHistory.h"

namespace drumblend::state
{
class UndoHistory::Step final : public juce::UndoableAction
{
public:
    Step (UndoHistory& h, Snapshot b, Snapshot a)
        : history (h)
        , before (std::move (b))
        , after (std::move (a))
    {
    }

    bool perform() override
    {
        // The first perform happens right after the user's edit: the state is already "after".
        if (first)
        {
            first = false;
            return true;
        }
        history.apply (after);
        return true;
    }

    bool undo() override
    {
        history.apply (before);
        return true;
    }

    int getSizeInUnits() override { return 1; }

private:
    UndoHistory& history;
    Snapshot before, after;
    bool first = true;
};

bool UndoHistory::Snapshot::sameAs (const Snapshot& other) const
{
    return parameters == other.parameters && kit.isEquivalentTo (other.kit);
}

UndoHistory::UndoHistory (juce::AudioProcessor& p, KitManager& k)
    : processor (p)
    , kit (k)
{
    current = capture();
    processor.addListener (this);
    kit.onUserEdit = [this] { requestCheckpoint(); };
}

UndoHistory::~UndoHistory()
{
    kit.onUserEdit = nullptr;
    processor.removeListener (this);
    cancelPendingUpdate();
    stopTimer();
}

UndoHistory::Snapshot UndoHistory::capture() const
{
    Snapshot s;
    s.kit = kit.getState();
    // Load results the loader writes into the kit (recommended choke group, portable references) are not edits.
    for (auto pad : s.kit)
        for (const auto* id : { &kitIds::libraryName, &kitIds::fingerprint })
            pad.removeProperty (*id, nullptr);
    const auto& parameters = processor.getParameters();
    s.parameters.reserve (static_cast<size_t> (parameters.size()));
    for (auto* parameter : parameters)
        s.parameters.push_back (parameter->getValue());
    return s;
}

void UndoHistory::apply (const Snapshot& snapshot)
{
    const juce::ScopedValueSetter<bool> guard (applying, true);
    const auto& parameters = processor.getParameters();
    for (int i = 0; i < parameters.size() && i < static_cast<int> (snapshot.parameters.size()); ++i)
    {
        auto* parameter = parameters[i];
        const auto value = snapshot.parameters[static_cast<size_t> (i)];
        if (juce::exactlyEqual (parameter->getValue(), value))
            continue;
        parameter->beginChangeGesture(); // the host records the change, as for a GUI edit
        parameter->setValueNotifyingHost (value);
        parameter->endChangeGesture();
    }
    if (! snapshot.kit.isEquivalentTo (current.kit))
        kit.setState (snapshot.kit, false);
    current = snapshot;
    cancelPendingUpdate(); // the gestures above are not new steps
}

void UndoHistory::requestCheckpoint()
{
    if (! applying)
        triggerAsyncUpdate(); // any thread (auto-align finishes on a background thread)
}

void UndoHistory::requestClear()
{
    if (juce::MessageManager::existsAndIsCurrentThread())
        clear();
    else
    {
        clearRequested = true;
        triggerAsyncUpdate();
    }
}

void UndoHistory::handleAsyncUpdate()
{
    if (clearRequested.exchange (false))
    {
        clear();
        return;
    }
    // One drag = one step: wait until the mouse is released.
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
    {
        startTimer (50);
        return;
    }
    checkpoint();
}

void UndoHistory::timerCallback()
{
    if (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        return;
    stopTimer();
    checkpoint();
}

void UndoHistory::checkpoint (const juce::String& description)
{
    if (applying)
        return;
    auto now = capture();
    if (now.sameAs (current))
        return;
    manager.beginNewTransaction (description);
    manager.perform (new Step (*this, current, now));
    current = std::move (now);
    ++numSteps;
    if (onCheckpoint != nullptr && description.isEmpty())
        onCheckpoint();
}

void UndoHistory::clear()
{
    cancelPendingUpdate();
    stopTimer();
    manager.clearUndoHistory();
    current = capture();
    numSteps = 0;
}

bool UndoHistory::undo()
{
    checkpoint(); // an edit that is still waiting becomes the step being undone
    return manager.undo();
}

bool UndoHistory::redo()
{
    return manager.redo();
}
} // namespace drumblend::state
