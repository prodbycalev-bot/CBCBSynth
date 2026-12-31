// relic_gui_snapshot — renders the editor to a PNG without a host.
//
//   relic_gui_snapshot --out editor.png [--scale 2] [--design] [--browser] [--engine-page]
//                      [--engine <id>]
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

#include "EngineView.h"
#include "FactoryEngineAccess.h"
#include "MainView.h"
#include "binding/RegistryModulationAccess.h"
#include "binding/RegistryParameterAccess.h"
#include "core/params/ParameterRegistry.h"
#include "core/presets/PresetLibrary.h"
#include "core/presets/StateStore.h"
#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/HostParameters.h"
#include "panels/PresetBrowser.h"
#include "presets/Dream80Bank.h"
#include "presets/MatrixVCBank.h"

#include <RelicPresets.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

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

/** Routes shaped like the mockup's node graph and list, in this build's sources and Dream80's
    destinations: a via (Multiply), two slots summing into one destination (Add), a curve (Curve).
    Amounts are written to the slots' parameters. */
void routeLikeTheDesign(relic::gui::ModMatrixModel& matrix)
{
    using relic::ModCurve;
    using relic::ModSource;

    struct Route
    {
        ModSource source;
        ModSource via;
        const char* destination;
        ModCurve curve;
        float amount;
    };

    const Route routes[] = {
        { ModSource::Lfo1, ModSource::ModWheel, "engine.dream80.filter.cutoff", ModCurve::Linear, 0.50f },
        { ModSource::Env2, ModSource::None, "engine.dream80.filter.cutoff", ModCurve::Linear, 0.18f },
        { ModSource::Velocity, ModSource::None, "engine.dream80.amp.attack", ModCurve::Exponential, 0.42f },
        { ModSource::ModWheel, ModSource::None, "engine.dream80.pulseWidth", ModCurve::SCurve, 0.32f },
        { ModSource::Env1, ModSource::None, "engine.dream80.osc2.fine", ModCurve::Linear, 0.70f },
        { ModSource::NoteRandom,
          ModSource::None,
          "engine.dream80.filter.resonance",
          ModCurve::Linear,
          0.24f },
    };

    for (const auto& r : routes)
    {
        const auto slot = matrix.addRoute(r.source, r.destination, r.amount);

        if (slot < 0)
            continue;

        matrix.setVia(slot, r.via);
        matrix.setCurve(slot, r.curve);
    }
}

/** --browser: the embedded factory bank, listed but not loaded (the picture shows the browser,
    not a sound). Selecting a row only changes which name the header shows. */
class BankListing final : public relic::gui::PresetAccess
{
public:
    BankListing()
    {
        std::vector<std::pair<juce::String, juce::String>> documents;
        for (int i = 0; i < RelicPresets::namedResourceListSize; ++i)
        {
            int size = 0;
            const auto* data = RelicPresets::getNamedResource(RelicPresets::namedResourceList[i], size);
            if (data != nullptr && size > 0)
                documents.emplace_back(RelicPresets::originalFilenames[i],
                                       juce::String::fromUTF8(data, size));
        }
        library.setFactory(documents);
    }

    [[nodiscard]] std::vector<relic::gui::PresetListing> presets() const override
    {
        std::vector<relic::gui::PresetListing> out;
        for (const auto& e : library.entries())
            out.push_back({ e.key,
                            e.metadata.name,
                            e.metadata.category,
                            e.metadata.author,
                            e.metadata.description,
                            e.metadata.allTags(),
                            e.factory,
                            e.metadata.category == "Pad" });
        return out;
    }

    [[nodiscard]] juce::String currentName() const override
    {
        const auto i = library.indexOf(current);
        return i < 0 ? juce::String{ "Init" } : library.entries()[static_cast<std::size_t>(i)].metadata.name;
    }

    [[nodiscard]] juce::String currentKey() const override { return current; }

    [[nodiscard]] juce::String currentCategory() const override { return {}; }

    bool load(const juce::String& key, juce::String&) override
    {
        current = key;
        ++changes;
        return true;
    }

    void loadInit() override { current = {}; }

