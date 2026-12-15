#pragma once

#include <cstdint>
#include <span>

namespace relic::dsp
{

/** Envelope settings. Times are in seconds, levels are unitless (usually 0..1; bipolar is fine).

    ADSR is the DAHDSR with zero delay and hold, so there is no separate mode for it. The three
    levels beyond sustain express the CS-80-style shape (start at an initial level, rise to an
    attack level, settle, return) without a CS-80 special case; which values Dream80 uses is in its
    DSP notes (Phase 4).
*/
struct EnvelopeParams
{
    float delay = 0.0f;
    float attack = 0.005f;
    float hold = 0.0f;
    float decay = 0.3f;
    float sustain = 0.7f;
    float release = 0.3f;

    /** Where the attack is measured from, and where a retrigger restarts if retriggerFromStart. */
    float startLevel = 0.0f;
    /** The attack's target. */
    float peakLevel = 1.0f;
    /** Where the release (and the trapezoid's decay) ends. */
    float endLevel = 0.0f;

    /** Segment shapes, -1..+1. 0 is a straight line; +1 is an RC curve that covers 99.9% of the
        distance (60 dB) in the segment's time, then meets its end; negative values bend the other
        way. See Envelope::curveSharpness().
    */
    float attackCurve = 0.2f;
    float decayCurve = 1.0f;
    float releaseCurve = 1.0f;

    /** False (default): a new gate continues from the current level, as an analog envelope does.
        True: it restarts from startLevel, which steps the output if it was elsewhere.
    */
    bool retriggerFromStart = false;

    /** Trapezoid mode (VCS3-style): a gate starts attack -> hold ("on") -> decay to endLevel ->
        off, the end of the gate is ignored, and if `loop` the cycle repeats after `off` seconds.
    */
    bool trapezoid = false;
    bool loop = false;
    float off = 0.0f;
};

/** An analog-style envelope generator: DAHDSR with RC curves, and a trapezoid mode.

    Timing semantics (ADR-021), chosen to match how an RC envelope behaves:
      - Attack runs at a fixed rate. Its curve is a capacitor charging from startLevel toward a
        target beyond peakLevel, and the segment ends where it reaches the peak. Started from a
        level nearer the peak (a legato retrigger, or a gate during release), it takes less time.
      - Decay and release take their set time from wherever they start, as an RC discharging toward
        a target does: the time constant does not depend on the distance.
      - Sustain follows changes of the sustain level with the decay's RC rate, not with a step.
    Every segment lands exactly on its end level at the end of its time: the curve is scaled so
    it meets the end rather than approaching it forever, so there is no final snap.

    Settings may change at any time (per block, from the mod matrix). The current segment carries
    on from the current level with the new settings, so a change never steps the output; time
    already spent counts, so modulating a time does not restart its segment.

    Real-time: no allocation, no locks, bounded work per sample. State is double so that a long
    segment at a high sample rate still lands where it should.
*/
class Envelope
{
public:
    enum class Stage : std::uint8_t
    {
        Idle,
        Delay,
        Attack,
        Hold,
        Decay,
        Sustain,
        Release,
        Off // trapezoid: waiting between cycles
    };

    /** The curve parameter at +/-1, as the RC exponent: e^-k = 1/1000 is the 60 dB point. */
    static constexpr double kMaxCurveSharpness = 6.907755278982137; // ln(1000)

    /** Below this |k| a segment is treated as a straight line (the curved form divides by 1 - e^-k). */
    static constexpr double kLinearThreshold = 1.0e-4;

    void prepare(double sampleRate) noexcept;

    /** Takes effect at the next sample, continuing from the current level. */
    void setParams(const EnvelopeParams& next) noexcept;

    [[nodiscard]] const EnvelopeParams& params() const noexcept { return settings; }

    void gateOn() noexcept;
    void gateOff() noexcept;

    /** Idle at startLevel. */
    void reset() noexcept;

    [[nodiscard]] float nextSample() noexcept;
    void process(std::span<float> output) noexcept;

    [[nodiscard]] Stage stage() const noexcept { return current; }

    [[nodiscard]] bool active() const noexcept { return current != Stage::Idle; }

    [[nodiscard]] float value() const noexcept { return static_cast<float>(level); }

    /** The RC exponent for a curve setting: k = curve * ln(1000). */
    [[nodiscard]] static double curveSharpness(float curve) noexcept;

    /** The normalised shape of a segment with exponent k: position 0..1 in time to 0..1 in
        distance. Exposed so tests and the GUI's envelope editor draw exactly what plays.
    */
    [[nodiscard]] static double shape(double k, double x) noexcept;

private:
    void enter(Stage stage) noexcept;
    void configure() noexcept;
    void advance() noexcept;
    [[nodiscard]] int samplesFor(float seconds) const noexcept;

    /** A segment from `level` to `end` lasting `samples`, shape k (decay, release). */
    void relativeSegment(double end, int samples, double k) noexcept;
    /** The attack: fixed rate from startLevel toward peakLevel, entered at the current level. */
    void attackSegment() noexcept;

    double sampleRate = 48000.0;
    EnvelopeParams settings;
    bool dirty = true;

    Stage current = Stage::Idle;
    double level = 0.0;

    // The running segment: level <- target + (level - target) * coefficient, or level += step.
    double target = 0.0;
    double coefficient = 1.0;
    double step = 0.0;
    bool curved = false;
    double end = 0.0;
    int remaining = 0;
    int length = 0; // the segment's full length in samples, for keeping progress across changes

    double sustainCoefficient = 0.0;
};

} // namespace relic::dsp
