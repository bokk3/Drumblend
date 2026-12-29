#pragma once

#include "gui/Controls.h"
#include "gui/ImportWizard.h"

// The pages of the Import Wizard (SPEC GUI-50..56). Internal to ImportWizard.cpp and WizardPages.cpp.
namespace drumblend
{
class SourcePage final : public WizardPage
{
public:
    explicit SourcePage (ImportWizard& w);
    void useFolder (const juce::File& folder);
    void refresh() override;
    bool canContinue (juce::String& why) override;
    juce::String summary() const override;
    void resized() override;

private:
    void chooseFolder();
    juce::Label intro, folderLabel, nameCaption, namingCaption, info;
    juce::TextButton chooseButton { strings::chooseSource }, resumeButton { strings::resumeSession },
        profileButton { strings::loadProfile };
    juce::TextEditor nameEditor;
    juce::ComboBox namingBox;
    std::vector<juce::String> namingPatterns;
    std::unique_ptr<juce::FileChooser> chooser;
};

class MapPage final : public WizardPage, private juce::TableListBoxModel
{
public:
    explicit MapPage (ImportWizard& w);
    void refresh() override;
    bool canContinue (juce::String& why) override;
    juce::String summary() const override;
    void resized() override;

private:
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int width, int height, bool selected) override;
    void paintCell (juce::Graphics&, int row, int column, int width, int height, bool selected) override;
    void assignSelected();
    juce::StringArray selectedStems() const;

    juce::Label patternCaption, patternError, countLabel;
    juce::TextEditor patternEditor;
    juce::ToggleButton regexButton { strings::regexMode };
    std::vector<std::unique_ptr<juce::TextButton>> tokenButtons;
    juce::TextButton assignButton { strings::assignSelected }, clearButton { strings::clearAssignment };
    juce::TableListBox table { "files", nullptr };
    std::vector<importer::ImportSession::MappedFile> rows;
    int mappedCount = 0;
};

class MicsPage final : public WizardPage
{
public:
    explicit MicsPage (ImportWizard& w);
    void refresh() override;
    bool canContinue (juce::String& why) override;
    juce::String summary() const override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void rebuild();
    void setTarget (const juce::String& token, int choice);
    void pairTokens (const juce::String& leftToken, const juce::String& rightToken);
    void mapToLibrary (int index);
    int channelsForMic (const importer::MicConfig& mic) const;
    juce::Label tokensTitle, micsTitle, referenceLabel, existingCaption;
    juce::ComboBox existingBox;
    juce::TextButton suggestButton { strings::resuggestMics };
    juce::Viewport tokenView, micView;
    juce::Component tokenHolder, micHolder;
    juce::Rectangle<int> micHeaderArea;
    std::vector<std::unique_ptr<juce::Component>> tokenRows, micRows;
    std::vector<library::RegistryEntry> libraries;
    std::vector<library::MicDefinition> mappedLibraryMics;
};

class LayersPage final : public WizardPage, private juce::ListBoxModel
{
public:
    explicit LayersPage (ImportWizard& w);
    void entered() override;
    void refresh() override;
    juce::String summary() const override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void applyEdits();
    void syncControlsToSelection();
    void rebuildSoundAndTemplateBoxes();
    void mergeSelectedLayer();
    void splitSelectedLayer();
    void renameSelectedLayer();
    void toggleExcludeSelectedHit();
    void moveSelectedHit();
    void reorderSelectedByLoudness();
    void applySelectedTemplate();
    void saveCurrentTemplate();
    const importer::PlanSound* selectedSound() const;
    importer::SoundLayerOverride& soundOverride (const juce::String& soundId);
    std::vector<std::pair<int, int>> currentRanges (const importer::PlanSound& sound) const;
    std::vector<float> currentBoundaries (const importer::PlanSound& sound) const;
    juce::Rectangle<int> scatterArea() const;
    juce::Rectangle<int> rangeBarArea() const;

