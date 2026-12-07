#include "gui/DebugKitView.h"

#include "PluginProcessor.h"
#include "gui/Theme.h"
#include "state/Parameters.h"

namespace drumblend
{
namespace
{
const char* const padParameterNames[] { params::pad::level, params::pad::tune,   params::pad::fine,
                                        params::pad::start, params::pad::attack, params::pad::decay };
const char* const padParameterLabels[] { "Level", "Tune", "Fine", "Start", "Attack", "Decay" };

juce::String noteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3); // C3 = 60, as in Logic
}

void styleLabel (juce::Label& label, float size = 13.0f)
{
    label.setColour (juce::Label::textColourId, theme::textSecondary);
    label.setFont (juce::FontOptions (size));
}
} // namespace

DebugKitView::DebugKitView (DrumBlendProcessor& p)
    : processor (p)
    , kit (p.getKit())
{
    addAndMakeVisible (openButton);
    addAndMakeVisible (assignButton);
    addAndMakeVisible (clearButton);
    addAndMakeVisible (libraryLabel);
    addAndMakeVisible (soundList);
    addAndMakeVisible (settingsLabel);
    addAndMakeVisible (statusLabel);
    styleLabel (libraryLabel);
    styleLabel (settingsLabel);
    styleLabel (statusLabel, 12.0f);
    soundList.setRowHeight (22);
    soundList.setColour (juce::ListBox::backgroundColourId, theme::bg1);

    openButton.onClick = [this] { chooseLibrary(); };
    assignButton.onClick = [this] { assignSelected(); };
    clearButton.onClick = [this]
    {
        kit.clearPad (selectedPad);
        repaint();
    };

    for (size_t i = 0; i < padSliders.size(); ++i)
    {
        auto& s = padSliders[i];
        s.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 18);
        s.label.setText (padParameterLabels[i], juce::dontSendNotification);
        s.label.setJustificationType (juce::Justification::centred);
        styleLabel (s.label);
        addAndMakeVisible (s.slider);
        addAndMakeVisible (s.label);
    }
    for (auto& s : micSliders)
    {
        s.slider.setSliderStyle (juce::Slider::LinearVertical);
        s.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 50, 18);
        s.label.setJustificationType (juce::Justification::centred);
        styleLabel (s.label, 12.0f);
        addAndMakeVisible (s.slider);
        addAndMakeVisible (s.label);
    }

    chokeBox.addItem ("No choke", 1);
    for (int g = 1; g <= 16; ++g)
        chokeBox.addItem ("Choke " + juce::String (g), g + 1);
    triggerBox.addItemList ({ "One-shot", "Gate" }, 1);
    roundRobinBox.addItemList ({ "RR cycle", "RR random", "RR off" }, 1);
    alignmentBox.addItemList ({ "Library aligned", "As recorded" }, 1);

    chokeBox.onChange = [this]
    { kit.setPadProperty (selectedPad, state::kitIds::chokeGroup, chokeBox.getSelectedId() - 1); };
    triggerBox.onChange = [this]
    { kit.setPadProperty (selectedPad, state::kitIds::trigger, triggerBox.getSelectedId() == 2 ? "gate" : "oneShot"); };
    roundRobinBox.onChange = [this]
    {
        static const char* const modes[] { "cycle", "random", "off" };
        kit.setPadProperty (selectedPad, state::kitIds::roundRobin,
                            modes[std::clamp (roundRobinBox.getSelectedId() - 1, 0, 2)]);
    };
    alignmentBox.onChange = [this]
    {
        kit.setPadProperty (selectedPad, state::kitIds::alignment,
                            alignmentBox.getSelectedId() == 2 ? "asRecorded" : "library");
    };
    for (auto* box : { &chokeBox, &triggerBox, &roundRobinBox, &alignmentBox })
        addAndMakeVisible (*box);

    if (const juce::File last (processor.getLastLibraryFolder()); last.isDirectory())
        loadLibrary (last);
    else
        libraryLabel.setText ("No library open. Import recordings with drumblend-import, then open the library folder.",
                              juce::dontSendNotification);

    selectPad (0);
    startTimerHz (30);
}

DebugKitView::~DebugKitView()
{
    stopTimer();
}

void DebugKitView::chooseLibrary()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a DrumBlend library folder",
                                                   juce::File (processor.getLastLibraryFolder()));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (fc.getResult().isDirectory())
                                  loadLibrary (fc.getResult());
                          });
}

