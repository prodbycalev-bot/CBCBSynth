#include "VoiceAllocator.h"

#include <algorithm>

namespace relic
{

void VoiceAllocator::setSettings(const AllocatorSettings& next) noexcept
{
    AllocatorSettings clamped = next;
    clamped.voices = std::clamp(next.voices, 1, kMaxVoices);
    clamped.unison = std::clamp(next.unison, 1, kMaxUnison);
    clamped.unisonDetuneCents = std::max(0.0f, next.unisonDetuneCents);

    const bool layoutChanged =
        clamped.mode != current.mode || clamped.voices != current.voices || clamped.unison != current.unison;

    if (layoutChanged)
    {
        releaseAll();

        // Voices beyond the new count would otherwise ring on with nothing to release them.
        if (target != nullptr)
        {
            for (int slot = clamped.voices; slot < current.voices && slot < kMaxVoices; ++slot)
            {
                if (slots[static_cast<std::size_t>(slot)].assigned)
                    target->killVoice(slot);
            }
        }
    }

    current = clamped;
}

void VoiceAllocator::reset() noexcept
{
    slots = {};
    startCounter = 0;
    heldNotes = {};
    heldCount = 0;
    monoNoteId = 0;
}

int VoiceAllocator::clampedVoices() const noexcept
{
    return std::clamp(current.voices, 1, kMaxVoices);
}

int VoiceAllocator::voicesPerNote() const noexcept
{
    if (current.mode == VoiceModeSetting::Unison)
        return clampedVoices();

    return std::min(std::clamp(current.unison, 1, kMaxUnison), clampedVoices());
}

std::uint32_t VoiceAllocator::slotNoteId(int slot) const noexcept
{
    if (slot < 0 || slot >= kMaxVoices)
        return 0;

    return slots[static_cast<std::size_t>(slot)].noteId;
}

bool VoiceAllocator::slotHeld(int slot) const noexcept
{
    if (slot < 0 || slot >= kMaxVoices)
        return false;

    return slots[static_cast<std::size_t>(slot)].held;
}

bool VoiceAllocator::sounding(int slot) const noexcept
{
    return target != nullptr && target->isVoiceSounding(slot);
}

// --------------------------------------------------------------------------------------- note on

void VoiceAllocator::noteOn(const NoteOnEvent& event) noexcept
{
    if (target == nullptr)
        return;

    if (monoMode())
        monoNoteOn(event);
    else
        polyNoteOn(event);
}

void VoiceAllocator::startSlot(
    int slot, const HeldNote& note, int index, int count, bool legato, bool glide) noexcept
{
    auto& s = slots[static_cast<std::size_t>(slot)];
    s.noteId = note.noteId;
    s.note = note.note;
    s.held = true;
    s.assigned = true;
    s.started = ++startCounter;

    VoiceStart start;
    start.noteId = note.noteId;
    start.channel = note.channel;
    start.note = note.note;
    start.velocity = note.velocity;
    start.expression = note.expression;
    start.legato = legato;
    start.glide = glide;

    if (count > 1)
    {
        // Evenly spread across -1..+1, outermost voices at the ends.
        const auto position = 2.0f * static_cast<float>(index) / static_cast<float>(count - 1) - 1.0f;
        start.detuneCents = 0.5f * current.unisonDetuneCents * position;
        start.pan = kUnisonPanSpread * position;
        start.unisonPosition = position;
    }

    target->startVoice(slot, start);
}

int VoiceAllocator::chooseSlot(std::uint8_t note, const std::array<bool, kMaxVoices>& taken) const noexcept
{
    const auto voices = clampedVoices();

    // Ranked: silent, then released and last on the same note, then released, then held. Within a
    // rank the oldest start wins.
    int best = -1;
    int bestRank = 4;
    std::uint64_t bestStarted = 0;

    for (int slot = 0; slot < voices; ++slot)
    {
        const auto index = static_cast<std::size_t>(slot);

        if (taken[index])
            continue;

        const auto& s = slots[index];
        int rank = 3;

        if (!s.held && !sounding(slot))
            rank = 0;
        else if (!s.held)
            rank = s.note == note ? 1 : 2;

        if (rank < bestRank || (rank == bestRank && s.started < bestStarted))
        {
            best = slot;
            bestRank = rank;
            bestStarted = s.started;
        }
    }

    return best;
}

void VoiceAllocator::polyNoteOn(const NoteOnEvent& event) noexcept
{
    const auto count = voicesPerNote();
    const HeldNote note{ event.noteId, event.channel, event.note, event.velocity, event.expression };

    std::array<bool, kMaxVoices> taken{};

    for (int i = 0; i < count; ++i)
    {
        const auto slot = chooseSlot(event.note, taken);

        if (slot < 0)
            break;

        taken[static_cast<std::size_t>(slot)] = true;

        // Poly portamento glides each voice from whatever it played last, as the hardware does.
        startSlot(slot, note, i, count, false, true);
    }
}

void VoiceAllocator::monoNoteOn(const NoteOnEvent& event) noexcept
{
    const HeldNote note{ event.noteId, event.channel, event.note, event.velocity, event.expression };
    const bool overlapping = monoNoteId != 0 && findHeld(monoNoteId) >= 0;

    pushHeld(note);
    monoNoteId = note.noteId;

    const bool legatoMode = current.mode == VoiceModeSetting::Legato;

    // Mono and Unison restart the envelopes on every new note and glide always; Legato restarts them
    // only at the start of a phrase, and glides only between overlapping notes.
    const bool legato = legatoMode && overlapping;
    const bool glide = !legatoMode || overlapping;

    const auto count = voicesPerNote();

    for (int i = 0; i < count; ++i)
        startSlot(i, note, i, count, legato, glide);
}

// -------------------------------------------------------------------------------------- note off

void VoiceAllocator::noteOff(const NoteOffEvent& event) noexcept
{
    if (target == nullptr)
        return;

    if (monoMode())
    {
        monoNoteOff(event.noteId, event.releaseVelocity, false);
        return;
    }

    for (int slot = 0; slot < kMaxVoices; ++slot)
    {
        auto& s = slots[static_cast<std::size_t>(slot)];

        if (s.held && s.noteId == event.noteId)
        {
            s.held = false;
            target->releaseVoice(slot, event.releaseVelocity);
        }
    }
}

void VoiceAllocator::noteKill(std::uint32_t noteId) noexcept
{
    if (target == nullptr)
        return;

    if (monoMode())
    {
        monoNoteOff(noteId, 0.0f, true);
        return;
    }

    for (int slot = 0; slot < kMaxVoices; ++slot)
    {
        auto& s = slots[static_cast<std::size_t>(slot)];

        if (s.assigned && s.noteId == noteId)
        {
            s.held = false;
            target->killVoice(slot);
        }
    }
}

void VoiceAllocator::monoNoteOff(std::uint32_t noteId, float releaseVelocity, bool kill) noexcept
{
    const auto index = findHeld(noteId);

    if (index < 0)
        return;

    removeHeld(index);

    if (noteId != monoNoteId)
        return; // a note further down the stack: forgotten, nothing sounding changes

    const auto count = voicesPerNote();

    if (heldCount > 0 && !kill)
    {
        // Back to the previous held note, without restarting the envelopes.
        const auto previous = heldNotes[static_cast<std::size_t>(heldCount - 1)];
        monoNoteId = previous.noteId;

        for (int i = 0; i < count; ++i)
            startSlot(i, previous, i, count, true, true);

        return;
    }

    monoNoteId = 0;

    for (int slot = 0; slot < count; ++slot)
    {
        auto& s = slots[static_cast<std::size_t>(slot)];
        s.held = false;

        if (kill)
            target->killVoice(slot);
        else
            target->releaseVoice(slot, releaseVelocity);
    }
}

void VoiceAllocator::releaseAll() noexcept
{
    heldNotes = {};
    heldCount = 0;
    monoNoteId = 0;

    for (int slot = 0; slot < kMaxVoices; ++slot)
    {
        auto& s = slots[static_cast<std::size_t>(slot)];

        if (s.held)
        {
            s.held = false;

            if (target != nullptr)
                target->releaseVoice(slot, 0.5f);
        }
    }
}

// ------------------------------------------------------------------------------------ expression

void VoiceAllocator::noteExpression(std::uint32_t noteId, const NoteExpression& expression) noexcept
{
    if (target == nullptr)
        return;

    // Kept for the mono modes, so returning to a held note restores its current expression.
    if (const auto held = findHeld(noteId); held >= 0)
        heldNotes[static_cast<std::size_t>(held)].expression = expression;

    for (int slot = 0; slot < kMaxVoices; ++slot)
    {
        const auto& s = slots[static_cast<std::size_t>(slot)];

        if (s.assigned && s.noteId == noteId)
            target->setVoiceExpression(slot, expression);
    }
}

// ------------------------------------------------------------------------------------ held stack

void VoiceAllocator::pushHeld(const HeldNote& note) noexcept
{
    if (heldCount == kMaxHeldNotes)
        removeHeld(0); // forget the oldest

    heldNotes[static_cast<std::size_t>(heldCount)] = note;
    ++heldCount;
}

void VoiceAllocator::removeHeld(int index) noexcept
{
    for (int i = index; i + 1 < heldCount; ++i)
        heldNotes[static_cast<std::size_t>(i)] = heldNotes[static_cast<std::size_t>(i) + 1];

    --heldCount;
}

int VoiceAllocator::findHeld(std::uint32_t noteId) const noexcept
{
    for (int i = heldCount - 1; i >= 0; --i)
    {
        if (heldNotes[static_cast<std::size_t>(i)].noteId == noteId)
            return i;
    }

    return -1;
}

} // namespace relic
