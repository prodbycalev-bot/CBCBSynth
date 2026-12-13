#pragma once

#include "FilterCurve.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace relic::gui
{

/** The FILTER display's response plot: 20 Hz to 20 kHz across, +12 to -48 dB down (handoff,
    "Center"). Reads the model, cutoff and resonance through functions the owning panel supplies,
    which read them from the same bindings the knobs use. */
class FilterResponseView final : public juce::Component
{
public:
    struct Source
    {
        std::function<FilterModel()> model;
        std::function<float()> cutoffHz;
        std::function<float()> resonance; ///< normalised
    };

    static constexpr float kLowHz = 20.0f;
    static constexpr float kHighHz = 20000.0f;
    static constexpr float kTopDb = 12.0f;
    static constexpr float kBottomDb = -48.0f;
    static constexpr float kGridStepDb =
        12.0f; ///< graticule and axis-label spacing (handoff, "Filter display")
    static constexpr int kGridSteps = static_cast<int>((kTopDb - kBottomDb) / kGridStepDb);

    explicit FilterResponseView(Source source);

    void paint(juce::Graphics& g) override;

    /** Re-reads the source; repaints if the curve would change. */
    void refresh();

    [[nodiscard]] static float xForHz(float hz, float width) noexcept;
    [[nodiscard]] static float yForDb(float db, float height) noexcept;

private:
    Source source;
    FilterModel shownModel = FilterModel::Ladder24;
    float shownCutoff = 0.0f;
    float shownResonance = -1.0f;
};

} // namespace relic::gui
