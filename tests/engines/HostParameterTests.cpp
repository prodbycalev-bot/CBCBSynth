// The host-facing parameter layout as the plugin builds it: globals plus every engine's
// parameters, through the same addHostParameters() the plugin and the manifest tool call.

#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/HostParameters.h"

#include "core/fx/FxParams.h"
#include "core/modulation/ModParams.h"
#include "core/params/GlobalParams.h"
#include "core/params/ParamFormat.h"
#include "core/params/ParameterRegistry.h"
#include "core/presets/StateStore.h"
#include "core/util/Rng.h"

#include <relic/RelicConfig.h>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

using relic::ParameterRegistry;

namespace
{

struct HostRegistry
{
    ParameterRegistry registry;

    HostRegistry()
    {
        relic::addHostParameters(registry);
        const auto error = registry.finalise();
        REQUIRE(error.empty());
    }
};

std::size_t expectedCount()
{
    auto count = relic::globalParams().size();

    for (const auto& entry : relic::EngineFactory::entries())
        count += entry.describe().params.size();

    return count + relic::modulationParams().size() + relic::fxParams().size();
}

} // namespace

TEST_CASE("parameter manifest matches the checked-in snapshot", "[params][manifest]")
{
    HostRegistry fixture;
    const auto generated = fixture.registry.toManifestJson();

    const std::string path = std::string{ RELIC_RESOURCE_DIR } + "/param_manifest.json";
    std::ifstream file{ path, std::ios::binary };
    REQUIRE_FALSE(file.fail());

    const std::string stored{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };

    if (generated != stored)
        WARN("generated manifest differs from " << path << "\n--- generated ---\n" << generated);

    CHECK(generated == stored);
}

