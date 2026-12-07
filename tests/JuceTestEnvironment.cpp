#include <catch2/catch_test_case_info.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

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
    }

    void testRunEnded (const Catch::TestRunStats&) override
    {
        settingsFile.deleteFile();
        juceInitialiser.reset();
    }

private:
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> juceInitialiser;
    juce::File settingsFile;
};

CATCH_REGISTER_LISTENER (JuceTestEnvironment)
