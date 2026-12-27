// VoiceAllocator: note-to-voice assignment.
//
// The engine is replaced by a recorder that logs every call and lets each test decide which voices
// are still sounding, so stealing rules can be checked exactly.

#include "core/voice/MidiRouter.h"
#include "core/voice/VoiceAllocator.h"

#include "core/util/Rng.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <set>
#include <vector>

using Catch::Approx;
using relic::AllocatorSettings;
using relic::NoteExpression;
using relic::NoteOffEvent;
using relic::NoteOnEvent;
using relic::RtGuard;
using relic::VoiceAllocator;
using relic::VoiceModeSetting;
using relic::VoiceStart;
using relic::VoiceTarget;

namespace
{

constexpr int kSlots = VoiceAllocator::kMaxVoices;

/** Logs calls; sounding state is whatever the test sets, defaulting to "sounding once started". */
class Recorder final : public VoiceTarget
{
public:
    enum class Kind
    {
        Start,
        Release,
        Kill,
        Expression
    };

    struct Call
    {
        Kind kind;
        int slot;
        VoiceStart start;
        NoteExpression expression;
    };

    void startVoice(int slot, const VoiceStart& start) noexcept override
    {
        record({ Kind::Start, slot, start, {} });
        soundingFlags[static_cast<std::size_t>(slot)] = true;
    }

    void releaseVoice(int slot, float) noexcept override { record({ Kind::Release, slot, {}, {} }); }

    void killVoice(int slot) noexcept override
    {
        record({ Kind::Kill, slot, {}, {} });
        soundingFlags[static_cast<std::size_t>(slot)] = false;
    }

    void setVoiceExpression(int slot, const NoteExpression& expression) noexcept override
    {
        record({ Kind::Expression, slot, {}, expression });
    }

    [[nodiscard]] bool isVoiceSounding(int slot) const noexcept override
    {
        return soundingFlags[static_cast<std::size_t>(slot)];
    }

    void setSounding(int slot, bool sounding) { soundingFlags[static_cast<std::size_t>(slot)] = sounding; }

    /** Pre-sized so that recording never allocates inside an RtGuard scope. */
    void reserve(std::size_t n) { calls.reserve(n); }

    void clear() { calls.clear(); }

    [[nodiscard]] std::vector<Call> of(Kind kind) const
    {
        std::vector<Call> out;
        std::copy_if(calls.begin(),
                     calls.end(),
                     std::back_inserter(out),
                     [kind](const Call& c) { return c.kind == kind; });
        return out;
    }

    std::vector<Call> calls;

private:
    void record(const Call& call) noexcept
    {
        if (calls.size() < calls.capacity())
            calls.push_back(call);
    }

    std::array<bool, kSlots> soundingFlags{};
};

NoteOnEvent on(std::uint32_t id, int note, float velocity = 0.8f, int channel = 0)
{
    NoteOnEvent e;
    e.noteId = id;
    e.note = static_cast<std::uint8_t>(note);
    e.velocity = velocity;
    e.channel = static_cast<std::uint8_t>(channel);
    return e;
}

NoteOffEvent off(std::uint32_t id, int note)
{
    NoteOffEvent e;
    e.noteId = id;
    e.note = static_cast<std::uint8_t>(note);
    return e;
}

struct Fixture
{
    explicit Fixture(VoiceModeSetting mode = VoiceModeSetting::Poly,
                     int voices = 8,
                     int unison = 1,
                     float detune = 0.0f)
    {
        recorder.reserve(4096);
        allocator.setTarget(&recorder);
        AllocatorSettings s;
        s.mode = mode;
        s.voices = voices;
        s.unison = unison;
        s.unisonDetuneCents = detune;
        allocator.setSettings(s);
        recorder.clear();
    }

    Recorder recorder;
    VoiceAllocator allocator;
};

std::set<int> slotsOf(const std::vector<Recorder::Call>& calls)
{
    std::set<int> s;
    for (const auto& c : calls)
        s.insert(c.slot);
    return s;
}

} // namespace

TEST_CASE("Poly gives each note its own voice", "[voice][allocator]")
{
    Fixture f;
    f.allocator.noteOn(on(1, 60));
    f.allocator.noteOn(on(2, 64));
    f.allocator.noteOn(on(3, 67));

    const auto starts = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(starts.size() == 3);
    CHECK(slotsOf(starts).size() == 3);

    for (const auto& c : starts)
    {
        CHECK_FALSE(c.start.legato);
        CHECK(c.start.glide); // poly portamento: each voice from its own last pitch
        CHECK(c.start.detuneCents == 0.0f);
        CHECK(c.start.pan == 0.0f);
    }

    CHECK(starts[1].start.note == 64);
    CHECK(starts[1].start.velocity == Approx(0.8f));

    f.allocator.noteOff(off(2, 64));
    const auto releases = f.recorder.of(Recorder::Kind::Release);
    REQUIRE(releases.size() == 1);
    CHECK(releases[0].slot == starts[1].slot);
    CHECK_FALSE(f.allocator.slotHeld(starts[1].slot));
}

