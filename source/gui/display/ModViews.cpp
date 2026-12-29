#include "ModViews.h"

#include "theme/Paint.h"
#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

#include "core/modulation/ModParams.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <utility>

namespace relic::gui
{

namespace t = tokens;
namespace lc = layout::centre;
namespace ll = layout::modlist;

namespace
{
constexpr float kPortRadius = 4.0f;
constexpr float kIconSize = 15.0f;
constexpr float kHandleDot = 1.3f;    ///< the drag-handle dots at the right of each pill
constexpr float kCableTension = 0.5f; ///< bezier control points at this fraction of the span
constexpr float kChevron = 7.0f;

juce::Rectangle<float> pill(int x0, int x1, int centreY, const layout::Box& origin)
{
    return juce::Rectangle<float>{ static_cast<float>(x0 - origin.x),
                                   static_cast<float>(centreY - origin.y) -
                                       layout::centre::kNodeHeight * 0.5f,
                                   static_cast<float>(x1 - x0),
                                   static_cast<float>(layout::centre::kNodeHeight) };
}

void port(juce::Graphics& g, juce::Point<float> centre, bool connected)
{
    if (connected)
    {
        g.setColour(t::c(t::colour::kAccent).withAlpha(t::alpha::kGlow));
        g.fillEllipse(juce::Rectangle<float>{ kPortRadius * 4.0f, kPortRadius * 4.0f }.withCentre(centre));
    }

    g.setColour(connected ? t::c(t::colour::kAccent) : t::c(t::colour::kAccentMid));
    g.fillEllipse(juce::Rectangle<float>{ kPortRadius * 2.0f, kPortRadius * 2.0f }.withCentre(centre));
    g.setColour(t::c(t::colour::kPointer).withAlpha(connected ? 0.9f : 0.3f));
    g.fillEllipse(juce::Rectangle<float>{ kPortRadius, kPortRadius }.withCentre(centre));
}

juce::Path cable(juce::Point<float> from, juce::Point<float> to)
{
    const auto dx = (to.x - from.x) * kCableTension;
    juce::Path p;
    p.startNewSubPath(from);
    p.cubicTo(from.translated(dx, 0.0f), to.translated(-dx, 0.0f), to);
    return p;
}

void chevron(juce::Graphics& g, juce::Point<float> centre, juce::Colour colour)
{
    juce::Path p;
    p.addTriangle(centre.translated(-kChevron * 0.5f, -kChevron * 0.25f),
                  centre.translated(kChevron * 0.5f, -kChevron * 0.25f),
                  centre.translated(0.0f, kChevron * 0.35f));
    g.setColour(colour);
    g.fillPath(p);
}

juce::String percent(float amount)
{
    return (amount >= 0.0f ? "+" : "") + juce::String(juce::roundToInt(amount * 100.0f)) + " %";
}

Icon iconFor(ModSource source) noexcept
{
    switch (source)
    {
    case ModSource::Env1:
    case ModSource::Env2: return Icon::Envelope;
    case ModSource::Lfo1: return Icon::Sine;
    case ModSource::Velocity: return Icon::Velocity;
    case ModSource::ModWheel: return Icon::Wheel;
    case ModSource::NoteRandom: return Icon::SampleHold;
    default: return Icon::Target;
    }
}

} // namespace

void addModSourceChoices(juce::PopupMenu& menu,
                         ModSource ticked,
                         const std::function<void(ModSource)>& choose)
{
    const auto item = [&](juce::PopupMenu& into, ModSource s)
    { into.addItem(ModMatrixModel::sourceName(s), true, s == ticked, [choose, s] { choose(s); }); };

    menu.addSectionHeader("Per voice");
    for (const auto s : { ModSource::Env1,
                          ModSource::Env2,
                          ModSource::Lfo1,
                          ModSource::Velocity,
                          ModSource::KeyTrack,
                          ModSource::Pressure,
                          ModSource::Slide,
                          ModSource::NoteBend,
                          ModSource::NoteRandom,
                          ModSource::UnisonSpread })
        item(menu, s);

    menu.addSectionHeader("Global");
    for (const auto s : { ModSource::ModWheel, ModSource::PitchBend, ModSource::ChannelPressure })
        item(menu, s);

    juce::PopupMenu macros;
    for (int m = 0; m < kNumMacros; ++m)
        item(macros, macroSource(m));

    const auto macroTicked = ticked >= ModSource::Macro1 && ticked <= ModSource::Macro8;
    menu.addSubMenu("Macros", macros, true, nullptr, macroTicked);
}

namespace
{

/** "engine.dream80.osc1.level" -> "engine.dream80.osc1": destinations in one group are listed
    together, with a separator between groups. */
std::string_view groupOf(std::string_view id) noexcept
{
    const auto dot = id.rfind('.');
    return dot == std::string_view::npos ? id : id.substr(0, dot);
}

constexpr std::string_view kSlotPrefix = "mod.slot";

} // namespace

// ------------------------------------------------------------------------------------ ModGraphView

ModGraphView::ModGraphView(ModMatrixModel& modelToShow, layout::Box viewOrigin)
    : model(modelToShow)
    , origin(viewOrigin)
    , current(layoutGraph(modelToShow))
{
    model.addChangeListener(this);
    setTitle("Modulation matrix, node view");
    setInterceptsMouseClicks(false, false); // TODO(phase-5): drag cables and nodes (RELIC-015)
}

ModGraphView::~ModGraphView()
{
    model.removeChangeListener(this);
}

void ModGraphView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    current = layoutGraph(model);
    repaint();
}

