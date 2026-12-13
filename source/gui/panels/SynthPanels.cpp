#include "SynthPanels.h"

#include "ControlCatalogue.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace cat = catalogue;
namespace L = layout;

namespace
{
/** Panel titles sit this far below the panel's top edge, measured from the reference. */
constexpr int kTitleDrop = 13;

std::vector<LeverSwitch::Position> iconPositions(std::initializer_list<Icon> icons)
{
    std::vector<LeverSwitch::Position> p;
    for (const auto icon : icons)
        p.push_back({ {}, icon });
    return p;
}
} // namespace

// ------------------------------------------------------------------------------------ Oscillators

OscillatorPanel::OscillatorPanel(ControlSet& set)
    : Panel(L::osc::kPanel, "OSCILLATORS", L::osc::kPanel.y + kTitleDrop)
{
    namespace o = L::osc;

    for (int row = 0; row < 3; ++row)
    {
        const auto y = o::kRowY[row];
        const auto captionY = y + o::kCaptionOffset;
        const auto r = static_cast<std::size_t>(row);

        led(set, cat::kOscOn[r], { o::kLedX, y + o::kLedOffset }, false);
        knob(set, cat::kOscRange[r], { o::kKnobRadius, "64'", "2'" }, { o::kRangeX, y }, captionY);
        waveSwitches[r] = &lever(set,
                                 cat::kOscWave[r],
                                 iconPositions({ Icon::Saw, Icon::Triangle, Icon::Square }),
                                 LeverSwitch::Orientation::Vertical,
                                 L::corners(o::kWaveX - 7, y - 18, o::kWaveX + 7, y + 20));
        knob(set, cat::kOscFine[r], { o::kKnobRadius, "-12", "+12", true }, { o::kFineX, y }, captionY);
        knob(set, cat::kOscLevel[r], { o::kKnobRadius, "0", "10" }, { o::kLevelX, y }, captionY);
    }

    for (int i = 0; i < 3; ++i)
    {
        auto& mix = knob(set,
                         cat::kOscMix[static_cast<std::size_t>(i)],
                         { o::kMixRadius, {}, {}, false, false },
                         { o::kMixX[i], o::kBottomY },
                         o::kBottomCaptionY);
        if (i == 0)
            mixKnob = &mix;
    }

    knob(set, cat::kNoise, { o::kSmallRadius, "0", "10" }, { o::kNoiseX, o::kBottomY }, o::kBottomCaptionY);
    unisonSwitch = &lever(set,
                          cat::kUnison,
                          { { "OFF", {} }, { "2", {} }, { "4", {} }, { "8", {} } },
                          LeverSwitch::Orientation::Horizontal,
                          o::kUnison);
    knob(set, cat::kDetune, { o::kSmallRadius, "0", "10" }, { o::kDetuneX, o::kBottomY }, o::kBottomCaptionY);
}

void OscillatorPanel::paintDecorations(juce::Graphics& g)
{
    namespace o = L::osc;

    for (int row = 0; row < 3; ++row)
    {
        labelPlate(g,
                   L::corners(o::kLabelPlate.x,
                              o::kRowLabelY[row],
                              o::kLabelPlate.x + o::kLabelPlate.w,
                              o::kRowLabelY[row] + o::kLabelPlate.h),
                   "OSC " + juce::String(row + 1));
        label(g,
              "WAVE",
              { o::kWaveX + 4, o::kRowY[row] + o::kCaptionOffset },
              TextStyle::Caption,
              following(*waveSwitches[static_cast<std::size_t>(row)], t::c(t::colour::kText)));
    }

    const auto mixText = following(*mixKnob, t::c(t::colour::kText));
    label(g, "OSC", { o::kMixLabel.x, o::kMixLabel.y - 6 }, TextStyle::Caption, mixText);
    label(g, "MIX", { o::kMixLabel.x, o::kMixLabel.y + 6 }, TextStyle::Caption, mixText);

    // Which oscillator each mix knob sets, under the knob, as in the reference.
    for (int i = 0; i < 3; ++i)
        label(g,
              juce::String(i + 1),
              { o::kMixX[i], o::kBottomY + o::kMixRadius + 9 },
              TextStyle::Scale,
              following(*mixKnob, t::c(t::colour::kTextDim)));
    label(g,
          "UNISON",
          { o::kUnison.x + o::kUnison.w / 2, o::kBottomCaptionY },
          TextStyle::Caption,
          following(*unisonSwitch, t::c(t::colour::kText)));

    // Rule between the oscillator rows and the mix row.
    g.setColour(t::c(t::colour::kPlateBorder));
    g.drawHorizontalLine(o::kDividerY - o::kPanel.y, 12.0f, static_cast<float>(o::kPanel.w - 12));
}