TEST_CASE("Poly prefers a silent voice, then a released one on the same note, then the oldest",
          "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Poly, 3);

    f.allocator.noteOn(on(1, 60));
    f.allocator.noteOn(on(2, 62));
    f.allocator.noteOn(on(3, 64));
    const auto first = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(first.size() == 3);

    SECTION("a silent voice beats a released one still ringing")
    {
        f.allocator.noteOff(off(1, 60)); // releasing, still sounding
        f.allocator.noteOff(off(2, 62));
        f.recorder.setSounding(first[1].slot, false); // its release has finished
        f.recorder.clear();

        f.allocator.noteOn(on(4, 70));
        const auto starts = f.recorder.of(Recorder::Kind::Start);
        REQUIRE(starts.size() == 1);
        CHECK(starts[0].slot == first[1].slot);
    }

    SECTION("among released voices, the one last on the same note")
    {
        f.allocator.noteOff(off(1, 60));
        f.allocator.noteOff(off(2, 62));
        f.recorder.clear();

        f.allocator.noteOn(on(4, 62));
        const auto starts = f.recorder.of(Recorder::Kind::Start);
        REQUIRE(starts.size() == 1);
        CHECK(starts[0].slot == first[1].slot);
    }

    SECTION("a released voice beats a held one, and the oldest released goes first")
    {
        f.allocator.noteOff(off(2, 62));
        f.allocator.noteOff(off(1, 60));
        f.recorder.clear();

        f.allocator.noteOn(on(4, 70));
        const auto starts = f.recorder.of(Recorder::Kind::Start);
        REQUIRE(starts.size() == 1);
        CHECK(starts[0].slot == first[0].slot); // note 1 started first
    }

    SECTION("with every voice held, the oldest is stolen")
    {
        f.allocator.noteOn(on(4, 70));
        const auto starts = f.recorder.of(Recorder::Kind::Start);
        REQUIRE(starts.size() == 4);
        CHECK(starts[3].slot == first[0].slot);
        CHECK(f.allocator.slotNoteId(first[0].slot) == 4u);

        // The stolen note's own note-off must no longer touch the voice.
        f.recorder.clear();
        f.allocator.noteOff(off(1, 60));
        CHECK(f.recorder.of(Recorder::Kind::Release).empty());
    }
}

TEST_CASE("Unison stacks voices per note, spread in pitch and stereo", "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Poly, 8, 4, 30.0f);
    CHECK(f.allocator.voicesPerNote() == 4);

    f.allocator.noteOn(on(1, 60));
    const auto starts = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(starts.size() == 4);
    CHECK(slotsOf(starts).size() == 4);

    std::vector<float> detunes;
    std::vector<float> pans;
    for (const auto& c : starts)
    {
        detunes.push_back(c.start.detuneCents);
        pans.push_back(c.start.pan);
    }

    // Outermost voices 30 cents apart, symmetric about the note.
    CHECK(detunes.front() == Approx(-15.0f));
    CHECK(detunes.back() == Approx(15.0f));
    CHECK(detunes[1] == Approx(-5.0f));
    CHECK(pans.front() == Approx(-VoiceAllocator::kUnisonPanSpread));
    CHECK(pans.back() == Approx(VoiceAllocator::kUnisonPanSpread));

    // A second note takes four more; a third steals the first note's four.
    f.allocator.noteOn(on(2, 64));
    f.allocator.noteOn(on(3, 67));
    const auto all = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(all.size() == 12);
    std::set<int> firstSlots;
    std::set<int> thirdSlots;
    for (int i = 0; i < 4; ++i)
    {
        firstSlots.insert(all[static_cast<std::size_t>(i)].slot);
        thirdSlots.insert(all[8 + static_cast<std::size_t>(i)].slot);
    }
    CHECK(firstSlots == thirdSlots);

    // Unison count larger than the voice count is limited by it.
    Fixture small(VoiceModeSetting::Poly, 2, 8, 10.0f);
    CHECK(small.allocator.voicesPerNote() == 2);
}