ModGraphView::Graph ModGraphView::layoutGraph(const ModMatrixModel& model)
{
    Graph graph;
    std::set<ModSource> hiddenSources;
    std::set<std::string> hiddenDestinations;

    const auto sourceNode = [&](ModSource s) -> int
    {
        for (std::size_t i = 0; i < graph.sources.size(); ++i)
        {
            if (graph.sources[i].source == s)
                return static_cast<int>(i);
        }

        if (graph.sources.size() < std::size(lc::kSourceY))
        {
            graph.sources.push_back({ s });
            return static_cast<int>(graph.sources.size()) - 1;
        }

        hiddenSources.insert(s);
        return -1;
    };

    const auto destinationNode = [&](const std::string& id) -> int
    {
        for (std::size_t i = 0; i < graph.destinations.size(); ++i)
        {
            if (graph.destinations[i].id == id)
                return static_cast<int>(i);
        }

        if (graph.destinations.size() < std::size(lc::kDestY))
        {
            graph.destinations.push_back({ id, model.depthInto(id) });
            return static_cast<int>(graph.destinations.size()) - 1;
        }

        hiddenDestinations.insert(id);
        return -1;
    };

    const auto routesInto = [&](const std::string& id)
    {
        int count = 0;
        for (const auto s : model.rows())
            count += model.slot(s).isRouted() && model.slot(s).destination == id ? 1 : 0;
        return count;
    };

    using End = Cable::End;

    for (const auto s : model.rows())
    {
        const auto& r = model.slot(s);

        if (!r.isRouted())
            continue;

        const auto active = !model.bypassed(s) && model.problem(s).empty();
        const auto from = sourceNode(r.source);
        const auto via = r.via != ModSource::None ? sourceNode(r.via) : -1;
        const auto to = destinationNode(r.destination);

        auto op = Operator::Count;
        if (r.via != ModSource::None)
            op = Operator::Multiply;
        else if (r.curve != ModCurve::Linear)
            op = Operator::Curve;
        else if (routesInto(r.destination) > 1)
            op = Operator::Add;

        if (op == Operator::Count)
        {
            if (from >= 0 && to >= 0)
                graph.cables.push_back({ End::Source, from, End::Destination, to, active });
            continue;
        }

        const auto o = static_cast<int>(op);
        graph.operatorUsed[static_cast<std::size_t>(o)] = true;

        if (from >= 0)
            graph.cables.push_back({ End::Source, from, End::Operator, o, active });
        if (via >= 0)
            graph.cables.push_back({ End::Source, via, End::Operator, o, active });
        if (to >= 0)
            graph.cables.push_back({ End::Operator, o, End::Destination, to, active });
    }

    graph.hiddenSources = static_cast<int>(hiddenSources.size());
    graph.hiddenDestinations = static_cast<int>(hiddenDestinations.size());
    return graph;
}

juce::Point<float> ModGraphView::sourcePort(int index) const
{
    const auto p = pill(lc::kSourceX0, lc::kSourceX1, lc::kSourceY[index], origin);
    return { p.getRight(), p.getCentreY() };
}

juce::Point<float> ModGraphView::operatorInPort(int index) const
{
    const auto p = pill(lc::kOperatorX0, lc::kOperatorX1, lc::kOperatorY[index], origin);
    return { p.getX(), p.getCentreY() };
}