TEST_CASE("manifest is deterministic, sorted by id and covers every engine", "[params][manifest]")
{
    HostRegistry first;
    HostRegistry second;

    CHECK(first.registry.toManifestJson() == second.registry.toManifestJson());
    CHECK(first.registry.size() == static_cast<int>(expectedCount()));

    const auto json = first.registry.toManifestJson();
    std::vector<std::string> ids;
    std::size_t position = 0;

    while ((position = json.find(R"("id": ")", position)) != std::string::npos)
    {
        position += 7;
        const auto end = json.find('"', position);
        ids.push_back(json.substr(position, end - position));
        position = end;
    }

    CHECK(ids.size() == expectedCount());
    CHECK(std::is_sorted(ids.begin(), ids.end()));
}

TEST_CASE("every host parameter formats its default and parses it back", "[params][format]")
{
    // CLAUDE.md: every ParamSpec has a formatter and a parser, because alt-click type-in needs
    // both. A value typed exactly as it is displayed must land within one displayed step of it.
    HostRegistry fixture;

    for (int i = 0; i < fixture.registry.size(); ++i)
    {
        const auto& spec = fixture.registry.spec(i);
        char text[64]{};
        const auto written =
            relic::formatValue(spec, spec.defaultPlain, text, static_cast<int>(sizeof(text)));
        REQUIRE(written > 0);

        float parsed = 0.0f;
        INFO(spec.id << " default " << spec.defaultPlain << " shown as '" << text << "'");
        REQUIRE(relic::parseValue(spec, text, parsed));

        const auto span = spec.range.maxValue - spec.range.minValue;
        CHECK(std::abs(parsed - spec.defaultPlain) <= std::max(0.011f * span, 0.06f));
    }
}

TEST_CASE("Saved state is byte-identical after a load into a fresh instance, at random values",
          "[engine][state]")
{
    // What a host does with a project, and what clap-validator's state-reproducibility-binary
    // test does: set every parameter at random, save, load the bytes into a new instance, save
    // again, and require the same bytes. Values that only survive approximately are not enough,
    // because a host compares states to decide whether a project has changed.
    relic::Rng rng{ 20261227 };

    for (int trial = 0; trial < 200; ++trial)
    {
        HostRegistry original;

        for (int i = 0; i < original.registry.size(); ++i)
            original.registry.setNormalised(i, rng.nextUnipolar());

        const auto first = relic::StateStore::save(original.registry);

        HostRegistry fresh;
        const auto loaded = relic::StateStore::load(fresh.registry, first);
        REQUIRE(loaded.ok);

        const auto second = relic::StateStore::save(fresh.registry);
        INFO("trial " << trial);
        REQUIRE(first.toStdString() == second.toStdString());
    }
}

TEST_CASE("Modulation parameters follow every engine's, in slot order", "[engine][modulation]")
{
    relic::ParameterRegistry registry;
    relic::addHostParameters(registry);
    REQUIRE(registry.finalise().empty());

    // Append-only (ADR-002, ADR-026, ADR-007): the modulation block starts after the last engine
    // parameter and keeps its own order, and the FX rack's block follows it, last.
    const auto mod = relic::modulationParams();
    const auto fx = relic::fxParams();
    const auto first = registry.indexOf(mod.front().id);
    REQUIRE(first == registry.size() - static_cast<int>(mod.size() + fx.size()));

    for (std::size_t i = 0; i < mod.size(); ++i)
        CHECK(registry.spec(first + static_cast<int>(i)).id == mod[i].id);

    CHECK(registry.indexOf("mod.slot01.amount") == first);
    CHECK(registry.indexOf("mod.slot32.bypass") == first + 63);
    CHECK(registry.indexOf("macro.8") == first + static_cast<int>(mod.size()) - 1);

    const auto firstFx = registry.indexOf(fx.front().id);
    CHECK(firstFx == first + static_cast<int>(mod.size()));

    for (std::size_t i = 0; i < fx.size(); ++i)
        CHECK(registry.spec(firstFx + static_cast<int>(i)).id == fx[i].id);

    CHECK(registry.indexOf("fx.slot8.p16") == registry.size() - 1);
}

TEST_CASE("Host state restores every value exactly, including the bottom of skewed ranges", "[engine][state]")
{
    // clap-validator's state-reproducibility tests: set every parameter at random, save, load into
    // a new instance, and require each value back exactly. A third of the trials put every value in
    // the bottom 2 % of its travel, where a steeply skewed range (an envelope time, skew 0.197) is
    // within a few float steps of its minimum in plain units and six decimals saved it as the
    // minimum; a third put them in the top 2 %.
    relic::Rng rng{ 20261229 };
    relic::StateSaveOptions options;
    options.exactValues = true;

    for (int trial = 0; trial < 150; ++trial)
    {
        HostRegistry original;

        for (int i = 0; i < original.registry.size(); ++i)
        {
            auto n = rng.nextUnipolar();

            if (trial % 3 == 1)
                n *= 0.02f;
            else if (trial % 3 == 2)
                n = 1.0f - n * 0.02f;

            original.registry.setNormalised(i, n);
        }

        const auto first = relic::StateStore::save(original.registry, options);

        HostRegistry fresh;
        REQUIRE(relic::StateStore::load(fresh.registry, first).ok);

        INFO("trial " << trial);

        for (int i = 0; i < original.registry.size(); ++i)
        {
            INFO(original.registry.spec(i).id);
            REQUIRE(std::equal_to<float>{}(fresh.registry.normalised(i), original.registry.normalised(i)));
        }

        REQUIRE(relic::StateStore::save(fresh.registry, options).toStdString() == first.toStdString());
    }
}

TEST_CASE("A state's exact value overrides its plain value, and a plain value alone still loads",
          "[engine][state]")
{
    // The loader trusts "n" only at the current schema version, since a migration may rewrite the
    // plain value. Schema 1 is the only version so far, so that guard is first exercised by the
    // first migration's own test.
    HostRegistry target;
    const auto index = target.registry.indexOf("engine.dream80.fenv.release");
    REQUIRE(index >= 0);

    const juce::String current =
        juce::String{ R"({"schemaVersion":)" } + juce::String{ relic::kStateSchemaVersion } +
        R"(,"parameters":[{"id":"engine.dream80.fenv.release","value":2,"n":0.75}]})";
    REQUIRE(relic::StateStore::load(target.registry, current).ok);
    CHECK(std::equal_to<float>{}(target.registry.normalised(index), 0.75f));

    // Without "n", the plain value is used.
    const juce::String plainOnly = juce::String{ R"({"schemaVersion":)" } +
                                   juce::String{ relic::kStateSchemaVersion } +
                                   R"(,"parameters":[{"id":"engine.dream80.fenv.release","value":2}]})";
    REQUIRE(relic::StateStore::load(target.registry, plainOnly).ok);
    CHECK(target.registry.plain(index) == Catch::Approx(2.0f).epsilon(1.0e-5));
}

TEST_CASE("Every engine shares the oversampling factor and control interval", "[engine][switching]")
{
    // The plugin builds every engine up front and swaps between them on the audio thread
    // (ADR-033): one oversampler and one mod-matrix control rate serve them all, so an engine
    // with its own would play at the wrong rate after a switch.
    relic::registerAllEngines();
    const auto entries = relic::EngineFactory::entries();
    REQUIRE(entries.size() >= 2);

    const auto& first = entries.front().describe();

    for (const auto& entry : entries)
    {
        const auto& d = entry.describe();
        INFO(std::string{ d.id });
        CHECK(d.defaultOversamplingLog2 == first.defaultOversamplingLog2);
        CHECK(d.controlInterval == first.controlInterval);
        CHECK(d.nativeVoices >= 1);
        CHECK(d.nativeVoices <= d.maxVoices);
    }
}
