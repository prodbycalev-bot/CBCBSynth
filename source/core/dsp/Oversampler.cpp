#include "Oversampler.h"

#include "core/util/Denormals.h"

#include <juce_dsp/juce_dsp.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>

namespace relic::dsp
{

/** One 2x halfband stage, used both ways: up() doubles the rate, down() halves it.

    Up and down keep separate state per channel. Virtual dispatch happens once per stage per block,
    never per sample (CLAUDE.md rule 6).
*/
class HalfbandStage
{
public:
    HalfbandStage() = default;
    virtual ~HalfbandStage() = default;
    HalfbandStage(const HalfbandStage&) = delete;
    HalfbandStage& operator=(const HalfbandStage&) = delete;
    HalfbandStage(HalfbandStage&&) = delete;
    HalfbandStage& operator=(HalfbandStage&&) = delete;

    /** input: n samples at the low rate; output: 2n samples at the high rate. */
    virtual void up(int channel, const float* input, int n, float* output) noexcept = 0;

    /** input: 2n samples at the high rate; output: n samples at the low rate. */
    virtual void down(int channel, const float* input, int n, float* output) noexcept = 0;

    virtual void reset() noexcept = 0;

    /** Delay in samples at this stage's high rate, per direction, at low frequency. */
    [[nodiscard]] virtual double delayHighRate() const noexcept = 0;
};

namespace
{

/** Polyphase IIR halfband: two parallel chains of first-order allpasses running at the low rate.

    H(z) = 0.5 * (A0(z^2) + z^-1 * A1(z^2)), each Ai a cascade of (a + z^-1) / (1 + a z^-1) at the
    low rate. The coefficients come from FilterDesign::designIIRLowpassHalfBandPolyphaseAllpassMethod,
    whose directPath holds A0 and whose delayedPath holds the z^-1 followed by A1.
*/
class IirHalfband final : public HalfbandStage
{
public:
    IirHalfband(int numChannels, float transitionWidth, float stopbandDb)
    {
        const auto structure = juce::dsp::FilterDesign<float>::designIIRLowpassHalfBandPolyphaseAllpassMethod(
            transitionWidth, stopbandDb);

        for (int i = 0; i < structure.directPath.size(); ++i)
            direct.push_back(structure.directPath.getObjectPointer(i)->coefficients[0]);

        // delayedPath[0] is the pure delay; the allpasses follow it.
        for (int i = 1; i < structure.delayedPath.size(); ++i)
            delayed.push_back(structure.delayedPath.getObjectPointer(i)->coefficients[0]);

        const auto perChannel = direct.size() + delayed.size();
        upState.assign(static_cast<std::size_t>(numChannels) * perChannel, 0.0f);
        downState.assign(static_cast<std::size_t>(numChannels) * perChannel, 0.0f);
        downDelay.assign(static_cast<std::size_t>(numChannels), 0.0f);

        delay = groupDelayAtDc();
    }

    void up(int channel, const float* input, int n, float* output) noexcept override
    {
        auto* state = stateFor(upState, channel);

        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
        {
            output[2 * i] = runChain(direct, state, input[i]);
            output[2 * i + 1] = runChain(delayed, state + direct.size(), input[i]);
        }
    }

    void down(int channel, const float* input, int n, float* output) noexcept override
    {
        auto* state = stateFor(downState, channel);
        auto& held = downDelay[static_cast<std::size_t>(channel)];

        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
        {
            const auto directOut = runChain(direct, state, input[2 * i]);
            output[i] = 0.5f * (directOut + held);
            held = runChain(delayed, state + direct.size(), input[2 * i + 1]);
        }
    }

    void reset() noexcept override
    {
        std::ranges::fill(upState, 0.0f);
        std::ranges::fill(downState, 0.0f);
        std::ranges::fill(downDelay, 0.0f);
    }

    [[nodiscard]] double delayHighRate() const noexcept override { return delay; }

private:
    [[nodiscard]] float* stateFor(std::vector<float>& state, int channel) noexcept
    {
        return state.data() + static_cast<std::size_t>(channel) * (direct.size() + delayed.size());
    }

