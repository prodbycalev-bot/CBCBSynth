#include "CentrePanels.h"

#include "ControlCatalogue.h"
#include "theme/Paint.h"
#include "theme/Tokens.h"

#include <cmath>

namespace relic::gui
{

namespace t = tokens;
namespace cat = catalogue;
namespace L = layout;
namespace C = layout::centre;

namespace
{
/** Cutoff shown for a normalised position while the control has no parameter: the reference's
    20 Hz - 20 kHz logarithmic sweep. Once bound, the parameter's own range is used instead. */
float designCutoffHz(float normalised) noexcept
{
    return FilterResponseView::kLowHz * std::pow(FilterResponseView::kHighHz / FilterResponseView::kLowHz,
                                                 std::clamp(normalised, 0.0f, 1.0f));
}

void displayTitle(juce::Graphics& g,
                  const juce::Component& c,
                  juce::Point<int> at,
                  const juce::String& title,
                  const juce::String& suffix)
{
    const auto font = RelicLookAndFeel::fontFor(c, TextStyle::DisplayTitle);
    const auto width =
        juce::GlyphArrangement::getStringWidth(juce::Font{ font }, title) * (1.0f + font.getKerningFactor());
    const auto y = static_cast<float>(at.y) - font.getHeight() * 0.6f;

    g.setColour(t::c(t::colour::kText));
    paint::trackedText(g,
                       title,
                       { static_cast<float>(at.x), y, width + 4.0f, font.getHeight() * 1.2f },
                       font,
                       font.getKerningFactor(),
                       juce::Justification::centredLeft);

    if (suffix.isNotEmpty())
    {
        const auto small = RelicLookAndFeel::fontFor(c, TextStyle::Caption);
        g.setFont(juce::Font{ small });
        g.drawText(suffix,
                   juce::Rectangle<float>{
                       static_cast<float>(at.x) + width + 6.0f, y, 200.0f, font.getHeight() * 1.2f },
                   juce::Justification::centredLeft,
                   false);
    }
}
} // namespace

// ------------------------------------------------------------------------------------- CentreFrame

CentreFrame::CentreFrame()
{
    setBounds(C::kFrame.rect());
    setInterceptsMouseClicks(false, false);
}

void CentreFrame::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat().reduced(3.0f);
    paint::well(g, bounds, t::c(t::colour::kPanelDeep), t::radius::kFrame);

    juce::Path rim;
    rim.addRoundedRectangle(bounds, t::radius::kFrame);
    paint::glowStroke(g, rim, t::c(t::colour::kAccentMid), t::stroke::kCrisp);
}

// -------------------------------------------------------------------------------------- ScopePanel

ScopePanel::ScopePanel(ControlSet& set)
    : Panel(C::kScopePanel, {}, 0, false)
{
    view.setBounds(C::kScopeScreen.in(box()));
    addAndMakeVisible(view);

    segmented(set,
              std::make_unique<SegmentedControl>(cat::kScopeMode,
                                                 juce::StringArray{ "SCOPE", "FFT", "PHASE" },
                                                 SegmentedControl::Orientation::Horizontal,
                                                 [this](int index)
                                                 { view.setMode(static_cast<ScopeView::Mode>(index)); }),
              C::kScopeTabs);

    segmented(set,
              std::make_unique<SegmentedControl>(cat::kScopeTrigger,
                                                 juce::StringArray{ "FREE", "TRIG" },
                                                 SegmentedControl::Orientation::Horizontal,
                                                 [this](int index) { view.setTriggered(index == 1); }),
              C::kScopeMode);

    juce::StringArray times;
    juce::StringArray amps;
    for (const auto ms : ScopeView::kTimeChoicesMs)
        times.add(juce::String(ms, 1) + " ms/div");
    for (const auto amp : ScopeView::kAmpChoices)
        amps.add(juce::String(amp, amp < 1.0f ? 2 : 1) + " V/div");

    timeChoice = std::make_unique<FlatChoice>(
        "TIME", times, ScopeView::kDefaultTime, [this](int index) { view.setTimeChoice(index); });
    ampChoice = std::make_unique<FlatChoice>(
        "AMP", amps, ScopeView::kDefaultAmp, [this](int index) { view.setAmpChoice(index); });
    timeChoice->setBounds(C::kScopeTime.in(box()));
    ampChoice->setBounds(C::kScopeAmp.in(box()));
    addAndMakeVisible(*timeChoice);
    addAndMakeVisible(*ampChoice);
}

