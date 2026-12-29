#include "gui/ImportWizard.h"

#include "PluginProcessor.h"
#include "gui/Controls.h"
#include "gui/Dialogs.h"
#include "gui/Theme.h"
#include "gui/WizardPages.h"
#include "import/SourceScanner.h"
#include "library/LibraryRegistry.h"

namespace drumblend
{
namespace
{
const char* const stepNames[] { strings::stepSource,   strings::stepMap,     strings::stepMics,   strings::stepLayers,
                                strings::stepValidate, strings::stepAnalyse, strings::stepReview, strings::stepWrite };
} // namespace

ImportWizard::ImportWizard (EditorContext& c)
    : context (c)
    , session (std::make_unique<importer::ImportSession>())
{
    setTitle (strings::wizardTitle);
    setWantsKeyboardFocus (true);
    setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    backButton.onClick = [this] { back(); };
    nextButton.onClick = [this] { next(); };
    cancelButton.onClick = [this]
    {
        if (busy)
            cancel = true;
        else
            requestClose();
    };
    cancelButton.setTooltip (strings::tipCancelImport);
    backButton.setTooltip (strings::back);
    nextButton.setTooltip (strings::next);
    quickButton.setTooltip (strings::tipQuickImport);
    quickButton.onClick = [this] { quickImport(); };
    quickButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    quickButton.setColour (juce::TextButton::textColourOffId, theme::onAccent);
    styleCaption (statusLabel, theme::textBody);
    for (juce::Component* comp :
         std::initializer_list<juce::Component*> { &backButton, &nextButton, &cancelButton, &statusLabel })
        addAndMakeVisible (comp);
    addChildComponent (quickButton);
    showStep (source);
}

ImportWizard::~ImportWizard()
{
    stopTimer();
    cancel = true;
    worker.removeAllJobs (true, 60000);
    page.reset();
}

// ---------------------------------------------------------------------------------------------------------------------
void ImportWizard::startNew (const juce::File& sourceFolder)
{
    session = std::make_unique<importer::ImportSession>();
    furthest = source;
    reviewSound = {};
    showStep (source);
    if (sourceFolder.isDirectory())
        if (auto* sourcePage = dynamic_cast<SourcePage*> (page.get()))
            sourcePage->useFolder (sourceFolder);
}

void ImportWizard::resume (const juce::File& sessionFile)
{
    auto loaded = std::make_unique<importer::ImportSession>();
    if (const auto r = loaded->load (sessionFile); r.failed())
    {
        if (context.showMessage != nullptr)
            context.showMessage (r.getErrorMessage());
        return;
    }
    session = std::move (loaded);
    furthest = map;
    showStep (source);
    run (
        strings::checking, [] (importer::ImportSession& s, std::atomic<bool>& stop) { s.scan (false, &stop); },
        [this] { showStep (map); });
}

void ImportWizard::manageLibrary (const juce::String& libraryId, EditorContext::LibraryAction action)
{
    const auto entry = context.registry.find (libraryId);
    if (! entry.has_value())
        return;
    session = std::make_unique<importer::ImportSession>();
    session->libraryRoot = entry->root;
    session->sourceFolder = juce::File (entry->sourceFolders[0]);
    importer::ImportProfile profile;
    const auto hasProfile =
        importer::loadProfile (importer::ImportSession::profileFileOf (entry->root), profile).wasOk();
    if (hasProfile)
        session->profile = profile;
    session->profile.libraryName = entry->name;
    reviewSound = {};

    if (action == EditorContext::LibraryAction::addSounds)
    {
        // LIB-21/23: new recordings into this library; the mic setup of the library keeps its IDs.
        session->addToExisting = true;
        session->sourceFolder = juce::File();
        furthest = source;
        showStep (source);
        return;
    }
    if (action == EditorContext::LibraryAction::convert)
        session->profile.outputMode = session->profile.outputMode == importer::OutputMode::reference
                                          ? importer::OutputMode::consolidate
                                          : importer::OutputMode::reference;
    if (! session->sourceFolder.isDirectory())
    {
        if (context.showMessage != nullptr)
            context.showMessage (strings::libNoSource);
        showStep (source);
        return;
    }
    const auto targetStep = action == EditorContext::LibraryAction::editMics ? mics : validate;
    furthest = targetStep;
    showStep (source);
    run (
        strings::checking, [hasProfile] (importer::ImportSession& s, std::atomic<bool>& stop)
        { s.scan (! hasProfile, &stop); }, [this, targetStep] { showStep (targetStep); });
}

// ---------------------------------------------------------------------------------------------------------------------
void ImportWizard::showStep (int newStep)
{
    step = juce::jlimit (0, numSteps - 1, newStep);
    furthest = std::max (furthest, step);
    switch (step)
    {
        case source:
            page = std::make_unique<SourcePage> (*this);
            break;
        case map:
            page = std::make_unique<MapPage> (*this);
            break;
        case mics:
            page = std::make_unique<MicsPage> (*this);
            break;
        case layers:
            page = std::make_unique<LayersPage> (*this);
            break;
        case validate:
            page = std::make_unique<ValidatePage> (*this);
            break;
        case analyse:
            page = std::make_unique<AnalysePage> (*this);
            break;
        case review:
            page = std::make_unique<ReviewPage> (*this);
            break;
        default:
            page = std::make_unique<WritePage> (*this);
            break;
    }
    addAndMakeVisible (*page);
    resized();
    page->entered();
    updateButtons();
    repaint();
}

void ImportWizard::next()
{
    juce::String why;
    if (busy || page == nullptr || ! page->canContinue (why) || step >= write)
        return;
    showStep (step + 1);
}

void ImportWizard::back()
{
    if (! busy && step > source)
        showStep (step - 1);
}

void ImportWizard::quickImport()
{
    // GUI-60: Analyse was done on the Source step; go straight to Write and start.
    if (busy || step != source || ! session->quickPathAvailable())
        return;
    furthest = write;
    showStep (write);
    if (auto* writePage = dynamic_cast<WritePage*> (page.get()))
        writePage->start();
}

void ImportWizard::requestClose()
{
    auto close = [safe = juce::Component::SafePointer<ImportWizard> (this)]
    {
        if (safe != nullptr && safe->onClose != nullptr)
            safe->onClose();
    };
    const auto written = session->hasResult() && session->getLastResult().written;
    if (written || session->sourceFolder == juce::File())
    {
        close();
        return;
    }
    // IMP-05 / GUI-50: closing offers to save the session.
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle (strings::saveSessionTitle)
                                      .withMessage (strings::saveSessionPrompt)
                                      .withButton (strings::saveSession, 1)
                                      .withButton (strings::discard, 2)
                                      .withButton (strings::cancel, 0)
                                      .withAssociatedComponent (this),
                                  [this, close] (int result)
                                  {
                                      if (result == 2)
                                          close();
                                      if (result != 1)
                                          return;
                                      const auto name = juce::File::createLegalFileName (session->profile.libraryName);
                                      const auto file = importer::defaultProfilesFolder().getChildFile (
                                          (name.isNotEmpty() ? name : juce::String ("Import")) + ".dbsession");
                                      if (const auto r = session->save (file);
                                          r.failed() && context.showMessage != nullptr)
                                          context.showMessage (r.getErrorMessage());
                                      else if (context.showMessage != nullptr)
                                          context.showMessage (file.getFullPathName());
                                      close();
                                  });
}