TEST_CASE("Mono: last-note priority, a new note retriggers, returning does not", "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Mono);

    f.allocator.noteOn(on(1, 60));
    f.allocator.noteOn(on(2, 67));
    f.allocator.noteOff(off(2, 67));
    f.allocator.noteOff(off(1, 60));

    const auto starts = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(starts.size() == 3);
    for (const auto& c : starts)
        CHECK(c.slot == 0);

    CHECK(starts[0].start.note == 60);
    CHECK_FALSE(starts[0].start.legato);
    CHECK(starts[0].start.glide);

    CHECK(starts[1].start.note == 67);
    CHECK_FALSE(starts[1].start.legato); // mono retriggers
    CHECK(starts[1].start.glide);

    CHECK(starts[2].start.note == 60); // back to the held note
    CHECK(starts[2].start.legato);
    CHECK(starts[2].start.noteId == 1u);

    const auto releases = f.recorder.of(Recorder::Kind::Release);
    REQUIRE(releases.size() == 1);
    CHECK(f.allocator.heldNoteCount() == 0);
}

TEST_CASE("Legato: overlapping notes slur and glide, a new phrase does neither", "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Legato);

    f.allocator.noteOn(on(1, 60));
    f.allocator.noteOn(on(2, 62));
    f.allocator.noteOff(off(1, 60)); // releasing a note below the top changes nothing
    f.allocator.noteOff(off(2, 62));
    f.allocator.noteOn(on(3, 64)); // a new phrase

    const auto starts = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(starts.size() == 3);
    CHECK_FALSE(starts[0].start.legato);
    CHECK_FALSE(starts[0].start.glide);
    CHECK(starts[1].start.legato);
    CHECK(starts[1].start.glide);
    CHECK_FALSE(starts[2].start.legato);
    CHECK_FALSE(starts[2].start.glide);

    CHECK(f.recorder.of(Recorder::Kind::Release).size() == 1);
}

TEST_CASE("Unison mode stacks every voice on one note", "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Unison, 6, 1, 20.0f);
    CHECK(f.allocator.voicesPerNote() == 6);

    f.allocator.noteOn(on(1, 48));
    auto starts = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(starts.size() == 6);
    CHECK(starts.front().start.detuneCents == Approx(-10.0f));
    CHECK(starts.back().start.detuneCents == Approx(10.0f));

    f.allocator.noteOff(off(1, 48));
    CHECK(f.recorder.of(Recorder::Kind::Release).size() == 6);
}

TEST_CASE("A layout change releases every note; fewer voices kills the extra ones", "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Poly, 4);
    for (std::uint32_t i = 1; i <= 4; ++i)
        f.allocator.noteOn(on(i, 59 + static_cast<int>(i)));
    f.recorder.clear();

    AllocatorSettings s;
    s.mode = VoiceModeSetting::Poly;
    s.voices = 2;
    f.allocator.setSettings(s);

    CHECK(f.recorder.of(Recorder::Kind::Release).size() == 4);
    const auto kills = f.recorder.of(Recorder::Kind::Kill);
    CHECK(slotsOf(kills) == std::set<int>{ 2, 3 });
    for (int slot = 0; slot < 4; ++slot)
        CHECK_FALSE(f.allocator.slotHeld(slot));

    // Only the detune changing is not a layout change: nothing is released.
    f.recorder.clear();
    s.unisonDetuneCents = 50.0f;
    f.allocator.setSettings(s);
    CHECK(f.recorder.calls.empty());
}

TEST_CASE("Expression reaches only the note's voices; a kill silences them", "[voice][allocator]")
{
    Fixture f(VoiceModeSetting::Poly, 8, 2);
    f.allocator.noteOn(on(1, 60));
    f.allocator.noteOn(on(2, 64));
    const auto starts = f.recorder.of(Recorder::Kind::Start);
    f.recorder.clear();

    NoteExpression e;
    e.pressure = 0.75f;
    e.bendSemitones = 1.5f;
    f.allocator.noteExpression(2, e);

    const auto expressions = f.recorder.of(Recorder::Kind::Expression);
    REQUIRE(expressions.size() == 2);
    CHECK(slotsOf(expressions) == std::set<int>{ starts[2].slot, starts[3].slot });
    CHECK(expressions[0].expression.pressure == Approx(0.75f));

    f.recorder.clear();
    f.allocator.noteKill(1);
    CHECK(slotsOf(f.recorder.of(Recorder::Kind::Kill)) == std::set<int>{ starts[0].slot, starts[1].slot });
}

