#pragma once

#include "engine/SoundData.h"
#include "gui/EditorContext.h"
#include "gui/Strings.h"
#include "import/ImportSession.h"

#include <mutex>

// The Import Wizard (SPEC §14.4.7, GUI-50..60): a full-editor overlay with the steps
// Source > Map > Mics > Layers > Validate > Analyse > Review > Write, Back / Next, and per step a summary of errors and
// warnings. It edits an ImportSession and runs its scan, analysis and write on a worker thread, so the plug-in keeps
// playing (IMP-03); while that runs the page is locked and Cancel stops the work.
namespace drumblend
{
class WizardPage;

class ImportWizard final : public juce::Component, private juce::Timer
{
public:
    enum Step
    {
        source,
        map,
        mics,
        layers,
        validate,
        analyse,
        review,
        write,
        numSteps
    };

    explicit ImportWizard (EditorContext& context);
    ~ImportWizard() override;

    void startNew (const juce::File& sourceFolder); // empty = the user chooses
    void manageLibrary (const juce::String& libraryId, EditorContext::LibraryAction action);
    void resume (const juce::File& sessionFile);
    std::function<void()> onClose;

    void showStep (int step);
    int getStep() const noexcept { return step; }
    importer::ImportSession& getSession() noexcept { return *session; }
    bool isBusy() const noexcept { return busy.load(); }
    bool waitUntilIdle (int timeoutMs); // tests: runs the completion on this thread
    void next();
    void back();
    void requestClose(); // offers to save the session (IMP-05)
    void quickImport();  // GUI-60

    // Background work (one at a time).
    void run (const juce::String& what, std::function<void (importer::ImportSession&, std::atomic<bool>&)> work,
              std::function<void()> done);
    juce::String getStatusText() const;
    importer::ProgressCallback progressCallback(); // for work run by run(): feeds the status line
    void setReviewSound (const juce::String& soundId);
    const juce::String& getReviewSound() const noexcept { return reviewSound; }
    EditorContext& getContext() noexcept { return context; }
    void updateButtons(); // a page changed something that decides whether Next is possible

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override; // the step bar
    bool keyPressed (const juce::KeyPress&) override;

private:
    void timerCallback() override;
    void finishWork();
    juce::Rectangle<int> stepBar() const;
    juce::Rectangle<int> stepBounds (int index) const;
    juce::Rectangle<int> panel() const;

    EditorContext& context;
    std::unique_ptr<importer::ImportSession> session;
    int step = source;
    int furthest = source;
    std::unique_ptr<WizardPage> page;
    juce::TextButton backButton { strings::back }, nextButton { strings::next }, cancelButton { strings::cancel },
        quickButton { strings::quickImport };
    juce::Label statusLabel;
    juce::String reviewSound;

    std::atomic<bool> busy { false }, cancel { false };
    mutable std::mutex progressLock;
    importer::Progress progress;
    juce::String workName;
    std::function<void()> whenDone;
    std::atomic<bool> workFinished { false };
    juce::ThreadPool worker { juce::ThreadPoolOptions {}
                                  .withThreadName ("DrumBlend import wizard")
                                  .withNumberOfThreads (1)
                                  .withDesiredThreadPriority (juce::Thread::Priority::low) };
};

// A step of the wizard.
class WizardPage : public juce::Component
{
public:
    explicit WizardPage (ImportWizard& w)
        : wizard (w)
        , session (w.getSession())
    {
    }
    virtual void refresh() {}                                 // the session changed
    virtual bool canContinue (juce::String&) { return true; } // false: Next is disabled with this reason
    virtual void entered() {}                                 // just shown
    virtual juce::String summary() const { return {}; }       // errors / warnings of this step (GUI-50)

protected:
    ImportWizard& wizard;
    importer::ImportSession& session;
};
} // namespace drumblend
