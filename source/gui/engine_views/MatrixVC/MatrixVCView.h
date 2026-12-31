#pragma once

#include "EngineView.h"

namespace relic::gui
{

class RotaryKnob;
class PinMatrixGrid;
class StickPad;

/** Matrix VC's editor view (ADR-034, docs/DSP_NOTES/MatrixVC.md).

    Takes the left column (three oscillators, noise, ring modulator, instability, unison), the
    right column (diode filter and trapezoid envelope) and the filter display's place (the
    joystick). Its engine page is the 16 x 16 pin matrix: the patching, which is most of what this
    engine is. Every control binds to an `engine.matrixvc.*` or global parameter.
*/
class MatrixVCView final : public EngineView
{
public:
    [[nodiscard]] unsigned regions() const override { return kLeftColumn | kFilterDisplay | kRightColumn; }

    [[nodiscard]] std::vector<std::unique_ptr<juce::Component>> build(EngineViewContext& context) override;

    [[nodiscard]] std::unique_ptr<juce::Component> takePage() override { return std::move(page); }

    void poll() override;

    /** The pin grid, when the view was built with pins (null in tests without a processor). */
    [[nodiscard]] PinMatrixGrid* grid() const noexcept { return pinGrid; }

private:
    std::unique_ptr<juce::Component> page;
    PinMatrixGrid* pinGrid = nullptr;
    StickPad* stick = nullptr;
};

} // namespace relic::gui
