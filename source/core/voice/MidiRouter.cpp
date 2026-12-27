#include "MidiRouter.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace relic
{

namespace
{

// Controller numbers (MIDI 1.0 Detailed Specification, Table III; RP-015; CA-031).
constexpr int kCcModWheel = 1;
constexpr int kCcDataEntry = 6;
constexpr int kCcExpression = 11;
constexpr int kCcModWheelLsb = 33;
constexpr int kCcDataEntryLsb = 38;
constexpr int kCcSustain = 64;
constexpr int kCcSostenuto = 66;
constexpr int kCcSoftPedal = 67;
constexpr int kCcSlide = 74; ///< MPE "timbre" / third dimension
constexpr int kCcHighResVelocity = 88;
constexpr int kCcNrpnLsb = 98;
constexpr int kCcNrpnMsb = 99;
constexpr int kCcRpnLsb = 100;
constexpr int kCcRpnMsb = 101;
constexpr int kCcAllSoundOff = 120;
constexpr int kCcResetAllControllers = 121;
constexpr int kCcAllNotesOff = 123;
constexpr int kCcLastChannelMode = 127; ///< 124–127 (omni/mono/poly) also mean all notes off

constexpr int kRpnPitchBendSensitivity = 0;
constexpr int kRpnMpeConfiguration = 6;

/** Pedals are switches; the MIDI spec puts the threshold at 64. */
constexpr int kPedalOnThreshold = 64;

constexpr int kBendCentre = 8192;
constexpr float kBendDown = 8192.0f; ///< centre − minimum
constexpr float kBendUp = 8191.0f;   ///< maximum − centre
constexpr float kSevenBitMax = 127.0f;
constexpr float kFourteenBitMax = 16383.0f;
constexpr int kSevenBitShift = 7;

constexpr float kDefaultReleaseVelocity = 64.0f / kSevenBitMax;

/** MPE spec §2.4: an MCM resets the zone's ranges to these. */
constexpr float kMpeDefaultMasterBendRange = 2.0f;
constexpr float kMpeDefaultMemberBendRange = 48.0f;

/** The spec's default layout for a receiver that has not been sent an MCM: one lower zone. */
constexpr int kMpeDefaultLowerMembers = 15;

/** A zone pair can hold 14 member channels between them (16 minus two masters). */
constexpr int kMaxMembersBesideOtherZone = 14;
constexpr int kMaxMemberChannels = 15;

/** Upper bound for any bend range. RPN 0 can say 127 semitones; nothing plays that, and 96 is the
    largest value MPE controllers offer. */
constexpr float kMaxBendRange = 96.0f;
constexpr float kCentsPerSemitone = 100.0f;
constexpr int kMaxCents = 99;

constexpr std::uint8_t kStatusMask = 0xF0;
constexpr std::uint8_t kChannelMask = 0x0F;
constexpr std::uint8_t kDataMask = 0x80;
constexpr std::uint8_t kNoteOff = 0x80;
constexpr std::uint8_t kNoteOn = 0x90;
constexpr std::uint8_t kPolyPressure = 0xA0;
constexpr std::uint8_t kControlChange = 0xB0;
constexpr std::uint8_t kProgramChange = 0xC0;
constexpr std::uint8_t kChannelPressure = 0xD0;
constexpr std::uint8_t kPitchBend = 0xE0;
constexpr std::uint8_t kSystem = 0xF0;

constexpr int kLowerZone = 0;
constexpr int kUpperZone = 1;
constexpr int kLowerMaster = 0;
constexpr int kUpperMaster = 15;

constexpr std::uint16_t kAllChannels = 0xFFFF;

[[nodiscard]] constexpr std::uint16_t bit(int channel) noexcept
{
    return static_cast<std::uint16_t>(1U << static_cast<unsigned>(channel));
}

[[nodiscard]] constexpr bool contains(std::uint16_t mask, int channel) noexcept
{
    return (mask & bit(channel)) != 0;
}

/** -1..1 with exact ±1 at the extremes: the down and up halves of the 14-bit range differ by one
    step, so a single divisor would leave full bend up at 0.99988. */
[[nodiscard]] float normaliseBend(int raw) noexcept
{
    const auto offset = static_cast<float>(raw - kBendCentre);
    return raw < kBendCentre ? offset / kBendDown : offset / kBendUp;
}

[[nodiscard]] float sevenBit(int value) noexcept
{
    return static_cast<float>(value) / kSevenBitMax;
}

[[nodiscard]] float clampRange(float semitones) noexcept
{
    return std::clamp(semitones, 0.0f, kMaxBendRange);
}

/** Parameter values arrive as floats; they are integral, but compare without -Wfloat-equal. */
[[nodiscard]] bool differs(float a, float b) noexcept
{
    constexpr float kSameValue = 1.0e-4f;
    return std::abs(a - b) > kSameValue;
}

} // namespace

MidiRouter::MidiRouter() noexcept
{
    reset();
}

void MidiRouter::reset() noexcept
{
    keys.fill(Key{});
    channels.fill(Channel{});

    for (auto& channel : channels)
        channel.bendRange = settings.bendRange;

    zones[kLowerZone] = Zone{ .memberChannels = kMpeDefaultLowerMembers,
                              .masterBendRange = settings.bendRange,
                              .memberBendRange = settings.mpeBendRange };
    zones[kUpperZone] = Zone{ .memberChannels = 0,
                              .masterBendRange = settings.bendRange,
                              .memberBendRange = settings.mpeBendRange };

    globals = MidiSources{};
    modWheelMsb = 0;

    // lastNoteId is deliberately kept: ids stay unique across resets, so a sink that outlives a
    // reset can never confuse a new note with one it still remembers.
    rebuildRoles();
}

void MidiRouter::setSettings(const MidiSettings& next, NoteSink& sink) noexcept
{
    if (next.mpeEnabled != settings.mpeEnabled)
    {
        // Released under the old roles, before any channel changes meaning.
        releaseAll(sink);
        settings.mpeEnabled = next.mpeEnabled;
        rebuildRoles();
    }

    const auto bendRange = clampRange(next.bendRange);
    const auto mpeBendRange = clampRange(next.mpeBendRange);
    bool rangesChanged = false;

    if (differs(bendRange, settings.bendRange))
    {
        settings.bendRange = bendRange;

        for (auto& channel : channels)
            channel.bendRange = bendRange;

        for (auto& zone : zones)
            zone.masterBendRange = bendRange;

        rangesChanged = true;
    }

    if (differs(mpeBendRange, settings.mpeBendRange))
    {
        settings.mpeBendRange = mpeBendRange;

        for (auto& zone : zones)
            zone.memberBendRange = mpeBendRange;

        rangesChanged = true;
    }

    if (rangesChanged)
        sendExpression(kAllChannels, sink);
}

void MidiRouter::handleMessage(std::span<const std::uint8_t> message, NoteSink& sink) noexcept
{
    if (message.empty())
        return;

    const auto status = message[0];

    // Data byte first (running status, which hosts never deliver) or a system message.
    if ((status & kDataMask) == 0 || status >= kSystem)
        return;

    const auto type = static_cast<std::uint8_t>(status & kStatusMask);
    const auto channel = static_cast<int>(status & kChannelMask);
    const std::size_t length = (type == kProgramChange || type == kChannelPressure) ? 2 : 3;

    if (message.size() < length)
        return;

    const auto data1 = message[1];
    const auto data2 = length == 3 ? message[2] : std::uint8_t{ 0 };

    // A data byte with the top bit set is not MIDI. Dropping the message is safer than masking it
    // into a plausible but wrong value.
    if (((data1 | data2) & kDataMask) != 0)
        return;

    const auto d1 = static_cast<int>(data1);
    const auto d2 = static_cast<int>(data2);
    auto& state = chan(channel);

    // CA-031: a CC 88 prefix extends the velocity of the next note-on or note-off on its channel.
    const auto velocity = [&state](int coarse) noexcept
    {
        if (state.velocityLsb < 0)
            return sevenBit(coarse);

        const auto fine = state.velocityLsb;
        state.velocityLsb = -1;
        return static_cast<float>((coarse << kSevenBitShift) | fine) / kFourteenBitMax;
    };

    switch (type)
    {
    case kNoteOff: noteOff(channel, d1, velocity(d2), sink); break;

    case kNoteOn:
        if (d2 == 0)
        {
            state.velocityLsb = -1;
            noteOff(channel, d1, kDefaultReleaseVelocity, sink);
        }
        else
        {
            noteOn(channel, d1, velocity(d2), sink);
        }
        break;

    case kPolyPressure: polyPressure(channel, d1, d2, sink); break;

    case kControlChange: controlChange(channel, d1, d2, sink); break;

    case kChannelPressure: channelPressure(channel, d1, sink); break;

    case kPitchBend: pitchBend(channel, d1 | (d2 << kSevenBitShift), sink); break;

    default:
        // Program change: Relic's presets live in its own browser (Phase 7), not in host
        // program slots.
        break;
    }
}

void MidiRouter::releaseAll(NoteSink& sink) noexcept
{
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        if (chan(channel).activeNotes == 0)
            continue;

        for (int note = 0; note < kNumNotes; ++note)
        {
            const auto& k = key(channel, note);

            if (k.noteId != 0)
                endNote(channel, note, k.keyDown ? kDefaultReleaseVelocity : k.releaseVelocity, sink);
        }
    }
}