void DebugKitView::loadLibrary (const juce::File& root)
{
    state::LibraryInfo info;
    if (const auto result = kit.openLibrary (root, info); result.failed())
    {
        libraryLabel.setText ("Not a library: " + result.getErrorMessage(), juce::dontSendNotification);
        return;
    }
    library = std::move (info);
    processor.setLastLibraryFolder (root.getFullPathName());
    libraryLabel.setText (library.definition.name + "  -  " +
                              juce::String (static_cast<int> (library.index.sounds.size())) + " sounds, " +
                              juce::String (static_cast<int> (library.definition.mics.size())) + " mics",
                          juce::dontSendNotification);
    soundList.updateContent();
    soundList.repaint();
}

void DebugKitView::assignSelected()
{
    const auto row = soundList.getSelectedRow();
    if (! juce::isPositiveAndBelow (row, static_cast<int> (library.index.sounds.size())))
        return;
    const auto result = kit.assignSound (selectedPad, library.root, library.index.sounds[static_cast<size_t> (row)].id);
    errorText = result.failed() ? result.getErrorMessage() : juce::String();
    selectPad (selectedPad); // mic slot names may have changed
    repaint();
}

void DebugKitView::selectPad (int pad)
{
    selectedPad = pad;
    auto& state = processor.getParameterState();

    for (size_t i = 0; i < padSliders.size(); ++i)
    {
        padSliders[i].attachment.reset();
        padSliders[i].attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            state, params::padId (pad, padParameterNames[i]), padSliders[i].slider);
    }

    const auto slotNames = kit.getMicSlotNames();
    for (int m = 0; m < 8; ++m)
    {
        auto& s = micSliders[static_cast<size_t> (m)];
        s.attachment.reset();
        s.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            state, params::padMicId (pad, m), s.slider);
        s.label.setText (slotNames[m].isNotEmpty() ? slotNames[m] : "slot " + juce::String (m + 1),
                         juce::dontSendNotification);
        s.slider.setEnabled (slotNames[m].isNotEmpty());
    }

    chokeBox.setSelectedId (static_cast<int> (kit.getPadProperty (pad, state::kitIds::chokeGroup)) + 1,
                            juce::dontSendNotification);
    triggerBox.setSelectedId (kit.getPadProperty (pad, state::kitIds::trigger).toString() == "gate" ? 2 : 1,
                              juce::dontSendNotification);
    const auto rr = kit.getPadProperty (pad, state::kitIds::roundRobin).toString();
    roundRobinBox.setSelectedId (rr == "random" ? 2 : (rr == "off" ? 3 : 1), juce::dontSendNotification);
    alignmentBox.setSelectedId (kit.getPadProperty (pad, state::kitIds::alignment).toString() == "asRecorded" ? 2 : 1,
                                juce::dontSendNotification);

    settingsLabel.setText ("Pad " + juce::String (pad + 1) + " - mic blend (Linked: shares of the total)",
                           juce::dontSendNotification);
    repaint();
}

juce::Rectangle<int> DebugKitView::padBounds (int pad) const
{
    // Pad 1 bottom left, like hardware pad grids.
    const auto column = pad % 4;
    const auto row = 3 - pad / 4;
    const auto w = padArea.getWidth() / 4;
    const auto h = padArea.getHeight() / 4;
    return { padArea.getX() + column * w, padArea.getY() + row * h, w, h };
}

void DebugKitView::mouseDown (const juce::MouseEvent& event)
{
    for (int pad = 0; pad < 16; ++pad)
    {
        const auto bounds = padBounds (pad).reduced (4);
        if (! bounds.contains (event.getPosition()))
            continue;
        if (pad != selectedPad)
            selectPad (pad);
        // Velocity from the click height: top = 127 (GUI-11).
        const auto relative =
            1.0f - static_cast<float> (event.y - bounds.getY()) / static_cast<float> (bounds.getHeight());
        processor.getEngine().audition (pad, juce::jlimit (1, 127, juce::roundToInt (1.0f + 126.0f * relative)));
        return;
    }
}

void DebugKitView::timerCallback()
{
    bool changed = false;
    for (int pad = 0; pad < 16; ++pad)
    {
        const auto triggers = processor.getEngine().getPadActivity (pad).triggers.load();
        if (triggers != seenTriggers[static_cast<size_t> (pad)])
        {
            seenTriggers[static_cast<size_t> (pad)] = triggers;
            flash[static_cast<size_t> (pad)] =
                static_cast<float> (processor.getEngine().getPadActivity (pad).velocity.load()) / 127.0f;
            changed = true;
        }
        else if (flash[static_cast<size_t> (pad)] > 0.0f)
        {
            flash[static_cast<size_t> (pad)] = std::max (0.0f, flash[static_cast<size_t> (pad)] - 0.12f);
            changed = true;
        }
    }

    juce::String status = "Voices: " + juce::String (processor.getEngine().getActiveVoiceCount());
    if (kit.isLoading())
        status << "   loading...";
    if (errorText.isNotEmpty())
        status << "   " << errorText;
    statusLabel.setText (status, juce::dontSendNotification);

    if (changed || kit.isLoading())
        repaint (padArea);
}