// ---------------------------------------------------------------------------------------------------------------------
void ImportWizard::run (const juce::String& what,
                        std::function<void (importer::ImportSession&, std::atomic<bool>&)> work,
                        std::function<void()> done)
{
    if (busy)
        return;
    busy = true;
    cancel = false;
    workFinished = false;
    workName = what;
    {
        const std::lock_guard<std::mutex> guard (progressLock);
        progress = { what, 0, 0 };
    }
    whenDone = std::move (done);
    if (page != nullptr)
        page->setEnabled (false);
    updateButtons();
    worker.addJob (
        [this, job = std::move (work)]
        {
            job (*session, cancel);
            workFinished = true;
        });
    startTimerHz (15);
}

void ImportWizard::timerCallback()
{
    if (workFinished)
        finishWork();
    else
        statusLabel.setText (getStatusText(), juce::dontSendNotification);
}

void ImportWizard::finishWork()
{
    stopTimer();
    workFinished = false;
    busy = false;
    if (page != nullptr)
        page->setEnabled (true);
    auto done = std::move (whenDone);
    whenDone = nullptr;
    if (done != nullptr)
        done();
    if (page != nullptr)
        page->refresh();
    updateButtons();
}

bool ImportWizard::waitUntilIdle (int timeoutMs)
{
    const auto end = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (timeoutMs);
    while (busy)
    {
        if (workFinished)
        {
            finishWork();
            continue;
        }
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::Thread::sleep (5);
    }
    return true;
}

importer::ProgressCallback ImportWizard::progressCallback()
{
    return [this] (const importer::Progress& p)
    {
        const std::lock_guard<std::mutex> guard (progressLock);
        progress = p;
    };
}

juce::String ImportWizard::getStatusText() const
{
    if (busy)
    {
        const std::lock_guard<std::mutex> guard (progressLock);
        auto text = workName;
        if (progress.stage.isNotEmpty() && progress.stage != workName)
            text << " " << progress.stage;
        if (progress.total > 0)
            text << " " << juce::String (juce::roundToInt (100.0 * progress.done / progress.total)) << " %";
        return text;
    }
    return page != nullptr ? page->summary() : juce::String();
}

void ImportWizard::setReviewSound (const juce::String& soundId)
{
    reviewSound = soundId;
}