juce::Point<float> ModGraphView::operatorOutPort(int index) const
{
    const auto p = pill(lc::kOperatorX0, lc::kOperatorX1, lc::kOperatorY[index], origin);
    return { p.getRight(), p.getCentreY() };
}

juce::Point<float> ModGraphView::destinationPort(int index) const
{
    const auto p = pill(lc::kDestX0, lc::kDestX1, lc::kDestY[index], origin);
    return { p.getX(), p.getCentreY() };
}

void ModGraphView::paintNode(juce::Graphics& g,
                             juce::Rectangle<float> area,
                             const juce::String& label,
                             Icon icon,
                             const juce::String& suffix,
                             bool inPort,
                             bool outPort,
                             bool hasChevron,
                             bool lit) const
{
    if (!lit)
        g.beginTransparencyLayer(t::alpha::kInactiveSlot);

    const auto r = t::radius::kNode;
    g.setGradientFill({ t::c(t::colour::kControlFillTop),
                        area.getTopLeft(),
                        t::c(t::colour::kPanelDeep),
                        area.getBottomLeft(),
                        false });
    g.fillRoundedRectangle(area, r);
    g.setColour(t::c(t::colour::kAccentMid).withAlpha(0.7f));
    g.drawRoundedRectangle(area.reduced(0.5f), r, t::stroke::kHairline);

    auto content = area.reduced(r * 0.9f, 0.0f);
    const auto iconArea =
        content.removeFromLeft(kIconSize + 4.0f).withSizeKeepingCentre(kIconSize, kIconSize);
    drawIcon(g, icon, iconArea, t::c(t::colour::kAccent), t::stroke::kCrisp);

    if (hasChevron)
        chevron(g, content.removeFromRight(kChevron + 4.0f).getCentre(), t::c(t::colour::kText));
    else
    {
        // Drag handle: two columns of three dots.
        const auto handle = content.removeFromRight(10.0f);
        g.setColour(t::c(t::colour::kTextDim));
        for (int col = 0; col < 2; ++col)
            for (int row = -1; row <= 1; ++row)
                g.fillEllipse(juce::Rectangle<float>{ kHandleDot * 2.0f, kHandleDot * 2.0f }.withCentre(
                    { handle.getX() + 3.0f + 4.0f * static_cast<float>(col),
                      handle.getCentreY() + 4.5f * static_cast<float>(row) }));
    }

    g.setColour(t::c(t::colour::kText));
    g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Control) });
    g.drawText(label, content, juce::Justification::centredLeft, true);

    if (suffix.isNotEmpty())
    {
        const auto labelWidth = juce::GlyphArrangement::getStringWidth(
            juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Control) }, label);
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Scale) });
        g.drawText("(" + suffix + ")",
                   content.withTrimmedLeft(labelWidth + 4.0f),
                   juce::Justification::centredLeft,
                   true);
    }

    if (inPort)
        port(g, { area.getX(), area.getCentreY() }, true);
    if (outPort)
        port(g, { area.getRight(), area.getCentreY() }, true);

    if (!lit)
        g.endTransparencyLayer();
}

