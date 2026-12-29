// FX rack tests: the slot parameters, the default layout, mix and bypass ramps, the swap protocol
// (no construction or destruction on the audio thread), and block-size independence.

#include "FxTestUtils.h"

#include "core/fx/EffectFactory.h"
#include "core/fx/FxParams.h"
#include "core/fx/FxRack.h"
#include "core/params/ParameterRegistry.h"
#include "core/util/RtGuard.h"

#include "../dsp/DspTestUtils.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>

using namespace relic;

namespace
{

constexpr double kSampleRate = 48000.0;
constexpr int kMaxBlock = 256;

/** Whole blocks only, so every sample of a test signal is processed. */
constexpr int kBlocks = 187;
constexpr int kLength = kBlocks * kMaxBlock;

/** A test effect that inverts its input, with a destruction counter: inverting is the worst case
    for a blend, since dry and wet cancel at a 50 % mix and a hard switch steps by twice the input. */
class InvertEffect final : public Effect
{
public:
    static inline int destroyed = 0;

    ~InvertEffect() override { ++destroyed; }

    InvertEffect() = default;
    InvertEffect(const InvertEffect&) = delete;
    InvertEffect& operator=(const InvertEffect&) = delete;
    InvertEffect(InvertEffect&&) = delete;
    InvertEffect& operator=(InvertEffect&&) = delete;

    static const EffectDescriptor& describe() noexcept
    {
        static constexpr EffectDescriptor kDescriptor{ .id = "testInvert",
                                                       .displayName = "Invert",
                                                       .category = "Test",
                                                       .defaultMixPercent = 100.0f,
                                                       .params = {} };
        return kDescriptor;
    }

    [[nodiscard]] const EffectDescriptor& descriptor() const noexcept override { return describe(); }

    void prepare(double /*sampleRate*/, int /*maxBlockSize*/) override {}

    void reset() noexcept override { ++resets; }

    void process(std::span<const float> /*values*/,
                 const EffectContext& /*context*/,
                 std::span<float> left,
                 std::span<float> right) noexcept override
    {
        for (auto& x : left)
            x = -x;
        for (auto& x : right)
            x = -x;
    }

    int resets = 0;
};

struct RackFixture
{
    ParameterRegistry registry;
    FxRack rack;

    RackFixture()
    {
        registry.add(fxParams());
        REQUIRE(registry.finalise().empty());
        rack.prepare(registry, kSampleRate, kMaxBlock);
    }

    void setPlain(std::string_view id, float value)
    {
        const auto index = registry.indexOf(id);
        REQUIRE(index >= 0);
        registry.setPlain(index, value);
    }

    void run(std::vector<float>& left, std::vector<float>& right, int block = kMaxBlock)
    {
        const auto n = left.size();
        for (std::size_t start = 0; start < n; start += static_cast<std::size_t>(block))
        {
            const auto count = std::min(static_cast<std::size_t>(block), n - start);
            rack.process(registry,
                         nullptr,
                         {},
                         std::span{ left }.subspan(start, count),
                         std::span{ right }.subspan(start, count));
        }
    }
};

std::vector<float> sine(int count, double hz, float amplitude)
{
    std::vector<float> out(static_cast<std::size_t>(count));
    for (int n = 0; n < count; ++n)
        out[static_cast<std::size_t>(n)] =
            amplitude * static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * n / kSampleRate));
    return out;
}

/** Installs every slot's default effect, as the processor does. */
void installDefaults(FxRack& rack)
{
    for (int s = 0; s < kNumFxSlots; ++s)
    {
        auto effect = EffectFactory::create(defaultFxSlotType(s));
        if (effect != nullptr)
            effect->prepare(kSampleRate, kMaxBlock);
        rack.installNow(s, std::move(effect));
    }
}

} // namespace

TEST_CASE("FX params: 8 slots of bypass, mix and 16 generic parameters, in order", "[fx][params]")
{
    const auto params = fxParams();
    REQUIRE(params.size() == static_cast<std::size_t>(kNumFxSlots * (2 + kFxParamsPerSlot)));

    CHECK(params[0].id == "fx.slot1.bypass");
    CHECK(params[1].id == "fx.slot1.mix");
    CHECK(params[2].id == "fx.slot1.p01");
    CHECK(params[17].id == "fx.slot1.p16");
    CHECK(params[18].id == "fx.slot2.bypass");
    CHECK(params.back().id == "fx.slot8.p16");

    for (const auto& p : params)
    {
        const auto isBypass = p.id.ends_with(".bypass");
        INFO(p.id);
        CHECK(p.isModDestination == !isBypass);
        CHECK(p.automatable);

        if (isBypass)
            CHECK(p.defaultPlain == 1.0f); // every slot starts bypassed: the default sound is the engine's
    }
}

