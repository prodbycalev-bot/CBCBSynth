#pragma once

#include "MidiRouter.h"

#include <array>
#include <cstdint>

namespace relic
{

/** Allocation modes. Same order as the `global.voiceMode` choices (VoiceMode in
    core/params/GlobalParams.h); the plugin checks that at compile time. This module stays free of
    the parameter system, as the MIDI layer is. */
enum class VoiceModeSetting : int
{
    Poly = 0,
    Mono = 1,
    Legato = 2,
    Unison = 3
};

/** Everything an engine needs to start a voice. */
struct VoiceStart
{
    std::uint32_t noteId = 0;
    std::uint8_t channel = 0; ///< 0-based
    std::uint8_t note = 0;
    float velocity = 0.0f; ///< 0..1

    /** Bend, pressure and slide at the moment the note started (a bend wheel already moved, an
        MPE note's initial pressure). Later changes arrive through setVoiceExpression(). */
    NoteExpression expression{};

    /** Unison offset from the note's pitch, in cents. 0 without unison. */
    float detuneCents = 0.0f;

    /** Unison stereo position, -1 (left) .. +1 (right). 0 without unison. */
    float pan = 0.0f;

    /** The voice's place across its unison stack, -1 .. +1 with the outermost voices at the ends,
        whatever the detune and pan spread. 0 without unison. The `unisonSpread` mod source. */
    float unisonPosition = 0.0f;

    /** True: the voice is already sounding for the same phrase, so it keeps its envelopes running
        and only moves its pitch (mono and legato modes, a note overlapping the previous one). */
    bool legato = false;

    /** True: the voice glides to the new pitch from the pitch it last played, if the engine's
        glide time is above zero. False: it jumps (the first note of a legato phrase). */
    bool glide = false;
};

/** What the allocator drives. Implemented by an engine.

    Calls arrive at note-event granularity on the audio thread, never per sample, so they may be
    virtual (CLAUDE.md, rule 6). Every call is RT-safe and noexcept.

    Stealing a voice is a startVoice() on a slot that may still be sounding. Engines handle it as
    analog hardware does: the envelopes continue from their current level and the oscillators keep
    their phase, so the steal moves the pitch without a step in the waveform or the level.
*/
class VoiceTarget
{
public:
    VoiceTarget() = default;
    VoiceTarget(const VoiceTarget&) = default;
    VoiceTarget& operator=(const VoiceTarget&) = default;
    VoiceTarget(VoiceTarget&&) = default;
    VoiceTarget& operator=(VoiceTarget&&) = default;
    virtual ~VoiceTarget() = default;

    virtual void startVoice(int slot, const VoiceStart& start) noexcept = 0;

    /** Gate off: the voice runs its release. */
    virtual void releaseVoice(int slot, float releaseVelocity) noexcept = 0;

    /** Silence as fast as can be done without a click (a few milliseconds). */
    virtual void killVoice(int slot) noexcept = 0;

    virtual void setVoiceExpression(int slot, const NoteExpression& expression) noexcept = 0;

    /** True while the voice makes sound, including its release tail. */
    [[nodiscard]] virtual bool isVoiceSounding(int slot) const noexcept = 0;
};

/** Settings, read once per block. */
struct AllocatorSettings
{
    VoiceModeSetting mode = VoiceModeSetting::Poly;

    /** Voices available, 1..VoiceAllocator::kMaxVoices. */
    int voices = 8;

    /** Voices per note, 1..kMaxUnison. Ignored in Unison mode, which stacks every voice. */
    int unison = 1;

    /** Spread between the outermost unison voices, in cents. */
    float unisonDetuneCents = 0.0f;
};

/** Note-to-voice assignment (docs/ARCHITECTURE.md §6).

    It is the MidiRouter's NoteSink, so engines never see notes: they see voice slots.

    Modes:
      - Poly: each note takes `unison` voices. A new note takes free voices first, then released
        ones (a voice that last played the same note before others, then the oldest), then the
        oldest held ones.
      - Mono: one note at a time, on `unison` voices, last-note priority. A new note restarts the
        envelopes; letting go of it returns to the previous held note without restarting them.
      - Legato: as Mono, but a note that overlaps the previous one never restarts the envelopes,
        and only overlapping notes glide.
      - Unison: as Mono, with every available voice stacked on the note.

    Changing the mode, the voice count or the unison count releases every note: a voice layout
    change in the middle of a chord has no musical meaning, and continuing it would leave voices
    assigned under rules that no longer apply.

    Real-time: fixed arrays, no allocation, bounded work per event (at most kMaxVoices and
    kMaxHeldNotes iterations).
*/
class VoiceAllocator final : public NoteSink
{
public:
    static constexpr int kMaxVoices = 32;
    static constexpr int kMaxUnison = 8;

