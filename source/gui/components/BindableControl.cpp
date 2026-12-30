#include "BindableControl.h"

#include "theme/Tokens.h"

namespace relic::gui
{

BindableControl::BindableControl(const ControlDef& definition)
    : paramBinding(definition)
{
    setComponentID(juce::String::fromUTF8(definition.key.data(), static_cast<int>(definition.key.size())));
    setTitle(paramBinding.name());
    setWantsKeyboardFocus(true);
}

void BindableControl::connect(ParameterAccess* access, bool dimWhenUnbound)
{
    if (viewState)
    {
        jassert(paramBinding.definition().paramId.empty()); // view state is never a parameter
        valueChanged();
        return;
    }

    paramBinding.connect(access);

    const auto bound = paramBinding.isBound();

    if (bound)
        parameterBound();

    setEnabled(bound);
    setWantsKeyboardFocus(bound);
    setAlpha(bound || !dimWhenUnbound ? 1.0f : tokens::alpha::kUnbound);
    setTitle(paramBinding.name());
    setDescription(bound ? juce::String{}
                         : juce::String{ "Not available yet: no parameter is assigned to this control." });

    valueChanged();
}

void BindableControl::presentEffect(std::string_view effectId)
{
    paramBinding.presentEffect(effectId);
    refreshPresentation();
}

void BindableControl::retarget(std::string_view paramId)
{
    paramBinding.retarget(paramId);
    refreshPresentation();
}

void BindableControl::refreshPresentation()
{
    if (paramBinding.isBound())
        parameterBound();

    setTitle(paramBinding.name());
    valueChanged();
    (void)paramBinding.poll(); // the value now shown is the polled one

    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);
}

bool BindableControl::pollParameter()
{
    if (!paramBinding.poll())
        return false;

    valueChanged();

    if (auto* handler = getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::valueChanged);

    return true;
}

void BindableControl::showValuePopup()
{
    if (auto* host = findParentComponentOfClass<ValuePopupHost>())
        host->showValue(*this, paramBinding.name() + ": " + paramBinding.text());
}

void BindableControl::hideValuePopup()
{
    if (auto* host = findParentComponentOfClass<ValuePopupHost>())
        host->hideValue(*this);
}

} // namespace relic::gui
