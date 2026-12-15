#include "Envelope.h"

#include "core/util/Denormals.h"

#include <algorithm>
#include <bit>
#include <climits>
#include <cmath>
#include <cstdint>

namespace relic::dsp
{

namespace
{

/** Longest segment accepted, in seconds. Ten minutes covers any musical use and keeps sample
    counts well inside int at 192 kHz (115 million).
*/
constexpr float kMaxSeconds = 600.0f;

/** Bitwise float comparison: settings arrive per block and are usually identical to the last
    ones; this tells "unchanged" without a float-equality comparison (-Wfloat-equal).
*/
bool same(float a, float b) noexcept
{
    return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b);
}

bool sameSettings(const EnvelopeParams& a, const EnvelopeParams& b) noexcept
{
    return same(a.delay, b.delay) && same(a.attack, b.attack) && same(a.hold, b.hold) &&
           same(a.decay, b.decay) && same(a.sustain, b.sustain) && same(a.release, b.release) &&
           same(a.startLevel, b.startLevel) && same(a.peakLevel, b.peakLevel) &&
           same(a.endLevel, b.endLevel) && same(a.attackCurve, b.attackCurve) &&
           same(a.decayCurve, b.decayCurve) && same(a.releaseCurve, b.releaseCurve) &&
           a.retriggerFromStart == b.retriggerFromStart && a.trapezoid == b.trapezoid && a.loop == b.loop &&
           same(a.off, b.off);
}

bool timed(Envelope::Stage stage) noexcept
{
    return stage != Envelope::Stage::Idle && stage != Envelope::Stage::Sustain;
}

} // namespace

double Envelope::curveSharpness(float curve) noexcept
{
    return static_cast<double>(std::clamp(curve, -1.0f, 1.0f)) * kMaxCurveSharpness;
}

double Envelope::shape(double k, double x) noexcept
{
    x = std::clamp(x, 0.0, 1.0);

    if (std::fabs(k) < kLinearThreshold)
        return x;

    return (1.0 - std::exp(-k * x)) / (1.0 - std::exp(-k));
}

void Envelope::prepare(double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    reset();
}

void Envelope::setParams(const EnvelopeParams& next) noexcept
{
    if (sameSettings(next, settings))
        return;

    settings = next;
    dirty = true;
}

void Envelope::reset() noexcept
{
    current = Stage::Idle;
    level = static_cast<double>(settings.startLevel);
    remaining = 0;
    length = 0;
    dirty = true;
}

int Envelope::samplesFor(float seconds) const noexcept
{
    const auto clamped = static_cast<double>(std::clamp(seconds, 0.0f, kMaxSeconds));
    return static_cast<int>(std::lround(clamped * sampleRate));
}

void Envelope::gateOn() noexcept
{
    if (dirty)
        configure();

    if (settings.retriggerFromStart)
        level = static_cast<double>(settings.startLevel);

    enter(Stage::Delay);
}

void Envelope::gateOff() noexcept
{
    if (settings.trapezoid || current == Stage::Idle || current == Stage::Release)
        return;

    if (dirty)
        configure();

    enter(Stage::Release);
}

namespace
{

Envelope::Stage following(Envelope::Stage stage, const EnvelopeParams& p) noexcept
{
    using S = Envelope::Stage;
    switch (stage)
    {
    case S::Delay: return S::Attack;
    case S::Attack: return S::Hold;
    case S::Hold: return S::Decay;
    case S::Decay: return p.trapezoid ? S::Off : S::Sustain;
    case S::Off: return p.loop ? S::Attack : S::Idle;
    case S::Release: return S::Idle;
    case S::Sustain:
    case S::Idle: return stage;
    }
    return S::Idle;
}

} // namespace

void Envelope::enter(Stage stage) noexcept
{
    // A zero-length segment finishes on entry, so the next one starts in the same sample. Bounded:
    // there are six timed stages, and a looping trapezoid's Off always lasts at least a sample.
    constexpr int kMaxTransitions = 8;

    for (int i = 0; i < kMaxTransitions; ++i)
    {
        current = stage;
        curved = false;
        step = 0.0;
        end = level;

        switch (stage)
        {
        case Stage::Idle:
        case Stage::Sustain: remaining = 0; return;

        case Stage::Delay: remaining = samplesFor(settings.delay); break;
        case Stage::Hold: remaining = samplesFor(settings.hold); break;

        case Stage::Off:
            // Looping needs a gap of at least one sample, or attack..off could all be zero long.
            remaining = std::max(settings.loop ? 1 : 0, samplesFor(settings.off));
            break;

        case Stage::Attack: attackSegment(); break;

        case Stage::Decay:
            relativeSegment(static_cast<double>(settings.trapezoid ? settings.endLevel : settings.sustain),
                            samplesFor(settings.decay),
                            curveSharpness(settings.decayCurve));
            break;

        case Stage::Release:
            relativeSegment(static_cast<double>(settings.endLevel),
                            samplesFor(settings.release),
                            curveSharpness(settings.releaseCurve));
            break;
        }

        if (stage != Stage::Attack)
            length = remaining;

        if (remaining > 0)
            return;

        level = end;
        stage = following(stage, settings);
    }
}