    /** Held notes remembered by the mono modes for last-note priority. When more are held, the
        oldest is forgotten (it still releases normally if it was sounding). */
    static constexpr int kMaxHeldNotes = 32;

    /** Unison voices are spread across this fraction of the stereo field. */
    static constexpr float kUnisonPanSpread = 0.7f;

    /** The engine to drive. Null drops every event. Set before audio starts. */
    void setTarget(VoiceTarget* newTarget) noexcept { target = newTarget; }

    /** Applies new settings. If the layout changed, releases every note first. RT-safe. */
    void setSettings(const AllocatorSettings& next) noexcept;

    /** Forgets every note and voice assignment without calling the target. */
    void reset() noexcept;

    void noteOn(const NoteOnEvent& event) noexcept override;
    void noteOff(const NoteOffEvent& event) noexcept override;
    void noteKill(std::uint32_t noteId) noexcept override;
    void noteExpression(std::uint32_t noteId, const NoteExpression& expression) noexcept override;

    /** Releases every sounding voice and forgets held notes (all notes off). */
    void releaseAll() noexcept;

    // ------------------------------------------------------------------------------- inspection

    [[nodiscard]] const AllocatorSettings& settings() const noexcept { return current; }

    /** Voices in use under the current settings. */
    [[nodiscard]] int activeVoiceCount() const noexcept { return clampedVoices(); }

    /** Voices per note under the current settings and mode. */
    [[nodiscard]] int voicesPerNote() const noexcept;

    /** The note id a slot was last started for, or 0 if never. */
    [[nodiscard]] std::uint32_t slotNoteId(int slot) const noexcept;

    /** True while the slot's note is held (its gate is on). */
    [[nodiscard]] bool slotHeld(int slot) const noexcept;

    /** Notes held in the mono modes' stack. */
    [[nodiscard]] int heldNoteCount() const noexcept { return heldCount; }

private:
    struct Slot
    {
        std::uint32_t noteId = 0;
        std::uint8_t note = 0;
        bool held = false;
        bool assigned = false;
        std::uint64_t started = 0; ///< order in which the slot was last started
    };

    struct HeldNote
    {
        std::uint32_t noteId = 0;
        std::uint8_t channel = 0;
        std::uint8_t note = 0;
        float velocity = 0.0f;
        NoteExpression expression{};
    };

    [[nodiscard]] bool monoMode() const noexcept { return current.mode != VoiceModeSetting::Poly; }

    [[nodiscard]] int clampedVoices() const noexcept;

    void polyNoteOn(const NoteOnEvent& event) noexcept;
    void monoNoteOn(const NoteOnEvent& event) noexcept;
    void monoNoteOff(std::uint32_t noteId, float releaseVelocity, bool kill) noexcept;

    /** Starts slot `slot` as voice `index` of a `count`-voice unison group. */
    void startSlot(int slot, const HeldNote& note, int index, int count, bool legato, bool glide) noexcept;

    /** The best slot for a new poly note, excluding those already chosen for it. */
    [[nodiscard]] int chooseSlot(std::uint8_t note, const std::array<bool, kMaxVoices>& taken) const noexcept;

    [[nodiscard]] bool sounding(int slot) const noexcept;

    void pushHeld(const HeldNote& note) noexcept;
    void removeHeld(int index) noexcept;
    [[nodiscard]] int findHeld(std::uint32_t noteId) const noexcept;

    VoiceTarget* target = nullptr;
    AllocatorSettings current{};

    std::array<Slot, kMaxVoices> slots{};
    std::uint64_t startCounter = 0;

    std::array<HeldNote, kMaxHeldNotes> heldNotes{};
    int heldCount = 0;

    /** The note the mono modes are playing, or 0 if none. */
    std::uint32_t monoNoteId = 0;
};

} // namespace relic