void ModGraphView::paint(juce::Graphics& g)
{
    using End = Cable::End;

    const auto start = [this](const Cable& c)
    { return c.fromKind == End::Source ? sourcePort(c.from) : operatorOutPort(c.from); };
    const auto end = [this](const Cable& c)
    { return c.toKind == End::Operator ? operatorInPort(c.to) : destinationPort(c.to); };

    static constexpr std::array<std::pair<const char*, Icon>, 4> kOperators{ { { "Multiply", Icon::Multiply },
                                                                               { "Add", Icon::Plus },
                                                                               { "Curve", Icon::Curve },
                                                                               { "S&H",
                                                                                 Icon::SampleHold } } };

    // An unused operator is drawn under the cables, so a direct cable that crosses the operator
    // column is seen passing over it rather than into it; a used one is drawn on top.
    const auto operators = [&](bool drawLit)
    {
        for (std::size_t i = 0; i < kOperators.size(); ++i)
        {
            const auto lit = current.operatorUsed[i];

            if (lit != drawLit)
                continue;

            paintNode(g,
                      pill(lc::kOperatorX0, lc::kOperatorX1, lc::kOperatorY[i], origin),
                      kOperators[i].first,
                      kOperators[i].second,
                      {},
                      lit,
                      lit,
                      false,
                      lit);
        }
    };

    operators(false);

    // Cables under the used nodes, so the pills sit on top of their ends as in the reference. An
    // inactive one (bypassed, or routed to something that does nothing) is a plain faint line.
    for (const auto& c : current.cables)
    {
        const auto path = cable(start(c), end(c));

        if (c.active)
            paint::glowStroke(g, path, t::c(t::colour::kAccent), t::stroke::kCable);
        else
        {
            g.setColour(t::c(t::colour::kAccentMid).withAlpha(t::alpha::kInactiveSlot));
            g.strokePath(path, juce::PathStrokeType{ t::stroke::kHairline });
        }
    }

    for (std::size_t i = 0; i < current.sources.size(); ++i)
    {
        const auto s = current.sources[i].source;
        paintNode(g,
                  pill(lc::kSourceX0, lc::kSourceX1, lc::kSourceY[i], origin),
                  ModMatrixModel::sourceName(s),
                  iconFor(s),
                  {},
                  false,
                  true,
                  false,
                  true);
    }

    operators(true);

    for (std::size_t i = 0; i < current.destinations.size(); ++i)
    {
        const auto& d = current.destinations[i];
        paintNode(g,
                  pill(lc::kDestX0, lc::kDestX1, lc::kDestY[i], origin),
                  model.destinationName(d.id),
                  Icon::Target,
                  percent(d.depth),
                  true,
                  false,
                  true,
                  true);
    }

    const auto more = [&](int hidden, int x0, int x1, int lastY)
    {
        if (hidden <= 0)
            return;

        g.setColour(t::c(t::colour::kTextDim));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Scale) });
        g.drawText(
            "+" + juce::String(hidden) + " more",
            juce::Rectangle<float>{ static_cast<float>(x0 - origin.x),
                                    static_cast<float>(lastY - origin.y) + lc::kNodeHeight * 0.5f + 1.0f,
                                    static_cast<float>(x1 - x0),
                                    static_cast<float>(lc::kNodeHeight) * 0.5f },
            juce::Justification::centred,
            false);
    };
    more(current.hiddenSources, lc::kSourceX0, lc::kSourceX1, lc::kSourceY[std::size(lc::kSourceY) - 1]);
    more(current.hiddenDestinations, lc::kDestX0, lc::kDestX1, lc::kDestY[std::size(lc::kDestY) - 1]);

    if (model.isLive() && current.cables.empty())
    {
        g.setColour(t::c(t::colour::kTextDim));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Control) });
        g.drawText("No modulation yet: add a route in the MOD MATRIX list, or right-click a knob.",
                   getLocalBounds().toFloat().withTrimmedTop(static_cast<float>(lc::kNodeHeight)),
                   juce::Justification::centred,
                   true);
    }
}

// ------------------------------------------------------------------------------------- ModListView

ModListView::ModListView(ModMatrixModel& modelToShow, layout::Box viewOrigin)
    : model(modelToShow)
    , origin(viewOrigin)
{
    model.addChangeListener(this);
    setTitle("Modulation matrix, list view");
    setDescription(
        model.isLive()
            ? juce::String("Click a Source or Destination to choose it, drag an Amount, right-click a row "
                           "for its options.")
            : juce::String("Not available yet."));
    setInterceptsMouseClicks(model.isLive(), false);
}

ModListView::~ModListView()
{
    model.removeChangeListener(this);
}

void ModListView::changeListenerCallback(juce::ChangeBroadcaster*)
{
    // Keep the view inside the list as rows come and go, and drop a selection that is gone.
    scrollTo(firstRow);

    if (selected >= 0 && std::find(model.rows().begin(), model.rows().end(), selected) == model.rows().end())
        selected = -1;

    repaint();
}

int ModListView::slotAt(int row) const noexcept
{
    const auto index = firstRow + row;

    if (row < 0 || row >= kRows || index < 0 || index >= static_cast<int>(model.rows().size()))
        return -1;

    return model.rows()[static_cast<std::size_t>(index)];
}

void ModListView::select(int slot)
{
    selected = slot;
    repaint();
}

void ModListView::scrollTo(int row)
{
    const auto maxFirst = std::max(0, static_cast<int>(model.rows().size()) - kRows);
    const auto clamped = std::clamp(row, 0, maxFirst);

    if (clamped != firstRow)
    {
        firstRow = clamped;
        repaint();
    }
}