    /** One chain of first-order allpasses, state held as the transposed direct form II register.
        Each register is flushed: an allpass rings at the same level as its input, so after a
        signal stops the registers decay toward the denormal range (CLAUDE.md rule 8).
    */
    static float runChain(const std::vector<float>& alphas, float* state, float x) noexcept
    {
        for (std::size_t n = 0; n < alphas.size(); ++n)
        {
            const auto y = alphas[n] * x + state[n];
            state[n] = flushDenormal(x - alphas[n] * y);
            x = y;
        }

        return x;
    }

    /** -d(phase)/d(omega) at DC of the full halfband response, in high-rate samples. */
    [[nodiscard]] double groupDelayAtDc() const
    {
        const auto phaseAt = [this](double omega)
        {
            const auto z2inv = std::polar(1.0, -2.0 * omega); // z^-2 at the high rate
            const auto chain = [&](const std::vector<float>& alphas)
            {
                std::complex<double> h{ 1.0, 0.0 };
                for (const auto a : alphas)
                    h *= (static_cast<double>(a) + z2inv) / (1.0 + static_cast<double>(a) * z2inv);
                return h;
            };
            const auto h = 0.5 * (chain(direct) + std::polar(1.0, -omega) * chain(delayed));
            return std::arg(h);
        };

        // A small step either side of a small frequency: the phase is smooth there.
        constexpr double kOmega = 1.0e-3;
        constexpr double kStep = 1.0e-5;
        return -(phaseAt(kOmega + kStep) - phaseAt(kOmega - kStep)) / (2.0 * kStep);
    }

    std::vector<float> direct, delayed;
    std::vector<float> upState, downState, downDelay;
    double delay = 0.0;
};

/** Linear-phase FIR halfband from FilterDesign::designFIRLowpassHalfBandEquirippleMethod.

    Odd length N, symmetric, so the delay is exactly D = (N - 1) / 2 high-rate samples at every
    frequency. A halfband has every other tap zero apart from the centre; only the nonzero taps are
    kept, which halves the work.

    down() keeps the filter output at even high-rate positions, so host sample n is output 2n.
    up() is the polyphase form of zero-stuffing followed by the filter (gain 2 for the stuffing).
*/
class FirHalfband final : public HalfbandStage
{
public:
    FirHalfband(int numChannels, float transitionWidth, float stopbandDb)
    {
        const auto coefficients = juce::dsp::FilterDesign<float>::designFIRLowpassHalfBandEquirippleMethod(
            transitionWidth, stopbandDb);

        const auto* taps = coefficients->getRawCoefficients();
        length = static_cast<int>(coefficients->getFilterOrder()) + 1;
        delay = 0.5 * static_cast<double>(length - 1);

        // A tap below this is a zero of the halfband structure, not a design value: the designer
        // computes them as exact zeros, and anything this small contributes below -200 dB.
        constexpr float kZeroTap = 1.0e-10f;

        for (int i = 0; i < length; ++i)
        {
            const auto tap = taps[i];
            if (std::fabs(tap) < kZeroTap)
                continue;

            nonzero.push_back({ i, tap });
            // Polyphase split for up(): output 2n + p uses taps i with i % 2 == p, applied to
            // input n - i / 2, times 2 to make up for the zeros the stuffing inserted.
            phases[static_cast<std::size_t>(i % 2)].push_back({ i / 2, 2.0f * tap });
        }

        // Doubled ring buffers so a window of the last `size` samples is always contiguous.
        downHistory = length;
        upHistory = (length + 1) / 2;
        downRing.assign(static_cast<std::size_t>(numChannels) * 2U * static_cast<std::size_t>(downHistory),
                        0.0f);
        upRing.assign(static_cast<std::size_t>(numChannels) * 2U * static_cast<std::size_t>(upHistory), 0.0f);
        downWrite.assign(static_cast<std::size_t>(numChannels), 0);
        upWrite.assign(static_cast<std::size_t>(numChannels), 0);
    }

    void up(int channel, const float* input, int n, float* output) noexcept override
    {
        auto* ring =
            upRing.data() + static_cast<std::size_t>(channel) * 2U * static_cast<std::size_t>(upHistory);
        auto& write = upWrite[static_cast<std::size_t>(channel)];

        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
        {
            push(ring, upHistory, write, input[i]);
            // newest sample is at ring[write + upHistory - 1]; input n - k is k back from it
            const auto* newest = ring + write + upHistory - 1;

            for (std::size_t p = 0; p < 2; ++p)
            {
                float sum = 0.0f;
                for (const auto& tap : phases[p])
                    sum += tap.value * *(newest - tap.index);
                output[2 * i + p] = sum;
            }
        }
    }

