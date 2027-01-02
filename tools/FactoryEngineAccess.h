#pragma once

// gui::EngineAccess over engines made by EngineFactory, without a processor: for the GUI tests and
// the snapshot tool, which build the editor with no plugin behind it. Selecting an engine only
// records the choice; the pins are each engine's real PinMatrix, with its real row and column
// names, so what the editor shows is what the plugin would show.

#include "binding/EngineAccess.h"

#include "engines/EngineBase/Engine.h"
#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/PinMatrix.h"

#include <memory>
#include <string>
#include <vector>

namespace relic::tools
{

class FactoryEngineAccess final : public gui::EngineAccess
{
public:
    /** Every registered engine; registerAllEngines() must have run (addHostParameters does). */
    FactoryEngineAccess()
    {
        for (const auto& entry : EngineFactory::entries())
        {
            const auto& d = entry.describe();
            Slot slot;
            slot.choice = { juce::String{ std::string{ d.id } },
                            juce::String{ std::string{ d.displayName } } };
            slot.engine = EngineFactory::create(d.id);
            if (slot.engine != nullptr && slot.engine->pinMatrix() != nullptr)
                slot.pins = std::make_unique<Pins>(*slot.engine->pinMatrix(), edits);
            if (slot.engine != nullptr && slot.engine->stepPattern() != nullptr)
                slot.steps = std::make_unique<Pins>(*slot.engine->stepPattern(), edits);
            slots.push_back(std::move(slot));
        }

        if (!slots.empty())
            selected = slots.front().choice.id;
    }

    // The pins hold a reference to the edit count.
    FactoryEngineAccess(const FactoryEngineAccess&) = delete;
    FactoryEngineAccess& operator=(const FactoryEngineAccess&) = delete;
    FactoryEngineAccess(FactoryEngineAccess&&) = delete;
    FactoryEngineAccess& operator=(FactoryEngineAccess&&) = delete;
    ~FactoryEngineAccess() override = default;

    [[nodiscard]] std::vector<gui::EngineChoice> engines() const override
    {
        std::vector<gui::EngineChoice> all;
        all.reserve(slots.size());
        for (const auto& slot : slots)
            all.push_back(slot.choice);
        return all;
    }

    [[nodiscard]] juce::String currentEngine() const override { return selected; }

    void selectEngine(const juce::String& id) override
    {
        for (const auto& slot : slots)
            if (slot.choice.id == id && id != selected)
            {
                selected = id;
                ++changes;
            }
    }

    [[nodiscard]] std::uint64_t version() const override { return changes; }

    [[nodiscard]] gui::PinAccess* pins(const juce::String& engineId) override
    {
        for (auto& slot : slots)
            if (slot.choice.id == engineId)
                return slot.pins.get();
        return nullptr;
    }

    [[nodiscard]] gui::PinAccess* steps(const juce::String& engineId) override
    {
        for (auto& slot : slots)
            if (slot.choice.id == engineId)
                return slot.steps.get();
        return nullptr;
    }

    /** The engine's own matrix, to set pins as a preset would; null when it has none. */
    [[nodiscard]] PinMatrix* matrix(const juce::String& engineId) noexcept
    {
        for (auto& slot : slots)
            if (slot.choice.id == engineId && slot.engine != nullptr)
                return slot.engine->pinMatrix();
        return nullptr;
    }

    /** Pin edits made through pins(), as the plugin's host would be told of them. */
    [[nodiscard]] int pinEdits() const noexcept { return edits; }

private:
    class Pins final : public gui::PinAccess
    {
    public:
        Pins(PinMatrix& matrixToUse, int& editCount)
            : matrix(matrixToUse)
            , count(editCount)
        {
        }

        [[nodiscard]] int rows() const override { return matrix.rows(); }

        [[nodiscard]] int columns() const override { return matrix.columns(); }

        [[nodiscard]] juce::String rowName(int row) const override
        {
            return juce::String{ std::string{ matrix.rowName(row) } };
        }

        [[nodiscard]] juce::String columnName(int column) const override
        {
            return juce::String{ std::string{ matrix.columnName(column) } };
        }

        [[nodiscard]] float pin(int row, int column) const override { return matrix.pin(row, column); }

        void setPin(int row, int column, float level) override
        {
            matrix.setPin(row, column, level);
            ++count;
        }

        [[nodiscard]] std::uint64_t version() const override { return matrix.version(); }

    private:
        PinMatrix& matrix;
        int& count;
    };

    struct Slot
    {
        gui::EngineChoice choice;
        std::unique_ptr<Engine> engine;
        std::unique_ptr<Pins> pins;
        std::unique_ptr<Pins> steps; ///< the step pattern, through the same adapter
    };

    std::vector<Slot> slots;
    juce::String selected;
    std::uint64_t changes = 0;
    int edits = 0;
};

} // namespace relic::tools