    bool save(const juce::String&, const juce::String&, bool, juce::String&) override { return false; }

    [[nodiscard]] bool userPresetExists(const juce::String&) const override { return false; }

    bool remove(const juce::String&, juce::String&) override { return false; }

    void setFavourite(const juce::String&, bool) override {}

    [[nodiscard]] juce::MemoryBlock captureState() override { return {}; }

    void restoreState(const juce::MemoryBlock&) override {}

    [[nodiscard]] std::uint64_t version() const override { return changes; }

    relic::PresetLibrary library;
    juce::String current;
    std::uint64_t changes = 0;
};

void usage()
{
    (void)std::fputs("usage: relic_gui_snapshot --out <file.png> [--scale <0.75..2>] [--design] [--browser] "
                     "[--engine-page] [--engine <id>]\n",
                     stderr);
}

} // namespace

/** The FX slots as the plugin starts them (chorus, tape delay, plate), so the type menus render
    enabled, as they do in the plugin. */
struct SlotTypes final : relic::gui::EffectSlotAccess
{
    std::array<std::string, 8> types{ "bbdChorus", "tapeDelay", "plateReverb" };
    std::uint64_t changes = 0;

    [[nodiscard]] std::string slotType(int slot) const override
    {
        return types.at(static_cast<std::size_t>(slot));
    }

    void setSlotType(int slot, std::string_view effectId) override
    {
        types.at(static_cast<std::size_t>(slot)) = std::string{ effectId };
        ++changes;
    }

    [[nodiscard]] std::uint64_t version() const override { return changes; }
};

int main(int argc, char** argv)
{
    juce::String outPath;
    float scale = 1.0f;
    bool design = false;
    bool browse = false;
    bool enginePage = false;
    juce::String engineId;

    for (int i = 1; i < argc; ++i)
    {
        const juce::String arg{ argv[i] };

        if (arg == "--out" && i + 1 < argc)
            outPath = argv[++i];
        else if (arg == "--scale" && i + 1 < argc)
            scale = juce::String{ argv[++i] }.getFloatValue();
        else if (arg == "--design")
            design = true;
        else if (arg == "--browser")
            browse = true;
        else if (arg == "--engine-page")
            enginePage = true;
        else if (arg == "--engine" && i + 1 < argc)
            engineId = argv[++i];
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

    relic::gui::RegistryModulationAccess modulation{ registry };
    BankListing bank;
    SlotTypes slots;

    // --engine: that engine selected, with its first factory preset's pins in place, so a
    // modular engine's pin page has a patch to show.
    relic::tools::FactoryEngineAccess engines;
    if (engineId.isNotEmpty())
    {
        engines.selectEngine(engineId);
        if (engines.currentEngine() != engineId)
        {
            (void)std::fprintf(stderr, "unknown engine: %s\n", engineId.toRawUTF8());
            return 2;
        }
        const auto placePins = [&](relic::PinMatrix& matrix)
        {
            for (const auto* bankOf :
                 { &relic::factory::dream80Bank(), &relic::factory::mvc::matrixVcBank() })
                for (const auto& patch : bankOf->patches)
                    if (patch.engine == engineId.toStdString() && !patch.pins.empty())
                    {
                        matrix.clear();
                        for (const auto& pin : patch.pins)
                            matrix.setPin(pin.row, pin.column, pin.level);
                        return;
                    }
        };
        if (auto* matrix = engines.matrix(engineId))
            placePins(*matrix);
    }

    relic::gui::registerAllEngineViews();
    relic::gui::MainView view{ &access,
                               design ? &signal : nullptr,
                               options,
                               &modulation,
                               browse ? &bank : nullptr,
                               &slots,
                               engineId.isNotEmpty() ? &engines : nullptr };
    view.setBounds(0, 0, 1200, 760);

    if (browse && view.presetBrowser() != nullptr && !bank.library.entries().empty())
    {
        juce::String error;
        (void)bank.load(bank.library.entries()[8].key, error);
        view.presetBrowser()->open();
        view.presetBrowser()->selectRow(8);
    }

    if (design)
        routeLikeTheDesign(view.matrix());

    if (enginePage)
        view.showEnginePage(true);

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
