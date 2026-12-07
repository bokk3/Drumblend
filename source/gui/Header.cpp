#include "gui/Header.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/Theme.h"

namespace drumblend
{
class Header::GearButton final : public juce::Button
{
public:
    GearButton()
        : juce::Button (strings::settingsButton)
    {
        setTooltip (strings::tipSettings);
        setTitle (strings::settingsButton);
    }

    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto b = getLocalBounds().toFloat().reduced (4.0f);
        const auto centre = b.getCentre();
        const auto outer = std::min (b.getWidth(), b.getHeight()) * 0.5f;
        juce::Path gear;
        constexpr int teeth = 8;
        for (int i = 0; i < teeth * 2; ++i)
        {
            const auto angle = juce::MathConstants<float>::twoPi * static_cast<float> (i) / (teeth * 2);
            const auto r = (i % 2 == 0) ? outer : outer * 0.72f;
            const auto p = centre.getPointOnCircumference (r, angle);
            if (i == 0)
                gear.startNewSubPath (p);
            else
                gear.lineTo (p);
        }
        gear.closeSubPath();
        gear.addEllipse (juce::Rectangle<float> (outer * 0.7f, outer * 0.7f).withCentre (centre));
        gear.setUsingNonZeroWinding (false);
        g.setColour (down ? theme::accent
                          : (highlighted || hasKeyboardFocus (false) ? theme::textPrimary : theme::textSecondary));
        g.fillPath (gear);
    }
};

Header::Header (EditorContext& c)
    : context (c)
{
    const char* names[] { strings::viewKit, strings::viewMixer, strings::viewAlign, strings::viewBrowser };
    const char* tips[] { strings::tipViewKit, strings::tipViewMixer, strings::tipViewAlign, strings::tipViewBrowser };
    for (size_t i = 0; i < tabs.size(); ++i)
    {
        auto& tab = tabs[i];
        tab.setButtonText (names[i]);
        tab.setTooltip (tips[i]);
        tab.setRadioGroupId (1001);
        tab.setClickingTogglesState (true);
        tab.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) |
                               (i < 3 ? juce::Button::ConnectedOnRight : 0));
        tab.onClick = [this, i]
        {
            if (tabs[i].getToggleState() && onViewSelected != nullptr)
                onViewSelected (static_cast<View> (i));
        };
        addAndMakeVisible (tab);
    }
    settingsButton = std::make_unique<GearButton>();
    settingsButton->onClick = [this]
    {
        if (onSettings != nullptr)
            onSettings();
    };
    addAndMakeVisible (*settingsButton);

    for (auto* label : { &cpuLabel, &voicesLabel, &ramLabel })
    {
        label->setFont (theme::font (theme::textSmall));
        label->setColour (juce::Label::textColourId, theme::textSecondary);
        label->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (*label);
    }
    cpuLabel.setTooltip (strings::tipCpu);
    voicesLabel.setTooltip (strings::tipVoices);
    ramLabel.setTooltip (strings::tipRam);
    masterMeter.setSource (&context.getMasterMeter());
    masterMeter.setTooltip (strings::tipMasterMeter);
    masterMeter.setHorizontal (true);
    addAndMakeVisible (masterMeter);

    context.addListener (this);
    setView (View::kit);
}

Header::~Header()
{
    context.removeListener (this);
}

void Header::setView (View view)
{
    tabs[static_cast<size_t> (view)].setToggleState (true, juce::dontSendNotification);
}

void Header::frame()
{
    masterMeter.refresh();
    if (++frameCounter % 15 != 0) // the numbers change four times a second
        return;
    auto& processor = context.processor;
    cpuLabel.setText ("CPU " + juce::String (juce::roundToInt (processor.getCpuLoad() * 100.0)) + "%",
                      juce::dontSendNotification);
    voicesLabel.setText ("Voices " + juce::String (processor.getEngine().getActiveVoiceCount()) + "/" +
                             juce::String (context.settings.get().maxVoices),
                         juce::dontSendNotification);
    const auto mb = static_cast<double> (context.kit.getLoadedBytes()) / (1024.0 * 1024.0);
    ramLabel.setText (
        "RAM " + (mb >= 1024.0 ? juce::String (mb / 1024.0, 1) + " GB" : juce::String (juce::roundToInt (mb)) + " MB"),
        juce::dontSendNotification);
}