TEST_CASE("FX params: a slot's defaults are those of the effect it starts with", "[fx][params]")
{
    registerAllEffects();
    const auto params = fxParams();

    for (int s = 0; s < kNumFxSlots; ++s)
    {
        const auto* effect = EffectFactory::find(defaultFxSlotType(s));
        const auto base = static_cast<std::size_t>(s) * (2 + kFxParamsPerSlot);
        INFO("slot " << s + 1);

        if (effect == nullptr)
        {
            CHECK(params[base + 1].defaultPlain == 100.0f);
            continue;
        }

        CHECK(params[base + 1].defaultPlain == effect->defaultMixPercent);

        for (std::size_t p = 0; p < effect->params.size(); ++p)
        {
            const auto n = params[base + 2 + p].defaultPlain * 0.01f;
            CHECK(std::abs(effect->params[p].fromNormalised(n) - effect->params[p].defaultPlain) <=
                  1.0e-3f * std::max(1.0f, std::abs(effect->params[p].defaultPlain)));
        }
    }

    CHECK(defaultFxSlotType(0) == "bbdChorus");
    CHECK(defaultFxSlotType(1) == "tapeDelay");
    CHECK(defaultFxSlotType(2) == "plateReverb");
    CHECK(defaultFxSlotType(3).empty());
    CHECK(fxSlotParamId(7, 15) == "fx.slot8.p16");
    CHECK(fxSlotParamId(8, 0).empty());
}

TEST_CASE("FX factory: units register once, sorted, and descriptors are well formed", "[fx]")
{
    registerAllEffects();
    registerAllEffects(); // idempotent

    const auto entries = EffectFactory::entries();
    REQUIRE(entries.size() >= 3);

    for (std::size_t i = 1; i < entries.size(); ++i)
        CHECK(entries[i - 1].describe().id < entries[i].describe().id);

    for (const auto& entry : entries)
    {
        const auto& d = entry.describe();
        INFO(d.id);
        CHECK(d.params.size() <= static_cast<std::size_t>(kFxParamsPerSlot));
        CHECK(!d.displayName.empty());
        CHECK(EffectFactory::create(d.id)->descriptor().id == d.id);

        for (const auto& p : d.params)
        {
            INFO(p.name);
            CHECK(p.defaultPlain >= p.range.minValue);
            CHECK(p.defaultPlain <= p.range.maxValue);

            if (p.type == ParamType::Choice)
                CHECK(static_cast<int>(p.choices.size()) == p.range.numSteps());
        }
    }

    // A duplicate id is refused, keeping the first.
    CHECK_FALSE(EffectFactory::add(entries[0].describe, entries[0].create));
    CHECK(EffectFactory::create("noSuchEffect") == nullptr);
    CHECK(EffectFactory::find("noSuchEffect") == nullptr);
}

TEST_CASE("FX rack: with every slot bypassed the signal passes bit-exact", "[fx][rack]")
{
    RackFixture f;
    installDefaults(f.rack);

    auto left = sine(48000, 220.0, 0.5f);
    auto right = sine(48000, 330.0, 0.5f);
    const auto inLeft = left;
    const auto inRight = right;

    f.run(left, right);

    CHECK(left == inLeft);
    CHECK(right == inRight);
}

TEST_CASE("FX rack: mix 0 leaves the dry signal and mix 100 is the effect alone", "[fx][rack]")
{
    RackFixture f;
    f.rack.installNow(0, std::make_unique<InvertEffect>());
    f.setPlain("fx.slot1.bypass", 0.0f);

    SECTION("mix 0")
    {
        f.setPlain("fx.slot1.mix", 0.0f);
        auto left = sine(4800, 220.0, 0.5f);
        auto right = left;
        const auto in = left;
        f.run(left, right);
        CHECK(left == in);
    }

    SECTION("mix 100")
    {
        f.setPlain("fx.slot1.mix", 100.0f);
        auto left = sine(9600, 220.0, 0.5f);
        auto right = left;
        const auto in = left;
        f.run(left, right);

        // After the ramp (kRampMs = 480 samples) the output is exactly the inverted input.
        const auto rampEnd = static_cast<std::size_t>(FxRack::kRampMs * 0.001 * kSampleRate) + 1;
        float worst = 0.0f;
        for (std::size_t i = rampEnd; i < in.size(); ++i)
            worst = std::max(worst, std::abs(left[i] + in[i]));
        CHECK(worst == 0.0f);
    }
}

TEST_CASE("FX rack: switching bypass ramps instead of stepping", "[fx][rack]")
{
    RackFixture f;
    f.rack.installNow(0, std::make_unique<InvertEffect>());
    f.setPlain("fx.slot1.mix", 100.0f);

    // A 110 Hz sine at 0.5 steps by at most 0.0072 a sample. A hard switch to its inverse would step
    // by up to 1.0; the 10 ms ramp adds at most 2 x 0.5 / 480 = 0.0021 to the sine's own step. Not
    // 100 Hz: a toggle every 30 blocks would then always land on a zero crossing, where even a hard
    // switch makes no step. At 110 Hz the toggles land at up to 95 % of the peak.
    auto left = sine(kLength, 110.0, 0.5f);
    auto right = left;
    const auto sineStep = test::largestSampleStep(left);

    for (int b = 0; b < kBlocks; ++b)
    {
        // Toggle bypass every 30 blocks, mid-ramp and settled alike.
        if (b % 30 == 0)
            f.setPlain("fx.slot1.bypass", (b / 30) % 2 == 0 ? 0.0f : 1.0f);

        const auto start = static_cast<std::size_t>(b) * static_cast<std::size_t>(kMaxBlock);
        f.rack.process(f.registry,
                       nullptr,
                       {},
                       std::span{ left }.subspan(start, kMaxBlock),
                       std::span{ right }.subspan(start, kMaxBlock));
    }

    const auto step = test::largestSampleStep(left);
    INFO("sine step " << sineStep << ", output step " << step);
    CHECK(step < sineStep + 0.0025f);
}

