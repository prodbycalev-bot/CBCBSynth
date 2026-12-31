// PinMatrix: the patch state a modular engine keeps outside the parameter list (ADR-033).

#include "engines/EngineBase/PinMatrix.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <limits>
#include <string_view>

using relic::PinMatrix;

namespace
{

constexpr std::array<std::string_view, 3> kRows{ "a", "b", "c" };
constexpr std::array<std::string_view, 2> kColumns{ "x", "y" };

juce::var triple(const juce::var& r, const juce::var& c, const juce::var& level)
{
    return juce::Array<juce::var>{ r, c, level };
}

juce::var list(std::initializer_list<juce::var> entries)
{
    juce::Array<juce::var> a;

    for (const auto& e : entries)
        a.add(e);

    return a;
}

} // namespace

TEST_CASE("PinMatrix holds levels from -1 to 1 and counts its changes", "[engine][pins]")
{
    PinMatrix m{ kRows, kColumns };
    CHECK(m.rows() == 3);
    CHECK(m.columns() == 2);
    CHECK(m.rowName(1) == "b");
    CHECK(m.columnName(1) == "y");
    CHECK(m.pin(2, 1) == 0.0f);

    const auto v0 = m.version();
    m.setPin(2, 1, 0.5f);
    CHECK(m.pin(2, 1) == 0.5f);
    CHECK(m.version() != v0);

    m.setPin(0, 0, 3.0f);
    CHECK(m.pin(0, 0) == 1.0f);
    m.setPin(0, 0, -3.0f);
    CHECK(m.pin(0, 0) == -1.0f);
    m.setPin(0, 1, std::numeric_limits<float>::quiet_NaN());
    CHECK(m.pin(0, 1) == 0.0f);

    // Outside the matrix: ignored, and reads as no pin.
    m.setPin(3, 0, 1.0f);
    m.setPin(0, 2, 1.0f);
    m.setPin(-1, 0, 1.0f);
    CHECK(m.pin(3, 0) == 0.0f);
    CHECK(m.pin(0, 2) == 0.0f);

    m.clear();
    CHECK(m.pin(2, 1) == 0.0f);
    CHECK(m.pin(0, 0) == 0.0f);
}

TEST_CASE("PinMatrix round-trips its pins, and refuses malformed input whole", "[engine][pins]")
{
    PinMatrix a{ kRows, kColumns };
    a.setPin(0, 1, -0.25f);
    a.setPin(2, 0, 0.75f);
    const auto saved = a.toVar();
    CHECK(saved.size() == 2);

    PinMatrix b{ kRows, kColumns };
    b.setPin(1, 1, 1.0f); // replaced, not merged
    REQUIRE(b.fromVar(saved));
    CHECK(b.pin(0, 1) == -0.25f);
    CHECK(b.pin(2, 0) == 0.75f);
    CHECK(b.pin(1, 1) == 0.0f);

    // Each of these is refused and leaves b as it was: one bad entry spoils the whole list.
    const auto good = triple(1, 1, 0.5);
    for (const auto& bad : { juce::var("pins"),
                             list({ good, triple(3, 0, 0.5) }),
                             list({ good, triple(0, 2, 0.5) }),
                             list({ good, triple(-1, 0, 0.5) }),
                             list({ good, triple(0, 0, "loud") }),
                             list({ good, triple("0", 0, 0.5) }),
                             list({ good, triple(0.5, 0, 0.5) }),
                             list({ good, list({ 0, 0 }) }),
                             list({ good, juce::var(4) }) })
    {
        CHECK_FALSE(b.fromVar(bad));
        CHECK(b.pin(0, 1) == -0.25f);
        CHECK(b.pin(1, 1) == 0.0f);
    }

    // An empty list is a valid, empty patch.
    REQUIRE(b.fromVar(juce::Array<juce::var>{}));
    CHECK(b.toVar().size() == 0);
}
