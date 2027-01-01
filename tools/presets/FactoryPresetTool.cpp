// relic_factory_presets: writes the factory bank's preset files.
//
// The bank is authored here, in real units (Hz, seconds, percent, an effect's own parameter names),
// and written through the same serializer and in the same layout as RelicProcessor::presetDocument,
// so every file is already in the form a load-and-save gives back. PresetFactoryTests checks that,
// patch by patch, against the processor itself.
//
// Run it to change a bank, and commit the files it writes:
//   ./build/dev-debug/tools/relic_factory_presets resources/presets/factory
//
// Names, tags and descriptions are codenames and plain words only (ADR-001): no manufacturer,
// model or product names, nothing that ships naming the hardware an engine is modelled on.

#include "Dream80Bank.h"
#include "MatrixVCBank.h"
#include "SixteenStepsBank.h"

#include "core/fx/EffectFactory.h"
#include "core/fx/FxParams.h"
#include "core/modulation/ModParams.h"
#include "core/params/ParameterRegistry.h"
#include "core/presets/StateStore.h"
#include "engines/EngineBase/Engine.h"
#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/HostParameters.h"
#include "engines/EngineBase/PinMatrix.h"

#include <juce_core/juce_core.h>

#include <cstdio>
#include <string>
#include <vector>

using namespace relic;

namespace
{

/** Every engine's bank, in the order they are written. */
std::vector<const factory::Bank*> banks()
{
    return { &factory::dream80Bank(), &factory::mvc::matrixVcBank(), &factory::ss::sixteenStepsBank() };
}

bool fail(const juce::String& message)
{
    (void)std::fprintf(stderr, "relic_factory_presets: %s\n", message.toRawUTF8());
    return false;
}

bool setPlain(ParameterRegistry& registry, std::string_view id, float plain)
{
    const auto index = registry.indexOf(id);
    if (index < 0)
        return fail("no parameter " + juce::String{ std::string{ id } });

    const auto& spec = registry.spec(index);
    if (plain < spec.range.minValue || plain > spec.range.maxValue)
        return fail(juce::String{ std::string{ id } } + " = " + juce::String{ plain } + " is out of range");

    registry.setPlain(index, plain);
    return true;
}

juce::String fxParamId(int slot, int param)
{
    return "fx.slot" + juce::String{ slot + 1 } + ".p" + juce::String{ param + 1 }.paddedLeft('0', 2);
}

/** Builds one patch's document; empty on any error. */
juce::String build(const factory::Patch& patch)
{
    ParameterRegistry registry;
    addHostParameters(registry);
    if (const auto error = registry.finalise(); !error.empty())
    {
        fail("registry: " + juce::String{ error });
        return {};
    }

    for (const auto& [id, value] : patch.values)
        if (!setPlain(registry, id, value))
            return {};

    juce::StringArray fxSlots;
    for (int s = 0; s < kNumFxSlots; ++s)
        fxSlots.add(juce::String{ std::string{ defaultFxSlotType(s) } });

    for (const auto& fx : patch.effects)
    {
        const auto* descriptor = EffectFactory::find(fx.type);
        if (descriptor == nullptr || fx.slot < 0 || fx.slot >= kNumFxSlots)
        {
            fail("bad effect " + juce::String{ std::string{ fx.type } });
            return {};
        }

        fxSlots.set(fx.slot, juce::String{ std::string{ fx.type } });
        const auto slotName = "fx.slot" + juce::String{ fx.slot + 1 };

        if (!setPlain(registry, (slotName + ".bypass").toStdString(), 0.0f) ||
            !setPlain(registry, (slotName + ".mix").toStdString(), fx.mix))
            return {};

        for (const auto& [name, plain] : fx.values)
        {
            int found = -1;
            for (std::size_t p = 0; p < descriptor->params.size(); ++p)
                if (descriptor->params[p].name == name)
                    found = static_cast<int>(p);

            if (found < 0)
            {
                fail(juce::String{ std::string{ fx.type } } + " has no " +
                     juce::String{ std::string{ name } });
                return {};
            }

            // An effect parameter's host value is its normalised position in percent (ADR-027).
            const auto& range = descriptor->params[static_cast<std::size_t>(found)].range;
            if (plain < range.minValue || plain > range.maxValue)
            {
                fail(juce::String{ std::string{ name } } + " out of range");
                return {};
            }

            if (!setPlain(
                    registry, fxParamId(fx.slot, found).toStdString(), 100.0f * range.toNormalised(plain)))
                return {};
        }
    }

    ModRouting routing;
    for (std::size_t r = 0; r < patch.routes.size(); ++r)
    {
        const auto& route = patch.routes[r];
        auto& slot = routing.slots[r];
        slot.source = route.source;
        slot.via = route.via;
        slot.destination = std::string{ route.destination };
        slot.lagMs = route.lagMs;
        slot.polarity = route.polarity;

        if (registry.indexOf(route.destination) < 0)
        {
            fail("no destination " + juce::String{ std::string{ route.destination } });
            return {};
        }

        const auto amountId =
            "mod.slot" + juce::String{ static_cast<int>(r) + 1 }.paddedLeft('0', 2) + ".amount";
        if (!setPlain(registry, amountId.toStdString(), route.amount))
            return {};
    }

    PresetMetadata metadata;
    const auto text = [](std::string_view v) { return juce::String{ std::string{ v } }; };
    metadata.name = text(patch.name);
    metadata.author = factory::kAuthor;
    metadata.engine = text(patch.engine);
    metadata.category = text(patch.category);
    for (const auto& tag : patch.character)
        metadata.character.add(juce::String{ std::string{ tag } });
    for (const auto& tag : patch.genre)
        metadata.genre.add(juce::String{ std::string{ tag } });
    metadata.description = text(patch.description);

    StateSaveOptions options;

    // The engine, and its own state, as RelicProcessor::presetDocument writes them: the engine is
    // named unless it is the first one, and its state is written unless it is the default one.
    const auto engineId = juce::String{ std::string{ patch.engine } };
    const auto& entries = EngineFactory::entries();
    if (entries.empty() || EngineFactory::create(engineId.toStdString()) == nullptr)
    {
        fail("no engine " + engineId);
        return {};
    }

    if (entries.front().describe().id != patch.engine)
        options.activeEngine = engineId;

    {
        auto engine = EngineFactory::create(engineId.toStdString());
        auto* pins = engine->pinMatrix();

        if (pins == nullptr && !patch.pins.empty())
        {
            fail(engineId + " has no pin matrix");
            return {};
        }

        if (pins != nullptr && !patch.pins.empty())
        {
            pins->clear();
            for (const auto& pin : patch.pins)
            {
                if (pin.row < 0 || pin.row >= pins->rows() || pin.column < 0 || pin.column >= pins->columns())
                {
                    fail("pin outside the matrix in " + juce::String{ std::string{ patch.name } });
                    return {};
                }
                pins->setPin(pin.row, pin.column, pin.level);
            }
        }

        auto* pattern = engine->stepPattern();
        if (pattern == nullptr && !patch.steps.empty())
        {
            fail(engineId + " has no step pattern");
            return {};
        }

        // Only the listed cells change: the rest keep the engine's default pattern.
        for (const auto& cell : patch.steps)
        {
            if (pattern == nullptr)
                break;
            if (cell.lane < 0 || cell.lane >= pattern->rows() || cell.step < 0 ||
                cell.step >= pattern->columns() || cell.value < -1.0f || cell.value > 1.0f)
            {
                fail("step outside the pattern in " + juce::String{ std::string{ patch.name } });
                return {};
            }
            pattern->setPin(cell.lane, cell.step, cell.value);
        }

        if (auto state = engine->getState(); !state.isVoid())
            options.engineStates.push_back({ engineId, engine->describe().stateVersion, std::move(state) });
    }

    options.pretty = true;
    options.modRouting = &routing;
    options.metadata = &metadata;
    options.fxSlots = fxSlots;
    return StateStore::save(registry, options);
}

} // namespace

