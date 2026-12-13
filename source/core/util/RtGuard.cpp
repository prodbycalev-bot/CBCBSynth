#include "RtGuard.h"

#include <cstdio>
#include <cstdlib>
#include <new>

namespace relic
{

namespace
{
// Depth rather than a bool so nested scopes behave (a host callback that re-enters, a test that
// wraps a scope around a scope).
thread_local int audioThreadDepth = 0;
thread_local int bypassDepth = 0;

std::atomic<std::size_t> violations{ 0 };
std::atomic<bool> abortOnViolation{ true };

#if RELIC_RT_CHECKS
/** True when an allocation on this thread should be reported. Only the replacement allocation
    operators ask, and they exist only in checking builds; compiled unconditionally it is an unused
    function, which GCC's -Werror rejects in release builds (ci-release). */
bool allocationIsForbiddenHere() noexcept
{
    return audioThreadDepth > 0 && bypassDepth == 0;
}
#endif
} // namespace

bool RtGuard::isOnAudioThread() noexcept
{
    return audioThreadDepth > 0;
}

RtGuard::Scope::Scope() noexcept
{
    ++audioThreadDepth;
}

RtGuard::Scope::~Scope() noexcept
{
    --audioThreadDepth;
}

RtGuard::ScopedBypass::ScopedBypass() noexcept
{
    ++bypassDepth;
}

RtGuard::ScopedBypass::~ScopedBypass() noexcept
{
    --bypassDepth;
}

void RtGuard::reportViolation(const char* what) noexcept
{
    violations.fetch_add(1, std::memory_order_relaxed);

    if (!abortOnViolation.load(std::memory_order_relaxed))
        return;

    // We are already in violation of the RT rules by definition, so the I/O here costs nothing we
    // still care about — and a silent violation is far worse than a noisy one.
    // Return values discarded deliberately: we abort on the next line, so a failed write to
    // stderr leaves nothing to fall back on or report.
    (void)std::fputs("\n*** Relic RT-safety violation on the audio thread: ", stderr);
    (void)std::fputs(what != nullptr ? what : "(unknown)", stderr);
    (void)std::fputs("\n    See CLAUDE.md -> Rules of the audio thread.\n", stderr);
    (void)std::fflush(stderr);
    std::abort();
}

std::size_t RtGuard::violationCount() noexcept
{
    return violations.load(std::memory_order_relaxed);
}

std::size_t RtGuard::resetViolationCount() noexcept
{
    return violations.exchange(0, std::memory_order_relaxed);
}

void RtGuard::setAbortOnViolation(bool shouldAbort) noexcept
{
    abortOnViolation.store(shouldAbort, std::memory_order_relaxed);
}

bool RtGuard::abortsOnViolation() noexcept
{
    return abortOnViolation.load(std::memory_order_relaxed);
}

} // namespace relic

#if RELIC_RT_CHECKS

// ------------------------------------------------------------------------------------------------
// Global allocation interception.
//
// These replace the global operators for the whole program, so they must live in a translation unit
// the linker always pulls in. RtGuard::Scope is referenced from processBlock and from the tests,
// which keeps this object file alive; defining the operators in a TU of their own inside a static
// library risks it being dropped and the checks silently disappearing.
//
// Under AddressSanitizer our strong definitions take precedence over ASan's interposed ones, and
// ASan still tracks the underlying malloc/free, so heap diagnostics are preserved.
// ------------------------------------------------------------------------------------------------

namespace relic
{
namespace
{
void reportIfForbidden(const char* what) noexcept
{
    if (allocationIsForbiddenHere())
        RtGuard::reportViolation(what);
}
} // namespace
} // namespace relic

void* operator new(std::size_t size)
{
    relic::reportIfForbidden("memory allocation (operator new)");

    if (void* p = std::malloc(size != 0 ? size : 1))
        return p;

    throw std::bad_alloc();
}

void* operator new[](std::size_t size)
{
    relic::reportIfForbidden("memory allocation (operator new[])");

    if (void* p = std::malloc(size != 0 ? size : 1))
        return p;

    throw std::bad_alloc();
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    relic::reportIfForbidden("memory allocation (nothrow operator new)");
    return std::malloc(size != 0 ? size : 1);
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    relic::reportIfForbidden("memory allocation (nothrow operator new[])");
    return std::malloc(size != 0 ? size : 1);
}

void operator delete(void* p) noexcept
{
    relic::reportIfForbidden("memory deallocation (operator delete)");
    std::free(p);
}

void operator delete[](void* p) noexcept
{
    relic::reportIfForbidden("memory deallocation (operator delete[])");
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept
{
    relic::reportIfForbidden("memory deallocation (sized operator delete)");
    std::free(p);
}

void operator delete[](void* p, std::size_t) noexcept
{
    relic::reportIfForbidden("memory deallocation (sized operator delete[])");
    std::free(p);
}

void operator delete(void* p, const std::nothrow_t&) noexcept
{
    relic::reportIfForbidden("memory deallocation (nothrow operator delete)");
    std::free(p);
}

void operator delete[](void* p, const std::nothrow_t&) noexcept
{
    relic::reportIfForbidden("memory deallocation (nothrow operator delete[])");
    std::free(p);
}

#endif // RELIC_RT_CHECKS
