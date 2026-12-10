#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/util/Denormals.h"
#include "core/util/ReleasePool.h"
#include "core/util/Rng.h"
#include "core/util/RtGuard.h"
#include "core/util/RtLog.h"
#include "core/util/RtMutex.h"
#include "core/util/SpscFifo.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using namespace relic;

// ================================================================================================
// SpscFifo
// ================================================================================================

TEST_CASE ("SpscFifo rounds capacity up to a power of two minus one", "[util][fifo]")
{
    CHECK (SpscFifo<int> (1).capacity() == 1);
    CHECK (SpscFifo<int> (2).capacity() == 3);
    CHECK (SpscFifo<int> (3).capacity() == 3);
    CHECK (SpscFifo<int> (4).capacity() == 7);
    CHECK (SpscFifo<int> (100).capacity() == 127);
}

TEST_CASE ("SpscFifo preserves order and reports empty/full honestly", "[util][fifo]")
{
    SpscFifo<int> fifo (4); // usable capacity 7
    REQUIRE (fifo.emptyApprox());

    int value = -1;
    CHECK_FALSE (fifo.pop (value));
    CHECK (value == -1); // pop must not touch the output on failure

    for (int i = 0; i < 7; ++i)
        CHECK (fifo.push (i));

    CHECK (fifo.sizeApprox() == 7);
    CHECK_FALSE (fifo.push (999)); // full: push must fail rather than overwrite

    for (int i = 0; i < 7; ++i)
    {
        REQUIRE (fifo.pop (value));
        CHECK (value == i);
    }

    CHECK (fifo.emptyApprox());
    CHECK_FALSE (fifo.pop (value));
}

TEST_CASE ("SpscFifo delivers every item intact under concurrent producer and consumer",
           "[util][fifo]")
{
    // The point of this test is the memory ordering: a torn or reordered write shows up as a
    // value that is not the one the producer sent, and a lost release/acquire pair shows up as a
    // deadlock or a short count.
    constexpr int numItems = 200'000;

    struct Payload
    {
        int index;
        int check; // index * 3 + 1, so a torn write is detectable
    };

    SpscFifo<Payload> fifo (1024);
    std::atomic<bool> producerDone { false };

    std::thread producer ([&]
    {
        for (int i = 0; i < numItems; ++i)
        {
            const Payload p { i, i * 3 + 1 };
            while (! fifo.push (p))
                std::this_thread::yield();
        }

        producerDone.store (true, std::memory_order_release);
    });

    int received = 0;
    int corrupt = 0;
    int outOfOrder = 0;

    while (received < numItems)
    {
        Payload p {};
        if (fifo.pop (p))
        {
            if (p.check != p.index * 3 + 1)
                ++corrupt;
            if (p.index != received)
                ++outOfOrder;

            ++received;
        }
        else if (producerDone.load (std::memory_order_acquire) && fifo.emptyApprox())
        {
            break;
        }
    }

    producer.join();

    CHECK (received == numItems);
    CHECK (corrupt == 0);
    CHECK (outOfOrder == 0);
}

// ================================================================================================
// ReleasePool
// ================================================================================================

namespace
{
struct Tracked
{
    explicit Tracked (int& counter) noexcept
        : destructions (counter)
    {
    }

    ~Tracked()
    {
        ++destructions;
    }

    Tracked (const Tracked&) = delete;
    Tracked& operator= (const Tracked&) = delete;

    int& destructions;
};
} // namespace

TEST_CASE ("ReleasePool defers destruction to drain()", "[util][releasepool]")
{
    int destructions = 0;
    ReleasePool pool (8);

    {
        auto object = std::make_unique<Tracked> (destructions);
        REQUIRE (pool.retire (std::move (object)));
        CHECK (object == nullptr); // ownership taken
    }

    CHECK (destructions == 0); // not destroyed yet — that is the whole point
    CHECK (pool.pending() == 1);

    CHECK (pool.drain() == 1);
    CHECK (destructions == 1);
    CHECK (pool.pending() == 0);
    CHECK (pool.drain() == 0); // draining an empty pool is a no-op
}

