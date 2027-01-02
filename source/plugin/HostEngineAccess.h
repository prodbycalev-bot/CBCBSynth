#pragma once

#include "RelicProcessor.h"
#include "binding/EngineAccess.h"

#include <memory>
#include <vector>

namespace relic
{

/** The editor's view of the processor's engines and their pins (ADR-018, ADR-033, ADR-034).
    Message thread only, as engine selection is. */
class HostEngineAccess final : public gui::EngineAccess
{
public:
    explicit HostEngineAccess(RelicProcessor& processorToUse)
        : processor(processorToUse)
    {
        for (const auto& id : processor.engineIds())
            if (auto* matrix = processor.enginePins(id))
                pinAccess.emplace_back(id, std::make_unique<Pins>(*matrix, processor));

        for (const auto& id : processor.engineIds())
            if (auto* pattern = processor.engineSteps(id))
                stepAccess.emplace_back(id, std::make_unique<Pins>(*pattern, processor));
    }

    [[nodiscard]] std::vector<gui::EngineChoice> engines() const override
    {
        std::vector<gui::EngineChoice> all;
        for (const auto& id : processor.engineIds())
            all.push_back({ id, processor.engineDisplayName(id) });
        return all;
    }

    [[nodiscard]] juce::String currentEngine() const override { return processor.currentEngineId(); }

    void selectEngine(const juce::String& id) override { static_cast<void>(processor.selectEngine(id)); }

    [[nodiscard]] std::uint64_t version() const override { return processor.engineVersion(); }

    [[nodiscard]] gui::PinAccess* pins(const juce::String& engineId) override
    {
        for (auto& [id, access] : pinAccess)
            if (id == engineId)
                return access.get();

        return nullptr;
    }

    [[nodiscard]] gui::PinAccess* steps(const juce::String& engineId) override
    {
        for (auto& [id, access] : stepAccess)
            if (id == engineId)
                return access.get();

        return nullptr;
    }

private:
    /** One engine's PinMatrix. An edit is a change to the project the host should know about,
        as an effect type change is. */
    class Pins final : public gui::PinAccess
    {
    public:
        Pins(PinMatrix& matrixToUse, RelicProcessor& processorToUse)
            : matrix(matrixToUse)
            , processor(processorToUse)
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
            processor.notifyEngineStateEdited();
        }

        [[nodiscard]] std::uint64_t version() const override { return matrix.version(); }

    private:
        PinMatrix& matrix;
        RelicProcessor& processor;
    };

    RelicProcessor& processor;
    std::vector<std::pair<juce::String, std::unique_ptr<Pins>>> pinAccess;
    std::vector<std::pair<juce::String, std::unique_ptr<Pins>>> stepAccess; ///< the same, over patterns
};

} // namespace relic
