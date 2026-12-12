#include "PluginEditor.h"

#include "BuildInfo.h"
#include "PluginProcessor.h"
#include "gui/AlignView.h"
#include "gui/BrowserView.h"
#include "gui/Header.h"
#include "gui/ImportWizard.h"
#include "gui/KitView.h"
#include "gui/MixerView.h"
#include "gui/SettingsPanel.h"
#include "gui/Theme.h"

namespace drumblend
{
namespace
{
// Non-modal over-budget dialog (SPEC MEM-05): offers load anyway, compact format, purge 0% mics, limit RRs, cancel.
class OverBudgetDialog final : public juce::Component
{
public:
    OverBudgetDialog (state::OverBudgetRequest r, std::function<void()> dismissCb)
        : req (std::move (r))
        , dismiss (std::move (dismissCb))
    {
        auto fmtBytes = [] (size_t b)
        {
            const auto mb = static_cast<double> (b) / (1024.0 * 1024.0);
            return mb >= 1024.0 ? juce::String (mb / 1024.0, 2) + " GB" : juce::String (mb, 0) + " MB";
        };
        title.setText (strings::overBudgetTitle, juce::dontSendNotification);
        title.setFont (theme::font (theme::textLarge, true));
        styleCaption (body, theme::textBody, juce::Justification::topLeft);
        body.setText ("Loading would use " + fmtBytes (req.projectedBytes) + " (budget " + fmtBytes (req.budgetBytes) +
                          ", hard limit " + fmtBytes (req.hardLimitBytes) + "). Choose how to proceed:",
                      juce::dontSendNotification);

        loadAnywayButton.setEnabled (req.projectedBytes <= req.hardLimitBytes);
        loadAnywayButton.onClick = [this]
        {
            auto cb = req.loadAnyway;
            auto d = dismiss;
            if (cb != nullptr)
                cb();
            if (d != nullptr)
                d();
        };
        const auto nextFmt = req.currentFormat == engine::StorageFormat::float32 ? engine::StorageFormat::int24
                                                                                 : engine::StorageFormat::int16;
        compactButton.setButtonText (nextFmt == engine::StorageFormat::int24 ? "Switch to Int24 (-25%)"
                                                                             : strings::overBudgetCompact);
        compactButton.onClick = [this, nextFmt]
        {
            auto cb = req.switchFormat;
            auto d = dismiss;
            if (cb != nullptr)
                cb (nextFmt);
            if (d != nullptr)
                d();
        };
        purgeButton.onClick = [this]
        {
            auto cb = req.purgeUnusedMics;
            auto d = dismiss;
            if (cb != nullptr)
                cb();
            if (d != nullptr)
                d();
        };
        limitRrButton.onClick = [this]
        {
            auto cb = req.limitRoundRobins;
            auto d = dismiss;
            if (cb != nullptr)
                cb (2);
            if (d != nullptr)
                d();
        };
        cancelButton.onClick = [this]
        {
            auto cb = req.cancel;
            auto d = dismiss;
            if (cb != nullptr)
                cb();
            if (d != nullptr)
                d();
        };

        for (juce::Component* c : std::initializer_list<juce::Component*> {
                 &title, &body, &loadAnywayButton, &compactButton, &purgeButton, &limitRrButton, &cancelButton })
            addAndMakeVisible (c);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.68f));
        theme::drawCard (g, dialogBounds().toFloat(), theme::radius + 2.0f, true);
    }

    void resized() override
    {
        auto area = dialogBounds().reduced (18);
        title.setBounds (area.removeFromTop (24));
        area.removeFromTop (8);
        body.setBounds (area.removeFromTop (48));
        area.removeFromTop (10);
        for (auto* b : { &compactButton, &limitRrButton, &purgeButton, &loadAnywayButton, &cancelButton })
        {
            b->setBounds (area.removeFromTop (28));
            area.removeFromTop (6);
        }
    }

private:
    juce::Rectangle<int> dialogBounds() const
    {
        return getLocalBounds().withSizeKeepingCentre (std::min (getWidth() - 40, 440),
                                                       std::min (getHeight() - 40, 290));
    }

