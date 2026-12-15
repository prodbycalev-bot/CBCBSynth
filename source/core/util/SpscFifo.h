#pragma once

#include <atomic>
#include <cstddef>
#include <new>
#include <type_traits>
#include <vector>

namespace relic
{

/** Lock-free single-producer / single-consumer ring buffer.

    This is the only sanctioned way to move data between the audio thread and any other thread
    (CLAUDE.md §"Crossing threads"). Exactly one thread may call push() and exactly one may call
    pop(); both are wait-free and allocation-free.

    Storage is allocated once in the constructor, so construct it in prepare(), never in
    processBlock(). Capacity is rounded up to a power of two so the index wrap is a mask.

    @tparam T  must be trivially copyable — this moves plain data, not ownership. To hand ownership
               across threads use ReleasePool, which is built on top of this.
*/
// MSVC C4324 says the class was padded because of an alignment specifier. The padding is the point:
// the two indices below are aligned to separate cache lines on purpose (see their comment). The
// warning reports the design working, so it is silenced for this class alone, and only on MSVC.
#if defined(_MSC_VER)
    #pragma warning(push)
    #pragma warning(disable : 4324)
#endif

template<typename T>
class SpscFifo
{
public:
    static_assert(std::is_trivially_copyable_v<T>,
                  "SpscFifo<T> moves plain data; T must be trivially copyable. "
                  "For ownership transfer use ReleasePool.");

    /** Allocates storage for at least @p minCapacity items, rounded up to a power of two.
        One slot is reserved to distinguish full from empty, so usable capacity is
        roundUpToPowerOfTwo(minCapacity + 1) - 1.
    */
    explicit SpscFifo(std::size_t minCapacity)
        : storage(roundUpToPowerOfTwo(minCapacity + 1))
        , mask(storage.size() - 1)
    {
    }

    /** Copies one item in. Returns false if the buffer is full, in which case nothing was written.

        RT-safe. A full buffer is a design decision point, not an error: a telemetry FIFO should
        drop the frame, a command FIFO should retry on the next block.
    */
    [[nodiscard]] bool push(const T& item) noexcept
    {
        const auto write = writeIndex.load(std::memory_order_relaxed);
        const auto next = (write + 1) & mask;

        if (next == readIndex.load(std::memory_order_acquire))
            return false; // full

        storage[write] = item;
        writeIndex.store(next, std::memory_order_release);
        return true;
    }

    /** Copies one item out. Returns false if the buffer is empty, leaving @p item untouched.
        RT-safe.
    */
    [[nodiscard]] bool pop(T& item) noexcept
    {
        const auto read = readIndex.load(std::memory_order_relaxed);

        if (read == writeIndex.load(std::memory_order_acquire))
            return false; // empty

        item = storage[read];
        readIndex.store((read + 1) & mask, std::memory_order_release);
        return true;
    }

    /** Number of items currently readable. Approximate: the other thread may change it at any
        moment. Safe to call from either thread, useful for metrics and tests.
    */
    [[nodiscard]] std::size_t sizeApprox() const noexcept
    {
        const auto write = writeIndex.load(std::memory_order_acquire);
        const auto read = readIndex.load(std::memory_order_acquire);
        return (write - read) & mask;
    }

    [[nodiscard]] bool emptyApprox() const noexcept
    {
        return writeIndex.load(std::memory_order_acquire) == readIndex.load(std::memory_order_acquire);
    }

    /** Maximum number of items that can be held at once. */
    [[nodiscard]] std::size_t capacity() const noexcept { return storage.size() - 1; }

    /** Discards everything. NOT thread-safe: only call when neither thread is touching the FIFO,
        e.g. between prepare() and the first processBlock().
    */
    void reset() noexcept
    {
        writeIndex.store(0, std::memory_order_relaxed);
        readIndex.store(0, std::memory_order_relaxed);
    }

private:
    static std::size_t roundUpToPowerOfTwo(std::size_t v) noexcept
    {
        std::size_t result = 2;
        while (result < v)
            result <<= 1;
        return result;
    }

    std::vector<T> storage;
    std::size_t mask;

    // Separate cache lines: without this the producer's store to writeIndex invalidates the
    // consumer's line holding readIndex on every push, which costs far more than the copy.
    alignas(64) std::atomic<std::size_t> writeIndex{ 0 };
    alignas(64) std::atomic<std::size_t> readIndex{ 0 };
};

#if defined(_MSC_VER)
    #pragma warning(pop)
#endif

} // namespace relic
