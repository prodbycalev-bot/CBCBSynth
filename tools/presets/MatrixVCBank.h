#pragma once

// The Matrix VC factory bank, authored in real units. See FactoryPresetTool.cpp.
//
// Each patch lists the parameters that differ from Relic's defaults and its whole pin patch: a
// patch with no pins sounds like Init (oscillator 1's ramp through the filter into the envelope).
// Pin levels follow the engine's conventions (docs/DSP_NOTES/MatrixVC.md): into a pitch or cutoff
// column a full pin is 4 octaves, into Decay 3 octaves, and the Keyboard row pinned at 1.0 tracks
// one octave per octave. The sounds are a first draft voiced by measurement and by the DSP notes,
// not by ear: they are meant to be auditioned and adjusted (the notes' listening checklist).
//
// The spring in many of these is the FX rack's spring reverb, not part of the engine (ADR-033).

#include "BankTypes.h"

#include "engines/MatrixVC/MatrixVCParams.h"

#include <string_view>
#include <vector>

namespace relic::factory::mvc
{

inline constexpr std::string_view kEngine = "matrixvc";

// Pin rows and columns, short so the patches read as a patch sheet.
using matrixvc::Column;
using matrixvc::Row;

constexpr int r(Row row) noexcept
{
    return static_cast<int>(row);
}

constexpr int c(Column column) noexcept
{
    return static_cast<int>(column);
}

inline constexpr int S1 = r(Row::Osc1Sine), R1 = r(Row::Osc1Ramp), P2 = r(Row::Osc2Pulse),
                     T2 = r(Row::Osc2Triangle), P3 = r(Row::Osc3Pulse), T3 = r(Row::Osc3Triangle),
                     NZ = r(Row::Noise), RM = r(Row::Ring), FL = r(Row::Filter), ES = r(Row::EnvSignal),
                     TZ = r(Row::Trapezoid), SX = r(Row::StickX), SY = r(Row::StickY), KB = r(Row::Keyboard),
                     VL = r(Row::Velocity), GT = r(Row::Gate);

inline constexpr int OL = c(Column::OutLeft), OR = c(Column::OutRight), EI = c(Column::EnvInput),
                     RA = c(Column::RingA), RB = c(Column::RingB), FI = c(Column::FilterInput),
                     PITCH1 = c(Column::Osc1Pitch), PITCH2 = c(Column::Osc2Pitch),
                     PITCH3 = c(Column::Osc3Pitch), CUT = c(Column::FilterCutoff),
                     RES = c(Column::FilterResonance), SHAPE1 = c(Column::Osc1Shape),
                     SHAPE2 = c(Column::Osc2Shape), SHAPE3 = c(Column::Osc3Shape),
                     LEVEL = c(Column::EnvLevel), DECAY = c(Column::Decay);

// Parameter ids.
inline constexpr std::string_view o1Pitch = "engine.matrixvc.osc1.pitch",
                                  o1Shape = "engine.matrixvc.osc1.shape",
                                  o1Sine = "engine.matrixvc.osc1.sineLevel",
                                  o1Ramp = "engine.matrixvc.osc1.rampLevel",
                                  o1Key = "engine.matrixvc.osc1.keyTrack";
inline constexpr std::string_view o2Pitch = "engine.matrixvc.osc2.pitch",
                                  o2Shape = "engine.matrixvc.osc2.shape",
                                  o2Pulse = "engine.matrixvc.osc2.pulseLevel",
                                  o2Tri = "engine.matrixvc.osc2.triangleLevel",
                                  o2Key = "engine.matrixvc.osc2.keyTrack";
inline constexpr std::string_view o3Pitch = "engine.matrixvc.osc3.pitch",
                                  o3Shape = "engine.matrixvc.osc3.shape",
                                  o3Pulse = "engine.matrixvc.osc3.pulseLevel",
                                  o3Tri = "engine.matrixvc.osc3.triangleLevel",
                                  o3Key = "engine.matrixvc.osc3.keyTrack";
inline constexpr std::string_view unstable = "engine.matrixvc.osc.instability",
                                  noise = "engine.matrixvc.noise.level",
                                  colour = "engine.matrixvc.noise.colour",
                                  ring = "engine.matrixvc.ring.level";
inline constexpr std::string_view cutoff = "engine.matrixvc.filter.cutoff",
                                  reso = "engine.matrixvc.filter.resonance",
                                  drive = "engine.matrixvc.filter.drive",
                                  fLevel = "engine.matrixvc.filter.level",
                                  fKey = "engine.matrixvc.filter.keyTrack";
inline constexpr std::string_view attack = "engine.matrixvc.env.attack", on = "engine.matrixvc.env.on",
                                  decay = "engine.matrixvc.env.decay", off = "engine.matrixvc.env.off",
                                  envMode = "engine.matrixvc.env.mode",
                                  envOut = "engine.matrixvc.env.signalLevel",
                                  trapLevel = "engine.matrixvc.env.trapezoidLevel",
                                  velocity = "engine.matrixvc.env.velocity";
inline constexpr std::string_view stickX = "engine.matrixvc.stick.x", stickY = "engine.matrixvc.stick.y";
inline constexpr std::string_view glide = "global.glide", age = "global.age", master = "global.master",
                                  voiceMode = "global.voiceMode";

namespace mode
{
inline constexpr float kSingle = 0, kRepeat = 1, kGated = 2;
}

inline constexpr float kMono = 1; // global.voiceMode

// The rack's default layout: chorus, tape delay, plate in slots 1 to 3.
inline constexpr int kChorusSlot = 0;
inline constexpr int kDelaySlot = 1;
inline constexpr int kReverbSlot = 2;

/** The init patch's signal path, which most patches start from: the filter into the envelope,
    and the envelope's output to both sides. */
inline std::vector<Pin> throughFilter(std::vector<Pin> sources)
{
    sources.push_back({ FL, EI, 1.0f });
    sources.push_back({ ES, OL, 1.0f });
    sources.push_back({ ES, OR, 1.0f });
    return sources;
}

/** Into the envelope directly, with no filter. */
inline std::vector<Pin> toEnvelope(std::vector<Pin> sources)
{
    sources.push_back({ ES, OL, 1.0f });
    sources.push_back({ ES, OR, 1.0f });
    return sources;
}

inline const Bank& matrixVcBank()
{
    // clang-format off
    static const Bank bank{ "matrixvc", {

    // ------------------------------------------------------------------ bass
    { "squelch_bass", "Squelch Bass", kEngine, "Bass", { "acid", "punchy" }, { "electronic", "techno" },
      "Oscillator 2's pulse an octave down into a resonant, driven filter, with the trapezoid "
      "snapping the cutoff open on every note. Play it legato for slides.",
      { { o2Pitch, -24 }, { o2Shape, 20 }, { o2Tri, 0 }, { cutoff, 260 }, { reso, 62 }, { drive, 70 },
        { envMode, mode::kGated }, { attack, 0.003f }, { on, 0 }, { decay, 0.28f }, { voiceMode, kMono },
        { glide, 0.06f } },
      {},
      {},
      throughFilter({ { P2, FI, 1.0f }, { TZ, CUT, 0.32f } }) },

    { "wobble_bass", "Wobble Bass", kEngine, "Bass", { "dark", "moving" }, { "electronic", "dubstep" },
      "Oscillator 3 at about 2 Hz sweeps the cutoff of a low pulse. Oscillator 3's pitch sets the "
      "wobble rate.",
      { { o2Pitch, -24 }, { o2Tri, 0 }, { o3Pitch, -84 }, { cutoff, 350 }, { reso, 55 }, { drive, 60 },
        { envMode, mode::kGated }, { attack, 0.005f }, { decay, 0.2f }, { voiceMode, kMono } },
      {},
      {},
      throughFilter({ { P2, FI, 1.0f }, { T3, CUT, 0.4f } }) },

    { "sub_rumble", "Sub Rumble", kEngine, "Bass", { "dark", "heavy" }, { "film", "ambient" },
      "A ramp and a pulse two octaves down, a few cents apart, through a heavily driven filter. "
      "Slow to swell and slow to fade.",
      { { o1Pitch, -24 }, { o2Pitch, -24.15f }, { o2Tri, 0 }, { o2Pulse, 60 }, { cutoff, 250 }, { reso, 40 },
        { drive, 90 }, { envMode, mode::kGated }, { attack, 0.3f }, { decay, 3.0f } },
      { { kReverbSlot, "hall", 20, { { "Decay", 4 }, { "Size", 80 } } } },
      {},
      throughFilter({ { R1, FI, 0.7f }, { P2, FI, 0.6f } }) },

    // ------------------------------------------------------------------ lead
    { "diode_lead", "Diode Lead", kEngine, "Lead", { "bright", "raw" }, { "electronic", "synthwave" },
      "The ramp through the diode filter, resonant and driven, held while the key is down. The "
      "cutoff follows the keyboard.",
      { { cutoff, 1800 }, { reso, 45 }, { drive, 50 }, { fKey, 70 }, { envMode, mode::kGated },
        { attack, 0.01f }, { decay, 0.3f }, { voiceMode, kMono }, { glide, 0.04f } },
      { { kDelaySlot, "tapeDelay", 25, { { "Time", 320 }, { "Feedback", 35 } } } },
      {},
      throughFilter({ { R1, FI, 1.0f } }) },

    { "sine_whistle", "Sine Whistle", kEngine, "Lead", { "pure", "vintage" }, { "film", "experimental" },
      "Oscillator 1's sine alone, with oscillator 3 at about 6 Hz adding a light vibrato.",
      { { o1Sine, 80 }, { o1Ramp, 0 }, { o3Pitch, -66 }, { envMode, mode::kGated }, { attack, 0.04f },
        { decay, 0.4f }, { voiceMode, kMono }, { glide, 0.08f } },
      { { kReverbSlot, "plateReverb", 25, { { "Decay", 50 } } } },
      {},
      toEnvelope({ { S1, EI, 1.0f }, { T3, PITCH1, 0.006f } }) },

    { "singing_filter", "Singing Filter", kEngine, "Lead", { "pure", "eerie" }, { "experimental", "film" },
      "No oscillators: the filter at full resonance is the voice, its cutoff tracking the keyboard "
      "one to one, with a breath of noise to start it.",
      { { cutoff, 440 }, { reso, 100 }, { fKey, 100 }, { noise, 30 }, { envMode, mode::kGated },
        { attack, 0.05f }, { decay, 0.5f }, { voiceMode, kMono } },
      { { kReverbSlot, "plateReverb", 30, { { "Decay", 60 } } } },
      {},
      throughFilter({ { NZ, FI, 0.05f } }) },

    { "stick_sweep", "Stick Sweep", kEngine, "Lead", { "expressive", "raw" }, { "electronic", "experimental" },
      "The stick's X axis sweeps the cutoff; the mod wheel moves the stick. Y bends oscillator 1.",
      { { cutoff, 600 }, { reso, 55 }, { drive, 40 }, { envMode, mode::kGated }, { attack, 0.01f },
        { decay, 0.3f } },
      {},
      { { ModSource::ModWheel, stickX, 100 } },
      throughFilter({ { R1, FI, 1.0f }, { SX, CUT, 0.6f }, { SY, PITCH1, 0.05f } }) },

    { "feedback_howl", "Feedback Howl", kEngine, "Lead", { "aggressive", "unstable" }, { "experimental", "noise" },
      "The filter's output frequency-modulates oscillator 1, the ramp it is filtering. A loop the "
      "pin level keeps on the edge.",
      { { cutoff, 900 }, { reso, 75 }, { drive, 60 }, { envMode, mode::kGated }, { attack, 0.02f },
        { decay, 0.5f } },
      {},
      {},
      throughFilter({ { R1, FI, 1.0f }, { FL, PITCH1, 0.05f } }) },

    // ------------------------------------------------------------------ keys
    { "ring_bell", "Ring Bell", kEngine, "Keys", { "metallic", "glassy" }, { "ambient", "film" },
      "Oscillator 1's sine times oscillator 2's triangle at an inharmonic ratio through the ring "
      "modulator: a struck bell that rings out whatever the key does.",
      { { o1Sine, 80 }, { o1Ramp, 0 }, { o2Pitch, 15.86f }, { o2Pulse, 0 }, { envMode, mode::kSingle },
        { attack, 0.002f }, { on, 0 }, { decay, 2.5f } },
      { { kReverbSlot, "springReverb", 30, { { "Decay", 3 }, { "Drip", 40 } } } },
      {},
      toEnvelope({ { S1, RA, 1.0f }, { T2, RB, 1.0f }, { RM, EI, 1.0f } }) },

    { "cross_mod_metal", "Cross-Mod Metal", kEngine, "Keys", { "metallic", "harsh" }, { "industrial", "experimental" },
      "Oscillator 2's triangle frequency-modulates oscillator 1's sine at audio rate, a fifth "
      "above, then the filter. Each note decays on its own.",
      { { o1Sine, 80 }, { o1Ramp, 0 }, { o2Pitch, 7 }, { o2Pulse, 0 }, { cutoff, 4000 }, { reso, 20 },
        { envMode, mode::kSingle }, { attack, 0.002f }, { on, 0.05f }, { decay, 1.2f } },
      { { kReverbSlot, "plateReverb", 20, { { "Decay", 45 } } } },
      {},
      throughFilter({ { S1, FI, 1.0f }, { T2, PITCH1, 0.3f } }) },

    { "spring_pluck", "Spring Pluck", kEngine, "Keys", { "twangy", "vintage" }, { "surf", "film" },
      "A short trapezoid opens the filter on a ramp, into a spring reverb with plenty of drip.",
      { { cutoff, 500 }, { reso, 35 }, { envMode, mode::kSingle }, { attack, 0.002f }, { on, 0 },
        { decay, 0.4f } },
      { { kReverbSlot, "springReverb", 45, { { "Drip", 90 }, { "Decay", 2.5f } } } },
      {},
      throughFilter({ { R1, FI, 1.0f }, { TZ, CUT, 0.5f } }) },

    { "triangle_organ", "Triangle Organ", kEngine, "Keys", { "soft", "vintage" }, { "pop", "lounge" },
      "Three oscillators straight into the envelope, no filter: two triangles an octave apart and a "
      "sine, with the rotary speaker.",
      { { o1Sine, 60 }, { o1Ramp, 0 }, { o2Pitch, 0 }, { o2Pulse, 0 }, { o3Pitch, 12 }, { o3Pulse, 0 },
        { o3Key, 1 }, { envMode, mode::kGated }, { attack, 0.005f }, { decay, 0.1f } },
      { { kChorusSlot, "rotary", 100, {} } },
      {},
      toEnvelope({ { S1, EI, 0.5f }, { T2, EI, 0.5f }, { T3, EI, 0.35f } }) },

    { "fifths", "Fifths", kEngine, "Keys", { "bold", "raw" }, { "rock", "electronic" },
      "A ramp and a pulse a fifth apart through the filter, with velocity opening it.",
      { { o2Pitch, 7 }, { o2Tri, 0 }, { cutoff, 1200 }, { reso, 25 }, { velocity, 60 },
        { envMode, mode::kGated }, { attack, 0.005f }, { decay, 0.35f } },
      { { kDelaySlot, "bbdDelay", 20, { { "Time", 280 } } } },
      {},
      throughFilter({ { R1, FI, 0.7f }, { P2, FI, 0.6f }, { VL, CUT, 0.25f } }) },

    // ------------------------------------------------------------------ brass
    { "velocity_brass", "Velocity Brass", kEngine, "Brass", { "warm", "punchy" }, { "film", "funk" },
      "A ramp and a pulse with the trapezoid and velocity both opening the filter: play harder for "
      "a brassier attack.",
      { { o2Pitch, -0.1f }, { o2Tri, 0 }, { cutoff, 500 }, { reso, 15 }, { velocity, 80 },
        { envMode, mode::kGated }, { attack, 0.05f }, { decay, 0.4f } },
      { { kChorusSlot, "bbdChorus", 30, {} } },
      {},
      throughFilter({ { R1, FI, 0.7f }, { P2, FI, 0.6f }, { TZ, CUT, 0.4f }, { VL, CUT, 0.2f } }) },

    // ------------------------------------------------------------------ pad
    { "slow_phase_pad", "Slow Phase Pad", kEngine, "Pad", { "lush", "moving" }, { "ambient", "synthwave" },
      "A ramp and a slowly width-modulated pulse a few cents apart, swelling in and out, through "
      "chorus and plate.",
      { { o2Pitch, -11.9f }, { o2Tri, 0 }, { o3Pitch, -90 }, { cutoff, 1500 }, { reso, 20 },
        { envMode, mode::kGated }, { attack, 0.3f }, { decay, 2.0f } },
      { { kChorusSlot, "bbdChorus", 50, {} }, { kReverbSlot, "plateReverb", 35, { { "Decay", 75 } } } },
      {},
      throughFilter({ { R1, FI, 0.6f }, { P2, FI, 0.6f }, { T3, SHAPE2, 0.5f } }) },

    { "drone_machine", "Drone Machine", kEngine, "Drone", { "dark", "evolving" }, { "ambient", "drone" },
      "Three detuned sources with high instability, oscillator 3 drifting the cutoff, into a hall.",
      { { o2Pitch, -12.1f }, { o3Pitch, -92 }, { unstable, 80 }, { cutoff, 800 }, { reso, 35 },
        { envMode, mode::kGated }, { attack, 0.4f }, { decay, 4.0f }, { age, 40 } },
      { { kReverbSlot, "hall", 40, { { "Decay", 8 }, { "Size", 90 } } } },
      {},
      throughFilter({ { R1, FI, 0.7f }, { P2, FI, 0.5f }, { T2, FI, 0.4f }, { T3, CUT, 0.2f } }) },

    // ------------------------------------------------------------------ percussion
    { "pitched_kick", "Pitched Kick", kEngine, "Percussion", { "punchy", "deep" }, { "electronic", "techno" },
      "A sine at 65 Hz whose pitch the trapezoid throws up and lets fall. It ignores the key.",
      { { o1Pitch, -36 }, { o1Key, 0 }, { o1Sine, 90 }, { o1Ramp, 0 }, { envMode, mode::kSingle },
        { attack, 0.002f }, { on, 0 }, { decay, 0.35f } },
      {},
      {},
      toEnvelope({ { S1, EI, 1.0f }, { TZ, PITCH1, 0.25f } }) },

    { "noise_snare", "Noise Snare", kEngine, "Percussion", { "crisp", "vintage" }, { "electronic", "lo-fi" },
      "Bright noise and a 200 Hz triangle into the envelope, struck short, through the spring.",
      { { colour, 40 }, { o2Pitch, -5 }, { o2Key, 0 }, { o2Pulse, 0 }, { envMode, mode::kSingle },
        { attack, 0.002f }, { on, 0 }, { decay, 0.18f } },
      { { kReverbSlot, "springReverb", 25, { { "Decay", 1.5f } } } },
      {},
      toEnvelope({ { NZ, EI, 0.8f }, { T2, EI, 0.5f } }) },

    { "gong", "Gong", kEngine, "Percussion", { "metallic", "huge" }, { "film", "ambient" },
      "Noise through a resonant filter, ring-modulated by a sine, struck and left to ring.",
      { { o1Sine, 80 }, { o1Ramp, 0 }, { o1Pitch, -17 }, { cutoff, 600 }, { reso, 80 },
        { envMode, mode::kSingle }, { attack, 0.002f }, { on, 0.1f }, { decay, 4.0f } },
      { { kReverbSlot, "hall", 35, { { "Decay", 6 } } } },
      {},
      toEnvelope({ { NZ, FI, 1.0f }, { FL, RA, 1.0f }, { S1, RB, 1.0f }, { RM, EI, 1.0f } }) },

    // ------------------------------------------------------------------ sequence
    { "repeating_pulse", "Repeating Pulse", kEngine, "Sequence", { "rhythmic", "moving" }, { "electronic", "ambient" },
      "The trapezoid in Repeat mode makes the rhythm while the key is held; oscillator 3 moves the "
      "cutoff slowly across the repeats.",
      { { o2Tri, 0 }, { o3Pitch, -94 }, { cutoff, 700 }, { reso, 50 }, { envMode, mode::kRepeat },
        { attack, 0.002f }, { on, 0.05f }, { decay, 0.1f }, { off, 0.12f } },
      { { kDelaySlot, "tapeDelay", 30, { { "Sync", 4 }, { "Feedback", 45 } } } },
      {},
      throughFilter({ { P2, FI, 1.0f }, { T3, CUT, 0.25f } }) },

    { "bubbles", "Bubbles", kEngine, "Sequence", { "liquid", "playful" }, { "experimental", "ambient" },
      "A ringing filter struck by fast repeating trapezoids, with oscillator 3 varying each decay.",
      { { cutoff, 700 }, { reso, 92 }, { fKey, 100 }, { o3Pitch, -80 }, { envMode, mode::kRepeat },
        { attack, 0.002f }, { on, 0 }, { decay, 0.08f }, { off, 0.06f }, { master, 6 } },
      { { kDelaySlot, "bbdDelay", 30, { { "Time", 180 }, { "Feedback", 40 } } } },
      {},
      throughFilter({ { NZ, FI, 0.06f }, { TZ, CUT, 0.6f }, { T3, DECAY, 0.3f } }) },

    // ------------------------------------------------------------------ effects
    { "wind_through_wire", "Wind Through Wire", kEngine, "Effect", { "airy", "evolving" }, { "film", "ambient" },
      "Noise into a resonant filter that oscillator 3 sweeps once a second. Hold the key.",
      { { colour, 30 }, { o3Pitch, -96 }, { cutoff, 900 }, { reso, 70 }, { envMode, mode::kGated },
        { attack, 0.3f }, { decay, 2.0f }, { master, 8 } },
      { { kReverbSlot, "plateReverb", 40, { { "Decay", 80 }, { "Size", 90 } } } },
      {},
      throughFilter({ { NZ, FI, 1.0f }, { T3, CUT, 0.3f } }) },

    { "laser_zap", "Laser Zap", kEngine, "Effect", { "retro", "piercing" }, { "electronic", "game" },
      "The trapezoid throws oscillator 1's pitch up and lets it fall, fast.",
      { { cutoff, 3000 }, { reso, 40 }, { envMode, mode::kSingle }, { attack, 0.002f }, { on, 0 },
        { decay, 0.15f } },
      { { kDelaySlot, "bbdDelay", 25, { { "Time", 220 } } } },
      {},
      throughFilter({ { R1, FI, 1.0f }, { TZ, PITCH1, 0.4f } }) },

    { "ring_robot", "Ring Robot", kEngine, "Effect", { "robotic", "metallic" }, { "electronic", "experimental" },
      "The ramp ring-modulated by oscillator 3 an octave down and tracking the key, then filtered.",
      { { o3Pitch, -12 }, { o3Key, 1 }, { o3Pulse, 0 }, { cutoff, 2500 }, { reso, 30 },
        { envMode, mode::kGated }, { attack, 0.005f }, { decay, 0.3f } },
      {},
      {},
      throughFilter({ { R1, RA, 1.0f }, { T3, RB, 1.0f }, { RM, FI, 1.0f } }) },

    { "distant_radio", "Distant Radio", kEngine, "Effect", { "lo-fi", "nostalgic" }, { "lo-fi", "film" },
      "A ramp with a little noise, narrowed by the filter and crushed by the bit reducer.",
      { { cutoff, 1200 }, { reso, 30 }, { envMode, mode::kGated }, { attack, 0.01f }, { decay, 0.4f },
        { master, -12 } },
      { { kChorusSlot, "bitReducer", 60, {} } },
      {},
      throughFilter({ { R1, FI, 1.0f }, { NZ, FI, 0.15f } }) },

    }};
    // clang-format on
    return bank;
}

} // namespace relic::factory::mvc
