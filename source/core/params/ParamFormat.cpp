#include "ParamFormat.h"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace relic
{

namespace
{

/** snprintf wrapper that clamps the return value: snprintf reports what it *would* have written,
    which is not what callers of formatValue expect.
*/
int writeFormatted(char* out, int capacity, const char* format, double value) noexcept
{
    if (out == nullptr || capacity <= 0)
        return 0;

    const auto written = std::snprintf(out, static_cast<std::size_t>(capacity), format, value);

    if (written < 0)
    {
        out[0] = '\0';
        return 0;
    }

    return written < capacity ? written : capacity - 1;
}

int writeString(char* out, int capacity, std::string_view text) noexcept
{
    if (out == nullptr || capacity <= 0)
        return 0;

    const auto count =
        static_cast<int>(text.size()) < capacity - 1 ? static_cast<int>(text.size()) : capacity - 1;

    for (int i = 0; i < count; ++i)
        out[i] = text[static_cast<std::size_t>(i)];

    out[count] = '\0';
    return count;
}

/** Decimal places that keep short values readable without letting long ones overflow a narrow
    readout: 2 dp below 10, 1 dp below 100, none above.
*/
int decimalsForMagnitude(float magnitude) noexcept
{
    if (magnitude < 10.0f)
        return 2;

    if (magnitude < 100.0f)
        return 1;

    return 0;
}

/** The value to hand to printf for a readout with `decimals` places: unchanged, unless it rounds to
    zero at that precision, in which case +0.

    printf keeps the sign of a negative value that rounds to zero, so -1.43e-6 prints as "-0.0".
    Such values are not rare: a default of 0 stored normalised comes back a few ULPs either side of
    zero, and which side depends on whether the compiler fused the conversion into an FMA, which
    Apple arm64 does and x86-64 baseline does not.
*/
double displayValue(float value, int decimals) noexcept
{
    static constexpr std::array<double, 4> kScale{ 1.0, 10.0, 100.0, 1000.0 };

    if (!std::isfinite(value) || decimals < 0 || decimals >= static_cast<int>(kScale.size()))
        return static_cast<double>(value);

    const auto scaled = std::fabs(static_cast<double>(value)) * kScale[static_cast<std::size_t>(decimals)];
    return std::llround(scaled) == 0LL ? 0.0 : static_cast<double>(value);
}

/** Writes "<number><suffix>" with the given precision.

    Uses snprintf's "%.*f" rather than assembling a format string, so there is no scratch buffer and
    no thread-local storage involved.
*/
int writeNumberWithSuffix(char* out, int capacity, float value, int decimals, const char* suffix) noexcept
{
    if (out == nullptr || capacity <= 0)
        return 0;

    const auto written = std::snprintf(out,
                                       static_cast<std::size_t>(capacity),
                                       "%.*f%s",
                                       decimals,
                                       displayValue(value, decimals),
                                       suffix != nullptr ? suffix : "");

    if (written < 0)
    {
        out[0] = '\0';
        return 0;
    }

    return written < capacity ? written : capacity - 1;
}

/** Writes a plain value with magnitude-chosen precision and the unit's suffix. */
int writeAuto(char* out, int capacity, float value, const char* suffix) noexcept
{
    return writeNumberWithSuffix(out, capacity, value, decimalsForMagnitude(std::fabs(value)), suffix);
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;

    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);

        if (std::tolower(ca) != std::tolower(cb))
            return false;
    }

    return true;
}

std::string_view trimmed(const char* text) noexcept
{
    if (text == nullptr)
        return {};

    std::string_view view{ text };

    while (!view.empty() && std::isspace(static_cast<unsigned char>(view.front())) != 0)
        view.remove_prefix(1);

    while (!view.empty() && std::isspace(static_cast<unsigned char>(view.back())) != 0)
        view.remove_suffix(1);

    return view;
}

} // namespace

const char* unitSuffix(ParamUnit unit) noexcept
{
    switch (unit)
    {
    case ParamUnit::None: return "";
    case ParamUnit::Hertz: return " Hz";
    case ParamUnit::Semitones: return " st";
    case ParamUnit::Cents: return " ct";
    case ParamUnit::Seconds: return " s";
    case ParamUnit::Milliseconds: return " ms";
    case ParamUnit::Decibels: return " dB";
    case ParamUnit::Percent: return " %";
    case ParamUnit::Ratio: return ":1";
    case ParamUnit::Beats: return " beats";
    }

    return "";
}