void MidiRouter::killAll(NoteSink& sink) noexcept
{
    killNotes(kAllChannels, sink);
}

MpeLayout MidiRouter::layout() const noexcept
{
    return MpeLayout{ .lowerMemberChannels = zones[kLowerZone].memberChannels,
                      .upperMemberChannels = zones[kUpperZone].memberChannels };
}

int MidiRouter::numActiveNotes() const noexcept
{
    int total = 0;

    for (const auto& channel : channels)
        total += channel.activeNotes;

    return total;
}

NoteExpression MidiRouter::expressionFor(int channel, int note) const noexcept
{
    const auto& state = chan(channel);
    const auto& k = key(channel, note);

    NoteExpression expression;
    expression.bend = normaliseBend(state.bendRaw);
    expression.bendSemitones = expression.bend * bendRangeFor(channel);

    const auto index = static_cast<std::size_t>(channel);

    if (roles[index] == Role::Member)
    {
        // MPE spec §2.3: a member note follows its own channel's bend plus the zone master's.
        const auto& zone = zones[zoneOfChannel[index]];
        expression.bendSemitones += normaliseBend(chan(masterOf(channel)).bendRaw) * zone.masterBendRange;
    }

    expression.pressure = k.polyPressureSeen ? sevenBit(state.polyPressureRaw[static_cast<std::size_t>(note)])
                                             : sevenBit(state.pressureRaw);
    expression.slide = sevenBit(state.slideRaw);
    return expression;
}

