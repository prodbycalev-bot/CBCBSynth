// MidiRouter: the MIDI and MPE input layer.
//
// Each test names the rule it checks and, where there is one, the clause of the specification the
// rule comes from: the MIDI 1.0 Detailed Specification, RP-015 (reset all controllers), CA-031
// (high-resolution velocity) and the MPE specification (MIDI Polyphonic Expression 1.0).
//
// Channels in this file are 0-based, as on the wire: channel 0 is "MIDI channel 1".

#include "core/voice/MidiRouter.h"

#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <ranges>
#include <set>
#include <span>
#include <vector>

using Catch::Approx;
using relic::MidiRouter;
using relic::MidiSettings;
using relic::NoteExpression;
using relic::NoteOffEvent;
using relic::NoteOnEvent;
using relic::RtGuard;

namespace
{

struct Event
{
    enum class Kind
    {
        On,
        Off,
        Kill,
        Expression
    };

    Kind kind = Kind::On;
    std::uint32_t id = 0;
    int channel = -1;
    int note = -1;
    float velocity = 0.0f; ///< note-on velocity or note-off release velocity
    NoteExpression expression{};
};

/** Records everything, in order. Not for the RT-safety test: it allocates. */
class Recorder final : public relic::NoteSink
{
public:
    void noteOn(const NoteOnEvent& e) noexcept override
    {
        events.push_back(Event{ Event::Kind::On, e.noteId, e.channel, e.note, e.velocity, e.expression });
    }

    void noteOff(const NoteOffEvent& e) noexcept override
    {
        events.push_back(Event{ Event::Kind::Off, e.noteId, e.channel, e.note, e.releaseVelocity, {} });
    }

    void noteKill(std::uint32_t id) noexcept override
    {
        events.push_back(Event{ Event::Kind::Kill, id, -1, -1, 0.0f, {} });
    }

    void noteExpression(std::uint32_t id, const NoteExpression& expression) noexcept override
    {
        events.push_back(Event{ Event::Kind::Expression, id, -1, -1, 0.0f, expression });
    }

    [[nodiscard]] std::vector<Event> take()
    {
        auto taken = events;
        events.clear();
        return taken;
    }

    [[nodiscard]] std::vector<Event> ofKind(Event::Kind kind) const
    {
        std::vector<Event> out;
        std::copy_if(events.begin(),
                     events.end(),
                     std::back_inserter(out),
                     [kind](const Event& e) { return e.kind == kind; });
        return out;
    }

    /** The most recent expression sent for @p id. */
    [[nodiscard]] NoteExpression lastExpression(std::uint32_t id) const
    {
        for (const auto& e : std::ranges::reverse_view(events))
        {
            if (e.id == id && (e.kind == Event::Kind::Expression || e.kind == Event::Kind::On))
                return e.expression;
        }

        FAIL("no expression recorded for note " << id);
        return {};
    }

    std::vector<Event> events;
};

struct Fixture
{
    MidiRouter router;
    Recorder sink;

    explicit Fixture(MidiSettings settings = {}) { router.setSettings(settings, sink); }

    void send(std::initializer_list<int> bytes)
    {
        std::vector<std::uint8_t> message;

        for (const auto b : bytes)
            message.push_back(static_cast<std::uint8_t>(b));

        router.handleMessage(message, sink);
    }

    void noteOn(int channel, int note, int velocity) { send({ 0x90 | channel, note, velocity }); }

    void noteOff(int channel, int note, int velocity = 64) { send({ 0x80 | channel, note, velocity }); }

    void cc(int channel, int controller, int value) { send({ 0xB0 | channel, controller, value }); }

    void bend(int channel, int value) { send({ 0xE0 | channel, value & 0x7F, value >> 7 }); }

    void pressure(int channel, int value) { send({ 0xD0 | channel, value }); }

    void polyPressure(int channel, int note, int value) { send({ 0xA0 | channel, note, value }); }

    void rpn(int channel, int msb, int lsb, int dataMsb, int dataLsb = -1)
    {
        cc(channel, 101, msb);
        cc(channel, 100, lsb);
        cc(channel, 6, dataMsb);

        if (dataLsb >= 0)
            cc(channel, 38, dataLsb);
    }

    void mcm(int masterChannel, int memberChannels) { rpn(masterChannel, 0, 6, memberChannels); }

    /** Starts a note and returns its id. */
    std::uint32_t play(int channel, int note, int velocity = 100)
    {
        sink.events.clear();
        noteOn(channel, note, velocity);
        const auto ons = sink.ofKind(Event::Kind::On);
        REQUIRE(ons.size() == 1);
        return ons.front().id;
    }
};

MidiSettings mpeOn()
{
    MidiSettings settings;
    settings.mpeEnabled = true;
    return settings;
}

constexpr float kTolerance = 1.0e-6f;

} // namespace

// ------------------------------------------------------------------------------------------ notes

