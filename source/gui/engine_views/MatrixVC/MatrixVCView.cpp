#include "MatrixVCView.h"

#include "MatrixVCLayout.h"
#include "components/PinMatrixGrid.h"
#include "panels/Panel.h"
#include "theme/Paint.h"
#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

#include <array>
#include <cmath>

namespace relic::gui
{

namespace t = tokens;
namespace S = layout::matrixvc::sources;
namespace F = layout::matrixvc::shaper;
namespace J = layout::matrixvc::stick;
namespace PP = layout::matrixvc::pinpage;

namespace
{

// Every control, with the parameter it binds to. Engine ids are spelled out rather than included,
// so the view never depends on engine code (ADR-018); tests/gui checks that each one resolves and
// that every Matrix VC parameter has a control.

constexpr std::array<ControlDef, 5> kOsc1{
    { { "mvc.osc1.pitch", "PITCH", "engine.matrixvc.osc1.pitch", 0.67f, 0 },
      { "mvc.osc1.shape", "SHAPE", "engine.matrixvc.osc1.shape", 0.5f, 0 },
      { "mvc.osc1.sine", "SINE", "engine.matrixvc.osc1.sineLevel", 0.0f, 0 },
      { "mvc.osc1.ramp", "RAMP", "engine.matrixvc.osc1.rampLevel", 0.8f, 0 },
      { "mvc.osc1.key", "KEY", "engine.matrixvc.osc1.keyTrack", 1.0f, 2 } }
};

constexpr std::array<ControlDef, 5> kOsc2{
    { { "mvc.osc2.pitch", "PITCH", "engine.matrixvc.osc2.pitch", 0.58f, 0 },
      { "mvc.osc2.shape", "SHAPE", "engine.matrixvc.osc2.shape", 0.5f, 0 },
      { "mvc.osc2.pulse", "PULSE", "engine.matrixvc.osc2.pulseLevel", 0.8f, 0 },
      { "mvc.osc2.triangle", "TRI", "engine.matrixvc.osc2.triangleLevel", 0.8f, 0 },
      { "mvc.osc2.key", "KEY", "engine.matrixvc.osc2.keyTrack", 1.0f, 2 } }
};

constexpr std::array<ControlDef, 5> kOsc3{
    { { "mvc.osc3.pitch", "PITCH", "engine.matrixvc.osc3.pitch", 0.17f, 0 },
      { "mvc.osc3.shape", "SHAPE", "engine.matrixvc.osc3.shape", 0.5f, 0 },
      { "mvc.osc3.pulse", "PULSE", "engine.matrixvc.osc3.pulseLevel", 0.8f, 0 },
      { "mvc.osc3.triangle", "TRI", "engine.matrixvc.osc3.triangleLevel", 0.8f, 0 },
      { "mvc.osc3.key", "KEY", "engine.matrixvc.osc3.keyTrack", 0.0f, 2 } }
};

constexpr std::array<ControlDef, 4> kSources{
    { { "mvc.instability", "DRIFT", "engine.matrixvc.osc.instability", 0.5f, 0 },
      { "mvc.noise.level", "NOISE", "engine.matrixvc.noise.level", 0.8f, 0 },
      { "mvc.noise.colour", "COLOUR", "engine.matrixvc.noise.colour", 0.5f, 0 },
      { "mvc.ring.level", "RING", "engine.matrixvc.ring.level", 0.8f, 0 } }
};

constexpr std::array<ControlDef, 2> kUnison{
    { { "mvc.unison.voices", "UNISON", "global.unison", 0.0f, 4 },
      { "mvc.unison.detune", "DETUNE", "global.unisonDetune", 0.35f, 0 } }
};

constexpr std::array<ControlDef, 5> kFilter{
    { { "mvc.filter.cutoff", "CUTOFF", "engine.matrixvc.filter.cutoff", 0.6f, 0 },
      { "mvc.filter.resonance", "RES", "engine.matrixvc.filter.resonance", 0.2f, 0 },
      { "mvc.filter.drive", "DRIVE", "engine.matrixvc.filter.drive", 0.3f, 0 },
      { "mvc.filter.level", "LEVEL", "engine.matrixvc.filter.level", 1.0f, 0 },
      { "mvc.filter.key", "KEY", "engine.matrixvc.filter.keyTrack", 0.5f, 0 } }
};

constexpr std::array<ControlDef, 4> kEnvTimes{
    { { "mvc.env.attack", "ATTACK", "engine.matrixvc.env.attack", 0.1f, 0 },
      { "mvc.env.on", "ON", "engine.matrixvc.env.on", 0.3f, 0 },
      { "mvc.env.decay", "DECAY", "engine.matrixvc.env.decay", 0.3f, 0 },
      { "mvc.env.off", "OFF", "engine.matrixvc.env.off", 0.3f, 0 } }
};

constexpr std::array<ControlDef, 3> kEnvLevels{
    { { "mvc.env.signal", "SIGNAL", "engine.matrixvc.env.signalLevel", 1.0f, 0 },
      { "mvc.env.trapezoid", "TRAP", "engine.matrixvc.env.trapezoidLevel", 1.0f, 0 },
      { "mvc.env.velocity", "VELOCITY", "engine.matrixvc.env.velocity", 0.0f, 0 } }
};

constexpr ControlDef kEnvMode{ "mvc.env.mode", "MODE", "engine.matrixvc.env.mode", 0.0f, 3 };

constexpr ControlDef kStickX{ "mvc.stick.x", "X", "engine.matrixvc.stick.x", 0.5f, 0 };
constexpr ControlDef kStickY{ "mvc.stick.y", "Y", "engine.matrixvc.stick.y", 0.5f, 0 };

const KnobLook kPlain{ S::kKnobRadius, {}, {} };
const KnobLook kBipolar{ S::kKnobRadius, {}, {}, true };

/** The left column: three oscillators, then the other sources and unison. */
class SourcesPanel final : public Panel
{
public:
    explicit SourcesPanel(ControlSet& set)
        : Panel(S::kPanel, "OSCILLATORS", S::kTitleY)
    {
        const std::array<const std::array<ControlDef, 5>*, 3> oscillators{ &kOsc1, &kOsc2, &kOsc3 };

        for (std::size_t row = 0; row < oscillators.size(); ++row)
        {
            const auto y = S::kOscRowY[row];
            const auto& defs = *oscillators[row];

            for (std::size_t i = 0; i < 4; ++i)
            {
                auto& k = knob(
                    set, defs[i], i == 1 ? kBipolar : kPlain, { S::kOscKnobX[i], y }, y + S::kCaptionOffset);
                if (i == 0)
                    rowControls[row] = &k;
            }

            led(set, defs[4], { S::kKeyX, y + S::kLedOffset }, true);
        }

        for (std::size_t i = 0; i < kSources.size(); ++i)
        {
            auto& k = knob(set,
                           kSources[i],
                           i == 2 ? kBipolar : kPlain,
                           { S::kSourcesX[i], S::kSourcesY },
                           S::kSourcesY + S::kCaptionOffset);
            if (i == 0)
                sourcesControl = &k;
        }

        for (std::size_t i = 0; i < kUnison.size(); ++i)
        {
            auto& k = knob(
                set, kUnison[i], kPlain, { S::kUnisonX[i], S::kSourcesY }, S::kSourcesY + S::kCaptionOffset);
            if (i == 0)
                unisonControl = &k;
        }
    }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        static constexpr std::array<const char*, 3> kNames{ "OSC 1", "OSC 2", "OSC 3" };