float MidiRouter::bendRangeFor(int channel) const noexcept
{
    const auto index = static_cast<std::size_t>(channel);

    switch (roles[index])
    {
    case Role::Member: return zones[zoneOfChannel[index]].memberBendRange;
    case Role::Master: return zones[zoneOfChannel[index]].masterBendRange;
    case Role::None: break;
    }

    return chan(channel).bendRange;
}

// ------------------------------------------------------------------------------------- messages

void MidiRouter::noteOn(int channel, int note, float velocity, NoteSink& sink) noexcept
{
    auto& k = key(channel, note);

    // The same key again while its previous note still sounds (re-struck under the sustain pedal,
    // or a controller that skipped a note-off). Release the old note first so that one key never
    // owns two ids.
    if (k.noteId != 0)
        endNote(channel, note, kDefaultReleaseVelocity, sink);

    auto& state = chan(channel);
    state.polyPressureRaw[static_cast<std::size_t>(note)] = 0;

    k.noteId = nextNoteId();
    k.keyDown = true;
    ++state.activeNotes;

    sink.noteOn(NoteOnEvent{ .noteId = k.noteId,
                             .channel = static_cast<std::uint8_t>(channel),
                             .note = static_cast<std::uint8_t>(note),
                             .velocity = velocity,
                             .expression = expressionFor(channel, note) });
}

