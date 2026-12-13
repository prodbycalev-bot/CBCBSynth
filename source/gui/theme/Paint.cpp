#include "Paint.h"

#include "Tokens.h"

#include <algorithm>
#include <cmath>

namespace relic::gui::paint
{

namespace t = tokens;

namespace
{
/** Inset of the corner screws from the panel corner, and the gap between a title and its rules. */
constexpr float kScrewInset = 6.0f;
constexpr float kTitleRuleGap = 12.0f;
constexpr float kTitleRuleLength = 0.22f; ///< fraction of the panel width each rule spans

constexpr float kKnobShadowGrow = 1.8f; ///< drop shadow ring around the body
constexpr float kKnurlLength = 0.16f;   ///< rim ridge length as a fraction of body radius

/** Stacked strokes that build the glow: width multipliers and alpha shares, widest first. The
    shares sum to 1, so the centre reaches tokens::alpha::kGlow. */
constexpr float kGlowWidths[] = { 1.0f, 0.62f, 0.34f };
constexpr float kGlowShares[] = { 0.22f, 0.33f, 0.45f };
} // namespace

float knobAngle(float value) noexcept
{
    return t::knob::kStartAngle + std::clamp(value, 0.0f, 1.0f) * (t::knob::kEndAngle - t::knob::kStartAngle);
}

void screw(juce::Graphics& g, juce::Point<float> centre)
{
    const auto r = t::radius::kScrew;
    const juce::Rectangle<float> head{ centre.x - r, centre.y - r, r * 2.0f, r * 2.0f };

    g.setGradientFill({ t::c(t::colour::kScrew).brighter(0.35f),
                        head.getTopLeft(),
                        t::c(t::colour::kKnobBottom),
                        head.getBottomRight(),
                        false });
    g.fillEllipse(head);
    g.setColour(t::c(t::colour::kBevelDark));
    g.drawEllipse(head, t::stroke::kHairline * 0.6f);

    // The slot, at a fixed slant so every screw on the panel agrees.
    g.setColour(t::c(t::colour::kKnobBottom));
    g.drawLine({ centre.translated(-r * 0.6f, r * 0.25f), centre.translated(r * 0.6f, -r * 0.25f) },
               t::stroke::kHairline * 0.8f);
}

void panel(juce::Graphics& g,
           const juce::Component& c,
           juce::Rectangle<float> bounds,
           const juce::String& title,
           float titleY)
{
    const auto r = t::radius::kPanel;

    g.setGradientFill({ t::c(t::colour::kPanel).brighter(0.08f),
                        bounds.getTopLeft(),
                        t::c(t::colour::kPanel),
                        bounds.getBottomLeft(),
                        false });
    g.fillRoundedRectangle(bounds, r);

    g.setColour(t::c(t::colour::kPlateBorder));
    g.drawRoundedRectangle(bounds.reduced(0.5f), r, t::stroke::kHairline);

    // Bevel: a lit top edge and a shaded bottom edge.
    g.setColour(t::c(t::colour::kBevelLight));
    g.drawHorizontalLine(juce::roundToInt(bounds.getY() + 1.0f), bounds.getX() + r, bounds.getRight() - r);
    g.setColour(t::c(t::colour::kBevelDark));
    g.drawHorizontalLine(
        juce::roundToInt(bounds.getBottom() - 1.0f), bounds.getX() + r, bounds.getRight() - r);

    const auto inner = bounds.reduced(kScrewInset);
    for (const auto corner :
         { inner.getTopLeft(), inner.getTopRight(), inner.getBottomLeft(), inner.getBottomRight() })
        screw(g, corner);

    if (title.isEmpty())
        return;

    const auto font = RelicLookAndFeel::fontFor(c, TextStyle::PanelTitle);
    const auto titleArea = juce::Rectangle<float>{
        bounds.getX(), titleY - font.getHeight() * 0.6f, bounds.getWidth(), font.getHeight() * 1.2f
    };
    g.setColour(t::c(t::colour::kText));
    trackedText(g, title, titleArea, font, t::type::kTitleTracking, juce::Justification::centred);

    const auto textWidth =
        juce::GlyphArrangement::getStringWidth(juce::Font{ font }, title) * (1.0f + t::type::kTitleTracking);
    const auto ruleLength = bounds.getWidth() * kTitleRuleLength;
    const auto halfText = textWidth * 0.5f + kTitleRuleGap;

    g.setColour(t::c(t::colour::kPlateBorder).brighter(0.25f));
    g.drawLine(bounds.getCentreX() - halfText - ruleLength,
               titleY,
               bounds.getCentreX() - halfText,
               titleY,
               t::stroke::kHairline);
    g.drawLine(bounds.getCentreX() + halfText,
               titleY,
               bounds.getCentreX() + halfText + ruleLength,
               titleY,
               t::stroke::kHairline);
}

void well(juce::Graphics& g, juce::Rectangle<float> bounds, juce::Colour fill, float cornerRadius)
{
    g.setColour(fill);
    g.fillRoundedRectangle(bounds, cornerRadius);
    g.setColour(t::c(t::colour::kBevelDark));
    g.drawRoundedRectangle(bounds.reduced(0.5f), cornerRadius, t::stroke::kHairline);
    g.setColour(t::c(t::colour::kBevelLight));
    g.drawHorizontalLine(juce::roundToInt(bounds.getBottom() - 1.0f),
                         bounds.getX() + cornerRadius,
                         bounds.getRight() - cornerRadius);
}

void screen(juce::Graphics& g, juce::Rectangle<float> bounds)
{
    const auto base = t::c(t::colour::kScreen);
    g.setGradientFill(juce::ColourGradient{
        base.brighter(0.10f), bounds.getCentre(), base.darker(0.55f), bounds.getTopLeft(), true });
    g.fillRoundedRectangle(bounds, t::radius::kScreen);
    g.setColour(t::c(t::colour::kBevelDark));
    g.drawRoundedRectangle(bounds.reduced(0.5f), t::radius::kScreen, t::stroke::kHairline);
}

void controlPlate(juce::Graphics& g, juce::Rectangle<float> bounds, bool lit, bool pressed)
{
    const auto r = t::radius::kControl;

    if (lit)
    {
        // Soft halo first, so the lit plate glows onto the panel around it.
        g.setColour(t::c(t::colour::kAccent).withAlpha(t::alpha::kGlow * 0.6f));
        g.fillRoundedRectangle(bounds.expanded(2.0f), r + 2.0f);
        g.setGradientFill({ t::c(t::colour::kAccent).brighter(0.15f),
                            bounds.getTopLeft(),
                            t::c(t::colour::kAccent),
                            bounds.getBottomLeft(),
                            false });
        g.fillRoundedRectangle(bounds, r);
        return;
    }

    const auto top = pressed ? t::c(t::colour::kAccentDeep) : t::c(t::colour::kControlFillTop);
    const auto bottom = pressed ? t::c(t::colour::kAccentDeep).darker(0.3f) : t::c(t::colour::kControlFill);
    g.setGradientFill({ top, bounds.getTopLeft(), bottom, bounds.getBottomLeft(), false });
    g.fillRoundedRectangle(bounds, r);
    g.setColour(t::c(t::colour::kPlateBorder));
    g.drawRoundedRectangle(bounds.reduced(0.5f), r, t::stroke::kHairline);
    g.setColour(t::c(t::colour::kBevelLight));
    g.drawHorizontalLine(juce::roundToInt(bounds.getY() + 1.0f), bounds.getX() + r, bounds.getRight() - r);
}

void glowStroke(juce::Graphics& g, const juce::Path& path, juce::Colour colour, float crispWidth)
{
    const juce::PathStrokeType::JointStyle joint = juce::PathStrokeType::curved;

    for (std::size_t i = 0; i < std::size(kGlowWidths); ++i)
    {
        g.setColour(colour.withAlpha(t::alpha::kGlow * kGlowShares[i]));
        g.strokePath(path, { t::stroke::kGlowWide * kGlowWidths[i], joint, juce::PathStrokeType::rounded });
    }

    g.setColour(colour);
    g.strokePath(path, { crispWidth, joint, juce::PathStrokeType::rounded });
}

void trackedText(juce::Graphics& g,
                 const juce::String& text,
                 juce::Rectangle<float> area,
                 const juce::FontOptions& font,
                 float tracking,
                 juce::Justification justification)
{
    g.setFont(juce::Font{ font.withKerningFactor(tracking) });
    g.drawText(text, area, justification, false);
}

void menuArrow(juce::Graphics& g, juce::Rectangle<float> bounds, bool enabled)
{
    const auto arrowWell = bounds.withLeft(bounds.getRight() - bounds.getHeight()).reduced(2.0f);
    g.setColour(t::c(t::colour::kBgOuter).withAlpha(0.5f));
    g.fillRoundedRectangle(arrowWell, t::radius::kControl);

    const auto arrow = arrowWell.reduced(arrowWell.getWidth() * 0.32f, arrowWell.getHeight() * 0.38f);
    juce::Path tri;
    tri.addTriangle(arrow.getTopLeft(), arrow.getTopRight(), { arrow.getCentreX(), arrow.getBottom() });
    g.setColour(t::c(t::colour::kText).withAlpha(enabled ? 1.0f : t::alpha::kDisabledText));
    g.fillPath(tri);
}

void fittedText(juce::Graphics& g,
                const juce::String& text,
                juce::Rectangle<float> area,
                const juce::FontOptions& font,
                float tracking,
                juce::Justification justification)
{
    auto options = font.withKerningFactor(tracking);
    const auto available = area.getWidth() - 2.0f * t::type::kFitInset;
    const auto width = juce::GlyphArrangement::getStringWidth(juce::Font{ options }, text);

    if (width > available && width > 0.0f)
        options =
            options.withHeight(options.getHeight() * std::max(t::type::kMinFitScale, available / width));

    g.setFont(juce::Font{ options });
    g.drawText(text, area, justification, false);
}

void knob(juce::Graphics& g, juce::Point<float> centre, float radius, float value, bool bipolar, int steps)
{
    const auto bodyR = radius * t::knob::kBodyFraction;
    const auto body = juce::Rectangle<float>{ bodyR * 2.0f, bodyR * 2.0f }.withCentre(centre);

    // Scale ticks just outside the arc.
    const auto tickCount = steps >= 2 ? steps : t::knob::kTickCount;
    const auto tickR = radius + t::knob::kTickGap;
    g.setColour(t::c(t::colour::kAccentMid));

    for (int i = 0; i < tickCount; ++i)
    {
        const auto a = knobAngle(static_cast<float>(i) / static_cast<float>(tickCount - 1));
        const auto p = centre.getPointOnCircumference(tickR, a);
        g.fillEllipse(p.x - t::knob::kTickRadius,
                      p.y - t::knob::kTickRadius,
                      t::knob::kTickRadius * 2.0f,
                      t::knob::kTickRadius * 2.0f);
    }

    // Track, then the value arc over it.
    const auto arcR = radius - t::stroke::kKnobArc * 0.5f;
    juce::Path track;
    track.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, t::knob::kStartAngle, t::knob::kEndAngle, true);
    g.setColour(t::c(t::colour::kAccentDeep));
    g.strokePath(track, { t::stroke::kKnobArc, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });

    const auto from = bipolar ? 0.0f : t::knob::kStartAngle;
    const auto to = knobAngle(value);

    if (std::fabs(to - from) > 1.0e-3f)
    {
        juce::Path arc;
        arc.addCentredArc(centre.x, centre.y, arcR, arcR, 0.0f, std::min(from, to), std::max(from, to), true);
        g.setColour(t::c(t::colour::kAccent).withAlpha(t::alpha::kGlow));
        g.strokePath(
            arc, { t::stroke::kKnobArc * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
        g.setColour(t::c(t::colour::kAccent));
        g.strokePath(arc,
                     { t::stroke::kKnobArc, juce::PathStrokeType::curved, juce::PathStrokeType::rounded });
    }

    // Drop shadow, body with a top-lit gradient, knurled rim and a specular cap.
    g.setColour(juce::Colours::black.withAlpha(0.6f));
    g.fillEllipse(body.expanded(kKnobShadowGrow).translated(0.0f, kKnobShadowGrow * 0.6f));

    g.setGradientFill({ t::c(t::colour::kKnobTop),
                        body.getTopLeft().translated(bodyR * 0.4f, 0.0f),
                        t::c(t::colour::kKnobBottom),
                        body.getBottomRight(),
                        false });
    g.fillEllipse(body);

    g.setColour(juce::Colours::black.withAlpha(0.35f));
    for (int i = 0; i < t::knob::kKnurlCount; ++i)
    {
        const auto a = juce::MathConstants<float>::twoPi * static_cast<float>(i) /
                       static_cast<float>(t::knob::kKnurlCount);
        g.drawLine({ centre.getPointOnCircumference(bodyR, a),
                     centre.getPointOnCircumference(bodyR * (1.0f - kKnurlLength), a) },
                   t::stroke::kHairline * 0.7f);
    }

    const auto cap = body.reduced(bodyR * 0.22f);
    g.setGradientFill({ t::c(t::colour::kKnobBody).brighter(0.25f),
                        cap.getTopLeft(),
                        t::c(t::colour::kKnobBody).darker(0.45f),
                        cap.getBottomRight(),
                        false });
    g.fillEllipse(cap);
    g.setColour(t::c(t::colour::kBevelLight));
    g.drawEllipse(cap, t::stroke::kHairline * 0.6f);

    // Pointer: accent glow under a light core, from the cap's edge to the rim.
    const auto a = knobAngle(value);
    const juce::Line<float> pointer{ centre.getPointOnCircumference(bodyR * 0.18f, a),
                                     centre.getPointOnCircumference(bodyR * 0.95f, a) };
    g.setColour(t::c(t::colour::kAccent).withAlpha(0.55f));
    g.drawLine(pointer, t::stroke::kKnobPointer * 2.0f);
    g.setColour(t::c(t::colour::kPointer));
    g.drawLine(pointer, t::stroke::kKnobPointer);
}

void led(juce::Graphics& g, juce::Rectangle<float> bounds, bool on)
{
    const auto r = t::radius::kLed;

    if (on)
    {
        g.setColour(t::c(t::colour::kAccent).withAlpha(t::alpha::kGlow));
        g.fillRoundedRectangle(bounds.expanded(3.0f), r + 3.0f);
        g.setColour(t::c(t::colour::kAccent).withAlpha(t::alpha::kGlow * 1.4f));
        g.fillRoundedRectangle(bounds.expanded(1.5f), r + 1.5f);
        g.setGradientFill(juce::ColourGradient{ t::c(t::colour::kPointer),
                                                bounds.getCentre(),
                                                t::c(t::colour::kAccent),
                                                bounds.getTopLeft(),
                                                true });
    }
    else
    {
        g.setColour(t::c(t::colour::kAccentDeep));
    }

    g.fillRoundedRectangle(bounds, r);
    g.setColour(t::c(t::colour::kBevelDark));
    g.drawRoundedRectangle(bounds, r, t::stroke::kHairline * 0.7f);
}

void focusRing(juce::Graphics& g, juce::Rectangle<float> bounds, float cornerRadius)
{
    g.setColour(t::c(t::colour::kLogoPink));
    g.drawRoundedRectangle(bounds, cornerRadius, t::stroke::kFocusRing);
}

} // namespace relic::gui::paint