void Header::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg1);
    g.setColour (theme::line);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, static_cast<float> (getWidth()));
    // Logo placeholder until branding (SPEC Q11).
    g.setColour (theme::accent);
    g.fillRoundedRectangle (16.0f, 20.0f, 22.0f, 22.0f, 5.0f);
    g.setColour (theme::textPrimary);
    g.setFont (theme::font (theme::textTitle, true));
    g.drawText (build::productName, 46, 0, 200, getHeight(), juce::Justification::centredLeft);
}

void Header::resized()
{
    auto area = getLocalBounds().reduced (12, 0);
    area.removeFromLeft (200);
    settingsButton->setBounds (area.removeFromRight (36).withSizeKeepingCentre (32, 32));
    area.removeFromRight (12);

    auto stats = area.removeFromRight (240);
    auto statsTop = stats.removeFromTop (getHeight() / 2).withTrimmedTop (8);
    auto statsBottom = stats.withTrimmedBottom (8);
    masterMeter.setBounds (statsBottom.removeFromRight (90).withSizeKeepingCentre (90, 12));
    ramLabel.setBounds (statsTop.removeFromRight (80));
    voicesLabel.setBounds (statsTop.removeFromRight (90));
    cpuLabel.setBounds (statsTop);

    auto tabArea = area.withSizeKeepingCentre (std::min (area.getWidth(), 4 * 96), 30);
    const auto w = tabArea.getWidth() / 4;
    for (auto& tab : tabs)
        tab.setBounds (tabArea.removeFromLeft (w));
}

// ---------------------------------------------------------------------------------------------------------------------
StatusBar::StatusBar (EditorContext& c)
    : context (c)
{
    context.addListener (this);
    updateStatus();
}

StatusBar::~StatusBar()
{
    context.removeListener (this);
}

void StatusBar::updateStatus()
{
    juce::StringArray parts;
    int loading = -1, problems = 0, assigned = 0;
    for (int p = 0; p < 16; ++p)
    {
        const auto s = context.kit.getPadStatus (p);
        assigned += s.state != state::PadState::empty ? 1 : 0;
        if (s.state == state::PadState::loading && loading < 0)
            loading = p;
        problems += (s.state == state::PadState::missing || s.state == state::PadState::error) ? 1 : 0;
    }
    parts.add (assigned == 0 && context.settings.get().libraryFolders.isEmpty() ? strings::statusNoLibrary
                                                                                : strings::statusLibraryOk);
    if (loading >= 0)
        parts.add (juce::String (strings::statusLoading) + " " + context.padName (loading));
    parts.add (juce::String (strings::statusWarnings) + ": " + juce::String (problems));
    status = parts.joinIntoString (juce::String::fromUTF8 (" \xc2\xb7 "));
    repaint();
}

void StatusBar::frame()
{
    // GUI-07: the status bar mirrors the hovered control's help text.
    juce::String text;
    if (auto* under = juce::Desktop::getInstance().getMainMouseSource().getComponentUnderMouse())
        for (auto* comp = under; comp != nullptr; comp = comp->getParentComponent())
            if (auto* client = dynamic_cast<juce::TooltipClient*> (comp))
                if (text = client->getTooltip(); text.isNotEmpty())
                    break;
    const auto lit = context.hadMidiRecently();
    if (text != help || lit != midiLit)
    {
        help = text;
        midiLit = lit;
        repaint();
    }
    if (context.kit.isLoading())
        updateStatus();
}

void StatusBar::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg1);
    g.setColour (theme::line);
    g.drawHorizontalLine (0, 0.0f, static_cast<float> (getWidth()));
    auto area = getLocalBounds().reduced (12, 0);
    g.setFont (theme::font (theme::textSmall));
    g.setColour (theme::textSecondary);
    const auto statusWidth =
        juce::GlyphArrangement::getStringWidthInt (juce::Font (theme::font (theme::textSmall)), status) + 8;
    g.drawText (status, area.removeFromLeft (statusWidth), juce::Justification::centredLeft);
    auto midi = area.removeFromLeft (70);
    g.drawText (juce::String::fromUTF8 ("\xc2\xb7 ") + strings::statusMidi, midi.removeFromLeft (44),
                juce::Justification::centredLeft);
    g.setColour (midiLit ? theme::meterGreen : theme::line);
    g.fillEllipse (midi.removeFromLeft (10).withSizeKeepingCentre (8, 8).toFloat());
    g.setColour (theme::textPrimary);
    g.drawText (help, area, juce::Justification::centredLeft, true);
}
} // namespace drumblend
