#pragma once

// Where everything sits, in logical pixels of the 1200 x 760 base canvas (ADR-015).
//
// Measured from docs/design/gui_handoff/reference/gui_dark_cbcb_1200x760.png, which is the base
// canvas at 2x: every number here is a position in that image divided by two, then snapped to a
// whole pixel. Coordinates are absolute (editor space); a panel converts them to its own space by
// subtracting its origin, so this file reads like the reference image does.
//
// Nothing here is a style decision. Sizes of type, strokes and radii are in Tokens.h.

#include <juce_graphics/juce_graphics.h>

namespace relic::gui::layout
{

struct Box
{
    int x = 0, y = 0, w = 0, h = 0;

    [[nodiscard]] juce::Rectangle<int> rect() const { return { x, y, w, h }; }

    /** This box relative to @p origin, i.e. in the coordinate space of a panel placed there. */
    [[nodiscard]] juce::Rectangle<int> in(const Box& origin) const
    {
        return { x - origin.x, y - origin.y, w, h };
    }
};

struct Pt
{
    int x = 0, y = 0;

    [[nodiscard]] juce::Point<int> in(const Box& origin) const { return { x - origin.x, y - origin.y }; }
};

/** From two corners, which is how positions are read off the reference. */
[[nodiscard]] constexpr Box corners(int x0, int y0, int x1, int y1) noexcept
{
    return { x0, y0, x1 - x0, y1 - y0 };
}

inline constexpr int kWidth = 1200;
inline constexpr int kHeight = 760;

// ------------------------------------------------------------------------------------------ window

/** Chrome rails down the left and right edges. */
inline constexpr int kRailWidth = 11;
inline constexpr int kRailBottom = 745;

// ------------------------------------------------------------------------------------------ header

namespace header
{
inline constexpr Box kBar = corners(0, 0, 1200, 70);
inline constexpr Box kLogoPlate = corners(30, 6, 216, 64);
inline constexpr Box kLogo = corners(70, 5, 175, 48);
inline constexpr Box kLogoCaption = corners(40, 51, 206, 63);

inline constexpr Box kModelLabel = corners(247, 8, 400, 22);
inline constexpr Box kModel = corners(247, 25, 408, 53);
/** Opens the engine page. Not in the reference, where MODEL runs to 462: it takes the field's right
    end (docs/GUI_PARAMETER_REVIEW.md, "Deviations"). */
inline constexpr Box kEnginePage = corners(414, 25, 462, 53);
inline constexpr Box kPresetLabel = corners(495, 8, 640, 22);
inline constexpr Box kPreset = corners(494, 25, 783, 53);

inline constexpr Box kFavourite = corners(815, 21, 843, 50);
inline constexpr Box kSave = corners(854, 21, 882, 50);
inline constexpr Box kCopy = corners(892, 21, 920, 50);
inline constexpr Box kRemove = corners(930, 21, 958, 50);

inline constexpr Box kCompareA = corners(1001, 21, 1031, 50);
inline constexpr Box kCompareB = corners(1035, 21, 1065, 50);
inline constexpr Box kSwap = corners(1071, 21, 1103, 50);
inline constexpr Box kPower = corners(1132, 19, 1164, 51);

/** Thin vertical dividers between header groups. */
inline constexpr int kDividers[] = { 221, 478, 800, 978, 1120 };
inline constexpr int kDividerTop = 14;
inline constexpr int kDividerBottom = 56;
} // namespace header

// ----------------------------------------------------------------------------------- preset browser

/** The preset browser: not in the reference image, which shows the header's preset field but not
    what it opens. It drops down from the field over the centre of the editor, inside the frame. */
namespace browser
{
inline constexpr Box kBox = corners(250, 58, 1000, 560);
inline constexpr int kPad = 12;
inline constexpr int kRowGap = 8;
inline constexpr int kControlHeight = 26;
inline constexpr int kSearchWidth = 200;
inline constexpr int kChipWidth = 56;
inline constexpr int kTagWidth = 130;
inline constexpr int kButtonWidth = 62;
inline constexpr int kRowHeight = 24;
inline constexpr int kDescriptionHeight = 42;
inline constexpr int kStarWidth = 22;
inline constexpr int kCategoryWidth = 90;
inline constexpr int kSourceWidth = 60;
} // namespace browser

// ------------------------------------------------------------------------------------ left column

namespace osc
{
inline constexpr Box kPanel = corners(22, 77, 303, 377);
inline constexpr int kRowY[] = { 141, 213, 283 };          ///< knob centres
inline constexpr int kCaptionOffset = -30;                 ///< caption centre above the knob centre
inline constexpr Box kLabelPlate = corners(32, 0, 69, 22); ///< y relative to row: see rowLabelY
inline constexpr int kRowLabelY[] = { 125, 196, 266 };     ///< top of the OSC n plate
inline constexpr int kLedX = 50;
inline constexpr int kLedOffset = 15; ///< LED centre below the knob centre
inline constexpr int kRangeX = 106;
inline constexpr int kWaveX = 150; ///< centre of the wave switch slot
inline constexpr int kFineX = 215;
inline constexpr int kLevelX = 273;
inline constexpr int kKnobRadius = 16;

inline constexpr int kBottomY = 350; ///< bottom row knob centres
inline constexpr int kMixX[] = { 67, 93, 119 };
inline constexpr int kMixRadius = 10;
inline constexpr Pt kMixLabel{ 42, 350 };
inline constexpr int kNoiseX = 162;
inline constexpr int kSmallRadius = 12;
inline constexpr Box kUnison = corners(197, 340, 236, 358);
inline constexpr int kDetuneX = 273;
inline constexpr int kBottomCaptionY = 328;
inline constexpr int kDividerY = 316;
} // namespace osc

namespace lfo
{
inline constexpr Box kPanel = corners(22, 385, 303, 485);
inline constexpr int kKnobY = 446;
inline constexpr int kCaptionY = 418;
inline constexpr Box kWave = corners(36, 428, 52, 471);
inline constexpr int kWaveCaptionX = 47;
inline constexpr int kRateX = 109;
inline constexpr int kAmountX = 167;
inline constexpr Pt kSync{ 205, 449 };
inline constexpr Pt kRetrig{ 235, 449 };
inline constexpr int kPhaseX = 273;
inline constexpr int kKnobRadius = 15;
} // namespace lfo

namespace voice
{
inline constexpr Box kPanel = corners(22, 493, 303, 575);
inline constexpr Pt kLabel{ 56, 524 };
inline constexpr Box kMode = corners(31, 537, 92, 558);
inline constexpr int kKnobY = 537;
inline constexpr int kCaptionY = 505;
inline constexpr int kVoicesX = 128;
inline constexpr int kGlideX = 176;
inline constexpr Pt kLegato{ 222, 540 };
inline constexpr int kAgeX = 273;
inline constexpr int kKnobRadius = 15;
} // namespace voice

// ------------------------------------------------------------------------------------------ centre

namespace centre
{
inline constexpr Box kFrame = corners(312, 85, 888, 567);

inline constexpr Box kScopePanel = corners(325, 104, 605, 288);
inline constexpr Pt kScopeTitle{ 334, 122 };
inline constexpr Box kScopeTabs = corners(480, 113, 596, 131);
inline constexpr Box kScopeScreen = corners(333, 138, 597, 261);
inline constexpr Box kScopeTime = corners(333, 266, 425, 283);
inline constexpr Box kScopeAmp = corners(430, 266, 520, 283);
inline constexpr Box kScopeMode = corners(538, 266, 597, 283);

inline constexpr Box kFilterPanel = corners(614, 104, 876, 288);
inline constexpr Pt kFilterTitle{ 623, 122 };
inline constexpr Box kFilterModel = corners(758, 113, 868, 131);
inline constexpr Box kFilterGraph = corners(641, 140, 795, 262);
inline constexpr int kFilterDbLabelX = 622;
inline constexpr int kFilterHzLabelY = 271;
inline constexpr Pt kFilterCutoff{ 817, 171 };
inline constexpr Pt kFilterRes{ 855, 171 };
inline constexpr Pt kFilterDrive{ 817, 241 };
inline constexpr Pt kFilterKey{ 855, 241 };
inline constexpr int kFilterKnobRadius = 11;

inline constexpr Box kModPanel = corners(325, 297, 876, 552);
inline constexpr Pt kModTitle{ 334, 316 };
inline constexpr Box kModTools[] = { corners(748, 304, 776, 328),
                                     corners(779, 304, 807, 328),
                                     corners(810, 304, 838, 328),
                                     corners(841, 304, 869, 328) };
inline constexpr int kSourceX0 = 342, kSourceX1 = 465;
inline constexpr int kSourceY[] = { 349, 383, 415, 450, 486, 522 };
inline constexpr int kOperatorX0 = 555, kOperatorX1 = 645;
inline constexpr int kOperatorY[] = { 364, 415, 466, 517 };
inline constexpr int kDestX0 = 722, kDestX1 = 866;
inline constexpr int kDestY[] = { 349, 394, 436, 480, 523 };
inline constexpr int kNodeHeight = 25;
} // namespace centre

// -------------------------------------------------------------------------------------- engine page

/** The engine page: the active engine's controls that the shared layout has no place for (RELIC-045).
    Not in the reference image. It opens over the centre frame, where the displays are, from the
    header's ENGINE button, and the rest of the editor stays as it is. Four rows of small knobs, in
    labelled groups. */
namespace page
{
inline constexpr Box kBox = centre::kFrame;
inline constexpr int kTitleY = 100;
inline constexpr Box kClose = corners(820, 92, 876, 110);
inline constexpr int kRowY[] = { 170, 282, 394, 506 }; ///< knob centres
inline constexpr int kCaptionOffset = -28;             ///< caption centre above the knob centre
inline constexpr int kGroupOffset = -52;               ///< group heading centre above the knob centre
inline constexpr int kGroupRuleOffset = -43;           ///< the rule under a group heading
inline constexpr int kKnobRadius = 14;
inline constexpr int kLedCaptionOffset = 3; ///< an LED sits this far below the knob centre (the LFO panel's)
inline constexpr int kWaveHalfHeight = 19;  ///< the wave lever's slot, about the knob centre
inline constexpr int kWaveHalfWidth = 7;
inline constexpr int kGroupMargin = 20; ///< a group's rule reaches this far past its outer knobs

// Row 1: layer 2.
inline constexpr int kLayerOnX = 346;
inline constexpr int kLayerRangeX = 392;
inline constexpr int kLayerWaveX = 434;
inline constexpr int kLayerKnobX[] = { 480, 528, 576, 624 }; ///< fine, level, brilliance, resonance
inline constexpr int kLayerEnvX[] = { 690, 738, 786, 834 };  ///< attack, decay, sustain, release
// Row 2: ring modulator, high-pass, pulse width.
inline constexpr int kRingX[] = { 360, 408, 456, 504, 552 }; ///< depth, speed, sweep, attack, decay
inline constexpr int kHighPassX[] = { 638, 686 };            ///< cutoff, resonance
inline constexpr int kPulseWidthX = 786;
// Row 3: filter envelope, velocity, pressure.
inline constexpr int kFilterEnvX[] = { 360, 408, 456 }; ///< amount, initial, attack level
inline constexpr int kVelocityX = 542;
inline constexpr int kPressureX[] = { 638, 686, 734 }; ///< cutoff, level, pitch
// Row 4: wheel, ribbon, glissando.
inline constexpr int kWheelX = 360;
inline constexpr int kRibbonX[] = { 456, 504 }; ///< position, range
inline constexpr int kGlissandoX = 600;
} // namespace page

// ------------------------------------------------------------------------------------ right column

namespace filter
{
inline constexpr Box kPanel = corners(897, 77, 1177, 200);
inline constexpr int kCaptionY = 111;
inline constexpr int kTypeX = 924;
inline constexpr Box kTypes[] = { corners(905, 121, 944, 137),
                                  corners(905, 139, 944, 155),
                                  corners(905, 157, 944, 173),
                                  corners(905, 175, 944, 191) };
inline constexpr Pt kCutoff{ 991, 149 };
inline constexpr int kCutoffRadius = 19;
inline constexpr Pt kResonance{ 1052, 146 };
inline constexpr Pt kDrive{ 1102, 146 };
inline constexpr Pt kKeyTrack{ 1148, 146 };
inline constexpr int kKnobRadius = 14;
} // namespace filter

namespace env
{
inline constexpr Box kPanel = corners(897, 207, 1177, 370);
inline constexpr int kRowY[] = { 271, 337 };
inline constexpr int kCaptionOffset = -29;
inline constexpr Box kLabels[] = { corners(905, 258, 945, 285), corners(905, 324, 945, 351) };
inline constexpr int kKnobX[] = { 975, 1030, 1084, 1142 };
inline constexpr int kKnobRadius = 15;
} // namespace env

namespace modlist
{
inline constexpr Box kPanel = corners(897, 377, 1177, 575);
inline constexpr int kHeaderY = 413;
inline constexpr int kIndexX = 915;
inline constexpr int kRowY[] = { 433, 461, 488, 515 };
inline constexpr int kRowHeight = 20;
inline constexpr int kSourceX0 = 928, kSourceX1 = 986;
inline constexpr int kAmountX0 = 1006, kAmountX1 = 1070;
inline constexpr int kDestX0 = 1077, kDestX1 = 1161;
inline constexpr Box kAdd = corners(912, 538, 936, 560);
inline constexpr Box kRemoveRow = corners(940, 538, 964, 560);
inline constexpr Box kClear = corners(976, 538, 1031, 560);
inline constexpr Box kRandom = corners(1038, 538, 1094, 560);
inline constexpr Box kReset = corners(1105, 538, 1160, 560);
} // namespace modlist

// ---------------------------------------------------------------------------------------- effects

namespace fx
{
inline constexpr Box kChainPanel = corners(22, 585, 145, 728);
inline constexpr Pt kTitle{ 34, 619 };
inline constexpr Pt kChainLabel{ 84, 652 };
inline constexpr Box kChips[] = { corners(33, 666, 56, 684),
                                  corners(72, 666, 96, 684),
                                  corners(112, 666, 136, 684) };

inline constexpr int kTitleY = 606;
inline constexpr int kKnobY = 661;
inline constexpr int kCaptionY = 631;
inline constexpr int kKnobRadius = 14;

inline constexpr Box kChorus = corners(151, 585, 433, 728);
inline constexpr Box kChorusType = corners(302, 596, 402, 616);
inline constexpr int kChorusKnobX[] = { 197, 260, 318 };
inline constexpr Box kChorusScreen = corners(356, 627, 426, 707);

inline constexpr Box kDelay = corners(440, 585, 829, 728);
inline constexpr Box kDelayType = corners(620, 596, 723, 616);
inline constexpr int kDelayKnobX[] = { 487, 560, 616, 670, 719 };
inline constexpr Pt kDelaySync{ 485, 701 };
inline constexpr Box kDelayScreen = corners(752, 627, 821, 707);

inline constexpr Box kReverb = corners(838, 585, 1177, 728);
inline constexpr Box kReverbType = corners(984, 596, 1084, 616);
inline constexpr int kReverbKnobX[] = { 876, 936, 996, 1054 };
inline constexpr Box kReverbScreen = corners(1093, 627, 1169, 707);
} // namespace fx

} // namespace relic::gui::layout
