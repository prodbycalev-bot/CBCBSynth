#pragma once

#include "binding/EngineAccess.h"
#include "panels/Panel.h"

#include <juce_data_structures/juce_data_structures.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace relic::gui
{

/** What an engine view is built with. */
struct EngineViewContext
{
    ControlSet& controls;              ///< every control the view makes goes in here, to be bound
    juce::String engineId;             ///< the engine the view is for
    PinAccess* pins = nullptr;         ///< the engine's pins; null without a processor (tests)
    PinAccess* steps = nullptr;        ///< its step pattern (ADR-035); null when it has none
    juce::UndoManager* undo = nullptr; ///< the editor's: pin edits are undoable with the rest
    std::function<void()> closePage;   ///< closes the view's page (its CLOSE button)
    bool dimUnbound = true;            ///< false only in design-comparison renders
};

/** One engine's editor view (ARCHITECTURE.md §11, ADR-034).

    The shared shell (header, voice panel, mod list, effects, browser) is the same for every
    engine. A view replaces some or all of the engine regions of the canvas with its own panels,
    built from the kit's components, at fixed places from the view's own layout header. MainView
    builds every registered view once, binds its controls with the rest, and shows a view's panels
    while its engine is selected.

    An engine with no registered view uses the built-in panels, which are Dream80's.
    TODO(phase-9): move Dream80's panels into engine_views/Dream80 as a view like any other
    (RELIC-047). */
class EngineView
{
public:
    /** The canvas regions a view can take over. The voice panel, the mod list, the effects and
        the scope and mod graph displays are the shell's and stay. */
    enum Region : unsigned
    {
        kLeftColumn = 1u << 0u,    ///< oscillators and LFO (layout::osc, layout::lfo)
        kFilterDisplay = 1u << 1u, ///< the filter display (layout::centre::kFilterPanel)
        kRightColumn = 1u << 2u,   ///< filter and envelopes (layout::filter, layout::env)
    };

    virtual ~EngineView() = default;

    /** The regions this view replaces, ORed. */
    [[nodiscard]] virtual unsigned regions() const = 0;

    /** Builds the view's panels, each positioned on the 1200 x 760 canvas. Called once. The
        panels shown while the engine is selected are returned; the page, if any, is page(). */
    [[nodiscard]] virtual std::vector<std::unique_ptr<juce::Component>> build(EngineViewContext& context) = 0;

    /** The view's engine page, opened over the centre frame by the header's ENGINE button, or
        null. Built by build(); MainView owns it with the panels. */
    [[nodiscard]] virtual std::unique_ptr<juce::Component> takePage() { return {}; }

    /** The editor's 30 Hz poll, for what is not a parameter (pins). */
    virtual void poll() {}
};

/** Engine views by engine id. Filled by registerAllEngineViews(), generated from
    source/engines/engines.cmake for every engine that has a view folder (ADR-034). */
class EngineViewRegistry
{
public:
    using CreateFn = std::unique_ptr<EngineView> (*)();

    static constexpr int kMaxViews = 16;

    /** False if full or the id is already registered. */
    static bool add(std::string_view engineId, CreateFn create) noexcept;

    /** A new view for @p engineId, or null when it has none. */
    [[nodiscard]] static std::unique_ptr<EngineView> create(std::string_view engineId);

    [[nodiscard]] static bool has(std::string_view engineId) noexcept;

    /** Every engine id with a view, in registration order. */
    [[nodiscard]] static std::vector<std::string_view> ids();
};

/** Registers every engine view the build has. Generated; safe to call more than once. Defined in
    the relic_engine_views library, which relic_link_engines() links. */
void registerAllEngineViews() noexcept;

} // namespace relic::gui

/** In a view's .cpp, inside namespace relic::gui: RELIC_REGISTER_ENGINE_VIEW("matrixvc", MatrixVCView).
    The class must be named `<Name>View` for the engine folder `<Name>`: the generated
    registerAllEngineViews() calls relicRegisterEngineView_<Name>View(). */
#define RELIC_REGISTER_ENGINE_VIEW(engineId, ViewClass)                                                    \
    void relicRegisterEngineView_##ViewClass()                                                             \
    {                                                                                                      \
        static_cast<void>(::relic::gui::EngineViewRegistry::add(                                           \
            engineId,                                                                                      \
            []() -> std::unique_ptr<::relic::gui::EngineView> { return std::make_unique<ViewClass>(); })); \
    }
