#pragma once

#include <complex>
#include <span>
#include <vector>

namespace relic::gui
{

/** Magnitude spectrum for the analyser display, computed on the message thread.

    A plain radix-2 FFT: the GUI kit links no DSP module (docs/ARCHITECTURE.md §2), and the
    analyser needs nothing more than one real transform per frame.
*/
class Spectrum
{
public:
    /** @param order  log2 of the transform size */
    explicit Spectrum(int order);

    [[nodiscard]] int size() const noexcept { return static_cast<int>(window.size()); }

    /** Hann-windowed magnitudes in dBFS (a full-scale sine reads 0 dB) for bins 0..size/2.
        @param input  exactly size() samples */
    [[nodiscard]] std::span<const float> magnitudesDb(std::span<const float> input);

    /** In-place complex FFT, exposed for its test. */
    static void transform(std::vector<std::complex<float>>& data) noexcept;

private:
    std::vector<float> window;
    std::vector<std::complex<float>> buffer;
    std::vector<float> magnitudes;
    float windowGain = 1.0f;
};

} // namespace relic::gui
