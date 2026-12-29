#include "ModMatrixModel.h"

#include "core/modulation/ModParams.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace relic::gui
{

namespace
{

/** The amount parameter is -100..100 % on a linear range: normalised 0.5 is no modulation. */
float amountToNormalised(float amount) noexcept
{
    return std::clamp(0.5f + 0.5f * amount, 0.0f, 1.0f);
}

float normalisedToAmount(float normalised) noexcept
{
    return 2.0f * normalised - 1.0f;
}

bool isUsed(const ModSlotRouting& s) noexcept
{
    return s.source != ModSource::None || !s.destination.empty();
}

} // namespace

/** One edit on the undo history: the matrix before and after, routing and slot parameters both,
    so undoing a cleared slot brings back its amount as well as its route. */
class ModMatrixModel::Step final : public juce::UndoableAction
{
public:
    Step(ModMatrixModel& owner, Snapshot before, Snapshot after)
        : model(owner)
        , previous(std::move(before))
        , next(std::move(after))
    {
    }

    bool perform() override
    {
        model.apply(next);
        return true;
    }

    bool undo() override
    {
        model.apply(previous);
        return true;
    }

private:
    ModMatrixModel& model;
    Snapshot previous, next;
};

ModMatrixModel::ModMatrixModel(ModulationAccess* modulation, ParameterAccess* parameters)
    : access(modulation)
{
    if (parameters != nullptr)
    {
        for (int s = 0; s < kNumModSlots; ++s)
        {
            amountHandles[static_cast<std::size_t>(s)] = parameters->find(modSlotAmountId(s));
            bypassHandles[static_cast<std::size_t>(s)] = parameters->find(modSlotBypassId(s));
        }
    }

    // Without both halves the matrix cannot be edited: a route whose amount cannot be set would
    // look editable and do nothing.
    if (access != nullptr &&
        std::any_of(amountHandles.begin(), amountHandles.end(), [](auto* h) { return h == nullptr; }))
        access = nullptr;

    refresh();
}

// ---------------------------------------------------------------------------------------- reading

float ModMatrixModel::amount(int slot) const noexcept
{
    const auto* handle = amountHandles[static_cast<std::size_t>(slot)];
    return handle != nullptr ? normalisedToAmount(handle->normalised()) : 0.0f;
}

bool ModMatrixModel::bypassed(int slot) const noexcept
{
    const auto* handle = bypassHandles[static_cast<std::size_t>(slot)];
    return handle != nullptr && handle->normalised() >= 0.5f;
}

std::string ModMatrixModel::problem(int slot) const
{
    return access != nullptr ? access->slotProblem(slot) : std::string{};
}

const std::vector<ModDestination>& ModMatrixModel::destinations() const noexcept
{
    return access != nullptr ? access->destinations() : noDestinations;
}

juce::String ModMatrixModel::destinationName(std::string_view id) const
{
    for (const auto& d : destinations())
    {
        if (d.id == id)
            return juce::String{ d.name };
    }

    return juce::String{ std::string{ id } };
}

juce::String ModMatrixModel::sourceName(ModSource source)
{
    return juce::String{ std::string{ modSourceInfo(source).name } };
}

bool ModMatrixModel::wouldLoop(int slot, std::string_view destinationId) const
{
    return access != nullptr && access->wouldCreateCycle(current, slot, destinationId);
}

float ModMatrixModel::depthInto(std::string_view destinationId) const noexcept
{
    float depth = 0.0f;

    for (int s = 0; s < kNumModSlots; ++s)
    {
        const auto& r = slot(s);

        if (r.isRouted() && r.destination == destinationId && !bypassed(s))
            depth += amount(s);
    }

    return depth;
}

// ---------------------------------------------------------------------------------------- editing

ModMatrixModel::Snapshot ModMatrixModel::snapshot() const
{
    Snapshot s;
    s.routing = current;

    for (std::size_t i = 0; i < s.amounts.size(); ++i)
    {
        s.amounts[i] = amountHandles[i] != nullptr ? amountHandles[i]->normalised() : 0.5f;
        s.bypasses[i] = bypassHandles[i] != nullptr ? bypassHandles[i]->normalised() : 0.0f;
    }

    return s;
}

void ModMatrixModel::commit(const Snapshot& next, const juce::String& name)
{
    if (access == nullptr)
        return;

    history.beginNewTransaction(name);
    history.perform(new Step(*this, snapshot(), next),
                    name); // NOLINT(cppcoreguidelines-owning-memory): UndoManager takes ownership
}

void ModMatrixModel::writeParameter(ParameterHandle* handle, float normalised)
{
    if (handle == nullptr || std::abs(handle->normalised() - normalised) < 1.0e-6f)
        return;

    handle->beginGesture();
    handle->setNormalised(normalised);
    handle->endGesture();
}

void ModMatrixModel::apply(const Snapshot& state)
{
    if (access == nullptr)
        return;

    for (std::size_t i = 0; i < state.amounts.size(); ++i)
    {
        writeParameter(amountHandles[i], state.amounts[i]);
        writeParameter(bypassHandles[i], state.bypasses[i]);
    }

    if (!(access->routing() == state.routing))
        access->setRouting(state.routing);

    refresh();
    sendSynchronousChangeMessage();
}

void ModMatrixModel::setSource(int slot, ModSource source)
{
    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].source = source;
    commit(next, "Mod source");
}

void ModMatrixModel::setVia(int slot, ModSource via)
{
    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].via = via;
    commit(next, "Mod via");
}