TEST_CASE("note-on and note-off produce matching events with 7-bit velocity", "[voice][midi]")
{
    Fixture f;
    f.noteOn(0, 60, 127);
    f.noteOn(3, 61, 64);
    f.noteOff(0, 60, 0);
    f.noteOff(3, 61, 127);

    const auto& e = f.sink.events;
    REQUIRE(e.size() == 4);

    CHECK(e[0].kind == Event::Kind::On);
    CHECK(e[0].channel == 0);
    CHECK(e[0].note == 60);
    CHECK(e[0].velocity == Approx(1.0f).margin(kTolerance));

    CHECK(e[1].kind == Event::Kind::On);
    CHECK(e[1].channel == 3);
    CHECK(e[1].velocity == Approx(64.0f / 127.0f).margin(kTolerance));

    CHECK(e[2].kind == Event::Kind::Off);
    CHECK(e[2].id == e[0].id);
    CHECK(e[2].velocity == Approx(0.0f).margin(kTolerance));

    CHECK(e[3].kind == Event::Kind::Off);
    CHECK(e[3].id == e[1].id);
    CHECK(e[3].velocity == Approx(1.0f).margin(kTolerance));

    CHECK(e[0].id != 0);
    CHECK(e[1].id != 0);
    CHECK(e[0].id != e[1].id);
    CHECK(f.router.numActiveNotes() == 0);
}

TEST_CASE("note-on with velocity 0 is a note-off with the neutral release velocity", "[voice][midi]")
{
    Fixture f;
    const auto id = f.play(0, 60);
    f.sink.events.clear();
    f.noteOn(0, 60, 0);

    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].kind == Event::Kind::Off);
    CHECK(f.sink.events[0].id == id);
    CHECK(f.sink.events[0].velocity == Approx(64.0f / 127.0f).margin(kTolerance));
}

TEST_CASE("a note-off for a key that is not sounding does nothing", "[voice][midi]")
{
    Fixture f;
    f.noteOff(0, 60);
    f.play(0, 60);
    f.sink.events.clear();
    f.noteOff(1, 60); // same key, other channel
    f.noteOff(0, 61); // other key

    CHECK(f.sink.events.empty());
    CHECK(f.router.numActiveNotes() == 1);
}

TEST_CASE("CC 88 extends the next note-on or note-off on its channel to 14 bits (CA-031)", "[voice][midi]")
{
    Fixture f;

    f.cc(0, 88, 0x40);
    f.noteOn(0, 60, 100);
    f.noteOn(0, 62, 100); // prefix consumed: plain 7-bit again
    f.cc(1, 88, 0x7F);
    f.noteOn(0, 64, 100); // prefix was for channel 1, not this one
    f.cc(0, 88, 0x10);
    f.noteOff(0, 60, 20);

    const auto& e = f.sink.events;
    REQUIRE(e.size() == 4);
    CHECK(e[0].velocity == Approx(static_cast<float>((100 << 7) | 0x40) / 16383.0f).margin(kTolerance));
    CHECK(e[1].velocity == Approx(100.0f / 127.0f).margin(kTolerance));
    CHECK(e[2].velocity == Approx(100.0f / 127.0f).margin(kTolerance));
    CHECK(e[3].kind == Event::Kind::Off);
    CHECK(e[3].velocity == Approx(static_cast<float>((20 << 7) | 0x10) / 16383.0f).margin(kTolerance));

    // Top of the range is exactly 1.
    f.cc(0, 88, 0x7F);
    f.noteOn(0, 70, 127);
    CHECK(f.sink.events.back().velocity == Approx(1.0f).margin(kTolerance));
}

TEST_CASE("re-striking a sounding key releases the old note first, so ids never alias", "[voice][midi]")
{
    Fixture f;
    f.cc(0, 64, 127); // sustain, so the first note is still sounding after its key-up

    const auto first = f.play(0, 60);
    f.noteOff(0, 60);
    f.sink.events.clear();
    f.noteOn(0, 60, 90);

    const auto& e = f.sink.events;
    REQUIRE(e.size() == 2);
    CHECK(e[0].kind == Event::Kind::Off);
    CHECK(e[0].id == first);
    CHECK(e[1].kind == Event::Kind::On);
    CHECK(e[1].id != first);
    CHECK(f.router.numActiveNotes() == 1);
}

// ----------------------------------------------------------------------------------------- pedals

TEST_CASE("the sustain pedal holds released keys until it lifts", "[voice][midi][pedal]")
{
    Fixture f;
    const auto held = f.play(0, 60);
    const auto stillDown = f.play(0, 64);

    f.cc(0, 64, 127);
    f.sink.events.clear();
    f.noteOff(0, 60, 30);

    CHECK(f.sink.events.empty());
    CHECK(f.router.numActiveNotes() == 2);

    f.cc(0, 64, 63); // below the threshold of 64: up
    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].kind == Event::Kind::Off);
    CHECK(f.sink.events[0].id == held);
    // The release velocity is the key's, not the pedal's.
    CHECK(f.sink.events[0].velocity == Approx(30.0f / 127.0f).margin(kTolerance));
    CHECK(f.router.numActiveNotes() == 1);

    f.sink.events.clear();
    f.noteOff(0, 64);
    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].id == stillDown);
}