juce::Rectangle<float> ModListView::sourceField(int row) const
{
    const auto y = static_cast<float>(ll::kRowY[row] - origin.y);
    const auto h = static_cast<float>(ll::kRowHeight);
    return { static_cast<float>(ll::kSourceX0 - origin.x),
             y - h * 0.5f,
             static_cast<float>(ll::kSourceX1 - ll::kSourceX0),
             h };
}

juce::Rectangle<float> ModListView::destinationField(int row) const
{
    const auto y = static_cast<float>(ll::kRowY[row] - origin.y);
    const auto h = static_cast<float>(ll::kRowHeight);
    return { static_cast<float>(ll::kDestX0 - origin.x),
             y - h * 0.5f,
             static_cast<float>(ll::kDestX1 - ll::kDestX0),
             h };
}

juce::Rectangle<float> ModListView::amountBar(int row) const
{
    const auto y = static_cast<float>(ll::kRowY[row] - origin.y);
    return { static_cast<float>(ll::kAmountX0 - origin.x),
             y + 1.0f,
             static_cast<float>(ll::kAmountX1 - ll::kAmountX0),
             6.0f };
}

int ModListView::rowAt(juce::Point<float> position) const noexcept
{
    const auto h = static_cast<float>(ll::kRowHeight);

    for (int row = 0; row < kRows; ++row)
    {
        const auto y = static_cast<float>(ll::kRowY[row] - origin.y);

        if (position.y >= y - h * 0.5f - 2.0f && position.y < y + h * 0.5f + 2.0f)
            return row;
    }

    return -1;
}

ModListView::Part ModListView::partAt(int row, juce::Point<float> position) const noexcept
{
    if (row < 0)
        return Part::None;

    // Each field's hit area is its full row height, so a click on the amount's printed value
    // counts as the bar.
    const auto x = position.x;
    const auto within = [x](juce::Rectangle<float> r) { return x >= r.getX() && x < r.getRight(); };

    if (within(sourceField(row)))
        return Part::Source;
    if (within(destinationField(row)))
        return Part::Destination;
    if (within(amountBar(row).expanded(4.0f, 0.0f)))
        return Part::Amount;
    if (x < sourceField(row).getX())
        return Part::Index;
    return Part::None;
}

void ModListView::show(juce::PopupMenu menu, juce::Rectangle<float> under)
{
    menu.showMenuAsync(juce::PopupMenu::Options{}.withTargetComponent(this).withTargetScreenArea(
        localAreaToGlobal(under).toNearestInt()));
}

juce::PopupMenu ModListView::sourceMenu(int slot)
{
    juce::PopupMenu menu;
    const juce::Component::SafePointer<ModListView> safe{ this };
    auto& m = model;

    if (slot >= 0)
    {
        menu.addItem("None (clear the slot)", true, false, [&m, slot] { m.clearSlot(slot); });
        menu.addSeparator();
    }

    addModSourceChoices(menu,
                        slot >= 0 ? model.slot(slot).source : ModSource::None,
                        [&m, safe, slot](ModSource s)
                        {
                            if (slot >= 0)
                            {
                                m.setSource(slot, s);
                                return;
                            }

                            // An empty row: a new slot, selected and scrolled into view.
                            const auto added = m.addRow(s);

                            if (safe != nullptr && added >= 0)
                            {
                                safe->select(added);
                                safe->scrollTo(static_cast<int>(m.rows().size()) - kRows);
                            }
                        });
    return menu;
}

juce::PopupMenu ModListView::destinationMenu(int slot)
{
    juce::PopupMenu menu;

    if (slot < 0)
        return menu;

    auto& m = model;
    const auto& currentId = model.slot(slot).destination;

    menu.addItem("None", true, currentId.empty(), [&m, slot] { m.setDestination(slot, {}); });
    menu.addSeparator();

    juce::PopupMenu slots;
    bool anySlotAmounts = false;
    std::string_view lastGroup;

    for (const auto& d : model.destinations())
    {
        const auto loops = model.wouldLoop(slot, d.id);
        const auto ticked = d.id == currentId;
        auto text = juce::String{ d.name } + (loops ? " (would loop)" : "");
        auto choose = [&m, slot, id = d.id] { m.setDestination(slot, id); };

        // Other slots' amounts (meta-modulation) go in their own submenu: 32 of them would bury
        // the engine's controls.
        if (std::string_view{ d.id }.starts_with(kSlotPrefix))
        {
            slots.addItem(std::move(text), !loops, ticked, std::move(choose));
            anySlotAmounts = true;
            continue;
        }

        const auto group = groupOf(d.id);

        if (!lastGroup.empty() && group != lastGroup)
            menu.addSeparator();

        lastGroup = group;
        menu.addItem(std::move(text), !loops, ticked, std::move(choose));
    }

    if (anySlotAmounts)
    {
        menu.addSeparator();
        menu.addSubMenu("Another slot's amount",
                        slots,
                        true,
                        nullptr,
                        std::string_view{ currentId }.starts_with(kSlotPrefix));
    }

    return menu;
}