void MidiRouter::noteOff(int channel, int note, float releaseVelocity, NoteSink& sink) noexcept
{
    auto& k = key(channel, note);

    if (k.noteId == 0 || !k.keyDown)
        return;

    k.keyDown = false;
    k.releaseVelocity = releaseVelocity;

    if (k.sostenutoLatched || pedalHolds(channel))
        return; // the pedal's release will end it, with this release velocity

    endNote(channel, note, releaseVelocity, sink);
}

void MidiRouter::controlChange(int channel, int controller, int value, NoteSink& sink) noexcept
{
    auto& state = chan(channel);
    const bool global = feedsGlobals(channel);

    if (global && controller < kCcAllSoundOff)
        globals.cc[static_cast<std::size_t>(controller)] = sevenBit(value);

    switch (controller)
    {
    case kCcModWheel:
        if (global)
        {
            // The MSB alone is a complete 7-bit value; an LSB that follows refines it.
            modWheelMsb = value;
            globals.modWheel = sevenBit(value);
        }
        break;

    case kCcModWheelLsb:
        if (global)
            globals.modWheel = static_cast<float>((modWheelMsb << kSevenBitShift) | value) / kFourteenBitMax;
        break;

    case kCcSlide:
        if (state.slideRaw != value)
        {
            state.slideRaw = value;
            sendExpression(bit(channel), sink);
        }
        break;

    case kCcSustain:
    {
        const bool down = value >= kPedalOnThreshold;

        if (down != state.sustain)
        {
            state.sustain = down;

            if (!down)
                releaseUnheld(scopeOf(channel), sink);
        }
        break;
    }

    case kCcSostenuto:
    {
        const bool down = value >= kPedalOnThreshold;

        if (down == state.sostenuto)
            break;

        state.sostenuto = down;
        const auto scope = scopeOf(channel);

        // Sostenuto holds exactly the keys that are down at the moment it is pressed.
        for (int ch = 0; ch < kNumChannels; ++ch)
        {
            if (!contains(scope, ch) || chan(ch).activeNotes == 0)
                continue;

            for (int note = 0; note < kNumNotes; ++note)
            {
                auto& k = key(ch, note);

                if (k.noteId == 0)
                    continue;

                if (down)
                    k.sostenutoLatched = k.sostenutoLatched || k.keyDown;
                else
                    k.sostenutoLatched = false;
            }
        }

        if (!down)
            releaseUnheld(scope, sink);
        break;
    }

    case kCcHighResVelocity: state.velocityLsb = value; break;

    case kCcRpnMsb:
        state.rpnMsb = value;
        state.nrpnSelected = false;
        break;

    case kCcRpnLsb:
        state.rpnLsb = value;
        state.nrpnSelected = false;
        break;

    case kCcNrpnMsb:
    case kCcNrpnLsb: state.nrpnSelected = true; break;

    case kCcDataEntry: dataEntry(channel, false, value, sink); break;

    case kCcDataEntryLsb: dataEntry(channel, true, value, sink); break;

    case kCcAllSoundOff: killNotes(scopeOf(channel), sink); break;

    case kCcResetAllControllers: resetControllers(scopeOf(channel), global, sink); break;

    default:
        if (controller >= kCcAllNotesOff && controller <= kCcLastChannelMode)
            notesOff(scopeOf(channel), sink);
        break;
    }
}

void MidiRouter::pitchBend(int channel, int value, NoteSink& sink) noexcept
{
    if (feedsGlobals(channel))
        globals.pitchBend = normaliseBend(value);

    auto& state = chan(channel);

    if (state.bendRaw == value)
        return;

    state.bendRaw = value;

    // A zone master's bend moves every note in the zone; any other channel's moves only its own.
    sendExpression(scopeOf(channel), sink);
}