        for (std::size_t row = 0; row < kNames.size(); ++row)
            label(g,
                  kNames[row],
                  { S::kOscNameX, S::kOscRowY[row] },
                  TextStyle::Small,
                  following(*rowControls[row], t::c(t::colour::kText)),
                  juce::Justification::centred,
                  2 * (S::kOscKnobX[0] - S::kKnobRadius - S::kOscNameX));

        group(g, "SOURCES", S::kSourcesX[0], S::kSourcesX[3], sourcesControl);
        group(g, "UNISON", S::kUnisonX[0], S::kUnisonX[1], unisonControl);
    }

private:
    void
    group(juce::Graphics& g, const char* name, int firstX, int lastX, const juce::Component* control) const
    {
        const auto left = firstX - S::kGroupMargin;
        const auto right = lastX + S::kGroupMargin;
        label(g,
              name,
              { (left + right) / 2, S::kSourcesY + S::kGroupOffset },
              TextStyle::Small,
              following(*control, t::c(t::colour::kTextDim)),
              juce::Justification::centred,
              right - left);
        g.setColour(t::c(t::colour::kPlateBorder));
        g.drawHorizontalLine(S::kSourcesY + S::kGroupRuleOffset - getY(),
                             static_cast<float>(left - getX()),
                             static_cast<float>(right - getX()));
    }

