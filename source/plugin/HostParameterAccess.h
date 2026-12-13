#pragma once

#include "HostParameter.h"
#include "binding/ParameterAccess.h"
#include "core/params/ParameterRegistry.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <memory>
#include <vector>

namespace relic
{

/** The editor's view of the parameters, through the host.

    Every write goes through HostParameter, so a knob drag reaches the host as a proper
    begin / setValueNotifyingHost / end gesture and is recorded as automation; reads are the same
    lock-free atomic the audio thread reads. This is the plugin half of the boundary in ADR-018: the
    GUI kit sees only gui::ParameterAccess, never the processor or JUCE's parameter classes.

    Parameters are looked up by stable ID through the registry, and the registry index is the
    host-parameter index because RelicProcessor::buildParameters adds them in registry order.
*/
class HostParameterAccess final : public gui::ParameterAccess
{
public:
    HostParameterAccess(const ParameterRegistry& registryToUse, juce::AudioProcessor& processor)
        : registry(registryToUse)
    {
        const auto& hosted = processor.getParameters();
        handles.reserve(static_cast<std::size_t>(registry.size()));

        for (int i = 0; i < registry.size(); ++i)
        {
            auto* parameter = i < hosted.size() ? dynamic_cast<HostParameter*>(hosted[i]) : nullptr;

            // A mismatch means buildParameters and the registry disagree about the layout, which
            // would also break every host project. Fail loudly in development; in a release
            // build the control is simply left unbound rather than writing the wrong parameter.
            jassert(parameter != nullptr && &parameter->spec() == &registry.spec(i));
            handles.push_back(parameter != nullptr ? std::make_unique<Handle>(*parameter) : nullptr);
        }
    }

    [[nodiscard]] gui::ParameterHandle* find(std::string_view id) noexcept override
    {
        const auto index = registry.indexOf(id);
        return index >= 0 ? handles[static_cast<std::size_t>(index)].get() : nullptr;
    }

private:
    struct Handle final : gui::ParameterHandle
    {
        explicit Handle(HostParameter& p)
            : parameter(p)
        {
        }

        [[nodiscard]] const ParamSpec& spec() const noexcept override { return parameter.spec(); }

        [[nodiscard]] float normalised() const noexcept override { return parameter.getValue(); }

        void beginGesture() override { parameter.beginChangeGesture(); }

        void setNormalised(float value) override { parameter.setValueNotifyingHost(value); }

        void endGesture() override { parameter.endChangeGesture(); }

        HostParameter& parameter;
    };

    const ParameterRegistry& registry;
    std::vector<std::unique_ptr<Handle>> handles;
};

} // namespace relic