void MidiRouter::channelPressure(int channel, int value, NoteSink& sink) noexcept
{
    if (feedsGlobals(channel))
        globals.channelPressure = sevenBit(value);

    auto& state = chan(channel);

    if (state.pressureRaw == value)
        return;

    state.pressureRaw = value;

    // Only this channel's notes. Zone-wide pressure on an MPE master channel is what the global
    // channel-aftertouch source carries, and any voice can read that through the matrix; mixing it
    // into every note's own pressure would make the per-note dimension stop being per note.
    sendExpression(bit(channel), sink);
}

void MidiRouter::polyPressure(int channel, int note, int value, NoteSink& sink) noexcept
{
    auto& k = key(channel, note);

    if (k.noteId == 0)
        return; // pressure for a key that is not sounding has nothing to act on

    chan(channel).polyPressureRaw[static_cast<std::size_t>(note)] = value;
    k.polyPressureSeen = true;
    sink.noteExpression(k.noteId, expressionFor(channel, note));
}

// ------------------------------------------------------------------------------------ RPN / MPE

void MidiRouter::dataEntry(int channel, bool isLsb, int value, NoteSink& sink) noexcept
{
    auto& state = chan(channel);

    if (state.nrpnSelected || state.rpnMsb != 0)
        return;

    if (state.rpnLsb == kRpnPitchBendSensitivity)
    {
        if (isLsb)
        {
            state.bendRangeCents = std::min(value, kMaxCents);
        }
        else
        {
            // The MSB starts a new value; cents, if any, follow in the LSB.
            state.bendRangeSemitones = value;
            state.bendRangeCents = 0;
        }

        const auto semitones = static_cast<float>(state.bendRangeSemitones) +
                               static_cast<float>(state.bendRangeCents) / kCentsPerSemitone;
        setChannelBendRange(channel, clampRange(semitones), sink);
    }
    else if (state.rpnLsb == kRpnMpeConfiguration && !isLsb)
    {
        // An MCM is only meaningful on the two channels that can be zone masters.
        if (channel == kLowerMaster)
            configureZone(kLowerZone, value, sink);
        else if (channel == kUpperMaster)
            configureZone(kUpperZone, value, sink);
    }
}

void MidiRouter::configureZone(int zoneIndex, int memberChannels, NoteSink& sink) noexcept
{
    const auto oldScope = static_cast<std::uint16_t>(zoneMask(kLowerZone) | zoneMask(kUpperZone));
    const auto members = std::clamp(memberChannels, 0, kMaxMemberChannels);

    auto& zone = zones[static_cast<std::size_t>(zoneIndex)];
    zone.memberChannels = members;
    zone.masterBendRange = kMpeDefaultMasterBendRange;
    zone.memberBendRange = kMpeDefaultMemberBendRange;

    // MPE spec §2.2: zones may not overlap, and the zone configured most recently wins; the other
    // shrinks to fit and disappears if nothing is left of it.
    auto& other = zones[static_cast<std::size_t>(1 - zoneIndex)];
    other.memberChannels = std::min(other.memberChannels, std::max(0, kMaxMembersBesideOtherZone - members));

    rebuildRoles();

    if (!settings.mpeEnabled)
        return; // stored for when MPE is turned on; nothing sounding changes meaning

    // Notes on any channel whose role may have changed end here. Their channel no longer means
    // what it meant when they started, and continuing them would apply the wrong bend range.
    const auto scope = static_cast<std::uint16_t>(oldScope | zoneMask(kLowerZone) | zoneMask(kUpperZone));

    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        if (!contains(scope, channel) || chan(channel).activeNotes == 0)
            continue;

        for (int note = 0; note < kNumNotes; ++note)
        {
            if (key(channel, note).noteId != 0)
                endNote(channel, note, kDefaultReleaseVelocity, sink);
        }
    }
}

