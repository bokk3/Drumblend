#pragma once

#include "gui/Controls.h"
#include "gui/EditorContext.h"
#include "gui/LookAndFeel.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace drumblend
{
class DrumBlendProcessor;
class Header;
class StatusBar;
class KitView;
class MixerView;
class AlignView;
class BrowserView;
class SettingsPanel;
class ImportWizard;

// The editor (SPEC §14): header, the active view, status bar, settings overlay. Laid out at a logical size of at least
// 1000 x 640 and scaled by the window scale (75-200 %, GUI-01). One frame clock drives every meter and animation
// (GUI-04). No file I/O in the constructor (GUI-03).
class DrumBlendEditor final : public juce::AudioProcessorEditor,
                              public juce::DragAndDropContainer,
                              public ControlMenuHost,
                              public juce::FileDragAndDropTarget,
                              private juce::Timer,
                              private EditorContext::Listener
{
public:
    static constexpr int minWidth = 1000;
    static constexpr int minHeight = 640;
    static constexpr int maxWidth = 3840;
    static constexpr int maxHeight = 2400;

    explicit DrumBlendEditor (DrumBlendProcessor& processorToEdit);
    ~DrumBlendEditor() override;

    void paint (juce::Graphics& g) override;
    void paintOverChildren (juce::Graphics& g) override;
    void resized() override;
    bool
    keyPressed (const juce::KeyPress& key) override; // Ctrl/Cmd+Z, Ctrl/Cmd+Shift+Z (when the host lets them through)
    void addParameterMenuItems (juce::PopupMenu& menu, int parameterIndex) override; // MIDI learn (ENG-23)

    // GUI-57: dropping a folder anywhere on the editor starts the Import Wizard with it.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;

    ImportWizard& showImportWizard(); // creates it on first use
    ImportWizard* getImportWizard() noexcept { return wizard.get(); }
    void closeImportWizard();

    void showView (View view);
    View getView() const noexcept { return currentView; }
    void showSettings (bool show);
    void setWindowScale (float scale);
    float getWindowScale() const noexcept { return scale; }

    // For tests.
    EditorContext& getContext() noexcept { return *context; }
    juce::Component& getContent() noexcept { return content; }
    void tickForTesting() { context->tick(); }
    KitView& getKitView() noexcept { return *kitView; }
    MixerView& getMixerView() noexcept { return *mixerView; }
    AlignView& getAlignView() noexcept { return *alignView; }
    BrowserView& getBrowserView() noexcept { return *browserView; }
    SettingsPanel& getSettingsPanel() noexcept { return *settingsPanel; }
    StatusBar& getStatusBar() noexcept { return *statusBar; }

private:
    void timerCallback() override; // saves the window size as the global default, shortly after a resize
    void settingsChanged() override;
    void updateTooltips();

    DrumBlendProcessor& drumBlendProcessor;
    DrumBlendLookAndFeel lookAndFeel; // outlives every child
    std::unique_ptr<EditorContext> context;
    juce::Component content; // logical coordinates; the editor scales it
    std::unique_ptr<Header> header;
    std::unique_ptr<StatusBar> statusBar;
    std::unique_ptr<KitView> kitView;
    std::unique_ptr<MixerView> mixerView;
    std::unique_ptr<AlignView> alignView;
    std::unique_ptr<BrowserView> browserView;
    std::unique_ptr<SettingsPanel> settingsPanel;
    std::unique_ptr<ImportWizard> wizard;
    std::unique_ptr<juce::Component> overBudgetOverlay;
    bool dropHighlight = false;
    std::unique_ptr<juce::TooltipWindow> tooltipWindow;
    std::unique_ptr<juce::VBlankAttachment> vblank;
    View currentView = View::kit;
    float scale = 1.0f;
    bool persistSize = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumBlendEditor)
};
} // namespace drumblend
