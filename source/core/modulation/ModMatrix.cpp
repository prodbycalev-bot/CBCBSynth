#include "ModMatrix.h"

#include "ModParams.h"

#include <algorithm>
#include <cmath>

namespace relic
{

namespace
{

/** Index arithmetic in size_t throughout, so no product is formed in int first. */
constexpr std::size_t sz(int value) noexcept
{
    return static_cast<std::size_t>(value);
}

/** A curve on 0..1 (ModCurve). */
float shape(ModCurve curve, int steps, float u) noexcept
{
    switch (curve)
    {
    case ModCurve::Linear: return u;
    case ModCurve::Exponential: return u * u;
    case ModCurve::Logarithmic: return 1.0f - (1.0f - u) * (1.0f - u);
    case ModCurve::SCurve: return u * u * (3.0f - 2.0f * u);
    case ModCurve::Step:
    {
        const auto levels = static_cast<float>(steps);
        return std::min(std::floor(u * levels), levels - 1.0f) / (levels - 1.0f);
    }
    }

    return u;
}

} // namespace

void ModMatrix::prepare(ParameterRegistry& registry,
                        double newSampleRate,
                        int newMaxVoices,
                        int newControlInterval)
{
    sampleRate = newSampleRate;
    maxVoices = std::max(1, newMaxVoices);
    controlInterval = std::max(1, newControlInterval);
    numParams = registry.size();

    std::vector<int> indices;
    indices.reserve(2 * sz(kNumModSlots) + sz(kNumMacros));

    for (int s = 0; s < kNumModSlots; ++s)
    {
        indices.push_back(registry.indexOf(modSlotAmountId(s)));
        indices.push_back(registry.indexOf(modSlotBypassId(s)));
    }

    for (int m = 0; m < kNumMacros; ++m)
        indices.push_back(registry.indexOf(macroId(m)));

    std::erase(indices, -1);
    frame.prepare(registry, indices, sampleRate);

    const auto slotOf = [&](std::string_view id)
    {
        const auto i = registry.indexOf(id);
        return i >= 0 ? frame.slotFor(i) : -1;
    };

    for (int s = 0; s < kNumModSlots; ++s)
    {
        amountSlot[static_cast<std::size_t>(s)] = slotOf(modSlotAmountId(s));
        bypassSlot[static_cast<std::size_t>(s)] = slotOf(modSlotBypassId(s));
    }

    for (int m = 0; m < kNumMacros; ++m)
        macroSlot[static_cast<std::size_t>(m)] = slotOf(macroId(m));

    const auto params = static_cast<std::size_t>(numParams);
    globalOffsets.assign(params, 0.0f);
    lastVoiceOffsets.assign(params, 0.0f);
    voiceOffsets.assign(params * static_cast<std::size_t>(maxVoices), 0.0f);
    voiceLag.assign(sz(kNumModSlots) * sz(maxVoices), 0.0f);
    modulated.assign(params, 0);

    // Keep the plan already set: a re-prepare (a new sample rate, say) must not drop it.
    if (current != nullptr)
    {
        for (const auto d : current->destinations)
        {
            if (d >= 0 && d < numParams)
                modulated[static_cast<std::size_t>(d)] = 1;
        }
    }

    updateLagCoefficients();
    updateUsedSmoothers();
    reset();
}

void ModMatrix::reset() noexcept
{
    std::fill(globalOffsets.begin(), globalOffsets.end(), 0.0f);
    std::fill(lastVoiceOffsets.begin(), lastVoiceOffsets.end(), 0.0f);
    std::fill(voiceOffsets.begin(), voiceOffsets.end(), 0.0f);
    std::fill(voiceLag.begin(), voiceLag.end(), 0.0f);
    globalLag.fill(0.0f);
    globalAmountOffset.fill(0.0f);
    voiceAmountOffset.fill(0.0f);
    lastVoice = -1;
}

void ModMatrix::setPlan(const ModPlan* newPlan) noexcept
{
    if (newPlan == current)
        return;

    // What the old plan wrote must not linger where the new one does not write.
    if (current != nullptr)
    {
        for (const auto d : current->destinations)
        {
            const auto i = static_cast<std::size_t>(d);
            globalOffsets[i] = 0.0f;
            lastVoiceOffsets[i] = 0.0f;
            modulated[i] = 0;

            for (int v = 0; v < maxVoices; ++v)
                voiceOffsets[sz(v) * sz(numParams) + sz(d)] = 0.0f;
        }
    }

    current = newPlan;

    if (current != nullptr)
    {
        for (const auto d : current->destinations)
        {
            if (d >= 0 && d < numParams)
                modulated[static_cast<std::size_t>(d)] = 1;
        }
    }

    updateLagCoefficients();
    updateUsedSmoothers();
}

void ModMatrix::updateUsedSmoothers() noexcept
{
    const auto previous = usedSmoothers;
    const auto numPrevious = numUsedSmoothers;
    numUsedSmoothers = 0;
    macroUsed.fill(false);

    if (current == nullptr)
        return;

    const auto use = [this](int frameSlot)
    {
        if (frameSlot < 0)
            return;

        for (int i = 0; i < numUsedSmoothers; ++i)
        {
            if (usedSmoothers[sz(i)] == frameSlot)
                return;
        }

        usedSmoothers[sz(numUsedSmoothers++)] = frameSlot;
    };

    const auto useSource = [&](ModSource source)
    {
        const auto m = static_cast<int>(source) - static_cast<int>(ModSource::Macro1);

        if (m >= 0 && m < kNumMacros)
        {
            macroUsed[sz(m)] = true;
            use(macroSlot[sz(m)]);
        }
    };

    for (const auto& c : current->order)
    {
        use(amountSlot[sz(c.slot)]);
        use(bypassSlot[sz(c.slot)]);
        useSource(c.source);
        useSource(c.via);
    }

    // A smoother is advanced only while a plan uses it, so one that has just come into use may
    // hold a stale value. It starts at its target instead, at the next tick: by then beginBlock()
    // has read this block's targets, so a newly routed macro acts at the knob's value now, not
    // with a glide from wherever the knob was when it was last used.
    numToSnap = 0;

    for (int i = 0; i < numUsedSmoothers; ++i)
    {
        const auto slot = usedSmoothers[sz(i)];
        const auto* const end = previous.begin() + numPrevious;

        if (std::find(previous.begin(), end, slot) == end)
            toSnap[sz(numToSnap++)] = slot;
    }
}

void ModMatrix::updateLagCoefficients() noexcept
{
    lagCoefficient.fill(1.0f);

    if (current == nullptr)
        return;

    const auto tickSeconds = static_cast<float>(controlInterval / sampleRate);

    for (const auto& c : current->order)
    {
        // A one-pole with time constant lagMs, stepped once per tick; no lag passes straight through.
        lagCoefficient[static_cast<std::size_t>(c.slot)] =
            c.lagMs > 0.0f ? 1.0f - std::exp(-tickSeconds / (0.001f * c.lagMs)) : 1.0f;
    }
}

void ModMatrix::beginBlock(const ParameterRegistry& registry,
                           float modWheel,
                           float pitchBend,
                           float channelPressure) noexcept
{
    frame.snapshotTargets(registry);
    global[sourceIndex(ModSource::ModWheel)] = std::clamp(modWheel, 0.0f, 1.0f);
    global[sourceIndex(ModSource::PitchBend)] = std::clamp(pitchBend, -1.0f, 1.0f);
    global[sourceIndex(ModSource::ChannelPressure)] = std::clamp(channelPressure, 0.0f, 1.0f);
}

float ModMatrix::evaluate(const CompiledModSlot& c,
                          const ModSourceValues& voice,
                          float amountOffset,
                          float& lagState) const noexcept
{
    const auto i = static_cast<std::size_t>(c.slot);
    const auto bypass = bypassSlot[i];
    float target = 0.0f;

    if (bypass < 0 || frame.base(bypass) < 0.5f)
    {
        const auto amountFrame = amountSlot[i];
        const auto amountPlain = amountFrame >= 0 ? frame.base(amountFrame) : 0.0f;
        // The amount's own range is -100..100 %: normalised 0.5 is zero.
        const auto amountNormalised = std::clamp((amountPlain + 100.0f) / 200.0f + amountOffset, 0.0f, 1.0f);
        const auto amount = 2.0f * amountNormalised - 1.0f;

        const auto& sources = c.sourceIsGlobal ? global : voice;
        const auto raw = sources[sourceIndex(c.source)] * c.polarityScale + c.polarityOffset;
        const auto magnitude = std::clamp(std::fabs(raw), 0.0f, 1.0f);
        const auto shaped = std::copysign(shape(c.curve, c.steps, magnitude), raw);
        const auto via =
            c.via == ModSource::None ? 1.0f : (c.viaIsGlobal ? global : voice)[sourceIndex(c.via)];

        target = std::clamp(shaped * amount * via, c.clampMin, c.clampMax);
    }

    lagState += (target - lagState) * lagCoefficient[i];
    return lagState;
}

void ModMatrix::tick() noexcept
{
    if (current == nullptr || current->order.empty())
        return;

    for (int i = 0; i < numToSnap; ++i)
    {
        auto& smoother = frame.smoother(toSnap[sz(i)]);
        smoother.snapTo(smoother.target());
    }

    numToSnap = 0;

    for (int i = 0; i < numUsedSmoothers; ++i)
        frame.skip(usedSmoothers[sz(i)], controlInterval);

    for (int m = 0; m < kNumMacros; ++m)
    {
        const auto slot = macroSlot[sz(m)];

        if (macroUsed[sz(m)] && slot >= 0)
            global[sourceIndex(macroSource(m))] = frame.base(slot) * 0.01f;
    }

    for (const auto d : current->destinations)
    {
        globalOffsets[static_cast<std::size_t>(d)] = 0.0f;
        lastVoiceOffsets[static_cast<std::size_t>(d)] = 0.0f;
    }

    globalAmountOffset.fill(0.0f);

    for (const auto& c : current->order)
    {
        if (c.perVoice)
            continue;

        const auto i = static_cast<std::size_t>(c.slot);
        const auto value = evaluate(c, global, globalAmountOffset[i], globalLag[i]);

        if (c.metaSlot >= 0)
            globalAmountOffset[static_cast<std::size_t>(c.metaSlot)] += value;
        else
            globalOffsets[static_cast<std::size_t>(c.destination)] += value;
    }
}

void ModMatrix::evaluateVoice(int voice, const ModSourceValues& sources) noexcept
{
    if (current == nullptr || current->order.empty() || voice < 0 || voice >= maxVoices)
        return;

    auto* out = voiceOffsets.data() + sz(voice) * sz(numParams);

    for (const auto d : current->destinations)
        out[static_cast<std::size_t>(d)] = 0.0f;

    voiceAmountOffset.fill(0.0f);
    auto* lag = voiceLag.data() + sz(voice) * sz(kNumModSlots);
    const auto followsGlobal = voice == lastVoice;

    for (const auto& c : current->order)
    {
        if (!c.perVoice)
            continue;

        const auto i = static_cast<std::size_t>(c.slot);
        const auto value = evaluate(
            c, sources, globalAmountOffset[i] + voiceAmountOffset[i], lag[static_cast<std::size_t>(c.slot)]);

        if (c.metaSlot >= 0)
        {
            voiceAmountOffset[static_cast<std::size_t>(c.metaSlot)] += value;
            continue;
        }

        out[static_cast<std::size_t>(c.destination)] += value;

        if (c.globalDestination && followsGlobal)
            lastVoiceOffsets[static_cast<std::size_t>(c.destination)] += value;
    }
}

float ModMatrix::offset(int voice, int registryIndex) const noexcept
{
    if (registryIndex < 0 || registryIndex >= numParams || voice < 0 || voice >= maxVoices)
        return 0.0f;

    const auto d = static_cast<std::size_t>(registryIndex);
    return globalOffsets[d] + voiceOffsets[sz(voice) * sz(numParams) + d];
}

float ModMatrix::globalOffset(int registryIndex) const noexcept
{
    if (registryIndex < 0 || registryIndex >= numParams)
        return 0.0f;

    const auto d = static_cast<std::size_t>(registryIndex);
    return globalOffsets[d] + lastVoiceOffsets[d];
}

bool ModMatrix::isModulated(int registryIndex) const noexcept
{
    return registryIndex >= 0 && registryIndex < numParams &&
           modulated[static_cast<std::size_t>(registryIndex)] != 0;
}

float applyModulation(const ParamSpec& spec, float plain, float offset) noexcept
{
    const auto normalised = std::clamp(spec.range.toNormalised(plain) + offset, 0.0f, 1.0f);
    return spec.range.fromNormalised(normalised);
}

} // namespace relic