    std::array<const juce::Component*, 3> rowControls{};
    const juce::Component* sourcesControl = nullptr;
    const juce::Component* unisonControl = nullptr;
};

/** The right column: the diode filter, then the trapezoid envelope. */
class ShaperPanel final : public Panel
{
public:
    explicit ShaperPanel(ControlSet& set)
        : Panel(F::kPanel, "FILTER", F::kTitleY)
    {
        for (std::size_t i = 0; i < kFilter.size(); ++i)
            knob(set, kFilter[i], kPlain, { F::kFilterX[i], F::kFilterY }, F::kFilterY + F::kCaptionOffset);

        for (std::size_t i = 0; i < kEnvTimes.size(); ++i)
        {
            auto& k = knob(set,
                           kEnvTimes[i],
                           kPlain,
                           { F::kTimeX[i], F::kEnvelopeY[0] },
                           F::kEnvelopeY[0] + F::kCaptionOffset);
            if (i == 0)
                envelopeControl = &k;
        }

        for (std::size_t i = 0; i < kEnvLevels.size(); ++i)
            knob(set,
                 kEnvLevels[i],
                 kPlain,
                 { F::kLevelX[i], F::kEnvelopeY[1] },
                 F::kEnvelopeY[1] + F::kCaptionOffset);

        mode = &choice(set, kEnvMode, "Single", F::kMode, TextStyle::Small);
    }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        const auto left = F::kTimeX[0] - S::kGroupMargin;
        const auto right = F::kFilterX[4] + S::kGroupMargin;
        label(g,
              "TRAPEZOID ENVELOPE",
              { (left + right) / 2, F::kEnvelopeHeadingY },
              TextStyle::Small,
              following(*envelopeControl, t::c(t::colour::kTextDim)),
              juce::Justification::centred,
              right - left);
        g.setColour(t::c(t::colour::kPlateBorder));
        g.drawHorizontalLine(F::kEnvelopeRuleY - getY(),
                             static_cast<float>(left - getX()),
                             static_cast<float>(right - getX()));

        label(g,
              "MODE",
              { (F::kMode.x + F::kMode.x + F::kMode.w) / 2, F::kModeCaptionY },
              TextStyle::Caption,
              following(*mode, t::c(t::colour::kText)),
              juce::Justification::centred,
              F::kMode.w);
    }

private:
    const juce::Component* envelopeControl = nullptr;
    const juce::Component* mode = nullptr;
};

} // namespace

/** The joystick: a screen with the stick's position as a glowing dot, dragged to move both axes,
    over two knobs that show and set each axis on its own. One drag is one gesture on each. */
class StickPad final : public juce::Component
{
public:
    StickPad(RotaryKnob& xKnob, RotaryKnob& yKnob)
        : x(xKnob)
        , y(yKnob)
    {
        setTitle("Joystick");
        setDescription("Drag to move the joystick's X and Y together.");
    }

    void poll()
    {
        const auto now = std::pair{ x.binding().value(), y.binding().value() };
        if (now != shown)
        {
            shown = now;
            repaint();
        }

        setEnabled(x.binding().isBound() && y.binding().isBound());
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        paint::screen(g, bounds);

        const auto grid = t::c(t::colour::kGridLine);
        g.setColour(grid);
        g.drawHorizontalLine(juce::roundToInt(bounds.getCentreY()), bounds.getX(), bounds.getRight());
        g.drawVerticalLine(juce::roundToInt(bounds.getCentreX()), bounds.getY(), bounds.getBottom());

        const auto dot = position(x.binding().value(), y.binding().value());
        const auto colour = t::c(t::colour::kAccent).withAlpha(isEnabled() ? 1.0f : t::alpha::kUnbound);

        juce::Path line;
        line.startNewSubPath(bounds.getCentre());
        line.lineTo(dot);
        paint::glowStroke(
            g, line, colour.withAlpha(t::alpha::kTrackDim * colour.getFloatAlpha()), t::stroke::kHairline);

        g.setColour(colour.withAlpha(t::alpha::kGlow * colour.getFloatAlpha()));
        g.fillEllipse(juce::Rectangle<float>{ 2.0f * J::kGlowRadius, 2.0f * J::kGlowRadius }.withCentre(dot));
        g.setColour(colour);
        g.fillEllipse(juce::Rectangle<float>{ 2.0f * J::kDotRadius, 2.0f * J::kDotRadius }.withCentre(dot));
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        if (!isEnabled())
            return;

        x.binding().begin();
        y.binding().begin();
        moveTo(e.position);
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (isEnabled())
            moveTo(e.position);
    }

    void mouseUp(const juce::MouseEvent&) override
    {
        if (!isEnabled())
            return;

        x.binding().end();
        y.binding().end();
    }

    /** The normalised values for a point in the pad: left to right is X, bottom to top is Y. */
    [[nodiscard]] std::pair<float, float> valuesAt(juce::Point<float> p) const
    {
        const auto inner = getLocalBounds().toFloat().reduced(J::kDotRadius);
        return { std::clamp((p.x - inner.getX()) / inner.getWidth(), 0.0f, 1.0f),
                 std::clamp((inner.getBottom() - p.y) / inner.getHeight(), 0.0f, 1.0f) };
    }

private:
    [[nodiscard]] juce::Point<float> position(float nx, float ny) const
    {
        const auto inner = getLocalBounds().toFloat().reduced(J::kDotRadius);
        return { inner.getX() + nx * inner.getWidth(), inner.getBottom() - ny * inner.getHeight() };
    }

