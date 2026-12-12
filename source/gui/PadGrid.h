#pragma once

#include "gui/EditorContext.h"

#include <juce_gui_basics/juce_gui_basics.h>

// The 4 x 4 pad grid of the Kit view (SPEC GUI-10/11): name, MIDI note, colour, load state, hit flash; click
// auditions with the velocity of the click height; arrow keys move the selection; sounds dropped from the Browser are
// loaded onto the pad under the mouse.
namespace drumblend
{
class PadButton;

class PadGrid final : public juce::Component, public juce::DragAndDropTarget, private EditorContext::Listener
{
public:
    explicit PadGrid (EditorContext& context);
    ~PadGrid() override;

    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;

    // Drag description of a library sound: "sound", library root, sound id.
    static juce::var makeDragDescription (const juce::File& libraryRoot, const juce::String& soundId);
    static bool parseDragDescription (const juce::var& description, juce::File& libraryRoot, juce::String& soundId);
    // Loads a library sound onto a pad, with the "keep pad blend" setting (GUI-43). Returns an error text or "".
    static juce::String loadSound (EditorContext& context, int pad, const juce::File& libraryRoot,
                                   const juce::String& soundId);

    PadButton* getPadButton (int pad) const { return pads[static_cast<size_t> (pad)].get(); }

private:
    void selectionChanged() override;
    void kitChanged() override;
    void parametersChanged() override { kitChanged(); }
    void settingsChanged() override { kitChanged(); }
    void frame() override;
    int padAt (juce::Point<int> position) const;

    EditorContext& context;
    std::array<std::unique_ptr<PadButton>, 16> pads;
    int dropTarget = -1;
};
} // namespace drumblend
