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
    void resized() override;

private:
    void rebuild();
    void setTarget (const juce::String& token, int choice);
    void mapToLibrary (int index);
    juce::Label tokensTitle, micsTitle, referenceLabel, existingCaption;
    juce::ComboBox existingBox;
    juce::TextButton suggestButton { strings::resuggestMics };
    juce::Viewport tokenView, micView;
    juce::Component tokenHolder, micHolder;
    std::vector<std::unique_ptr<juce::Component>> tokenRows, micRows;
    std::vector<library::RegistryEntry> libraries;
};

class LayersPage final : public WizardPage, private juce::ListBoxModel
{
public:
    explicit LayersPage (ImportWizard& w);
    void refresh() override;
    juce::String summary() const override;
    void resized() override;

private:
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void applyEdits();
    juce::Label sourceCaption, wordsCaption, clustersCaption, rangesCaption, takesCaption, planInfo;
    juce::ComboBox sourceBox, rangesBox;
    juce::TextEditor wordsEditor, clustersEditor, takesEditor;
    juce::ListBox list { "sounds", nullptr };
    importer::ImportPlan plan;
    juce::String planError;
};

class ValidatePage final : public WizardPage, private juce::ListBoxModel
{
public:
    explicit ValidatePage (ImportWizard& w);
    void entered() override;
    void refresh() override;
    bool canContinue (juce::String& why) override;
    juce::String summary() const override;
    void resized() override;

private:
    struct Group
    {
        juce::String check;
        std::vector<const importer::Issue*> issues;
        bool blocking = false;
        bool error = false;
    };
    int getNumRows() override;
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void showGroup();
    void analyseAgain();

    struct InstanceModel final : juce::ListBoxModel
    {
        explicit InstanceModel (ValidatePage& p)
            : page (p)
        {
        }
        int getNumRows() override;
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        ValidatePage& page;
    };

    std::vector<Group> groups;
    InstanceModel instanceModel { *this };
    juce::ListBox groupList { "checks", nullptr }, instanceList { "issues", nullptr };
    juce::Label checkTitle, checkText, actionCaption, resultLabel;
    juce::ComboBox actionBox;
    juce::StringArray actions;
    juce::TextButton againButton { strings::runAgain }, recommendedButton { strings::applyRecommended },
        showSoundButton { strings::showSound };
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
    juce::Rectangle<int> waveArea() const;

    juce::ListBox list { "sounds", nullptr };
    juce::Label soundTitle, soundInfo;
    juce::ComboBox layerBox, takeBox;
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
