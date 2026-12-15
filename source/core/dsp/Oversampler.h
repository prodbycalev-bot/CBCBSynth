#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace relic::dsp
{

/** Which filters the oversampler uses (docs/ARCHITECTURE.md §7).

    Live: polyphase IIR halfbands. Minimum phase, a few samples of frequency-dependent group delay,
    reported to the host as 0. The default.

    HighQuality: linear-phase FIR halfbands. Constant delay at every frequency, reported to the host
    exactly and always a whole number of host samples. For offline and "HQ render" use; the plugin
    switches into it only with the transport stopped, because the reported latency changes.
*/
enum class OversamplingMode : std::uint8_t
{
    Live,
    HighQuality
};

/** How the oversampled signal is produced, which decides what the latency is.

    Source: the oversampled signal is generated at the high rate (synth voices) and only
    downsampled. Effect: a host-rate signal is upsampled, processed and downsampled. The two paths
    have different delays, so an oversampler is built for one of them.
*/
enum class OversamplingUse : std::uint8_t
{
    Source,
    Effect
};

class HalfbandStage;

/** 1x / 2x / 4x / 8x oversampling by cascaded 2x halfband stages.

    The filters are designed with juce::dsp::FilterDesign (ADR-003 allows juce_dsp in core); the
    stages themselves are ours, so that a source can downsample without upsampling, each use gets
    its own exact latency, and every recursive path carries an explicit denormal guard (CLAUDE.md
    rule 8). ADR-020 records why this is not a wrapper around juce::dsp::Oversampling.

    Thread contract: the constructor and prepare() allocate and design filters, so they run off the
    audio thread (docs/ARCHITECTURE.md §8: build, prepare, publish by pointer swap). Everything else
    is RT-safe and allocation-free. A factor or mode change is a new Oversampler, crossfaded in.

    Channels are independent: process each channel with the same block length.
*/
class Oversampler
{
public:
    static constexpr int kMaxFactorLog2 = 3; // 8x

    /** Builds the filters. Allocates. factorLog2 is clamped to 0..kMaxFactorLog2. */
    Oversampler(int numChannels, int factorLog2, OversamplingMode mode, OversamplingUse use);
    ~Oversampler();

    Oversampler(const Oversampler&) = delete;
    Oversampler& operator=(const Oversampler&) = delete;
    Oversampler(Oversampler&&) = delete;
    Oversampler& operator=(Oversampler&&) = delete;

    /** Sizes the buffers for blocks of up to maxHostBlockSize host samples, and resets. Allocates. */
    void prepare(int maxHostBlockSize);

    /** Clears all filter state. RT-safe. */
    void reset() noexcept;

    [[nodiscard]] int factorLog2() const noexcept { return log2Factor; }

    [[nodiscard]] int factor() const noexcept { return 1 << log2Factor; }

    [[nodiscard]] int numChannels() const noexcept { return channelCount; }

    [[nodiscard]] OversamplingMode mode() const noexcept { return filterMode; }

    [[nodiscard]] OversamplingUse use() const noexcept { return pathUse; }

    /** The latency to report to the host, in host samples.

        HighQuality: the exact delay of this oversampler's path, which is always an integer (a
        short delay line at the top rate pads it up to one). Live: 0, as the architecture specifies;
        the IIR's real delay is filterDelay(), a few samples that vary with frequency.
    */
    [[nodiscard]] int latencyToReport() const noexcept;

    /** The path's delay at low frequency, in host samples: exact for HighQuality (and equal to
        latencyToReport()), the group delay at DC for Live. For measurement and documentation.
    */
    [[nodiscard]] double filterDelay() const noexcept { return pathDelay; }

    /** Source use: a zeroed block of hostSamples * factor() samples at the oversampled rate, for
        the caller to render into before downsample(). RT-safe.
    */
    [[nodiscard]] std::span<float> sourceBlock(int channel, int hostSamples) noexcept;

    /** Effect use: upsamples `input` and returns the oversampled block (input.size() * factor()
        samples) for the caller to process in place before downsample(). RT-safe.
    */
    [[nodiscard]] std::span<float> upsample(int channel, std::span<const float> input) noexcept;

    /** Downsamples the channel's current oversampled block into `output`, whose size must match the
        block that sourceBlock() or upsample() returned. RT-safe.
    */
    void downsample(int channel, std::span<float> output) noexcept;

    // Filter specifications. Transition widths are normalised to the stage's higher rate, as
    // juce::dsp::FilterDesign takes them; a halfband's band edges sit at 0.25 -/+ width / 2.

    /** The stage next to the host rate must pass the whole audio band. At a 44.1 kHz host its high
        rate is 88.2 kHz, and 20 kHz is 0.2268 of that, so the passband edge 0.25 - w/2 >= 0.2268
        needs w <= 0.0465. 0.045 puts the edge at 20.07 kHz there, and higher at any higher rate.
    */
    static constexpr float kFirstStageTransition = 0.045f;

    /** Every later stage only has to keep the audio band, which is a small fraction of its rate,
        and need not protect the first stage's transition band (what lands there is above 20 kHz
        after the last stage). At 4x on 44.1 kHz, 20 kHz is 0.113 of the stage rate, so any w up to
        0.27 would do; 0.2 keeps margin and makes these stages far cheaper than the first.
    */
    static constexpr float kLaterStageTransition = 0.2f;

    /** Live stopband: 96 dB, the 16-bit floor. JUCE's own "maximum quality" downsampler stops at
        75 dB, which would be the limiting term next to what the ADAA saturators already achieve
        at 2x (docs/DSP_MEASUREMENTS.md).
    */
    static constexpr float kLiveStopbandDb = -96.0f;

    /** HighQuality stopband: 120 dB, below a 20-bit floor. Offline, so cost matters less. */
    static constexpr float kHighQualityStopbandDb = -120.0f;

    /** Extra attenuation asked of the FIR designer so the delivered stopband meets the spec above.
        FilterDesign's halfband FIR is Zahradnik's closed-form approximation to equiripple, and
        falls short of what it is asked for: asked for 120 dB it delivered 118.3 dB (2x, imaging)
        to 119.5 dB, measured in OversamplerTests. The same design in double precision measured
        identically, so the shortfall is the method, not float rounding.
    */
    static constexpr float kFirDesignMarginDb = 3.0f;

private:
    struct Channel
    {
        /** One scratch buffer per rate, level 0 = host rate (unused) .. level L = top rate. */
        std::vector<std::vector<float>> levels;
        /** Integer padding delay at the top rate (HighQuality only). */
        std::vector<float> pad;
        int padWrite = 0;
        int blockHostSamples = 0;
    };

    void runPad(Channel& channel, std::span<float> block) const noexcept;

    int channelCount = 1;
    int log2Factor = 0;
    OversamplingMode filterMode = OversamplingMode::Live;
    OversamplingUse pathUse = OversamplingUse::Source;

    /** stages[k] converts between rate 2^(k+1) and 2^k (k = 0 is next to the host rate). */
    std::vector<std::unique_ptr<HalfbandStage>> stages;
    std::vector<Channel> channels;

    int maxHostBlock = 0;
    int padLength = 0;
    int reportedLatency = 0;
    double pathDelay = 0.0;
};

/** A linear crossfade between two signals over a fixed number of samples.

    For swapping a whole oversampled chain (factor or mode change) without a click: run old and new
    in parallel for the fade, then retire the old one. 20 ms is the architecture's figure (§7).
*/
class Crossfade
{
public:
    static constexpr double kDefaultSeconds = 0.020;

    void prepare(double sampleRate, double seconds = kDefaultSeconds) noexcept;

    /** Starts a fade from the old signal (gain 1) to the new one. */
    void start() noexcept { position = 0; }

    /** True while both signals are needed. */
    [[nodiscard]] bool active() const noexcept { return position < length; }

    /** Mixes one sample and advances. Outside a fade (before start(), or once it has finished)
        this returns newSample unchanged.
    */
    [[nodiscard]] float next(float oldSample, float newSample) noexcept;

private:
    int length = 1;
    int position = 1; // not fading until start()
};

} // namespace relic::dsp