TEST_CASE("the sustain pedal is per channel outside MPE", "[voice][midi][pedal]")
{
    Fixture f;
    f.play(0, 60);
    const auto other = f.play(1, 60);
    f.cc(0, 64, 127);
    f.sink.events.clear();
    f.noteOff(1, 60);

    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].id == other);
}

TEST_CASE("sostenuto holds exactly the keys that were down when it was pressed", "[voice][midi][pedal]")
{
    Fixture f;
    const auto before = f.play(0, 60);
    f.cc(0, 66, 127);
    const auto after = f.play(0, 64);

    f.sink.events.clear();
    f.noteOff(0, 60);
    f.noteOff(0, 64);

    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].id == after);

    f.sink.events.clear();
    f.cc(0, 66, 0);
    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].id == before);
    CHECK(f.router.numActiveNotes() == 0);
}

TEST_CASE("a note held by sostenuto and sustain ends only when both let go", "[voice][midi][pedal]")
{
    Fixture f;
    const auto id = f.play(0, 60);
    f.cc(0, 66, 127);
    f.cc(0, 64, 127);
    f.noteOff(0, 60);
    f.sink.events.clear();

    f.cc(0, 66, 0);
    CHECK(f.sink.events.empty());

    f.cc(0, 64, 0);
    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].id == id);
}

// --------------------------------------------------------------------------------- channel mode

TEST_CASE("all notes off releases keys, but pedals still hold (MIDI 1.0 spec)", "[voice][midi]")
{
    for (const int controller : { 123, 124, 125, 126, 127 })
    {
        Fixture f;
        f.play(0, 60);
        f.play(0, 62);
        f.cc(0, 64, 127);
        f.sink.events.clear();

        f.cc(0, controller, 0);
        CHECK(f.sink.events.empty());

        f.cc(0, 64, 0);
        CHECK(f.sink.ofKind(Event::Kind::Off).size() == 2);
        CHECK(f.router.numActiveNotes() == 0);
    }
}

TEST_CASE("all sound off kills everything on its channel, pedal or not", "[voice][midi]")
{
    Fixture f;
    const auto a = f.play(0, 60);
    f.play(1, 60);
    f.cc(0, 64, 127);
    f.sink.events.clear();

    f.cc(0, 120, 0);

    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].kind == Event::Kind::Kill);
    CHECK(f.sink.events[0].id == a);
    CHECK(f.router.numActiveNotes() == 1);

    // And a later pedal-up has nothing left to release on that channel.
    f.sink.events.clear();
    f.cc(0, 64, 0);
    CHECK(f.sink.events.empty());
}

TEST_CASE("reset all controllers restores RP-015's list and nothing else", "[voice][midi]")
{
    Fixture f;
    const auto id = f.play(0, 60);
    f.rpn(0, 0, 0, 12); // bend range: must survive the reset
    f.bend(0, 16383);
    f.pressure(0, 100);
    f.cc(0, 74, 10); // slide: not on RP-015's list
    f.cc(0, 1, 90);
    f.cc(0, 7, 80); // volume: not on the list either
    f.cc(0, 64, 127);
    f.noteOff(0, 60);
    f.sink.events.clear();

    f.cc(0, 121, 0);

    // The sustain pedal went up with the reset, which releases the held note.
    REQUIRE(!f.sink.ofKind(Event::Kind::Off).empty());
    CHECK(f.sink.ofKind(Event::Kind::Off).front().id == id);

    const auto e = f.router.expressionFor(0, 60);
    CHECK(e.bendSemitones == Approx(0.0f).margin(kTolerance));
    CHECK(e.pressure == Approx(0.0f).margin(kTolerance));
    CHECK(e.slide == Approx(10.0f / 127.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(0) == Approx(12.0f).margin(kTolerance));

    const auto& g = f.router.sources();
    CHECK(g.modWheel == Approx(0.0f).margin(kTolerance));
    CHECK(g.pitchBend == Approx(0.0f).margin(kTolerance));
    CHECK(g.channelPressure == Approx(0.0f).margin(kTolerance));
    CHECK(g.cc[11] == Approx(1.0f).margin(kTolerance));
    CHECK(g.cc[7] == Approx(80.0f / 127.0f).margin(kTolerance));
}

// ------------------------------------------------------------------------------ bend and RPN 0

TEST_CASE("pitch bend reaches exactly plus or minus the range at the 14-bit extremes", "[voice][midi][bend]")
{
    Fixture f;
    const auto id = f.play(0, 60);

    f.bend(0, 16383);
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(2.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(id).bend == Approx(1.0f).margin(kTolerance));
    CHECK(f.router.sources().pitchBend == Approx(1.0f).margin(kTolerance));

    f.bend(0, 0);
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(-2.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(id).bend == Approx(-1.0f).margin(kTolerance));
    CHECK(f.router.sources().pitchBend == Approx(-1.0f).margin(kTolerance));

    f.bend(0, 8192);
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(0.0f).margin(kTolerance));

    f.bend(0, 4096);
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(-1.0f).margin(kTolerance));
}

