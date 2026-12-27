#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace relic
{

// The MIDI input layer: raw MIDI 1.0 channel messages in, note events and per-note expression out.
//
// Where it sits (docs/ARCHITECTURE.md §1, §6):
//
//     host MIDI ──▶ MidiRouter ──▶ NoteSink (the VoiceAllocator) ──▶ engine voices
//
// The router owns everything a MIDI stream means and nothing about voices. It knows which keys are
// down, which are held by a pedal, which channels form an MPE zone, what each channel's pitch bend
// range is, and what every note's bend, pressure and slide are. It never knows how many voices
// exist or which one a note landed on: that is the allocator's job, and the allocator never parses
// MIDI. Engines see neither (they receive startVoice / updateVoiceExpression).
//
// Real-time contract: every member function is noexcept, allocates nothing, locks nothing and does
// work bounded by a constant (at most 16 × 128 key slots per message). All storage is inline in the
// object; construct it off the audio thread.
//
// What "proper" means here, message by message:
//
//   Notes        note-on, note-off (with release velocity), note-on velocity 0 as note-off,
//                high-resolution velocity (CC 88 prefix, MIDI CA-031) for both, retrigger of a key
//                that is still sounding (the old note is released first, so ids never alias).
//   Pedals       sustain (CC 64) and sostenuto (CC 66), per channel, and zone-wide in MPE when sent
//                on the zone's master channel.
//   Channel mode CC 120 all sound off (kill), CC 121 reset all controllers (RP-015's list),
//                CC 123–127 all notes off (pedals still hold, as the MIDI spec requires).
//   RPN          RPN 0 pitch bend sensitivity (semitones and cents) per channel, RPN 6 MPE
//                configuration (MCM). NRPN selection is tracked so its data entry is not misread as
//                an RPN.
//   MPE          lower and upper zones, configured by MCM with the overlap rule of the MPE spec
//                (the newer zone wins, the older one shrinks); member bend added to master bend;
//                per-note pressure (channel pressure on the note's member channel) and slide
//                (CC 74); MCM resets the zone's bend ranges to 2 (master) and 48 (member).
//   Non-MPE      channel-wide bend with that channel's range; polyphonic aftertouch as per-note
//                pressure when the controller sends it, channel pressure otherwise.
//   Globals      mod wheel (14-bit, CC 1 + CC 33), pitch bend, channel pressure and the last value
//                of every CC, for the global modulation sources and MIDI learn.
//
// Deliberately not handled: program change (Relic has its own preset browser, Phase 7), system messages and
// SysEx, data increment/decrement (CC 96/97), MIDI 2.0 UMP (hosts hand JUCE plugins MIDI 1.0), and
// the omni/mono mode switches beyond their all-notes-off meaning. See docs/DECISIONS.md ADR-019.

/** The continuous per-note dimensions. Values a voice reads, already in musical units. */
struct NoteExpression
{
    /** Total pitch offset in semitones: the note's own bend plus, in MPE, its zone master's. */
    float bendSemitones = 0.0f;

    /** -1..1: the note's own channel's bend wheel as a fraction of its travel, whatever the bend
        range. In MPE, the member channel's bend without the master's. The `mpe.bend` mod source. */
    float bend = 0.0f;

    /** 0..1. Per-note pressure in MPE or from polyphonic aftertouch; channel pressure otherwise. */
    float pressure = 0.0f;

    /** 0..1, from CC 74. Starts at 64/127, the value the MPE spec tells receivers to assume. */
    float slide = 64.0f / 127.0f;
};

struct NoteOnEvent
{
    /** Unique among sounding notes; never 0. The allocator keys voices by this, not by note number:
        in MPE two notes with the same number on different channels are different notes. */
    std::uint32_t noteId = 0;
    std::uint8_t channel = 0; ///< 0-based
    std::uint8_t note = 0;
    float velocity = 0.0f; ///< 0..1; (0, 1] in practice, since velocity 0 is a note-off
    NoteExpression expression{};
};

struct NoteOffEvent
{
    std::uint32_t noteId = 0;
    std::uint8_t channel = 0;
    std::uint8_t note = 0;
    float releaseVelocity = 64.0f / 127.0f; ///< 0..1; 64/127 when the controller sent none
};

/** Receives what the router decides. The VoiceAllocator implements it (Phase 3).

    Called synchronously from MidiRouter, on the audio thread, in message order. A caller that
    wants sample-accurate timing renders up to each message's sample position before handing the
    message to the router, so every call here happens "at" that position.
*/
class NoteSink
{
public:
    virtual void noteOn(const NoteOnEvent& event) noexcept = 0;

    /** The note should enter its release. It may still sound for a long time after this. */
    virtual void noteOff(const NoteOffEvent& event) noexcept = 0;

    /** The note must go silent now (all sound off, or the MPE layout changed under it). The
        allocator still fades it over a few milliseconds rather than cutting it: a kill is "stop",
        not "click". */
    virtual void noteKill(std::uint32_t noteId) noexcept = 0;

    /** The note's expression changed. Sent for every note that is still held, by key or pedal. */
    virtual void noteExpression(std::uint32_t noteId, const NoteExpression& expression) noexcept = 0;

protected:
    NoteSink() = default;
    ~NoteSink() = default;
    NoteSink(const NoteSink&) = default;
    NoteSink& operator=(const NoteSink&) = default;
    NoteSink(NoteSink&&) = default;
    NoteSink& operator=(NoteSink&&) = default;
};

/** The user-facing settings, from the `global.mpe`, `global.bendRange` and `global.mpeBendRange`
    parameters. */
struct MidiSettings
{
    bool mpeEnabled = false;

    /** Semitones. Every channel's range when MPE is off; the zones' master-channel range when on. */
    float bendRange = 2.0f;

    /** Semitones. The zones' member-channel range when MPE is on. */
    float mpeBendRange = 48.0f;
};

/** Values for the global MIDI modulation sources (docs/ARCHITECTURE.md §5.1). In MPE mode only the
    zone master channels and channels outside every zone feed these; member channels are per-note. */
struct MidiSources
{
    float modWheel = 0.0f;        ///< 0..1, 14-bit when the controller sends CC 33
    float pitchBend = 0.0f;       ///< -1..1, unscaled by any bend range
    float channelPressure = 0.0f; ///< 0..1
    std::array<float, 128> cc{};  ///< 0..1, the last value of each controller, for MIDI learn
};

struct MpeLayout
{
    int lowerMemberChannels = 0; ///< 0 = no lower zone. Master is channel 1, members 2..n+1.
    int upperMemberChannels = 0; ///< 0 = no upper zone. Master is channel 16, members 15 down.
};

class MidiRouter
{
public:
    static constexpr int kNumChannels = 16;
    static constexpr int kNumNotes = 128;

    MidiRouter() noexcept;

    /** Forget every note and controller value and return to the power-on state, without sending
        anything. For prepareToPlay, where the voices are being reset too. */
    void reset() noexcept;

    /** Applies the parameter values. Call once per block before the block's messages.

        Bend ranges follow "most recent wins": a parameter change overrides whatever RPN 0 or an
        MCM set, and a later RPN 0 or MCM overrides the parameter until it next changes. Turning MPE
        on or off releases every sounding note, because the same channel means something different
        on each side of the switch. */
    void setSettings(const MidiSettings& next, NoteSink& sink) noexcept;

    /** One complete MIDI message (no running status, which is how hosts deliver them). Anything
        malformed or out of scope is ignored. */
    void handleMessage(std::span<const std::uint8_t> message, NoteSink& sink) noexcept;

    /** Every sounding note to its release, as if each key and pedal were let go. */
    void releaseAll(NoteSink& sink) noexcept;

    /** Every sounding note killed. For a transport stop or a panic, should the host ask for one. */
    void killAll(NoteSink& sink) noexcept;

    [[nodiscard]] const MidiSources& sources() const noexcept { return globals; }

    /** The MPE layout last configured by MCM (or the default lower zone of 15). Kept while MPE is
        off, and applied when it is turned on. */
    [[nodiscard]] MpeLayout layout() const noexcept;

    [[nodiscard]] bool mpeEnabled() const noexcept { return settings.mpeEnabled; }

    /** Sounding notes: held by a key, the sustain pedal or sostenuto. */
    [[nodiscard]] int numActiveNotes() const noexcept;

    /** Expression a note on this channel and key would have now. 0-based channel. */
    [[nodiscard]] NoteExpression expressionFor(int channel, int note) const noexcept;

    /** Effective pitch bend range in semitones for a note on this channel (member range for an MPE
        member channel, master range for a zone master, the channel's own range otherwise). */
    [[nodiscard]] float bendRangeFor(int channel) const noexcept;

private:
    enum class Role : std::uint8_t
    {
        None,   ///< MPE off, or outside every zone: an ordinary MIDI channel
        Master, ///< an MPE zone's master channel
        Member  ///< an MPE zone's member channel
    };

    struct Zone
    {
        int memberChannels = 0;
        float masterBendRange = 2.0f;
        float memberBendRange = 48.0f;
    };

    struct Key
    {
        std::uint32_t noteId = 0; ///< 0 = not sounding
        bool keyDown = false;
        bool sostenutoLatched = false;
        bool polyPressureSeen = false;
        float releaseVelocity = 64.0f / 127.0f;
    };

    struct Channel
    {
        int bendRaw = 8192;     ///< 14-bit, 8192 = centre
        int pressureRaw = 0;    ///< 7-bit
        int slideRaw = 64;      ///< CC 74, 7-bit
        float bendRange = 2.0f; ///< semitones, used when the channel's role is None
        bool sustain = false;
        bool sostenuto = false;
        int rpnMsb = 127; ///< 127/127 = null RPN
        int rpnLsb = 127;
        bool nrpnSelected = false;
        int bendRangeSemitones = 2; ///< RPN 0 data, kept so a cents LSB can refine it
        int bendRangeCents = 0;
        int velocityLsb = -1; ///< CC 88 prefix for the next note-on/off, or -1
        int activeNotes = 0;
        std::array<int, kNumNotes> polyPressureRaw{};
    };

    using ChannelMask = std::uint16_t;

    void noteOn(int channel, int note, float velocity, NoteSink& sink) noexcept;
    void noteOff(int channel, int note, float releaseVelocity, NoteSink& sink) noexcept;
    void controlChange(int channel, int controller, int value, NoteSink& sink) noexcept;
    void pitchBend(int channel, int value, NoteSink& sink) noexcept;
    void channelPressure(int channel, int value, NoteSink& sink) noexcept;
    void polyPressure(int channel, int note, int value, NoteSink& sink) noexcept;

    void dataEntry(int channel, bool isLsb, int value, NoteSink& sink) noexcept;
    void configureZone(int zoneIndex, int memberChannels, NoteSink& sink) noexcept;
    void setChannelBendRange(int channel, float semitones, NoteSink& sink) noexcept;
    void resetControllers(ChannelMask scope, bool feedsGlobals, NoteSink& sink) noexcept;
    void notesOff(ChannelMask scope, NoteSink& sink) noexcept;
    void killNotes(ChannelMask scope, NoteSink& sink) noexcept;
    void releaseUnheld(ChannelMask scope, NoteSink& sink) noexcept;
    void sendExpression(ChannelMask scope, NoteSink& sink) noexcept;
    void endNote(int channel, int note, float releaseVelocity, NoteSink& sink) noexcept;

    void rebuildRoles() noexcept;
    [[nodiscard]] ChannelMask scopeOf(int channel) const noexcept;
    [[nodiscard]] ChannelMask zoneMask(int zoneIndex) const noexcept;
    [[nodiscard]] int masterOf(int channel) const noexcept;
    [[nodiscard]] bool feedsGlobals(int channel) const noexcept;
    [[nodiscard]] bool pedalHolds(int channel) const noexcept;
    [[nodiscard]] std::uint32_t nextNoteId() noexcept;

    [[nodiscard]] Key& key(int channel, int note) noexcept;
    [[nodiscard]] const Key& key(int channel, int note) const noexcept;
    [[nodiscard]] Channel& chan(int channel) noexcept;
    [[nodiscard]] const Channel& chan(int channel) const noexcept;

    std::array<Key, static_cast<std::size_t>(kNumChannels) * kNumNotes> keys{};
    std::array<Channel, kNumChannels> channels{};
    std::array<Zone, 2> zones{};
    std::array<Role, kNumChannels> roles{};
    std::array<std::uint8_t, kNumChannels> zoneOfChannel{};

    MidiSettings settings{};

    MidiSources globals{};
    int modWheelMsb = 0;

    std::uint32_t lastNoteId = 0;
};

} // namespace relic
