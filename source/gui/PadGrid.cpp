#include "gui/PadGrid.h"

#include "PluginProcessor.h"
#include "gui/Dialogs.h"
#include "gui/Strings.h"
#include "gui/Theme.h"
#include "state/BlendCommands.h"

namespace drumblend
{
class PadButton final : public juce::Component, public juce::SettableTooltipClient
{
public:
    PadButton (EditorContext& c, int index)
        : context (c)
        , pad (index)
    {
        setTooltip (strings::tipPad);
        setWantsKeyboardFocus (false);
        refresh();
    }

    void refresh()
    {
        name = context.padName (pad);
        status = context.kit.getPadStatus (pad);
        colour = context.padColour (pad);
        const auto notes = context.kit.getPadNotes (pad);
        note = notes.isEmpty() ? juce::String() : context.noteText (notes[0]);
        setTitle ("Pad " + juce::String (pad + 1) + " " + name);
        repaint();
    }

    void setSelected (bool s)
    {
        if (s != selected)
        {
            selected = s;
            repaint();
        }
    }
    void setDropHighlight (bool d)
    {
        if (d != dropHighlight)
        {
            dropHighlight = d;
            repaint();
        }
    }
    void setFlash (float f)
    {
        if (! juce::approximatelyEqual (f, flash))
        {
            flash = f;
            repaint();
        }
    }

    void paint (juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat().reduced (3.0f);
        auto fill = theme::bg2.interpolatedWith (theme::accent, 0.55f * flash);
        g.setColour (fill);
        g.fillRoundedRectangle (bounds, theme::radius);
        if (! colour.isTransparent())
        {
            g.setColour (colour);
            g.fillRoundedRectangle (bounds.withHeight (4.0f), 2.0f);
        }
        g.setColour (dropHighlight ? theme::textPrimary : (selected ? theme::accent : theme::line));
        g.drawRoundedRectangle (bounds, theme::radius, selected || dropHighlight ? 2.0f : 1.0f);

        auto text = bounds.reduced (8.0f, 6.0f);
        auto top = text.removeFromTop (16.0f);
        g.setColour (theme::textPrimary);
        g.setFont (theme::font (theme::textBody, true));
        g.drawText (name.toUpperCase(), top, juce::Justification::topLeft, true);

        g.setColour (theme::textSecondary);
        g.setFont (theme::font (theme::textSmall));
        g.drawText (note, text.removeFromTop (14.0f), juce::Justification::topLeft);

        juce::String line = status.soundName;
        auto lineColour = theme::textSecondary;
        switch (status.state)
        {
            case state::PadState::empty:
                line = strings::padEmpty;
                break;
            case state::PadState::loading:
                line = status.soundName + " (" + strings::padLoading + " " +
                       juce::String (juce::roundToInt (status.loadProgress * 100.0f)) + "%)";
                break;
            case state::PadState::ready:
                if (status.filesChanged)
                {
                    line = status.soundName + " (" + strings::padChanged + ")";
                    lineColour = theme::warning;
                }
                break;
            case state::PadState::partial:
                line = status.soundName + " (" + strings::padPartial + ")";
                lineColour = theme::warning;
                break;
            case state::PadState::missing:
                line = status.soundName + " (" + strings::padMissing + ")";
                lineColour = theme::error;
                break;
            case state::PadState::error:
                line = status.soundName + " (" + strings::padError + ")";
                lineColour = theme::error;
                break;
        }
        g.setColour (lineColour);
        g.drawFittedText (line, text.toNearestInt(), juce::Justification::bottomLeft, 2);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        context.selectPad (pad);
        if (e.mods.isPopupMenu())
        {
            showMenu();
            return;
        }
        if (auto* parent = getParentComponent())
            parent->grabKeyboardFocus();
        // GUI-11: velocity from the click height, top = 127.
        const auto relative = 1.0f - static_cast<float> (e.y) / static_cast<float> (std::max (1, getHeight()));
        context.audition (pad, juce::roundToInt (1.0f + 126.0f * juce::jlimit (0.0f, 1.0f, relative)));
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (
            *this, juce::AccessibilityRole::button,
            juce::AccessibilityActions().addAction (juce::AccessibilityActionType::press,
                                                    [this]
                                                    {
                                                        context.selectPad (pad);
                                                        context.audition (pad, 100);
                                                    }));
    }

private:
    void showMenu()
    {
        juce::PopupMenu menu;
        menu.addItem (strings::menuRename, [this] { rename(); });
        juce::PopupMenu colours;
        colours.addItem (strings::menuNoColour,
                         [this] { context.kit.setPadProperty (pad, state::kitIds::colour, juce::String()); });
        for (const auto& c : theme::padPalette)
        {
            juce::PopupMenu::Item item ("        ");
            item.colour = c;
            item.action = [this, c] { context.kit.setPadProperty (pad, state::kitIds::colour, c.toString()); };
            colours.addItem (item);
        }
        menu.addSubMenu (strings::menuColour, colours);
        menu.addSeparator();
        menu.addItem (strings::menuCopyPad, [this] { context.padClipboard = context.kit.copyPad (pad); });
        menu.addItem (strings::menuPastePad, context.padClipboard.isValid(), false,
                      [this] { context.kit.pastePad (pad, context.padClipboard); });
        menu.addItem (strings::menuClearPad, [this] { context.kit.clearPad (pad); });

        // MIDI (ENG-20, ENG-23).
        menu.addSeparator();
        menu.addItem (strings::menuLearnNote, [this] { context.processor.learnPadNote (pad); });
        menu.addItem (strings::menuNotes, [this] { editNotes(); });

        // Relink (LIB-12).
        if (status.state == state::PadState::missing || status.state == state::PadState::error)
        {
            menu.addSeparator();
            menu.addItem (strings::menuLocateLibrary, [this] { locateLibrary(); });
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this));
    }

