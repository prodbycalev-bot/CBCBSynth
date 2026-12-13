#pragma once

// Shared drawing routines: the plates, screws, knobs, LEDs and glows every panel is made of.
// Each reads its colours and sizes from Tokens.h, so a component calls these rather than painting
// its own variant of a knob or a panel.

#include "RelicLookAndFeel.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace relic::gui::paint
{

/** A section panel: dark plate, bevelled edge, four corner screws, optional centred title with a
    rule either side (OSCILLATORS, FILTER, ...). @p titleY is the title's centre line. */
void panel(juce::Graphics& g,
           const juce::Component& c,
           juce::Rectangle<float> bounds,
           const juce::String& title = {},
           float titleY = 0.0f);

/** An inset well (display surrounds, the mod matrix area). */
void well(juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour fill, float cornerRadius);

/** A display screen: the pink-tinted glass with a faint inner shadow. */
void screen(juce::Graphics& g, juce::Rectangle<float> bounds);

void screw(juce::Graphics& g, juce::Point<float> centre);

/** A raised control plate (dropdowns, buttons, label plates). @p lit fills it with the accent. */
void controlPlate(juce::Graphics& g, juce::Rectangle<float> bounds, bool lit, bool pressed = false);

/** The glow treatment from the handoff: a wide soft accent stroke under a crisp 1.5 px one. There
    is no blur in the software renderer without extra tooling (RELIC-001), so the softness is
    built from stacked strokes whose alphas sum to tokens::alpha::kGlow at the centre. */
void glowStroke(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float crispWidth);

/** Text with letter spacing, centred on @p centre's line. */
void trackedText(juce::Graphics& g,
                 const juce::String& text,
                 juce::Rectangle<float> area,
                 const juce::FontOptions& font,
                 float tracking,
                 juce::Justification justification);

/** The dropdown arrow in its square well at the right of @p bounds, shared by every control that
    opens a menu (combo boxes and the preset field) so they read as the same kind of thing. */
void menuArrow(juce::Graphics& g, juce::Rectangle<float> bounds, bool enabled);

/** trackedText, shrunk to fit @p area's width (down to tokens::type::kMinFitScale) when it would
    otherwise be cut off. */
void fittedText(juce::Graphics& g,
                const juce::String& text,
                juce::Rectangle<float> area,
                const juce::FontOptions& font,
                float tracking,
                juce::Justification justification);

/** A rotary knob: gunmetal body, knurled rim, value arc, pointer and scale ticks.
    @param value      normalised 0..1
    @param bipolar    draw the value arc from the centre rather than from the minimum
    @param steps      discrete positions, for tick placement (0 = continuous ticks)
*/
void knob(juce::Graphics& g, juce::Point<float> centre, float radius, float value, bool bipolar, int steps);

/** A rounded-square LED: accent with a glow when on, accentDeep when off. */
void led(juce::Graphics& g, juce::Rectangle<float> bounds, bool on);

/** The focus ring keyboard navigation needs (brief §8.3, accessibility). */
void focusRing(juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius);

/** Angle in radians (0 = 12 o'clock, clockwise) for a normalised knob position. */
[[nodiscard]] float knobAngle(float value) noexcept;

} // namespace relic::gui::paint
