#include "SixteenStepsView.h"

#include "SixteenStepsLayout.h"
#include "components/PinMatrixGrid.h"
#include "components/StepPatternEditor.h"
#include "core/params/ParamSpec.h"
#include "panels/Panel.h"
#include "theme/Paint.h"
#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

#include <array>
#include <cmath>

namespace relic::gui
{

namespace t = tokens;
namespace S = layout::sixteensteps::sources;
namespace F = layout::sixteensteps::shaper;
namespace Q = layout::sixteensteps::sequencer;
namespace EP = layout::sixteensteps::enginepage;

namespace
{

// Every control, with the parameter it binds to. Engine ids are spelled out rather than included,
// so the view never depends on engine code (ADR-018); tests/gui checks that each one resolves and
// that every Sixteen Steps parameter has exactly one control.

constexpr std::array<ControlDef, 5> kOsc1{
    { { "ss.osc1.pitch", "PITCH", "engine.sixteensteps.osc1.pitch", 0.67f, 0 },
      { "ss.osc1.saw", "SAW", "engine.sixteensteps.osc1.sawLevel", 0.8f, 0 },
      { "ss.osc1.pulse", "PULSE", "engine.sixteensteps.osc1.pulseLevel", 0.0f, 0 },
      { "ss.osc1.width", "WIDTH", "engine.sixteensteps.osc1.width", 0.5f, 0 },
      { "ss.osc1.key", "KEY", "engine.sixteensteps.osc1.keyTrack", 1.0f, 2 } }
};

constexpr std::array<ControlDef, 5> kOsc2{
    { { "ss.osc2.pitch", "PITCH", "engine.sixteensteps.osc2.pitch", 0.67f, 0 },
      { "ss.osc2.saw", "SAW", "engine.sixteensteps.osc2.sawLevel", 0.0f, 0 },
      { "ss.osc2.pulse", "PULSE", "engine.sixteensteps.osc2.pulseLevel", 0.8f, 0 },
      { "ss.osc2.width", "WIDTH", "engine.sixteensteps.osc2.width", 0.5f, 0 },
      { "ss.osc2.key", "KEY", "engine.sixteensteps.osc2.keyTrack", 1.0f, 2 } }
};

constexpr ControlDef kOsc2Sync{ "ss.osc2.sync", "SYNC", "engine.sixteensteps.osc2.sync", 0.0f, 2 };

constexpr std::array<ControlDef, 4> kOsc3{
    { { "ss.osc3.pitch", "PITCH", "engine.sixteensteps.osc3.pitch", 0.17f, 0 },
      { "ss.osc3.triangle", "TRI", "engine.sixteensteps.osc3.triangleLevel", 0.8f, 0 },
      { "ss.osc3.sine", "SINE", "engine.sixteensteps.osc3.sineLevel", 0.0f, 0 },
      { "ss.osc3.key", "KEY", "engine.sixteensteps.osc3.keyTrack", 0.0f, 2 } }
};

constexpr std::array<ControlDef, 3> kSources{
    { { "ss.noise.level", "NOISE", "engine.sixteensteps.noise.level", 0.8f, 0 },
      { "ss.noise.colour", "COLOUR", "engine.sixteensteps.noise.colour", 0.5f, 0 },
      { "ss.ring.level", "RING", "engine.sixteensteps.ring.level", 0.8f, 0 } }
};

constexpr ControlDef kHoldRate{ "ss.hold.rate", "RATE", "engine.sixteensteps.hold.rate", 0.5f, 0 };
constexpr ControlDef kHoldClock{ "ss.hold.clock", "STEP", "engine.sixteensteps.hold.clock", 0.0f, 2 };

constexpr std::array<ControlDef, 5> kFilter{
    { { "ss.filter.cutoff", "CUTOFF", "engine.sixteensteps.filter.cutoff", 0.55f, 0 },
      { "ss.filter.resonance", "RES", "engine.sixteensteps.filter.resonance", 0.2f, 0 },
      { "ss.filter.drive", "DRIVE", "engine.sixteensteps.filter.drive", 0.3f, 0 },
      { "ss.filter.level", "LEVEL", "engine.sixteensteps.filter.level", 1.0f, 0 },
      { "ss.filter.key", "KEY", "engine.sixteensteps.filter.keyTrack", 0.5f, 0 } }
};

constexpr std::array<ControlDef, 4> kEnv1{
    { { "ss.env1.attack", "ATTACK", "engine.sixteensteps.env1.attack", 0.1f, 0 },
      { "ss.env1.decay", "DECAY", "engine.sixteensteps.env1.decay", 0.3f, 0 },
      { "ss.env1.sustain", "SUSTAIN", "engine.sixteensteps.env1.sustain", 0.8f, 0 },
      { "ss.env1.release", "RELEASE", "engine.sixteensteps.env1.release", 0.3f, 0 } }
};

constexpr std::array<ControlDef, 4> kEnv2{
    { { "ss.env2.attack", "ATTACK", "engine.sixteensteps.env2.attack", 0.1f, 0 },
      { "ss.env2.decay", "DECAY", "engine.sixteensteps.env2.decay", 0.4f, 0 },
      { "ss.env2.sustain", "SUSTAIN", "engine.sixteensteps.env2.sustain", 0.0f, 0 },
      { "ss.env2.release", "RELEASE", "engine.sixteensteps.env2.release", 0.4f, 0 } }
};

constexpr ControlDef kAmpGain{ "ss.amp.gain", "GAIN", "engine.sixteensteps.amp.gain", 0.0f, 0 };
constexpr ControlDef kAmpVelocity{ "ss.amp.velocity", "VEL", "engine.sixteensteps.amp.velocity", 0.0f, 0 };

constexpr ControlDef kSeqRate{ "ss.seq.rate", "RATE", "engine.sixteensteps.seq.rate", 0.5f, 0 };
constexpr ControlDef kSeqLength{ "ss.seq.length", "LENGTH", "engine.sixteensteps.seq.length", 1.0f, 16 };
constexpr ControlDef kSeqGate{ "ss.seq.gateLength", "GATE", "engine.sixteensteps.seq.gateLength", 0.5f, 0 };
constexpr ControlDef kSeqSlew{ "ss.seq.slew", "SLEW", "engine.sixteensteps.seq.slew", 0.0f, 0 };

constexpr ControlDef kSeqRun{ "ss.seq.run", "RUN", "engine.sixteensteps.seq.run", 1.0f, 2 };
constexpr ControlDef kSeqSync{ "ss.seq.sync", "TEMPO", "engine.sixteensteps.seq.sync", 1.0f, 2 };
constexpr ControlDef kSeqDivision{
    "ss.seq.division", "DIVISION", "engine.sixteensteps.seq.division", 0.6f, 6
};
constexpr ControlDef kSeqDirection{
    "ss.seq.direction", "DIRECTION", "engine.sixteensteps.seq.direction", 0.0f, 4
};
constexpr ControlDef kSeqQuantize{ "ss.seq.quantize", "QUANT", "engine.sixteensteps.seq.quantize", 1.0f, 2 };
constexpr ControlDef kSeqGating{
    "ss.seq.gatesEnvelopes", "GATING", "engine.sixteensteps.seq.gatesEnvelopes", 0.0f, 2
};
constexpr ControlDef kSeqKeyReset{ "ss.seq.keyReset", "RESET", "engine.sixteensteps.seq.keyReset", 1.0f, 2 };

/** The pattern's lanes, in the engine's order (SixteenStepsParams.h, Lane). */
constexpr int kLaneA = 0;
constexpr int kGateLane = 3;

/** Row A through a full pin is four octaves, quantized to 1/48: one unit per semitone
    (docs/DSP_NOTES/SixteenSteps.md, "The pin matrix"). */
constexpr float kSemitonesPerUnit = 48.0f;

/** Row A's lane shows two octaves either side, with a guide every octave, and is twice as tall as
    rows B and C: drawn with the mouse, a semitone is then a few pixels, not one. The keys and the
    wheel still reach the full four octaves. */
constexpr float kLaneARange = 24.0f / kSemitonesPerUnit;
constexpr float kLaneAGuides = 12.0f / kSemitonesPerUnit;
constexpr float kLaneAWeight = 2.0f;

juce::String semitones(float value)
{
    const auto st = value * kSemitonesPerUnit;
    const auto whole = std::abs(st - std::round(st)) < 0.05f;
    const auto text = juce::String(st, whole ? 0 : 1);
    return (st > 0.05f ? "+" : "") + text +
           (std::abs(std::abs(st) - 1.0f) < 0.05f ? " semitone" : " semitones");
}

const KnobLook kPlain{ S::kKnobRadius, {}, {} };

/** The left column: three oscillators, then noise, the ring modulator and the sample-and-hold. */
class SourcesPanel final : public Panel
{
public:
    explicit SourcesPanel(ControlSet& set)
        : Panel(S::kPanel, "OSCILLATORS", S::kTitleY)
    {
        oscRow(set, 0, kOsc1.data(), 4, kOsc1[4]);
        oscRow(set, 1, kOsc2.data(), 4, kOsc2[4]);
        led(set, kOsc2Sync, { S::kLedX, S::kOscRowY[1] + S::kSyncOffset }, true);
        oscRow(set, 2, kOsc3.data(), 3, kOsc3[3]);

        for (std::size_t i = 0; i < kSources.size(); ++i)
        {
            auto& k = knob(set,
                           kSources[i],
                           kPlain,
                           { S::kSourcesX[i], S::kSourcesY },
                           S::kSourcesY + S::kCaptionOffset);
            if (i == 0)
                sourcesControl = &k;
        }

        holdControl =
            &knob(set, kHoldRate, kPlain, { S::kHoldX, S::kSourcesY }, S::kSourcesY + S::kCaptionOffset);
        led(set, kHoldClock, { S::kHoldClockX, S::kSourcesY + S::kLedOffset }, true);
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

        group(g, "SOURCES", S::kSourcesX[0], S::kSourcesX[2], sourcesControl);
        group(g, "SAMPLE & HOLD", S::kHoldX, S::kHoldClockX, holdControl);
    }

private:
    void oscRow(
        ControlSet& set, std::size_t row, const ControlDef* knobs, std::size_t count, const ControlDef& key)
    {
        const auto y = S::kOscRowY[row];
        for (std::size_t i = 0; i < count; ++i)
        {
            auto& k = knob(set, knobs[i], kPlain, { S::kOscKnobX[i], y }, y + S::kCaptionOffset);
            if (i == 0)
                rowControls[row] = &k;
        }
        led(set, key, { S::kLedX, y + S::kKeyOffset }, true);
    }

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
    const juce::Component* holdControl = nullptr;
};

/** The right column: the ladder filter, then the two envelopes with the amplifier beside them. */
class ShaperPanel final : public Panel
{
public:
    explicit ShaperPanel(ControlSet& set)
        : Panel(F::kPanel, "FILTER", F::kTitleY)
    {
        for (std::size_t i = 0; i < kFilter.size(); ++i)
            knob(set, kFilter[i], kPlain, { F::kFilterX[i], F::kFilterY }, F::kFilterY + F::kCaptionOffset);

        const std::array<const std::array<ControlDef, 4>*, 2> envelopes{ &kEnv1, &kEnv2 };
        for (std::size_t row = 0; row < envelopes.size(); ++row)
        {
            const auto y = F::kEnvelopeY[row];
            for (std::size_t i = 0; i < 4; ++i)
            {
                auto& k = knob(set, (*envelopes[row])[i], kPlain, { F::kTimeX[i], y }, y + F::kCaptionOffset);
                if (i == 0)
                    envelopeControls[row] = &k;
            }
        }

        ampControl = &knob(
            set, kAmpGain, kPlain, { F::kAmpX, F::kEnvelopeY[0] }, F::kEnvelopeY[0] + F::kCaptionOffset);
        knob(set, kAmpVelocity, kPlain, { F::kAmpX, F::kEnvelopeY[1] }, F::kEnvelopeY[1] + F::kCaptionOffset);
    }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        heading(g, "ENVELOPES", F::kTimeX[0], F::kTimeX[3], envelopeControls[0]);
        heading(g, "AMP", F::kAmpX, F::kAmpX, ampControl);

