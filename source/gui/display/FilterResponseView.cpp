#include "FilterResponseView.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

#include <cmath>

namespace relic::gui
{

namespace t = tokens;

namespace
{
constexpr int kPointsPerPixel = 1;
} // namespace

FilterResponseView::FilterResponseView(Source curveSource)
    : source(std::move(curveSource))
{
    setInterceptsMouseClicks(false, false);
    setTitle("Filter response");
}

float FilterResponseView::xForHz(float hz, float width) noexcept
{
    return width * std::log(hz / kLowHz) / std::log(kHighHz / kLowHz);
}

float FilterResponseView::yForDb(float db, float height) noexcept
{
    return height * (kTopDb - db) / (kTopDb - kBottomDb);
}

void FilterResponseView::refresh()
{
    const auto model = source.model();
    const auto cutoff = source.cutoffHz();
    const auto resonance = source.resonance();

    if (model == shownModel && std::fabs(cutoff - shownCutoff) < 1.0e-3f &&
        std::fabs(resonance - shownResonance) < 1.0e-5f)
        return;

    shownModel = model;
    shownCutoff = cutoff;
    shownResonance = resonance;
    repaint();
}

void FilterResponseView::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    paint::screen(g, area);

    // Graticule at the labelled frequencies and every 12 dB.
    g.setColour(t::c(t::colour::kGridLine));
    for (const auto hz : { 100.0f, 1000.0f, 10000.0f })
        g.drawVerticalLine(juce::roundToInt(xForHz(hz, area.getWidth())), 0.0f, area.getHeight());
    // Interior lines only: the top and bottom edges are the screen's own border.
    for (int step = 1; step < kGridSteps; ++step)
    {
        const auto db = kTopDb - kGridStepDb * static_cast<float>(step);
        g.drawHorizontalLine(juce::roundToInt(yForDb(db, area.getHeight())), 0.0f, area.getWidth());
    }

    const auto columns = juce::roundToInt(area.getWidth()) * kPointsPerPixel;
    juce::Path curve;

    for (int i = 0; i <= columns; ++i)
    {
        const auto x = area.getWidth() * static_cast<float>(i) / static_cast<float>(columns);
        const auto hz = kLowHz * std::pow(kHighHz / kLowHz, x / area.getWidth());
        const auto db = filterMagnitudeDb(shownModel, hz, shownCutoff, shownResonance);
        const auto y = std::clamp(yForDb(db, area.getHeight()), 0.0f, area.getHeight());

        if (i == 0)
            curve.startNewSubPath(x, y);
        else
            curve.lineTo(x, y);
    }

    // Fill under the curve with a fading accent, then the glowing line itself.
    juce::Path fill{ curve };
    fill.lineTo(area.getWidth(), area.getHeight());
    fill.lineTo(0.0f, area.getHeight());
    fill.closeSubPath();
    g.setGradientFill({ t::c(t::colour::kAccent).withAlpha(0.55f),
                        0.0f,
                        0.0f,
                        t::c(t::colour::kAccentDeep).withAlpha(0.25f),
                        0.0f,
                        area.getHeight(),
                        false });
    g.fillPath(fill);

    juce::Graphics::ScopedSaveState const clip(g);
    g.reduceClipRegion(getLocalBounds());
    paint::glowStroke(g, curve, t::c(t::colour::kAccent), t::stroke::kCrisp);
}

} // namespace relic::gui
