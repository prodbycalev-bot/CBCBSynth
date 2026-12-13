#include "ModViews.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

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
} // namespace

// ------------------------------------------------------------------------------------ ModGraphView

ModGraphView::ModGraphView(ModRouting& routingToShow, layout::Box viewOrigin)
    : routing(routingToShow)
    , origin(viewOrigin)
{
    routing.addChangeListener(this);
    setTitle("Modulation matrix, node view");
    setInterceptsMouseClicks(false, false); // TODO(phase-3): drag cables and nodes (RELIC-015)
}

ModGraphView::~ModGraphView()
{
    routing.removeChangeListener(this);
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
                             const ModRouting::Node& node,
                             const juce::String& suffix,
                             bool inPort,
                             bool outPort,
                             bool hasChevron) const
{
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
    drawIcon(g, node.icon, iconArea, t::c(t::colour::kAccent), t::stroke::kCrisp);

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
    g.drawText(node.label, content, juce::Justification::centredLeft, true);

    if (suffix.isNotEmpty())
    {
        const auto labelWidth = juce::GlyphArrangement::getStringWidth(
            juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Control) }, node.label);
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
}

void ModGraphView::paint(juce::Graphics& g)
{
    // Cables under the nodes, so the pills sit on top of their ends as in the reference.
    for (const auto& r : routing.routes())
    {
        const auto from = sourcePort(r.source);
        const auto to = destinationPort(r.destination);

        if (r.op >= 0)
        {
            paint::glowStroke(
                g, cable(from, operatorInPort(r.op)), t::c(t::colour::kAccent), t::stroke::kCable);
            paint::glowStroke(
                g, cable(operatorOutPort(r.op), to), t::c(t::colour::kAccent), t::stroke::kCable);
        }
        else
        {
            paint::glowStroke(g, cable(from, to), t::c(t::colour::kAccent), t::stroke::kCable);
        }
    }

    const auto& sources = routing.sources();
    for (std::size_t i = 0; i < sources.size() && i < std::size(lc::kSourceY); ++i)
        paintNode(g,
                  pill(lc::kSourceX0, lc::kSourceX1, lc::kSourceY[i], origin),
                  sources[i],
                  {},
                  false,
                  true,
                  false);

    const auto& ops = routing.operators();
    for (std::size_t i = 0; i < ops.size() && i < std::size(lc::kOperatorY); ++i)
        paintNode(g,
                  pill(lc::kOperatorX0, lc::kOperatorX1, lc::kOperatorY[i], origin),
                  ops[i],
                  {},
                  true,
                  true,
                  false);

    const auto& dests = routing.destinations();
    for (std::size_t i = 0; i < dests.size() && i < std::size(lc::kDestY); ++i)
    {
        const auto index = static_cast<int>(i);
        const auto suffix = routing.hasRouteInto(index) ? percent(routing.amountInto(index)) : juce::String{};
        paintNode(
            g, pill(lc::kDestX0, lc::kDestX1, lc::kDestY[i], origin), dests[i], suffix, true, false, true);
    }
}

// ------------------------------------------------------------------------------------- ModListView

ModListView::ModListView(ModRouting& routingToShow, layout::Box viewOrigin)
    : routing(routingToShow)
    , origin(viewOrigin)
{
    routing.addChangeListener(this);
    setTitle("Modulation matrix, list view");
    setInterceptsMouseClicks(false, false); // TODO(phase-3): edit rows (RELIC-015)
}

ModListView::~ModListView()
{
    routing.removeChangeListener(this);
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

    const auto& routes = routing.routes();

    for (int row = 0; row < kRows; ++row)
    {
        const auto y = static_cast<float>(ll::kRowY[row]) - oy;
        const auto h = static_cast<float>(ll::kRowHeight);
        const auto* route =
            row < static_cast<int>(routes.size()) ? &routes[static_cast<std::size_t>(row)] : nullptr;

        g.setColour(t::c(t::colour::kText));
        g.setFont(juce::Font{ captionFont });
        g.drawText(
            juce::String(row + 1),
            juce::Rectangle<float>{ static_cast<float>(ll::kIndexX) - ox - 6.0f, y - h * 0.5f, 12.0f, h },
            juce::Justification::centred,
            false);

        const auto field = [&](int x0, int x1, const juce::String& text)
        {
            const juce::Rectangle<float> area{
                static_cast<float>(x0) - ox, y - h * 0.5f, static_cast<float>(x1 - x0), h
            };
            paint::controlPlate(g, area, false);
            g.setColour(t::c(t::colour::kText));
            g.setFont(juce::Font{ controlFont });
            g.drawText(text,
                       area.reduced(5.0f, 0.0f).withTrimmedRight(kChevron + 2.0f),
                       juce::Justification::centredLeft,
                       true);
            chevron(g, { area.getRight() - kChevron, area.getCentreY() }, t::c(t::colour::kText));
        };

        field(ll::kSourceX0,
              ll::kSourceX1,
              route != nullptr ? routing.sources()[static_cast<std::size_t>(route->source)].label : dash);
        field(ll::kDestX0,
              ll::kDestX1,
              route != nullptr ? routing.destinations()[static_cast<std::size_t>(route->destination)].label
                               : dash);

        // Amount: a bar in a well, the value printed above it.
        const juce::Rectangle<float> bar{ static_cast<float>(ll::kAmountX0) - ox,
                                          y + 1.0f,
                                          static_cast<float>(ll::kAmountX1 - ll::kAmountX0),
                                          6.0f };
        paint::well(g, bar, t::c(t::colour::kBgOuter), 2.0f);

        if (route != nullptr)
        {
            const auto fraction = std::clamp(std::fabs(route->amount), 0.0f, 1.0f);
            g.setColour(t::c(t::colour::kAccent));
            g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * fraction).reduced(0.5f), 2.0f);
        }

        g.setColour(t::c(t::colour::kText));
        g.setFont(juce::Font{ valueFont });
        const auto value =
            route != nullptr ? juce::String(route->amount >= 0.0f ? "+" : "") + juce::String(route->amount, 2)
                             : dash;
        g.drawText(value,
                   bar.withY(y - h * 0.5f - 1.0f).withHeight(h * 0.5f + 1.0f),
                   juce::Justification::centred,
                   false);
    }
}

} // namespace relic::gui
