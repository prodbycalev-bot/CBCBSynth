#pragma once

#include "SpscFifo.h"

#include <cstddef>
#include <memory>

namespace relic
{

/** Retires heap objects from the audio thread without destroying them there.

    This is the back half of the swap protocol in docs/ARCHITECTURE.md §8. The message thread builds
    a new object and publishes it; the audio thread swaps it in and hands the old one to a
    ReleasePool, which frees it later on the message thread. Destroying it on the audio thread would
    run an arbitrary destructor there — the exact thing the RT rules forbid.

    retire() pushes two pointers into a lock-free FIFO: the object and a function that deletes it.
    No allocation, no type erasure machinery, no virtual call.

    Call drain() regularly from the message thread (a timer, or after each publish).
*/
class ReleasePool
{
public:

    /** @param capacity  how many retirements can be queued before retire() starts refusing.
                         Retirements are rare — an engine switch, a preset load — so a small
                         queue is plenty, but drain() must actually be called.
    */
    explicit ReleasePool (std::size_t capacity = 64)
        : queue (capacity)
    {
    }

    /** Hands ownership of @p object to the pool. RT-safe.

        On success the unique_ptr is emptied and the object will be destroyed by a later drain().
        On failure (queue full) ownership stays with the caller and nothing is freed — retry on the
        next block rather than deleting it here.

        @returns true if the object was accepted.
    */
    template <typename T>
    [[nodiscard]] bool retire (std::unique_ptr<T>&& object) noexcept
    {
        if (object == nullptr)
            return true; // nothing to do

        const Retired entry { static_cast<void*> (object.get()), &destroyAs<T> };

        if (! queue.push (entry))
            return false; // caller keeps ownership

        // Only release once the push succeeded, so a full queue can never leak.
        (void) object.release();
        return true;
    }

    /** Destroys everything queued. Message thread only — this runs destructors and frees memory.
        @returns how many objects were destroyed.
    */
    std::size_t drain() noexcept
    {
        std::size_t count = 0;
        Retired entry {};

        while (queue.pop (entry))
        {
            if (entry.ptr != nullptr && entry.destroy != nullptr)
                entry.destroy (entry.ptr);

            ++count;
        }

        return count;
    }

    /** Approximate number of objects awaiting destruction. */
    [[nodiscard]] std::size_t pending() const noexcept
    {
        return queue.sizeApprox();
    }

    [[nodiscard]] std::size_t capacity() const noexcept
    {
        return queue.capacity();
    }

private:

    using DestroyFn = void (*) (void*) noexcept;

    struct Retired
    {
        void* ptr = nullptr;
        DestroyFn destroy = nullptr;
    };

    template <typename T>
    static void destroyAs (void* p) noexcept
    {
        static_assert (! std::is_void_v<T>, "cannot delete void*");
        delete static_cast<T*> (p);
    }

    SpscFifo<Retired> queue;
};

} // namespace relic