        // "ENV 1" and "ENV 2" turned up the left edge, beside their rows.
        static constexpr std::array<const char*, 2> kNames{ "ENV 1", "ENV 2" };
        const auto font = RelicLookAndFeel::fontFor(*this, TextStyle::Caption);
        for (std::size_t row = 0; row < kNames.size(); ++row)
        {
            const juce::Graphics::ScopedSaveState state(g);
            const auto cx = static_cast<float>(F::kEnvelopeNameX - getX());
            const auto cy = static_cast<float>(F::kEnvelopeY[row] - getY());
            g.addTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi, cx, cy));
            g.setColour(following(*envelopeControls[row], t::c(t::colour::kText)));
            g.setFont(juce::Font{ font });
            const auto half = static_cast<float>(2 * F::kKnobRadius);
            g.drawText(kNames[row],
                       juce::Rectangle<float>{ cx - half, cy - half * 0.5f, 2.0f * half, half },
                       juce::Justification::centred,
                       false);
        }
    }

private:
    void
    heading(juce::Graphics& g, const char* name, int firstX, int lastX, const juce::Component* control) const
    {
        const auto left = firstX - F::kGroupMargin;
        const auto right = lastX + F::kGroupMargin;
        label(g,
              name,
              { (left + right) / 2, F::kHeadingY },
              TextStyle::Small,
              following(*control, t::c(t::colour::kTextDim)),
              juce::Justification::centred,
              right - left);
        g.setColour(t::c(t::colour::kPlateBorder));
        g.drawHorizontalLine(
            F::kRuleY - getY(), static_cast<float>(left - getX()), static_cast<float>(right - getX()));
    }

    std::array<const juce::Component*, 2> envelopeControls{};
    const juce::Component* ampControl = nullptr;
};

} // namespace

