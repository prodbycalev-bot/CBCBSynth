#include "ScopeView.h"

#include "theme/Paint.h"
#include "theme/Tokens.h"

#include <cmath>

namespace relic::gui
{

namespace t = tokens;

namespace
{
/** History long enough for the slowest timebase (20 ms/div x 10 divisions) at 192 kHz. */
constexpr int kHistory = 1 << 16;
constexpr int kPullBlock = 4096;
constexpr int kDivisionsX = 10;
constexpr int kDivisionsY = 8;

constexpr int kSpectrumOrder = 11; ///< 2048-point analyser
constexpr float kSpectrumLowHz = 20.0f;
constexpr float kSpectrumHighHz = 20000.0f;
constexpr float kSpectrumFloorDb = -90.0f;
constexpr int kPhaseSamples = 1024;

/** A sample this small is silence for the purpose of deciding whether to repaint. */
constexpr float kSilence = 1.0e-6f;
} // namespace

ScopeView::ScopeView()
    : left(kHistory, 0.0f)
    , right(kHistory, 0.0f)
    , scratchLeft(kPullBlock)
    , scratchRight(kPullBlock)
    , spectrum(kSpectrumOrder)
{
    setInterceptsMouseClicks(false, false);
    setTitle("Output waveform");
}

void ScopeView::setMode(Mode newMode)
{
    currentMode = newMode;
    repaint();
}

void ScopeView::setTimeChoice(int index)
{
    timeChoice = std::clamp(index, 0, static_cast<int>(std::size(kTimeChoicesMs)) - 1);
    repaint();
}

void ScopeView::setAmpChoice(int index)
{
    ampChoice = std::clamp(index, 0, static_cast<int>(std::size(kAmpChoices)) - 1);
    repaint();
}

void ScopeView::setTriggered(bool shouldTrigger)
{
    triggered = shouldTrigger;
    repaint();
}

float ScopeView::mono(int age) const noexcept
{
    const auto index = (writePos - 1 - age) & (kHistory - 1);
    return 0.5f * (left[static_cast<std::size_t>(index)] + right[static_cast<std::size_t>(index)]);
}

bool ScopeView::update()
{
    if (tap == nullptr)
        return false;

    bool anyAudio = false;
    bool anySound = false;

    // At most one history's worth per frame. Anything older would be overwritten before it is
    // drawn, and the bound keeps a frame's work finite even if a tap never runs dry: the GUI must
    // not hang because the producer is fast (tests/gui/DisplayTests.cpp).
    for (int taken = 0; taken < kHistory;)
    {
        const auto got = tap->pull(scratchLeft.data(), scratchRight.data(), kPullBlock);

        if (got <= 0)
            break;

        taken += got;
        anyAudio = true;

        for (int i = 0; i < got; ++i)
        {
            const auto l = scratchLeft[static_cast<std::size_t>(i)];
            const auto r = scratchRight[static_cast<std::size_t>(i)];
            left[static_cast<std::size_t>(writePos)] = l;
            right[static_cast<std::size_t>(writePos)] = r;
            writePos = (writePos + 1) & (kHistory - 1);
            anySound = anySound || std::fabs(l) > kSilence || std::fabs(r) > kSilence;
        }

        if (got < kPullBlock)
            break;
    }

    // Silence after silence draws the same flat line: skip the repaint.
    if (!anyAudio || (!anySound && showingSilence))
        return false;

    showingSilence = !anySound;
    repaint();
    return true;
}

void ScopeView::paintGrid(juce::Graphics& g, juce::Rectangle<float> area) const
{
    g.setColour(t::c(t::colour::kGridLine));

    if (currentMode == Mode::Spectrum)
    {
        for (const auto hz : { 100.0f, 1000.0f, 10000.0f })
        {
            const auto x = area.getX() + area.getWidth() * std::log(hz / kSpectrumLowHz) /
                                             std::log(kSpectrumHighHz / kSpectrumLowHz);
            g.drawVerticalLine(juce::roundToInt(x), area.getY(), area.getBottom());
        }

        for (int i = 1; i < 3; ++i)
            g.drawHorizontalLine(
                juce::roundToInt(area.getY() + area.getHeight() * static_cast<float>(i) / 3.0f),
                area.getX(),
                area.getRight());
        return;
    }

    if (currentMode == Mode::Phase)
    {
        g.drawVerticalLine(juce::roundToInt(area.getCentreX()), area.getY(), area.getBottom());
        g.drawHorizontalLine(juce::roundToInt(area.getCentreY()), area.getX(), area.getRight());
        return;
    }

    for (int i = 1; i < kDivisionsX; ++i)
        g.drawVerticalLine(
            juce::roundToInt(area.getX() + area.getWidth() * static_cast<float>(i) / kDivisionsX),
            area.getY(),
            area.getBottom());

    for (int i = 1; i < kDivisionsY; ++i)
        g.drawHorizontalLine(
            juce::roundToInt(area.getY() + area.getHeight() * static_cast<float>(i) / kDivisionsY),
            area.getX(),
            area.getRight());
}

juce::Path ScopeView::scopePath(juce::Rectangle<float> area) const
{
    const auto rate = tap != nullptr ? tap->sampleRate() : 48000.0;
    const auto shown = std::clamp(
        static_cast<int>(rate * static_cast<double>(kTimeChoicesMs[timeChoice]) * kDivisionsX / 1000.0),
        2,
        kHistory / 2);

    // Trigger: the newest rising zero crossing that leaves a full screen of samples after it.
    int start = shown - 1; // age of the leftmost sample
    if (triggered)
    {
        for (int age = shown; age < std::min(shown * 2, kHistory - 1); ++age)
            if (mono(age) <= 0.0f && mono(age - 1) > 0.0f)
            {
                start = age - 1;
                break;
            }
    }

    const auto unitsPerDiv = kAmpChoices[ampChoice];
    const auto yScale = area.getHeight() / (static_cast<float>(kDivisionsY) * unitsPerDiv);
    const auto columns = std::max(2, juce::roundToInt(area.getWidth()));
    const auto toY = [&](float v)
    { return std::clamp(area.getCentreY() - v * yScale, area.getY(), area.getBottom()); };

    juce::Path path;

    for (int column = 0; column < columns; ++column)
    {
        // Min and max of the samples under this column, so dense waveforms show their envelope
        // instead of aliasing into whichever sample a decimation happens to pick.
        const auto a0 = start - column * shown / columns;
        const auto a1 = std::max(a0 - std::max(1, shown / columns) + 1, start - shown + 1);
        auto lo = mono(a0);
        auto hi = lo;
        for (int age = a1; age < a0; ++age)
        {
            lo = std::min(lo, mono(age));
            hi = std::max(hi, mono(age));
        }

        const auto x =
            area.getX() + area.getWidth() * static_cast<float>(column) / static_cast<float>(columns - 1);

        if (column == 0)
            path.startNewSubPath(x, toY(lo));
        else
            path.lineTo(x, toY((column & 1) != 0 ? hi : lo));

        if (hi - lo > 1.0e-4f)
            path.lineTo(x, toY((column & 1) != 0 ? lo : hi));
    }

    return path;
}

juce::Path ScopeView::spectrumPath(juce::Rectangle<float> area)
{
    analysis.resize(static_cast<std::size_t>(spectrum.size()));
    for (int i = 0; i < spectrum.size(); ++i)
        analysis[static_cast<std::size_t>(i)] = mono(spectrum.size() - 1 - i);

    const auto db = spectrum.magnitudesDb(analysis);
    const auto rate = tap != nullptr ? tap->sampleRate() : 48000.0;
    const auto binHz = static_cast<float>(rate) / static_cast<float>(spectrum.size());
    const auto logSpan = std::log(kSpectrumHighHz / kSpectrumLowHz);

    juce::Path path;
    bool started = false;

    for (std::size_t bin = 1; bin < db.size(); ++bin)
    {
        const auto hz = static_cast<float>(bin) * binHz;
        if (hz < kSpectrumLowHz || hz > kSpectrumHighHz)
            continue;

        const auto x = area.getX() + area.getWidth() * std::log(hz / kSpectrumLowHz) / logSpan;
        const auto level = std::clamp(db[bin], kSpectrumFloorDb, 0.0f);
        const auto y = area.getY() + area.getHeight() * level / kSpectrumFloorDb;

        if (!started)
            path.startNewSubPath(x, y);
        else
            path.lineTo(x, y);
        started = true;
    }

    return path;
}

juce::Path ScopeView::phasePath(juce::Rectangle<float> area) const
{
    // Mid on the vertical axis, side on the horizontal: a mono signal is a vertical line.
    const auto scale = std::min(area.getWidth(), area.getHeight()) * 0.5f / (kAmpChoices[ampChoice] * 2.0f);
    const auto centre = area.getCentre();
    juce::Path path;

    for (int age = kPhaseSamples - 1; age >= 0; --age)
    {
        const auto index = static_cast<std::size_t>((writePos - 1 - age) & (kHistory - 1));
        const auto mid = (left[index] + right[index]) * 0.70710678f;
        const auto side = (left[index] - right[index]) * 0.70710678f;
        const juce::Point<float> p{ std::clamp(centre.x + side * scale, area.getX(), area.getRight()),
                                    std::clamp(centre.y - mid * scale, area.getY(), area.getBottom()) };

        if (age == kPhaseSamples - 1)
            path.startNewSubPath(p);
        else
            path.lineTo(p);
    }

    return path;
}

void ScopeView::paint(juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    paint::screen(g, area);

    const auto inner = area.reduced(3.0f);
    paintGrid(g, inner);

    juce::Graphics::ScopedSaveState const clip(g);
    g.reduceClipRegion(inner.toNearestInt());

    juce::Path path;
    switch (currentMode)
    {
    case Mode::Scope: path = scopePath(inner); break;
    case Mode::Spectrum: path = spectrumPath(inner); break;
    case Mode::Phase: path = phasePath(inner); break;
    }

    paint::glowStroke(g, path, t::c(t::colour::kAccent), t::stroke::kCrisp);
}

} // namespace relic::gui
