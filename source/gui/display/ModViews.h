#pragma once

#include "ModMatrixModel.h"
#include "theme/Icons.h"
#include "theme/Layout.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <string>
#include <vector>

namespace relic::gui
{

/** Adds every modulation source to @p menu, grouped (per voice, global, a Macros submenu) as all
    the source pickers show them, @p ticked ticked. */
void addModSourceChoices(juce::PopupMenu& menu,
                         ModSource ticked,
                         const std::function<void(ModSource)>& choose);

/** The node-based MODULATION MATRIX: the routing drawn as sources, operators and destinations
    joined by glowing cables. Draws ModMatrixModel; editing happens in the list and the knobs.

    Sources and destinations are the ones in use, up to the six and five places the layout has.
    The operators are the four the design shows, lit when a slot uses them: Multiply for a slot
    with a via source, Curve for a slot with a non-linear curve, Add where slots sum into one
    destination. S&H stays unlit: no slot shaping samples and holds yet (RELIC-031).
    TODO(phase-5): drag cables and nodes to edit here too (RELIC-015). */
class ModGraphView final : public juce::Component, private juce::ChangeListener
{
public:
    enum class Operator
    {
        Multiply,
        Add,
        Curve,
        SampleHold,
        Count
    };

    struct SourceNode
    {
        ModSource source = ModSource::None;
    };

    struct DestinationNode
    {
        std::string id;
        float depth = 0.0f; ///< summed amount of its routes, -1..1 each
    };

    /** One cable. Ends are indices into the node lists; an operator end is an Operator. */
    struct Cable
    {
        enum class End
        {
            Source,
            Operator,
            Destination
        };

        End fromKind = End::Source;
        int from = 0;
        End toKind = End::Destination;
        int to = 0;
        bool active = true; ///< false for a bypassed slot or one with a problem: drawn faint
    };

    struct Graph
    {
        std::vector<SourceNode> sources;
        std::vector<DestinationNode> destinations;
        std::vector<Cable> cables;
        std::array<bool, static_cast<std::size_t>(Operator::Count)> operatorUsed{};
        int hiddenSources = 0; ///< in use but beyond the places the layout has
        int hiddenDestinations = 0;
    };

    /** @param origin  the editor-space box this view occupies; node positions in Layout.h are
                       absolute and are converted with it */
    ModGraphView(ModMatrixModel& model, layout::Box origin);
    ~ModGraphView() override;

    void paint(juce::Graphics& g) override;

    /** The graph as currently drawn, for the tests. */
    [[nodiscard]] const Graph& graph() const noexcept { return current; }

    /** Builds the graph a routing draws as. */
    [[nodiscard]] static Graph layoutGraph(const ModMatrixModel& model);

    /** Port centres in this view's coordinates, for the cable tests. */
    [[nodiscard]] juce::Point<float> sourcePort(int index) const;
    [[nodiscard]] juce::Point<float> operatorInPort(int index) const;
    [[nodiscard]] juce::Point<float> operatorOutPort(int index) const;
    [[nodiscard]] juce::Point<float> destinationPort(int index) const;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    void paintNode(juce::Graphics& g,
                   juce::Rectangle<float> area,
                   const juce::String& label,
                   Icon icon,
                   const juce::String& suffix,
                   bool inPort,
                   bool outPort,
                   bool chevron,
                   bool lit) const;

    ModMatrixModel& model;
    layout::Box origin;
    Graph current;
};

/** The right-hand MOD MATRIX list: four rows at a time of the slots in use, each a Source picker,
    an Amount bar and a Destination picker. The wheel scrolls through all 32.

    Click a picker for its menu; drag the bar for the amount (shift for fine, double-click for
    zero); right-click a row for its via, curve, polarity, lag, bypass and clear. Clicking an empty
    row's Source starts a new slot. */
class ModListView final : public juce::Component, private juce::ChangeListener
{
public:
    ModListView(ModMatrixModel& model, layout::Box origin);
    ~ModListView() override;

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void mouseDoubleClick(const juce::MouseEvent& e) override;
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;

    static constexpr int kRows = 4;

    /** The slot shown in visible row @p row, or -1 for an empty row. */
    [[nodiscard]] int slotAt(int row) const noexcept;

    /** The selected slot ("-" removes it), or -1. */
    [[nodiscard]] int selectedSlot() const noexcept { return selected; }

    void select(int slot);

    [[nodiscard]] int firstVisibleRow() const noexcept { return firstRow; }

    void scrollTo(int row);

    /** The menus the pickers open, built here so tests can read and trigger them. @p slot -1 is an
        empty row: its source menu starts a new slot. */
    [[nodiscard]] juce::PopupMenu sourceMenu(int slot);
    [[nodiscard]] juce::PopupMenu destinationMenu(int slot);
    [[nodiscard]] juce::PopupMenu optionsMenu(int slot);

    /** Where a row's fields are, in this view's coordinates. */
    [[nodiscard]] juce::Rectangle<float> sourceField(int row) const;
    [[nodiscard]] juce::Rectangle<float> amountBar(int row) const;
    [[nodiscard]] juce::Rectangle<float> destinationField(int row) const;

private:
    enum class Part
    {
        None,
        Index,
        Source,
        Amount,
        Destination
    };

    void changeListenerCallback(juce::ChangeBroadcaster*) override;
    [[nodiscard]] int rowAt(juce::Point<float> position) const noexcept;
    [[nodiscard]] Part partAt(int row, juce::Point<float> position) const noexcept;
    void show(juce::PopupMenu menu, juce::Rectangle<float> under);

    ModMatrixModel& model;
    layout::Box origin;
    int firstRow = 0;
    int selected = -1;
    int draggingSlot = -1;
    float dragAmount = 0.0f;
    float lastDragX = 0.0f;
};

} // namespace relic::gui
