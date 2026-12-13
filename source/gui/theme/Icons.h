#pragma once

#include <juce_graphics/juce_graphics.h>

namespace relic::gui
{

/** Every icon the editor draws. All are vector paths built in code (handoff: "Draw every control
    in code"); none is an image. */
enum class Icon
{
    Star,
    Save,
    Copy,
    Trash,
    Swap,
    Power,
    Plus,
    Minus,
    List,
    Load,
    ChevronLeft,
    ChevronRight,
    // Waveform shapes, for switches and source nodes.
    Saw,
    Triangle,
    Square,
    Sine,
    SampleHold,
    // Mod-graph node glyphs.
    Envelope,
    Velocity,
    Wheel,
    Multiply,
    Curve,
    Target
};

/** Whether an icon is drawn as an outline (stroked) or as a solid shape (filled). */
[[nodiscard]] bool iconIsStroked(Icon icon) noexcept;

/** The icon's path fitted into @p area. */
[[nodiscard]] juce::Path iconPath(Icon icon, juce::Rectangle<float> area);

/** Draws the icon in @p colour, stroked or filled as the icon requires. */
void drawIcon(
    juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth);

} // namespace relic::gui