void MidiRouter::setChannelBendRange(int channel, float semitones, NoteSink& sink) noexcept
{
    const auto index = static_cast<std::size_t>(channel);
    auto& zone = zones[zoneOfChannel[index]];

    switch (roles[index])
    {
    case Role::Master:
        // MPE spec §2.4: RPN 0 on the master channel sets the master range for the zone.
        zone.masterBendRange = semitones;
        sendExpression(zoneMask(zoneOfChannel[index]), sink);
        return;

    case Role::Member:
        // ...and on any member channel, the range of every member channel in the zone.
        zone.memberBendRange = semitones;
        sendExpression(zoneMask(zoneOfChannel[index]), sink);
        return;

    case Role::None: break;
    }

    chan(channel).bendRange = semitones;
    sendExpression(bit(channel), sink);
}

// ---------------------------------------------------------------------------- channel-mode ops

void MidiRouter::resetControllers(std::uint16_t scope, bool feedsGlobalSources, NoteSink& sink) noexcept
{
    // RP-015's list: bend, pressure (channel and poly), pedals, RPN selection. Volume, pan, bank
    // and the bend range itself are deliberately left alone.
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        if (!contains(scope, channel))
            continue;

        auto& state = chan(channel);
        state.bendRaw = kBendCentre;
        state.pressureRaw = 0;
        state.polyPressureRaw.fill(0);
        state.sustain = false;
        state.sostenuto = false;
        state.rpnMsb = 127;
        state.rpnLsb = 127;
        state.nrpnSelected = false;
        state.velocityLsb = -1;

        for (int note = 0; note < kNumNotes; ++note)
        {
            auto& k = key(channel, note);
            k.polyPressureSeen = false;
            k.sostenutoLatched = false;
        }
    }

    if (feedsGlobalSources)
    {
        globals.modWheel = 0.0f;
        globals.pitchBend = 0.0f;
        globals.channelPressure = 0.0f;
        globals.cc[kCcModWheel] = 0.0f;
        globals.cc[kCcModWheelLsb] = 0.0f;
        globals.cc[kCcExpression] = 1.0f;
        globals.cc[kCcSustain] = 0.0f;
        globals.cc[kCcSostenuto] = 0.0f;
        globals.cc[kCcSoftPedal] = 0.0f;
        modWheelMsb = 0;
    }

    releaseUnheld(scope, sink);
    sendExpression(scope, sink);
}

void MidiRouter::notesOff(std::uint16_t scope, NoteSink& sink) noexcept
{
    // Each held key behaves as if released, so the pedals still hold what they hold. That is the
    // MIDI spec's meaning; a hard stop is CC 120.
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        if (!contains(scope, channel) || chan(channel).activeNotes == 0)
            continue;

        for (int note = 0; note < kNumNotes; ++note)
            noteOff(channel, note, kDefaultReleaseVelocity, sink);
    }
}

void MidiRouter::killNotes(std::uint16_t scope, NoteSink& sink) noexcept
{
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        auto& state = chan(channel);

        if (!contains(scope, channel) || state.activeNotes == 0)
            continue;

        for (int note = 0; note < kNumNotes; ++note)
        {
            auto& k = key(channel, note);

            if (k.noteId == 0)
                continue;

            sink.noteKill(k.noteId);
            k = Key{};
            --state.activeNotes;
        }
    }
}

void MidiRouter::releaseUnheld(std::uint16_t scope, NoteSink& sink) noexcept
{
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        if (!contains(scope, channel) || chan(channel).activeNotes == 0)
            continue;

        const bool held = pedalHolds(channel);

        for (int note = 0; note < kNumNotes; ++note)
        {
            const auto& k = key(channel, note);

            if (k.noteId != 0 && !k.keyDown && !k.sostenutoLatched && !held)
                endNote(channel, note, k.releaseVelocity, sink);
        }
    }
}

void MidiRouter::sendExpression(std::uint16_t scope, NoteSink& sink) noexcept
{
    for (int channel = 0; channel < kNumChannels; ++channel)
    {
        if (!contains(scope, channel) || chan(channel).activeNotes == 0)
            continue;

        for (int note = 0; note < kNumNotes; ++note)
        {
            const auto id = key(channel, note).noteId;

            if (id != 0)
                sink.noteExpression(id, expressionFor(channel, note));
        }
    }
}