juce::PopupMenu ModListView::optionsMenu(int slot)
{
    juce::PopupMenu menu;

    if (slot < 0)
        return menu;

    auto& m = model;
    const auto& r = model.slot(slot);

    menu.addSectionHeader("Slot " + juce::String(slot + 1));

    if (const auto problem = model.problem(slot); !problem.empty())
        menu.addItem(juce::String{ problem }, false, false, nullptr);

    juce::PopupMenu via;
    via.addItem("None", true, r.via == ModSource::None, [&m, slot] { m.setVia(slot, ModSource::None); });
    addModSourceChoices(via, r.via, [&m, slot](ModSource s) { m.setVia(slot, s); });
    menu.addSubMenu("Via (scales the amount)", via, true, nullptr, r.via != ModSource::None);

    juce::PopupMenu curve;
    for (const auto& [c, name] : { std::pair{ ModCurve::Linear, "Linear" },
                                   std::pair{ ModCurve::Exponential, "Exponential" },
                                   std::pair{ ModCurve::Logarithmic, "Logarithmic" },
                                   std::pair{ ModCurve::SCurve, "S-curve" },
                                   std::pair{ ModCurve::Step, "Steps" } })
        curve.addItem(name, true, r.curve == c, [&m, slot, chosen = c] { m.setCurve(slot, chosen); });
    menu.addSubMenu("Curve", curve);

    if (r.curve == ModCurve::Step)
    {
        juce::PopupMenu steps;
        for (const auto n : { 2, 3, 4, 6, 8, 12, 16, 24, 32 })
            steps.addItem(juce::String(n), true, r.steps == n, [&m, slot, n] { m.setSteps(slot, n); });
        menu.addSubMenu("Steps", steps);
    }

    juce::PopupMenu polarity;
    for (const auto& [p, name] : { std::pair{ ModPolarity::Source, "As the source" },
                                   std::pair{ ModPolarity::Unipolar, "Unipolar (0 to 1)" },
                                   std::pair{ ModPolarity::Bipolar, "Bipolar (-1 to 1)" } })
        polarity.addItem(
            name, true, r.polarity == p, [&m, slot, chosen = p] { m.setPolarity(slot, chosen); });
    menu.addSubMenu("Polarity", polarity);

    juce::PopupMenu lag;
    for (const auto& [ms, name] : { std::pair{ 0.0f, "Off" },
                                    std::pair{ 5.0f, "5 ms" },
                                    std::pair{ 20.0f, "20 ms" },
                                    std::pair{ 50.0f, "50 ms" },
                                    std::pair{ 200.0f, "200 ms" },
                                    std::pair{ 1000.0f, "1 s" } })
    {
        const auto ticked = std::abs(r.lagMs - ms) < 1.0e-3f;
        lag.addItem(name, true, ticked, [&m, slot, chosen = ms] { m.setLag(slot, chosen); });
    }
    menu.addSubMenu("Lag", lag);

    // TODO(phase-5): edit the slot's output range (clampMin, clampMax) here; it is saved and
    // applied, but only presets set it until then (RELIC-015).

    const auto isBypassed = model.bypassed(slot);
    menu.addItem("Bypass", true, isBypassed, [&m, slot, isBypassed] { m.setBypassed(slot, !isBypassed); });
    menu.addSeparator();
    menu.addItem("Clear slot", true, false, [&m, slot] { m.clearSlot(slot); });
    return menu;
}