    void down(int channel, const float* input, int n, float* output) noexcept override
    {
        auto* ring =
            downRing.data() + static_cast<std::size_t>(channel) * 2U * static_cast<std::size_t>(downHistory);
        auto& write = downWrite[static_cast<std::size_t>(channel)];

        for (std::size_t i = 0; i < static_cast<std::size_t>(n); ++i)
        {
            // Output 2i is computed after pushing input 2i; input 2i + 1 is only stored.
            push(ring, downHistory, write, input[2 * i]);
            const auto* newest = ring + write + downHistory - 1;

            float sum = 0.0f;
            for (const auto& tap : nonzero)
                sum += tap.value * *(newest - tap.index);
            output[i] = sum;

            push(ring, downHistory, write, input[2 * i + 1]);
        }
    }

    void reset() noexcept override
    {
        std::ranges::fill(downRing, 0.0f);
        std::ranges::fill(upRing, 0.0f);
        std::ranges::fill(downWrite, 0);
        std::ranges::fill(upWrite, 0);
    }

    [[nodiscard]] double delayHighRate() const noexcept override { return delay; }

private:
    struct Tap
    {
        int index;
        float value;
    };

    /** Writes x twice, `size` apart, so ring[write .. write + size) is always the latest window. */
    static void push(float* ring, int size, int& write, float x) noexcept
    {
        ring[write] = x;
        ring[write + size] = x;
        write = write + 1 == size ? 0 : write + 1;
    }