int main(int argc, char* argv[])
{
    if (argc != 2)
    {
        (void)std::fputs("usage: relic_factory_presets <output folder>\n", stderr);
        return 2;
    }

    registerAllEngines();
    registerAllEffects();

    const juce::File root{ juce::File::getCurrentWorkingDirectory().getChildFile(argv[1]) };
    int written = 0;

    for (const auto* bankPointer : banks())
    {
        const auto& bank = *bankPointer;
        const auto folder = root.getChildFile(juce::String{ std::string{ bank.folder } });
        if (!folder.createDirectory())
        {
            fail("cannot create " + folder.getFullPathName());
            return 1;
        }

        // A bank's folder holds exactly its patches: files of patches that were renamed go.
        for (const auto& old : folder.findChildFiles(juce::File::findFiles, false, "*.json"))
            (void)old.deleteFile();

        for (const auto& patch : bank.patches)
        {
            const auto document = build(patch);
            if (document.isEmpty())
            {
                fail("could not build " + juce::String{ std::string{ patch.name } });
                return 1;
            }

            const auto file = folder.getChildFile(juce::String{ std::string{ patch.file } } + ".json");
            if (!file.replaceWithText(document, false, false, "\n"))
            {
                fail("cannot write " + file.getFullPathName());
                return 1;
            }

            ++written;
        }
    }

    std::printf("wrote %d presets under %s\n", written, root.getFullPathName().toRawUTF8());
    return 0;
}