    state::OverBudgetRequest req;
    std::function<void()> dismiss;
    juce::Label title, body;
    juce::TextButton loadAnywayButton { strings::overBudgetLoadAnyway }, compactButton { strings::overBudgetCompact },
        purgeButton { strings::overBudgetPurge }, limitRrButton { strings::overBudgetLimitRr },
        cancelButton { strings::overBudgetCancel };
};
} // namespace

DrumBlendEditor::DrumBlendEditor (DrumBlendProcessor& processorToEdit)
    : AudioProcessorEditor (processorToEdit)
    , drumBlendProcessor (processorToEdit)
{
    setLookAndFeel (&lookAndFeel);
    context = std::make_unique<EditorContext> (processorToEdit);
    context->showView = [this] (View v) { showView (v); };
    context->showSettings = [this] { showSettings (true); };
    context->showMessage = [this] (const juce::String& text)
    {
        if (statusBar != nullptr)
            statusBar->showMessage (text);
    };
    context->startImport = [this] (const juce::File& folder)
    {
        showSettings (false);
        showImportWizard().startNew (folder);
    };
    context->manageLibrary = [this] (const juce::String& id, EditorContext::LibraryAction action)
    {
        showSettings (false);
        showImportWizard().manageLibrary (id, action);
    };

    header = std::make_unique<Header> (*context);
    statusBar = std::make_unique<StatusBar> (*context);
    kitView = std::make_unique<KitView> (*context);
    mixerView = std::make_unique<MixerView> (*context);
    alignView = std::make_unique<AlignView> (*context);
    browserView = std::make_unique<BrowserView> (*context);
    settingsPanel = std::make_unique<SettingsPanel> (*context);

    header->onViewSelected = [this] (View v) { showView (v); };
    header->onMessage = [this] (const juce::String& text) { statusBar->showMessage (text); };
    header->onSettings = [this] { showSettings (! settingsPanel->isVisible()); };
    settingsPanel->onClose = [this] { showSettings (false); };
    settingsPanel->onScaleChanged = [this] (float s) { setWindowScale (s); };

    content.setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    content.addAndMakeVisible (*header);
    content.addAndMakeVisible (*statusBar);
    for (juce::Component* view :
         std::initializer_list<juce::Component*> { kitView.get(), mixerView.get(), alignView.get(), browserView.get() })
        content.addChildComponent (view);
    content.addChildComponent (*settingsPanel);
    addAndMakeVisible (content);

    showView (View::kit);
    updateTooltips();
    context->addListener (this);

    // Read the saved size and scale first: setResizeLimits() resizes the (still 0 x 0) editor, which calls
    // resized(). Persisting sizes only starts once the saved size has been applied.
    scale = drumBlendProcessor.getEditorScale();
    const auto logical = drumBlendProcessor.getLastEditorSize();
    setResizable (true, true);
    setResizeLimits (juce::roundToInt (minWidth * scale), juce::roundToInt (minHeight * scale),
                     juce::roundToInt (maxWidth * scale), juce::roundToInt (maxHeight * scale));
    setSize (juce::roundToInt (static_cast<float> (logical.x) * scale),
             juce::roundToInt (static_cast<float> (logical.y) * scale));
    persistSize = true;

    // GUI-04: one frame clock for the whole editor.
    vblank = std::make_unique<juce::VBlankAttachment> (this, [this] { context->tick(); });

    // MEM-05: non-modal over-budget prompt while editor is open.
    drumBlendProcessor.getKit().onOverBudget =
        [safe = juce::Component::SafePointer<DrumBlendEditor> (this)] (state::OverBudgetRequest req)
    {
        auto show = [safe, request = std::move (req)]() mutable
        {
            if (safe == nullptr)
                return;
            safe->overBudgetOverlay =
                std::make_unique<OverBudgetDialog> (std::move (request),
                                                    [safe]
                                                    {
                                                        juce::MessageManager::callAsync (
                                                            [safe]
                                                            {
                                                                if (safe != nullptr)
                                                                    safe->overBudgetOverlay.reset();
                                                            });
                                                    });
            safe->content.addAndMakeVisible (*safe->overBudgetOverlay);
            safe->overBudgetOverlay->setBounds (safe->content.getLocalBounds());
            safe->overBudgetOverlay->toFront (true);
        };
        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            show();
        else
            juce::MessageManager::callAsync (std::move (show));
    };

    // MEM-06: show headless over-budget banner if the session hit the hard limit before the editor opened.
    const auto banner = drumBlendProcessor.getKit().getMemoryBanner();
    if (banner.isNotEmpty())
    {
        statusBar->showMessage (banner);
        drumBlendProcessor.getKit().clearMemoryBanner();
    }

    // Offline upgrade notice: when a newer version opens for the first time, tell the user once in the status bar.
    const juce::String currentVersion (build::versionFull);
    const auto previousVersion = drumBlendProcessor.getSettings().get().lastSeenVersion;
    if (previousVersion != currentVersion)
    {
        if (previousVersion.isNotEmpty() && banner.isEmpty())
            statusBar->showMessage (juce::String ("Updated to ") + build::productName + " " + currentVersion +
                                    " (was " + previousVersion + ")");
        drumBlendProcessor.getSettings().update ([currentVersion] (state::SettingsData& d)
                                                 { d.lastSeenVersion = currentVersion; });
    }
}