void ModListView::mouseDown(const juce::MouseEvent& e)
{
    const auto row = rowAt(e.position);
    const auto slot = slotAt(row);
    const auto part = partAt(row, e.position);

    if (row < 0)
        return;

    if (slot >= 0)
        select(slot);

    if (e.mods.isPopupMenu())
    {
        if (slot >= 0)
            show(optionsMenu(slot), juce::Rectangle<float>{ e.position, e.position });
        return;
    }

    switch (part)
    {
    case Part::Source:
        // Only the first empty row starts a slot, so new slots appear where they are made.
        if (slot >= 0 || row == static_cast<int>(model.rows().size()) - firstRow)
            show(sourceMenu(slot), sourceField(row));
        break;

    case Part::Destination:
        if (slot >= 0)
            show(destinationMenu(slot), destinationField(row));
        break;

    case Part::Amount:
        if (slot >= 0)
        {
            draggingSlot = slot;
            dragAmount = model.amount(slot);
            lastDragX = e.position.x;
            model.beginAmount(slot);
        }
        break;

    case Part::Index:
    case Part::None: break;
    }
}

void ModListView::mouseDrag(const juce::MouseEvent& e)
{
    if (draggingSlot < 0)
        return;

    // Incremental, as on the knobs, so pressing shift mid-drag changes the rate without a jump.
    const auto pixels =
        e.mods.isShiftDown() ? t::modmatrix::kFineAmountDragPixels : t::modmatrix::kAmountDragPixels;
    dragAmount = std::clamp(dragAmount + 2.0f * (e.position.x - lastDragX) / pixels, -1.0f, 1.0f);
    lastDragX = e.position.x;
    model.setAmount(draggingSlot, dragAmount);
}

void ModListView::mouseUp(const juce::MouseEvent&)
{
    if (draggingSlot >= 0)
        model.endAmount(draggingSlot);

    draggingSlot = -1;
}

void ModListView::mouseDoubleClick(const juce::MouseEvent& e)
{
    const auto row = rowAt(e.position);
    const auto slot = slotAt(row);

    if (slot < 0 || partAt(row, e.position) != Part::Amount)
        return;

    model.beginAmount(slot);
    model.setAmount(slot, 0.0f);
    model.endAmount(slot);
}

void ModListView::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    if (wheel.deltaY > 0.0f)
        scrollTo(firstRow - 1);
    else if (wheel.deltaY < 0.0f)
        scrollTo(firstRow + 1);
}

