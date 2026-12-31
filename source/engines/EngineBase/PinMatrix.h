#pragma once

#include <juce_core/juce_core.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>

namespace relic
{

/** A patch-pin matrix: sources down the side, destinations across the top, and at each crossing a
    pin with a level, as on a modular synthesizer's pin board (ADR-033).

    Shared by every engine that patches this way (Matrix VC first). It is engine state, not host
    parameters: hundreds of pins are structural, not something to automate.

    Threads: the editor writes pins on the message thread while the audio thread reads them, so each
    pin is an atomic float and nothing is ever rebuilt. version() counts changes, so the audio
    thread re-reads the matrix only when it moved. A pin's level is -1..1; 0 is no pin.
*/
class PinMatrix
{
public:
    static constexpr int kMaxRows = 16;
    static constexpr int kMaxColumns = 16;
    static constexpr std::size_t kMaxCells = std::size_t{ kMaxRows } * std::size_t{ kMaxColumns };

    /** @p rowNames and @p columnNames name the sources and destinations, in static storage. */
    PinMatrix(std::span<const std::string_view> rowNames,
              std::span<const std::string_view> columnNames) noexcept
        : rowLabels(rowNames.first(std::min<std::size_t>(rowNames.size(), kMaxRows)))
        , columnLabels(columnNames.first(std::min<std::size_t>(columnNames.size(), kMaxColumns)))
    {
        clear();
    }

    PinMatrix(const PinMatrix&) = delete;
    PinMatrix& operator=(const PinMatrix&) = delete;
    PinMatrix(PinMatrix&&) = delete;
    PinMatrix& operator=(PinMatrix&&) = delete;
    ~PinMatrix() = default;

    [[nodiscard]] int rows() const noexcept { return static_cast<int>(rowLabels.size()); }

    [[nodiscard]] int columns() const noexcept { return static_cast<int>(columnLabels.size()); }

    [[nodiscard]] std::string_view rowName(int row) const noexcept
    {
        return inRange(row, 0) ? rowLabels[static_cast<std::size_t>(row)] : std::string_view{};
    }

    [[nodiscard]] std::string_view columnName(int column) const noexcept
    {
        return inRange(0, column) ? columnLabels[static_cast<std::size_t>(column)] : std::string_view{};
    }

    /** The pin's level, or 0 outside the matrix. RT-safe. */
    [[nodiscard]] float pin(int row, int column) const noexcept
    {
        return inRange(row, column) ? cell(row, column).load(std::memory_order_relaxed) : 0.0f;
    }

    /** Sets a pin, clamped to -1..1; ignored outside the matrix. Any thread. */
    void setPin(int row, int column, float level) noexcept
    {
        if (!inRange(row, column))
            return;

        const auto clamped = std::isfinite(level) ? std::clamp(level, -1.0f, 1.0f) : 0.0f;
        cell(row, column).store(clamped, std::memory_order_relaxed);
        changes.fetch_add(1, std::memory_order_release);
    }

    void clear() noexcept
    {
        for (auto& gain : gains)
            gain.store(0.0f, std::memory_order_relaxed);
        changes.fetch_add(1, std::memory_order_release);
    }

    /** Changes since construction; compare with a remembered value to see whether pins moved. */
    [[nodiscard]] std::uint32_t version() const noexcept { return changes.load(std::memory_order_acquire); }

    /** The pins in place, as `[[row, column, level], ...]` in row-then-column order. */
    [[nodiscard]] juce::var toVar() const
    {
        juce::Array<juce::var> pins;

        for (int r = 0; r < rows(); ++r)
            for (int c = 0; c < columns(); ++c)
                if (const auto level = pin(r, c); level > 0.0f || level < 0.0f)
                    pins.add(juce::Array<juce::var>{ r, c, static_cast<double>(level) });

        return pins;
    }

    /** Replaces every pin from toVar()'s form. Checks the whole input first: anything malformed or
        outside the matrix leaves the pins as they were and returns false. */
    bool fromVar(const juce::var& state)
    {
        const auto* list = state.getArray();

        if (list == nullptr)
            return false;

        std::array<float, kMaxCells> next{};

        for (const auto& entry : *list)
        {
            const auto* triple = entry.getArray();

            if (triple == nullptr || triple->size() != 3)
                return false;

            // Numbers only: a var converts a string to 0, which would read as "no pin".
            const auto& r = (*triple)[0];
            const auto& c = (*triple)[1];
            const auto& l = (*triple)[2];

            if (!isWholeNumber(r) || !isWholeNumber(c) || !isNumber(l))
                return false;

            const auto row = static_cast<int>(r);
            const auto column = static_cast<int>(c);
            const auto level = static_cast<double>(l);

            if (!inRange(row, column) || !std::isfinite(level))
                return false;

            next[index(row, column)] = std::clamp(static_cast<float>(level), -1.0f, 1.0f);
        }

        for (std::size_t i = 0; i < next.size(); ++i)
            gains[i].store(next[i], std::memory_order_relaxed);

        changes.fetch_add(1, std::memory_order_release);
        return true;
    }

private:
    [[nodiscard]] static bool isNumber(const juce::var& v) noexcept
    {
        return v.isInt() || v.isInt64() || v.isDouble();
    }

    [[nodiscard]] static bool isWholeNumber(const juce::var& v) noexcept
    {
        if (v.isInt() || v.isInt64())
            return true;

        const auto d = static_cast<double>(v);
        // floor (d) <= d always; it is a whole number when floor is not below it.
        return v.isDouble() && std::isfinite(d) && !(std::floor(d) < d) &&
               std::abs(d) <= kMaxRows * kMaxColumns;
    }

    [[nodiscard]] bool inRange(int row, int column) const noexcept
    {
        return row >= 0 && row < rows() && column >= 0 && column < columns();
    }

    [[nodiscard]] static std::size_t index(int row, int column) noexcept
    {
        return static_cast<std::size_t>(row) * kMaxColumns + static_cast<std::size_t>(column);
    }

    [[nodiscard]] std::atomic<float>& cell(int row, int column) noexcept { return gains[index(row, column)]; }

    [[nodiscard]] const std::atomic<float>& cell(int row, int column) const noexcept
    {
        return gains[index(row, column)];
    }

    std::span<const std::string_view> rowLabels;
    std::span<const std::string_view> columnLabels;
    std::array<std::atomic<float>, kMaxCells> gains{};
    std::atomic<std::uint32_t> changes{ 0 };
};

} // namespace relic
