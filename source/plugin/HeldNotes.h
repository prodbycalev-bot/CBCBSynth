#pragma once

#include "core/voice/MidiRouter.h"

#include <array>
#include <cstdint>

namespace relic
{

/** Sits between the MidiRouter and the VoiceAllocator and remembers which notes are held, so an
    engine switch can hand them to the new engine (ADR-033): a chord held across a preset change,
    or a note that arrives in the same block as the change, keeps sounding instead of being lost
    with the old engine's voices.

    Held means between note-on and note-off as the router sends them, so a note the sustain pedal
    holds counts. Real-time: fixed storage, at most kMaxNotes iterations per event. */
class HeldNotes final : public NoteSink
{
public:
    /** As many as the allocator remembers. Past that the oldest is forgotten here only; it still
        plays and releases normally on the engine it started on. */
    static constexpr int kMaxNotes = 32;

    void setDownstream(NoteSink* next) noexcept { downstream = next; }

    void noteOn(const NoteOnEvent& event) noexcept override
    {
        remove(event.noteId);

        if (count == kMaxNotes)
            erase(0);

        notes[static_cast<std::size_t>(count++)] = event;

        if (downstream != nullptr)
            downstream->noteOn(event);
    }

    void noteOff(const NoteOffEvent& event) noexcept override
    {
        remove(event.noteId);

        if (downstream != nullptr)
            downstream->noteOff(event);
    }

    void noteKill(std::uint32_t noteId) noexcept override
    {
        remove(noteId);

        if (downstream != nullptr)
            downstream->noteKill(noteId);
    }

    void noteExpression(std::uint32_t noteId, const NoteExpression& expression) noexcept override
    {
        if (const auto at = find(noteId); at >= 0)
            notes[static_cast<std::size_t>(at)].expression = expression;

        if (downstream != nullptr)
            downstream->noteExpression(noteId, expression);
    }

    /** Sends every held note to @p sink again, oldest first, with its latest expression. */
    void replay(NoteSink& sink) const noexcept
    {
        for (int i = 0; i < count; ++i)
            sink.noteOn(notes[static_cast<std::size_t>(i)]);
    }

    void clear() noexcept { count = 0; }

    [[nodiscard]] int size() const noexcept { return count; }

private:
    [[nodiscard]] int find(std::uint32_t noteId) const noexcept
    {
        for (int i = 0; i < count; ++i)
            if (notes[static_cast<std::size_t>(i)].noteId == noteId)
                return i;

        return -1;
    }

    void remove(std::uint32_t noteId) noexcept
    {
        if (const auto at = find(noteId); at >= 0)
            erase(at);
    }

    void erase(int at) noexcept
    {
        for (int i = at; i + 1 < count; ++i)
            notes[static_cast<std::size_t>(i)] = notes[static_cast<std::size_t>(i) + 1];

        --count;
    }

    NoteSink* downstream = nullptr;
    std::array<NoteOnEvent, kMaxNotes> notes{};
    int count = 0;
};

} // namespace relic