    juce::Label soundCaption, scopeCaption, sourceCaption, rangesCaption, templateCaption, wordsCaption,
        clustersCaption, takesCaption, planInfo;
    juce::ComboBox soundBox, scopeBox, sourceBox, rangesBox, templateBox;
    juce::TextEditor wordsEditor, clustersEditor, takesEditor;
    juce::TextButton saveTemplateButton { strings::saveTemplate }, mergeButton { strings::mergeLayers },
        splitButton { strings::splitLayer }, renameButton { strings::renameLayer },
        orderButton { strings::orderByLoudness }, excludeHitButton { strings::excludeHit },
        moveHitButton { strings::moveHit };
    juce::ListBox list { "layers", nullptr };
    importer::ImportPlan plan;
    std::vector<float> hitLoudness;
    std::vector<importer::LayerTemplate> availableTemplates;
    juce::String planError;
    juce::String selectedSoundId;
    juce::String selectedHitKey;
    int dragBoundary = -1;
    int dragRangeBoundary = -1;
};

class ValidatePage final : public WizardPage, private juce::ListBoxModel
{
public:
    explicit ValidatePage (ImportWizard& w);
    void entered() override;
    void refresh() override;
    bool canContinue (juce::String& why) override;
    juce::String summary() const override;
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Group
    {
        juce::String key;   // check id (by check) or sound name (by sound)
        juce::String check; // check id when grouped by check (or first check when by sound)
        std::vector<const importer::Issue*> issues;
        bool blocking = false;
        bool error = false;
    };
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void showGroup();
    void openSoundForIssue (const importer::Issue* issue);
    void analyseAgain();

    struct InstanceModel final : juce::ListBoxModel
    {
        explicit InstanceModel (ValidatePage& p)
            : page (p)
        {
        }
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
        ValidatePage& page;
    };

    std::vector<Group> groups;
    InstanceModel instanceModel { *this };
    juce::ListBox groupList { "checks", nullptr }, instanceList { "issues", nullptr };
    juce::Label checkTitle, checkText, actionCaption, resultLabel;
    juce::ComboBox actionBox;
    juce::StringArray actions;
    juce::TextButton againButton { strings::runAgain }, recommendedButton { strings::applyRecommended },
        showSoundButton { strings::showSound }, groupByButton { strings::groupBySound },
        detailsButton { strings::techDetails };
    bool groupBySound = false;
    bool showDetails = false;
};

class AnalysePage final : public WizardPage, private juce::ListBoxModel
{
public:
    explicit AnalysePage (ImportWizard& w);
    void refresh() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    juce::ListBox list { "sounds", nullptr };
    juce::Label header;
};

class ReviewPage final : public WizardPage, private juce::ListBoxModel
{
public:
    explicit ReviewPage (ImportWizard& w);
    ~ReviewPage() override;
    void entered() override;
    void refresh() override;
    void resized() override;
    void paint (juce::Graphics&) override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    const library::SoundDefinition* current() const;
    void load(); // the selected sound with the overrides, in the background
    void rebuildMics();
    void refreshHitCorrection();
    juce::Rectangle<int> waveArea() const;

    juce::ListBox list { "sounds", nullptr };
    juce::Label matrixHeader, soundTitle, soundInfo, hitCorrLabel;
    juce::ComboBox layerBox, takeBox, hitCorrMicBox;
    ValueControl hitCorrOffset { ValueControl::Style::bar }, hitCorrGain { ValueControl::Style::bar },
        hitCorrDc { ValueControl::Style::bar };
    juce::TextButton hitCorrPolarity { strings::polarityShort };
    juce::TextButton playButton { strings::playHit }, resetButton { strings::resetSound };
    std::vector<std::unique_ptr<juce::Component>> micRows;
    engine::SoundData::Ptr loaded;
    juce::String loadedKey;
    juce::ThreadPool loader { juce::ThreadPoolOptions {}.withThreadName ("DrumBlend review").withNumberOfThreads (1) };
    std::atomic<int> loadTicket { 0 };
};

class WritePage final : public WizardPage
{
public:
    explicit WritePage (ImportWizard& w);
    void refresh() override;
    bool canContinue (juce::String& why) override;
    juce::String summary() const override;
    void resized() override;
    void start();

private:
    void chooseTarget();
    void finished();
    juce::Label modeCaption, targetCaption, targetLabel, rateCaption, formatLabel, estimateLabel, resultLabel;
    juce::ComboBox modeBox, rateBox;
    juce::TextButton targetButton { strings::chooseTarget }, profileButton { strings::saveProfile },
        startButton { strings::startImport }, reportButton { strings::openReport }, doneButton { strings::done };
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace drumblend