    void editNotes()
    {
        juce::StringArray notes;
        for (const auto n : context.kit.getPadNotes (pad))
            notes.add (juce::String (n));
        dialogs::askForText (
            this, strings::notesTitle, strings::notesPrompt, { strings::notesField, strings::channelField },
            { notes.joinIntoString (" "), context.kit.getPadProperty (pad, state::kitIds::midiChannel).toString() },
            [safe = juce::Component::SafePointer<PadButton> (this)] (const juce::StringArray& values)
            {
                if (safe == nullptr)
                    return;
                juce::Array<int> numbers;
                for (const auto& token : juce::StringArray::fromTokens (values[0], " ,;", ""))
                    if (token.containsOnly ("0123456789"))
                        numbers.add (token.getIntValue());
                safe->context.kit.setPadNotes (safe->pad, numbers);
                safe->context.kit.setPadProperty (safe->pad, state::kitIds::midiChannel,
                                                  juce::jlimit (0, 16, values[1].getIntValue()));
            });
    }

    void locateLibrary()
    {
        chooser = std::make_unique<juce::FileChooser> (strings::tipLocateLibrary,
                                                       juce::File (context.processor.getLastLibraryFolder()));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<PadButton> (this)] (const juce::FileChooser& fc)
                              {
                                  if (safe == nullptr || ! fc.getResult().isDirectory())
                                      return;
                                  // The library joins the registry; every missing pad is looked for again.
                                  if (const auto r = safe->context.registry.addOrUpdate (fc.getResult());
                                      r.failed() && safe->context.showMessage != nullptr)
                                      safe->context.showMessage (r.getErrorMessage());
                                  safe->context.kit.retryMissing();
                              });
    }

    void rename()
    {
        auto* window =
            new juce::AlertWindow (strings::renameTitle, strings::renamePrompt, juce::MessageBoxIconType::NoIcon, this);
        window->addTextEditor ("name", context.kit.getPadProperty (pad, state::kitIds::padName).toString());
        window->addButton (strings::ok, 1, juce::KeyPress (juce::KeyPress::returnKey));
        window->addButton (strings::cancel, 0, juce::KeyPress (juce::KeyPress::escapeKey));
        window->enterModalState (true,
                                 juce::ModalCallbackFunction::create (
                                     [safe = juce::Component::SafePointer<PadButton> (this), window] (int result)
                                     {
                                         if (result == 1 && safe != nullptr)
                                             safe->context.kit.setPadProperty (
                                                 safe->pad, state::kitIds::padName,
                                                 window->getTextEditorContents ("name").trim());
                                     }),
                                 true);
    }

    EditorContext& context;
    const int pad;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String name, note;
    state::PadStatus status;
    juce::Colour colour;
    bool selected = false, dropHighlight = false;
    float flash = 0.0f;
};

// ---------------------------------------------------------------------------------------------------------------------
PadGrid::PadGrid (EditorContext& c)
    : context (c)
{
    setWantsKeyboardFocus (true);
    setTitle (strings::padsTitle);
    for (int p = 0; p < 16; ++p)
    {
        pads[static_cast<size_t> (p)] = std::make_unique<PadButton> (context, p);
        addAndMakeVisible (*pads[static_cast<size_t> (p)]);
    }
    context.addListener (this);
    selectionChanged();
}