TEST_CASE("FX rack: a bypassed slot does no work and resets its effect before it is next heard", "[fx][rack]")
{
    RackFixture f;
    auto owned = std::make_unique<InvertEffect>();
    auto* effect = owned.get();
    f.rack.installNow(0, std::move(owned));
    f.setPlain("fx.slot1.mix", 100.0f);

    std::vector<float> left(kMaxBlock, 0.25f);
    auto right = left;

    f.setPlain("fx.slot1.bypass", 0.0f);
    f.run(left, right);
    const auto resetsWhileOn = effect->resets;

    f.setPlain("fx.slot1.bypass", 1.0f);
    for (int b = 0; b < 10; ++b) // ramps out, then idles
        f.run(left, right);

    f.setPlain("fx.slot1.bypass", 0.0f);
    f.run(left, right);

    CHECK(effect->resets == resetsWhileOn + 1);
}

TEST_CASE("FX rack: changing an effect fades over, and frees nothing on the audio thread",
          "[fx][rack][rt-safety]")
{
    RackFixture f;
    f.rack.installNow(0, std::make_unique<InvertEffect>());
    f.setPlain("fx.slot1.bypass", 0.0f);
    f.setPlain("fx.slot1.mix", 100.0f);

    auto left = sine(kLength, 110.0, 0.5f);
    auto right = left;
    const auto sineStep = test::largestSampleStep(left);

    InvertEffect::destroyed = 0;
    const auto violationsBefore = RtGuard::violationCount();

    for (int b = 0; b < kBlocks; ++b)
    {
        if (b == 40)
            f.rack.publish(0, std::make_unique<InvertEffect>()); // message thread, between blocks
        if (b == 120)
            f.rack.publish(0, nullptr); // empty the slot

        const auto start = static_cast<std::size_t>(b) * static_cast<std::size_t>(kMaxBlock);
        {
            const RtGuard::Scope scope;
            f.rack.process(f.registry,
                           nullptr,
                           {},
                           std::span{ left }.subspan(start, kMaxBlock),
                           std::span{ right }.subspan(start, kMaxBlock));
        }

        // Nothing is destroyed until the message thread drains the pool.
        CHECK(InvertEffect::destroyed == 0);
    }

    CHECK(RtGuard::violationCount() == violationsBefore);
    CHECK(f.rack.liveEffect(0) == nullptr);
    CHECK_FALSE(f.rack.isSwapping(0));

    // Each swap retires its hand-over box and the effect it replaced: two swaps, four objects.
    CHECK(f.rack.collectGarbage() == 4);
    CHECK(InvertEffect::destroyed == 2);

    // Going from the inverted sine to itself, to nothing, steps no more than the ramps allow.
    CHECK(test::largestSampleStep(left) < sineStep + 0.0025f);

    // The tail, after the slot emptied, is the dry input.
    const auto in = sine(kLength, 110.0, 0.5f);
    CHECK(std::equal(left.end() - 1000, left.end(), in.end() - 1000));
}

TEST_CASE("FX rack: a hand-over the audio thread never took is destroyed by the next publish", "[fx][rack]")
{
    RackFixture f;
    InvertEffect::destroyed = 0;

    f.rack.publish(2, std::make_unique<InvertEffect>());
    f.rack.publish(2, std::make_unique<InvertEffect>());
    CHECK(InvertEffect::destroyed == 1);

    std::vector<float> left(kMaxBlock, 0.0f);
    auto right = left;
    f.run(left, right);
    CHECK(f.rack.liveEffect(2) != nullptr);
}

TEST_CASE("FX rack: the output does not depend on the host's block size", "[fx][rack]")
{
    // The real units, all on, with blocks of 1, odd sizes, the maximum, and more than the maximum
    // (which the rack splits).
    const auto render = [](int block)
    {
        RackFixture f;
        installDefaults(f.rack);

        for (int s = 0; s < 3; ++s)
            f.setPlain(fxSlotBypassId(s), 0.0f);

        auto left = sine(24000, 220.0, 0.3f);
        auto right = sine(24000, 331.0, 0.3f);
        f.run(left, right, block);
        return std::pair{ left, right };
    };

    const auto reference = render(kMaxBlock);

    for (const auto block : { 1, 7, 100, 255, 1000 })
    {
        INFO("block " << block);
        const auto other = render(block);
        CHECK(other.first == reference.first);
        CHECK(other.second == reference.second);
    }
}