    void moveTo(juce::Point<float> p)
    {
        const auto [nx, ny] = valuesAt(p);
        x.binding().set(nx);
        y.binding().set(ny);
        poll();
    }

    RotaryKnob& x;
    RotaryKnob& y;
    std::pair<float, float> shown{ -1.0f, -1.0f };
};

namespace
{

/** The filter display's place: the joystick, which in the original moves two voltages at once. */
class StickPanel final : public Panel
{
public:
    explicit StickPanel(ControlSet& set)
        : Panel(J::kPanel, {}, 0, false)
    {
        const KnobLook look{ J::kKnobRadius, {}, {}, true, true, true };
        auto& kx = knob(set, kStickX, look, J::kX, J::kX.y + J::kCaptionOffset);
        auto& ky = knob(set, kStickY, look, J::kY, J::kY.y + J::kCaptionOffset);
        pad = &own(std::make_unique<StickPad>(kx, ky));
        pad->setBounds(J::kPad.in(box()));
        addAndMakeVisible(*pad);
    }

    [[nodiscard]] StickPad* stickPad() const noexcept { return pad; }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        paint::screen(g, getLocalBounds().toFloat());
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(g,
                           "JOYSTICK",
                           J::kTitle.in(box()).toFloat(),
                           RelicLookAndFeel::fontFor(*this, TextStyle::DisplayTitle),
                           t::type::kTitleTracking,
                           juce::Justification::centredLeft);
    }

private:
    StickPad* pad = nullptr;
};

/** The engine page: the pin matrix, a readout of the pin under the pointer, and CLOSE. */
class PinPage final : public Panel
{
public:
    PinPage(ControlSet& set, PinAccess* pins, juce::UndoManager* undo, std::function<void()> onClose)
        : Panel(PP::kBox, {}, 0, true)
    {
        // Read before the move: the order arguments are initialised in is unspecified.
        const auto closable = static_cast<bool>(onClose);
        liveAction<PlateButton>(set,
                                "mvc.pins.close",
                                PP::kClose,
                                closable,
                                std::move(onClose),
                                juce::String("CLOSE"),
                                TextStyle::Small);

        if (pins != nullptr)
        {
            grid = &own(std::make_unique<PinMatrixGrid>(*pins, undo));
            grid->setLabelSizes(PP::kRowLabelWidth, PP::kColumnLabelHeight);
            grid->setBounds(PP::kGrid.in(box()));
            grid->onDescribe = [this](const juce::String& text)
            {
                readout = text;
                repaint(PP::kReadout.in(box()));
            };
            addAndMakeVisible(*grid);
        }

        setTitle("Pin matrix");
    }

    [[nodiscard]] PinMatrixGrid* pinGrid() const noexcept { return grid; }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(g,
                           "PIN MATRIX",
                           PP::kTitle.in(box()).toFloat(),
                           RelicLookAndFeel::fontFor(*this, TextStyle::PanelTitle),
                           t::type::kTitleTracking,
                           juce::Justification::centredLeft);

        const auto readoutArea = PP::kReadout.in(box()).toFloat();
        g.setColour(t::c(t::colour::kTextDim));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Readout) });
        g.drawText(grid != nullptr ? readout
                                   : juce::String{ "No engine is running, so there are no pins to show." },
                   readoutArea,
                   juce::Justification::centredRight,
                   true);
    }

private:
    PinMatrixGrid* grid = nullptr;
    juce::String readout;
};

} // namespace

std::vector<std::unique_ptr<juce::Component>> MatrixVCView::build(EngineViewContext& context)
{
    std::vector<std::unique_ptr<juce::Component>> panels;
    panels.push_back(std::make_unique<SourcesPanel>(context.controls));
    panels.push_back(std::make_unique<ShaperPanel>(context.controls));

    auto stickPanel = std::make_unique<StickPanel>(context.controls);
    stick = stickPanel->stickPad();
    panels.push_back(std::move(stickPanel));

    auto pinPage = std::make_unique<PinPage>(context.controls, context.pins, context.undo, context.closePage);
    pinGrid = pinPage->pinGrid();
    page = std::move(pinPage);

    return panels;
}

void MatrixVCView::poll()
{
    if (stick != nullptr)
        stick->poll();
    if (pinGrid != nullptr)
        pinGrid->poll();
}

RELIC_REGISTER_ENGINE_VIEW("matrixvc", MatrixVCView)

} // namespace relic::gui
