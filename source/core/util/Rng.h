#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace relic
{

/** xoshiro128+ pseudo-random generator.

    Every random value in Relic comes from one of these. Nothing uses std::rand, std::random_device
    or any time-based seed (CLAUDE.md rule 9): component tolerances, analog drift, noise floors and
    per-step probabilities must all be reproducible, or golden-file regression tests and the "Unit"
    seed feature are both meaningless.

    xoshiro128+ is chosen for speed and small state (16 bytes, so one per voice is cheap). Its low
    bits are weaker than its high bits, which is why nextUnipolar() takes the top 24.

    All methods are RT-safe.
*/
class Rng
{
public:
    /** Seeds from a 64-bit value. Any seed is valid, including zero. */
    explicit Rng(std::uint64_t seed) noexcept
    {
        // SplitMix64 expands the seed so that nearby seeds give unrelated streams — important
        // because our seeds are often adjacent (voice 0, voice 1, voice 2...).
        auto mix = [&seed]() noexcept
        {
            seed += 0x9e3779b97f4a7c15ULL;
            std::uint64_t z = seed;
            z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
            z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
            return z ^ (z >> 31);
        };

        const auto a = mix();
        const auto b = mix();
        state[0] = static_cast<std::uint32_t>(a);
        state[1] = static_cast<std::uint32_t>(a >> 32);
        state[2] = static_cast<std::uint32_t>(b);
        state[3] = static_cast<std::uint32_t>(b >> 32);

        // All-zero state is a fixed point of the generator; nudge it.
        if ((state[0] | state[1] | state[2] | state[3]) == 0u)
            state[0] = 0x9e3779b9u;
    }

    /** Next raw 32 bits. */
    std::uint32_t nextBits() noexcept
    {
        const std::uint32_t result = state[0] + state[3];
        const std::uint32_t t = state[1] << 9;

        state[2] ^= state[0];
        state[3] ^= state[1];
        state[1] ^= state[2];
        state[0] ^= state[3];
        state[2] ^= t;
        state[3] = rotl(state[3], 11);

        return result;
    }

    /** Uniform in [0, 1). Uses the top 24 bits, which are the well-mixed ones. */
    float nextUnipolar() noexcept
    {
        constexpr float kScale = 1.0f / 16777216.0f; // 2^-24
        return static_cast<float>(nextBits() >> 8) * kScale;
    }

    /** Uniform in [-1, 1). */
    float nextBipolar() noexcept { return nextUnipolar() * 2.0f - 1.0f; }

    /** Uniform in [lo, hi). */
    float nextRange(float lo, float hi) noexcept { return lo + (hi - lo) * nextUnipolar(); }

    /** Uniform integer in [0, bound). Returns 0 if bound is 0.

        Uses Lemire's multiply-shift method: one multiply, no division, no rejection loop — which
        matters because rule 5 forbids loops whose length depends on data.
    */
    std::uint32_t nextBelow(std::uint32_t bound) noexcept
    {
        if (bound == 0u)
            return 0u;

        const auto product = static_cast<std::uint64_t>(nextBits()) * static_cast<std::uint64_t>(bound);
        return static_cast<std::uint32_t>(product >> 32);
    }

    /** True with the given probability (clamped to [0, 1]). */
    bool nextBool(float probability) noexcept { return nextUnipolar() < probability; }

    /** Approximately standard-normal, via the sum of 4 uniforms (Irwin–Hall).

        Deliberately not Box–Muller: this needs no transcendental functions, is bounded in
        [-3.46, 3.46] so it cannot produce an outlier that blows up a filter coefficient, and is
        more than good enough for component tolerances and noise. Variance is 1.
    */
    float nextGaussianApprox() noexcept
    {
        const float sum = nextUnipolar() + nextUnipolar() + nextUnipolar() + nextUnipolar();

        // sum*0.25 - 0.5 is centred on 0 with variance (1/4)^2 * (4/12) = 1/48, so scaling by
        // sqrt(48) gives unit variance. Range is therefore +-0.5 * sqrt(48) = kGaussianBound.
        constexpr float kScale = 6.9282032f; // sqrt(48)
        return (sum * 0.25f - 0.5f) * kScale;
    }

    /** The bound of nextGaussianApprox(), named so callers that need a value normalised to -1..1
        can divide by it instead of repeating the literal and drifting out of step with it. */
    static constexpr float kGaussianBound = 3.4641016f; // 0.5 * sqrt(48)

private:
    static constexpr std::uint32_t rotl(std::uint32_t x, int k) noexcept
    {
        return (x << k) | (x >> (32 - k));
    }

    std::uint32_t state[4]{};
};

/** Derives a stable 64-bit seed from a name and up to two indices.

    Stable across platforms, compilers and runs — it is pure integer arithmetic on the bytes of
    @p name — so "unit 7, dream80, voice 3" always yields the same component tolerances. Changing
    this function changes every saved patch's character, so treat it as frozen.
*/
[[nodiscard]] constexpr std::uint64_t
hashSeed(std::string_view name, std::uint32_t indexA = 0, std::uint32_t indexB = 0) noexcept
{
    // FNV-1a over the name, then over the two indices byte by byte.
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    constexpr std::uint64_t kPrime = 0x100000001b3ULL;

    for (const char c : name)
    {
        hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(c));
        hash *= kPrime;
    }

    for (int shift = 0; shift < 32; shift += 8)
    {
        hash ^= (static_cast<std::uint64_t>(indexA >> shift) & 0xffULL);
        hash *= kPrime;
    }

    for (int shift = 0; shift < 32; shift += 8)
    {
        hash ^= (static_cast<std::uint64_t>(indexB >> shift) & 0xffULL);
        hash *= kPrime;
    }

    return hash;
}

} // namespace relic