int DebugKitView::getNumRows()
{
    return static_cast<int> (library.index.sounds.size());
}

void DebugKitView::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;
    const auto& entry = library.index.sounds[static_cast<size_t> (row)];
    if (selected)
        g.fillAll (theme::accent.withAlpha (0.25f));
    g.setColour (theme::textPrimary);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText (entry.name, 8, 0, width - 200, height, juce::Justification::centredLeft);
    g.setColour (theme::textSecondary);
    g.drawText (entry.category + "  " + juce::String (entry.numLayers) + " layers x " +
                    juce::String (entry.maxRoundRobins) + " rr",
                width - 200, 0, 192, height, juce::Justification::centredRight);
}

void DebugKitView::listBoxItemDoubleClicked (int, const juce::MouseEvent&)
{
    assignSelected();
}

void DebugKitView::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);

    for (int pad = 0; pad < 16; ++pad)
    {
        const auto bounds = padBounds (pad).reduced (4).toFloat();
        const auto status = kit.getPadStatus (pad);
        const auto lit = flash[static_cast<size_t> (pad)];

        g.setColour (theme::bg2.interpolatedWith (theme::accent, 0.6f * lit));
        g.fillRoundedRectangle (bounds, 6.0f);
        g.setColour (pad == selectedPad ? theme::accent : theme::line);
        g.drawRoundedRectangle (bounds, 6.0f, pad == selectedPad ? 2.0f : 1.0f);

        auto text = bounds.reduced (8.0f);
        g.setColour (theme::textSecondary);
        g.setFont (juce::FontOptions (11.0f));
        const auto notes = kit.getPadNotes (pad);
        g.drawText ("Pad " + juce::String (pad + 1) + "   " + (notes.isEmpty() ? juce::String() : noteName (notes[0])),
                    text.removeFromTop (14.0f), juce::Justification::topLeft);

        juce::String line = status.soundName;
        auto colour = theme::textPrimary;
        switch (status.state)
        {
            case state::PadState::empty:
                line = "empty";
                colour = theme::textSecondary;
                break;
            case state::PadState::loading:
                line = status.soundName + " (loading)";
                break;
            case state::PadState::ready:
                break;
            case state::PadState::missing:
                line = status.soundName + " (missing)";
                colour = theme::meterRed;
                break;
            case state::PadState::error:
                line = status.soundName + " (error)";
                colour = theme::meterRed;
                break;
        }
        g.setColour (colour);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawFittedText (line, text.toNearestInt(), juce::Justification::centred, 2);
    }
}

void DebugKitView::resized()
{
    auto area = getLocalBounds().reduced (16);
    statusLabel.setBounds (area.removeFromBottom (20));
    area.removeFromBottom (8);

    padArea = area.removeFromLeft (std::min (area.getWidth() / 2, area.getHeight()));
    area.removeFromLeft (16);

    auto top = area.removeFromTop (28);
    openButton.setBounds (top.removeFromLeft (130));
    top.removeFromLeft (8);
    libraryLabel.setBounds (top);
    area.removeFromTop (8);

    auto buttons = area.removeFromBottom (28);
    assignButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (8);
    clearButton.setBounds (buttons.removeFromLeft (90));
    area.removeFromBottom (8);

    auto settings = area.removeFromBottom (std::min (330, area.getHeight() / 2));
    soundList.setBounds (area);

    auto knobs = settings.removeFromTop (110);
    const auto knobWidth = knobs.getWidth() / static_cast<int> (padSliders.size());
    for (auto& s : padSliders)
    {
        auto cell = knobs.removeFromLeft (knobWidth);
        s.label.setBounds (cell.removeFromTop (18));
        s.slider.setBounds (cell);
    }

    auto boxes = settings.removeFromTop (30).reduced (0, 3);
    const auto boxWidth = boxes.getWidth() / 4;
    for (auto* box : { &chokeBox, &triggerBox, &roundRobinBox, &alignmentBox })
        box->setBounds (boxes.removeFromLeft (boxWidth).reduced (2, 0));

    settingsLabel.setBounds (settings.removeFromTop (20));
    const auto micWidth = settings.getWidth() / static_cast<int> (micSliders.size());
    for (auto& s : micSliders)
    {
        auto cell = settings.removeFromLeft (micWidth);
        s.label.setBounds (cell.removeFromTop (18));
        s.slider.setBounds (cell);
    }
}
} // namespace drumblend