void ModListView::paint(juce::Graphics& g)
{
    const auto ox = static_cast<float>(origin.x);
    const auto oy = static_cast<float>(origin.y);
    const auto captionFont = RelicLookAndFeel::fontFor(*this, TextStyle::Caption);
    const auto controlFont = RelicLookAndFeel::fontFor(*this, TextStyle::Control);
    const auto valueFont = RelicLookAndFeel::fontFor(*this, TextStyle::Readout);
    const auto dash = juce::String::fromUTF8("\xe2\x80\x94");

    // Column headings.
    const auto headY = static_cast<float>(ll::kHeaderY) - oy;
    const auto heading = [&](const juce::String& text, float x0, float x1, juce::Justification j)
    {
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(
            g, text, { x0 - ox, headY - 7.0f, x1 - x0, 14.0f }, captionFont, t::type::kCaptionTracking, j);
    };
    heading("#",
            static_cast<float>(ll::kIndexX) - 6.0f,
            static_cast<float>(ll::kIndexX) + 6.0f,
            juce::Justification::centred);
    heading("SOURCE",
            static_cast<float>(ll::kSourceX0),
            static_cast<float>(ll::kSourceX1),
            juce::Justification::centredLeft);
    heading("AMOUNT",
            static_cast<float>(ll::kAmountX0),
            static_cast<float>(ll::kAmountX1),
            juce::Justification::centred);
    heading("DESTINATION",
            static_cast<float>(ll::kDestX0),
            static_cast<float>(ll::kDestX1),
            juce::Justification::centredLeft);

    const auto firstEmptyRow = static_cast<int>(model.rows().size()) - firstRow;

    for (int row = 0; row < kRows; ++row)
    {
        const auto slot = slotAt(row);
        const auto y = static_cast<float>(ll::kRowY[row]) - oy;
        const auto h = static_cast<float>(ll::kRowHeight);
        const auto problem = slot >= 0 ? model.problem(slot) : std::string{};
        const auto inactive = slot >= 0 && (model.bypassed(slot) || !problem.empty());

        if (slot >= 0 && slot == selected)
        {
            g.setColour(t::c(t::colour::kAccentDeep));
            g.fillRoundedRectangle(
                juce::Rectangle<float>{ static_cast<float>(ll::kIndexX) - ox - 9.0f,
                                        y - h * 0.5f - 2.0f,
                                        static_cast<float>(ll::kDestX1 - ll::kIndexX) + 13.0f,
                                        h + 4.0f },
                t::radius::kControl);
        }

        if (inactive)
            g.beginTransparencyLayer(t::alpha::kInactiveSlot);

        g.setColour(t::c(t::colour::kText));
        g.setFont(juce::Font{ captionFont });
        g.drawText(
            slot >= 0 ? juce::String(slot + 1) : juce::String{},
            juce::Rectangle<float>{ static_cast<float>(ll::kIndexX) - ox - 6.0f, y - h * 0.5f, 12.0f, h },
            juce::Justification::centred,
            false);

        const auto field = [&](juce::Rectangle<float> area, const juce::String& text, juce::Colour colour)
        {
            paint::controlPlate(g, area, false);
            g.setColour(colour);
            g.setFont(juce::Font{ controlFont });
            g.drawText(text,
                       area.reduced(5.0f, 0.0f).withTrimmedRight(kChevron + 2.0f),
                       juce::Justification::centredLeft,
                       true);
            chevron(g, { area.getRight() - kChevron, area.getCentreY() }, t::c(t::colour::kText));
        };

        const auto text = t::c(t::colour::kText);
        const auto dim = t::c(t::colour::kTextDim);

        if (slot >= 0)
        {
            const auto& r = model.slot(slot);
            field(sourceField(row),
                  r.source != ModSource::None ? ModMatrixModel::sourceName(r.source) : dash,
                  text);
            field(destinationField(row),
                  r.destination.empty()
                      ? dash
                      : (problem.empty() ? "" : "! ") + model.destinationName(r.destination),
                  problem.empty() ? text : t::c(t::colour::kAccent));
        }
        else
        {
            // The first empty row invites a new slot; the rest are plain dashes.
            const auto invites = model.isLive() && row == firstEmptyRow;
            field(sourceField(row), invites ? juce::String("Add...") : dash, invites ? dim : text);
            field(destinationField(row), dash, text);
        }

        // Amount: a bipolar bar from the centre of its well, the value printed above it.
        const auto bar = amountBar(row);
        paint::well(g, bar, t::c(t::colour::kBgOuter), 2.0f);
        g.setColour(t::c(t::colour::kAccentMid));
        g.drawVerticalLine(juce::roundToInt(bar.getCentreX()), bar.getY(), bar.getBottom());

        if (slot >= 0)
        {
            const auto a = std::clamp(model.amount(slot), -1.0f, 1.0f);
            const auto half = bar.getWidth() * 0.5f;
            const auto fill = a >= 0.0f ? bar.withX(bar.getCentreX()).withWidth(half * a)
                                        : bar.withX(bar.getCentreX() + half * a).withWidth(-half * a);
            g.setColour(t::c(t::colour::kAccent));
            g.fillRoundedRectangle(fill.reduced(0.0f, 0.5f), 2.0f);
        }

        g.setColour(text);
        g.setFont(juce::Font{ valueFont });
        const auto value = slot >= 0 ? juce::String(model.amount(slot) >= 0.0f ? "+" : "") +
                                           juce::String(model.amount(slot), 2)
                                     : dash;
        g.drawText(value,
                   bar.withY(y - h * 0.5f - 1.0f).withHeight(h * 0.5f + 1.0f),
                   juce::Justification::centred,
                   false);

        if (inactive)
            g.endTransparencyLayer();
    }

    // A scroll bar when there are more slots in use than rows.
    const auto total = static_cast<int>(model.rows().size());

    if (total > kRows)
    {
        const auto halfRow = static_cast<float>(ll::kRowHeight) * 0.5f;
        const auto top = static_cast<float>(ll::kRowY[0]) - halfRow - oy;
        const auto bottom = static_cast<float>(ll::kRowY[kRows - 1]) + halfRow - oy;
        const auto x = static_cast<float>(ll::kDestX1) - ox + 5.0f;
        const auto span = bottom - top;
        const auto thumb = span * static_cast<float>(kRows) / static_cast<float>(total);
        const auto offset = (span - thumb) * static_cast<float>(firstRow) / static_cast<float>(total - kRows);

        g.setColour(t::c(t::colour::kPlateBorder));
        g.fillRoundedRectangle({ x, top, t::modmatrix::kScrollbarWidth, span }, 1.0f);
        g.setColour(t::c(t::colour::kAccentMid));
        g.fillRoundedRectangle({ x, top + offset, t::modmatrix::kScrollbarWidth, thumb }, 1.0f);
    }
}

} // namespace relic::gui
