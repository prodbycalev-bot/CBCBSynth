#pragma once

#include "Panel.h"
#include "display/AudioTap.h"
#include "display/FilterResponseView.h"
#include "display/ModViews.h"
#include "display/ScopeView.h"

namespace relic::gui
{

/** The glowing frame around the centre displays. Draws only the frame; the panels inside are
    siblings, so each repaints on its own. */
class CentreFrame final : public juce::Component
{
public:
    CentreFrame();
    void paint(juce::Graphics& g) override;
};

/** WAVEFORM (MIX): the scope with its SCOPE / FFT / PHASE tabs, TIME and AMP selectors and
    FREE / TRIG. All of those are view state, not parameters. */
class ScopePanel final : public Panel
{
public:
    explicit ScopePanel(ControlSet& set);

    [[nodiscard]] ScopeView& scope() noexcept { return view; }

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    ScopeView view;
    std::unique_ptr<FlatChoice> timeChoice, ampChoice;
};

/** The FILTER display: response plot, model dropdown and four small knobs bound to the same
    parameters as the FILTER panel's. */
class FilterDisplayPanel final : public Panel
{
public:
    explicit FilterDisplayPanel(ControlSet& set);

    /** Redraws the curve from the knobs, faded as far as they are: the curve of a filter with no
        parameters behind it must not look live. */
    void refresh()
    {
        response.setAlpha(cutoff->getAlpha());
        response.refresh();
    }

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    ChoiceBox* model = nullptr;
    RotaryKnob* cutoff = nullptr;
    RotaryKnob* resonance = nullptr;
    FilterResponseView response;
};

/** MODULATION MATRIX (NODE-BASED): the node graph and its toolbar. */
class ModGraphPanel final : public Panel
{
public:
    ModGraphPanel(ControlSet& set, ModMatrixModel& model, bool dim);

    [[nodiscard]] ModGraphView& view() noexcept { return graph; }

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    ModGraphView graph;
};

/** MOD MATRIX: the four-row list and its +, -, CLEAR, RANDOM, RESET buttons. */
class ModListPanel final : public Panel
{
public:
    ModListPanel(ControlSet& set, ModMatrixModel& model, bool dim);

    [[nodiscard]] ModListView& view() noexcept { return list; }

private:
    ModListView list;
};

} // namespace relic::gui
