#include "RelicEditor.h"

#include "HostEffectSlotAccess.h"
#include "HostEngineAccess.h"
#include "HostModulationAccess.h"
#include "HostParameterAccess.h"
#include "HostPresetAccess.h"
#include "RelicProcessor.h"

#include "EngineView.h"
#include "MainView.h"
#include "theme/Tokens.h"

namespace relic
{

namespace
{

// ADR-015: 1200 x 760 at 100%, fixed 30:19, 75%-200%.
constexpr int kBaseWidth = 1200;
constexpr int kBaseHeight = 760;
constexpr double kMinScale = 0.75;
constexpr double kMaxScale = 2.0;

const char* kSizeKey = "editorWidth";

juce::PropertiesFile::Options editorPropertiesOptions()
{
    juce::PropertiesFile::Options options;
    options.applicationName = "Relic";
    options.filenameSuffix = ".settings";
    options.folderName = "RelicAudio";
    options.osxLibrarySubFolder = "Application Support";
    return options;
}

} // namespace

/** gui::AudioTap over the processor's OutputTap. Lives here, not in the processor, so that the
    audio code never includes a GUI header. */
class RelicEditor::TapAdapter final : public gui::AudioTap
{
public:
    explicit TapAdapter(OutputTap& tapToUse)
        : tap(tapToUse)
    {
        tap.setConsumerAttached(true);
    }

    ~TapAdapter() override { tap.setConsumerAttached(false); }

    int pull(float* left, float* right, int maxSamples) noexcept override
    {
        return tap.pull(left, right, maxSamples);
    }

    [[nodiscard]] double sampleRate() const noexcept override { return tap.sampleRate(); }

private:
    OutputTap& tap;
};

RelicEditor::RelicEditor(RelicProcessor& processorToUse)
    : juce::AudioProcessorEditor(&processorToUse)
    , processor(processorToUse)
{
    properties = std::make_unique<juce::ApplicationProperties>();
    properties->setStorageParameters(editorPropertiesOptions());

    access = std::make_unique<HostParameterAccess>(processor.parameters(), processor);
    tapAdapter = std::make_unique<TapAdapter>(processor.outputTap());
    gui::MainView::Options options;
    options.engineName = processor.engineDisplayName();
    modulation = std::make_unique<HostModulationAccess>(processor);
    presets = std::make_unique<HostPresetAccess>(processor);
    effectSlots = std::make_unique<HostEffectSlotAccess>(processor);
    engines = std::make_unique<HostEngineAccess>(processor);
    gui::registerAllEngineViews();
    view = std::make_unique<gui::MainView>(access.get(),
                                           tapAdapter.get(),
                                           options,
                                           modulation.get(),
                                           presets.get(),
                                           effectSlots.get(),
                                           engines.get());
    addAndMakeVisible(*view);

    constrainer.setFixedAspectRatio(static_cast<double>(kBaseWidth) / static_cast<double>(kBaseHeight));
    constrainer.setSizeLimits(static_cast<int>(kBaseWidth * kMinScale),
                              static_cast<int>(kBaseHeight * kMinScale),
                              static_cast<int>(kBaseWidth * kMaxScale),
                              static_cast<int>(kBaseHeight * kMaxScale));
    setConstrainer(&constrainer);
    setResizable(true, true);

    auto width = kBaseWidth;

    if (auto* userSettings = properties->getUserSettings())
        width = userSettings->getIntValue(kSizeKey, kBaseWidth);

    width = juce::jlimit(
        static_cast<int>(kBaseWidth * kMinScale), static_cast<int>(kBaseWidth * kMaxScale), width);

    setSize(width,
            juce::roundToInt(width * static_cast<double>(kBaseHeight) / static_cast<double>(kBaseWidth)));
}

RelicEditor::~RelicEditor()
{
    if (auto* userSettings = properties->getUserSettings())
    {
        userSettings->setValue(kSizeKey, getWidth());
        userSettings->saveIfNeeded();
    }

    // The view first: it stops its timer and drops its pointers to the tap and the parameters.
    view.reset();
    tapAdapter.reset();
    modulation.reset();
    access.reset();

    setConstrainer(nullptr);
}

void RelicEditor::paint(juce::Graphics& g)
{
    // Only visible in the sub-pixel sliver a rounded scale can leave at the right or bottom edge.
    g.fillAll(gui::tokens::c(gui::tokens::colour::kBgOuter));
}

void RelicEditor::resized()
{
    const auto scale = static_cast<float>(getWidth()) / static_cast<float>(kBaseWidth);

    view->setBounds(0, 0, kBaseWidth, kBaseHeight);
    view->setTransform(juce::AffineTransform::scale(scale));
}

} // namespace relic
