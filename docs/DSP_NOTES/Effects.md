# Effects — DSP notes

Internal engineering notes on the effect units: what each models, how, and what is approximated.
References to original hardware are for engineering clarity only and never appear in the product
(ADR-001). Measured behaviour, with the commands that reproduce it, is in
`docs/DSP_MEASUREMENTS.md` under "Effects".

## BBD chorus (`bbdChorus`)

**Inspired by:** the bucket-brigade choruses of late-1970s and early-1980s polysynths and string
machines: the two-mode chorus built into Roland's Juno series (modes I, II and both), the Solina
String Ensemble's three-phase ensemble, and the Yamaha CS-80's chorus.

**Topology modelled.** A bucket-brigade line (MN3009/MN3101 class) is a sampled analog delay: an
anti-aliasing lowpass before it, a reconstruction lowpass after it, a clock whose rate sets the
delay, and a compander around it to keep its hiss down. Each side here is a fractional delay line
read with 4-point Hermite interpolation between two 2-pole lowpasses at Tone (24 dB/oct in all).

| Mode | Lines per side | Sweep | From |
|---|---|---|---|
| I | 1 | triangle, centre 3.5 ms, ±1.85 ms | The classic two-mode chorus's mode I (published range about 1.66 to 5.35 ms) |
| II | 1 | sine, centre 3.5 ms, ±2.96 ms | Its mode II: the same line, 1.6 times deeper |
| I + II | 2 | both at once, the second 1.68 times faster | Both buttons pressed together |
| Ensemble | 3 | sines 120° apart, centre 5 ms, ±1.5 ms, plus a 6.5 Hz, 0.25 ms vibrato on each | The string ensemble's three-phase chorus and its fast second LFO |
| Dual | 2 | sines at 1 : 1.41, centres 4 and 6 ms | A dual-line chorus of the CS-80 kind |

Width moves the right side's sweep from in step with the left (mono) to half a cycle away (the
classic wide image: one side's delay rises as the other's falls). Input is the mono sum, as on the
hardware.

**Approximated.** The clock is not modelled as a clock: the line is ideal and band-limited by the
two filters, so there is no clock-frequency aliasing or clock whine as the delay sweeps. Noise is
white hiss scaled by a 5 ms / 80 ms envelope of the input, which is what the compander does to the
line's hiss (it rises and falls with the signal), without modelling the compander's own transient
pumping. The figures for Ensemble and Dual are chosen by ear for their topology, not taken from a
schematic.

**Listening checklist.**
- [ ] Mode I at default rate on a sustained pad: the gentle, slightly seasick widening, no audible
      pitch wobble on a single sustained note at Depth 50 %.
- [ ] Mode II: clearly deeper, still musical; I + II: the faster, denser shimmer.
- [ ] Ensemble on a sawtooth string patch: the thick, animated string-machine sound.
- [ ] Width 0 collapses to mono with no comb filtering beyond the chorus's own.
- [ ] Noise 100 % is audible as hiss that follows the playing and almost vanishes between notes.

## Tape delay (`tapeDelay`)

**Inspired by:** tape echo units such as the Roland Space Echo and the Echoplex: a loop of tape,
a record head, a playback head, and the record path fed back from playback.

**Topology modelled.** One playback head per side over a delay line. Each repeat passes through the
tape's bandwidth (a 12 dB/oct low cut and high cut), a head bump (a resonant boost of up to 4 dB at
90 Hz: the playback head's response where the recorded wavelength matches the head's gap and pole
pieces), and tape saturation (a tanh with drive 1 to 4, scaled back by the drive so small signals
pass at unity). The saturation sits inside the loop, so above 100 % feedback the repeats build until
the tanh holds them, the runaway self-oscillation these units are played for.

Wow (0.6 Hz, up to 2.5 ms) and flutter (7 Hz, up to 0.2 ms) sweep the read position, and the
right side's run 7 % faster so the two sides drift against each other. A change of Time glides
with a 150 ms time constant, so turning the knob bends the pitch of the repeats as a tape speed
change does, rather than jumping. Sync replaces Time with a note value at the host tempo; Spread
delays the right side by up to 30 ms more.

