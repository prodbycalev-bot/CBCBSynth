# Relic: Vintage Synth Emulation Suite, GUI handoff

**Project decisions win.** Where this document conflicts with the project's existing docs (canvas size, parameter IDs, naming), follow the project. This handoff only supplies the visual design: colors, logo, panel arrangement and control styling.

Build the plugin's editor to match `reference/gui_dark_cbcb_1200x760.png`. That image is the approved design: dark mode with the CBCB brand pink. Match its layout, proportions and colors. Draw every control in code (JUCE `LookAndFeel` / vector paths) rather than slicing the mockup image. The mockup is a reference, not an asset to ship. The only bitmap to ship is the logo.

## Assets in this folder

| File | Use |
|---|---|
| `reference/gui_dark_cbcb_1200x760.png` | **Primary design reference**, at the project's 1200×760 shape (2400×1520, i.e. 2×). Labels already use the trademark-safe names from the Naming section. |
| `reference/gui_dark_cbcb_16x9.png` | The same design in its original 16:9 shape (2688×1504), for detail only. In the 1200×760 version the panels are squeezed about 11% horizontally, so where a knob or circle looks slightly oval, draw it round. |
| `assets/cbcb_logo_pink.png` | **Ship this.** The real CBCB logo, transparent PNG, trimmed (2156×977). Embed via BinaryData. |
| `reference/cbcb_logo_pink_full.png` | Original untrimmed logo file, for reference |

Don't redraw or approximate the logo. Draw `cbcb_logo_pink.png` as-is, scaled with high-quality resampling.

## Canvas and scaling

- Base editor size: **1200 × 760**, the project standard. Use the project's existing scaling and resize rules.
- The mockup is 16:9 (1344×752), so it's a little wider and shorter than the real canvas. Keep the same arrangement and proportions between panels: compress widths by about 11% and use the extra roughly 8 px of height for breathing room, rather than stretching anything.
- The primary reference image is already 1200×760 (at 2×), so measure from it directly. Coordinates in the Layout section below are in the original 16:9 space (1344×752). Convert them by multiplying x by 0.893 and y by 1.011, then snap to the project's grid.

## Color palette

| Token | Hex | Where |
|---|---|---|
| `bgOuter` | `#010000` | Window background and outer frame |
| `bgHeader` | `#090606` | Top header bar |
| `panel` | `#100F0F` | Section panels (Oscillators, LFO, Filter, etc.) |
| `panelDeep` | `#0A0607` | Mod matrix area and inset wells |
| `screen` | `#2A1518` | Display screens (waveform, filter curve), with a dark pink tint |
| `knobBody` | `#3C3A3B` | Knob bodies (gunmetal), with a subtle top-lit gradient |
| `text` | `#D6D5D5` | Section titles and labels |
| `accent` | `#E58B99` | Primary pink: knob pointers and value arcs, active buttons, LEDs, waveform line, mod cables |
| `accentMid` | `#97515C` | Inactive/secondary pink, meter tracks |
| `accentDeep` | `#3D2226` | Glow falloff, pressed states |
| `logoPink` | `#FFA4B4` | Matches the logo's candy pink, for highlights near the logo |

Glow: draw the waveform, filter curve and cables twice, with a wide blurred `accent` stroke at about 30% alpha under a crisp 1.5 px `accent` stroke.

## Layout (base coordinates, approximate; follow the reference image)

**Header (y 0–70)**
- Logo plate, top left (x 30–245): dark plate with four corner screws. CBCB logo centered at about 100 px wide and 46 px tall. Under it, the caption `VINTAGE SYNTHESIZER SUITE` in light grey, about 6 pt bold sans, with wide letter spacing.
- `MODEL` dropdown (synth engine selector) and `PRESET` browser with previous/next arrows.
- Icon buttons: favorite, save, copy, delete. Then an `A`/`B` compare toggle with a swap button, and a power/bypass button on the right in `accent`.

**Left column**
- **Oscillators:** three rows (OSC 1–3), each with an on/off LED button plus Range, Wave switch, Fine and Level knobs. Bottom row: three Osc Mix knobs, Noise, a Unison switch (OFF/2/4/8) and Detune.
- **LFO:** Wave switch, Rate, Amount, Sync and Retrig LED toggles, Phase.
- **Voice:** a Poly/Mono/Legato dropdown, Voices, Glide, a Legato LED and Analog (drift) knob.

