#include "ParamBinding.h"

#include "core/fx/EffectFactory.h"
#include "core/params/ParamFormat.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace relic::gui
{

namespace
{
/** Long enough for any formatted value; ParamFormat never writes more than its capacity. */
constexpr int kTextCapacity = 64;

/** Changes smaller than this are float noise, not movement worth repainting for. */
constexpr float kPollEpsilon = 1.0e-6f;
} // namespace

ParamBinding::ParamBinding(const ControlDef& definition) noexcept
    : def(definition)
{
}

void ParamBinding::connect(ParameterAccess* access) noexcept
{
    jassert(!gestureOpen); // rebinding mid-drag would strand the host's gesture

    parameters = access;
    handle = (access != nullptr && !def.paramId.empty()) ? access->find(def.paramId) : nullptr;

    // A control that names a parameter which does not exist is a programming error: the ID is
    // wrong or the parameter was never registered. Controls with no parameter yet have an empty
    // ID and never get here.
    jassert(def.paramId.empty() || access == nullptr || handle != nullptr);

    updateDisplay();
}

void ParamBinding::presentEffect(std::string_view effectId) noexcept
{
    registerAllEffects();
    const auto* effect = effectId.empty() ? nullptr : EffectFactory::find(effectId);

    // The definition keeps views of the descriptor's own strings, which live as long as the
    // program, never of the caller's.
    def.effectId = effect != nullptr ? effect->id : std::string_view{};
    def.effectParam = {};
    updateDisplay();
}

void ParamBinding::retarget(std::string_view paramId) noexcept
{
    if (paramId == def.paramId)
        return;

    def.paramId = paramId;
    const auto effectId = def.effectId;
    def.effectParam = {};
    connect(parameters);
    presentEffect(effectId);
}

int ParamBinding::slotParamIndex(std::string_view paramId) noexcept
{
    // fx.slot<N>.pNN: the generic parameters are numbered from 1 in two digits (ADR-007).
    constexpr std::string_view kMarker = ".p";
    const auto at = paramId.rfind(kMarker);

    if (!paramId.starts_with("fx.slot") || at == std::string_view::npos || paramId.size() != at + 4)
        return -1;

    const auto tens = paramId[at + 2] - '0';
    const auto units = paramId[at + 3] - '0';

    if (tens < 0 || tens > 9 || units < 0 || units > 9)
        return -1;

    return tens * 10 + units - 1;
}

void ParamBinding::updateDisplay() noexcept
{
    // An FX slot parameter presents as the effect parameter it carries: the slot's Nth generic
    // parameter is its effect's Nth parameter. The host parameter is linear 0 to 100 %, so its
    // normalised value is the effect parameter's normalised value, and the effect's own range,
    // type, unit and choices apply to it unchanged.
    display.reset();
    const auto index = slotParamIndex(def.paramId);

    if (handle != nullptr && !def.effectId.empty() && index >= 0)
    {
        registerAllEffects();

        if (const auto* effect = EffectFactory::find(def.effectId);
            effect != nullptr && static_cast<std::size_t>(index) < effect->params.size())
        {
            const auto& p = effect->params[static_cast<std::size_t>(index)];

            // The catalogue names the parameter it expects of the slot's default effect, as a check
            // that the two still line up.
            jassert(def.effectParam.empty() || def.effectParam == p.name);
            def.effectParam = p.name;

            auto spec = handle->spec();
            spec.name = p.name;
            spec.range = p.range;
            spec.defaultPlain = p.defaultPlain;
            spec.type = p.type;
            spec.unit = p.unit;
            spec.choices = p.choices;
            spec.format = nullptr;
            spec.parse = nullptr;
            display = spec;
        }
    }

    lastPolled = -1.0f;
}

const ParamSpec* ParamBinding::spec() const noexcept
{
    return handle != nullptr ? &handle->spec() : nullptr;
}

float ParamBinding::value() const noexcept
{
    return handle != nullptr ? toControl(handle->normalised()) : def.designValue;
}

float ParamBinding::defaultValue() const noexcept
{
    return handle != nullptr ? toControl(presented().defaultNormalised()) : def.designValue;
}

int ParamBinding::numSteps() const noexcept
{
    if (handle == nullptr)
        return def.designSteps;

    const auto& s = presented();

    if (s.type == ParamType::Bool)
        return 2;

    if (s.type == ParamType::Float)
        return 0;

    return s.range.numSteps();
}

int ParamBinding::stepIndex() const noexcept
{
    const auto steps = numSteps();

    if (steps < 2)
        return 0;

    return std::clamp(static_cast<int>(std::lround(value() * static_cast<float>(steps - 1))), 0, steps - 1);
}

float ParamBinding::valueForStep(int index) const noexcept
{
    const auto steps = numSteps();

    if (steps < 2)
        return 0.0f;

    return static_cast<float>(std::clamp(index, 0, steps - 1)) / static_cast<float>(steps - 1);
}

float ParamBinding::snap(float normalised) const noexcept
{
    normalised = std::clamp(normalised, 0.0f, 1.0f);

    if (handle == nullptr)
        return normalised;

    // Snap in the plain domain, where the interval is defined, so a stepped parameter can only
    // ever be written one of its real values.
    const auto& range = presented().range;
    return range.toNormalised(range.snap(range.fromNormalised(normalised)));
}

void ParamBinding::begin()
{
    if (handle == nullptr || gestureOpen)
        return;

    gestureOpen = true;
    handle->beginGesture();
}

void ParamBinding::set(float normalised)
{
    if (handle == nullptr)
        return;

    jassert(gestureOpen); // every write belongs to a gesture

    const auto snapped = toControl(snap(normalised));

    // Moving the mouse inside one step of a stepped parameter must not spam the host with writes
    // of the value it already has.
    if (std::fabs(snapped - handle->normalised()) > kPollEpsilon)
        handle->setNormalised(snapped);
}

void ParamBinding::end()
{
    if (handle == nullptr || !gestureOpen)
        return;

    gestureOpen = false;
    handle->endGesture();
}

void ParamBinding::setAsGesture(float normalised)
{
    begin();
    set(normalised);
    end();
}

juce::String ParamBinding::text(float normalised) const
{
    if (handle == nullptr)
        return juce::String::fromUTF8("\xe2\x80\x94"); // em dash: no parameter, no value

    const auto& s = presented();
    std::array<char, kTextCapacity> buffer{};
    // The text describes the parameter, so an inverted control's value is turned back first.
    formatValue(s,
                s.range.fromNormalised(toControl(std::clamp(normalised, 0.0f, 1.0f))),
                buffer.data(),
                kTextCapacity);
    return juce::String::fromUTF8(buffer.data());
}

std::optional<float> ParamBinding::parse(const juce::String& typed) const
{
    if (handle == nullptr)
        return std::nullopt;

    const auto& s = presented();
    float plain = 0.0f;

    if (!parseValue(s, typed.toRawUTF8(), plain))
        return std::nullopt;

    return toControl(s.range.toNormalised(s.range.snap(plain)));
}

juce::String ParamBinding::name() const
{
    const auto text = handle != nullptr ? presented().name : def.caption;
    return juce::String::fromUTF8(text.data(), static_cast<int>(text.size()));
}

juce::StringArray ParamBinding::choiceNames() const
{
    juce::StringArray names;

    if (handle == nullptr)
        return names;

    for (const auto choice : presented().choices)
        names.add(juce::String::fromUTF8(choice.data(), static_cast<int>(choice.size())));

    return names;
}

bool ParamBinding::poll() noexcept
{
    const auto current = value();

    if (std::fabs(current - lastPolled) <= kPollEpsilon)
        return false;

    lastPolled = current;
    return true;
}

} // namespace relic::gui
