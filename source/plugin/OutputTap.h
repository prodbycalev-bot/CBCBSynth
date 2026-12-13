#pragma once

#include "core/util/SpscFifo.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>

namespace relic
{

/** A copy of the plugin's output for the editor's displays.

    The audio thread pushes, the message thread pulls, and neither ever waits for the other
    (CLAUDE.md, "Crossing threads": audio → GUI is lossy SPSC). Audio travels in fixed chunks so
    the FIFO holds trivially copyable items and a push is one bounded copy.

    The tap only carries audio while an editor is attached. With no editor there is no consumer:
    pushing would fill the FIFO with audio nobody reads, and the next editor to open would first
    draw a third of a second of stale output. So push() is a single relaxed load and nothing else
    until setConsumerAttached(true), which also drops anything left over from a previous editor.

    Deliberately knows nothing about the GUI. The editor adapts it to gui::AudioTap; the processor
    only sees this class.
*/
class OutputTap
{
public:
    /** Samples per FIFO item. Small enough that a short host block is not held back waiting to
        fill one, large enough that a 4096-sample block is 64 pushes, not 4096. */
    static constexpr int kChunkSamples = 64;

    /** FIFO depth in chunks: 16320 samples, about 340 ms at 48 kHz and 85 ms at 192 kHz. The
        editor drains it at 60 Hz (16.7 ms), so even at 192 kHz there is five frames of slack
        before anything is dropped. 255 rather than 256 because SpscFifo rounds its capacity up to
        a power of two less one: this way the depth is exactly what it says (tests/unit/
        OutputTapTests.cpp checks it). */
    static constexpr std::size_t kChunks = 255;

    OutputTap()
        : fifo(kChunks)
    {
    }

    // ------------------------------------------------------------------------- message thread

    /** Called from prepareToPlay. */
    void setSampleRate(double rate) noexcept { currentRate.store(rate, std::memory_order_relaxed); }

    [[nodiscard]] double sampleRate() const noexcept { return currentRate.load(std::memory_order_relaxed); }

    /** An editor opened (true) or closed (false). Message thread only: it is the FIFO's one
        consumer, so it is the one thread allowed to drain it. */
    void setConsumerAttached(bool attached) noexcept
    {
        if (attached)
        {
            Chunk discard;

            while (fifo.pop(discard))
            {
            }

            pending.count = 0;
            pendingRead = 0;
        }

        consumerAttached.store(attached, std::memory_order_release);
    }

    /** Copies up to @p maxSamples of output not yet pulled, oldest first, and returns how many.
        A chunk that does not fit is kept for the next call, so nothing is lost or duplicated at
        the seam. Never blocks. */
    int pull(float* left, float* right, int maxSamples) noexcept
    {
        int written = 0;

        while (written < maxSamples)
        {
            if (pendingRead >= pending.count)
            {
                if (!fifo.pop(pending))
                {
                    pending.count = 0;
                    pendingRead = 0;
                    break;
                }

                pendingRead = 0;
            }

            const auto n = std::min(pending.count - pendingRead, maxSamples - written);

            std::copy_n(pending.left.begin() + pendingRead, n, left + written);
            std::copy_n(pending.right.begin() + pendingRead, n, right + written);
            pendingRead += n;
            written += n;
        }

        return written;
    }

    // ---------------------------------------------------------------------------- audio thread

    /** Copies @p numSamples of @p channels into the FIFO. A mono output is copied to both sides.
        If the FIFO is full the rest of the block is dropped: the displays miss a frame, the audio
        thread never waits. Bounded by the block size. */
    void push(const float* const* channels, int numChannels, int numSamples) noexcept
    {
        if (numChannels <= 0 || !consumerAttached.load(std::memory_order_acquire))
            return;

        const float* l = channels[0];
        const float* r = numChannels > 1 ? channels[1] : channels[0];

        for (int start = 0; start < numSamples; start += kChunkSamples)
        {
            Chunk chunk;
            chunk.count = std::min(kChunkSamples, numSamples - start);
            std::copy_n(l + start, chunk.count, chunk.left.begin());
            std::copy_n(r + start, chunk.count, chunk.right.begin());

            if (!fifo.push(chunk))
                return;
        }
    }

private:
    struct Chunk
    {
        std::array<float, kChunkSamples> left{};
        std::array<float, kChunkSamples> right{};
        int count = 0;
    };

    static_assert(std::atomic<double>::is_always_lock_free && std::atomic<bool>::is_always_lock_free,
                  "the audio thread reads these: they must not fall back to a lock (CLAUDE.md rule 2)");

    SpscFifo<Chunk> fifo;
    std::atomic<bool> consumerAttached{ false };
    std::atomic<double> currentRate{ 48000.0 };

    // Consumer-side only: the part of the last popped chunk that did not fit in the caller's buffer.
    Chunk pending;
    int pendingRead = 0;
};

} // namespace relic