TEST_CASE("outside MPE a bend moves only its own channel's notes", "[voice][midi][bend]")
{
    Fixture f;
    const auto bent = f.play(0, 60);
    const auto other = f.play(1, 60);
    f.sink.events.clear();

    f.bend(0, 16383);

    const auto exprs = f.sink.ofKind(Event::Kind::Expression);
    REQUIRE(exprs.size() == 1);
    CHECK(exprs[0].id == bent);
    CHECK(f.router.expressionFor(1, 60).bendSemitones == Approx(0.0f).margin(kTolerance));
    static_cast<void>(other);
}

TEST_CASE("a repeated bend value sends nothing", "[voice][midi][bend]")
{
    Fixture f;
    f.play(0, 60);
    f.bend(0, 9000);
    f.sink.events.clear();
    f.bend(0, 9000);
    CHECK(f.sink.events.empty());
}

TEST_CASE("RPN 0 sets the channel's bend range in semitones and cents", "[voice][midi][rpn]")
{
    Fixture f;
    const auto id = f.play(2, 60);
    f.bend(2, 16383);

    f.rpn(2, 0, 0, 12, 50);
    CHECK(f.router.bendRangeFor(2) == Approx(12.5f).margin(kTolerance));
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(12.5f).margin(kTolerance));

    // Other channels keep the parameter's range.
    CHECK(f.router.bendRangeFor(3) == Approx(2.0f).margin(kTolerance));

    // A new MSB restarts the value: cents go back to zero until an LSB says otherwise.
    f.cc(2, 6, 7);
    CHECK(f.router.bendRangeFor(2) == Approx(7.0f).margin(kTolerance));
}

TEST_CASE("data entry after an NRPN or the null RPN does not touch the bend range", "[voice][midi][rpn]")
{
    Fixture f;

    f.cc(0, 99, 0); // NRPN 0,0
    f.cc(0, 98, 0);
    f.cc(0, 6, 24);
    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));

    f.rpn(0, 127, 127, 24); // null RPN
    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));

    f.rpn(0, 0, 1, 24); // RPN 1, fine tuning: not handled
    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));

    // Selecting an RPN again after the NRPN makes data entry count once more.
    f.rpn(0, 0, 0, 24);
    CHECK(f.router.bendRangeFor(0) == Approx(24.0f).margin(kTolerance));
}