void ImportWizard::updateButtons()
{
    juce::String why;
    const auto canGo = page != nullptr && page->canContinue (why);
    backButton.setEnabled (! busy && step > source);
    nextButton.setEnabled (! busy && canGo && step < write);
    nextButton.setTooltip (canGo ? juce::String (strings::next) : why);
    cancelButton.setButtonText (busy ? strings::cancel : strings::close);
    quickButton.setVisible (step == source && ! busy && session->quickPathAvailable());
    statusLabel.setText (getStatusText(), juce::dontSendNotification);
    statusLabel.setColour (juce::Label::textColourId,
                           canGo || busy || step == write ? theme::textSecondary : theme::warning);
    repaint (stepBar());
}

// ---------------------------------------------------------------------------------------------------------------------
juce::Rectangle<int> ImportWizard::panel() const
{
    return getLocalBounds().reduced (8);
}

juce::Rectangle<int> ImportWizard::stepBar() const
{
    return panel().reduced (12, 0).withTrimmedTop (10).withHeight (30);
}

juce::Rectangle<int> ImportWizard::stepBounds (int index) const
{
    auto bar = stepBar().withTrimmedLeft (90);
    const auto w = bar.getWidth() / numSteps;
    return { bar.getX() + index * w, bar.getY(), w, bar.getHeight() };
}

void ImportWizard::paint (juce::Graphics& g)
{
    // Opaque obsidian canvas so the underlying status bar never bleeds half-sliced under the wizard card.
    g.fillAll (theme::bg0);
    theme::drawCard (g, panel().toFloat(), theme::radius + 2.0f);

    g.setColour (theme::accentBright);
    g.setFont (theme::font (theme::textLarge, true));
    g.drawText (strings::wizardTitle, stepBar().withWidth (90), juce::Justification::centredLeft);

    // Connected modern step-node progress bar (GUI-50); every step reached so far stays clickable.
    for (int i = 0; i < numSteps; ++i)
    {
        const auto r = stepBounds (i).toFloat();
        const auto current = i == step;
        const auto reached = i <= furthest;
        const auto completed = i < step;

        if (i < numSteps - 1)
        {
            const auto nextR = stepBounds (i + 1).toFloat();
            const auto y = r.getCentreY();
            g.setColour (i < step ? theme::accent.withAlpha (0.7f) : theme::line.withAlpha (0.8f));
            g.drawHorizontalLine (juce::roundToInt (y), r.getRight() - 8.0f, nextR.getX() + 8.0f);
        }

        const auto pill = r.reduced (8.0f, 3.0f);
        if (current)
        {
            theme::drawGlow (g, pill.getCentre(), pill.getWidth() * 0.45f, theme::accent, 0.22f);
            g.setColour (theme::accent.withAlpha (0.16f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (theme::accent.withAlpha (0.85f));
            g.drawRoundedRectangle (pill, pill.getHeight() * 0.5f, 1.2f);
        }
        else if (completed)
        {
            g.setColour (theme::bg2.withAlpha (0.8f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (theme::lineBright.withAlpha (0.7f));
            g.drawRoundedRectangle (pill, pill.getHeight() * 0.5f, 0.9f);
        }

        g.setColour (current
                         ? theme::accentBright
                         : (reached ? theme::textPrimary.withAlpha (0.9f) : theme::textSecondary.withAlpha (0.55f)));
        g.setFont (current ? theme::semiBoldFont (11.5f) : theme::font (11.5f));
        const auto prefix = completed ? juce::String::fromUTF8 ("\xe2\x9c\x93 ") : juce::String (i + 1) + " ";
        g.drawText (prefix + juce::String (stepNames[i]).toUpperCase(), pill, juce::Justification::centred, true);
    }
    g.setColour (theme::line);
    g.drawHorizontalLine (stepBar().getBottom() + 6, static_cast<float> (panel().getX() + 1),
                          static_cast<float> (panel().getRight() - 1));
}

void ImportWizard::resized()
{
    auto area = panel().reduced (16, 10);
    area.removeFromTop (stepBar().getHeight() + 18);
    auto bottom = area.removeFromBottom (30);
    cancelButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (8);
    nextButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (4);
    backButton.setBounds (bottom.removeFromRight (90));
    bottom.removeFromRight (12);
    quickButton.setBounds (bottom.removeFromRight (260));
    statusLabel.setBounds (bottom);
    area.removeFromBottom (10);
    if (page != nullptr)
        page->setBounds (area);
}

void ImportWizard::mouseDown (const juce::MouseEvent& e)
{
    if (busy)
        return;
    for (int i = 0; i <= furthest; ++i)
        if (stepBounds (i).contains (e.getPosition()) && i != step)
        {
            showStep (i);
            return;
        }
}

bool ImportWizard::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        cancelButton.triggerClick();
        return true;
    }
    return false;
}
} // namespace drumblend