**Center**
- **Waveform display:** live oscilloscope with SCOPE/FFT/PHASE tabs, Time and Amp selectors, and FREE/TRIG.
- **Filter display:** frequency response curve (20 Hz–20 kHz, +12 to -48 dB) with a model dropdown, plus Cutoff, Res, Drive and Key knobs.
- **Modulation matrix (node-based):** sources on the left (LFO 1, LFO 2, ENV Filter, ENV Amp, Velocity, Mod Wheel), operator nodes in the middle (Multiply, Add, Curve, S&H), and destinations on the right with amount readouts (Filter Cutoff, Osc 1 PWM, Osc 2 Pitch, Filter Res, Amp Level). Connections are glowing `accent` bezier cables. Toolbar buttons: add, list view, load, delete.

**Right column**
- **Filter:** Type selector (Ladder 24 / Snarl 12 / Morph 12 / OTA 24; see Naming) plus Cutoff, Resonance, Drive and Key Track.
- **Envelopes:** ENV 1 (Amp) and ENV 2 (Filter), each with Attack, Decay, Sustain and Release.
- **Mod matrix (list):** 4 rows of Source dropdown, Amount slider and Destination dropdown, with `+`, `−`, CLEAR, RANDOM and RESET buttons. This list and the node graph edit the same routing data.

**Bottom strip (Effects)**
- Chain indicator CH → DLY → REV, reorderable.
- **Chorus:** type dropdown, Rate, Depth, Mix, and a small display.
- **Delay:** type dropdown, Time with a Sync toggle, Feedback, Mix, HPF and LPF, and an L/R/FB readout.
- **Reverb:** type dropdown, Size, Decay, Damp, Mix, and a decay-curve display.
- Each effect has an on/off LED button in its title.

## Controls

- **Knobs:** gunmetal body, thin `accent` pointer, an `accent` value arc around the knob, and a tick scale with min/max labels as in the reference. Support drag (vertical), shift-drag for fine adjustment, double-click to reset, and show the value in a tooltip while dragging.
- **LED toggles:** small rounded square, `accent` with glow when on, `accentDeep` when off.
- **Switches** (Wave, Unison): vertical toggles like the reference.
- Every control attaches to the matching existing parameter, using the project's parameter ID rules exactly. Don't invent new IDs or a new naming scheme. If a control in the mockup has no parameter yet, list it for review rather than adding one silently.

## Architecture notes

- Keep the editor separate from the DSP: the GUI reads and writes parameters only, and the displays pull data from lock-free FIFOs fed by the audio thread. Don't lock or allocate on the audio thread.
- Repaint displays from a 30–60 Hz `Timer`, not from the audio thread.
- The MODEL dropdown switches the active synth engine. Design it so each vintage model is a pluggable engine sharing the same parameter layout.

## Naming: trademark-safe, but tells you what it's based on

If the project already has a naming list, it wins over this section.

**Rule:** a name describes the **era plus the circuit or character**. It never uses a manufacturer's name, a model name or number, or a sound-alike or near-spelling of one. Generic engineering terms are fine: ladder, state-variable, OTA, Sallen-Key, BBD, plate, poly, mono, paraphonic. The same rule applies to preset names, tooltips, the manual and marketing copy. The reference images already show these names; the original names appear only in the tables below, so you know what was replaced.

**Synth models (MODEL dropdown):** the format is `Relic <code> · <year> <architecture>`.

| Mockup placeholder | Use instead | What it tells the user |
|---|---|---|
| Minimoog Model D (1970) | **Relic L-70 · 1970 Ladder Mono** | 1970, three-oscillator mono synth, 24 dB transistor ladder filter |

For each new model, follow the same pattern: a letter for the defining circuit (L = ladder, S = state-variable, O = OTA, K = Sallen-Key, D = diode), then the two-digit year, then a plain description such as "1978 Poly OTA" or "1975 Duophonic SV". Don't copy an original's panel color scheme or layout one-for-one either; the CBCB dark/pink look is already your own.

**Filter types (Filter section and filter display):**

| Mockup placeholder | Use instead | Based on |
|---|---|---|
| Ladder | **Ladder 24** | 4-pole transistor ladder, low-pass |
| MS-20 | **Snarl 12** (dual Sallen-Key) | Aggressive 2-pole filter that screams at high resonance |
| SEM | **Morph 12** (state-variable) | 2-pole state-variable filter, sweeps continuously LP → notch → HP |
| OTA | **OTA 24** (cascade) | 4-pole OTA cascade, smooth late-'70s poly character |
| Ladder LP (Moog 24 dB) | **Ladder LP 24 dB** | Display dropdown label |

**Effects:** "BBD (Vintage)", "Analog (BBD)" and "Plate (Vintage)" are generic technical terms, so keep them.
