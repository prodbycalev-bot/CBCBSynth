#pragma once

#include <juce_core/juce_core.h>

#include <cstdint>
#include <vector>

namespace relic::gui
{

/** An engine's patch pins as the editor sees them (ADR-033): a grid of levels from -1 to 1, with
    the engine's own names for its rows (sources) and columns (destinations). The plugin implements
    it over the engine's PinMatrix; the GUI never includes engine code (ADR-018).

    Message thread only. A pin edit is applied to the engine at its next block and marks the
    project changed. */
class PinAccess
{
public:
    virtual ~PinAccess() = default;

    [[nodiscard]] virtual int rows() const = 0;
    [[nodiscard]] virtual int columns() const = 0;
    [[nodiscard]] virtual juce::String rowName(int row) const = 0;
    [[nodiscard]] virtual juce::String columnName(int column) const = 0;

    /** The pin's level, 0 for no pin. */
    [[nodiscard]] virtual float pin(int row, int column) const = 0;

    /** Sets a pin, clamped to -1..1; 0 removes it. */
    virtual void setPin(int row, int column, float level) = 0;

    /** Changes whenever any pin changes, from here, a preset or a state load. */
    [[nodiscard]] virtual std::uint64_t version() const = 0;
};

/** One engine the MODEL menu offers. */
struct EngineChoice
{
    juce::String id;   ///< `dream80`
    juce::String name; ///< `Dream80`, as the menu shows it
};

/** Which engine the plugin plays, and its pins (ADR-033, ADR-034). Message thread only. */
class EngineAccess
{
public:
    virtual ~EngineAccess() = default;

    /** Every engine, in the order the menu lists them. */
    [[nodiscard]] virtual std::vector<EngineChoice> engines() const = 0;

    /** The selected engine's id. */
    [[nodiscard]] virtual juce::String currentEngine() const = 0;

    /** Selects an engine. It fades in over a few milliseconds; held notes carry over. */
    virtual void selectEngine(const juce::String& id) = 0;

    /** Changes whenever the selected engine changes, from here, a preset or a state load. */
    [[nodiscard]] virtual std::uint64_t version() const = 0;

    /** The pins of the engine with @p id, or null when it has none. Valid for the access's life. */
    [[nodiscard]] virtual PinAccess* pins(const juce::String& engineId) = 0;

    /** The step pattern of the engine with @p id (ADR-035): rows are its lanes, columns its steps,
        each cell -1..1, through the same interface as the pins. Null when it has none. */
    [[nodiscard]] virtual PinAccess* steps(const juce::String& /*engineId*/) { return nullptr; }
};

} // namespace relic::gui