void ScopePanel::paintDecorations(juce::Graphics& g)
{
    paint::well(g, getLocalBounds().toFloat(), t::c(t::colour::kPanel), t::radius::kPanel);
    displayTitle(g, *this, C::kScopeTitle.in(box()), "WAVEFORM", "(MIX)");
}

// ------------------------------------------------------------------------------ FilterDisplayPanel

FilterDisplayPanel::FilterDisplayPanel(ControlSet& set)
    : Panel(C::kFilterPanel, {}, 0, false)
    , response(FilterResponseView::Source{
          [this] {
              return model != nullptr ? static_cast<FilterModel>(model->binding().stepIndex())
                                      : FilterModel::Ladder24;
          },
          [this]
          {
              if (cutoff == nullptr)
                  return designCutoffHz(cat::kDisplayCutoff.designValue);
              const auto& b = cutoff->binding();
              if (const auto* spec = b.spec())
                  return spec->range.fromNormalised(b.value());
              return designCutoffHz(b.value());
          },
          [this] { return resonance != nullptr ? resonance->binding().value() : 0.0f; } })
{
    model = &choice(set, cat::kDisplayModel, "Ladder LP 24 dB", C::kFilterModel);

    const KnobLook look{ C::kFilterKnobRadius, {}, {}, false, true, true };
    cutoff = &knob(set, cat::kDisplayCutoff, look, C::kFilterCutoff, C::kFilterCutoff.y - 24);
    resonance = &knob(set, cat::kDisplayRes, look, C::kFilterRes, C::kFilterRes.y - 24);
    knob(set, cat::kDisplayDrive, look, C::kFilterDrive, C::kFilterDrive.y - 24);
    knob(set, cat::kDisplayKey, look, C::kFilterKey, C::kFilterKey.y - 24);

    response.setBounds(C::kFilterGraph.in(box()));
    addAndMakeVisible(response);
}

void FilterDisplayPanel::paintDecorations(juce::Graphics& g)
{
    paint::well(g, getLocalBounds().toFloat(), t::c(t::colour::kPanel), t::radius::kPanel);
    displayTitle(g, *this, C::kFilterTitle.in(box()), "FILTER", {});

    // Axis labels: dB down the left, Hz along the bottom.
    const auto graph = C::kFilterGraph.in(box()).toFloat();
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Scale);
    g.setFont(juce::Font{ font });
    g.setColour(t::c(t::colour::kText));

    for (int step = 0; step <= FilterResponseView::kGridSteps; ++step)
    {
        const auto db =
            FilterResponseView::kTopDb - FilterResponseView::kGridStepDb * static_cast<float>(step);
        const auto y = graph.getY() + FilterResponseView::yForDb(db, graph.getHeight());
        g.drawText((db > 0.0f ? "+" : "") + juce::String(juce::roundToInt(db)),
                   juce::Rectangle<float>{
                       static_cast<float>(C::kFilterDbLabelX - box().x) - 8.0f, y - 5.0f, 24.0f, 10.0f },
                   juce::Justification::centredRight,
                   false);
    }

    const std::pair<float, const char*> marks[] = {
        { 20.0f, "20" },   { 50.0f, "50" },   { 100.0f, "100" }, { 200.0f, "200" },   { 500.0f, "500" },
        { 1000.0f, "1k" }, { 2000.0f, "2k" }, { 5000.0f, "5k" }, { 10000.0f, "10k" }, { 20000.0f, "20k" }
    };
    for (const auto& [hz, text] : marks)
    {
        const auto x = graph.getX() + FilterResponseView::xForHz(hz, graph.getWidth());
        g.drawText(text,
                   juce::Rectangle<float>{
                       x - 12.0f, static_cast<float>(C::kFilterHzLabelY - box().y) - 5.0f, 24.0f, 10.0f },
                   juce::Justification::centred,
                   false);
    }

    g.drawText(
        "Hz",
        juce::Rectangle<float>{
            graph.getRight() + 6.0f, static_cast<float>(C::kFilterHzLabelY - box().y) - 5.0f, 20.0f, 10.0f },
        juce::Justification::centredLeft,
        false);
}

