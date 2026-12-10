#pragma once

#include "SpscFifo.h"

#include <cstddef>

namespace relic
{

/** A single log line. Fixed size so it can live in a lock-free FIFO with no allocation. */
struct RtLogMessage
{
    static constexpr int kMaxLength = 128;

    char text[kMaxLength] {};
};

/** Logging that is safe to call from the audio thread.

    `std::cout`, `printf` and JUCE's `DBG` all do I/O and may allocate or take a lock, so none of
    them may appear in processBlock (CLAUDE.md rule 3). RtLog copies the message into a fixed buffer
    in a lock-free FIFO; the message thread drains it.

    Messages are dropped, not blocked, when the queue is full — the count is available via
    droppedCount() so a flood is visible rather than silent.

    This is for diagnostics during development. It is not a substitute for telemetry: use the
    processor's telemetry FIFO for anything the GUI needs to display.
*/
class RtLog
{
public:

    explicit RtLog (std::size_t capacity = 256)
        : queue (capacity)
    {
    }

    /** The process-wide log. */
    static RtLog& instance() noexcept;

    /** Queues a message. RT-safe. Text longer than RtLogMessage::kMaxLength - 1 is truncated.
        @returns false if the queue was full and the message was dropped.
    */
    bool log (const char* message) noexcept;

    /** Calls @p sink once per queued message, oldest first, and empties the queue.
        Message thread only — the sink is free to allocate and do I/O.
        @returns how many messages were delivered.
    */
    template <typename Sink>
    std::size_t drain (Sink&& sink)
    {
        std::size_t count = 0;
        RtLogMessage message {};

        while (queue.pop (message))
        {
            sink (static_cast<const char*> (message.text));
            ++count;
        }

        return count;
    }

    /** Messages dropped because the queue was full, since construction. */
    [[nodiscard]] std::size_t droppedCount() const noexcept;

    [[nodiscard]] std::size_t pending() const noexcept
    {
        return queue.sizeApprox();
    }

private:

    SpscFifo<RtLogMessage> queue;
    std::atomic<std::size_t> dropped { 0 };
};

/** Convenience: logs to the process-wide RtLog. RT-safe. */
inline bool rtLog (const char* message) noexcept
{
    return RtLog::instance().log (message);
}

} // namespace relic