// -------------------------------------------------------------------------------------------- LFO

LfoPanel::LfoPanel(ControlSet& set)
    : Panel(L::lfo::kPanel, "LFO", L::lfo::kPanel.y + kTitleDrop)
{
    namespace l = L::lfo;

    lever(set,
          cat::kLfoWave,
          iconPositions({ Icon::Triangle, Icon::Saw, Icon::Square, Icon::SampleHold }),
          LeverSwitch::Orientation::Vertical,
          l::kWave);
    knob(set, cat::kLfoRate, { l::kKnobRadius, "0.1", "20" }, { l::kRateX, l::kKnobY }, l::kCaptionY);
    knob(set, cat::kLfoAmount, { l::kKnobRadius, "0", "10" }, { l::kAmountX, l::kKnobY }, l::kCaptionY);
    led(set, cat::kLfoSync, l::kSync, true);
    led(set, cat::kLfoRetrig, l::kRetrig, true);
    knob(set, cat::kLfoPhase, { l::kKnobRadius, "0", "360" }, { l::kPhaseX, l::kKnobY }, l::kCaptionY);
}

// ------------------------------------------------------------------------------------------ Voice

VoicePanel::VoicePanel(ControlSet& set)
    : Panel(L::voice::kPanel)
{
    namespace v = L::voice;

    modeChoice = &choice(set, cat::kVoiceMode, "Poly", v::kMode);
    knob(set, cat::kVoiceCount, { v::kKnobRadius, "1", "32" }, { v::kVoicesX, v::kKnobY }, v::kCaptionY);
    knob(set, cat::kVoiceGlide, { v::kKnobRadius, "0", "10" }, { v::kGlideX, v::kKnobY }, v::kCaptionY);
    led(set, cat::kVoiceLegato, v::kLegato, true);
    knob(set, cat::kVoiceAge, { v::kKnobRadius, "0", "100" }, { v::kAgeX, v::kKnobY }, v::kCaptionY);
}

void VoicePanel::paintDecorations(juce::Graphics& g)
{
    label(g, "VOICE", L::voice::kLabel, TextStyle::Caption, following(*modeChoice, t::c(t::colour::kText)));
}

// ----------------------------------------------------------------------------------------- Filter

FilterPanel::FilterPanel(ControlSet& set)
    : Panel(L::filter::kPanel, "FILTER", L::filter::kPanel.y + kTitleDrop)
{
    namespace f = L::filter;

    auto types =
        std::make_unique<SegmentedControl>(cat::kFilterType,
                                           juce::StringArray{ "LADDER 24", "SNARL 12", "MORPH 12", "OTA 24" },
                                           SegmentedControl::Orientation::Vertical);
    types->setGap(f::kTypes[1].y - f::kTypes[0].y - f::kTypes[0].h);
    segmented(set,
              std::move(types),
              L::corners(f::kTypes[0].x,
                         f::kTypes[0].y,
                         f::kTypes[3].x + f::kTypes[3].w,
                         f::kTypes[3].y + f::kTypes[3].h));

    knob(set, cat::kFilterCutoff, { f::kCutoffRadius, "20", "20k" }, f::kCutoff, f::kCaptionY);
    knob(set, cat::kFilterResonance, { f::kKnobRadius, "0", "10" }, f::kResonance, f::kCaptionY);
    knob(set, cat::kFilterDrive, { f::kKnobRadius, "0", "10" }, f::kDrive, f::kCaptionY);
    knob(set, cat::kFilterKeyTrack, { f::kKnobRadius, "0", "100%" }, f::kKeyTrack, f::kCaptionY);
}

// -------------------------------------------------------------------------------------- Envelopes

EnvelopePanel::EnvelopePanel(ControlSet& set)
    : Panel(L::env::kPanel, "ENVELOPES", L::env::kPanel.y + kTitleDrop)
{
    namespace e = L::env;
    const juce::String minLabels[] = { "0.1", "1", "0", "0.1" };
    const juce::String maxLabels[] = { "10", "10", "1.0", "10" };

    for (int row = 0; row < 2; ++row)
        for (int stage = 0; stage < 4; ++stage)
            knob(set,
                 cat::kEnv[row][stage],
                 { e::kKnobRadius, minLabels[stage], maxLabels[stage] },
                 { e::kKnobX[stage], e::kRowY[row] },
                 e::kRowY[row] + e::kCaptionOffset);
}

void EnvelopePanel::paintDecorations(juce::Graphics& g)
{
    labelPlate(g, L::env::kLabels[0], "ENV 1\n(AMP)");
    labelPlate(g, L::env::kLabels[1], "ENV 2\n(FILTER)");
}

} // namespace relic::gui
