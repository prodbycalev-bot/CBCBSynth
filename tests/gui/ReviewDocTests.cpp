// docs/GUI_PARAMETER_REVIEW.md must match the editor.
//
// The handoff asks for every control without a parameter to be "listed for review rather than
// added silently". A hand-kept list goes stale, so this checks it both ways: every control and
// action the editor builds is listed in the document, and every key the document lists still
// exists. Bound controls must be listed with the parameter they bind to.

#include "GuiTestSupport.h"

#include <catch2/catch_test_macros.hpp>

#include <regex>
#include <set>
#include <sstream>
#include <string>

using namespace relic;

namespace
{

std::string reviewDocument()
{
    const auto file =
        juce::File{ RELIC_TESTS_DIR }.getParentDirectory().getChildFile("docs/GUI_PARAMETER_REVIEW.md");
    REQUIRE(file.existsAsFile());
    return file.loadFileAsString().toStdString();
}

/** The `backticked` tokens in the first cell of every table row: the document lists control and
    action keys there and nowhere else, so other columns and the prose can quote parameter IDs,
    source names and paths without being mistaken for keys. */
std::set<std::string> listedKeys(const std::string& text)
{
    std::set<std::string> keys;
    const std::regex token{ "`([^`]+)`" };
    std::istringstream lines{ text };

    for (std::string line; std::getline(lines, line);)
    {
        if (!line.starts_with("| "))
            continue;

        const auto cellEnd = line.find(" |", 1);
        const auto cell = line.substr(2, cellEnd == std::string::npos ? std::string::npos : cellEnd - 2);

        for (auto it = std::sregex_iterator(cell.begin(), cell.end(), token); it != std::sregex_iterator{};
             ++it)
            keys.insert((*it)[1].str());
    }

    return keys;
}

} // namespace

TEST_CASE("The parameter review lists every control and action", "[gui][docs]")
{
    test::EditorFixture f;
    const auto named = listedKeys(reviewDocument());

    for (const auto* control : f.view->controls().controls)
    {
        const std::string key{ control->binding().definition().key };
        CAPTURE(key);
        CHECK(named.count(key) == 1);
    }

    for (const auto& [key, component] : f.view->controls().actions)
    {
        CAPTURE(key.toStdString());
        CHECK(named.count(key.toStdString()) == 1);
    }

    for (const auto& [key, button] : f.view->controls().liveActions)
    {
        CAPTURE(key.toStdString());
        CHECK(named.count(key.toStdString()) == 1);
    }

    for (const auto& [key, menu] : f.view->controls().stateMenus)
    {
        CAPTURE(key.toStdString());
        CHECK(named.count(key.toStdString()) == 1);
    }
}

TEST_CASE("The parameter review names no control that does not exist", "[gui][docs]")
{
    test::EditorFixture f;

    std::set<std::string> existing;
    for (const auto* control : f.view->controls().controls)
        existing.emplace(control->binding().definition().key);
    for (const auto& [key, component] : f.view->controls().actions)
        existing.insert(key.toStdString());
    for (const auto& [key, button] : f.view->controls().liveActions)
        existing.insert(key.toStdString());
    for (const auto& [key, menu] : f.view->controls().stateMenus)
        existing.insert(key.toStdString());

    const auto listed = listedKeys(reviewDocument());
    REQUIRE_FALSE(listed.empty());

    for (const auto& key : listed)
    {
        CAPTURE(key);
        CHECK(existing.count(key) == 1);
    }
}

TEST_CASE("The parameter review shows each bound control with its parameter", "[gui][docs]")
{
    test::EditorFixture f;
    const auto document = reviewDocument();

    for (const auto* control : f.view->controls().controls)
    {
        const auto& binding = control->binding();
        if (!binding.isBound())
            continue;

        // Same table row: "| `voice.age` | AGE | `global.age` | ..."
        const auto row = "| `" + std::string{ binding.definition().key } + "` |";
        const auto at = document.find(row);
        CAPTURE(row);
        REQUIRE(at != std::string::npos);

        const auto line = document.substr(at, document.find('\n', at) - at);
        CHECK(line.find("`" + std::string{ binding.spec()->id } + "`") != std::string::npos);
    }
}
