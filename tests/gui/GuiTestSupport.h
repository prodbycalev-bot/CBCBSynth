#pragma once

// Shared setup for the GUI tests: the editor's root view over the plugin's real parameter
// registry (addHostParameters), with no host and no audio. JUCE's GUI subsystem is started once per test
// process by the listener in GuiTestListener.cpp.

#include "EngineView.h"
#include "MainView.h"
#include "binding/RegistryModulationAccess.h"
#include "binding/RegistryParameterAccess.h"
#include "theme/Tokens.h"

#include "core/params/GlobalParams.h"
#include "core/params/ParameterRegistry.h"
#include "engines/EngineBase/HostParameters.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <memory>
#include <string>

namespace relic::test
{

/** The editor exactly as the plugin builds it (dimmed unbound controls), but driven by hand:
    no timer, so tests run display frames with tick(). */
/** Which effect each FX slot holds, as the plugin starts: chorus, tape delay, plate, then empty. */
struct FakeEffectSlots final : gui::EffectSlotAccess
{
    std::array<std::string, 8> types{ "bbdChorus", "tapeDelay", "plateReverb" };
    std::uint64_t changes = 0;

    [[nodiscard]] std::string slotType(int slot) const override
    {
        return types.at(static_cast<std::size_t>(slot));
    }

    void setSlotType(int slot, std::string_view effectId) override
    {
        types.at(static_cast<std::size_t>(slot)) = std::string{ effectId };
        ++changes;
    }

    [[nodiscard]] std::uint64_t version() const override { return changes; }
};

struct EditorFixture
{
    EditorFixture()
    {
        gui::registerAllEngineViews(); // every engine's view, as the plugin builds them
        addHostParameters(registry);   // the plugin's own layout: globals and every engine
        REQUIRE(registry.finalise().empty());
        access = std::make_unique<gui::RegistryParameterAccess>(registry);
        modulation = std::make_unique<gui::RegistryModulationAccess>(registry);
        view = std::make_unique<gui::MainView>(
            access.get(),
            nullptr,
            gui::MainView::Options{ .dimUnbound = true, .startTimer = false, .engineName = {} },
            modulation.get(),
            nullptr,
            &slots);
    }

    ~EditorFixture()
    {
        view.reset(); // controls hold handles into access
        modulation.reset();
        access.reset();
    }

    EditorFixture(const EditorFixture&) = delete;
    EditorFixture& operator=(const EditorFixture&) = delete;

    /** Runs enough display frames that every control has polled its parameter once. */
    void pollFrames()
    {
        for (int i = 0; i < gui::tokens::motion::kPollDivider; ++i)
            view->tick();
    }

    ParameterRegistry registry;
    FakeEffectSlots slots;
    std::unique_ptr<gui::RegistryParameterAccess> access;
    std::unique_ptr<gui::RegistryModulationAccess> modulation;
    std::unique_ptr<gui::MainView> view;
};

/** A mouse event at @p position in @p target's own coordinates, as the component would receive it
    from its peer. */
inline juce::MouseEvent mouseEventAt(juce::Component& target,
                                     juce::Point<float> position,
                                     juce::ModifierKeys modifiers = {},
                                     int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return { juce::Desktop::getInstance().getMainMouseSource(),
             position,
             modifiers,
             juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation,
             juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX,
             juce::MouseInputSource::defaultTiltY,
             &target,
             &target,
             now,
             position,
             now,
             clicks,
             false };
}

} // namespace relic::test
