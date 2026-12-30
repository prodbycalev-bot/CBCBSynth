#pragma once

// The factory bank, authored in real units. See FactoryPresetTool.cpp.
//
// Each patch lists only what differs from Relic's defaults (osc 1 saw at 8', filter 3 kHz, the
// rack's chorus, tape delay and plate all off). The sounds are a first draft voiced by
// measurement and by the engine's DSP notes, not by ear: they are meant to be auditioned and
// adjusted (docs/DSP_NOTES/Dream80.md, listening checklist).

#include "core/modulation/ModRouting.h"

#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace relic::factory
{

inline constexpr const char* kAuthor = "Relic Factory";

struct Effect
{
    int slot = 0;                                           ///< 0-based rack slot
    std::string_view type;                                  ///< effect id
    float mix = 50.0f;                                      ///< percent
    std::vector<std::pair<std::string_view, float>> values; ///< by the effect's parameter names
};

struct Route
{
    ModSource source = ModSource::None;
    std::string_view destination;
    float amount = 0.0f; ///< percent of the destination's range
    ModSource via = ModSource::None;
    float lagMs = 0.0f;
    ModPolarity polarity = ModPolarity::Source;
};

struct Patch
{
    std::string_view file;
    std::string_view name;
    std::string_view engine;
    std::string_view category;
    std::vector<std::string_view> character;
    std::vector<std::string_view> genre;
    std::string_view description;
    std::vector<std::pair<std::string_view, float>> values; ///< host parameter id, plain value
    std::vector<Effect> effects;
    std::vector<Route> routes;
};

struct Bank
{
    std::string_view folder;
    std::vector<Patch> patches;
};

// Choice indices, named so the table below reads.
namespace range
{
inline constexpr float k32 = 0, k16 = 1, k8 = 2, k4 = 3, k2 = 4, k1 = 5;
}

namespace wave
{
inline constexpr float kSaw = 0, kPulse = 1, kSine = 2;
}

namespace filter
{
inline constexpr float kLadder = 0, kSnarl = 1, kMorph = 2;
}

namespace lfo
{
inline constexpr float kSine = 0, kTriangle = 1, kSaw = 2, kSquare = 3;
}

namespace voice
{
inline constexpr float kPoly = 0, kMono = 1, kLegato = 2;
}

namespace chorus
{
inline constexpr float kOne = 0, kTwo = 1, kBoth = 2, kEnsemble = 3, kDual = 4;
}

inline constexpr int kChorusSlot = 0;
inline constexpr int kDelaySlot = 1;
inline constexpr int kReverbSlot = 2;

// Parameter ids.
inline constexpr std::string_view o1On = "engine.dream80.osc1.on", o1Range = "engine.dream80.osc1.range",
                                  o1Wave = "engine.dream80.osc1.wave", o1Level = "engine.dream80.osc1.level",
                                  o1Fine = "engine.dream80.osc1.fine";
inline constexpr std::string_view o2On = "engine.dream80.osc2.on", o2Range = "engine.dream80.osc2.range",
                                  o2Wave = "engine.dream80.osc2.wave", o2Level = "engine.dream80.osc2.level",
                                  o2Fine = "engine.dream80.osc2.fine";
inline constexpr std::string_view o3On = "engine.dream80.osc3.on", o3Range = "engine.dream80.osc3.range",
                                  o3Wave = "engine.dream80.osc3.wave", o3Level = "engine.dream80.osc3.level",
                                  o3Fine = "engine.dream80.osc3.fine";
inline constexpr std::string_view pw = "engine.dream80.pulseWidth", noise = "engine.dream80.noise.level",
                                  hpf = "engine.dream80.hpf.cutoff";
inline constexpr std::string_view fType = "engine.dream80.filter.type",
                                  cutoff = "engine.dream80.filter.cutoff",
                                  reso = "engine.dream80.filter.resonance",
                                  drive = "engine.dream80.filter.drive",
                                  envAmt = "engine.dream80.filter.envAmount",
                                  keyTrack = "engine.dream80.filter.keyTrack",
                                  pressure = "engine.dream80.filter.pressure";
inline constexpr std::string_view aA = "engine.dream80.amp.attack", aD = "engine.dream80.amp.decay",
                                  aS = "engine.dream80.amp.sustain", aR = "engine.dream80.amp.release",
                                  vel = "engine.dream80.amp.velocity";
inline constexpr std::string_view fA = "engine.dream80.fenv.attack", fD = "engine.dream80.fenv.decay",
                                  fS = "engine.dream80.fenv.sustain", fR = "engine.dream80.fenv.release";
inline constexpr std::string_view lRate = "engine.dream80.lfo.rate", lWave = "engine.dream80.lfo.wave",
                                  lAmt = "engine.dream80.lfo.amount",
                                  lVib = "engine.dream80.lfo.wheelVibrato",
                                  lRetrig = "engine.dream80.lfo.retrigger",
                                  lPhase = "engine.dream80.lfo.phase";
inline constexpr std::string_view glide = "global.glide", mode = "global.voiceMode", unison = "global.unison",
                                  detune = "global.unisonDetune", age = "global.age",
                                  master = "global.master";

inline constexpr std::string_view kEngine = "dream80";

inline const std::vector<Bank>& banks()
{
    // clang-format off
    static const std::vector<Bank> all{ { "dream80", {

    // ------------------------------------------------------------------ brass
    { "brass_section", "Brass Section", kEngine, "Brass", { "warm", "punchy" }, { "film", "synthwave" },
      "Two detuned saws through the ladder with a slow filter attack, the classic polyphonic brass. "
      "Press harder to open it further.",
      { { o2On, 1 }, { o2Fine, 9 }, { cutoff, 900 }, { reso, 10 }, { envAmt, 55 }, { pressure, 70 },
        { fA, 0.12f }, { fD, 0.9f }, { fS, 45 }, { fR, 0.35f }, { aA, 0.03f }, { aD, 0.6f }, { aS, 85 }, { aR, 0.35f } },
      { { kChorusSlot, "bbdChorus", 35, { { "Mode", chorus::kOne } } },
        { kReverbSlot, "plateReverb", 18, { { "Decay", 45 } } } },
      {} },

    { "swell_brass", "Swell Brass", kEngine, "Brass", { "evolving", "warm" }, { "film" },
      "Slow-swelling brass: the filter envelope opens over a second, and the mod wheel adds resonance.",
      { { o2On, 1 }, { o2Fine, -8 }, { o3On, 1 }, { o3Range, range::k16 }, { o3Wave, wave::kSaw }, { o3Level, 35 },
        { cutoff, 600 }, { reso, 20 }, { envAmt, 60 }, { fA, 1.1f }, { fD, 2.0f }, { fS, 60 },
        { aA, 0.6f }, { aS, 90 }, { aR, 0.8f } },
      { { kChorusSlot, "bbdChorus", 40, { { "Mode", chorus::kTwo } } },
        { kReverbSlot, "plateReverb", 30, { { "Decay", 60 }, { "Size", 70 } } } },
      { { ModSource::ModWheel, reso, 45 }, { ModSource::Velocity, cutoff, 12 } } },

    { "velvet_horns", "Velvet Horns", kEngine, "Brass", { "soft", "warm" }, { "ambient", "film" },
      "Muted brass on the 12 dB filter, rounder than the ladder, with gentle vibrato from the mod wheel.",
      { { o1Wave, wave::kPulse }, { pw, 38 }, { o2On, 1 }, { o2Fine, 6 }, { fType, filter::kMorph },
        { cutoff, 1100 }, { reso, 12 }, { envAmt, 35 }, { fA, 0.25f }, { fS, 50 },
        { aA, 0.12f }, { aS, 85 }, { aR, 0.5f }, { lRate, 5.2f }, { lVib, 0.3f } },
      { { kReverbSlot, "plateReverb", 25, { { "Decay", 55 }, { "Damping", 6000 } } } },
      {} },

    { "stab_brass", "Stab Brass", kEngine, "Brass", { "bright", "punchy" }, { "funk", "pop" },
      "Short, bright brass hits: a fast filter envelope and no sustain.",
      { { o2On, 1 }, { o2Fine, 11 }, { cutoff, 700 }, { reso, 18 }, { envAmt, 70 }, { drive, 35 },
        { fA, 0.005f }, { fD, 0.22f }, { fS, 15 }, { aA, 0.004f }, { aD, 0.35f }, { aS, 0 }, { aR, 0.2f }, { vel, 70 } },
      { { kReverbSlot, "plateReverb", 15, { { "Decay", 35 } } } },
      { { ModSource::Velocity, cutoff, 15 } } },

    // ---------------------------------------------------------------- strings
    { "ensemble_strings", "Ensemble Strings", kEngine, "Strings", { "lush", "wide" }, { "disco", "film" },
      "Bright saws with a slow attack into the ensemble chorus: the string-machine sound.",
      { { o2On, 1 }, { o2Range, range::k4 }, { o2Level, 45 }, { o2Fine, 4 }, { hpf, 140 }, { cutoff, 5200 },
        { reso, 5 }, { envAmt, 10 }, { aA, 0.45f }, { aD, 1.0f }, { aS, 90 }, { aR, 1.1f } },
      { { kChorusSlot, "bbdChorus", 70, { { "Mode", chorus::kEnsemble }, { "Depth", 70 } } },
        { kReverbSlot, "plateReverb", 30, { { "Decay", 65 } } } },
      {} },

    { "slow_strings", "Slow Strings", kEngine, "Strings", { "dark", "lush" }, { "ambient", "film" },
      "Dark, slow strings with a long release and a large plate.",
      { { o2On, 1 }, { o2Fine, -6 }, { o3On, 1 }, { o3Range, range::k16 }, { o3Wave, wave::kSaw }, { o3Level, 30 },
        { cutoff, 2200 }, { reso, 8 }, { envAmt, 20 }, { fA, 1.5f }, { fS, 60 },
        { aA, 1.4f }, { aS, 95 }, { aR, 2.8f } },
      { { kChorusSlot, "bbdChorus", 55, { { "Mode", chorus::kBoth } } },
        { kReverbSlot, "plateReverb", 40, { { "Decay", 80 }, { "Size", 85 }, { "Pre-Delay", 40 } } } },
      { { ModSource::Lfo1, o2Fine, 3 } } },

    { "glass_strings", "Glass Strings", kEngine, "Strings", { "bright", "airy" }, { "ambient", "pop" },
      "Thin, high strings: two octaves of pulse with a moving pulse width, through the high-pass.",
      { { o1Wave, wave::kPulse }, { o1Range, range::k4 }, { o2On, 1 }, { o2Wave, wave::kPulse }, { o2Range, range::k8 },
        { o2Fine, 5 }, { pw, 30 }, { hpf, 320 }, { cutoff, 7000 }, { envAmt, 0 },
        { aA, 0.35f }, { aS, 90 }, { aR, 1.4f }, { lRate, 0.4f }, { lWave, lfo::kTriangle } },
      { { kChorusSlot, "bbdChorus", 60, { { "Mode", chorus::kDual } } },
        { kReverbSlot, "plateReverb", 35, { { "Decay", 70 }, { "Bandwidth", 16000 } } } },
      { { ModSource::Lfo1, pw, 30 } } },

    // ------------------------------------------------------------------- pads
    { "midnight_pad", "Midnight Pad", kEngine, "Pad", { "dark", "warm" }, { "ambient", "synthwave" },
      "A warm, dark pad: detuned saws, a closed ladder and a long plate.",
      { { o2On, 1 }, { o2Fine, 12 }, { cutoff, 800 }, { reso, 22 }, { envAmt, 30 }, { fA, 1.2f }, { fD, 3.0f },
        { fS, 40 }, { aA, 0.9f }, { aS, 90 }, { aR, 2.5f } },
      { { kChorusSlot, "bbdChorus", 45, { { "Mode", chorus::kTwo } } },
        { kReverbSlot, "plateReverb", 40, { { "Decay", 75 }, { "Size", 80 } } } },
      {} },

    { "warm_haze", "Warm Haze", kEngine, "Pad", { "soft", "warm" }, { "ambient", "lofi" },
      "Soft pulse pad with tape wow and a dark echo; Age raised for drift between voices.",
      { { o1Wave, wave::kPulse }, { pw, 42 }, { o2On, 1 }, { o2Wave, wave::kSaw }, { o2Fine, -9 }, { o2Level, 55 },
        { fType, filter::kMorph }, { cutoff, 1400 }, { envAmt, 15 }, { aA, 0.7f }, { aS, 85 }, { aR, 1.8f },
        { age, 60 } },
      { { kDelaySlot, "tapeDelay", 25, { { "Time", 420 }, { "Feedback", 35 }, { "Wow", 55 }, { "High Cut", 3500 } } },
        { kReverbSlot, "plateReverb", 30, { { "Decay", 65 } } } },
      {} },

    { "aurora", "Aurora", kEngine, "Pad", { "bright", "evolving", "wide" }, { "ambient" },
      "A shimmering pad for the macros: Macro 1 opens the filter, Macro 2 brings in the plate.",
      { { o2On, 1 }, { o2Range, range::k4 }, { o2Fine, 7 }, { o3On, 1 }, { o3Wave, wave::kSine }, { o3Range, range::k2 },
        { o3Level, 25 }, { cutoff, 1500 }, { reso, 25 }, { envAmt, 25 }, { fA, 2.0f }, { fS, 50 },
        { aA, 1.2f }, { aS, 90 }, { aR, 3.0f } },
      { { kChorusSlot, "bbdChorus", 50, { { "Mode", chorus::kEnsemble } } },
        { kReverbSlot, "plateReverb", 25, { { "Decay", 85 }, { "Size", 90 }, { "Modulation", 60 } } } },
      { { ModSource::Macro1, cutoff, 40, ModSource::None, 80.0f },
        { ModSource::Macro2, "fx.slot3.mix", 50, ModSource::None, 80.0f } } },

    { "drift_choir", "Drift Choir", kEngine, "Pad", { "airy", "evolving" }, { "ambient", "film" },
      "A vocal-ish pad: each note gets its own small detune, and the LFO sweeps the pulse width.",
      { { o1Wave, wave::kPulse }, { pw, 25 }, { o2On, 1 }, { o2Wave, wave::kPulse }, { o2Fine, 0 },
        { fType, filter::kMorph }, { cutoff, 1800 }, { reso, 35 }, { envAmt, 10 }, { hpf, 180 },
        { aA, 0.8f }, { aS, 90 }, { aR, 2.2f }, { lRate, 0.25f }, { lWave, lfo::kSine } },
      { { kChorusSlot, "bbdChorus", 55, { { "Mode", chorus::kBoth } } },
        { kReverbSlot, "plateReverb", 40, { { "Decay", 80 } } } },
      { { ModSource::NoteRandom, o2Fine, 8 }, { ModSource::Lfo1, pw, 35 }, { ModSource::NoteRandom, cutoff, 6 } } },

    { "breathing_pad", "Breathing Pad", kEngine, "Pad", { "evolving", "dark" }, { "ambient", "techno" },
      "A slow LFO opens and closes the resonant filter, so the pad breathes in and out.",
      { { o2On, 1 }, { o2Fine, 10 }, { cutoff, 650 }, { reso, 45 }, { envAmt, 0 }, { lRate, 0.12f },
        { lWave, lfo::kTriangle }, { lAmt, 35 }, { aA, 0.8f }, { aS, 90 }, { aR, 2.0f } },
      { { kChorusSlot, "bbdChorus", 40, { { "Mode", chorus::kTwo } } },
        { kDelaySlot, "tapeDelay", 18, { { "Time", 600 }, { "Feedback", 30 } } },
        { kReverbSlot, "plateReverb", 35, { { "Decay", 75 } } } },
      {} },

    // ------------------------------------------------------------------- leads
    { "singing_lead", "Singing Lead", kEngine, "Lead", { "expressive", "warm" }, { "film", "synthwave" },
      "A mono lead with glide; the mod wheel brings in vibrato and pressure opens the filter.",
      { { mode, voice::kLegato }, { glide, 0.09f }, { o2On, 1 }, { o2Fine, 5 }, { cutoff, 1500 }, { reso, 25 },
        { envAmt, 35 }, { pressure, 80 }, { fA, 0.08f }, { fS, 55 }, { aA, 0.02f }, { aS, 90 }, { aR, 0.4f },
        { lRate, 5.5f }, { lVib, 0.5f } },
      { { kDelaySlot, "tapeDelay", 22, { { "Time", 380 }, { "Feedback", 30 } } },
        { kReverbSlot, "plateReverb", 22, { { "Decay", 55 } } } },
      {} },

    { "mono_saw_lead", "Mono Saw Lead", kEngine, "Lead", { "bright", "aggressive" }, { "electronic", "rock" },
      "Three saws stacked an octave apart, driven into the ladder.",
      { { mode, voice::kMono }, { o2On, 1 }, { o2Range, range::k16 }, { o2Fine, -4 }, { o3On, 1 },
        { o3Wave, wave::kSaw }, { o3Range, range::k4 }, { o3Level, 40 }, { cutoff, 2400 }, { reso, 30 },
        { drive, 65 }, { envAmt, 40 }, { fD, 0.4f }, { fS, 40 }, { aS, 100 }, { aR, 0.15f } },
      { { kDelaySlot, "tapeDelay", 20, { { "Sync", 3 }, { "Feedback", 28 } } } },
      {} },

    { "pressure_lead", "Pressure Lead", kEngine, "Lead", { "expressive", "soft" }, { "ambient", "jazz" },
      "Made for MPE and aftertouch: pressure opens the filter and, through a second slot, adds vibrato depth.",
      { { o1Wave, wave::kPulse }, { pw, 35 }, { fType, filter::kSnarl }, { cutoff, 900 }, { reso, 30 },
        { envAmt, 15 }, { pressure, 100 }, { aA, 0.05f }, { aS, 90 }, { aR, 0.5f }, { lRate, 5.0f }, { lVib, 0 } },
      { { kReverbSlot, "plateReverb", 25, { { "Decay", 60 } } } },
      { { ModSource::Pressure, lVib, 25 }, { ModSource::Slide, cutoff, 15 } } },

    { "glide_lead", "Glide Lead", kEngine, "Lead", { "smooth", "bright" }, { "synthwave", "pop" },
      "Long portamento between every note, a square wave and a touch of echo.",
      { { mode, voice::kMono }, { glide, 0.35f }, { o1Wave, wave::kPulse }, { pw, 50 }, { o2On, 1 },
        { o2Range, range::k4 }, { o2Level, 30 }, { cutoff, 2800 }, { reso, 20 }, { envAmt, 20 },
        { aS, 95 }, { aR, 0.3f } },
      { { kDelaySlot, "tapeDelay", 28, { { "Time", 300 }, { "Feedback", 40 }, { "Spread", 70 } } },
        { kReverbSlot, "plateReverb", 18, { { "Decay", 50 } } } },
      {} },

    // -------------------------------------------------------------------- bass
    { "round_bass", "Round Bass", kEngine, "Bass", { "warm", "deep" }, { "funk", "house" },
      "A round mono bass: saw and sub-octave sine, the ladder plucked by its envelope.",
      { { mode, voice::kMono }, { o1Range, range::k16 }, { o3On, 1 }, { o3Wave, wave::kSine }, { o3Range, range::k32 },
        { o3Level, 70 }, { cutoff, 350 }, { reso, 25 }, { envAmt, 50 }, { keyTrack, 70 }, { fD, 0.35f },
        { fS, 20 }, { aD, 0.8f }, { aS, 80 }, { aR, 0.12f } },
      {},
      {} },

    { "snarl_bass", "Snarl Bass", kEngine, "Bass", { "aggressive", "gritty" }, { "electronic", "techno" },
      "The 12 dB filter driven hard, with velocity on the cutoff: harder notes bite.",
      { { mode, voice::kMono }, { o1Range, range::k16 }, { o2On, 1 }, { o2Range, range::k16 }, { o2Wave, wave::kPulse },
        { o2Fine, -5 }, { fType, filter::kSnarl }, { cutoff, 500 }, { reso, 55 }, { drive, 70 }, { envAmt, 55 },
        { fD, 0.25f }, { fS, 10 }, { aS, 90 }, { aR, 0.1f }, { vel, 60 } },
      {},
      { { ModSource::Velocity, cutoff, 20 } } },

    { "sub_pulse", "Sub Pulse", kEngine, "Bass", { "deep", "dark" }, { "hiphop", "house" },
      "A narrow pulse an octave down over a pure sub, closed down to a low thud.",
      { { mode, voice::kMono }, { o1Wave, wave::kPulse }, { o1Range, range::k16 }, { pw, 20 }, { o1Level, 60 },
        { o3On, 1 }, { o3Wave, wave::kSine }, { o3Range, range::k32 }, { o3Level, 80 }, { cutoff, 260 },
        { reso, 10 }, { envAmt, 30 }, { fD, 0.3f }, { fS, 15 }, { aS, 100 }, { aR, 0.08f } },
      {},
      {} },

    // -------------------------------------------------------------------- keys
    { "soft_keys", "Soft Keys", kEngine, "Keys", { "soft", "warm" }, { "pop", "lofi" },
      "A gentle polyphonic keyboard sound: triangle-ish pulse, quick decay, light chorus.",
      { { o1Wave, wave::kPulse }, { pw, 45 }, { o3On, 1 }, { o3Wave, wave::kSine }, { o3Range, range::k8 },
        { o3Level, 50 }, { fType, filter::kMorph }, { cutoff, 1800 }, { envAmt, 35 }, { fD, 0.8f }, { fS, 25 },
        { aD, 2.5f }, { aS, 30 }, { aR, 0.6f }, { vel, 70 } },
      { { kChorusSlot, "bbdChorus", 40, { { "Mode", chorus::kOne } } },
        { kReverbSlot, "plateReverb", 20, { { "Decay", 50 } } } },
      { { ModSource::Velocity, cutoff, 15 } } },

    { "bell_keys", "Bell Keys", kEngine, "Keys", { "bright", "clean" }, { "ambient", "pop" },
      "Sines two and four octaves up over the fundamental, with a long decay: bell-like keys.",
      { { o1Wave, wave::kSine }, { o2On, 1 }, { o2Wave, wave::kSine }, { o2Range, range::k2 }, { o2Level, 45 },
        { o2Fine, 3 }, { o3On, 1 }, { o3Wave, wave::kSine }, { o3Range, range::k1 }, { o3Level, 20 },
        { cutoff, 12000 }, { envAmt, 0 }, { aD, 3.0f }, { aS, 0 }, { aR, 1.5f }, { vel, 60 } },
      { { kReverbSlot, "plateReverb", 30, { { "Decay", 70 } } } },
      {} },

    { "tine_keys", "Tine Keys", kEngine, "Keys", { "warm", "clean" }, { "jazz", "soul" },
      "An electric-piano-like tone: a short bright attack over a sine body, and a slow chorus.",
      { { o1Wave, wave::kSine }, { o2On, 1 }, { o2Wave, wave::kPulse }, { o2Range, range::k2 }, { o2Level, 25 },
        { pw, 15 }, { fType, filter::kMorph }, { cutoff, 1200 }, { envAmt, 55 }, { fD, 0.18f }, { fS, 0 },
        { aD, 2.2f }, { aS, 20 }, { aR, 0.5f }, { vel, 75 } },
      { { kChorusSlot, "bbdChorus", 45, { { "Mode", chorus::kTwo }, { "Rate", 0.6f } } } },
      { { ModSource::Velocity, cutoff, 20 } } },

    // ------------------------------------------------------------------- plucks
    { "glass_pluck", "Glass Pluck", kEngine, "Pluck", { "bright", "short" }, { "pop", "electronic" },
      "A resonant pluck: the filter snaps shut in a fifth of a second.",
      { { o2On, 1 }, { o2Range, range::k4 }, { o2Fine, 6 }, { o2Level, 50 }, { cutoff, 400 }, { reso, 40 },
        { envAmt, 75 }, { fD, 0.2f }, { fS, 0 }, { fR, 0.2f }, { aD, 0.6f }, { aS, 0 }, { aR, 0.3f } },
      { { kReverbSlot, "plateReverb", 25, { { "Decay", 55 } } } },
      {} },

    { "echo_pluck", "Echo Pluck", kEngine, "Pluck", { "rhythmic", "wide" }, { "electronic", "dub" },
      "A short pluck into a tempo-synced, dotted-eighth tape echo that spreads across the field.",
      { { o1Wave, wave::kPulse }, { pw, 30 }, { cutoff, 600 }, { reso, 30 }, { envAmt, 65 }, { fD, 0.15f },
        { fS, 0 }, { aD, 0.3f }, { aS, 0 }, { aR, 0.2f } },
      { { kDelaySlot, "tapeDelay", 40, { { "Sync", 4 }, { "Feedback", 55 }, { "Spread", 80 }, { "High Cut", 4000 } } },
        { kReverbSlot, "plateReverb", 20, { { "Decay", 60 } } } },
      {} },

    // ------------------------------------------------------------------ effects
    { "noise_wind", "Noise Wind", kEngine, "Effect", { "airy", "evolving" }, { "ambient", "film" },
      "Filtered noise for wind and surf: the LFO sweeps a resonant filter, and key position sets its centre.",
      { { o1On, 0 }, { noise, 80 }, { fType, filter::kMorph }, { cutoff, 900 }, { reso, 60 }, { envAmt, 0 },
        { keyTrack, 100 }, { lRate, 0.08f }, { lWave, lfo::kSine }, { lAmt, 40 }, { aA, 1.5f }, { aS, 100 },
        { aR, 3.0f } },
      { { kReverbSlot, "plateReverb", 45, { { "Decay", 85 }, { "Size", 90 } } } },
      { { ModSource::ModWheel, reso, 30 } } },

    }}};
    // clang-format on
    return all;
}

} // namespace relic::factory
