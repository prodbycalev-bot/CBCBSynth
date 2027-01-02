#pragma once

// Design tokens: every colour, type size, stroke, radius and rate the GUI uses.
//
// Components never hold a literal colour or size (CLAUDE.md, "Magic numbers"). Colours come from
// the CBCB dark palette in docs/design/gui_handoff/GUI_HANDOFF.md, "Color palette"; the sizes were
// measured from reference/gui_dark_cbcb_1200x760.png at 1:2 (the image is the 1200 x 760 base at
// 2x). Geometry, meaning where things sit, lives in Layout.h rather than here.

#include <juce_graphics/juce_graphics.h>

#include <cstdint>

namespace relic::gui::tokens
{

// ------------------------------------------------------------------------------------------ colour

/** Palette roles. ARGB, opaque. Names are the handoff's token names. */
namespace colour
{
inline constexpr std::uint32_t kBgOuter = 0xff010000;    ///< window background, outer frame
inline constexpr std::uint32_t kBgHeader = 0xff090606;   ///< header bar
inline constexpr std::uint32_t kPanel = 0xff100f0f;      ///< section panels
inline constexpr std::uint32_t kPanelDeep = 0xff0a0607;  ///< mod matrix area, inset wells
inline constexpr std::uint32_t kScreen = 0xff2a1518;     ///< display screens
inline constexpr std::uint32_t kKnobBody = 0xff3c3a3b;   ///< gunmetal knob body
inline constexpr std::uint32_t kText = 0xffd6d5d5;       ///< titles and labels
inline constexpr std::uint32_t kAccent = 0xffe58b99;     ///< pointers, arcs, LEDs, waveforms, cables
inline constexpr std::uint32_t kAccentMid = 0xff97515c;  ///< inactive / secondary pink, tracks
inline constexpr std::uint32_t kAccentDeep = 0xff3d2226; ///< glow falloff, pressed, LED off
inline constexpr std::uint32_t kLogoPink = 0xffffa4b4;   ///< highlights near the logo

// Derived roles. Each is the palette colour above at a stated brightness or alpha, named so that
// a component says what it is drawing rather than which shade it picked.
inline constexpr std::uint32_t kTextDim = 0xff8f8b8c;        ///< scale numbers, units, secondary text
inline constexpr std::uint32_t kTextOnAccent = 0xff1a0d0f;   ///< text on an accent-filled button
inline constexpr std::uint32_t kBevelLight = 0x1affffff;     ///< top edge highlight of a plate
inline constexpr std::uint32_t kBevelDark = 0x99000000;      ///< bottom edge shadow of a plate
inline constexpr std::uint32_t kPlateBorder = 0xff2a2627;    ///< outline of panels and wells
inline constexpr std::uint32_t kControlFill = 0xff1a1718;    ///< dropdowns, buttons, label plates
inline constexpr std::uint32_t kControlFillTop = 0xff262223; ///< top of a control's fill gradient
inline constexpr std::uint32_t kScrew = 0xff4a4647;          ///< panel corner screws
inline constexpr std::uint32_t kKnobTop = 0xff5f5b5c;        ///< lit top of the knob body gradient
inline constexpr std::uint32_t kKnobBottom = 0xff1c1a1b;     ///< shaded bottom of the knob body
inline constexpr std::uint32_t kPointer = 0xfff6d3da;        ///< knob pointer core (accent, lifted)
inline constexpr std::uint32_t kGridLine = 0x33e58b99;       ///< screen graticule: accent at 20 %
inline constexpr std::uint32_t kRailHighlight = 0xffc98793;  ///< chrome rails at the window edges
} // namespace colour

[[nodiscard]] inline juce::Colour c(std::uint32_t argb) noexcept
{
    return juce::Colour{ argb };
}

// ------------------------------------------------------------------------------------------- alpha

namespace alpha
{
/** Glow under waveforms, filter curve and cables: "a wide blurred accent stroke at about 30 %
    alpha" (handoff, "Color palette"). */
inline constexpr float kGlow = 0.30f;

/** A control with no parameter behind it yet is drawn at this opacity and does not respond. It
    must look unavailable rather than broken, and must not pass for a working control
    (CLAUDE.md, "Never leave a function that returns a plausible value while doing nothing"). */
inline constexpr float kUnbound = 0.42f;

/** A mod slot that is bypassed, or routed to nothing that works: present but not acting. */
inline constexpr float kInactiveSlot = 0.45f;

inline constexpr float kDisabledText = 0.45f;
inline constexpr float kTrackDim = 0.55f;
} // namespace alpha

// ------------------------------------------------------------------------------------------ stroke

namespace stroke
{
inline constexpr float kCrisp = 1.5f;    ///< the crisp line over a glow (handoff)
inline constexpr float kGlowWide = 7.0f; ///< widest of the stacked glow strokes
inline constexpr float kHairline = 1.0f;
inline constexpr float kKnobArc = 2.6f; ///< value arc around a knob
inline constexpr float kKnobPointer = 1.8f;
inline constexpr float kFocusRing = 1.5f;
inline constexpr float kCable = 2.0f;
inline constexpr float kModRing = 1.6f; ///< a knob's modulation ring
} // namespace stroke

// ------------------------------------------------------------------------------------------ radius

namespace radius
{
inline constexpr float kPanel = 5.0f;
inline constexpr float kFrame = 10.0f;  ///< the glowing frame around the centre displays
inline constexpr float kControl = 3.5f; ///< dropdowns and buttons
inline constexpr float kLed = 2.0f;
inline constexpr float kScreen = 3.0f;
inline constexpr float kNode = 9.0f; ///< mod-graph node pills
inline constexpr float kScrew = 2.6f;
} // namespace radius

// -------------------------------------------------------------------------------------------- type

/** Text heights in logical pixels at 100 % scale, measured from the reference. */
namespace type
{
inline constexpr float kPanelTitle = 16.0f;   ///< OSCILLATORS, FILTER, ...
inline constexpr float kDisplayTitle = 12.5f; ///< WAVEFORM, FILTER (display), MODULATION MATRIX
inline constexpr float kHeaderLabel = 12.0f;  ///< MODEL, PRESET
inline constexpr float kHeaderValue = 13.5f;  ///< text inside the header dropdowns
inline constexpr float kCaption = 9.5f;       ///< knob captions: RANGE, FINE, ...
inline constexpr float kScale = 7.5f;         ///< knob min/max numbers
inline constexpr float kControl = 10.0f;      ///< dropdowns, buttons and node labels in panels
inline constexpr float kSmall = 8.0f;         ///< tabs, chips, segmented buttons
inline constexpr float kReadout = 9.5f;       ///< mono value readouts
inline constexpr float kLogoCaption = 6.0f;   ///< VINTAGE SYNTHESIZER SUITE
inline constexpr float kPopup = 10.5f;        ///< value tooltip while dragging

/** Letter spacing, as JUCE's kerning factor (a fraction of the height). */
inline constexpr float kTitleTracking = 0.06f;
inline constexpr float kLogoCaptionTracking = 0.32f;
inline constexpr float kCaptionTracking = 0.03f;

/** Text in a fixed-size control that would not fit is shrunk, down to this fraction of its height
    and no further, keeping this much clear space at each side. LADDER 24 is the case in point. */
inline constexpr float kMinFitScale = 0.75f;
inline constexpr float kFitInset = 3.0f;
} // namespace type

// ------------------------------------------------------------------------------------------- knobs

namespace modmatrix
{
/** Pixels of horizontal drag that move a slot's amount across its whole -100..+100 % range, and
    the same with shift held. Wider than the bar on purpose: the bar is 64 px. */
inline constexpr float kAmountDragPixels = 200.0f;
inline constexpr float kFineAmountDragPixels = 2000.0f;
inline constexpr float kScrollbarWidth = 2.0f;
} // namespace modmatrix

namespace knob
{
/** Value sweep: 7:30 to 4:30 on a clock face, the convention of every hardware pot. */
inline constexpr float kStartAngle = -2.356194f; // -135 degrees, radians, 0 = 12 o'clock
inline constexpr float kEndAngle = 2.356194f;    // +135 degrees

inline constexpr float kBodyFraction = 0.74f; ///< body radius as a fraction of the arc radius
inline constexpr float kTickGap = 3.5f;       ///< from the arc to the scale ticks
inline constexpr float kTickRadius = 0.9f;
inline constexpr int kTickCount = 11;
inline constexpr int kKnurlCount = 28; ///< grip ridges around the body's rim

/** Pixels of vertical drag for a full sweep, and the same with shift held for fine control. */
inline constexpr float kDragPixels = 180.0f;
inline constexpr float kFineDragPixels = 1800.0f;

/** The modulation ring sits this far outside the value arc, dotted so that it reads as
    modulation by its pattern as well as its colour (brief §8.3: never by hue alone). */
inline constexpr float kModRingGap = 1.8f;
inline constexpr float kModRingDash = 2.0f;

/** Fraction of the range one wheel notch or arrow key moves a continuous control. */
inline constexpr float kWheelStep = 0.02f;
} // namespace knob

// ------------------------------------------------------------------------------------- pin matrix

/** The pin matrix grid (components/PinMatrixGrid.h), the patch panel of modular engines. */
namespace pins
{
inline constexpr float kPinFraction = 0.36f;    ///< a full pin's radius as a fraction of the cell
inline constexpr float kMinPinFraction = 0.16f; ///< the smallest pin drawn, however low its level
inline constexpr float kNegativeRing = 1.6f;    ///< a negative pin is a ring of this width, not a disc
inline constexpr float kCrossAlpha = 0.10f;     ///< the hovered row and column's highlight
inline constexpr float kMajorEvery = 4.0f;      ///< a stronger rule every this many cells
inline constexpr float kNewPinLevel = 1.0f;     ///< a click on an empty cell places a full pin
inline constexpr float kAlphaFloor = 0.45f;     ///< the faintest pin; brightness rises to 1 with level
inline constexpr float kHalo = 1.5f;            ///< the dark rim around a pin, so it reads on a rule
inline constexpr float kLabelGap = 0.3f;        ///< space between the names and the grid, in cells
inline constexpr float kDragThreshold = 2.0f;   ///< pixels a press moves before it is a drag, not a click

/** Pixels of vertical drag from -100 % to +100 %, and with shift held. */
inline constexpr float kDragPixels = 200.0f;
inline constexpr float kFineDragPixels = 2000.0f;

/** One wheel notch or Page Up / Page Down: 5 % of the level. */
inline constexpr float kStep = 0.05f;
} // namespace pins

// ----------------------------------------------------------------------------------- step pattern

/** The step sequencer's pattern editor (components/StepPatternEditor.h). */
namespace steps
{
inline constexpr int kNumberHeight = 16;    ///< the step numbers above the lanes
inline constexpr int kGateLaneHeight = 24;  ///< a gate lane: one switch per step
inline constexpr int kLaneGap = 8;          ///< between lanes
inline constexpr float kBarGap = 3.0f;      ///< between neighbouring steps' bars
inline constexpr int kMajorEvery = 4;       ///< a stronger rule every this many steps, as on a bar of 16ths
inline constexpr float kBarAlpha = 0.85f;   ///< a bar's fill
inline constexpr float kBeyondAlpha = 0.3f; ///< steps past the sequence's length are drawn this faint
inline constexpr float kHoverAlpha = 0.10f; ///< the hovered step's column highlight
inline constexpr float kGuideAlpha = 0.5f;  ///< a lane's guide lines (octaves), against its zero line
inline constexpr float kGateInset = 4.0f;   ///< a gate switch's inset within its cell
inline constexpr float kStep = 0.05f;       ///< one wheel notch or Page Up / Page Down on a bar
inline constexpr float kLabelGap = 8.0f;    ///< between a lane's name and the lane
} // namespace steps

// ------------------------------------------------------------------------------------------ motion

namespace motion
{
/** Displays (scope, analyser) refresh at 60 Hz; parameter polling and meters at 30 Hz
    (docs/ARCHITECTURE.md §11, handoff "Architecture notes"). */
inline constexpr int kDisplayHz = 60;
inline constexpr int kPollDivider = 2; ///< poll controls every second display tick: 30 Hz
} // namespace motion

} // namespace relic::gui::tokens