PadGrid::~PadGrid()
{
    context.removeListener (this);
}

void PadGrid::resized()
{
    // Pad 1 bottom left, like hardware pad grids.
    const auto w = getWidth() / 4;
    const auto h = getHeight() / 4;
    for (int p = 0; p < 16; ++p)
        pads[static_cast<size_t> (p)]->setBounds ((p % 4) * w, (3 - p / 4) * h, w, h);
}

int PadGrid::padAt (juce::Point<int> position) const
{
    for (int p = 0; p < 16; ++p)
        if (pads[static_cast<size_t> (p)]->getBounds().contains (position))
            return p;
    return -1;
}

bool PadGrid::keyPressed (const juce::KeyPress& key)
{
    // GUI-11: arrow keys move the selection (pad 1 bottom left).
    auto pad = context.getSelectedPad();
    if (key == juce::KeyPress::leftKey && pad % 4 > 0)
        --pad;
    else if (key == juce::KeyPress::rightKey && pad % 4 < 3)
        ++pad;
    else if (key == juce::KeyPress::upKey && pad < 12)
        pad += 4;
    else if (key == juce::KeyPress::downKey && pad >= 4)
        pad -= 4;
    else if (key == juce::KeyPress::spaceKey || key == juce::KeyPress::returnKey)
        context.audition (pad, 100);
    else
        return false;
    context.selectPad (pad);
    return true;
}

void PadGrid::selectionChanged()
{
    for (int p = 0; p < 16; ++p)
        pads[static_cast<size_t> (p)]->setSelected (p == context.getSelectedPad());
}

void PadGrid::kitChanged()
{
    for (auto& pad : pads)
        pad->refresh();
}

void PadGrid::frame()
{
    if (! isVisibleInEditor (*this))
        return;
    for (int p = 0; p < 16; ++p)
        pads[static_cast<size_t> (p)]->setFlash (context.getPadFlash (p));
}

juce::var PadGrid::makeDragDescription (const juce::File& libraryRoot, const juce::String& soundId)
{
    juce::Array<juce::var> parts { "sound", libraryRoot.getFullPathName(), soundId };
    return parts;
}

bool PadGrid::parseDragDescription (const juce::var& description, juce::File& libraryRoot, juce::String& soundId)
{
    const auto* parts = description.getArray();
    if (parts == nullptr || parts->size() != 3 || (*parts)[0].toString() != "sound")
        return false;
    libraryRoot = juce::File ((*parts)[1].toString());
    soundId = (*parts)[2].toString();
    return true;
}

juce::String PadGrid::loadSound (EditorContext& context, int pad, const juce::File& libraryRoot,
                                 const juce::String& soundId)
{
    const auto result = context.kit.assignSound (pad, libraryRoot, soundId);
    if (result.failed())
        return result.getErrorMessage();
    if (! context.settings.get().keepBlendOnSwap)
    {
        state::LibraryInfo info;
        if (context.kit.getLibrary (libraryRoot, info))
            for (const auto& entry : info.index.sounds)
                if (entry.id == soundId)
                    state::blend::applyLibraryDefaults (context.parameters, context.kit, pad, info.definition,
                                                        entry.mics);
    }
    context.selectPad (pad);
    return {};
}

bool PadGrid::isInterestedInDragSource (const SourceDetails& details)
{
    juce::File root;
    juce::String id;
    return parseDragDescription (details.description, root, id);
}

void PadGrid::itemDragMove (const SourceDetails& details)
{
    const auto target = padAt (details.localPosition);
    if (target != dropTarget)
    {
        if (dropTarget >= 0)
            pads[static_cast<size_t> (dropTarget)]->setDropHighlight (false);
        dropTarget = target;
        if (dropTarget >= 0)
            pads[static_cast<size_t> (dropTarget)]->setDropHighlight (true);
    }
}

void PadGrid::itemDragExit (const SourceDetails&)
{
    if (dropTarget >= 0)
        pads[static_cast<size_t> (dropTarget)]->setDropHighlight (false);
    dropTarget = -1;
}

void PadGrid::itemDropped (const SourceDetails& details)
{
    itemDragExit (details);
    juce::File root;
    juce::String id;
    if (const auto pad = padAt (details.localPosition);
        pad >= 0 && parseDragDescription (details.description, root, id))
        loadSound (context, pad, root, id);
}
} // namespace drumblend
