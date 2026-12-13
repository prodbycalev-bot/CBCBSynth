#include "EffectScreens.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

#include <cmath>

namespace relic::gui
{

namespace t = tokens;

namespace
{
constexpr int kTracePoints = 64;
constexpr float kChorusCycles = 1.5f;   ///< cycles across the screen at minimum rate
constexpr float kChorusRateSpan = 3.0f; ///< additional cycles at maximum rate
constexpr float kReverbMinTau = 0.08f;  ///< decay time constant, as a fraction of the width
constexpr float kReverbTauSpan = 0.55f;
} // namespace

EffectScreen::EffectScreen(Kind screenKind, Source screenSource)
    : kind(screenKind)
    , source(std::move(screenSource))
{
    setInterceptsMouseClicks(false, false);
}

void EffectScreen::refresh()
{
    const auto lines = source.lines ? source.lines() : juce::StringArray{};
    const auto a = source.shapeA ? source.shapeA() : 0.0f;
    const auto b = source.shapeB ? source.shapeB() : 0.0f;

    if (lines == shownLines && std::fabs(a - shownA) < 1.0e-4f && std::fabs(b - shownB) < 1.0e-4f)
        return;

    shownLines = lines;
    shownA = a;
    shownB = b;
    repaint();
}

void EffectScreen::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    paint::well(g, area, t::c(t::colour::kScreen).darker(0.4f), t::radius::kScreen);

    auto inner = area.reduced(6.0f);
    const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Readout);
    const auto lineHeight = font.getHeight() * 1.25f;

    if (kind == Kind::Chorus || kind == Kind::Reverb)
    {
        auto shapeArea = inner.removeFromTop(inner.getHeight() -
                                             lineHeight * static_cast<float>(shownLines.size()) - 2.0f);
        juce::Path trace;

        if (kind == Kind::Chorus)
        {
            // Two voices modulated in quadrature: the classic two-voice ensemble's delay sweep.
            const auto cycles = kChorusCycles + kChorusRateSpan * shownA;
            const auto depth = 0.2f + 0.8f * shownB;

            for (int voice = 0; voice < 2; ++voice)
                for (int i = 0; i <= kTracePoints; ++i)
                {
                    const auto x = static_cast<float>(i) / kTracePoints;
                    const auto phase =
                        juce::MathConstants<float>::twoPi * (cycles * x + 0.25f * static_cast<float>(voice));
                    const juce::Point<float> p{ shapeArea.getX() + x * shapeArea.getWidth(),
                                                shapeArea.getCentreY() -
                                                    0.45f * depth * shapeArea.getHeight() * std::sin(phase) };
                    if (i == 0)
                        trace.startNewSubPath(p);
                    else
                        trace.lineTo(p);
                }
        }
        else
        {
            // Exponential decay whose time constant follows the decay control, filled like the
            // reference's plate curve.
            const auto tau = kReverbMinTau + kReverbTauSpan * shownA;
            trace.startNewSubPath(shapeArea.getBottomLeft());
            for (int i = 0; i <= kTracePoints; ++i)
            {
                const auto x = static_cast<float>(i) / kTracePoints;
                trace.lineTo(shapeArea.getX() + x * shapeArea.getWidth(),
                             shapeArea.getBottom() - shapeArea.getHeight() * std::exp(-x / tau));
            }
            trace.lineTo(shapeArea.getBottomRight());
            trace.closeSubPath();

            g.setGradientFill({ t::c(t::colour::kAccent).withAlpha(0.7f),
                                shapeArea.getTopLeft(),
                                t::c(t::colour::kAccentDeep).withAlpha(0.3f),
                                shapeArea.getBottomLeft(),
                                false });
            g.fillPath(trace);
        }

        paint::glowStroke(g, trace, t::c(t::colour::kAccent), t::stroke::kHairline);
    }

    g.setColour(t::c(t::colour::kAccent));
    g.setFont(juce::Font{ font });
    auto textArea =
        kind == Kind::Delay
            ? inner
            : inner.withTrimmedTop(inner.getHeight() - lineHeight * static_cast<float>(shownLines.size()));

    for (const auto& line : shownLines)
        g.drawText(line, textArea.removeFromTop(lineHeight), juce::Justification::centredLeft, true);
}

} // namespace relic::gui
