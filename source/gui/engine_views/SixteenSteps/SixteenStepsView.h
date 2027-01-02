#pragma once

#include "EngineView.h"

namespace relic::gui
{

class PinMatrixGrid;
class RotaryKnob;
class StepPatternEditor;
class PatternOverview;
class SixteenStepsPage;

/** Sixteen Steps' editor view (ADR-034, ADR-035, docs/DSP_NOTES/SixteenSteps.md).

    Takes the left column (three oscillators, noise, ring modulator, sample-and-hold), the right
    column (ladder filter, amplifier, two envelopes) and the filter display's place (an overview of
    the pattern with the sequencer's rate, length, gate and slew). Its engine page has two tabs:
    the 16 x 15 pin matrix and the step pattern with the sequencer's switches. Every control binds
    to an `engine.sixteensteps.*` parameter.
*/
class SixteenStepsView final : public EngineView
{
public:
    [[nodiscard]] unsigned regions() const override { return kLeftColumn | kFilterDisplay | kRightColumn; }

    [[nodiscard]] std::vector<std::unique_ptr<juce::Component>> build(EngineViewContext& context) override;

    [[nodiscard]] std::unique_ptr<juce::Component> takePage() override;

    void poll() override;

    /** The pin grid and the step editor, when the view was built with an engine behind it (null
        in tests without one). */
    [[nodiscard]] PinMatrixGrid* grid() const noexcept { return pinGrid; }

    [[nodiscard]] StepPatternEditor* steps() const noexcept { return stepEditor; }

    /** Shows the page's STEPS tab (true) or its PINS tab. */
    void showSteps(bool show);

    [[nodiscard]] bool stepsShown() const noexcept;

private:
    std::unique_ptr<juce::Component> page;
    SixteenStepsPage* pagePanel = nullptr;
    PinMatrixGrid* pinGrid = nullptr;
    StepPatternEditor* stepEditor = nullptr;
    PatternOverview* overview = nullptr;
    RotaryKnob* lengthKnob = nullptr;
};

} // namespace relic::gui
