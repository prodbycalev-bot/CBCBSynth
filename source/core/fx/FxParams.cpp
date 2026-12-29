#include "FxParams.h"

#include "EffectFactory.h"

#include <array>

namespace relic
{

namespace
{

// Static storage, as ParamSpec requires (its string_views must outlive the registry). Slots are
// numbered from 1 in ids, as docs/ARCHITECTURE.md §4.2 writes them: `fx.slot3.p05`.
//
// TODO(phase-6): the host and the matrix's destination menu show these generic names and a 0 to
// 100 % value; showing the slot's effect's own parameter names and units needs the slot layout at
// the host parameter objects. Tracked as RELIC-037.
constexpr std::array<std::string_view, 8> kBypassIds{
    "fx.slot1.bypass", "fx.slot2.bypass", "fx.slot3.bypass", "fx.slot4.bypass",
    "fx.slot5.bypass", "fx.slot6.bypass", "fx.slot7.bypass", "fx.slot8.bypass",
};

constexpr std::array<std::string_view, 8> kMixIds{
    "fx.slot1.mix", "fx.slot2.mix", "fx.slot3.mix", "fx.slot4.mix",
    "fx.slot5.mix", "fx.slot6.mix", "fx.slot7.mix", "fx.slot8.mix",
};

constexpr std::array<std::string_view, 128> kParamIds{
    "fx.slot1.p01", "fx.slot1.p02", "fx.slot1.p03", "fx.slot1.p04", "fx.slot1.p05", "fx.slot1.p06",
    "fx.slot1.p07", "fx.slot1.p08", "fx.slot1.p09", "fx.slot1.p10", "fx.slot1.p11", "fx.slot1.p12",
    "fx.slot1.p13", "fx.slot1.p14", "fx.slot1.p15", "fx.slot1.p16", "fx.slot2.p01", "fx.slot2.p02",
    "fx.slot2.p03", "fx.slot2.p04", "fx.slot2.p05", "fx.slot2.p06", "fx.slot2.p07", "fx.slot2.p08",
    "fx.slot2.p09", "fx.slot2.p10", "fx.slot2.p11", "fx.slot2.p12", "fx.slot2.p13", "fx.slot2.p14",
    "fx.slot2.p15", "fx.slot2.p16", "fx.slot3.p01", "fx.slot3.p02", "fx.slot3.p03", "fx.slot3.p04",
    "fx.slot3.p05", "fx.slot3.p06", "fx.slot3.p07", "fx.slot3.p08", "fx.slot3.p09", "fx.slot3.p10",
    "fx.slot3.p11", "fx.slot3.p12", "fx.slot3.p13", "fx.slot3.p14", "fx.slot3.p15", "fx.slot3.p16",
    "fx.slot4.p01", "fx.slot4.p02", "fx.slot4.p03", "fx.slot4.p04", "fx.slot4.p05", "fx.slot4.p06",
    "fx.slot4.p07", "fx.slot4.p08", "fx.slot4.p09", "fx.slot4.p10", "fx.slot4.p11", "fx.slot4.p12",
    "fx.slot4.p13", "fx.slot4.p14", "fx.slot4.p15", "fx.slot4.p16", "fx.slot5.p01", "fx.slot5.p02",
    "fx.slot5.p03", "fx.slot5.p04", "fx.slot5.p05", "fx.slot5.p06", "fx.slot5.p07", "fx.slot5.p08",
    "fx.slot5.p09", "fx.slot5.p10", "fx.slot5.p11", "fx.slot5.p12", "fx.slot5.p13", "fx.slot5.p14",
    "fx.slot5.p15", "fx.slot5.p16", "fx.slot6.p01", "fx.slot6.p02", "fx.slot6.p03", "fx.slot6.p04",
    "fx.slot6.p05", "fx.slot6.p06", "fx.slot6.p07", "fx.slot6.p08", "fx.slot6.p09", "fx.slot6.p10",
    "fx.slot6.p11", "fx.slot6.p12", "fx.slot6.p13", "fx.slot6.p14", "fx.slot6.p15", "fx.slot6.p16",
    "fx.slot7.p01", "fx.slot7.p02", "fx.slot7.p03", "fx.slot7.p04", "fx.slot7.p05", "fx.slot7.p06",
    "fx.slot7.p07", "fx.slot7.p08", "fx.slot7.p09", "fx.slot7.p10", "fx.slot7.p11", "fx.slot7.p12",
    "fx.slot7.p13", "fx.slot7.p14", "fx.slot7.p15", "fx.slot7.p16", "fx.slot8.p01", "fx.slot8.p02",
    "fx.slot8.p03", "fx.slot8.p04", "fx.slot8.p05", "fx.slot8.p06", "fx.slot8.p07", "fx.slot8.p08",
    "fx.slot8.p09", "fx.slot8.p10", "fx.slot8.p11", "fx.slot8.p12", "fx.slot8.p13", "fx.slot8.p14",
    "fx.slot8.p15", "fx.slot8.p16",
};

constexpr std::array<std::string_view, 8> kBypassNames{
    "FX 1 Bypass", "FX 2 Bypass", "FX 3 Bypass", "FX 4 Bypass",
    "FX 5 Bypass", "FX 6 Bypass", "FX 7 Bypass", "FX 8 Bypass",
};

constexpr std::array<std::string_view, 8> kMixNames{
    "FX 1 Mix", "FX 2 Mix", "FX 3 Mix", "FX 4 Mix", "FX 5 Mix", "FX 6 Mix", "FX 7 Mix", "FX 8 Mix",
};

constexpr std::array<std::string_view, 128> kParamNames{
    "FX 1 Param 1",  "FX 1 Param 2",  "FX 1 Param 3",  "FX 1 Param 4",  "FX 1 Param 5",  "FX 1 Param 6",
    "FX 1 Param 7",  "FX 1 Param 8",  "FX 1 Param 9",  "FX 1 Param 10", "FX 1 Param 11", "FX 1 Param 12",
    "FX 1 Param 13", "FX 1 Param 14", "FX 1 Param 15", "FX 1 Param 16", "FX 2 Param 1",  "FX 2 Param 2",
    "FX 2 Param 3",  "FX 2 Param 4",  "FX 2 Param 5",  "FX 2 Param 6",  "FX 2 Param 7",  "FX 2 Param 8",
    "FX 2 Param 9",  "FX 2 Param 10", "FX 2 Param 11", "FX 2 Param 12", "FX 2 Param 13", "FX 2 Param 14",
    "FX 2 Param 15", "FX 2 Param 16", "FX 3 Param 1",  "FX 3 Param 2",  "FX 3 Param 3",  "FX 3 Param 4",
    "FX 3 Param 5",  "FX 3 Param 6",  "FX 3 Param 7",  "FX 3 Param 8",  "FX 3 Param 9",  "FX 3 Param 10",
    "FX 3 Param 11", "FX 3 Param 12", "FX 3 Param 13", "FX 3 Param 14", "FX 3 Param 15", "FX 3 Param 16",
    "FX 4 Param 1",  "FX 4 Param 2",  "FX 4 Param 3",  "FX 4 Param 4",  "FX 4 Param 5",  "FX 4 Param 6",
    "FX 4 Param 7",  "FX 4 Param 8",  "FX 4 Param 9",  "FX 4 Param 10", "FX 4 Param 11", "FX 4 Param 12",
    "FX 4 Param 13", "FX 4 Param 14", "FX 4 Param 15", "FX 4 Param 16", "FX 5 Param 1",  "FX 5 Param 2",
    "FX 5 Param 3",  "FX 5 Param 4",  "FX 5 Param 5",  "FX 5 Param 6",  "FX 5 Param 7",  "FX 5 Param 8",
    "FX 5 Param 9",  "FX 5 Param 10", "FX 5 Param 11", "FX 5 Param 12", "FX 5 Param 13", "FX 5 Param 14",
    "FX 5 Param 15", "FX 5 Param 16", "FX 6 Param 1",  "FX 6 Param 2",  "FX 6 Param 3",  "FX 6 Param 4",
    "FX 6 Param 5",  "FX 6 Param 6",  "FX 6 Param 7",  "FX 6 Param 8",  "FX 6 Param 9",  "FX 6 Param 10",
    "FX 6 Param 11", "FX 6 Param 12", "FX 6 Param 13", "FX 6 Param 14", "FX 6 Param 15", "FX 6 Param 16",
    "FX 7 Param 1",  "FX 7 Param 2",  "FX 7 Param 3",  "FX 7 Param 4",  "FX 7 Param 5",  "FX 7 Param 6",
    "FX 7 Param 7",  "FX 7 Param 8",  "FX 7 Param 9",  "FX 7 Param 10", "FX 7 Param 11", "FX 7 Param 12",
    "FX 7 Param 13", "FX 7 Param 14", "FX 7 Param 15", "FX 7 Param 16", "FX 8 Param 1",  "FX 8 Param 2",
    "FX 8 Param 3",  "FX 8 Param 4",  "FX 8 Param 5",  "FX 8 Param 6",  "FX 8 Param 7",  "FX 8 Param 8",
    "FX 8 Param 9",  "FX 8 Param 10", "FX 8 Param 11", "FX 8 Param 12", "FX 8 Param 13", "FX 8 Param 14",
    "FX 8 Param 15", "FX 8 Param 16",
};

constexpr std::size_t kParamsPerSlotTotal = 2 + kFxParamsPerSlot;
constexpr std::size_t kTotalFxParams = static_cast<std::size_t>(kNumFxSlots) * kParamsPerSlotTotal;

/** The layout a fresh plugin, and any state without an `fx` section, starts with: the three
    effects the editor's panels show, in the order its chain strip draws them (CH, DLY, REV). */
constexpr std::array<std::string_view, kNumFxSlots> kDefaultLayout{
    "bbdChorus", "tapeDelay", "plateReverb", "", "", "", "", "",
};

/** Built once, from the default layout's descriptors: a slot's parameter defaults are those of
    the effect it starts with, so a default state means something for every slot that has one. */
std::array<ParamSpec, kTotalFxParams> buildParams() noexcept
{
    registerAllEffects();

    std::array<ParamSpec, kTotalFxParams> out{};

    for (int s = 0; s < kNumFxSlots; ++s)
    {
        const auto slot = static_cast<std::size_t>(s);
        const auto* effect = EffectFactory::find(kDefaultLayout[slot]);
        const auto base = slot * kParamsPerSlotTotal;

        // Bypassed by default: a state from before the rack, or a fresh plugin, sounds exactly as
        // the engine alone did.
        out[base] = ParamSpec{
            .id = kBypassIds[slot],
            .name = kBypassNames[slot],
            .range = ParamRange::integral(0, 1),
            .defaultPlain = 1.0f,
            .type = ParamType::Bool,
            .unit = ParamUnit::None,
            .smoothing = SmoothMode::None,
            .smoothingMs = 0.0f,
        };

        // Block-smoothed in the registry: the rack ramps mix and bypass itself, per sample.
        out[base + 1] = ParamSpec{
            .id = kMixIds[slot],
            .name = kMixNames[slot],
            .range = ParamRange::linear(0.0f, 100.0f),
            .defaultPlain = effect != nullptr ? effect->defaultMixPercent : 100.0f,
            .type = ParamType::Float,
            .unit = ParamUnit::Percent,
            .smoothing = SmoothMode::Block,
            .smoothingMs = 0.0f,
            .isModDestination = true,
            .modScope = ModScope::Global,
            .modRate = ModRate::Control,
        };

        for (int p = 0; p < kFxParamsPerSlot; ++p)
        {
            const auto index =
                slot * static_cast<std::size_t>(kFxParamsPerSlot) + static_cast<std::size_t>(p);
            auto defaultPercent = 50.0f;

            if (effect != nullptr && static_cast<std::size_t>(p) < effect->params.size())
                defaultPercent = 100.0f * effect->params[static_cast<std::size_t>(p)].defaultNormalised();

            out[base + 2 + static_cast<std::size_t>(p)] = ParamSpec{
                .id = kParamIds[index],
                .name = kParamNames[index],
                .range = ParamRange::linear(0.0f, 100.0f),
                .defaultPlain = defaultPercent,
                .type = ParamType::Float,
                .unit = ParamUnit::Percent,
                .smoothing = SmoothMode::Block,
                .smoothingMs = 0.0f,
                .isModDestination = true,
                .modScope = ModScope::Global,
                .modRate = ModRate::Control,
            };
        }
    }

    return out;
}

} // namespace

std::span<const ParamSpec> fxParams() noexcept
{
    static const auto params = buildParams();
    return params;
}

std::string_view fxSlotBypassId(int slot) noexcept
{
    return slot >= 0 && slot < kNumFxSlots ? kBypassIds[static_cast<std::size_t>(slot)] : std::string_view{};
}

std::string_view fxSlotMixId(int slot) noexcept
{
    return slot >= 0 && slot < kNumFxSlots ? kMixIds[static_cast<std::size_t>(slot)] : std::string_view{};
}

std::string_view fxSlotParamId(int slot, int param) noexcept
{
    if (slot < 0 || slot >= kNumFxSlots || param < 0 || param >= kFxParamsPerSlot)
        return {};

    return kParamIds[static_cast<std::size_t>(slot) * static_cast<std::size_t>(kFxParamsPerSlot) +
                     static_cast<std::size_t>(param)];
}

std::string_view defaultFxSlotType(int slot) noexcept
{
    return slot >= 0 && slot < kNumFxSlots ? kDefaultLayout[static_cast<std::size_t>(slot)]
                                           : std::string_view{};
}

} // namespace relic