void Envelope::relativeSegment(double endLevel, int samples, double k) noexcept
{
    end = endLevel;
    remaining = std::max(0, samples);

    if (remaining == 0)
        return;

    const auto distance = endLevel - level;

    if (std::fabs(k) < kLinearThreshold)
    {
        curved = false;
        step = distance / remaining;
        return;
    }

    // An RC toward a target beyond the end, scaled so it arrives at the end after `remaining`
    // samples: level(n) = target + (start - target) * c^n, with c^remaining = e^-k.
    curved = true;
    coefficient = std::exp(-k / remaining);
    target = level + distance / (1.0 - std::exp(-k));
}

void Envelope::attackSegment() noexcept
{
    const auto start = static_cast<double>(settings.startLevel);
    const auto peak = static_cast<double>(settings.peakLevel);
    const auto fullLength = samplesFor(settings.attack);
    const auto span = peak - start;

    end = peak;
    length = fullLength;

    // Already at or beyond the peak, in the attack's direction: there is nothing to climb, and
    // jumping back to the peak would step the output. Hand over to hold and decay from here.
    if ((peak - level) * span <= 0.0 && std::fabs(span) > 0.0)
    {
        end = level;
        remaining = 0;
        return;
    }

    if (fullLength == 0 || std::fabs(span) < kLinearThreshold)
    {
        relativeSegment(peak, fullLength, 0.0);
        return;
    }

    const auto k = curveSharpness(settings.attackCurve);
    double samplesToPeak = 0.0;

    if (std::fabs(k) < kLinearThreshold)
    {
        curved = false;
        step = span / fullLength;
        samplesToPeak = (peak - level) / step;
    }
    else
    {
        // The full attack from startLevel, as an RC: the same rate applies from wherever the
        // level is now, so only the number of samples left depends on it.
        curved = true;
        coefficient = std::exp(-k / fullLength);
        target = start + span / (1.0 - std::exp(-k));
        const auto ratio = (peak - target) / (level - target);

        if (ratio > 0.0)
            samplesToPeak = std::log(ratio) / std::log(coefficient);
        else
        {
            // The level is behind the curve's own target (possible only for k < 0, entered from
            // below the start): the RC would run away from the peak. Go straight to it instead,
            // at the attack's average rate.
            relativeSegment(
                peak, static_cast<int>(std::ceil(fullLength * std::fabs((peak - level) / span))), 0.0);
            return;
        }
    }

    constexpr auto kMaxSamples = static_cast<double>(INT_MAX / 2);
    remaining = static_cast<int>(std::ceil(std::clamp(samplesToPeak, 0.0, kMaxSamples) - 1.0e-9));
}

void Envelope::configure() noexcept
{
    dirty = false;

    // The rate sustain follows a changing sustain level at: the decay's RC rate, the one that
    // covers 60 dB of distance in the decay time.
    const auto decaySamples = std::max(1, samplesFor(settings.decay));
    sustainCoefficient = std::exp(-kMaxCurveSharpness / decaySamples);

    if (!timed(current) || length == 0)
        return;

    // Carry on from the current level, keeping the fraction of the segment already done.
    const auto progress = 1.0 - static_cast<double>(remaining) / static_cast<double>(length);
    const auto remainingFor = [progress](int fullLength)
    { return static_cast<int>(std::lround((1.0 - progress) * fullLength)); };

    switch (current)
    {
    case Stage::Attack: attackSegment(); return;

    case Stage::Decay:
    case Stage::Release:
    {
        const auto isDecay = current == Stage::Decay;
        const auto fullLength = samplesFor(isDecay ? settings.decay : settings.release);
        const auto left = remainingFor(fullLength);
        const auto k = curveSharpness(isDecay ? settings.decayCurve : settings.releaseCurve);
        const auto endLevel = isDecay && !settings.trapezoid ? settings.sustain : settings.endLevel;

        // Same per-sample RC rate as the full segment: exponent k over fullLength samples is
        // k * left / fullLength over the samples that are left.
        const auto partK = fullLength > 0 ? k * left / fullLength : 0.0;
        relativeSegment(static_cast<double>(endLevel), left, partK);
        length = fullLength;
        break;
    }

    case Stage::Delay:
    case Stage::Hold:
    case Stage::Off:
    {
        auto seconds = settings.off;
        if (current == Stage::Delay)
            seconds = settings.delay;
        else if (current == Stage::Hold)
            seconds = settings.hold;
        length = samplesFor(seconds);
        remaining = remainingFor(length);
        break;
    }

    case Stage::Idle:
    case Stage::Sustain: return;
    }

    if (remaining == 0)
        advance();
}

float Envelope::nextSample() noexcept
{
    if (dirty)
        configure();

    switch (current)
    {
    case Stage::Idle: break;

    case Stage::Sustain:
    {
        const auto sustain = static_cast<double>(settings.sustain);
        level = sustain + flushDenormal((level - sustain) * sustainCoefficient);
        break;
    }

    case Stage::Delay:
    case Stage::Attack:
    case Stage::Hold:
    case Stage::Decay:
    case Stage::Release:
    case Stage::Off:
        if (curved)
            level = target + (level - target) * coefficient;
        else
            level += step;

        if (--remaining <= 0)
            advance();
        break;
    }

    return static_cast<float>(level);
}

void Envelope::process(std::span<float> output) noexcept
{
    for (auto& sample : output)
        sample = nextSample();
}

void Envelope::advance() noexcept
{
    level = end;
    enter(following(current, settings));
}

} // namespace relic::dsp