    int length = 1;
    double delay = 0.0;
    std::vector<Tap> nonzero;
    std::array<std::vector<Tap>, 2> phases;
    int downHistory = 1, upHistory = 1;
    std::vector<float> downRing, upRing;
    std::vector<int> downWrite, upWrite;
};

} // namespace

Oversampler::Oversampler(int numChannels, int factorLog2, OversamplingMode mode, OversamplingUse use)
    : channelCount(std::max(1, numChannels))
    , log2Factor(std::clamp(factorLog2, 0, kMaxFactorLog2))
    , filterMode(mode)
    , pathUse(use)
{
    const auto stopband = mode == OversamplingMode::Live ? kLiveStopbandDb : kHighQualityStopbandDb;

    for (int k = 0; k < log2Factor; ++k)
    {
        const auto width = k == 0 ? kFirstStageTransition : kLaterStageTransition;

        if (mode == OversamplingMode::Live)
            stages.push_back(std::make_unique<IirHalfband>(channelCount, width, stopband));
        else
            stages.push_back(
                std::make_unique<FirHalfband>(channelCount, width, stopband - kFirDesignMarginDb));
    }

    // Delay of the path in host samples. Stage k runs between rates 2^(k+1) and 2^k, so one of its
    // high-rate samples is 2^-(k+1) host samples. The effect path goes through every stage twice.
    const auto passes = use == OversamplingUse::Effect ? 2.0 : 1.0;
    double delay = 0.0;

    for (int k = 0; k < log2Factor; ++k)
        delay += passes * stages[static_cast<std::size_t>(k)]->delayHighRate() / std::ldexp(1.0, k + 1);

    if (mode == OversamplingMode::HighQuality && log2Factor > 0)
    {
        // The FIR delays are whole high-rate samples, so the total is a whole number of top-rate
        // samples. Pad it with a short delay at the top rate up to the next whole host sample.
        const auto topRate = 1 << log2Factor;
        const auto topSamples = std::lround(delay * topRate);
        padLength = static_cast<int>((topRate - topSamples % topRate) % topRate);
        reportedLatency = static_cast<int>((topSamples + padLength) / topRate);
        pathDelay = static_cast<double>(reportedLatency);
    }
    else
    {
        pathDelay = delay;
        reportedLatency = 0;
    }

    channels.resize(static_cast<std::size_t>(channelCount));
}

Oversampler::~Oversampler() = default;

void Oversampler::prepare(int maxHostBlockSize)
{
    maxHostBlock = std::max(1, maxHostBlockSize);

    for (auto& channel : channels)
    {
        channel.levels.assign(static_cast<std::size_t>(log2Factor) + 1U, {});
        for (int level = 1; level <= log2Factor; ++level)
            channel.levels[static_cast<std::size_t>(level)].assign(
                static_cast<std::size_t>(maxHostBlock) << level, 0.0f);

        // A factor of 1 has no stages; its "oversampled" block is level 0 itself.
        if (log2Factor == 0)
            channel.levels[0].assign(static_cast<std::size_t>(maxHostBlock), 0.0f);

        channel.pad.assign(static_cast<std::size_t>(padLength), 0.0f);
    }

    reset();
}

void Oversampler::reset() noexcept
{
    for (const auto& stage : stages)
        stage->reset();

    for (auto& channel : channels)
    {
        std::ranges::fill(channel.pad, 0.0f);
        channel.padWrite = 0;
        channel.blockHostSamples = 0;
    }
}

int Oversampler::latencyToReport() const noexcept
{
    return reportedLatency;
}

std::span<float> Oversampler::sourceBlock(int channel, int hostSamples) noexcept
{
    auto& state = channels[static_cast<std::size_t>(channel)];
    state.blockHostSamples = std::clamp(hostSamples, 0, maxHostBlock);

    auto& top = state.levels[static_cast<std::size_t>(log2Factor)];
    const auto block =
        std::span<float>{ top }.first(static_cast<std::size_t>(state.blockHostSamples) << log2Factor);
    std::ranges::fill(block, 0.0f);
    return block;
}

std::span<float> Oversampler::upsample(int channel, std::span<const float> input) noexcept
{
    auto& state = channels[static_cast<std::size_t>(channel)];
    state.blockHostSamples = std::min(static_cast<int>(input.size()), maxHostBlock);
    const auto n = state.blockHostSamples;

    if (log2Factor == 0)
    {
        auto block = std::span<float>{ state.levels[0] }.first(static_cast<std::size_t>(n));
        std::copy_n(input.begin(), n, block.begin());
        return block;
    }

    // Host rate -> level 1 -> ... -> top. Stage k writes level k + 1.
    const float* source = input.data();
    for (int k = 0; k < log2Factor; ++k)
    {
        auto* target = state.levels[static_cast<std::size_t>(k) + 1U].data();
        stages[static_cast<std::size_t>(k)]->up(channel, source, n << k, target);
        source = target;
    }

    return std::span<float>{ state.levels[static_cast<std::size_t>(log2Factor)] }.first(
        static_cast<std::size_t>(n) << log2Factor);
}

void Oversampler::downsample(int channel, std::span<float> output) noexcept
{
    auto& state = channels[static_cast<std::size_t>(channel)];
    const auto n = std::min(static_cast<int>(output.size()), state.blockHostSamples);

    if (log2Factor == 0)
    {
        std::copy_n(state.levels[0].begin(), n, output.begin());
        return;
    }

    auto& top = state.levels[static_cast<std::size_t>(log2Factor)];
    runPad(state, std::span<float>{ top }.first(static_cast<std::size_t>(n) << log2Factor));

    // Top -> ... -> level 1 -> host rate. Stage k reads level k + 1 and writes level k.
    for (int k = log2Factor - 1; k >= 0; --k)
    {
        const auto* source = state.levels[static_cast<std::size_t>(k) + 1U].data();
        auto* target = k == 0 ? output.data() : state.levels[static_cast<std::size_t>(k)].data();
        stages[static_cast<std::size_t>(k)]->down(channel, source, n << k, target);
    }
}

void Oversampler::runPad(Channel& channel, std::span<float> block) const noexcept
{
    if (padLength == 0)
        return;

    // A plain ring delay of padLength samples, in place.
    for (auto& sample : block)
    {
        const auto delayed = channel.pad[static_cast<std::size_t>(channel.padWrite)];
        channel.pad[static_cast<std::size_t>(channel.padWrite)] = sample;
        channel.padWrite = channel.padWrite + 1 == padLength ? 0 : channel.padWrite + 1;
        sample = delayed;
    }
}

void Crossfade::prepare(double sampleRate, double seconds) noexcept
{
    length = std::max(1, static_cast<int>(std::lround(sampleRate * seconds)));
    position = length;
}

float Crossfade::next(float oldSample, float newSample) noexcept
{
    if (position >= length)
        return newSample;

    const auto gain = static_cast<float>(position) / static_cast<float>(length);
    ++position;
    return oldSample + gain * (newSample - oldSample);
}

} // namespace relic::dsp
