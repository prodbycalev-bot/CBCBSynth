#pragma once

#include <atomic>
#include <cstddef>

/** @file
    Audio-thread violation detection.

    `RtGuard` tracks whether the calling thread is currently inside an audio callback. When
    RELIC_RT_CHECKS is enabled, the global `operator new` / `operator delete` are replaced with
    versions that report a violation if they are called while that flag is set, which catches the
    single most common real-time bug class (see CLAUDE.md §"Rules of the audio thread").

    The flag is thread-local and the check is a load of a thread-local int, so the cost in a release
    build with RELIC_RT_CHECKS off is exactly zero: the replacement operators are not compiled at
    all.

    Usage, at the top of processBlock:
    @code
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const relic::RtGuard::Scope rtScope;
        const juce::ScopedNoDenormals noDenormals;
        ...
    }
    @endcode
*/

namespace relic
{

class RtGuard
{
public:

    /** True if the calling thread is currently inside an RtGuard::Scope. */
    [[nodiscard]] static bool isOnAudioThread() noexcept;

    /** Marks the calling thread as the audio thread for the lifetime of the object. Nestable. */
    class Scope
    {
    public:

        Scope() noexcept;
        ~Scope() noexcept;

        Scope (const Scope&) = delete;
        Scope& operator= (const Scope&) = delete;
    };

    /** Temporarily suspends violation reporting on this thread.

        This exists only for allocations inside third-party code that we cannot change and have
        verified to be harmless (a host or framework callback that allocates on its first
        invocation, for example). Every use needs a comment naming the specific call and why it is
        unavoidable. It is never the right fix for our own code: pre-allocate instead.
    */
    class ScopedBypass
    {
    public:

        ScopedBypass() noexcept;
        ~ScopedBypass() noexcept;

        ScopedBypass (const ScopedBypass&) = delete;
        ScopedBypass& operator= (const ScopedBypass&) = delete;
    };

    /** Records a violation. RT-safe: increments a counter and, unless reporting is set to
        count-only, writes a fixed string to stderr and aborts.

        @param what  a static string describing the violation; must not be a temporary.
    */
    static void reportViolation (const char* what) noexcept;

    /** Total violations recorded since the last reset. Used by the RT-safety tests. */
    [[nodiscard]] static std::size_t violationCount() noexcept;

    /** Resets the violation counter and returns its previous value. */
    static std::size_t resetViolationCount() noexcept;

    /** When true (the default), a violation writes to stderr and aborts, so it cannot be ignored.
        Tests that deliberately provoke a violation set this to false and inspect the counter.
    */
    static void setAbortOnViolation (bool shouldAbort) noexcept;

    [[nodiscard]] static bool abortsOnViolation() noexcept;

    /** True if this build actually performs the checks, i.e. RELIC_RT_CHECKS was enabled.
        Tests use it to skip assertions that can only hold in an instrumented build.
    */
    [[nodiscard]] static constexpr bool checksEnabled() noexcept
    {
       #if RELIC_RT_CHECKS
        return true;
       #else
        return false;
       #endif
    }
};

} // namespace relic
