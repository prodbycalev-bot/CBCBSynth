#pragma once

#include "theme/Layout.h"

/** Where Matrix VC's view puts things, on the 1200 x 760 canvas (ADR-034). Not in the reference
    image, which shows one engine: the view takes the regions that engine's oscillators, LFO,
    filter, envelopes and filter display hold, in the same plates and knob sizes, and puts the pin
    matrix on the engine page over the centre frame. */
namespace relic::gui::layout::matrixvc
{

// ----------------------------------------------------------------------- left: oscillators, sources

namespace sources
{
inline constexpr Box kPanel = corners(22, 77, 303, 485); ///< the osc and LFO panels' regions
inline constexpr int kTitleY = 98;
inline constexpr int kOscRowY[] = { 156, 236, 316 };      ///< knob centres, osc 1 to 3
inline constexpr int kOscNameX = 46;                      ///< "OSC 1" at the left of its row
inline constexpr int kOscKnobX[] = { 92, 140, 188, 236 }; ///< pitch, shape, two wave levels
inline constexpr int kKeyX = 280;                         ///< the key-track LED
inline constexpr int kSourcesY = 420;                     ///< instability, noise, ring, unison
inline constexpr int kSourcesX[] = { 52, 98, 144, 190 };  ///< instability, noise, colour, ring
inline constexpr int kUnisonX[] = { 236, 282 };           ///< unison voices, detune
inline constexpr int kCaptionOffset = -28;
inline constexpr int kGroupOffset = -52;
inline constexpr int kGroupRuleOffset = -43;
inline constexpr int kGroupMargin = 18;
inline constexpr int kKnobRadius = 14;
inline constexpr int kLedOffset = 3; ///< an LED sits this far below the knob centre
} // namespace sources

// ----------------------------------------------------------------------- right: filter, envelope

namespace shaper
{
inline constexpr Box kPanel = corners(897, 77, 1177, 370); ///< the filter and envelope regions
inline constexpr int kTitleY = 98;
inline constexpr int kFilterY = 150;
inline constexpr int kFilterX[] = { 932, 986, 1040, 1094, 1148 }; ///< cutoff, res, drive, level, key
inline constexpr int kEnvelopeHeadingY = 196;
inline constexpr int kEnvelopeRuleY = 205;
inline constexpr int kEnvelopeY[] = { 250, 326 };
inline constexpr int kTimeX[] = { 932, 986, 1040, 1094 }; ///< attack, on, decay, off
inline constexpr int kLevelX[] = { 1040, 1094, 1148 };    ///< signal, trapezoid, velocity
inline constexpr Box kMode = corners(906, 316, 990, 336); ///< Single / Repeat / Gated
inline constexpr int kModeCaptionY = 298;
inline constexpr int kCaptionOffset = -28;
inline constexpr int kKnobRadius = 14;
} // namespace shaper

// ---------------------------------------------------------------- centre: the joystick display

namespace stick
{
inline constexpr Box kPanel = centre::kFilterPanel;
inline constexpr Box kTitle =
    corners(centre::kFilterTitle.x, centre::kFilterTitle.y - 8, 743, centre::kFilterTitle.y + 8);
inline constexpr Box kPad = centre::kFilterGraph;
inline constexpr Pt kX = centre::kFilterCutoff;
inline constexpr Pt kY = centre::kFilterDrive;
inline constexpr int kKnobRadius = centre::kFilterKnobRadius;
inline constexpr int kCaptionOffset = -20;
inline constexpr float kDotRadius = 5.0f;   ///< the stick's dot
inline constexpr float kGlowRadius = 10.0f; ///< the glow around it
} // namespace stick

// ------------------------------------------------------------------- engine page: the pin matrix

namespace pinpage
{
inline constexpr Box kBox = centre::kFrame;
inline constexpr Box kTitle = corners(334, 92, 494, 110);
inline constexpr Box kReadout = corners(470, 92, 810, 110); ///< the hovered pin, right-aligned
inline constexpr Box kClose = page::kClose;
/** 16 x 16 cells of 22 px, with the row names to the left and the column names above. */
inline constexpr Box kGrid = corners(369, 114, 831, 556);
inline constexpr int kRowLabelWidth = 110;
inline constexpr int kColumnLabelHeight = 90;
} // namespace pinpage

} // namespace relic::gui::layout::matrixvc