int formatValue(const ParamSpec& spec, float plain, char* out, int capacity) noexcept
{
    if (out == nullptr || capacity <= 0)
        return 0;

    if (spec.format != nullptr)
        return spec.format(plain, out, capacity);

    switch (spec.type)
    {
    case ParamType::Bool: return writeString(out, capacity, plain >= 0.5f ? "On" : "Off");

    case ParamType::Choice:
    {
        const auto index = static_cast<std::size_t>(std::lround(plain));

        if (index < spec.choices.size())
            return writeString(out, capacity, spec.choices[index]);

        // Out-of-range choice: show the number rather than silently printing the wrong name.
        return writeFormatted(out, capacity, "%.0f", displayValue(plain, 0));
    }

    case ParamType::Int: return writeNumberWithSuffix(out, capacity, plain, 0, unitSuffix(spec.unit));

    case ParamType::Float: break;
    }

    switch (spec.unit)
    {
    case ParamUnit::Hertz:
        // Above 1 kHz, show kHz: "12.4 kHz" reads better than "12400 Hz" in a narrow readout.
        if (std::fabs(plain) >= 1000.0f)
            return writeNumberWithSuffix(out, capacity, plain / 1000.0f, 2, " kHz");

        return writeAuto(out, capacity, plain, " Hz");

    case ParamUnit::Milliseconds:
        if (std::fabs(plain) >= 1000.0f)
            return writeNumberWithSuffix(out, capacity, plain / 1000.0f, 2, " s");

        return writeAuto(out, capacity, plain, " ms");

    case ParamUnit::Decibels:
        // At or below the bottom of the range a gain control is off, and "-60.0 dB" invites the
        // question of whether it is really silent.
        if (plain <= spec.range.minValue)
            return writeString(out, capacity, "-inf dB");

        return writeFormatted(out, capacity, "%+.1f dB", displayValue(plain, 1));

    case ParamUnit::Percent: return writeFormatted(out, capacity, "%.1f %%", displayValue(plain, 1));

    case ParamUnit::Cents: return writeFormatted(out, capacity, "%+.0f ct", displayValue(plain, 0));

    case ParamUnit::Semitones: return writeFormatted(out, capacity, "%+.2f st", displayValue(plain, 2));

    case ParamUnit::Seconds:
    case ParamUnit::Ratio:
    case ParamUnit::Beats:
    case ParamUnit::None: break;
    }

    return writeAuto(out, capacity, plain, unitSuffix(spec.unit));
}

bool parseValue(const ParamSpec& spec, const char* text, float& plainOut) noexcept
{
    if (spec.parse != nullptr)
        return spec.parse(text, plainOut);

    const auto view = trimmed(text);

    if (view.empty())
        return false;

    if (spec.type == ParamType::Bool)
    {
        if (equalsIgnoreCase(view, "on") || equalsIgnoreCase(view, "true") || equalsIgnoreCase(view, "yes"))
        {
            plainOut = 1.0f;
            return true;
        }

        if (equalsIgnoreCase(view, "off") || equalsIgnoreCase(view, "false") || equalsIgnoreCase(view, "no"))
        {
            plainOut = 0.0f;
            return true;
        }
        // Fall through: "1" and "0" are handled by the numeric path below.
    }

    if (spec.type == ParamType::Choice)
    {
        for (std::size_t i = 0; i < spec.choices.size(); ++i)
        {
            if (equalsIgnoreCase(view, spec.choices[i]))
            {
                plainOut = static_cast<float>(i);
                return true;
            }
        }
        // Fall through so that typing the index also works.
    }

    // strtod stops at the first character it cannot use, which is what lets "440 Hz", "-6dB" and
    // "12.4 kHz" all parse. A local copy is needed because the view is not null-terminated at the
    // trimmed end.
    char buffer[64]{};
    const auto length = view.size() < sizeof(buffer) - 1 ? view.size() : sizeof(buffer) - 1;
    std::memcpy(buffer, view.data(), length);
    buffer[length] = '\0';

    char* end = nullptr;
    const auto parsed = std::strtod(buffer, &end);

    if (end == buffer)
        return false; // no digits at all

    auto value = static_cast<float>(parsed);

    // Honour a unit the user typed that differs from the display unit by a factor of 1000.
    const std::string_view remainder = trimmed(end);

    // Both cases are the same multiplication; only the character that signals it differs
    // (kHz for a frequency, seconds for a time). Written as one condition so the shared action
    // is stated once.
    if (!remainder.empty())
    {
        const auto prefix = remainder.front();
        const auto isKilohertz = spec.unit == ParamUnit::Hertz && (prefix == 'k' || prefix == 'K');
        const auto isSeconds = spec.unit == ParamUnit::Milliseconds && (prefix == 's' || prefix == 'S');

        if (isKilohertz || isSeconds)
            value *= 1000.0f;
    }

    plainOut = spec.range.snap(value);
    return true;
}

} // namespace relic