/** The display's place: row A of the pattern as bars, the gate row as dots under them, the steps
    past the length faint. Read-only: the pattern is edited on the engine page. */
class PatternOverview final : public juce::Component
{
public:
    explicit PatternOverview(PinAccess* patternToShow)
        : pattern(patternToShow)
    {
        setTitle("Pattern overview");
        setDescription("Row A of the step pattern and its gates. Edit them on the engine page's STEPS tab.");
        setInterceptsMouseClicks(false, false);
    }

    void poll(int activeLength)
    {
        const auto version = pattern != nullptr ? pattern->version() : 0;
        if (version != shownVersion || activeLength != shownLength)
        {
            shownVersion = version;
            shownLength = activeLength;
            repaint();
        }
    }

    void paint(juce::Graphics& g) override
    {
        const auto bounds = getLocalBounds().toFloat();
        paint::screen(g, bounds);

        if (pattern == nullptr || pattern->columns() <= 0)
            return;

        const auto steps = pattern->columns();
        const auto w = bounds.getWidth() / static_cast<float>(steps);
        const auto bars = bounds.withTrimmedBottom(Q::kGateRowHeight);
        const auto accent = t::c(t::colour::kAccent);

        g.setColour(t::c(t::colour::kGridLine));
        g.drawHorizontalLine(juce::roundToInt(bars.getCentreY()), bars.getX(), bars.getRight());

        for (int s = 0; s < steps; ++s)
        {
            const auto faint = shownLength > 0 && s >= shownLength;
            const auto colour = accent.withAlpha(faint ? t::steps::kBeyondAlpha : t::steps::kBarAlpha);
            const auto x = bars.getX() + w * static_cast<float>(s);
            const auto value = pattern->pin(kLaneA, s);
            const auto centre = bars.getCentreY();
            const auto tip = centre - value * 0.5f * bars.getHeight();

            g.setColour(colour);
            g.fillRect(juce::Rectangle<float>::leftTopRightBottom(
                x + 1.0f, std::min(centre, tip) - 0.5f, x + w - 1.0f, std::max(centre, tip) + 0.5f));

            if (pattern->rows() > kGateLane && pattern->pin(kGateLane, s) > 0.5f)
                g.fillEllipse(juce::Rectangle<float>{ 2.0f * Q::kGateDot, 2.0f * Q::kGateDot }.withCentre(
                    { x + 0.5f * w, bounds.getBottom() - 0.5f * Q::kGateRowHeight }));
        }
    }

private:
    PinAccess* pattern;
    std::uint64_t shownVersion = 0;
    int shownLength = -1;
};

