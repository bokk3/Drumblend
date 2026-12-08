#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "import/ImportSession.h"
#include "library/LibraryRegistry.h"
#include "state/Presets.h"
#include "state/Settings.h"

#include <juce_gui_basics/juce_gui_basics.h>

// Gives every test run a JUCE message manager (needed by timers, AudioProcessorValueTreeState and editors).
class JuceTestEnvironment final : public Catch::EventListenerBase
{
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testRunStarting (const Catch::TestRunInfo&) override
    {
        juceInitialiser = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
        // Never read or write the user's real settings file.
        settingsFile = juce::File::createTempFile ("drumblend-settings.json");
        drumblend::state::Settings::useFileForTesting (settingsFile);
        // Nor the user's preset folder.
        presetRoot = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("drumblend-test-presets-" + juce::Uuid().toString().substring (0, 8));
        drumblend::state::presets::useRootForTesting (presetRoot);
        // Nor the user's library registry or Documents folder.
        drumblend::library::LibraryRegistry::useFileForTesting (presetRoot.getChildFile ("libraries.json"));
        drumblend::importer::useDocumentsFolderForTesting (presetRoot.getChildFile ("Documents"));
    }

    void testRunEnded (const Catch::TestRunStats&) override
    {
        settingsFile.deleteFile();
        presetRoot.deleteRecursively();
        juceInitialiser.reset();
    }

private:
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juceInitialiser;
    juce::File settingsFile, presetRoot;
};

CATCH_REGISTER_LISTENER (JuceTestEnvironment)
