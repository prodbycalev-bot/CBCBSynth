// Starts JUCE's GUI subsystem for the whole test run, and shuts it down at the end.
//
// Every component, font and image needs it, and it must outlive them all. A listener rather than a
// function-local static so shutdown happens at a defined point (after the last test, before
// static destruction), which is where JUCE's leak detector expects it.
//
// No display is needed: the editor renders into an Image, so this runs headless in CI.

#include <juce_gui_basics/juce_gui_basics.h>

#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <memory>

namespace
{

class JuceGuiListener final : public Catch::EventListenerBase
{
public:
    using Catch::EventListenerBase::EventListenerBase;

    void testRunStarting(const Catch::TestRunInfo&) override
    {
        gui = std::make_unique<juce::ScopedJuceInitialiser_GUI>();
    }

    void testRunEnded(const Catch::TestRunStats&) override { gui.reset(); }

private:
    std::unique_ptr<juce::ScopedJuceInitialiser_GUI> gui;
};

} // namespace

CATCH_REGISTER_LISTENER(JuceGuiListener)
