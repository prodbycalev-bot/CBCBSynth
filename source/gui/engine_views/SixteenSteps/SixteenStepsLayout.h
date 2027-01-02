#pragma once

#include "theme/Layout.h"

/** Where Sixteen Steps' view puts things, on the 1200 x 760 canvas (ADR-034). Not in the reference
    image, which shows one engine: the view takes the same regions, plates and knob sizes as
    Matrix VC's (the oscillator column, the filter and envelope column, the filter display), puts a
    sequencer overview in the display's place, and gives the engine page two tabs: the pin matrix
    and the step pattern (ADR-035). */
namespace relic::gui::layout::sixteensteps
{

// ----------------------------------------------------------------------- left: oscillators, sources

namespace sources
{
inline constexpr Box kPanel = corners(22, 77, 303, 485); ///< the osc and LFO panels' regions
inline constexpr int kTitleY = 98;
inline constexpr int kOscRowY[] = { 156, 236, 316 };      ///< knob centres, osc 1 to 3
inline constexpr int kOscNameX = 46;                      ///< "OSC 1" at the left of its row
inline constexpr int kOscKnobX[] = { 92, 140, 188, 236 }; ///< pitch, two wave levels, width
inline constexpr int kLedX = 280;                         ///< the KEY (and osc 2's SYNC) LEDs
inline constexpr int kKeyOffset = -14;                    ///< KEY sits this far above the row's centre
inline constexpr int kSyncOffset = 24;                    ///< osc 2's SYNC this far below it
inline constexpr int kSourcesY = 420;                     ///< noise, ring, sample-and-hold
inline constexpr int kSourcesX[] = { 52, 98, 144 };       ///< noise, colour, ring
inline constexpr int kHoldX = 212;                        ///< the sample-and-hold's rate
inline constexpr int kHoldClockX = 262;                   ///< and its clock switch
inline constexpr int kLedOffset = 3;                      ///< an LED sits this far below the knob centre
inline constexpr int kCaptionOffset = -28;
inline constexpr int kGroupOffset = -52;
inline constexpr int kGroupRuleOffset = -43;
inline constexpr int kGroupMargin = 18;
inline constexpr int kKnobRadius = 14;
} // namespace sources

// ------------------------------------------------------------- right: filter, amplifier, envelopes

namespace shaper
{
inline constexpr Box kPanel = corners(897, 77, 1177, 370); ///< the filter and envelope regions
inline constexpr int kTitleY = 98;
inline constexpr int kFilterY = 150;
inline constexpr int kFilterX[] = { 932, 986, 1040, 1094, 1148 }; ///< cutoff, res, drive, level, key
inline constexpr int kHeadingY = 196;
inline constexpr int kRuleY = 205;
inline constexpr int kEnvelopeY[] = { 250, 326 };         ///< envelope 1, envelope 2
inline constexpr int kTimeX[] = { 932, 986, 1040, 1094 }; ///< attack, decay, sustain, release
inline constexpr int kAmpX = 1148;                        ///< gain beside envelope 1, velocity beside 2
inline constexpr int kEnvelopeNameX = 906;                ///< "ENV 1" turned up the left edge
inline constexpr int kCaptionOffset = -28;
inline constexpr int kGroupMargin = 18;
inline constexpr int kKnobRadius = 14;
} // namespace shaper

// ---------------------------------------------------------- centre: the sequencer, in the display's place

namespace sequencer
{
inline constexpr Box kPanel = centre::kFilterPanel;
inline constexpr Box kTitle =
    corners(centre::kFilterTitle.x, centre::kFilterTitle.y - 8, 743, centre::kFilterTitle.y + 8);
inline constexpr Box kScreen = centre::kFilterGraph; ///< the pattern overview
inline constexpr Pt kRate = centre::kFilterCutoff;
inline constexpr Pt kLength = centre::kFilterRes;
inline constexpr Pt kGate = centre::kFilterDrive;
inline constexpr Pt kSlew = centre::kFilterKey;
inline constexpr int kKnobRadius = centre::kFilterKnobRadius;
inline constexpr int kCaptionOffset = -20;
inline constexpr float kGateDot = 2.5f;        ///< an open gate's dot under its step, radius
inline constexpr float kGateRowHeight = 10.0f; ///< the overview's gate row
} // namespace sequencer

// ------------------------------------------------------------ engine page: pins and steps, as tabs

namespace enginepage
{
inline constexpr Box kBox = centre::kFrame;
inline constexpr Box kTitle = corners(334, 92, 494, 110);
inline constexpr Box kReadout = corners(500, 92, 694, 110); ///< the hovered pin or step, right-aligned
inline constexpr Box kPinsTab = corners(702, 92, 756, 110);
inline constexpr Box kStepsTab = corners(760, 92, 814, 110);
inline constexpr Box kClose = page::kClose;

/** 16 rows x 15 columns of 22 px, with the row names to the left and the column names above. */
inline constexpr Box kPinGrid = corners(380, 114, 820, 556);
inline constexpr int kRowLabelWidth = 110;
inline constexpr int kColumnLabelHeight = 90;

/** Three lanes of bars and a gate lane, 16 steps of 30 px after the lane names. */
inline constexpr Box kSteps = corners(328, 124, 872, 428);
inline constexpr int kLaneLabelWidth = 64;

/** The sequencer's switches and menus, in a row under the pattern. */
inline constexpr int kHeadingY = 446;
inline constexpr int kRuleY = 455;
inline constexpr int kSwitchY = 490; ///< LED centres, captions above
inline constexpr int kRunX = 352;
inline constexpr int kTempoX = 404;
inline constexpr Box kDivision = corners(436, 480, 526, 498);
inline constexpr Box kDirection = corners(542, 480, 642, 498);
inline constexpr int kMenuCaptionY = 468;
inline constexpr int kQuantizeX = 684;
inline constexpr int kGatingX = 740;
inline constexpr int kResetX = 796;
inline constexpr Box kHint = corners(328, 524, 872, 542);
inline constexpr int kGroupMargin = 20;
} // namespace enginepage

} // namespace relic::gui::layout::sixteensteps
