#pragma once

#include "core/params/ParamSpec.h"

#include <string_view>

namespace relic::gui
{

/** One parameter, as the GUI is allowed to see it.

    The GUI reads and writes parameters and nothing else (handoff, "Architecture notes"); this is
    the whole of that surface. It deliberately says nothing about the processor, the host or JUCE's
    parameter classes, so the GUI kit builds and tests without the plugin. The plugin implements it
    over HostParameter, which turns the gesture calls into the host's begin/end-change-gesture
    notifications and the value write into an automation-recordable change.
*/
class ParameterHandle
{
public:
    virtual ~ParameterHandle() = default;

    [[nodiscard]] virtual const ParamSpec& spec() const noexcept = 0;

    /** Current value, normalised 0..1. Lock-free; safe to poll from the message thread. */
    [[nodiscard]] virtual float normalised() const noexcept = 0;

    /** A user edit is a gesture: begin, any number of writes, end. Hosts record automation per
        gesture, so a drag must not arrive as a stream of unrelated changes. */
    virtual void beginGesture() = 0;
    virtual void setNormalised(float value) = 0;
    virtual void endGesture() = 0;
};

/** Looks parameters up by their stable ID (docs/ARCHITECTURE.md §4.1). */
class ParameterAccess
{
public:
    virtual ~ParameterAccess() = default;

    /** Null if no parameter has this ID. Pointers stay valid for the lifetime of this object. */
    [[nodiscard]] virtual ParameterHandle* find(std::string_view id) noexcept = 0;
};

} // namespace relic::gui
