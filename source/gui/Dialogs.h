#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Small asynchronous dialogs shared by the views (no modal loops: hosts dislike them).
namespace drumblend::dialogs
{
// Asks for one or more text fields; `done` gets the values when the user presses OK.
void askForText (juce::Component* parent, const juce::String& title, const juce::String& prompt,
                 const juce::StringArray& labels, const juce::StringArray& initial,
                 std::function<void (const juce::StringArray&)> done);

// OK/cancel question; `done` runs only on OK.
void confirm (juce::Component* parent, const juce::String& title, const juce::String& message,
              const juce::String& okText, std::function<void()> done);

// Name -> preset file in `folder`; asks before replacing an existing file. `done` gets the file to write.
void askForPresetFile (juce::Component* parent, const juce::String& title, const juce::File& folder,
                       const juce::String& extension, const juce::String& initialName,
                       std::function<void (const juce::File&)> done);
} // namespace drumblend::dialogs