bool ModMatrixModel::setDestination(int slot, std::string_view destinationId)
{
    if (wouldLoop(slot, destinationId))
        return false;

    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].destination = std::string{ destinationId };
    commit(next, "Mod destination");
    return true;
}

void ModMatrixModel::setCurve(int slot, ModCurve curve)
{
    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].curve = curve;
    commit(next, "Mod curve");
}

void ModMatrixModel::setSteps(int slot, int steps)
{
    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].steps =
        std::clamp(steps, kMinStepCount, kMaxStepCount);
    commit(next, "Mod steps");
}

void ModMatrixModel::setPolarity(int slot, ModPolarity polarity)
{
    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].polarity = polarity;
    commit(next, "Mod polarity");
}

void ModMatrixModel::setLag(int slot, float lagMs)
{
    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(slot)].lagMs = std::clamp(lagMs, 0.0f, kMaxLagMs);
    commit(next, "Mod lag");
}

void ModMatrixModel::setBypassed(int slot, bool shouldBypass)
{
    auto next = snapshot();
    next.bypasses[static_cast<std::size_t>(slot)] = shouldBypass ? 1.0f : 0.0f;
    commit(next, shouldBypass ? "Bypass mod slot" : "Enable mod slot");
}

void ModMatrixModel::clearSlot(int slot)
{
    auto next = snapshot();
    const auto i = static_cast<std::size_t>(slot);
    next.routing.slots[i] = ModSlotRouting{};
    next.amounts[i] = amountToNormalised(0.0f);
    next.bypasses[i] = 0.0f;
    commit(next, "Clear mod slot");
}

void ModMatrixModel::clearAll()
{
    auto next = snapshot();
    next.routing = ModRouting{};
    next.amounts.fill(amountToNormalised(0.0f));
    next.bypasses.fill(0.0f);
    commit(next, "Clear mod matrix");
}

void ModMatrixModel::resetShaping()
{
    auto next = snapshot();

    for (auto& s : next.routing.slots)
    {
        const auto source = s.source;
        auto destination = s.destination;
        s = ModSlotRouting{};
        s.source = source;
        s.destination = std::move(destination);
    }

    commit(next, "Reset mod shaping");
}

int ModMatrixModel::firstEmptySlot() const noexcept
{
    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (!isUsed(slot(s)))
            return s;
    }

    return -1;
}

int ModMatrixModel::addRow(ModSource source)
{
    const auto s = firstEmptySlot();

    if (s < 0 || access == nullptr)
        return -1;

    auto next = snapshot();
    next.routing.slots[static_cast<std::size_t>(s)].source = source;
    next.amounts[static_cast<std::size_t>(s)] = amountToNormalised(0.0f);
    next.bypasses[static_cast<std::size_t>(s)] = 0.0f;
    commit(next, "Add mod slot");
    return s;
}

int ModMatrixModel::addRoute(ModSource source, std::string_view destinationId, float amountToSet)
{
    const auto s = firstEmptySlot();

    if (s < 0 || access == nullptr)
        return -1;

    auto next = snapshot();
    auto& r = next.routing.slots[static_cast<std::size_t>(s)];
    r.source = source;
    r.destination = std::string{ destinationId };

    if (access->wouldCreateCycle(next.routing, s, destinationId))
        return -1;

    next.amounts[static_cast<std::size_t>(s)] = amountToNormalised(amountToSet);
    next.bypasses[static_cast<std::size_t>(s)] = 0.0f;
    commit(next, "Modulate " + destinationName(destinationId));
    return s;
}

void ModMatrixModel::randomiseAmounts(juce::Random& random)
{
    auto next = snapshot();

    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (slot(s).isRouted())
            next.amounts[static_cast<std::size_t>(s)] = random.nextFloat();
    }

    commit(next, "Random mod amounts");
}

void ModMatrixModel::beginAmount(int slot)
{
    if (auto* handle = amountHandles[static_cast<std::size_t>(slot)]; handle != nullptr && access != nullptr)
        handle->beginGesture();
}

void ModMatrixModel::setAmount(int slot, float amountToSet)
{
    if (auto* handle = amountHandles[static_cast<std::size_t>(slot)]; handle != nullptr && access != nullptr)
    {
        handle->setNormalised(amountToNormalised(amountToSet));
        poll();
    }
}

void ModMatrixModel::endAmount(int slot)
{
    if (auto* handle = amountHandles[static_cast<std::size_t>(slot)]; handle != nullptr && access != nullptr)
        handle->endGesture();
}

// ------------------------------------------------------------------------------ history and polling

bool ModMatrixModel::undo()
{
    return history.undo();
}

bool ModMatrixModel::redo()
{
    return history.redo();
}

void ModMatrixModel::refresh()
{
    if (access != nullptr)
    {
        current = access->routing();
        seenVersion = access->routingVersion();
    }

    usedSlots.clear();

    for (int s = 0; s < kNumModSlots; ++s)
    {
        if (isUsed(slot(s)))
            usedSlots.push_back(s);

        seenAmounts[static_cast<std::size_t>(s)] = amount(s);
        seenBypasses[static_cast<std::size_t>(s)] = bypassed(s);
    }
}

bool ModMatrixModel::poll()
{
    if (access == nullptr)
        return false;

    auto changed = access->routingVersion() != seenVersion;

    for (int s = 0; s < kNumModSlots && !changed; ++s)
    {
        changed = std::abs(amount(s) - seenAmounts[static_cast<std::size_t>(s)]) > 1.0e-6f ||
                  bypassed(s) != seenBypasses[static_cast<std::size_t>(s)];
    }

    if (!changed)
        return false;

    refresh();
    sendSynchronousChangeMessage();
    return true;
}

} // namespace relic::gui