DrumBlendEditor::~DrumBlendEditor()
{
    drumBlendProcessor.getKit().onOverBudget = nullptr;
    stopTimer();
    vblank.reset();
    overBudgetOverlay.reset();
    wizard.reset();
    context->removeListener (this);
    tooltipWindow.reset();
    settingsPanel.reset();
    browserView.reset();
    alignView.reset();
    mixerView.reset();
    kitView.reset();
    statusBar.reset();
    header.reset();
    context.reset();
    setLookAndFeel (nullptr);
}

void DrumBlendEditor::showView (View view)
{
    currentView = view;
    kitView->setVisible (view == View::kit);
    mixerView->setVisible (view == View::mixer);
    alignView->setVisible (view == View::align);
    browserView->setVisible (view == View::browser);
    header->setView (view);
}

void DrumBlendEditor::showSettings (bool show)
{
    settingsPanel->setVisible (show);
    if (show)
        settingsPanel->toFront (true);
}

void DrumBlendEditor::setWindowScale (float newScale)
{
    newScale = juce::jlimit (0.75f, 2.0f, newScale);
    if (juce::approximatelyEqual (newScale, scale))
        return;
    const auto logical = content.getBounds();
    scale = newScale;
    drumBlendProcessor.setEditorScale (scale);
    setResizeLimits (juce::roundToInt (minWidth * scale), juce::roundToInt (minHeight * scale),
                     juce::roundToInt (maxWidth * scale), juce::roundToInt (maxHeight * scale));
    setSize (juce::roundToInt (static_cast<float> (logical.getWidth()) * scale),
             juce::roundToInt (static_cast<float> (logical.getHeight()) * scale));
}

void DrumBlendEditor::settingsChanged()
{
    updateTooltips();
}

void DrumBlendEditor::updateTooltips()
{
    // GUI-07: 500 ms delay, can be switched off.
    const auto wanted = context->settings.get().tooltips;
    if (wanted && tooltipWindow == nullptr)
        tooltipWindow = std::make_unique<juce::TooltipWindow> (this, 500);
    else if (! wanted)
        tooltipWindow.reset();
    if (tooltipWindow != nullptr)
        tooltipWindow->setLookAndFeel (&lookAndFeel);
}

ImportWizard& DrumBlendEditor::showImportWizard()
{
    if (wizard == nullptr)
    {
        wizard = std::make_unique<ImportWizard> (*context);
        wizard->onClose = [this]
        {
            // Called from inside the wizard: delete it after this callback returns.
            juce::MessageManager::callAsync (
                [safe = juce::Component::SafePointer<DrumBlendEditor> (this)]
                {
                    if (safe != nullptr)
                        safe->closeImportWizard();
                });
        };
        content.addAndMakeVisible (*wizard);
        wizard->setBounds (content.getLocalBounds());
    }
    wizard->toFront (true);
    return *wizard;
}