**Approximated.** One head, not the multi-head patterns of the hardware (TODO RELIC-038). Wow and
flutter are sines, not the irregular motion of a worn transport. No tape hiss, no dropouts, no
erase-head bias effects. The saturation is memoryless: no hysteresis.

**Listening checklist.**
- [ ] 375 ms, 40 %: clean, slightly dark repeats that soften as they go.
- [ ] Feedback past 100 %: the loop swells and holds, dirty but bounded, and dies back when lowered.
- [ ] Turning Time while repeats sound: the pitch swoops, no clicks.
- [ ] Wow and Flutter at 100 %: seasick but not broken; at 15 % / 10 %: just alive.

## Plate reverb (`plateReverb`)

**Inspired by:** the EMT 140 steel plate, by way of Jon Dattorro's published plate algorithm
("Effect Design, Part 1: Reverberator and Other Filters", JAES 45(9), 1997), which is the topology
and the delay lengths used here.

**Topology modelled.** Exactly the paper's figure 1: pre-delay, a one-pole bandwidth lowpass, four
input diffusers (allpasses 142, 107, 379 and 277 samples at the paper's 29761 Hz, gains 0.75 and
0.625), then a figure-of-eight tank of two halves, each a modulated allpass (672 / 908, gain −0.7,
16-sample excursion), a delay (4453 / 4217), a damping lowpass, the decay gain, a second allpass
(1800 / 2656, gain 0.5), a delay (3720 / 3163) and the decay gain again, each feeding the other.
The outputs are the paper's seven taps per side (table 2), scaled by 0.6.

