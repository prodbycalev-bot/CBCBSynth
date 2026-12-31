#include "EnginePage.h"

#include "ControlCatalogue.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace cat = catalogue;
namespace L = layout;
namespace P = layout::page;

EnginePage::EnginePage(ControlSet& set, std::function<void()> onClose, bool available)
    : Panel(P::kBox, "DREAM80 VOICE", P::kTitleY)
{
    const auto captionY = [](int r) { return P::kRowY[r] + P::kCaptionOffset; };
    const auto at = [](int x, int r) { return L::Pt{ x, P::kRowY[r] }; };
    const KnobLook plain{ P::kKnobRadius, {}, {} };
    const KnobLook bipolar{ P::kKnobRadius, {}, {}, true };

    // Row 1: layer 2.
    {
        constexpr int kRow = 0;
        auto& on = led(set, cat::kLayer2On, { P::kLayerOnX, P::kRowY[kRow] + P::kLedCaptionOffset }, true);
        knob(set, cat::kLayer2Range, plain, at(P::kLayerRangeX, kRow), captionY(kRow));
        waveSwitch = &lever(set,
                            cat::kLayer2Wave,
                            { { {}, Icon::Saw }, { {}, Icon::Square }, { {}, Icon::Sine } },
                            LeverSwitch::Orientation::Vertical,
                            L::corners(P::kLayerWaveX - P::kWaveHalfWidth,
                                       P::kRowY[kRow] - P::kWaveHalfHeight,
                                       P::kLayerWaveX + P::kWaveHalfWidth,
                                       P::kRowY[kRow] + P::kWaveHalfHeight));
        for (std::size_t i = 0; i < std::size(cat::kLayer2); ++i)
            knob(set,
                 cat::kLayer2[i],
                 (i == 0 || i == 2) ? bipolar : plain,
                 at(P::kLayerKnobX[i], kRow),
                 captionY(kRow));
        for (std::size_t i = 0; i < std::size(cat::kLayer2Env); ++i)
            knob(set, cat::kLayer2Env[i], plain, at(P::kLayerEnvX[i], kRow), captionY(kRow));

        groups.push_back({ "LAYER 2", kRow, P::kLayerOnX, P::kLayerKnobX[3], &on });
        groups.push_back({ "LAYER 2 ENVELOPE", kRow, P::kLayerEnvX[0], P::kLayerEnvX[3], &on });
    }

    // Row 2: ring modulator, high-pass, pulse width.
    {
        constexpr int kRow = 1;
        const juce::Component* first = nullptr;
        for (std::size_t i = 0; i < std::size(cat::kRing); ++i)
        {
            auto& k =
                knob(set, cat::kRing[i], i == 2 ? bipolar : plain, at(P::kRingX[i], kRow), captionY(kRow));
            if (i == 0)
                first = &k;
        }
        groups.push_back({ "RING MODULATOR", kRow, P::kRingX[0], P::kRingX[4], first });

        for (std::size_t i = 0; i < std::size(cat::kHighPass); ++i)
        {
            auto& k = knob(set, cat::kHighPass[i], plain, at(P::kHighPassX[i], kRow), captionY(kRow));
            if (i == 0)
                first = &k;
        }
        groups.push_back({ "HIGH-PASS", kRow, P::kHighPassX[0], P::kHighPassX[1], first });

        auto& width = knob(set, cat::kPulseWidth, plain, at(P::kPulseWidthX, kRow), captionY(kRow));
        groups.push_back({ "PULSE", kRow, P::kPulseWidthX, P::kPulseWidthX, &width });
    }

    // Row 3: filter envelope, velocity, pressure.
    {
        constexpr int kRow = 2;
        const juce::Component* first = nullptr;
        for (std::size_t i = 0; i < std::size(cat::kFilterEnvPage); ++i)
        {
            auto& k = knob(set,
                           cat::kFilterEnvPage[i],
                           i == 0 ? bipolar : plain,
                           at(P::kFilterEnvX[i], kRow),
                           captionY(kRow));
            if (i == 0)
                first = &k;
        }
        groups.push_back({ "FILTER ENVELOPE", kRow, P::kFilterEnvX[0], P::kFilterEnvX[2], first });

        auto& velocity = knob(set, cat::kVelocity, plain, at(P::kVelocityX, kRow), captionY(kRow));
        groups.push_back({ "VELOCITY", kRow, P::kVelocityX, P::kVelocityX, &velocity });

        for (std::size_t i = 0; i < std::size(cat::kPressure); ++i)
        {
            auto& k = knob(
                set, cat::kPressure[i], i == 2 ? bipolar : plain, at(P::kPressureX[i], kRow), captionY(kRow));
            if (i == 0)
                first = &k;
        }
        groups.push_back({ "PRESSURE", kRow, P::kPressureX[0], P::kPressureX[2], first });
    }

    // Row 4: wheel, ribbon, glissando.
    {
        constexpr int kRow = 3;
        auto& wheel = knob(set, cat::kWheelVibrato, plain, at(P::kWheelX, kRow), captionY(kRow));
        groups.push_back({ "MOD WHEEL", kRow, P::kWheelX, P::kWheelX, &wheel });

        auto& ribbon = knob(set, cat::kRibbon[0], bipolar, at(P::kRibbonX[0], kRow), captionY(kRow));
        knob(set, cat::kRibbon[1], plain, at(P::kRibbonX[1], kRow), captionY(kRow));
        groups.push_back({ "RIBBON", kRow, P::kRibbonX[0], P::kRibbonX[1], &ribbon });

        auto& gliss =
            led(set, cat::kGlissando, { P::kGlissandoX, P::kRowY[kRow] + P::kLedCaptionOffset }, true);
        groups.push_back({ "GLIDE", kRow, P::kGlissandoX, P::kGlissandoX, &gliss });
    }

    liveAction<PlateButton>(
        set, "page.close", P::kClose, available, std::move(onClose), juce::String("CLOSE"), TextStyle::Small);
}

void EnginePage::paintDecorations(juce::Graphics& g)
{
    for (const auto& group : groups)
    {
        const auto y = P::kRowY[group.row];
        const auto colour = group.control != nullptr ? following(*group.control, t::c(t::colour::kTextDim))
                                                     : t::c(t::colour::kTextDim);
        const auto left = group.firstX - P::kGroupMargin;
        const auto right = group.lastX + P::kGroupMargin;

        label(g,
              group.name,
              { (left + right) / 2, y + P::kGroupOffset },
              TextStyle::Small,
              colour,
              juce::Justification::centred,
              right - left + 2 * P::kGroupMargin);

        g.setColour(t::c(t::colour::kPlateBorder));
        g.drawHorizontalLine(y + P::kGroupRuleOffset - getY(),
                             static_cast<float>(left - getX()),
                             static_cast<float>(right - getX()));
    }

    if (waveSwitch != nullptr)
        label(g,
              "WAVE",
              { P::kLayerWaveX, P::kRowY[0] + P::kCaptionOffset },
              TextStyle::Caption,
              following(*waveSwitch, t::c(t::colour::kText)));
}

} // namespace relic::gui