namespace
{

/** The display's place: the overview, and the four sequencer knobs a performer reaches for. */
class SequencerPanel final : public Panel
{
public:
    SequencerPanel(ControlSet& set, PinAccess* pattern)
        : Panel(Q::kPanel, {}, 0, false)
    {
        const KnobLook look{ Q::kKnobRadius, {}, {}, false, true, true };
        knob(set, kSeqRate, look, Q::kRate, Q::kRate.y + Q::kCaptionOffset);
        length = &knob(set, kSeqLength, look, Q::kLength, Q::kLength.y + Q::kCaptionOffset);
        knob(set, kSeqGate, look, Q::kGate, Q::kGate.y + Q::kCaptionOffset);
        knob(set, kSeqSlew, look, Q::kSlew, Q::kSlew.y + Q::kCaptionOffset);

        view = &own(std::make_unique<PatternOverview>(pattern));
        view->setBounds(Q::kScreen.in(box()));
        addAndMakeVisible(*view);
    }

    [[nodiscard]] PatternOverview* overview() const noexcept { return view; }

    [[nodiscard]] RotaryKnob* lengthKnob() const noexcept { return length; }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        paint::screen(g, getLocalBounds().toFloat());
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(g,
                           "SEQUENCER",
                           Q::kTitle.in(box()).toFloat(),
                           RelicLookAndFeel::fontFor(*this, TextStyle::DisplayTitle),
                           t::type::kTitleTracking,
                           juce::Justification::centredLeft);
    }

private:
    PatternOverview* view = nullptr;
    RotaryKnob* length = nullptr;
};

} // namespace