Lengths scale with the sample rate and with Size (0.5 to 1.5 times the paper's plate), and Size
glides, read fractionally, so turning it bends the tail rather than clicking. Decay sets the tank
gain from 0.2 to 0.97. Width blends the outputs from mono to the taps' full stereo; Low Cut is a
12 dB/oct high-pass on the wet signal.

**Approximated.** A plate's own dispersion and its distinctive bright, metallic early density come
from the tank's structure here, not from a physical model of a vibrating plate. The modulation is
one sine LFO in quadrature across the two halves, as in the paper.

**Listening checklist.**
- [ ] Snare or a short pluck at Decay 55 %: dense from the start, no flutter echo, bright tail.
- [ ] Decay 100 %: a long, even wash with no ringing modes; Damping down: the tail darkens with time.
- [ ] Width 0 is mono and Width 100 % is wide with no phasey centre hole.
- [ ] Size moved during a tail: a smooth pitch bend, no clicks.

## Phaser (`phaser`)

**Inspired by:** the two best-known four-stage pedal phasers: the MXR Phase 90 (light-dependent
resistors, a fixed gentle feedback resistor in the later "script" version's circuit) and the
Electro-Harmonix Small Stone (OTA-controlled stages and a "colour" switch that adds strong feedback).
Larger stage counts nod to the six- to twelve-stage rack and organ phasers.

**Topology modelled.** 4, 6, 8 or 12 first-order allpass stages, all at the same frequency, swept
exponentially by a sine LFO around Centre; the cascade output is fed back through a soft limiter
(tanh) with one sample of delay, and the output is half input, half cascade, so the cascade's
-180-degree points become notches: N/2 notches for N stages. **Classic** sweeps ±1 octave at full
Depth and scales Feedback by half; **Deep** sweeps ±2 octaves with full Feedback. Width offsets the
right side's LFO phase by up to half a cycle.

**Approximated.** The stages are ideal and identical: real LDRs and OTAs are mismatched and
nonlinear, and an LDR's response to the LFO lags and is asymmetric (fast to darken, slow to clear).
The sweep is a sine in octaves; the pedals' sweep shape is closer to a skewed triangle. Both sweep
widths are design choices to be confirmed by listening.

**Listening checklist.**
- [ ] Classic, 4 stages, slow rate: the gentle swirl of the script-logo pedal, no ringing.
- [ ] Deep, 4 stages, Feedback 70 %: vocal, resonant peaks between the notches.
- [ ] 12 stages, fast rate: dense, rotary-like shimmer.
- [ ] Negative feedback: hollow, nasal colour instead of ring.

## Flanger (`flanger`)

**Inspired by:** tape flanging (two machines, a hand on one reel's flange) and the BBD flangers
that imitate it.

**Topology modelled.** The input mixed half and half with a copy through a swept delay (triangle,
linear in time) of up to Manual, the delayed copy fed back through a soft limiter. Normal mode sweeps
the delay from Manual down by up to 90 %. **Through zero** delays the dry path by Manual too and
sweeps the wet path from 0 to twice Manual, so the two delays cross and the comb's notches sweep to
infinity and cancel, the hallmark of tape flanging; at Depth 0 the two paths are then equal and the
output is the input delayed by Manual.

**Approximated.** No BBD noise or clock filtering; the delay is clean. The triangle is exact; a
hand on a flange is not. Through-zero adds Manual of latency to the whole effect, which the slot's
dry path does not compensate: at a mix below 100 % the dry and wet paths then comb against each
other too.

**Listening checklist.**
- [ ] Normal, 2 ms, Feedback 50 %: jet sweep.
- [ ] Through zero, slow: the swoosh that cancels at the crossing.
- [ ] Negative feedback: hollower, metallic.

## Drive (`drive`)

**Inspired by:** five families of analogue overdrive: a single-ended triode stage, tape saturation,
a transistor stage running into its rails, a diode-pair clipper, and a Buchla-style wavefolder.

**Topology modelled.** Drive gain into one of the shared ADAA curves (`Saturator.h`, first order),
around an operating point: **Tube** is tanh at a built-in operating point of 0.3 (second harmonic
measured at −23 dB relative to the fundamental at 18 dB drive); **Tape** is tanh between a +6 dB
pre-emphasis shelf at 1 kHz and its exact inverse (same bilinear mapping, so they cancel in the
linear region); **Transistor** the hard rail; **Diode** the new exponential clip,
`sign(x)(1 − e^−|x|)`; **Fold** the triangle folder. Bias adds to the operating point (up to 0.5).
The curve's value at the operating point is subtracted and its slope there divided out, so the
small-signal gain is exactly Drive in every mode; a 10 Hz DC blocker follows, then a 12 dB/oct Tone
lowpass and Level (−24 to 0 dB). Drive, Bias and Level glide with a 20 ms time constant.

**Approximated.** The curves are shapes, not fitted circuit models: the tube has no grid current,
bias shift or output transformer; the tape no hysteresis; the diode a generic exponential knee.
Circuit-specific diode and triode curves are RELIC-017. No oversampling inside the unit: ADAA alone
(RELIC-044 records the folder's aliasing at high drive and pitch).

**Listening checklist.**
- [ ] Tube, 12 dB: warm, even, thickening rather than fuzz.
- [ ] Tape, 24 dB: the highs compress first; dull but full.
- [ ] Transistor, 36 dB: hard, buzzy square-ish.
- [ ] Diode: between tube and transistor.
- [ ] Fold, 24 dB on a sine: the West Coast "rubber" overtones as drive moves.

## Compressor (`compressor`)

**Inspired by:** the three classic compressor families: optical (Teletronix LA-2A), VCA (dbx 160,
the SSL bus compressor), FET (Urei 1176).

**Topology modelled.** A feed-forward compressor: a level detector, a static curve with a quadratic
soft knee, and a gain-reduction smoother in dB with Attack while reduction deepens and Release while
it recovers (Giannoulis, Massberg and Reiss, JAES 2012). Stereo linked. **Opto**: RMS (20 ms), 12 dB
knee, and a release stretched by up to 3 times by a one-second "memory" of how deep it has been
compressing, as a light cell recovers slowly after long exposure. **VCA**: RMS (10 ms), 6 dB knee.
**FET**: peak detection, 2 dB knee. The RMS detectors are scaled by √2 so a sine reads its peak level
in every character.

**Approximated.** No program-dependent attack, no FET or tube colouration, no transformer; the
opto's memory is a one-pole, not a cell's two-stage recovery. The peak detector settles a little
short of the static curve when Release is not much longer than Attack (−16.22 dBFS against −16.5 at
1 ms / 100 ms; a property of peak detection, measured). No external sidechain input (RELIC-043) and
the gain reduction is not yet a mod source (RELIC-039).

**Listening checklist.**
- [ ] Opto, slow: smooth levelling, a release that breathes after long phrases.
- [ ] VCA on a drum bus: punchy glue.
- [ ] FET, fast attack, 20:1: aggressive, upfront.

## BBD delay (`bbdDelay`)

**Inspired by:** bucket-brigade echo pedals built on a single long BBD (the Electro-Harmonix Memory
Man family, the Boss DM-2): dark, warm repeats whose bandwidth falls as the delay lengthens.

**Topology modelled.** One 8192-stage bucket brigade per side. The clock that sets the delay also
sets the band: a BBD samples at 2N / delay, so the anti-alias and reconstruction filters must sit
below that clock's Nyquist; here each is a 12 dB/oct Butterworth at 0.4 × the clock's Nyquist,
`0.4 × 8192 / (2 × delay)`, retuned per sample as the delay glides (2731 Hz at 600 ms, 5461 Hz at
300 ms, the 0.45 fs ceiling below about 170 ms). Both filters are inside the loop with the repeats'
own Low Cut and Tone, so each repeat is darker than the last. The loop saturates as tanh(1.5x)/1.5,
so Feedback above 100 % holds a bounded, compressed echo. Mod is a 0.5 Hz sine on the clock; Noise
is clock hiss scaled by a 30 ms envelope of the signal, as a compander lets through. Time and Sync
follow the tape delay's, with Time held at the chain's 600 ms reach. Its first five parameters
match the tape delay's, so the editor's DELAY panel drives either.

**Approximated.** The chain is a plain delay line, not sampled charge buckets: no clock leakage
whine, no charge-transfer loss beyond what the filters do, no compander pumping (only its hiss).

**Listening checklist.**
- [ ] 400 ms, 50 % feedback: each repeat audibly darker than the last.
- [ ] Sweep Time with a sustained note: pitch bends, the band closes as the time lengthens.
- [ ] Feedback past 100 %: self-oscillation that stays bounded and gritty.

## Spring reverb (`springReverb`)

**Inspired by:** the Accutronics Type 4 spring tank as used in guitar amps and studio units: the
"boing", the chirp ("drip") on transients, the crash when the tank is knocked.

**Topology modelled.** Three springs, each a delay of its transit time (33.7, 39.1, 45.3 ms at
Length 100 %) and a chain of 100 first-order allpasses with a shared negative coefficient, which
delays low frequencies more than high ones, so each echo arrives as a falling-then-rising chirp
(Parker, "Efficient dispersion generation structures for spring reverb emulation", EURASIP 2011,
simplified to one stretched-allpass chain). Drip sets the coefficient, −0.4 to −0.8: at 100 % the
lows trail the highs by 13.6 ms per trip, at 0 % by 0.7 ms. Each loop's gain gives the set Decay
from its total delay (transit plus the chain's delay at 1 kHz). Tone is a lowpass inside the loop;
Low Cut a highpass on the output. Shake: a rise of the parameter adds a 40 ms noise burst into the
springs, as knocking the tank does. The left output hears springs 1 and 3, the right springs 2 and
3, blended by Width. Length scales the transits and glides; Drip, Length, Decay and Tone sit where
the plate has Pre-Delay, Size, Decay and Damping, so the editor's REVERB panel drives either.

**Approximated.** Three springs with one dispersion law, not the measured, partly non-monotonic
dispersion of a real spring; no transducer resonances, no spring-to-spring coupling.

**Listening checklist.**
- [ ] Drip 100 % on a snare or a plucked note: the chirp, "boing", on every transient.
- [ ] Drip 0 %: a plain, metallic short reverb.
- [ ] Shake up and back: a crash that decays naturally.

## Hall (`hall`)

**Inspired by:** the algorithmic halls of the 1980s digital reverbs (the Lexicon 224 and 480L era):
a smooth, dense, slowly moving tail.

**Topology modelled.** An eight-line feedback delay network (Jot and Chaigne, AES 1991) mixed by a
scaled Hadamard matrix, which is orthogonal and so adds no energy. Each line's gain is
10^(−3L / (T60 fs)), so every mode decays at the set Decay; a one-pole lowpass per line shortens the
decay to Damping × Decay at 8 kHz. Jot's design matches the loss at Nyquist instead, which makes the
same setting brighter at higher sample rates (at 192 kHz the audible band would barely be damped);
anchoring it at 8 kHz gives −32.3 dB of tail treble at 48 kHz and −32.0 dB at 96 kHz for Damping 80 %.
Before the network: a pre-delay and four allpass diffusers per side. Mod sweeps four lines by up to
0.6 ms at 0.31-0.71 Hz. Size scales every line and glides. Decay runs 0.3 to 10 s: a sustained
full-scale tone builds up with the tail's length, and at 10 s the rack's hardest test input peaks at
3.76 (12 s: 4.17, 20 s: 4.82, against the rack's limit of 4); longer tails are the plate's.

**Approximated.** No early-reflection pattern, no random-modulated taps, a single damping pole per
line rather than a shelving pair, so the decay changes smoothly with frequency rather than in bands.

**Listening checklist.**
- [ ] Decay 2.5 s, Damping 40 %: a smooth, natural hall on a pad.
- [ ] Mod 0 against 100 %: a faint metallic ring at 0, gone at 100.
- [ ] Width 0: mono; 100: wide, the two sides clearly different.

## Vintage EQ (`vintageEq`)

**Inspired by:** the passive program equalisers of the 1950s (the Pultec EQP-1A) and the three-band
channel EQs of later consoles.

**Topology modelled.** **Program** mode: a low shelf boost at Low Freq (20/30/60/100 Hz) and a
first-order low attenuator half an octave above it, so boosting and attenuating together lifts the
bottom and dips the low mids, the trick the original is known for (both at 10 at 60 Hz: +2.2 dB at
20 Hz, −2.2 dB at 120 Hz); a high peak at High Freq (3-16 kHz) whose bandwidth Width sets; a high
shelf cut at Atten Freq (5/10/20 kHz). **Console** mode: shelves at 100 Hz and 10 kHz and a mid peak
with its own frequency and Q. RBJ biquads (Bristow-Johnson, "Audio EQ Cookbook"); the boosts are
ranges 0-10 in dB. Every stage is flat at 0. The output passes a gentle `1.9 tanh(x / 1.9)` stage,
like a make-up amplifier running out of headroom, then Output.

**Approximated.** The passive network's interaction between bands is not modelled (each band is an
independent biquad), nor the tube make-up stage's colour beyond its soft limit.

**Listening checklist.**
- [ ] Program, 60 Hz, Boost 6 and Atten 4 on a bass: fuller bottom, cleaner low mids.
- [ ] High Boost 8 at 10 kHz, Width wide: air without harshness.
- [ ] Console mid +9 dB at 1.5 kHz, Q 2: a focused, musical lift.

## Bit reducer (`bitReducer`)

**Inspired by:** the converters of the 12-bit drum samplers of the 1980s (the E-mu SP-1200 at
26.04 kHz) and of 8-bit computers and telephone-grade mu-law codecs.

**Topology modelled.** Sample-and-hold at Rate from a phase accumulator, so any rate is exact on
average (12000 value changes in a second at 12 kHz), then quantisation to Bits, mid-tread
(1 bit is -1, 0, +1; Bits is continuous, so it can be modulated smoothly). **Linear** steps evenly;
**Companded** quantises in mu-law (mu = 255, ITU-T G.711): finer steps when quiet, coarser when loud.
With Filter off, content above Rate / 2 folds back, the sound those machines are known for; with it
on, two Butterworth sections at 0.45 x Rate go before the hold and two after it, the anti-alias and
reconstruction filters of a well-behaved converter. Jitter moves each sampling instant by up to half
a period, without changing the average rate.

**Approximated.** No converter nonlinearity (DNL) beyond the quantiser, no dither, no sampler's
pitch-by-rate playback (the rate here is the converter's, not a transposition).

**Listening checklist.**
- [ ] 12 bits, 26 kHz, Filter off on drums: crunchy, a little gritty top.
- [ ] 8 bits Companded on a pad: quiet tails stay clean, loud peaks get grainy.
- [ ] Rate 4 kHz, Filter off on a lead: metallic folded tones; Filter on: dull and clean.

## Stereo imager (`stereoImager`)

**Inspired by:** mid/side width controls of mastering consoles and their bass-mono switch.

**Topology modelled.** Mid = (L + R) / 2 and Side = (L - R) / 2; Width scales Side from 0 (mono) to
175 %; Mid is never touched, so the mono sum is unchanged at every width. Bass Mono puts a 12 dB/oct
Butterworth highpass at Bass Freq on Side, so below it the image narrows to the centre. Balance cuts
one side linearly; Output is a trim, 0 to -12 dB. Width, Balance and Output glide over 20 ms.
Width stops at 175 % and Output only cuts because a full-scale, all-side signal is the worst case:
the rack's hardest test input peaks at 3.85 at 175 %, against 4.40 at 200 % (the highpass passes each
full-scale step whole and overshoots), above the rack's limit of 4.

**Approximated.** Nothing to approximate: this is a utility. No correlation meter yet.

**Listening checklist.**
- [ ] Width 0 on a stereo pad: collapses to the centre, nothing lost in mono.
- [ ] Width 150 % with Bass Mono at 150 Hz: wide top, solid centred bass.

## Rotary (`rotary`)

**Inspired by:** the two-rotor rotating-speaker cabinet (Leslie 122 and 147) recorded with two
microphones: horn for the highs, drum for the lows, each with its own speed and inertia.

**Topology modelled.** A fourth-order Linkwitz-Riley crossover at 800 Hz (two Butterworth sections per
band; the bands sum to an allpass). Each rotor, seen from a microphone at angle theta, has
delay = base - depth x cos theta and gain = 1 - am x (1 - cos theta) / 2, so it is loudest and
nearest when pointing at the microphone; the pitch moves by a share 2 pi f_rotor x depth of itself
(horn: 0.44 ms, about 15 cm of travel, giving +/- 1.85 % at the fast speed; drum: 0.2 ms). The horn
is the more directional (am 0.7, about 10 dB front to back; the drum 0.5, 6 dB). Speeds of a
two-speed cabinet: horn 0.83 and 6.7 Hz (50 and 400 rpm), drum 0.67 and 5.67 Hz (40 and 340 rpm);
Stop brakes both. Each rotor's speed follows its target as a one-pole: horn 0.6 s, drum 3 s at Ramp
50 %, from half to twice that over Ramp's range, so switching is heard as the rotors spinning up
and down at different rates. The microphones sit Width x 180 degrees apart. Drive is the amplifier:
a first-order ADAA tanh with 12 dB of headroom, so 0 dB is clean. Balance trades horn against drum.

**Approximated.** No cabinet resonance, no horn-mouth reflections or room, a single delay per rotor
and microphone rather than a radiation pattern; the amplifier is a tanh, not a tube stage.

**Listening checklist.**
- [ ] Slow, on an organ-like patch: gentle chorale wobble.
- [ ] Switch to Fast: the horn gets there in about a second, the drum several seconds later.
- [ ] Stop: both rotors coast to a standstill, the sound freezing at whatever angle they stop.
- [ ] Drive 18 dB: the growl of an overdriven cabinet amplifier.

## Ducker (`ducker`)

**Inspired by:** sidechain "pumping" from a compressor keyed by a kick drum, here keyed from MIDI
note-ons so a pad breathes with the notes played (ADR-029).

**Topology modelled.** On each note-on the duck envelope rises linearly from where it is to 1 over
Attack (at the slope that takes 0 to 1 in Attack), holds for Hold, and releases as a one-pole with
time constant Release; the gain is -Depth dB times the envelope, so the level moves in dB as a VCA's
does. A note during Hold or Release attacks from the present envelope, so repeated notes never step.
Triggers land on the note-on's sample at any host block size and through the rack's chunking.

**Approximated.** MIDI keying only: a sidechain audio input is RELIC-043, and the envelope is not yet
a modulation source (RELIC-039). No tempo-synced trigger without notes.

**Listening checklist.**
- [ ] Depth 18 dB, Release 200 ms, on a pad under played chords: rhythmic pumping on each chord.
- [ ] Attack 10 ms: a softer dip, no click at the note-on.

