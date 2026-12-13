// OutputTap: the audio thread's half of the editor's displays (docs/DECISIONS.md ADR-018).
//
// The audio thread pushes every block; the editor pulls at 60 Hz. What has to hold: nothing is
// queued while no editor is open, samples come out in order with nothing lost or repeated at
// chunk seams, a full FIFO drops audio rather than waiting, and push never allocates or locks.

#include "plugin/OutputTap.h"

#include "core/util/RtGuard.h"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <numeric>
#include <vector>

using relic::OutputTap;
using relic::RtGuard;

namespace
{

/** Pushes @p count samples of a ramp starting at @p first, in blocks of @p blockSize, with the
    right channel the negated left so a swapped or duplicated channel shows. */
void pushRamp(OutputTap& tap, int first, int count, int blockSize)
{
    std::vector<float> left(static_cast<std::size_t>(count));
    std::vector<float> right(static_cast<std::size_t>(count));
    std::iota(left.begin(), left.end(), static_cast<float>(first));

    for (std::size_t i = 0; i < left.size(); ++i)
        right[i] = -left[i];

    for (int start = 0; start < count; start += blockSize)
    {
        const std::array<const float*, 2> channels{ left.data() + start, right.data() + start };
        tap.push(channels.data(), 2, std::min(blockSize, count - start));
    }
}

/** Pulls everything queued, in reads of @p readSize. */
std::vector<float> pullAll(OutputTap& tap, int readSize, std::vector<float>* rightOut = nullptr)
{
    std::vector<float> left;
    std::vector<float> l(static_cast<std::size_t>(readSize));
    std::vector<float> r(static_cast<std::size_t>(readSize));

    for (;;)
    {
        const auto n = tap.pull(l.data(), r.data(), readSize);

        if (n == 0)
            break;

        left.insert(left.end(), l.begin(), l.begin() + n);

        if (rightOut != nullptr)
            rightOut->insert(rightOut->end(), r.begin(), r.begin() + n);
    }

    return left;
}

bool isRamp(const std::vector<float>& samples, int first)
{
    for (std::size_t i = 0; i < samples.size(); ++i)
        if (samples[i] != static_cast<float>(first) + static_cast<float>(i))
            return false;

    return true;
}

} // namespace

TEST_CASE("OutputTap queues nothing while no editor is attached", "[plugin][tap]")
{
    OutputTap tap;
    pushRamp(tap, 0, 1000, 128);

    std::array<float, 64> l{};
    std::array<float, 64> r{};
    CHECK(tap.pull(l.data(), r.data(), 64) == 0);
}

TEST_CASE("OutputTap delivers samples in order across chunk seams", "[plugin][tap]")
{
    // Block and read sizes chosen not to divide the 64-sample chunk, so every seam is crossed
    // mid-chunk on both sides.
    constexpr int kTotal = 5000;
    constexpr int kBlock = 37;

    OutputTap tap;
    tap.setConsumerAttached(true);
    pushRamp(tap, 0, kTotal, kBlock);

    for (const int readSize : { 1, 7, 50, 64, 100, 4096 })
    {
        DYNAMIC_SECTION("reads of " << readSize)
        {
            std::vector<float> right;
            const auto left = pullAll(tap, readSize, &right);

            REQUIRE(left.size() == static_cast<std::size_t>(kTotal));
            CHECK(isRamp(left, 0));

            bool rightIsNegatedLeft = right.size() == left.size();
            for (std::size_t i = 0; rightIsNegatedLeft && i < left.size(); ++i)
                rightIsNegatedLeft = right[i] == -left[i];
            CHECK(rightIsNegatedLeft);
        }
    }
}

TEST_CASE("OutputTap copies a mono output to both sides", "[plugin][tap]")
{
    OutputTap tap;
    tap.setConsumerAttached(true);

    std::vector<float> mono(200);
    std::iota(mono.begin(), mono.end(), 0.0f);
    const float* channels[] = { mono.data() };
    tap.push(channels, 1, static_cast<int>(mono.size()));

    std::vector<float> right;
    const auto left = pullAll(tap, 64, &right);

    REQUIRE(left.size() == mono.size());
    CHECK(left == mono);
    CHECK(right == mono);
}

TEST_CASE("OutputTap drops audio when full instead of waiting", "[plugin][tap]")
{
    constexpr int kDepth = static_cast<int>(OutputTap::kChunks) * OutputTap::kChunkSamples;

    OutputTap tap;
    tap.setConsumerAttached(true);

    // Twice the FIFO's depth with no reader: the oldest kDepth samples stay, the rest are dropped.
    pushRamp(tap, 0, 2 * kDepth, 512);
    const auto kept = pullAll(tap, 1000);

    CHECK(kept.size() == static_cast<std::size_t>(kDepth));
    CHECK(isRamp(kept, 0));

    // Once drained it takes audio again.
    pushRamp(tap, 100000, 300, 128);
    const auto after = pullAll(tap, 1000);
    CHECK(after.size() == 300);
    CHECK(isRamp(after, 100000));
}

TEST_CASE("OutputTap discards stale audio when an editor attaches", "[plugin][tap]")
{
    OutputTap tap;
    tap.setConsumerAttached(true);
    pushRamp(tap, 0, 1000, 128);

    // Partly read, so a pending chunk is held between calls.
    std::array<float, 10> l{};
    std::array<float, 10> r{};
    REQUIRE(tap.pull(l.data(), r.data(), 10) == 10);

    // The editor closes and another opens: it must see new audio, not the last editor's leftovers.
    tap.setConsumerAttached(false);
    tap.setConsumerAttached(true);
    pushRamp(tap, 50000, 100, 128);

    const auto fresh = pullAll(tap, 64);
    CHECK(fresh.size() == 100);
    CHECK(isRamp(fresh, 50000));
}

TEST_CASE("OutputTap push does not allocate or lock", "[plugin][tap][rt-safety]")
{
    if constexpr (!RtGuard::checksEnabled())
    {
        SUCCEED();
        return;
    }

    OutputTap tap;
    tap.setConsumerAttached(true);

    std::vector<float> left(4096, 0.25f);
    std::vector<float> right(4096, -0.25f);
    const std::array<const float*, 2> channels{ left.data(), right.data() };

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    {
        const RtGuard::Scope scope;

        // Enough blocks to fill the FIFO and then run on full, which is the drop path.
        for (int block = 0; block < 16; ++block)
            tap.push(channels.data(), 2, 4096);
    }

    const auto violations = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation(previousAbort);

    CHECK(violations == 0);
}