void MidiRouter::endNote(int channel, int note, float releaseVelocity, NoteSink& sink) noexcept
{
    auto& k = key(channel, note);
    const auto id = k.noteId;

    k = Key{};
    --chan(channel).activeNotes;

    sink.noteOff(NoteOffEvent{ .noteId = id,
                               .channel = static_cast<std::uint8_t>(channel),
                               .note = static_cast<std::uint8_t>(note),
                               .releaseVelocity = releaseVelocity });
}

// ------------------------------------------------------------------------------------- helpers

void MidiRouter::rebuildRoles() noexcept
{
    roles.fill(Role::None);
    zoneOfChannel.fill(0);

    if (!settings.mpeEnabled)
        return;

    const auto lower = zones[kLowerZone].memberChannels;

    if (lower > 0)
    {
        roles[kLowerMaster] = Role::Master;

        for (int channel = kLowerMaster + 1; channel <= kLowerMaster + lower; ++channel)
            roles[static_cast<std::size_t>(channel)] = Role::Member;
    }

    const auto upper = zones[kUpperZone].memberChannels;

    if (upper > 0)
    {
        roles[kUpperMaster] = Role::Master;
        zoneOfChannel[kUpperMaster] = kUpperZone;

        for (int channel = kUpperMaster - upper; channel < kUpperMaster; ++channel)
        {
            roles[static_cast<std::size_t>(channel)] = Role::Member;
            zoneOfChannel[static_cast<std::size_t>(channel)] = kUpperZone;
        }
    }
}

std::uint16_t MidiRouter::scopeOf(int channel) const noexcept
{
    const auto index = static_cast<std::size_t>(channel);
    return roles[index] == Role::Master ? zoneMask(zoneOfChannel[index]) : bit(channel);
}

std::uint16_t MidiRouter::zoneMask(int zoneIndex) const noexcept
{
    const auto members = zones[static_cast<std::size_t>(zoneIndex)].memberChannels;

    if (members == 0)
        return 0;

    // Master plus members: channels 0..n for the lower zone, 15−n..15 for the upper.
    const auto span = (1U << static_cast<unsigned>(members + 1)) - 1U;
    const auto shift = zoneIndex == kLowerZone ? 0U : static_cast<unsigned>(kUpperMaster - members);
    return static_cast<std::uint16_t>(span << shift);
}

int MidiRouter::masterOf(int channel) const noexcept
{
    const auto index = static_cast<std::size_t>(channel);

    if (roles[index] == Role::None)
        return -1;

    return zoneOfChannel[index] == kLowerZone ? kLowerMaster : kUpperMaster;
}

bool MidiRouter::feedsGlobals(int channel) const noexcept
{
    return roles[static_cast<std::size_t>(channel)] != Role::Member;
}

bool MidiRouter::pedalHolds(int channel) const noexcept
{
    if (chan(channel).sustain)
        return true;

    // In MPE the master channel's pedal holds the whole zone (spec §2.5).
    const auto master = masterOf(channel);
    return master >= 0 && master != channel && chan(master).sustain;
}

std::uint32_t MidiRouter::nextNoteId() noexcept
{
    ++lastNoteId;

    if (lastNoteId == 0) // wrapped after 2^32 notes; 0 means "no note"
        ++lastNoteId;

    return lastNoteId;
}

MidiRouter::Key& MidiRouter::key(int channel, int note) noexcept
{
    return keys[static_cast<std::size_t>(channel) * kNumNotes + static_cast<std::size_t>(note)];
}

const MidiRouter::Key& MidiRouter::key(int channel, int note) const noexcept
{
    return keys[static_cast<std::size_t>(channel) * kNumNotes + static_cast<std::size_t>(note)];
}

MidiRouter::Channel& MidiRouter::chan(int channel) noexcept
{
    return channels[static_cast<std::size_t>(channel)];
}

const MidiRouter::Channel& MidiRouter::chan(int channel) const noexcept
{
    return channels[static_cast<std::size_t>(channel)];
}

} // namespace relic