void DrumBlendEditor::closeImportWizard()
{
    wizard.reset();
}

bool DrumBlendEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && juce::File (files[0]).isDirectory();
}

void DrumBlendEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dropHighlight = true;
    repaint();
}

void DrumBlendEditor::fileDragExit (const juce::StringArray&)
{
    dropHighlight = false;
    repaint();
}

void DrumBlendEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dropHighlight = false;
    repaint();
    if (files.size() == 1 && juce::File (files[0]).isDirectory())
        context->startImport (juce::File (files[0]));
}

bool DrumBlendEditor::keyPressed (const juce::KeyPress& key)
{
    auto& history = drumBlendProcessor.getHistory();
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
        return history.undo() || true;
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0) ||
        key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0))
        return history.redo() || true;
    return false;
}

void DrumBlendEditor::addParameterMenuItems (juce::PopupMenu& menu, int parameterIndex)
{
    auto& audio = drumBlendProcessor;
    const auto learning = audio.getLearningParameter() == parameterIndex;
    menu.addItem (learning ? strings::menuStopLearn : strings::menuMidiLearn,
                  [&audio, parameterIndex, learning] { audio.learnParameter (learning ? -1 : parameterIndex); });
    if (const auto cc = audio.getCcForParameter (parameterIndex); cc >= 0)
        if (auto* parameter = dynamic_cast<juce::RangedAudioParameter*> (audio.getParameters()[parameterIndex]))
            menu.addItem (strings::menuForgetCc + juce::String (cc),
                          [&audio, id = parameter->getParameterID()] { audio.getKit().removeCcMapping (id); });
}

void DrumBlendEditor::paint (juce::Graphics& g)
{
    g.fillAll (theme::bg0);
}

void DrumBlendEditor::paintOverChildren (juce::Graphics& g)
{
    if (! dropHighlight)
        return;
    g.setColour (theme::accent.withAlpha (0.15f));
    g.fillAll();
    g.setColour (theme::accent);
    g.drawRect (getLocalBounds(), 3);
    g.setFont (theme::font (theme::textTitle, true));
    g.drawText (strings::dropToImport, getLocalBounds(), juce::Justification::centred);
}

void DrumBlendEditor::resized()
{
    const auto logicalWidth = juce::roundToInt (static_cast<float> (getWidth()) / scale);
    const auto logicalHeight = juce::roundToInt (static_cast<float> (getHeight()) / scale);
    content.setTransform (juce::AffineTransform::scale (scale));
    content.setBounds (0, 0, logicalWidth, logicalHeight);

    auto area = content.getLocalBounds();
    header->setBounds (area.removeFromTop (theme::headerHeight));
    statusBar->setBounds (area.removeFromBottom (theme::statusHeight));
    for (juce::Component* view :
         std::initializer_list<juce::Component*> { kitView.get(), mixerView.get(), alignView.get(), browserView.get() })
        view->setBounds (area);
    settingsPanel->setBounds (content.getLocalBounds());
    if (wizard != nullptr)
        wizard->setBounds (content.getLocalBounds());
    if (overBudgetOverlay != nullptr)
        overBudgetOverlay->setBounds (content.getLocalBounds());

    if (persistSize)
    {
        drumBlendProcessor.setLastEditorSize (logicalWidth, logicalHeight);
        startTimer (1000);
    }
}

void DrumBlendEditor::timerCallback()
{
    stopTimer();
    // GUI-01: the size is also the default for new editors.
    const auto size = drumBlendProcessor.getLastEditorSize();
    context->settings.update (
        [size] (state::SettingsData& d)
        {
            d.editorWidth = size.x;
            d.editorHeight = size.y;
        });
}
} // namespace drumblend
