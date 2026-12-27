#include "ModParams.h"

#include <array>

namespace relic
{

namespace
{

// Static storage: a ParamSpec keeps string_views (ParamSpec.h). Generated once, zero-padded so
// lexical and numeric order agree (docs/ARCHITECTURE.md §4.1).
constexpr std::array<std::string_view, kNumModSlots> kAmountIds{
    "mod.slot01.amount", "mod.slot02.amount", "mod.slot03.amount", "mod.slot04.amount", "mod.slot05.amount",
    "mod.slot06.amount", "mod.slot07.amount", "mod.slot08.amount", "mod.slot09.amount", "mod.slot10.amount",
    "mod.slot11.amount", "mod.slot12.amount", "mod.slot13.amount", "mod.slot14.amount", "mod.slot15.amount",
    "mod.slot16.amount", "mod.slot17.amount", "mod.slot18.amount", "mod.slot19.amount", "mod.slot20.amount",
    "mod.slot21.amount", "mod.slot22.amount", "mod.slot23.amount", "mod.slot24.amount", "mod.slot25.amount",
    "mod.slot26.amount", "mod.slot27.amount", "mod.slot28.amount", "mod.slot29.amount", "mod.slot30.amount",
    "mod.slot31.amount", "mod.slot32.amount",
};

constexpr std::array<std::string_view, kNumModSlots> kBypassIds{
    "mod.slot01.bypass", "mod.slot02.bypass", "mod.slot03.bypass", "mod.slot04.bypass", "mod.slot05.bypass",
    "mod.slot06.bypass", "mod.slot07.bypass", "mod.slot08.bypass", "mod.slot09.bypass", "mod.slot10.bypass",
    "mod.slot11.bypass", "mod.slot12.bypass", "mod.slot13.bypass", "mod.slot14.bypass", "mod.slot15.bypass",
    "mod.slot16.bypass", "mod.slot17.bypass", "mod.slot18.bypass", "mod.slot19.bypass", "mod.slot20.bypass",
    "mod.slot21.bypass", "mod.slot22.bypass", "mod.slot23.bypass", "mod.slot24.bypass", "mod.slot25.bypass",
    "mod.slot26.bypass", "mod.slot27.bypass", "mod.slot28.bypass", "mod.slot29.bypass", "mod.slot30.bypass",
    "mod.slot31.bypass", "mod.slot32.bypass",
};

constexpr std::array<std::string_view, kNumModSlots> kAmountNames{
    "Mod 1 Amount",  "Mod 2 Amount",  "Mod 3 Amount",  "Mod 4 Amount",  "Mod 5 Amount",  "Mod 6 Amount",
    "Mod 7 Amount",  "Mod 8 Amount",  "Mod 9 Amount",  "Mod 10 Amount", "Mod 11 Amount", "Mod 12 Amount",
    "Mod 13 Amount", "Mod 14 Amount", "Mod 15 Amount", "Mod 16 Amount", "Mod 17 Amount", "Mod 18 Amount",
    "Mod 19 Amount", "Mod 20 Amount", "Mod 21 Amount", "Mod 22 Amount", "Mod 23 Amount", "Mod 24 Amount",
    "Mod 25 Amount", "Mod 26 Amount", "Mod 27 Amount", "Mod 28 Amount", "Mod 29 Amount", "Mod 30 Amount",
    "Mod 31 Amount", "Mod 32 Amount",
};

constexpr std::array<std::string_view, kNumModSlots> kBypassNames{
    "Mod 1 Bypass",  "Mod 2 Bypass",  "Mod 3 Bypass",  "Mod 4 Bypass",  "Mod 5 Bypass",  "Mod 6 Bypass",
    "Mod 7 Bypass",  "Mod 8 Bypass",  "Mod 9 Bypass",  "Mod 10 Bypass", "Mod 11 Bypass", "Mod 12 Bypass",
    "Mod 13 Bypass", "Mod 14 Bypass", "Mod 15 Bypass", "Mod 16 Bypass", "Mod 17 Bypass", "Mod 18 Bypass",
    "Mod 19 Bypass", "Mod 20 Bypass", "Mod 21 Bypass", "Mod 22 Bypass", "Mod 23 Bypass", "Mod 24 Bypass",
    "Mod 25 Bypass", "Mod 26 Bypass", "Mod 27 Bypass", "Mod 28 Bypass", "Mod 29 Bypass", "Mod 30 Bypass",
    "Mod 31 Bypass", "Mod 32 Bypass",
};

constexpr std::array<std::string_view, kNumMacros> kMacroIds{ "macro.1", "macro.2", "macro.3", "macro.4",
                                                              "macro.5", "macro.6", "macro.7", "macro.8" };
constexpr std::array<std::string_view, kNumMacros> kMacroNames{ "Macro 1", "Macro 2", "Macro 3", "Macro 4",
                                                                "Macro 5", "Macro 6", "Macro 7", "Macro 8" };

constexpr int kNumParams = 2 * kNumModSlots + kNumMacros;

/** A slot's amount: what share of the destination's range a full-scale source moves it. Smoothed
    so automating it does not step, and itself a destination (meta-modulation). */
constexpr ParamSpec amountSpec(int slot)
{
    return ParamSpec{
        .id = kAmountIds[static_cast<std::size_t>(slot)],
        .name = kAmountNames[static_cast<std::size_t>(slot)],
        .range = ParamRange::linear(-100.0f, 100.0f),
        .defaultPlain = 0.0f,
        .type = ParamType::Float,
        .unit = ParamUnit::Percent,
        .smoothing = SmoothMode::SampleLinear,
        .smoothingMs = 20.0f,
        .isModDestination = true,
        .modScope = ModScope::PerVoice,
        .modRate = ModRate::Control,
    };
}

constexpr ParamSpec bypassSpec(int slot)
{
    return ParamSpec{
        .id = kBypassIds[static_cast<std::size_t>(slot)],
        .name = kBypassNames[static_cast<std::size_t>(slot)],
        .range = ParamRange::integral(0, 1),
        .defaultPlain = 0.0f,
        .type = ParamType::Bool,
        .unit = ParamUnit::None,
        .smoothing = SmoothMode::None,
        .smoothingMs = 0.0f,
    };
}

/** A macro: a plain 0 to 100 % control that is a source, never a destination. */
constexpr ParamSpec macroSpec(int macro)
{
    return ParamSpec{
        .id = kMacroIds[static_cast<std::size_t>(macro)],
        .name = kMacroNames[static_cast<std::size_t>(macro)],
        .range = ParamRange::linear(0.0f, 100.0f),
        .defaultPlain = 0.0f,
        .type = ParamType::Float,
        .unit = ParamUnit::Percent,
        .smoothing = SmoothMode::SampleLinear,
        .smoothingMs = 20.0f,
    };
}

constexpr std::array<ParamSpec, kNumParams> makeParams()
{
    std::array<ParamSpec, kNumParams> out{};

    for (int s = 0; s < kNumModSlots; ++s)
    {
        out[static_cast<std::size_t>(s)] = amountSpec(s);
        out[static_cast<std::size_t>(kNumModSlots) + static_cast<std::size_t>(s)] = bypassSpec(s);
    }

    for (int m = 0; m < kNumMacros; ++m)
        out[2 * static_cast<std::size_t>(kNumModSlots) + static_cast<std::size_t>(m)] = macroSpec(m);

    return out;
}

constexpr auto kParams = makeParams();

} // namespace

std::span<const ParamSpec> modulationParams() noexcept
{
    return kParams;
}

std::string_view modSlotAmountId(int slot) noexcept
{
    return slot >= 0 && slot < kNumModSlots ? kAmountIds[static_cast<std::size_t>(slot)] : std::string_view{};
}

std::string_view modSlotBypassId(int slot) noexcept
{
    return slot >= 0 && slot < kNumModSlots ? kBypassIds[static_cast<std::size_t>(slot)] : std::string_view{};
}

std::string_view macroId(int macro) noexcept
{
    return macro >= 0 && macro < kNumMacros ? kMacroIds[static_cast<std::size_t>(macro)] : std::string_view{};
}

int modSlotForAmountId(std::string_view id) noexcept
{
    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (kAmountIds[static_cast<std::size_t>(s)] == id)
            return s;
    }

    return -1;
}

} // namespace relic