TEST_CASE("MPE: the same note number on two channels is two notes", "[voice][allocator]")
{
    Fixture f;
    relic::MidiRouter router;
    relic::MidiSettings settings;
    settings.mpeEnabled = true;
    router.setSettings(settings, f.allocator);

    const std::array<std::uint8_t, 3> onA{ 0x91, 60, 100 };
    const std::array<std::uint8_t, 3> onB{ 0x92, 60, 90 };
    const std::array<std::uint8_t, 3> offA{ 0x81, 60, 64 };
    router.handleMessage(onA, f.allocator);
    router.handleMessage(onB, f.allocator);
    router.handleMessage(offA, f.allocator);

    const auto starts = f.recorder.of(Recorder::Kind::Start);
    REQUIRE(starts.size() == 2);
    CHECK(starts[0].slot != starts[1].slot);
    CHECK(starts[0].start.noteId != starts[1].start.noteId);

    const auto releases = f.recorder.of(Recorder::Kind::Release);
    REQUIRE(releases.size() == 1);
    CHECK(releases[0].slot == starts[0].slot);
    CHECK(f.allocator.slotHeld(starts[1].slot));
}

TEST_CASE("Allocator invariants hold under a random event stream, without allocating",
          "[voice][allocator][rt-safety]")
{
    constexpr int kEvents = 100000;
    Recorder recorder;
    recorder.reserve(static_cast<std::size_t>(kEvents) * 12);
    VoiceAllocator allocator;
    allocator.setTarget(&recorder);

    relic::Rng rng(0xA110CA7EULL);
    const auto draw = [&rng](int n)
    { return static_cast<int>(rng.nextBits() % static_cast<std::uint32_t>(n)); };

    std::vector<std::uint32_t> held;
    held.reserve(256);
    std::uint32_t nextId = 1;
    int invariantFailures = 0;

    const auto previousAbort = RtGuard::abortsOnViolation();
    RtGuard::setAbortOnViolation(false);
    RtGuard::resetViolationCount();

    for (int i = 0; i < kEvents; ++i)
    {
        const int kind = draw(20);

        // Bookkeeping in the test may allocate, so only the allocator's own calls are guarded.
        if (kind == 0)
        {
            AllocatorSettings s;
            s.mode = static_cast<VoiceModeSetting>(draw(4));
            s.voices = 1 + draw(VoiceAllocator::kMaxVoices);
            s.unison = 1 + draw(VoiceAllocator::kMaxUnison);
            s.unisonDetuneCents = static_cast<float>(draw(100));
            const auto before = allocator.settings();
            {
                const RtGuard::Scope scope;
                allocator.setSettings(s);
            }
            const auto& after = allocator.settings();
            if (after.mode != before.mode || after.voices != before.voices || after.unison != before.unison)
                held.clear(); // a layout change released everything
        }
        else if (kind < 9 && held.size() < 200)
        {
            const auto id = nextId++;
            {
                const RtGuard::Scope scope;
                allocator.noteOn(on(id, draw(128), 0.5f));
            }
            held.push_back(id);
        }
        else if (kind < 17 && !held.empty())
        {
            const auto index = static_cast<std::size_t>(draw(static_cast<int>(held.size())));
            const auto id = held[index];
            held.erase(held.begin() + static_cast<std::ptrdiff_t>(index));
            {
                const RtGuard::Scope scope;
                if (draw(10) == 0)
                    allocator.noteKill(id);
                else
                    allocator.noteOff(off(id, 0));
            }
        }
        else if (kind < 19)
        {
            // Releases finishing.
            recorder.setSounding(draw(VoiceAllocator::kMaxVoices), false);
        }
        else if (!held.empty())
        {
            NoteExpression e;
            e.pressure = 0.5f;
            const RtGuard::Scope scope;
            allocator.noteExpression(held.back(), e);
        }

        // Every held voice belongs to a note that is still held, and sits within the voice count.
        const auto voices = allocator.activeVoiceCount();
        for (int slot = 0; slot < VoiceAllocator::kMaxVoices; ++slot)
        {
            if (!allocator.slotHeld(slot))
                continue;
            if (slot >= voices ||
                std::find(held.begin(), held.end(), allocator.slotNoteId(slot)) == held.end())
                ++invariantFailures;
        }
        if (allocator.heldNoteCount() > VoiceAllocator::kMaxHeldNotes)
            ++invariantFailures;
    }

    const auto violations = RtGuard::violationCount();
    RtGuard::setAbortOnViolation(previousAbort);

    CHECK(invariantFailures == 0);
    CHECK(violations == 0);
    CHECK(recorder.calls.size() < recorder.calls.capacity()); // nothing was dropped by the recorder
}
