#pragma once

#include "RtGuard.h"

#include <mutex>

namespace relic
{

/** A mutex that reports a violation if it is locked from the audio thread.

    Locking on the audio thread is forbidden (CLAUDE.md rule 2): if the message thread holds the
    lock when the audio callback arrives, the callback blocks and the result is a dropout, however
    short the critical section looks. The bug is also intermittent, which makes it expensive to find
    in the field and cheap to find here.

    Use this type for every mutex in the codebase rather than std::mutex, so that the check is on by
    default instead of relying on reviewers.
*/
class RtMutex
{
public:

    RtMutex() = default;

    RtMutex (const RtMutex&) = delete;
    RtMutex& operator= (const RtMutex&) = delete;

    /** Blocking lock. Reports an RT violation if called from the audio thread. */
    void lock() noexcept
    {
       #if RELIC_RT_CHECKS
        if (RtGuard::isOnAudioThread())
            RtGuard::reportViolation ("mutex lock (RtMutex::lock)");
       #endif

        mutex.lock();
    }

    void unlock() noexcept
    {
        mutex.unlock();
    }

    /** Non-blocking attempt.

        Still reported on the audio thread. try_lock() does not block, so it is tempting, but a
        design that needs it on the audio thread has shared mutable state that wants a FIFO or an
        atomic swap instead — and the failure path (what do you do when you did not get the lock?)
        is invariably a glitch.
    */
    [[nodiscard]] bool tryLock() noexcept
    {
       #if RELIC_RT_CHECKS
        if (RtGuard::isOnAudioThread())
            RtGuard::reportViolation ("mutex try-lock (RtMutex::tryLock)");
       #endif

        return mutex.try_lock();
    }

private:

    std::mutex mutex;
};

/** RAII lock for RtMutex. */
class ScopedRtLock
{
public:

    explicit ScopedRtLock (RtMutex& m) noexcept
        : mutex (m)
    {
        mutex.lock();
    }

    ~ScopedRtLock() noexcept
    {
        mutex.unlock();
    }

    ScopedRtLock (const ScopedRtLock&) = delete;
    ScopedRtLock& operator= (const ScopedRtLock&) = delete;

private:

    RtMutex& mutex;
};

} // namespace relic