TEST_CASE ("ReleasePool keeps ownership when it is full, rather than leaking", "[util][releasepool]")
{
    int destructions = 0;
    ReleasePool pool (2); // usable capacity 3

    std::vector<std::unique_ptr<Tracked>> rejected;

    for (int i = 0; i < 5; ++i)
    {
        auto object = std::make_unique<Tracked> (destructions);

        if (! pool.retire (std::move (object)))
        {
            // Contract: on failure the caller still owns it. If retire() had released the pointer
            // without queueing it, this would be null and the object would have leaked.
            REQUIRE (object != nullptr);
            rejected.push_back (std::move (object));
        }
    }

    CHECK (pool.capacity() == 3);
    CHECK (rejected.size() == 2);
    CHECK (destructions == 0);

    CHECK (pool.drain() == 3);
    CHECK (destructions == 3);

    rejected.clear();
    CHECK (destructions == 5);
}

TEST_CASE ("ReleasePool accepts a null pointer without queueing anything", "[util][releasepool]")
{
    ReleasePool pool (4);
    std::unique_ptr<Tracked> empty;

    CHECK (pool.retire (std::move (empty)));
    CHECK (pool.pending() == 0);
}

// ================================================================================================
// Rng
// ================================================================================================

TEST_CASE ("Rng matches an independently computed xoshiro128+ sequence", "[util][rng]")
{
    // These values come from a separate Python implementation of the same algorithm (see the
    // commit that added this test). That catches transcription errors between the two, which is
    // what it is for; it is not a vendor-published vector, so it does not by itself prove the
    // algorithm is xoshiro128+. What matters downstream is that the sequence never changes, since
    // component tolerances and golden renders depend on it.
    SECTION ("seed 0")
    {
        Rng rng (0);
        CHECK (rng.nextBits() == 0xe9966c19u);
        CHECK (rng.nextBits() == 0xb8f8985eu);
        CHECK (rng.nextBits() == 0xc3536fc5u);
        CHECK (rng.nextBits() == 0x97d6a8f6u);
    }

    SECTION ("seed 1")
    {
        Rng rng (1);
        CHECK (rng.nextBits() == 0x47edea62u);
        CHECK (rng.nextBits() == 0xb3e6660bu);
        CHECK (rng.nextBits() == 0xfe08b43du);
        CHECK (rng.nextBits() == 0x6f8bca7du);
    }

    SECTION ("seed 12345")
    {
        Rng rng (12345);
        CHECK (rng.nextBits() == 0xde3fee85u);
        CHECK (rng.nextBits() == 0xbaa437d0u);
        CHECK (rng.nextBits() == 0x6da600ecu);
        CHECK (rng.nextBits() == 0xe57a2a24u);
    }
}

TEST_CASE ("Rng is reproducible and seed-sensitive", "[util][rng]")
{
    Rng a (42);
    Rng b (42);
    Rng c (43);

    bool identical = true;
    bool differsFromOtherSeed = false;

    for (int i = 0; i < 64; ++i)
    {
        const auto va = a.nextBits();
        const auto vb = b.nextBits();
        const auto vc = c.nextBits();

        identical = identical && (va == vb);
        differsFromOtherSeed = differsFromOtherSeed || (va != vc);
    }

    CHECK (identical);              // same seed, same stream — golden renders depend on this
    CHECK (differsFromOtherSeed);   // adjacent seeds must not give correlated streams
}