/** The engine page: PINS (the patch matrix) and STEPS (the pattern and the sequencer's switches),
    a readout of the pin or step under the pointer, and CLOSE. */
class SixteenStepsPage final : public Panel
{
public:
    SixteenStepsPage(ControlSet& set,
                     PinAccess* pins,
                     PinAccess* pattern,
                     juce::UndoManager* undo,
                     std::function<void()> onClose)
        : Panel(EP::kBox, {}, 0, true)
    {
        // Read before the move: the order arguments are initialised in is unspecified.
        const auto closable = static_cast<bool>(onClose);
        liveAction<PlateButton>(set,
                                "ss.page.close",
                                EP::kClose,
                                closable,
                                std::move(onClose),
                                juce::String("CLOSE"),
                                TextStyle::Small);

        pinsTab = &liveAction<PlateButton>(
            set,
            "ss.page.pins",
            EP::kPinsTab,
            true,
            [this] { showSteps(false); },
            juce::String("PINS"),
            TextStyle::Small);
        stepsTab = &liveAction<PlateButton>(
            set,
            "ss.page.steps",
            EP::kStepsTab,
            true,
            [this] { showSteps(true); },
            juce::String("STEPS"),
            TextStyle::Small);

        if (pins != nullptr)
        {
            grid = &own(std::make_unique<PinMatrixGrid>(*pins, undo));
            grid->setLabelSizes(EP::kRowLabelWidth, EP::kColumnLabelHeight);
            grid->setBounds(EP::kPinGrid.in(box()));
            grid->onDescribe = [this](const juce::String& text) { setReadout(text); };
            addAndMakeVisible(*grid);
        }

        if (pattern != nullptr)
        {
            editor = &own(std::make_unique<StepPatternEditor>(*pattern, undo));
            editor->setBounds(EP::kSteps.in(box()));
            editor->setLabelWidth(EP::kLaneLabelWidth);
            editor->setLaneKind(kGateLane, StepPatternEditor::LaneKind::Gate);
            editor->setLaneSnap(kLaneA, 1.0f / kSemitonesPerUnit);
            editor->setLaneRange(kLaneA, kLaneARange);
            editor->setLaneGuides(kLaneA, kLaneAGuides);
            editor->setLaneWeight(kLaneA, kLaneAWeight);
            editor->setLaneFormatter(kLaneA, semitones);
            editor->onDescribe = [this](const juce::String& text) { setReadout(text); };
            addChildComponent(*editor);
        }

        const auto y = EP::kSwitchY;
        switches.push_back(&led(set, kSeqRun, { EP::kRunX, y }, true));
        switches.push_back(&led(set, kSeqSync, { EP::kTempoX, y }, true));
        switches.push_back(&choice(set, kSeqDivision, "1/16", EP::kDivision, TextStyle::Small));
        switches.push_back(&choice(set, kSeqDirection, "Forward", EP::kDirection, TextStyle::Small));
        switches.push_back(&led(set, kSeqQuantize, { EP::kQuantizeX, y }, true));
        switches.push_back(&led(set, kSeqGating, { EP::kGatingX, y }, true));
        switches.push_back(&led(set, kSeqKeyReset, { EP::kResetX, y }, true));

        setTitle("Sixteen Steps");
        showSteps(false);
    }

    [[nodiscard]] PinMatrixGrid* pinGrid() const noexcept { return grid; }

    [[nodiscard]] StepPatternEditor* stepEditor() const noexcept { return editor; }

    [[nodiscard]] bool stepsShown() const noexcept { return steps; }

