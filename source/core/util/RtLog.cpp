#include "RtLog.h"

namespace relic
{

RtLog& RtLog::instance() noexcept
{
    // Function-local static: constructed on first use (always from the message thread during
    // plugin construction, never from the audio thread) and never destroyed before exit.
    static RtLog log { 256 };
    return log;
}

bool RtLog::log (const char* message) noexcept
{
    RtLogMessage entry {};

    if (message != nullptr)
    {
        int i = 0;
        for (; i < RtLogMessage::kMaxLength - 1 && message[i] != '\0'; ++i)
            entry.text[i] = message[i];

        entry.text[i] = '\0';
    }

    if (! queue.push (entry))
    {
        dropped.fetch_add (1, std::memory_order_relaxed);
        return false;
    }

    return true;
}

std::size_t RtLog::droppedCount() const noexcept
{
    return dropped.load (std::memory_order_relaxed);
}

} // namespace relic
