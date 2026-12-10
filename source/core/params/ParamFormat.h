#pragma once

#include "ParamSpec.h"

namespace relic
{

/** Display formatting and parsing for parameter values.

    Two reasons this lives in core rather than in the GUI or the host adapter:
    every surface that shows a value (host generic UI, our knobs, tooltips, the preset browser,
    automation readouts) must agree, and alt-click type-in needs the exact inverse of whatever the
    formatter produced.

    Nothing here allocates, so a formatter may also be called from a telemetry path.
*/

/** Suffix for a unit, including the leading space where one is wanted (" Hz", " dB", "%", ":1"). */
[[nodiscard]] const char* unitSuffix (ParamUnit unit) noexcept;

/** Formats @p plain according to @p spec: the spec's own formatter if it has one, else the default
    for its type and unit.

    @returns characters written, excluding the null terminator. Always null-terminates when
             capacity >= 1.
*/
int formatValue (const ParamSpec& spec, float plain, char* out, int capacity) noexcept;

/** Parses display text to a plain value, using the spec's parser if it has one.

    Accepts a bare number, a number with the unit suffix, and for Choice/Bool the display names
    (case-insensitive). Leading and trailing whitespace is ignored.

    @returns false and leaves @p plainOut untouched if the text cannot be read as a value.
*/
[[nodiscard]] bool parseValue (const ParamSpec& spec, const char* text, float& plainOut) noexcept;

} // namespace relic
