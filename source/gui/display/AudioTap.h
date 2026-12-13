#pragma once

#include <cstddef>

namespace relic::gui
{

/** Where the displays get audio from: the plugin's output, delivered through a lock-free FIFO the
    audio thread fills (handoff, "Architecture notes"). The GUI only ever pulls; it never reaches
    into the audio thread or waits for it.
*/
class AudioTap
{
public:
    virtual ~AudioTap() = default;

    /** Copies up to @p maxSamples of the newest output into @p left / @p right and returns how
        many were written. Message thread only. Never blocks. */
    virtual int pull(float* left, float* right, int maxSamples) noexcept = 0;

    /** Sample rate of the pulled audio, for time and frequency axes. */
    [[nodiscard]] virtual double sampleRate() const noexcept = 0;
};

} // namespace relic::gui
