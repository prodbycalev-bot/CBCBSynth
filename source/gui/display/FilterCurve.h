#pragma once

namespace relic::gui
{

/** The filter models the FILTER section offers, in selector order (handoff, "Filter types"). */
enum class FilterModel
{
    Ladder24, ///< four-pole transistor ladder
    Snarl12,  ///< two-pole Sallen-Key
    Morph12,  ///< two-pole state-variable, low-pass output
    Ota24     ///< four-pole OTA cascade
};

/** Small-signal magnitude response, in dB, of the analogue prototype of each model.

    These are the transfer functions the DSP tests measure the real filters against
    (the filter tests under tests/dsp; docs/DSP_MEASUREMENTS.md), evaluated on the jw axis. The display
    draws the prototype, not a measurement: at the cutoffs the display shows, the TPT filters
    match it to within the tests' tolerances, and the nonlinear stages do not change the
    small-signal response.

    @param resonance  normalised 0..1, mapped to each model's feedback range below its
                      self-oscillation threshold (the display shows a peak, not an infinity)
*/
[[nodiscard]] float
filterMagnitudeDb(FilterModel model, float frequencyHz, float cutoffHz, float resonance) noexcept;

} // namespace relic::gui
