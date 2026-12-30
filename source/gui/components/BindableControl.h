#pragma once

#include "binding/ParamBinding.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <string_view>

namespace relic::gui
{

/** Shown by a control while the user drags or edits it: the value tooltip (handoff, "Controls").
    The editor's root view implements it, so the tooltip can draw over neighbouring panels rather
    than being clipped to the control's own bounds. */
class ValuePopupHost
{
public:
    virtual ~ValuePopupHost() = default;
    virtual void showValue(juce::Component& source, const juce::String& text) = 0;
    virtual void hideValue(juce::Component& source) = 0;
};

/** What the knobs ask of the mod matrix: how far a parameter is modulated (their ring) and the
    "Modulate with" menu (brief §6.3). The editor's root view implements it over the matrix
    model, so a control never depends on the matrix itself. */
class ModulationHost
{
public:
    virtual ~ModulationHost() = default;

    /** Sum of the amounts of the working routes into @p parameterId, each -1..1. */
    [[nodiscard]] virtual float modulationDepth(std::string_view parameterId) const = 0;

    /** Opens the "Modulate with" menu for @p parameterId under @p source. */
    virtual void showModulationMenu(juce::Component& source, std::string_view parameterId) = 0;
};

/** Base of every control that edits a parameter: knobs, switches, LEDs, dropdowns.

    Owns the control's ParamBinding and applies the one rule every control shares: with no
    parameter behind it, a control is disabled, faded, and announces itself to screen readers as
    unavailable. It is never left interactive while doing nothing.
*/
class BindableControl : public juce::Component
{
public:
    explicit BindableControl(const ControlDef& definition);

    [[nodiscard]] ParamBinding& binding() noexcept { return paramBinding; }

    [[nodiscard]] const ParamBinding& binding() const noexcept { return paramBinding; }

    /** Binds to the parameter named in the definition, or marks the control unavailable.
        @param dimWhenUnbound  false only in design-comparison renders (tools/GuiSnapshotTool.cpp)
    */
    void connect(ParameterAccess* access, bool dimWhenUnbound = true);

    /** Called by the editor's poll timer. Returns true if the parameter moved and the control
        redrew. */
    bool pollParameter();

    /** For a control on an FX slot parameter: presents it as that parameter of @p effectId, the
        effect the slot now holds (ParamBinding::presentEffect), and redraws. */
    void presentEffect(std::string_view effectId);

    /** Moves the control to another parameter (ParamBinding::retarget), and redraws. */
    void retarget(std::string_view paramId);

    /** True for a control that edits view state (a display mode, a tab) rather than a parameter.
        Such a control is always enabled and never listed as missing a parameter. */
    [[nodiscard]] bool isViewState() const noexcept { return viewState; }

protected:
    /** Redraw for a new value. Controls with child widgets override this to update them. */
    virtual void valueChanged() { repaint(); }

    /** Called once by connect() when the control has found its parameter, before the first
        valueChanged(). A control whose drawing describes the parameter (a knob's scale labels)
        takes it from binding().spec() here, so it shows the parameter's range, not the design's. */
    virtual void parameterBound() {}

private:
    /** What connect() does after binding, again: labels, title and value follow the new spec. */
    void refreshPresentation();

protected:
    /** For view-state controls: call from the constructor. */
    void markAsViewState() noexcept { viewState = true; }

    /** Show / hide the dragging tooltip through the nearest ValuePopupHost. */
    void showValuePopup();
    void hideValuePopup();

private:
    ParamBinding paramBinding;
    bool viewState = false;
};

} // namespace relic::gui
