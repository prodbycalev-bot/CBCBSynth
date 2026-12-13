#pragma once

#include "theme/Icons.h"

#include <juce_events/juce_events.h>

#include <vector>

namespace relic::gui
{

/** The modulation routing both matrix views show: the node graph in the centre and the list on
    the right edit this one object (handoff: "This list and the node graph edit the same routing
    data"), and redraw when it broadcasts a change.

    It is a view model only. The modulation matrix it will mirror is Phase 3 work and does not
    exist yet, so there is nothing to read routes from and nothing to write them to: the plugin's
    instance stays empty and read-only, and both views say so by being disabled.
    TODO(phase-3): back this with the mod.slotNN.* parameters and the matrix state, and make it
    editable (RELIC-015).
*/
class ModRouting final : public juce::ChangeBroadcaster
{
public:
    struct Node
    {
        juce::String label;
        Icon icon;
    };

    struct Route
    {
        int source = 0;
        int op = -1; ///< operator node, or -1 for a direct source-to-destination route
        int destination = 0;
        float amount = 0.0f; ///< bipolar, -1..1
    };

    /** The node palette in the reference's order. */
    ModRouting();

    [[nodiscard]] const std::vector<Node>& sources() const noexcept { return sourceNodes; }

    [[nodiscard]] const std::vector<Node>& operators() const noexcept { return operatorNodes; }

    [[nodiscard]] const std::vector<Node>& destinations() const noexcept { return destinationNodes; }

    [[nodiscard]] const std::vector<Route>& routes() const noexcept { return routeList; }

    /** True once a modulation matrix backs this model. Always false until Phase 3. */
    // Not static: it reports this instance's backing, which becomes per-instance state with the
    // matrix (RELIC-015).
    // NOLINTNEXTLINE(readability-convert-member-functions-to-static)
    [[nodiscard]] bool isLive() const noexcept { return false; }

    /** Replaces the routes and notifies both views. Used by the snapshot tool's design fixture
        and by tests; nothing in the plugin calls it until the matrix exists. */
    void setRoutes(std::vector<Route> newRoutes);

    /** Sum of the amounts routed into @p destination. */
    [[nodiscard]] float amountInto(int destination) const noexcept;
    [[nodiscard]] bool hasRouteInto(int destination) const noexcept;

private:
    std::vector<Node> sourceNodes, operatorNodes, destinationNodes;
    std::vector<Route> routeList;
};

} // namespace relic::gui