// ----------------------------------------------------------------------------------- ModGraphPanel

ModGraphPanel::ModGraphPanel(ControlSet& set, ModMatrixModel& model, bool dim)
    : Panel(C::kModPanel, {}, 0, false)
    , graph(model, C::kModPanel)
{
    graph.setBounds(getLocalBounds());
    graph.setAlpha(model.isLive() || !dim ? 1.0f : t::alpha::kUnbound);
    addAndMakeVisible(graph);

    const auto live = model.isLive();
    const auto undimmed = [dim](juce::Component& b)
    {
        if (!dim)
            b.setAlpha(1.0f);
    };

    undimmed(liveAction<IconButton>(
        set,
        "mod.graph.add",
        C::kModTools[0],
        live,
        [&model] { (void)model.addRow(); },
        "mod.graph.add",
        Icon::Plus));

    // TODO(phase-5): a list/graph toggle and loading routings from presets (RELIC-015, Phase 7).
    undimmed(action<IconButton>(
        set, "mod.graph.list", C::kModTools[1], juce::String("mod.graph.list"), Icon::List));
    undimmed(action<IconButton>(
        set, "mod.graph.load", C::kModTools[2], juce::String("mod.graph.load"), Icon::Load));

    undimmed(liveAction<IconButton>(
        set,
        "mod.graph.delete",
        C::kModTools[3],
        live,
        [&model] { model.clearAll(); },
        "mod.graph.delete",
        Icon::Trash));
}

void ModGraphPanel::paintDecorations(juce::Graphics& g)
{
    paint::well(g, getLocalBounds().toFloat(), t::c(t::colour::kPanelDeep), t::radius::kPanel);
    displayTitle(g, *this, C::kModTitle.in(box()), "MODULATION MATRIX", "(NODE-BASED)");

    for (const auto& tool : C::kModTools)
        paint::controlPlate(g, tool.in(box()).toFloat(), false);
}

// ------------------------------------------------------------------------------------ ModListPanel

ModListPanel::ModListPanel(ControlSet& set, ModMatrixModel& model, bool dim)
    : Panel(L::modlist::kPanel, "MOD MATRIX", L::modlist::kPanel.y + 13)
    , list(model, L::modlist::kPanel)
{
    namespace m = L::modlist;

    list.setBounds(getLocalBounds());
    list.setAlpha(model.isLive() || !dim ? 1.0f : t::alpha::kUnbound);
    addAndMakeVisible(list);

    auto& rows = list;
    const auto add = [&model, &rows]
    {
        const auto slot = model.addRow();

        if (slot >= 0)
        {
            rows.select(slot);
            rows.scrollTo(static_cast<int>(model.rows().size()));
        }
    };

    // "-" removes the selected row, or the last one when none is selected.
    const auto remove = [&model, &rows]
    {
        auto slot = rows.selectedSlot();

        if (slot < 0 && !model.rows().empty())
            slot = model.rows().back();

        if (slot >= 0)
            model.clearSlot(slot);
    };

    const auto random = [&model]
    {
        juce::Random generator;
        model.randomiseAmounts(generator);
    };

    const std::tuple<const char*, const char*, L::Box, std::function<void()>> buttons[] = {
        { "mod.list.add", "+", m::kAdd, add },
        { "mod.list.remove", "-", m::kRemoveRow, remove },
        { "mod.list.clear", "CLEAR", m::kClear, [&model] { model.clearAll(); } },
        { "mod.list.random", "RANDOM", m::kRandom, random },
        { "mod.list.reset", "RESET", m::kReset, [&model] { model.resetShaping(); } }
    };
    for (const auto& [key, text, where, onClick] : buttons)
    {
        auto& b = liveAction<PlateButton>(set, key, where, model.isLive(), onClick, juce::String(text));
        if (!dim)
            b.setAlpha(1.0f);
    }
}

} // namespace relic::gui
