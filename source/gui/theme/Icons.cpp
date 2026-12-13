#include "Icons.h"

#include <cmath>

namespace relic::gui
{

namespace
{
/** Icons are authored in a 24 x 24 box and scaled to fit. */
constexpr float kUnit = 24.0f;

juce::Path waveform(Icon icon)
{
    juce::Path p;
    constexpr float kTop = 7.0f;
    constexpr float kBottom = 17.0f;
    constexpr float kMid = 12.0f;

    switch (icon)
    {
    case Icon::Saw:
        p.startNewSubPath(3.0f, kBottom);
        p.lineTo(12.0f, kTop);
        p.lineTo(12.0f, kBottom);
        p.lineTo(21.0f, kTop);
        break;
    case Icon::Triangle:
        p.startNewSubPath(3.0f, kBottom);
        p.lineTo(8.0f, kTop);
        p.lineTo(16.0f, kBottom);
        p.lineTo(21.0f, kTop);
        break;
    case Icon::Square:
        p.startNewSubPath(3.0f, kBottom);
        p.lineTo(3.0f, kTop);
        p.lineTo(12.0f, kTop);
        p.lineTo(12.0f, kBottom);
        p.lineTo(21.0f, kBottom);
        p.lineTo(21.0f, kTop);
        break;
    case Icon::Sine:
    {
        constexpr int kPoints = 24;
        for (int i = 0; i <= kPoints; ++i)
        {
            const auto x = static_cast<float>(i) / static_cast<float>(kPoints);
            const auto y = kMid - 5.0f * std::sin(x * juce::MathConstants<float>::twoPi);
            if (i == 0)
                p.startNewSubPath(3.0f + x * 18.0f, y);
            else
                p.lineTo(3.0f + x * 18.0f, y);
        }
        break;
    }
    case Icon::SampleHold:
        p.startNewSubPath(3.0f, 14.0f);
        p.lineTo(7.5f, 14.0f);
        p.lineTo(7.5f, 7.0f);
        p.lineTo(12.0f, 7.0f);
        p.lineTo(12.0f, 17.0f);
        p.lineTo(16.5f, 17.0f);
        p.lineTo(16.5f, 10.0f);
        p.lineTo(21.0f, 10.0f);
        break;
    default: break;
    }

    return p;
}

juce::Path unitPath(Icon icon)
{
    juce::Path p;

    switch (icon)
    {
    case Icon::Star: p.addStar({ 12.0f, 12.5f }, 5, 4.2f, 10.0f, 0.0f); break;
    case Icon::Save:
        p.addRoundedRectangle(4.0f, 4.0f, 16.0f, 16.0f, 2.0f);
        p.addRectangle(8.0f, 4.0f, 8.0f, 5.0f);
        p.addRectangle(7.0f, 13.0f, 10.0f, 7.0f);
        break;
    case Icon::Copy:
        p.addRoundedRectangle(8.0f, 3.5f, 12.0f, 14.0f, 1.5f);
        p.startNewSubPath(5.0f, 7.0f);
        p.lineTo(5.0f, 20.5f);
        p.lineTo(16.0f, 20.5f);
        break;
    case Icon::Trash:
        p.startNewSubPath(4.0f, 6.5f);
        p.lineTo(20.0f, 6.5f);
        p.startNewSubPath(9.5f, 6.5f);
        p.lineTo(9.5f, 3.5f);
        p.lineTo(14.5f, 3.5f);
        p.lineTo(14.5f, 6.5f);
        p.startNewSubPath(6.0f, 6.5f);
        p.lineTo(7.0f, 20.5f);
        p.lineTo(17.0f, 20.5f);
        p.lineTo(18.0f, 6.5f);
        for (const auto x : { 10.0f, 14.0f })
        {
            p.startNewSubPath(x, 10.0f);
            p.lineTo(x, 17.0f);
        }
        break;
    case Icon::Swap:
        p.startNewSubPath(4.0f, 9.0f);
        p.lineTo(19.0f, 9.0f);
        p.startNewSubPath(15.0f, 5.0f);
        p.lineTo(19.0f, 9.0f);
        p.lineTo(15.0f, 13.0f);
        p.startNewSubPath(20.0f, 15.0f);
        p.lineTo(5.0f, 15.0f);
        p.startNewSubPath(9.0f, 11.0f);
        p.lineTo(5.0f, 15.0f);
        p.lineTo(9.0f, 19.0f);
        break;
    case Icon::Power:
        p.addCentredArc(12.0f, 13.0f, 8.0f, 8.0f, 0.0f, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
        p.startNewSubPath(12.0f, 2.5f);
        p.lineTo(12.0f, 12.0f);
        break;
    case Icon::Plus:
        p.startNewSubPath(12.0f, 5.0f);
        p.lineTo(12.0f, 19.0f);
        p.startNewSubPath(5.0f, 12.0f);
        p.lineTo(19.0f, 12.0f);
        break;
    case Icon::Minus:
        p.startNewSubPath(6.0f, 12.0f);
        p.lineTo(18.0f, 12.0f);
        break;
    case Icon::List:
        for (const auto y : { 6.0f, 12.0f, 18.0f })
        {
            p.addEllipse(4.0f, y - 1.2f, 2.4f, 2.4f);
            p.startNewSubPath(9.0f, y);
            p.lineTo(20.0f, y);
        }
        break;
    case Icon::Load:
        p.startNewSubPath(4.0f, 8.0f);
        p.lineTo(4.0f, 19.0f);
        p.lineTo(20.0f, 19.0f);
        p.lineTo(20.0f, 8.0f);
        p.lineTo(12.0f, 8.0f);
        p.lineTo(10.0f, 5.0f);
        p.lineTo(4.0f, 5.0f);
        p.lineTo(4.0f, 8.0f);
        p.startNewSubPath(12.0f, 17.0f);
        p.lineTo(12.0f, 11.0f);
        p.startNewSubPath(9.5f, 13.5f);
        p.lineTo(12.0f, 11.0f);
        p.lineTo(14.5f, 13.5f);
        break;
    case Icon::ChevronLeft:
        p.startNewSubPath(15.0f, 5.0f);
        p.lineTo(8.0f, 12.0f);
        p.lineTo(15.0f, 19.0f);
        break;
    case Icon::ChevronRight:
        p.startNewSubPath(9.0f, 5.0f);
        p.lineTo(16.0f, 12.0f);
        p.lineTo(9.0f, 19.0f);
        break;
    case Icon::Saw:
    case Icon::Triangle:
    case Icon::Square:
    case Icon::Sine:
    case Icon::SampleHold: p = waveform(icon); break;
    case Icon::Envelope:
        p.startNewSubPath(3.0f, 18.0f);
        p.quadraticTo(5.0f, 6.0f, 8.0f, 6.0f);
        p.quadraticTo(10.0f, 11.0f, 14.0f, 11.0f);
        p.lineTo(17.0f, 11.0f);
        p.quadraticTo(19.0f, 18.0f, 21.0f, 18.0f);
        break;
    case Icon::Velocity:
        for (int i = 0; i < 5; ++i)
        {
            const auto h = 3.0f + 3.0f * static_cast<float>(i);
            p.addRectangle(3.0f + 4.0f * static_cast<float>(i), 20.0f - h, 2.6f, h);
        }
        break;
    case Icon::Wheel: p.addEllipse(4.0f, 4.0f, 16.0f, 16.0f); break;
    case Icon::Multiply:
        p.startNewSubPath(6.5f, 6.5f);
        p.lineTo(17.5f, 17.5f);
        p.startNewSubPath(17.5f, 6.5f);
        p.lineTo(6.5f, 17.5f);
        break;
    case Icon::Curve:
        p.startNewSubPath(5.0f, 19.0f);
        p.cubicTo(12.0f, 19.0f, 12.0f, 5.0f, 19.0f, 5.0f);
        break;
    case Icon::Target:
        p.addEllipse(4.0f, 4.0f, 16.0f, 16.0f);
        p.addEllipse(9.0f, 9.0f, 6.0f, 6.0f);
        break;
    }

    return p;
}
} // namespace

bool iconIsStroked(Icon icon) noexcept
{
    switch (icon)
    {
    case Icon::Velocity: return false;
    default: return true;
    }
}

juce::Path iconPath(Icon icon, juce::Rectangle<float> area)
{
    auto p = unitPath(icon);
    const auto side = std::min(area.getWidth(), area.getHeight());
    p.applyTransform(juce::AffineTransform::scale(side / kUnit)
                         .translated(area.getCentreX() - side * 0.5f, area.getCentreY() - side * 0.5f));
    return p;
}

void drawIcon(
    juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth)
{
    const auto p = iconPath(icon, area);
    g.setColour(colour);

    if (iconIsStroked(icon))
        g.strokePath(p, { strokeWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
    else
        g.fillPath(p);
}

} // namespace relic::gui
