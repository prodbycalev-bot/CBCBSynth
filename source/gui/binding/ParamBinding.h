#pragma once

#include "ParameterAccess.h"

#include <juce_core/juce_core.h>

#include <optional>
#include <string_view>

namespace relic::gui
{

/** What a control is, independent of whether a parameter exists for it yet.

    `key` names the control itself and is unique across the editor. `paramId` is the parameter it
    binds to; it is empty where the mockup has a control the project has no parameter for yet
    (handoff: "list it for review rather than adding one silently"). Every such control is listed
    in docs/GUI_PARAMETER_REVIEW.md under its key.

    `designValue` is the normalised position the control is drawn at while it has no parameter, so
    the panel keeps the reference's arrangement. It is never reported as a value.
*/
struct ControlDef
{
    std::string_view key;
    std::string_view caption;
    std::string_view paramId;
    float designValue = 0.5f;
    int designSteps = 0; ///< 0 = continuous; otherwise the number of positions

    /** For a control bound to an FX slot's generic parameter (`fx.slot<N>.pNN`, ADR-007): the
        effect and the parameter of it that the control shows. The binding then formats, steps and
        lists choices as that effect parameter does, not as a 0 to 100 % slot parameter. */
    // The explicit {} is what lets the catalogue's positional initializers leave these out without
    // -Wmissing-field-initializers (GCC and clang skip members that have a default initializer).
    std::string_view effectId{};    // NOLINT(readability-redundant-member-init): see above
    std::string_view effectParam{}; // NOLINT(readability-redundant-member-init): see above

    /** The control shows the parameter upside down: an FX slot's "on" LED over its bypass. */
    bool inverted = false;
};

/** Connects one control to one parameter, or records that there is none.

    Owned by the control. All calls are message-thread only. The control writes through begin(),
    set() and end(); the editor's timer calls poll() so host automation and preset changes reach
    the control without any listener crossing from the audio thread.
*/
class ParamBinding
{
public:
    explicit ParamBinding(const ControlDef& definition) noexcept;

    /** Looks the parameter up. Safe to call again with another access (or null to unbind). */
    void connect(ParameterAccess* access) noexcept;

    [[nodiscard]] bool isBound() const noexcept { return handle != nullptr; }

    /** For a control on an FX slot's generic parameter: presents it as parameter N of
        @p effectId, the effect the slot now holds (an empty or unknown id presents the plain 0 to
        100 % slot parameter). The slot's Nth parameter is always its effect's Nth (ADR-007), so
        only the presentation changes, never the parameter. Message thread only. */
    void presentEffect(std::string_view effectId) noexcept;

    /** Binds the control to another parameter of the same access, keeping the presented effect:
        the delay's TIME knob moves between the slot's Time and Sync. @p paramId must outlive the
        binding (a catalogue constant). */
    void retarget(std::string_view paramId) noexcept;

    /** The zero-based index of an `fx.slot<N>.pNN` parameter, or -1 for any other id. */
    [[nodiscard]] static int slotParamIndex(std::string_view paramId) noexcept;

    [[nodiscard]] const ControlDef& definition() const noexcept { return def; }

    [[nodiscard]] const ParamSpec* spec() const noexcept;

    /** Normalised value: the parameter's when bound, the design position otherwise. */
    [[nodiscard]] float value() const noexcept;
    [[nodiscard]] float defaultValue() const noexcept;

    /** 0 for continuous; otherwise the number of discrete positions (2 for a switch). */
    [[nodiscard]] int numSteps() const noexcept;

    /** For a stepped control: the position index of the current value. */
    [[nodiscard]] int stepIndex() const noexcept;
    [[nodiscard]] float valueForStep(int index) const noexcept;

    /** Gesture-wrapped writes. Ignored when unbound, which a disabled control never reaches. */
    void begin();
    void set(float normalised);
    void end();

    [[nodiscard]] bool inGesture() const noexcept { return gestureOpen; }

    /** Convenience: one complete gesture setting one value (double-click reset, a click). */
    void setAsGesture(float normalised);

    /** Display text for a normalised value, using the parameter's formatter. Unbound: an em dash,
        because there is no value to show. */
    [[nodiscard]] juce::String text(float normalised) const;

    [[nodiscard]] juce::String text() const { return text(value()); }

    /** Parses typed text with the parameter's parser. Empty if unbound or unparseable. */
    [[nodiscard]] std::optional<float> parse(const juce::String& typed) const;

    /** The name a screen reader announces: the parameter's name when bound, else the caption. */
    [[nodiscard]] juce::String name() const;

    /** Display names of a Choice parameter, in step order. Empty otherwise. */
    [[nodiscard]] juce::StringArray choiceNames() const;

    /** True if the value moved since the last poll. Cheap: one atomic load. */
    [[nodiscard]] bool poll() noexcept;

private:
    [[nodiscard]] float snap(float normalised) const noexcept;

    /** Derives the effect parameter's spec, when the control has one. */
    void updateDisplay() noexcept;

    /** The spec the control presents: the effect parameter's, when it has one, else the host
        parameter's. Only valid while bound. */
    [[nodiscard]] const ParamSpec& presented() const noexcept { return display ? *display : handle->spec(); }

    /** Normalised from the parameter's point of view to the control's, and back: the same mapping
        both ways, an identity unless the definition is inverted. */
    [[nodiscard]] float toControl(float normalised) const noexcept
    {
        return def.inverted ? 1.0f - normalised : normalised;
    }

    ControlDef def;
    ParameterAccess* parameters = nullptr;
    ParameterHandle* handle = nullptr;
    std::optional<ParamSpec> display;
    float lastPolled = -1.0f;
    bool gestureOpen = false;
};

} // namespace relic::gui
