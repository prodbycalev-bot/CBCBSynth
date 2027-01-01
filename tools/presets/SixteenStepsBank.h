#pragma once

// The Sixteen Steps factory bank, authored in real units. See FactoryPresetTool.cpp.
//
// Each patch lists the parameters that differ from Relic's defaults, its whole pin patch, and the
// steps of its sequencer pattern that differ from the default pattern (every row at 0, every gate
// open). Pin levels follow the engine's conventions (docs/DSP_NOTES/SixteenSteps.md): into a pitch
// or cutoff a full pin is 4 octaves, so sequencer row A through a full pin, quantized, moves one
// semitone per 1/48. Most sequences gate the envelopes from the sequencer: hold one key and the
// pattern plays, transposed by the key. The sounds are a first draft voiced by measurement and by
// the DSP notes, not by ear: they are meant to be auditioned and adjusted (the notes' listening
// checklist).

#include "BankTypes.h"

#include "engines/SixteenSteps/SixteenStepsParams.h"

#include <initializer_list>
#include <string_view>
#include <vector>

namespace relic::factory::ss
{

inline constexpr std::string_view kEngine = "sixteensteps";

using sixteensteps::Column;
using sixteensteps::Lane;
using sixteensteps::Row;

constexpr int r(Row row) noexcept
{
    return static_cast<int>(row);
}

constexpr int c(Column column) noexcept
{
    return static_cast<int>(column);
}

// Pin rows and columns, short so the patches read as a patch sheet.
inline constexpr int SAW1 = r(Row::Osc1Saw), PUL1 = r(Row::Osc1Pulse), SAW2 = r(Row::Osc2Saw),
                     PUL2 = r(Row::Osc2Pulse), TRI3 = r(Row::Osc3Triangle), SIN3 = r(Row::Osc3Sine),
                     NZ = r(Row::Noise), RM = r(Row::Ring), FL = r(Row::Filter), AMP = r(Row::Amp),
                     E1 = r(Row::Env1), E2 = r(Row::Env2), SA = r(Row::SeqA), SB = r(Row::SeqB),
                     SC = r(Row::SeqC), SH = r(Row::SampleHold);

inline constexpr int OL = c(Column::OutLeft), OR = c(Column::OutRight), RA = c(Column::RingA),
                     RB = c(Column::RingB), FI = c(Column::FilterInput), AI = c(Column::AmpInput),
                     PITCH1 = c(Column::Osc1Pitch), PITCH2 = c(Column::Osc2Pitch),
                     PITCH3 = c(Column::Osc3Pitch), WIDTH1 = c(Column::Osc1Width),
                     WIDTH2 = c(Column::Osc2Width), CUT = c(Column::FilterCutoff),
                     RES = c(Column::FilterResonance), LEVEL = c(Column::AmpLevel),
                     HOLD = c(Column::HoldInput);

// Parameter ids.
inline constexpr std::string_view o1Pitch = "engine.sixteensteps.osc1.pitch",
                                  o1Saw = "engine.sixteensteps.osc1.sawLevel",
                                  o1Pulse = "engine.sixteensteps.osc1.pulseLevel",
                                  o1Width = "engine.sixteensteps.osc1.width",
                                  o1Key = "engine.sixteensteps.osc1.keyTrack";
inline constexpr std::string_view o2Pitch = "engine.sixteensteps.osc2.pitch",
                                  o2Saw = "engine.sixteensteps.osc2.sawLevel",
                                  o2Pulse = "engine.sixteensteps.osc2.pulseLevel",
                                  o2Width = "engine.sixteensteps.osc2.width",
                                  o2Key = "engine.sixteensteps.osc2.keyTrack",
                                  o2Sync = "engine.sixteensteps.osc2.sync";
inline constexpr std::string_view o3Pitch = "engine.sixteensteps.osc3.pitch",
                                  o3Tri = "engine.sixteensteps.osc3.triangleLevel",
                                  o3Sine = "engine.sixteensteps.osc3.sineLevel",
                                  o3Key = "engine.sixteensteps.osc3.keyTrack";
inline constexpr std::string_view noise = "engine.sixteensteps.noise.level",
                                  colour = "engine.sixteensteps.noise.colour",
                                  ring = "engine.sixteensteps.ring.level";
inline constexpr std::string_view cutoff = "engine.sixteensteps.filter.cutoff",
                                  reso = "engine.sixteensteps.filter.resonance",
                                  drive = "engine.sixteensteps.filter.drive",
                                  fLevel = "engine.sixteensteps.filter.level",
                                  fKey = "engine.sixteensteps.filter.keyTrack";
inline constexpr std::string_view ampGain = "engine.sixteensteps.amp.gain",
                                  ampVel = "engine.sixteensteps.amp.velocity";
inline constexpr std::string_view e1a = "engine.sixteensteps.env1.attack",
                                  e1d = "engine.sixteensteps.env1.decay",
                                  e1s = "engine.sixteensteps.env1.sustain",
                                  e1r = "engine.sixteensteps.env1.release";
inline constexpr std::string_view e2a = "engine.sixteensteps.env2.attack",
                                  e2d = "engine.sixteensteps.env2.decay",
                                  e2s = "engine.sixteensteps.env2.sustain",
                                  e2r = "engine.sixteensteps.env2.release";
inline constexpr std::string_view holdRate = "engine.sixteensteps.hold.rate",
                                  holdClock = "engine.sixteensteps.hold.clock";
inline constexpr std::string_view seqRun = "engine.sixteensteps.seq.run",
                                  seqSync = "engine.sixteensteps.seq.sync",
                                  seqRate = "engine.sixteensteps.seq.rate",
                                  seqDiv = "engine.sixteensteps.seq.division",
                                  seqLen = "engine.sixteensteps.seq.length",
                                  seqDir = "engine.sixteensteps.seq.direction",
                                  seqGate = "engine.sixteensteps.seq.gateLength",
                                  seqSlew = "engine.sixteensteps.seq.slew",
                                  seqQuant = "engine.sixteensteps.seq.quantize",
                                  seqGates = "engine.sixteensteps.seq.gatesEnvelopes",
                                  seqReset = "engine.sixteensteps.seq.keyReset";
inline constexpr std::string_view glide = "global.glide", age = "global.age", voiceMode = "global.voiceMode";

namespace div
{
inline constexpr float kQuarter = 0, kEighth = 1, kEighthTriplet = 2, kSixteenth = 3, kSixteenthTriplet = 4,
                       kThirtySecond = 5;
}

namespace dir
{
inline constexpr float kForward = 0, kBackward = 1, kPingPong = 2, kRandom = 3;
}

inline constexpr float kSequencerClock = 1; // hold.clock
inline constexpr float kMono = 1;           // global.voiceMode

// The rack's default layout: chorus, tape delay, plate in slots 1 to 3.
inline constexpr int kChorusSlot = 0;
inline constexpr int kDelaySlot = 1;
inline constexpr int kReverbSlot = 2;

/** The init patch's signal path, which most patches start from: the sources into the filter, the
    filter into the amplifier, envelope 1 opening it, the amplifier to both sides. */
inline std::vector<Pin> voice(std::vector<Pin> pins)
{
    pins.push_back({ FL, AI, 1.0f });
    pins.push_back({ E1, LEVEL, 1.0f });
    pins.push_back({ AMP, OL, 1.0f });
    pins.push_back({ AMP, OR, 1.0f });
    return pins;
}

/** Row A of the pattern in semitones, from step 1: quantized, a full pin plays them exactly. */
inline std::vector<Step> semitones(std::initializer_list<int> notes)
{
    std::vector<Step> steps;
    int s = 0;
    for (const auto n : notes)
        steps.push_back({ static_cast<int>(Lane::A), s++, static_cast<float>(n) / 48.0f });
    return steps;
}

/** Row B or C of the pattern, from step 1, -1..1. */
inline std::vector<Step> row(Lane lane, std::initializer_list<float> values)
{
    std::vector<Step> steps;
    int s = 0;
    for (const auto v : values)
        steps.push_back({ static_cast<int>(lane), s++, v });
    return steps;
}

/** The gate row from step 1: 'x' plays, '.' rests. */
inline std::vector<Step> gates(std::string_view pattern)
{
    std::vector<Step> steps;
    int s = 0;
    for (const auto ch : pattern)
        steps.push_back({ static_cast<int>(Lane::Gate), s++, ch == 'x' ? 1.0f : 0.0f });
    return steps;
}

inline std::vector<Step> join(std::initializer_list<std::vector<Step>> parts)
{
    std::vector<Step> all;
    for (const auto& part : parts)
        all.insert(all.end(), part.begin(), part.end());
    return all;
}

inline const Bank& sixteenStepsBank()
{
    // clang-format off
    static const Bank bank{ "sixteensteps", {

    // ------------------------------------------------------------- sequences
    { "first_steps", "First Steps", kEngine, "Sequence", { "classic", "punchy" }, { "electronic", "synthwave" },
      "The sequencer's row A transposes oscillator 1 and gates both envelopes: hold one key and an "
      "eight-step bass line plays in sixteenths, the filter snapping open on every step.",
      { { seqGates, 1 }, { seqLen, 8 }, { seqGate, 45 }, { cutoff, 380 }, { reso, 45 }, { drive, 55 },
        { e1a, 0.002f }, { e1d, 0.18f }, { e1s, 30 }, { e1r, 0.05f }, { e2d, 0.15f }, { voiceMode, kMono } },
      { { kDelaySlot, "tapeDelay", 15, { { "Time", 375 }, { "Feedback", 25 } } } },
      {},
      voice({ { SAW1, FI, 1.0f }, { SA, PITCH1, 1.0f }, { E2, CUT, 0.45f } }),
      semitones({ 0, 0, 12, 0, 7, 0, 10, 12 }) },

    { "berlin_school", "Berlin School", kEngine, "Sequence", { "hypnotic", "dark" }, { "ambient", "electronic" },
      "Sixteen steps in a minor key through a resonant ladder, with row B moving the cutoff step by "
      "step. A long delay and a hall turn it into a slow, rolling cosmic sequence.",
      { { seqGates, 1 }, { seqGate, 60 }, { cutoff, 520 }, { reso, 58 }, { drive, 40 }, { o2Pitch, 0.08f },
        { e1a, 0.002f }, { e1d, 0.25f }, { e1s, 20 }, { e1r, 0.12f }, { e2d, 0.2f }, { voiceMode, kMono } },
      { { kDelaySlot, "tapeDelay", 30, { { "Time", 375 }, { "Feedback", 45 } } },
        { kReverbSlot, "hall", 20, { { "Decay", 4 }, { "Size", 80 } } } },
      {},
      voice({ { SAW1, FI, 0.8f }, { SAW2, FI, 0.6f }, { SA, PITCH1, 1.0f }, { SA, PITCH2, 1.0f },
              { SB, CUT, 0.25f }, { E2, CUT, 0.35f } }),
      join({ semitones({ 0, 12, 3, 12, 7, 12, 3, 10, 0, 12, 3, 12, 8, 7, 3, 10 }),
             row(Lane::B, { 0.0f, 0.3f, 0.1f, 0.5f, 0.2f, 0.6f, 0.1f, 0.4f, 0.0f, 0.35f, 0.15f, 0.55f, 0.3f, 0.7f, 0.2f, 0.45f }) }) },

    { "ping_pong_pulse", "Ping Pong Pulse", kEngine, "Sequence", { "bouncy", "bright" }, { "electronic", "pop" },
      "Seven steps running there and back on oscillator 1's pulse, its width swept slowly by "
      "oscillator 3. Seven against the bar keeps it turning over.",
      { { seqGates, 1 }, { seqLen, 7 }, { seqDir, dir::kPingPong }, { seqGate, 40 }, { o1Saw, 0 },
        { o1Pulse, 90 }, { o1Width, 30 }, { o3Pitch, -80 }, { cutoff, 1800 }, { reso, 30 },
        { e1a, 0.002f }, { e1d, 0.2f }, { e1s, 0 }, { e1r, 0.08f } },
      { { kDelaySlot, "tapeDelay", 20, { { "Time", 250 }, { "Feedback", 35 } } } },
      {},
      voice({ { PUL1, FI, 1.0f }, { SA, PITCH1, 1.0f }, { TRI3, WIDTH1, 0.5f } }),
      semitones({ 0, 7, 12, 15, 19, 24, 27 }) },

    { "random_walker", "Random Walker", kEngine, "Sequence", { "generative", "glitchy" }, { "experimental", "ambient" },
      "A random walk through eight notes of a pentatonic scale, with the sample-and-hold, clocked by "
      "the sequencer, throwing the cutoff somewhere new on every step.",
      { { seqGates, 1 }, { seqLen, 8 }, { seqDir, dir::kRandom }, { seqGate, 50 }, { holdClock, kSequencerClock },
        { cutoff, 900 }, { reso, 50 }, { e1a, 0.002f }, { e1d, 0.2f }, { e1s, 10 }, { e1r, 0.15f } },
      { { kReverbSlot, "plateReverb", 25, { { "Decay", 55 } } } },
      {},
      voice({ { SAW1, FI, 0.7f }, { PUL2, FI, 0.5f }, { SA, PITCH1, 1.0f }, { SA, PITCH2, 1.0f },
              { SH, CUT, 0.3f } }),
      semitones({ 0, 3, 5, 7, 10, 12, 15, 17 }) },

    { "triplet_machine", "Triplet Machine", kEngine, "Sequence", { "rolling", "punchy" }, { "techno", "electronic" },
      "Six steps in eighth-note triplets over a four-four beat, oscillator 2 synced to 1 and its "
      "pitch stepped by row B for a tearing, vocal edge.",
      { { seqGates, 1 }, { seqLen, 6 }, { seqDiv, div::kEighthTriplet }, { seqGate, 55 }, { o2Sync, 1 },
        { o1Saw, 0 }, { o2Pitch, 7 }, { cutoff, 1400 }, { reso, 25 }, { e1a, 0.002f }, { e1d, 0.22f },
        { e1s, 15 }, { e1r, 0.06f }, { voiceMode, kMono } },
      {},
      {},
      voice({ { SAW2, FI, 1.0f }, { SA, PITCH1, 1.0f }, { SA, PITCH2, 1.0f }, { SB, PITCH2, 0.25f } }),
      join({ semitones({ 0, 0, 12, 0, 5, 7 }), row(Lane::B, { 0.0f, 0.4f, 0.2f, 0.7f, 0.1f, 0.5f }) }) },

    { "slewed_melody", "Slewed Melody", kEngine, "Sequence", { "smooth", "singing" }, { "ambient", "cinematic" },
      "Row A slews between its notes, so the line glides like a slow portamento, at a quarter note "
      "per step. A soft triangle and sine pair, with a gentle filter envelope.",
      { { seqDiv, div::kQuarter }, { seqSlew, 45 }, { seqGates, 1 }, { seqGate, 90 }, { o3Key, 1 },
        { o3Pitch, 12 }, { o1Saw, 40 }, { cutoff, 1500 }, { reso, 20 }, { e1a, 0.04f }, { e1d, 0.6f },
        { e1s, 70 }, { e1r, 0.5f }, { voiceMode, kMono } },
      { { kChorusSlot, "bbdChorus", 40, {} }, { kReverbSlot, "hall", 30, { { "Decay", 5 } } } },
      {},
      voice({ { SAW1, FI, 0.5f }, { TRI3, FI, 0.6f }, { SIN3, FI, 0.5f }, { SA, PITCH1, 1.0f },
              { SA, PITCH3, 1.0f } }),
      semitones({ 0, 7, 5, 3, 0, 10, 7, 12, 0, 7, 5, 3, 2, 3, 7, 5 }) },

    { "syncopated_stabs", "Syncopated Stabs", kEngine, "Sequence", { "funky", "percussive" }, { "house", "electronic" },
      "Rests in the gate row make the rhythm: short, bright stabs of a two-oscillator chord, the "
      "ring modulator adding a metallic top, and row C accenting the off-beats.",
      { { seqGates, 1 }, { seqGate, 35 }, { o2Pitch, 7 }, { o3Key, 1 }, { o3Pitch, 19 }, { cutoff, 2200 },
        { reso, 35 }, { e1a, 0.001f }, { e1d, 0.12f }, { e1s, 0 }, { e1r, 0.05f }, { e2d, 0.1f } },
      { { kReverbSlot, "plateReverb", 20, { { "Decay", 40 } } } },
      {},
      voice({ { SAW1, FI, 0.7f }, { SAW2, FI, 0.6f }, { SAW1, RA, 1.0f }, { SIN3, RB, 1.0f },
              { RM, FI, 0.3f }, { SC, LEVEL, 0.5f }, { E2, CUT, 0.3f } }),
      join({ gates("x..x..x.x..x.x.."), row(Lane::C, { 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.5f }) }) },

    { "three_row_dance", "Three Row Dance", kEngine, "Sequence", { "busy", "animated" }, { "electronic", "idm" },
      "All three rows at work: A plays the notes, B the cutoff and C oscillator 2's pulse width, "
      "so every step has its own colour.",
      { { seqGates, 1 }, { seqGate, 50 }, { o1Saw, 60 }, { o2Saw, 0 }, { o2Pulse, 80 }, { o2Pitch, -12 },
        { cutoff, 700 }, { reso, 40 }, { e1a, 0.002f }, { e1d, 0.2f }, { e1s, 20 }, { e1r, 0.08f },
        { voiceMode, kMono } },
      { { kDelaySlot, "bbdDelay", 20, { { "Time", 280 } } } },
      {},
      voice({ { SAW1, FI, 0.7f }, { PUL2, FI, 0.7f }, { SA, PITCH1, 1.0f }, { SA, PITCH2, 1.0f },
              { SB, CUT, 0.35f }, { SC, WIDTH2, 0.8f } }),
      join({ semitones({ 0, 3, 7, 10, 12, 10, 7, 3, 0, 5, 8, 12, 15, 12, 8, 5 }),
             row(Lane::B, { 0.1f, 0.3f, 0.5f, 0.2f, 0.6f, 0.0f, 0.4f, 0.7f, 0.1f, 0.3f, 0.5f, 0.2f, 0.6f, 0.0f, 0.4f, 0.7f }),
             row(Lane::C, { 0.0f, 0.5f, -0.5f, 0.8f, -0.8f, 0.3f, -0.3f, 0.6f, 0.0f, 0.5f, -0.5f, 0.8f, -0.8f, 0.3f, -0.3f, 0.6f }) }) },

    { "sequenced_sync", "Sequenced Sync", kEngine, "Sequence", { "aggressive", "bright" }, { "electronic", "rock" },
      "Oscillator 2 synced to 1, row A stepping only oscillator 2's pitch: the note stays put while "
      "the harmonics jump, a talking, tearing line.",
      { { seqGates, 1 }, { seqGate, 70 }, { o2Sync, 1 }, { o1Saw, 0 }, { o2Pitch, 5 }, { cutoff, 3000 },
        { reso, 20 }, { drive, 50 }, { e1a, 0.002f }, { e1d, 0.3f }, { e1s, 50 }, { e1r, 0.1f },
        { voiceMode, kMono } },
      {},
      {},
      voice({ { SAW2, FI, 1.0f }, { SA, PITCH2, 1.0f } }),
      semitones({ 0, 12, 7, 19, 5, 17, 10, 24 }) },

    { "odd_meter", "Odd Meter", kEngine, "Sequence", { "hypnotic", "shifting" }, { "minimal", "electronic" },
      "A five-step figure played backwards against the bar, in sixteenth triplets, with noise in "
      "the filter for a breathy attack.",
      { { seqGates, 1 }, { seqLen, 5 }, { seqDir, dir::kBackward }, { seqDiv, div::kSixteenthTriplet },
        { seqGate, 45 }, { noise, 25 }, { cutoff, 1100 }, { reso, 35 }, { e1a, 0.001f }, { e1d, 0.1f },
        { e1s, 0 }, { e1r, 0.05f }, { e2d, 0.08f } },
      { { kDelaySlot, "tapeDelay", 25, { { "Time", 333 }, { "Feedback", 40 } } } },
      {},
      voice({ { SAW1, FI, 0.8f }, { NZ, FI, 0.4f }, { SA, PITCH1, 1.0f }, { E2, CUT, 0.4f } }),
      semitones({ 0, 5, 7, 12, 14 }) },

    // ------------------------------------------------------------------ bass
    { "studio_bass", "Studio Bass", kEngine, "Bass", { "warm", "round" }, { "funk", "rock" },
      "Two saws an octave apart into the ladder, a quick filter envelope and a little drive: the "
      "round, thick bass of a big studio modular.",
      { { o2Pitch, -12 }, { cutoff, 300 }, { reso, 25 }, { drive, 50 }, { e1a, 0.002f }, { e1d, 0.4f },
        { e1s, 70 }, { e1r, 0.08f }, { e2d, 0.25f }, { voiceMode, kMono }, { glide, 0.03f } },
      {},
      {},
      voice({ { SAW1, FI, 0.8f }, { SAW2, FI, 0.8f }, { E2, CUT, 0.5f } }) },

    { "sync_bass", "Sync Bass", kEngine, "Bass", { "growling", "punchy" }, { "electronic", "rock" },
      "Oscillator 2 synced to 1, its pitch swept down by envelope 2 on every note: a snarling bass "
      "with a built-in attack.",
      { { o2Sync, 1 }, { o1Saw, 0 }, { o2Pitch, 0 }, { cutoff, 900 }, { reso, 15 }, { drive, 60 },
        { e1a, 0.002f }, { e1d, 0.3f }, { e1s, 60 }, { e1r, 0.06f }, { e2d, 0.18f }, { voiceMode, kMono } },
      {},
      {},
      voice({ { SAW2, FI, 1.0f }, { SAW1, FI, 0.3f }, { E2, PITCH2, 0.6f }, { E2, CUT, 0.3f } }) },

    { "ladder_sub", "Ladder Sub", kEngine, "Bass", { "deep", "clean" }, { "hip hop", "electronic" },
      "A triangle and sine from oscillator 3 played from the keyboard, under a low, smooth filter: "
      "almost pure weight, for the bottom of a mix.",
      { { o3Key, 1 }, { o3Pitch, -12 }, { o3Tri, 60 }, { o3Sine, 100 }, { cutoff, 400 }, { reso, 10 },
        { e1a, 0.003f }, { e1d, 0.5f }, { e1s, 85 }, { e1r, 0.1f }, { voiceMode, kMono } },
      {},
      {},
      voice({ { SIN3, FI, 1.0f }, { TRI3, FI, 0.4f } }) },

    { "pluck_bass", "Pluck Bass", kEngine, "Bass", { "plucky", "tight" }, { "pop", "electronic" },
      "A pulse bass with no sustain: the filter and amplifier both decay quickly, so each note "
      "plucks and stops.",
      { { o1Saw, 0 }, { o1Pulse, 90 }, { o1Width, 35 }, { o2Pitch, -12 }, { o2Saw, 60 }, { cutoff, 250 },
        { reso, 40 }, { e1a, 0.001f }, { e1d, 0.35f }, { e1s, 0 }, { e1r, 0.2f }, { e2d, 0.15f },
        { voiceMode, kMono } },
      {},
      {},
      voice({ { PUL1, FI, 0.9f }, { SAW2, FI, 0.6f }, { E2, CUT, 0.6f } }) },

    // ------------------------------------------------------------------ leads
    { "big_lead", "Big Lead", kEngine, "Lead", { "fat", "bright" }, { "rock", "progressive" },
      "Three oscillators, slightly apart, into a driven ladder: the wide solo sound of the big "
      "modulars, with glide.",
      { { o2Pitch, 0.12f }, { o3Key, 1 }, { o3Pitch, -12 }, { o3Tri, 70 }, { cutoff, 1600 }, { reso, 30 },
        { drive, 55 }, { e1a, 0.01f }, { e1d, 0.5f }, { e1s, 80 }, { e1r, 0.2f }, { e2d, 0.4f },
        { voiceMode, kMono }, { glide, 0.08f } },
      { { kDelaySlot, "tapeDelay", 20, { { "Time", 420 }, { "Feedback", 30 } } } },
      {},
      voice({ { SAW1, FI, 0.6f }, { SAW2, FI, 0.6f }, { TRI3, FI, 0.5f }, { E2, CUT, 0.25f } }) },

    { "sync_lead", "Sync Lead", kEngine, "Lead", { "searing", "aggressive" }, { "rock", "electronic" },
      "The classic sync sweep: envelope 2 drags oscillator 2's pitch down against oscillator 1 at "
      "the start of every note.",
      { { o2Sync, 1 }, { o1Saw, 0 }, { o2Pitch, 12 }, { cutoff, 4000 }, { reso, 15 }, { e1a, 0.005f },
        { e1d, 0.4f }, { e1s, 80 }, { e1r, 0.2f }, { e2d, 0.6f }, { voiceMode, kMono }, { glide, 0.05f } },
      { { kDelaySlot, "tapeDelay", 20, { { "Time", 380 }, { "Feedback", 30 } } } },
      {},
      voice({ { SAW2, FI, 1.0f }, { E2, PITCH2, 0.5f } }) },

    { "ring_lead", "Ring Lead", kEngine, "Lead", { "metallic", "strange" }, { "experimental", "soundtrack" },
      "Oscillator 1 ring modulated by oscillator 3 a fifth and an octave above: a clangorous, "
      "vocal lead that still follows the keyboard.",
      { { o3Key, 1 }, { o3Pitch, 19 }, { o3Sine, 100 }, { ring, 100 }, { cutoff, 3500 }, { reso, 20 },
        { e1a, 0.01f }, { e1d, 0.4f }, { e1s, 75 }, { e1r, 0.3f }, { voiceMode, kMono } },
      { { kReverbSlot, "springReverb", 25, { { "Decay", 3 } } } },
      {},
      voice({ { SAW1, RA, 1.0f }, { SIN3, RB, 1.0f }, { RM, FI, 0.8f }, { SAW1, FI, 0.3f } }) },

    { "wide_pulse_lead", "Wide Pulse Lead", kEngine, "Lead", { "hollow", "moving" }, { "synthwave", "pop" },
      "Two pulses with their widths swept in opposite directions by oscillator 3, for a hollow, "
      "chorused lead without an effect.",
      { { o1Saw, 0 }, { o1Pulse, 90 }, { o2Saw, 0 }, { o2Pulse, 90 }, { o2Pitch, 0.1f }, { o3Pitch, -78 },
        { cutoff, 2500 }, { reso, 20 }, { e1a, 0.01f }, { e1d, 0.5f }, { e1s, 80 }, { e1r, 0.25f },
        { voiceMode, kMono } },
      {},
      {},
      voice({ { PUL1, FI, 0.7f }, { PUL2, FI, 0.7f }, { TRI3, WIDTH1, 0.7f }, { TRI3, WIDTH2, -0.7f } }) },

    // ------------------------------------------------------------------ pads and keys
    { "slow_ladder_pad", "Slow Ladder Pad", kEngine, "Pad", { "warm", "evolving" }, { "ambient", "cinematic" },
      "Detuned saws through a ladder that opens slowly with envelope 2 and drifts with oscillator 3: "
      "a warm pad for held chords.",
      { { o2Pitch, 0.15f }, { o3Pitch, -84 }, { cutoff, 500 }, { reso, 20 }, { e1a, 1.2f }, { e1d, 1.0f },
        { e1s, 85 }, { e1r, 2.0f }, { e2a, 2.5f }, { e2d, 2.0f }, { e2s, 60 }, { e2r, 2.0f }, { age, 30 } },
      { { kChorusSlot, "bbdChorus", 40, {} }, { kReverbSlot, "hall", 30, { { "Decay", 5 }, { "Size", 80 } } } },
      {},
      voice({ { SAW1, FI, 0.6f }, { SAW2, FI, 0.6f }, { E2, CUT, 0.4f }, { TRI3, CUT, 0.08f } }) },

    { "brass_section", "Brass Section", kEngine, "Brass", { "bold", "bright" }, { "funk", "soundtrack" },
      "Saws with a filter envelope that swells and settles, played with velocity: a synth brass "
      "section for stabs and swells.",
      { { o2Pitch, 0.1f }, { cutoff, 600 }, { reso, 15 }, { drive, 35 }, { ampVel, 40 }, { e1a, 0.04f },
        { e1d, 0.5f }, { e1s, 80 }, { e1r, 0.25f }, { e2a, 0.06f }, { e2d, 0.6f }, { e2s, 40 }, { e2r, 0.3f } },
      { { kReverbSlot, "plateReverb", 20, { { "Decay", 45 } } } },
      {},
      voice({ { SAW1, FI, 0.7f }, { SAW2, FI, 0.7f }, { E2, CUT, 0.45f } }) },

    { "organ_pulse", "Organ Pulse", kEngine, "Keys", { "bright", "steady" }, { "pop", "rock" },
      "Square waves an octave apart with an organ's instant envelope, bright and steady, the filter "
      "nearly open.",
      { { o1Saw, 0 }, { o1Pulse, 80 }, { o2Saw, 0 }, { o2Pulse, 60 }, { o2Pitch, 12 }, { cutoff, 5000 },
        { reso, 0 }, { e1a, 0.002f }, { e1d, 0.1f }, { e1s, 100 }, { e1r, 0.05f } },
      { { kChorusSlot, "bbdChorus", 30, {} } },
      {},
      voice({ { PUL1, FI, 0.7f }, { PUL2, FI, 0.6f } }) },

    // ------------------------------------------------------------------ percussion and effects
    { "ladder_kick", "Ladder Kick", kEngine, "Percussion", { "punchy", "deep" }, { "techno", "electronic" },
      "The filter self-oscillating, its pitch dropped by envelope 2 from a click to a boom, gated by "
      "the sequencer on the beat: hold a key for a kick drum pattern.",
      { { seqGates, 1 }, { seqGate, 20 }, { cutoff, 60 }, { reso, 100 }, { drive, 30 }, { fKey, 0 },
        { ampGain, 0 }, { e1a, 0.001f }, { e1d, 0.35f }, { e1s, 0 }, { e1r, 0.3f }, { e2a, 0.001f },
        { e2d, 0.06f }, { e2s, 0 }, { voiceMode, kMono } },
      {},
      {},
      voice({ { NZ, FI, 0.05f }, { E2, CUT, 0.6f } }),
      gates("x...x...x...x...") },

    { "noise_hat", "Noise Hat", kEngine, "Percussion", { "crisp", "bright" }, { "techno", "house" },
      "Bright noise through a high, resonant filter, gated in sixteenths with accents on row B: a "
      "hi-hat pattern from one held key.",
      { { seqGates, 1 }, { seqGate, 15 }, { noise, 100 }, { colour, 80 }, { cutoff, 9000 }, { reso, 40 },
        { fKey, 0 }, { e1a, 0.001f }, { e1d, 0.05f }, { e1s, 0 }, { e1r, 0.03f }, { voiceMode, kMono } },
      {},
      {},
      voice({ { NZ, FI, 1.0f }, { SB, LEVEL, 0.5f } }),
      join({ gates("x.xxx.xxx.xxx.xx"), row(Lane::B, { 0.5f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.0f, 0.5f }) }) },

    { "laser_sweep", "Laser Sweep", kEngine, "Effect", { "zappy", "retro" }, { "soundtrack", "electronic" },
      "Envelope 2 drops oscillator 1 four octaves in a fraction of a second through a resonant "
      "filter: the laser of a thousand space films.",
      { { cutoff, 2000 }, { reso, 60 }, { e1a, 0.001f }, { e1d, 0.4f }, { e1s, 0 }, { e1r, 0.2f },
        { e2a, 0.001f }, { e2d, 0.3f }, { e2s, 0 } },
      { { kDelaySlot, "tapeDelay", 30, { { "Time", 300 }, { "Feedback", 45 } } } },
      {},
      voice({ { SAW1, FI, 1.0f }, { E2, PITCH1, 0.9f }, { E2, CUT, 0.3f } }) },

    { "sample_hold_computer", "Sample Hold Computer", kEngine, "Effect", { "random", "bleepy" }, { "soundtrack", "experimental" },
      "The sample-and-hold, sampling its own noise eight times a second, throws oscillator 1's pitch "
      "and the cutoff about: the computer-at-work bleeps of old science fiction.",
      { { holdRate, 8 }, { o1Saw, 0 }, { o1Pulse, 80 }, { cutoff, 1500 }, { reso, 45 }, { e1a, 0.002f },
        { e1d, 0.3f }, { e1s, 90 }, { e1r, 0.2f } },
      { { kReverbSlot, "springReverb", 25, { { "Decay", 2 } } } },
      {},
      voice({ { PUL1, FI, 1.0f }, { SH, PITCH1, 0.25f }, { SH, CUT, 0.2f } }) },

    }};
    // clang-format on
    return bank;
}

} // namespace relic::factory::ss