TEST_CASE ("Rng float helpers stay in range", "[util][rng]")
{
    Rng rng (7);

    float minUni = 2.0f;
    float maxUni = -2.0f;
    float minBi = 2.0f;
    float maxBi = -2.0f;

    for (int i = 0; i < 100'000; ++i)
    {
        const auto u = rng.nextUnipolar();
        REQUIRE (u >= 0.0f);
        REQUIRE (u < 1.0f);
        minUni = std::fmin (minUni, u);
        maxUni = std::fmax (maxUni, u);

        const auto b = rng.nextBipolar();
        REQUIRE (b >= -1.0f);
        REQUIRE (b < 1.0f);
        minBi = std::fmin (minBi, b);
        maxBi = std::fmax (maxBi, b);

        const auto r = rng.nextRange (-5.0f, 11.0f);
        REQUIRE (r >= -5.0f);
        REQUIRE (r < 11.0f);
    }

    // Spread check: a generator stuck in a corner of its range would pass the bounds checks above.
    CHECK (minUni < 0.01f);
    CHECK (maxUni > 0.99f);
    CHECK (minBi < -0.98f);
    CHECK (maxBi > 0.98f);
}

TEST_CASE ("Rng::nextBelow covers its range and never reaches the bound", "[util][rng]")
{
    Rng rng (99);

    CHECK (rng.nextBelow (0) == 0u); // documented: 0 for a zero bound, no division by zero

    constexpr std::uint32_t bound = 7;
    std::vector<int> histogram (bound, 0);

    for (int i = 0; i < 70'000; ++i)
    {
        const auto v = rng.nextBelow (bound);
        REQUIRE (v < bound);
        ++histogram[v];
    }

    for (const auto count : histogram)
        CHECK (count > 7000); // roughly uniform; a badly biased mapping fails this
}

TEST_CASE ("Rng gaussian approximation has about unit variance and is bounded", "[util][rng]")
{
    Rng rng (2024);

    double sum = 0.0;
    double sumSquares = 0.0;
    constexpr int n = 200'000;

    for (int i = 0; i < n; ++i)
    {
        const auto v = rng.nextGaussianApprox();
        REQUIRE (std::fabs (v) <= 3.4642f); // bounded by construction — cannot produce an outlier
        sum += static_cast<double> (v);
        sumSquares += static_cast<double> (v) * static_cast<double> (v);
    }

    const auto mean = sum / n;
    const auto variance = sumSquares / n - mean * mean;

    CHECK (std::fabs (mean) < 0.01);
    CHECK (variance == Catch::Approx (1.0).margin (0.02));
}

TEST_CASE ("hashSeed is stable, order-sensitive and index-sensitive", "[util][rng]")
{
    // Independently computed FNV-1a values; see the note in the xoshiro test about what this proves.
    STATIC_CHECK (hashSeed ("") == 0xa8c7f832281a39c5ULL);
    STATIC_CHECK (hashSeed ("dream80") == 0x0ea37d11ab7d6154ULL);
    STATIC_CHECK (hashSeed ("dream80", 7, 3) == 0x0fb8b1ef9dece180ULL);

    // Per-voice seeds must not collide, or every voice gets the same "component tolerances".
    CHECK (hashSeed ("dream80", 0) != hashSeed ("dream80", 1));
    CHECK (hashSeed ("dream80", 1, 0) != hashSeed ("dream80", 0, 1));
    CHECK (hashSeed ("dream80") != hashSeed ("matrixvc"));

    std::vector<std::uint64_t> seeds;
    for (std::uint32_t unit = 0; unit < 16; ++unit)
        for (std::uint32_t voice = 0; voice < 48; ++voice)
            seeds.push_back (hashSeed ("dream80", unit, voice));

    std::sort (seeds.begin(), seeds.end());
    CHECK (std::adjacent_find (seeds.begin(), seeds.end()) == seeds.end()); // no duplicates
}

// ================================================================================================
// Denormals
// ================================================================================================

TEST_CASE ("flushDenormal zeroes sub-floor values and preserves everything else", "[util][denormal]")
{
    CHECK (flushDenormal (0.0f) == 0.0f);
    CHECK (flushDenormal (1.0e-30f) == 0.0f);
    CHECK (flushDenormal (-1.0e-30f) == 0.0f);
    CHECK (flushDenormal (std::numeric_limits<float>::denorm_min()) == 0.0f);

    CHECK (flushDenormal (1.0e-20f) == 1.0e-20f); // above the floor: untouched
    CHECK (flushDenormal (0.5f) == 0.5f);
    CHECK (flushDenormal (-123.456f) == -123.456f);

    CHECK (flushDenormal (1.0e-300) == 0.0);      // double overload
    CHECK (flushDenormal (0.25) == 0.25);
}

TEST_CASE ("flushDenormals clears an array of filter state", "[util][denormal]")
{
    float state[4] { 1.0e-35f, 0.5f, -1.0e-40f, -2.0f };
    flushDenormals (state, 4);

    CHECK (state[0] == 0.0f);
    CHECK (state[1] == 0.5f);
    CHECK (state[2] == 0.0f);
    CHECK (state[3] == -2.0f);
}

TEST_CASE ("isHealthy rejects non-finite and denormal values", "[util][denormal]")
{
    CHECK (isHealthy (0.0f));
    CHECK (isHealthy (1.0f));
    CHECK (isHealthy (-1.0e-20f));

    CHECK_FALSE (isHealthy (std::numeric_limits<float>::quiet_NaN()));
    CHECK_FALSE (isHealthy (std::numeric_limits<float>::infinity()));
    CHECK_FALSE (isHealthy (-std::numeric_limits<float>::infinity()));
    CHECK_FALSE (isHealthy (1.0e-30f));
}

// ================================================================================================
// RtLog
// ================================================================================================

TEST_CASE ("RtLog queues, drains in order and truncates long messages", "[util][rtlog]")
{
    RtLog log (4); // usable capacity 3

    CHECK (log.log ("first"));
    CHECK (log.log ("second"));

    std::vector<std::string> drained;
    CHECK (log.drain ([&] (const char* text) { drained.emplace_back (text); }) == 2);

    REQUIRE (drained.size() == 2);
    CHECK (drained[0] == "first");
    CHECK (drained[1] == "second");

    SECTION ("truncation keeps the message null-terminated")
    {
        const std::string tooLong (RtLogMessage::kMaxLength + 50, 'x');
        CHECK (log.log (tooLong.c_str()));

        std::string received;
        CHECK (log.drain ([&] (const char* text) { received = text; }) == 1);
        CHECK (received.size() == RtLogMessage::kMaxLength - 1);
    }

    SECTION ("a null message is accepted as empty rather than crashing")
    {
        CHECK (log.log (nullptr));

        std::string received = "unset";
        CHECK (log.drain ([&] (const char* text) { received = text; }) == 1);
        CHECK (received.empty());
    }
}

TEST_CASE ("RtLog counts dropped messages instead of blocking", "[util][rtlog]")
{
    RtLog log (2); // usable capacity 3

    for (int i = 0; i < 3; ++i)
        CHECK (log.log ("ok"));

    CHECK_FALSE (log.log ("overflow"));
    CHECK_FALSE (log.log ("overflow"));
    CHECK (log.droppedCount() == 2);

    CHECK (log.drain ([] (const char*) {}) == 3);
    CHECK (log.log ("space again"));
}

// ================================================================================================
// RtGuard
// ================================================================================================

TEST_CASE ("RtGuard tracks audio-thread scope and nests", "[util][rt-safety]")
{
    // Observations are recorded into locals and asserted afterwards: Catch2's assertion macros can
    // allocate, and an allocation inside a Scope is itself a violation in an instrumented build.
    const bool beforeAny = RtGuard::isOnAudioThread();
    bool insideOuter = false;
    bool insideInner = false;
    bool afterInner = false;

    {
        const RtGuard::Scope outer;
        insideOuter = RtGuard::isOnAudioThread();

        {
            const RtGuard::Scope inner;
            insideInner = RtGuard::isOnAudioThread();
        }

        afterInner = RtGuard::isOnAudioThread();
    }

    const bool afterAll = RtGuard::isOnAudioThread();

    CHECK_FALSE (beforeAny);
    CHECK (insideOuter);
    CHECK (insideInner);
    CHECK (afterInner); // leaving the inner scope must not clear the flag
    CHECK_FALSE (afterAll);
}

TEST_CASE ("RtGuard scope is per-thread", "[util][rt-safety]")
{
    // The child holds the scope and the main thread checks its own flag, so no thread is created
    // while a scope is active — std::thread construction allocates, which the guard would (rightly)
    // report as a violation.
    std::atomic<bool> childInScope { false };
    std::atomic<bool> mainHasChecked { false };

    std::thread child ([&]
    {
        const RtGuard::Scope scope;
        childInScope.store (true, std::memory_order_release);

        // Only atomics and yield in here: both are allocation-free.
        while (! mainHasChecked.load (std::memory_order_acquire))
            std::this_thread::yield();
    });

    while (! childInScope.load (std::memory_order_acquire))
        std::this_thread::yield();

    const bool mainSawChildsFlag = RtGuard::isOnAudioThread();
    mainHasChecked.store (true, std::memory_order_release);
    child.join();

    CHECK_FALSE (mainSawChildsFlag);
}

TEST_CASE ("RtGuard detects allocation on the audio thread", "[util][rt-safety]")
{
    if constexpr (! RtGuard::checksEnabled())
    {
        WARN ("RELIC_RT_CHECKS is off in this build; allocation interception is not compiled in");
        SUCCEED();
        return;
    }

    // Count instead of aborting, so the violation can be asserted on rather than killing the run.
    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation (false);
    RtGuard::resetViolationCount();

    // Keep the scope as tight as possible: Catch2's own macros allocate, and anything inside the
    // scope would be counted too.
    {
        const RtGuard::Scope scope;
        volatile auto* leak = new int (7); // NOLINT(cppcoreguidelines-owning-memory) deliberate violation
        delete leak;
    }

    const auto violations = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation (previousAbort);

    CHECK (violations >= 2); // one for the new, one for the delete
}

TEST_CASE ("RtGuard records no violation for allocation off the audio thread", "[util][rt-safety]")
{
    if constexpr (! RtGuard::checksEnabled())
    {
        SUCCEED();
        return;
    }

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation (false);
    RtGuard::resetViolationCount();

    auto* fine = new int (7); // NOLINT(cppcoreguidelines-owning-memory) off the audio thread: legal
    delete fine;

    const auto violations = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation (previousAbort);

    CHECK (violations == 0);
}

TEST_CASE ("RtGuard::ScopedBypass suppresses reporting for unavoidable third-party allocation",
           "[util][rt-safety]")
{
    if constexpr (! RtGuard::checksEnabled())
    {
        SUCCEED();
        return;
    }

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation (false);
    RtGuard::resetViolationCount();

    {
        const RtGuard::Scope scope;
        const RtGuard::ScopedBypass bypass;
        volatile auto* p = new int (1); // NOLINT(cppcoreguidelines-owning-memory) bypassed on purpose
        delete p;
    }

    const auto duringBypass = RtGuard::resetViolationCount();

    // ...and that the bypass is scoped, not sticky.
    {
        const RtGuard::Scope scope;
        volatile auto* p = new int (1); // NOLINT(cppcoreguidelines-owning-memory) deliberate violation
        delete p;
    }

    const auto afterBypass = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation (previousAbort);

    CHECK (duringBypass == 0);
    CHECK (afterBypass >= 2);
}

TEST_CASE ("RtMutex reports a lock taken on the audio thread", "[util][rt-safety]")
{
    RtMutex mutex;

    SECTION ("locking off the audio thread is silent")
    {
        const auto previousAbort = RtGuard::abortsOnViolation();
        RtGuard::setAbortOnViolation (false);
        RtGuard::resetViolationCount();

        {
            const ScopedRtLock lock (mutex);
        }

        const auto violations = RtGuard::resetViolationCount();
        RtGuard::setAbortOnViolation (previousAbort);
        CHECK (violations == 0);
    }

    SECTION ("locking on the audio thread is reported")
    {
        if constexpr (! RtGuard::checksEnabled())
        {
            SUCCEED();
            return;
        }

        const auto previousAbort = RtGuard::abortsOnViolation();
        RtGuard::setAbortOnViolation (false);
        RtGuard::resetViolationCount();

        {
            const RtGuard::Scope scope;
            const ScopedRtLock lock (mutex);
        }

        const auto violations = RtGuard::resetViolationCount();
        RtGuard::setAbortOnViolation (previousAbort);
        CHECK (violations >= 1);
    }
}
