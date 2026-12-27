// relic_gui_snapshot — renders the editor to a PNG without a host.
//
//   relic_gui_snapshot --out editor.png [--scale 2] [--design]
//
// Used to compare the editor against the handoff reference
// (docs/design/gui_handoff/reference/gui_dark_cbcb_1200x760.png, which is 2x) and to check every
// scale step for clipping. It builds the same gui::MainView the plugin does, over a bare parameter
// registry instead of a host.
//
// --design is for comparing geometry with the mockup, and only for that. It turns off the fading
// of controls that have no parameter yet, fills the modulation graph with routes shaped like the
// mockup's, and feeds the scope a fixed test signal. None of that exists in the plugin: there the
// unbound controls are faded and disabled, the graph is empty until the Phase 3 matrix, and the
// scope shows the real output. A design render is a picture of the layout, not of the product.

#include "MainView.h"
#include "binding/RegistryParameterAccess.h"
#include "core/params/ParameterRegistry.h"
#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/HostParameters.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <cmath>
#include <cstdio>
#include <numbers>

namespace
{

/** A fixed, deterministic signal in place of the plugin's output: two detuned saws over a sine,
    which gives the scope a busy but periodic trace like the mockup's. */
class TestSignalTap final : public relic::gui::AudioTap
{
public:
    int pull(float* left, float* right, int maxSamples) noexcept override
    {
        const auto n = std::min(maxSamples, kTotal - produced);

        for (int i = 0; i < n; ++i)
        {
            const auto t = static_cast<double>(produced + i) / kRate;
            const auto saw = [t](double hz) { return 2.0 * (t * hz - std::floor(t * hz + 0.5)); };
            const auto value =
                0.38 * saw(110.0) + 0.30 * saw(164.0) + 0.22 * std::sin(2.0 * std::numbers::pi * 331.0 * t);
            left[i] = static_cast<float>(value);
            right[i] = static_cast<float>(value);
        }

        produced += n;
        return n;
    }

    [[nodiscard]] double sampleRate() const noexcept override { return kRate; }

private:
    static constexpr double kRate = 48000.0;
    static constexpr int kTotal = 48000;
    int produced = 0;
};

/** Routes shaped like the mockup's node graph and list. Indices follow ModRouting's palette:
    sources LFO 1, LFO 2, ENV: Filter, ENV: Amp, Velocity, Mod Wheel; operators Multiply, Add,
    Curve, S&H; destinations Filter Cutoff, Osc 1 PWM, Osc 2 Pitch, Filter Res, Amp Level. */
std::vector<relic::gui::ModRouting::Route> designRoutes()
{
    return {
        { 0, 0, 0, 0.50f }, // LFO 1 -> Multiply -> Filter Cutoff
        { 2, 1, 0, 0.18f }, // ENV: Filter -> Add -> Filter Cutoff
        { 4, 3, 4, 0.42f }, // Velocity -> S&H -> Amp Level
        { 5, 2, 1, 0.32f }, // Mod Wheel -> Curve -> Osc 1 PWM
        { 1, 1, 2, 0.70f }, // LFO 2 -> Add -> Osc 2 Pitch
        { 3, 1, 1, 0.20f }, // ENV: Amp -> Add -> Osc 1 PWM
        { 5, 3, 3, 0.24f }, // Mod Wheel -> S&H -> Filter Res
        { 1, 0, 0, 0.30f }, // LFO 2 -> Multiply -> Filter Cutoff
    };
}

void usage()
{
    (void)std::fputs("usage: relic_gui_snapshot --out <file.png> [--scale <0.75..2>] [--design]\n", stderr);
}

} // namespace

int main(int argc, char** argv)
{
    juce::String outPath;
    float scale = 1.0f;
    bool design = false;

    for (int i = 1; i < argc; ++i)
    {
        const juce::String arg{ argv[i] };

        if (arg == "--out" && i + 1 < argc)
            outPath = argv[++i];
        else if (arg == "--scale" && i + 1 < argc)
            scale = juce::String{ argv[++i] }.getFloatValue();
        else if (arg == "--design")
            design = true;
        else
        {
            usage();
            return 2;
        }
    }

    if (outPath.isEmpty() || scale < 0.5f || scale > 4.0f)
    {
        usage();
        return 2;
    }

    const juce::ScopedJuceInitialiser_GUI juceGui;

    relic::ParameterRegistry registry;
    relic::addHostParameters(registry);

    if (const auto error = registry.finalise(); !error.empty())
    {
        (void)std::fprintf(stderr, "parameter registry is invalid: %s\n", error.c_str());
        return 1;
    }

    relic::gui::RegistryParameterAccess access{ registry };
    TestSignalTap signal;

    relic::gui::MainView::Options options;
    options.dimUnbound = !design;
    options.startTimer = false;

    if (const auto engines = relic::EngineFactory::entries(); !engines.empty())
        options.engineName = juce::String{ std::string{ engines.front().describe().displayName } };

    relic::gui::MainView view{ &access, design ? &signal : nullptr, options };
    view.setBounds(0, 0, 1200, 760);

    if (design)
        view.routing().setRoutes(designRoutes());

    // Two frames: the first pulls audio and polls parameters, the second settles anything that
    // repaints from a poll.
    view.tick();
    view.tick();

    const auto image = view.createComponentSnapshot(view.getLocalBounds(), true, scale);
    const juce::File file = juce::File::getCurrentWorkingDirectory().getChildFile(outPath);
    file.deleteFile();

    juce::FileOutputStream stream{ file };
    juce::PNGImageFormat png;

    if (!stream.openedOk() || !png.writeImageToStream(image, stream))
    {
        (void)std::fprintf(stderr, "could not write %s\n", file.getFullPathName().toRawUTF8());
        return 1;
    }

    std::printf(
        "wrote %s (%d x %d)\n", file.getFullPathName().toRawUTF8(), image.getWidth(), image.getHeight());
    return 0;
}