    void showSteps(bool show)
    {
        steps = show;
        if (grid != nullptr)
            grid->setVisible(!show);
        if (editor != nullptr)
            editor->setVisible(show);
        for (auto* control : switches)
            control->setVisible(show);

        pinsTab->setToggleState(!show, juce::dontSendNotification);
        stepsTab->setToggleState(show, juce::dontSendNotification);
        readout.clear();
        repaint();
    }

protected:
    void paintDecorations(juce::Graphics& g) override
    {
        g.setColour(t::c(t::colour::kText));
        paint::trackedText(g,
                           steps ? "STEP PATTERN" : "PIN MATRIX",
                           EP::kTitle.in(box()).toFloat(),
                           RelicLookAndFeel::fontFor(*this, TextStyle::PanelTitle),
                           t::type::kTitleTracking,
                           juce::Justification::centredLeft);

        auto* const shown = steps ? static_cast<juce::Component*>(editor) : grid;
        g.setColour(t::c(t::colour::kTextDim));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Readout) });
        g.drawText(shown != nullptr ? readout
                                    : juce::String{ "No engine is running, so there is nothing to show." },
                   EP::kReadout.in(box()).toFloat(),
                   juce::Justification::centredRight,
                   true);

        if (!steps)
            return;

        const auto left = EP::kRunX - EP::kGroupMargin;
        const auto right = EP::kResetX + EP::kGroupMargin;
        label(g,
              "SEQUENCER",
              { (left + right) / 2, EP::kHeadingY },
              TextStyle::Small,
              t::c(t::colour::kTextDim),
              juce::Justification::centred,
              right - left);
        g.setColour(t::c(t::colour::kPlateBorder));
        g.drawHorizontalLine(
            EP::kRuleY - getY(), static_cast<float>(left - getX()), static_cast<float>(right - getX()));

        for (const auto& [where, caption] :
             { std::pair{ EP::kDivision, "DIVISION" }, std::pair{ EP::kDirection, "DIRECTION" } })
            label(g,
                  caption,
                  { where.x + where.w / 2, EP::kMenuCaptionY },
                  TextStyle::Caption,
                  t::c(t::colour::kText),
                  juce::Justification::centred,
                  where.w);

        g.setColour(t::c(t::colour::kTextDim));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Small) });
        g.drawText("Drag to draw. Row A snaps to semitones; hold shift for between. Double-click resets a "
                   "step. Click a gate to rest it.",
                   EP::kHint.in(box()).toFloat(),
                   juce::Justification::centred,
                   true);
    }

private:
    void setReadout(const juce::String& text)
    {
        readout = text;
        repaint(EP::kReadout.in(box()));
    }

    PinMatrixGrid* grid = nullptr;
    StepPatternEditor* editor = nullptr;
    PlateButton* pinsTab = nullptr;
    PlateButton* stepsTab = nullptr;
    std::vector<juce::Component*> switches;
    juce::String readout;
    bool steps = false;
};

std::vector<std::unique_ptr<juce::Component>> SixteenStepsView::build(EngineViewContext& context)
{
    std::vector<std::unique_ptr<juce::Component>> panels;
    panels.push_back(std::make_unique<SourcesPanel>(context.controls));
    panels.push_back(std::make_unique<ShaperPanel>(context.controls));

    auto sequencer = std::make_unique<SequencerPanel>(context.controls, context.steps);
    overview = sequencer->overview();
    lengthKnob = sequencer->lengthKnob();
    panels.push_back(std::move(sequencer));

    auto enginePage = std::make_unique<SixteenStepsPage>(
        context.controls, context.pins, context.steps, context.undo, context.closePage);
    pagePanel = enginePage.get();
    pinGrid = enginePage->pinGrid();
    stepEditor = enginePage->stepEditor();
    page = std::move(enginePage);

    return panels;
}

std::unique_ptr<juce::Component> SixteenStepsView::takePage()
{
    return std::move(page);
}

void SixteenStepsView::showSteps(bool show)
{
    if (pagePanel != nullptr)
        pagePanel->showSteps(show);
}

bool SixteenStepsView::stepsShown() const noexcept
{
    return pagePanel != nullptr && pagePanel->stepsShown();
}

void SixteenStepsView::poll()
{
    // The sequence's length, from its knob: steps past it keep their values but do not play.
    int length = 0;
    if (lengthKnob != nullptr && lengthKnob->binding().isBound())
        length = juce::roundToInt(
            lengthKnob->binding().spec()->range.fromNormalised(lengthKnob->binding().value()));

    if (overview != nullptr)
        overview->poll(length);
    if (stepEditor != nullptr)
    {
        stepEditor->setActiveLength(length);
        stepEditor->poll();
    }
    if (pinGrid != nullptr)
        pinGrid->poll();
}

RELIC_REGISTER_ENGINE_VIEW("sixteensteps", SixteenStepsView)

} // namespace relic::gui