TEST_CASE("bend range: the most recent of the parameter and RPN 0 wins", "[voice][midi][rpn]")
{
    Fixture f;
    f.rpn(0, 0, 0, 7);
    CHECK(f.router.bendRangeFor(0) == Approx(7.0f).margin(kTolerance));

    // An unchanged parameter does not undo the controller's choice...
    MidiSettings settings;
    f.router.setSettings(settings, f.sink);
    CHECK(f.router.bendRangeFor(0) == Approx(7.0f).margin(kTolerance));

    // ...a changed one does, on every channel.
    settings.bendRange = 12.0f;
    f.router.setSettings(settings, f.sink);
    CHECK(f.router.bendRangeFor(0) == Approx(12.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(9) == Approx(12.0f).margin(kTolerance));

    // ...and a later RPN wins again.
    f.rpn(0, 0, 0, 3);
    CHECK(f.router.bendRangeFor(0) == Approx(3.0f).margin(kTolerance));
}

// --------------------------------------------------------------------- pressure, slide, globals

TEST_CASE("polyphonic aftertouch is per-note pressure; channel pressure covers the rest", "[voice][midi]")
{
    Fixture f;
    const auto a = f.play(0, 60);
    const auto b = f.play(0, 64);

    f.pressure(0, 50);
    CHECK(f.sink.lastExpression(a).pressure == Approx(50.0f / 127.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(b).pressure == Approx(50.0f / 127.0f).margin(kTolerance));

    f.polyPressure(0, 60, 120);
    CHECK(f.sink.lastExpression(a).pressure == Approx(120.0f / 127.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(b).pressure == Approx(50.0f / 127.0f).margin(kTolerance));

    // Once a key has had poly pressure, that is its pressure; channel pressure is for keys without.
    f.pressure(0, 10);
    CHECK(f.sink.lastExpression(a).pressure == Approx(120.0f / 127.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(b).pressure == Approx(10.0f / 127.0f).margin(kTolerance));

    // Poly pressure does not feed the global channel-aftertouch source.
    CHECK(f.router.sources().channelPressure == Approx(10.0f / 127.0f).margin(kTolerance));

    // A new note on the same key starts without the old key's poly pressure.
    f.noteOff(0, 60);
    const auto again = f.play(0, 60);
    CHECK(f.sink.lastExpression(again).pressure == Approx(10.0f / 127.0f).margin(kTolerance));
}

TEST_CASE("slide comes from CC 74 and starts at 64", "[voice][midi]")
{
    Fixture f;
    const auto id = f.play(0, 60);
    CHECK(f.sink.lastExpression(id).slide == Approx(64.0f / 127.0f).margin(kTolerance));

    f.cc(0, 74, 127);
    CHECK(f.sink.lastExpression(id).slide == Approx(1.0f).margin(kTolerance));
}

TEST_CASE("global sources: 14-bit mod wheel, every CC, bend and channel pressure", "[voice][midi]")
{
    Fixture f;
    const auto& g = f.router.sources();

    f.cc(3, 1, 64);
    CHECK(g.modWheel == Approx(64.0f / 127.0f).margin(kTolerance));
    f.cc(3, 33, 0x7F);
    CHECK(g.modWheel == Approx(static_cast<float>((64 << 7) | 0x7F) / 16383.0f).margin(kTolerance));
    f.cc(3, 1, 127);
    CHECK(g.modWheel == Approx(1.0f).margin(kTolerance));

    f.cc(5, 21, 100);
    CHECK(g.cc[21] == Approx(100.0f / 127.0f).margin(kTolerance));

    f.pressure(7, 127);
    CHECK(g.channelPressure == Approx(1.0f).margin(kTolerance));
}

// ------------------------------------------------------------------------------------------- MPE

TEST_CASE("MPE default layout is a lower zone of 15 members", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    CHECK(f.router.mpeEnabled());
    CHECK(f.router.layout().lowerMemberChannels == 15);
    CHECK(f.router.layout().upperMemberChannels == 0);
    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(1) == Approx(48.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(15) == Approx(48.0f).margin(kTolerance));
}

TEST_CASE("MPE: a member note's bend is its own plus its zone master's (spec section 2.3)",
          "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    const auto a = f.play(1, 60);
    const auto b = f.play(2, 64);

    f.bend(1, 16383);
    CHECK(f.sink.lastExpression(a).bendSemitones == Approx(48.0f).margin(kTolerance));
    CHECK(f.router.expressionFor(2, 64).bendSemitones == Approx(0.0f).margin(kTolerance));

    f.sink.events.clear();
    f.bend(0, 16383); // master: the whole zone moves, by the master range
    CHECK(f.sink.ofKind(Event::Kind::Expression).size() == 2);
    CHECK(f.sink.lastExpression(a).bendSemitones == Approx(50.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(b).bendSemitones == Approx(2.0f).margin(kTolerance));
}

TEST_CASE("MPE: expression sent before the note-on is the note's starting expression", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    f.bend(5, 8192 + 4096);
    f.pressure(5, 30);
    f.cc(5, 74, 100);
    f.sink.events.clear();

    f.noteOn(5, 60, 100);

    REQUIRE(f.sink.events.size() == 1);
    const auto& start = f.sink.events[0].expression;
    CHECK(start.bendSemitones == Approx(48.0f * 4096.0f / 8191.0f).margin(1.0e-4f));
    CHECK(start.pressure == Approx(30.0f / 127.0f).margin(kTolerance));
    CHECK(start.slide == Approx(100.0f / 127.0f).margin(kTolerance));
}

TEST_CASE("MPE: member channels are per-note and do not move the global sources", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    const auto& g = f.router.sources();

    f.bend(3, 16383);
    f.pressure(3, 127);
    f.cc(3, 1, 127);
    CHECK(g.pitchBend == Approx(0.0f).margin(kTolerance));
    CHECK(g.channelPressure == Approx(0.0f).margin(kTolerance));
    CHECK(g.modWheel == Approx(0.0f).margin(kTolerance));

    // The master channel is the zone's global channel.
    f.bend(0, 0);
    f.pressure(0, 127);
    f.cc(0, 1, 127);
    CHECK(g.pitchBend == Approx(-1.0f).margin(kTolerance));
    CHECK(g.channelPressure == Approx(1.0f).margin(kTolerance));
    CHECK(g.modWheel == Approx(1.0f).margin(kTolerance));
}

TEST_CASE("MPE: the master channel's pedal holds the whole zone (spec section 2.5)",
          "[voice][midi][mpe][pedal]")
{
    Fixture f(mpeOn());
    const auto a = f.play(1, 60);
    const auto b = f.play(2, 64);
    f.cc(0, 64, 127);
    f.noteOff(1, 60);
    f.noteOff(2, 64);
    f.sink.events.clear();

    f.cc(0, 64, 0);

    const auto offs = f.sink.ofKind(Event::Kind::Off);
    REQUIRE(offs.size() == 2);
    CHECK(std::set<std::uint32_t>{ offs[0].id, offs[1].id } == std::set<std::uint32_t>{ a, b });
}

TEST_CASE("MPE: all sound off on the master channel covers the zone", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    f.play(1, 60);
    f.play(9, 64);
    f.sink.events.clear();

    f.cc(0, 120, 0);
    CHECK(f.sink.ofKind(Event::Kind::Kill).size() == 2);

    // On a member channel it covers only that channel.
    f.play(1, 60);
    f.play(9, 64);
    f.sink.events.clear();
    f.cc(9, 120, 0);
    CHECK(f.sink.ofKind(Event::Kind::Kill).size() == 1);
}

TEST_CASE("MCM configures zones; the newer zone wins and the older shrinks (spec section 2.2)",
          "[voice][midi][mpe]")
{
    Fixture f(mpeOn());

    f.mcm(0, 7);
    CHECK(f.router.layout().lowerMemberChannels == 7);
    CHECK(f.router.layout().upperMemberChannels == 0);

    f.mcm(15, 7);
    CHECK(f.router.layout().lowerMemberChannels == 7);
    CHECK(f.router.layout().upperMemberChannels == 7);

    f.mcm(15, 10);
    CHECK(f.router.layout().upperMemberChannels == 10);
    CHECK(f.router.layout().lowerMemberChannels == 4);

    f.mcm(0, 15);
    CHECK(f.router.layout().lowerMemberChannels == 15);
    CHECK(f.router.layout().upperMemberChannels == 0);

    f.mcm(0, 0);
    CHECK(f.router.layout().lowerMemberChannels == 0);

    // Only channels 1 and 16 can carry an MCM.
    f.mcm(5, 3);
    CHECK(f.router.layout().lowerMemberChannels == 0);
    CHECK(f.router.layout().upperMemberChannels == 0);
}

TEST_CASE("MCM: channel roles follow the layout", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    f.mcm(0, 3);  // lower: master 0, members 1..3
    f.mcm(15, 2); // upper: master 15, members 13..14

    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(3) == Approx(48.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(4) == Approx(2.0f).margin(kTolerance)); // outside: ordinary
    CHECK(f.router.bendRangeFor(12) == Approx(2.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(13) == Approx(48.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(15) == Approx(2.0f).margin(kTolerance));

    // A channel outside both zones behaves like any non-MPE channel, and feeds the globals.
    const auto id = f.play(7, 60);
    f.bend(7, 16383);
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(2.0f).margin(kTolerance));
    CHECK(f.router.sources().pitchBend == Approx(1.0f).margin(kTolerance));

    // The upper master bends only the upper zone.
    const auto upper = f.play(14, 60);
    const auto lower = f.play(2, 60);
    f.bend(15, 16383);
    CHECK(f.sink.lastExpression(upper).bendSemitones == Approx(2.0f).margin(kTolerance));
    CHECK(f.router.expressionFor(2, 60).bendSemitones == Approx(0.0f).margin(kTolerance));
    static_cast<void>(lower);
}

TEST_CASE("MCM resets the zone's bend ranges to 2 and 48 (spec section 2.4)", "[voice][midi][mpe]")
{
    MidiSettings settings = mpeOn();
    settings.mpeBendRange = 24.0f;
    settings.bendRange = 12.0f;
    Fixture f(settings);

    CHECK(f.router.bendRangeFor(1) == Approx(24.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(0) == Approx(12.0f).margin(kTolerance));

    f.mcm(0, 15);
    CHECK(f.router.bendRangeFor(1) == Approx(48.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));

    // A controller that wants another range follows its MCM with RPN 0.
    f.rpn(1, 0, 0, 24); // on a member: the range of every member in the zone
    CHECK(f.router.bendRangeFor(1) == Approx(24.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(15) == Approx(24.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(0) == Approx(2.0f).margin(kTolerance));

    f.rpn(0, 0, 0, 7); // on the master: the master range only
    CHECK(f.router.bendRangeFor(0) == Approx(7.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(1) == Approx(24.0f).margin(kTolerance));
}

TEST_CASE("MCM with MPE on releases the notes on channels whose role changed", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    f.play(1, 60);
    f.play(2, 62);
    f.sink.events.clear();

    f.mcm(15, 3); // upper zone takes channels 12..15; the lower zone shrinks to members 1..11

    // Both zones' channels before and after: every note in them ends.
    CHECK(f.sink.ofKind(Event::Kind::Off).size() == 2);
    CHECK(f.router.numActiveNotes() == 0);
}

TEST_CASE("MCM with MPE off is stored for later and touches nothing sounding", "[voice][midi][mpe]")
{
    Fixture f;
    const auto id = f.play(1, 60);
    f.sink.events.clear();

    f.mcm(0, 5);
    CHECK(f.sink.events.empty());
    CHECK(f.router.layout().lowerMemberChannels == 5);
    CHECK(f.router.bendRangeFor(1) == Approx(2.0f).margin(kTolerance)); // still an ordinary channel

    // Turning MPE on releases the sounding note and brings the stored layout into force.
    f.router.setSettings(mpeOn(), f.sink);
    REQUIRE(f.sink.ofKind(Event::Kind::Off).size() == 1);
    CHECK(f.sink.ofKind(Event::Kind::Off).front().id == id);
    CHECK(f.router.bendRangeFor(1) == Approx(48.0f).margin(kTolerance));
    CHECK(f.router.bendRangeFor(6) == Approx(2.0f).margin(kTolerance));
}

TEST_CASE("toggling MPE releases every note, including pedal-held ones", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    f.play(1, 60);
    f.play(2, 60);
    f.cc(0, 64, 127);
    f.noteOff(1, 60);
    f.sink.events.clear();

    f.router.setSettings(MidiSettings{}, f.sink);

    CHECK(f.sink.ofKind(Event::Kind::Off).size() == 2);
    CHECK(f.router.numActiveNotes() == 0);
    CHECK_FALSE(f.router.mpeEnabled());
}

TEST_CASE("the MPE bend range parameter sets every zone's member range", "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    const auto id = f.play(4, 60);
    f.bend(4, 16383);

    MidiSettings settings = mpeOn();
    settings.mpeBendRange = 12.0f;
    f.router.setSettings(settings, f.sink);

    CHECK(f.router.bendRangeFor(4) == Approx(12.0f).margin(kTolerance));
    CHECK(f.sink.lastExpression(id).bendSemitones == Approx(12.0f).margin(kTolerance));
}

TEST_CASE("in MPE two notes with the same number on different channels are different notes",
          "[voice][midi][mpe]")
{
    Fixture f(mpeOn());
    const auto a = f.play(1, 60);
    const auto b = f.play(2, 60);
    CHECK(a != b);

    f.sink.events.clear();
    f.noteOff(1, 60);
    REQUIRE(f.sink.events.size() == 1);
    CHECK(f.sink.events[0].id == a);
    CHECK(f.router.numActiveNotes() == 1);
}

// ----------------------------------------------------------------------------------- robustness

TEST_CASE("malformed and out-of-scope messages are ignored", "[voice][midi]")
{
    Fixture f;
    f.play(0, 60);
    f.sink.events.clear();

    f.router.handleMessage({}, f.sink);
    f.send({ 0x40, 0x40 });             // data byte where a status should be (running status)
    f.send({ 0x90, 0x40 });             // note-on one byte short
    f.send({ 0x90, 0xC0, 0x40 });       // data byte with the top bit set
    f.send({ 0xE0, 0x00, 0x80 });       // bend with a bad MSB
    f.send({ 0xF0, 0x7E, 0x7F, 0xF7 }); // SysEx
    f.send({ 0xF8 });                   // clock
    f.send({ 0xC0, 0x05 });             // program change
    f.send({ 0xB0, 0x40 });             // CC one byte short

    CHECK(f.sink.events.empty());
    CHECK(f.router.numActiveNotes() == 1);
}

TEST_CASE("all 2048 channel/key slots can sound at once and all are released", "[voice][midi]")
{
    Fixture f;

    for (int channel = 0; channel < MidiRouter::kNumChannels; ++channel)
        for (int note = 0; note < MidiRouter::kNumNotes; ++note)
            f.noteOn(channel, note, 100);

    CHECK(f.router.numActiveNotes() == 2048);

    std::set<std::uint32_t> ids;
    for (const auto& e : f.sink.events)
        ids.insert(e.id);
    CHECK(ids.size() == 2048);
    CHECK(ids.count(0) == 0);

    f.sink.events.clear();
    f.router.releaseAll(f.sink);
    CHECK(f.sink.ofKind(Event::Kind::Off).size() == 2048);
    CHECK(f.router.numActiveNotes() == 0);
}

TEST_CASE("reset forgets notes and controllers without sending anything", "[voice][midi]")
{
    Fixture f(mpeOn());
    f.play(1, 60);
    f.bend(0, 0);
    f.mcm(15, 4);
    f.sink.events.clear();

    f.router.reset();

    CHECK(f.sink.events.empty());
    CHECK(f.router.numActiveNotes() == 0);
    CHECK(f.router.sources().pitchBend == Approx(0.0f).margin(kTolerance));
    CHECK(f.router.layout().lowerMemberChannels == 15);
    CHECK(f.router.layout().upperMemberChannels == 0);
    CHECK(f.router.mpeEnabled()); // settings are the parameters' business, not reset's
}

namespace
{

/** Checks the sink-side contract on a random stream without allocating: every note-off, kill and
    expression names a note that is on, and no id is started twice. Ids are sequential from 1, so a
    preallocated array indexed by id is enough. */
class ContractChecker final : public relic::NoteSink
{
public:
    explicit ContractChecker(std::size_t maxIds)
        : state(maxIds + 1, 0)
    {
    }

    void noteOn(const NoteOnEvent& e) noexcept override
    {
        if (e.noteId == 0 || e.noteId >= state.size() || state[e.noteId] != 0)
            ++violations;
        else
            state[e.noteId] = 1;

        // A note-on's velocity is in (0, 1]; velocity 0 is a note-off. within() also rejects NaN.
        if (!within(e.velocity, std::nextafter(0.0f, 1.0f), 1.0f))
            ++violations;

        checkExpression(e.expression);
        ++live;
    }

    void noteOff(const NoteOffEvent& e) noexcept override { end(e.noteId); }

    void noteKill(std::uint32_t id) noexcept override { end(id); }

    void noteExpression(std::uint32_t id, const NoteExpression& expression) noexcept override
    {
        if (id >= state.size() || state[id] != 1)
            ++violations;

        checkExpression(expression);
    }

    std::vector<std::uint8_t> state; ///< 0 never started, 1 on, 2 ended
    int live = 0;
    int violations = 0;

private:
    void end(std::uint32_t id) noexcept
    {
        if (id >= state.size() || state[id] != 1)
            ++violations;
        else
            state[id] = 2;

        --live;
    }

    /** False for NaN and infinities as well as out-of-range values. */
    [[nodiscard]] static bool within(float value, float lo, float hi) noexcept
    {
        return std::isfinite(value) && value >= lo && value <= hi;
    }

    void checkExpression(const NoteExpression& e) noexcept
    {
        // 96 semitones of member range plus 48 of master: the most any combination can reach.
        constexpr float kMaxBend = 96.0f + 48.0f;

        const bool valid = within(e.bendSemitones, -kMaxBend, kMaxBend) && within(e.pressure, 0.0f, 1.0f) &&
                           within(e.slide, 0.0f, 1.0f);

        if (!valid)
            ++violations;
    }
};

} // namespace

TEST_CASE("random MIDI keeps the sink contract and never allocates", "[voice][midi][rt-safety]")
{
    constexpr int kMessages = 200000;

    relic::Rng rng(0x5EEDF00DULL);
    MidiRouter router;
    ContractChecker sink(static_cast<std::size_t>(kMessages) + 1);

    // Weighted towards what exercises state: notes, pedals, RPN and MCM traffic, bends.
    const auto draw = [&rng](int n)
    { return static_cast<int>(rng.nextBits() % static_cast<std::uint32_t>(n)); };

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    {
        const RtGuard::Scope scope;
        std::array<std::uint8_t, 3> message{};

        for (int i = 0; i < kMessages; ++i)
        {
            // A settings change now and then, MPE flips included.
            if (draw(5000) == 0)
            {
                MidiSettings settings;
                settings.mpeEnabled = draw(2) == 0;
                settings.bendRange = static_cast<float>(draw(49));
                settings.mpeBendRange = static_cast<float>(draw(97));
                router.setSettings(settings, sink);
            }

            const int channel = draw(16);
            const int kind = draw(10);
            std::size_t length = 3;

            switch (kind)
            {
            case 0:
            case 1:
            case 2:
                message = { static_cast<std::uint8_t>(0x90 | channel),
                            static_cast<std::uint8_t>(draw(128)),
                            static_cast<std::uint8_t>(draw(128)) };
                break;
            case 3:
            case 4:
                message = { static_cast<std::uint8_t>(0x80 | channel),
                            static_cast<std::uint8_t>(draw(128)),
                            static_cast<std::uint8_t>(draw(128)) };
                break;
            case 5:
            {
                // Controllers that carry state, plus anything.
                constexpr std::array<int, 14> kInteresting{ 1,  6,  33, 38,  64,  66,  74,
                                                            88, 98, 99, 100, 101, 120, 123 };
                const int controller =
                    draw(3) == 0 ? draw(128) : kInteresting[static_cast<std::size_t>(draw(14))];
                const int value = controller == 101 || controller == 100 ? draw(8) : draw(128);
                message = { static_cast<std::uint8_t>(0xB0 | channel),
                            static_cast<std::uint8_t>(controller),
                            static_cast<std::uint8_t>(value) };
                break;
            }
            case 6:
                message = { static_cast<std::uint8_t>(0xE0 | channel),
                            static_cast<std::uint8_t>(draw(128)),
                            static_cast<std::uint8_t>(draw(128)) };
                break;
            case 7:
                message = { static_cast<std::uint8_t>(0xD0 | channel),
                            static_cast<std::uint8_t>(draw(128)),
                            0 };
                length = 2;
                break;
            case 8:
                message = { static_cast<std::uint8_t>(0xA0 | channel),
                            static_cast<std::uint8_t>(draw(128)),
                            static_cast<std::uint8_t>(draw(128)) };
                break;
            default:
                // Garbage: any byte values, any length up to 3.
                message = { static_cast<std::uint8_t>(draw(256)),
                            static_cast<std::uint8_t>(draw(256)),
                            static_cast<std::uint8_t>(draw(256)) };
                length = static_cast<std::size_t>(draw(4));
                break;
            }

            router.handleMessage(std::span{ message.data(), length }, sink);
        }

        router.releaseAll(sink);
    }

    const auto rtViolations = RtGuard::resetViolationCount();
    RtGuard::setAbortOnViolation(previousAbort);

    CHECK(sink.violations == 0);
    CHECK(sink.live == 0);
    CHECK(router.numActiveNotes() == 0);

    if constexpr (RtGuard::checksEnabled())
        CHECK(rtViolations == 0);
}
