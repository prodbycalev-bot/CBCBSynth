#include "RelicEditor.h"

#include "RelicProcessor.h"

#include <relic/RelicConfig.h>

namespace relic
{

namespace
{

// ADR-015: 1200 x 760 at 100%, fixed 30:19, 75%-200%.
constexpr int kBaseWidth = 1200;
constexpr int kBaseHeight = 760;
constexpr double kMinScale = 0.75;
constexpr double kMaxScale = 2.0;

constexpr int kMeterHz = 30; // CLAUDE.md / brief: meters at 30 Hz, not at the animation rate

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

RelicEditor::RelicEditor(RelicProcessor& processorToUse)
    : juce::AudioProcessorEditor(&processorToUse)
    , processor(processorToUse)
{
    properties = std::make_unique<juce::ApplicationProperties>();
    properties->setStorageParameters(editorPropertiesOptions());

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

    startTimerHz(kMeterHz);
}

RelicEditor::~RelicEditor()
{
    stopTimer();

    if (auto* userSettings = properties->getUserSettings())
    {
        userSettings->setValue(kSizeKey, getWidth());
        userSettings->saveIfNeeded();
    }

    setConstrainer(nullptr);
}

void RelicEditor::timerCallback()
{
    const auto level = processor.readAndResetPeakLevel();

    // Fall slowly, rise instantly: a meter that drops as fast as the signal is unreadable.
    meterLevel = level > meterLevel ? level : meterLevel * 0.82f;
    repaint();
}

void RelicEditor::paint(juce::Graphics& g)
{
    // These literals are temporary. Phase 5 replaces all of this with gui/theme tokens, which is
    // why no attempt is made here to look like the final product (ADR-015, brief §8).
    const auto bounds = getLocalBounds().toFloat();

    g.setGradientFill(juce::ColourGradient{ juce::Colour(0xff17181c),
                                            bounds.getTopLeft(),
                                            juce::Colour(0xff0e0f12),
                                            bounds.getBottomLeft(),
                                            false });
    g.fillAll();

    const auto scale = static_cast<float>(getWidth()) / static_cast<float>(kBaseWidth);

    auto centre = getLocalBounds().reduced(juce::roundToInt(40.0f * scale));

    g.setColour(juce::Colour(0xfff2f3f5));
    g.setFont(juce::FontOptions(48.0f * scale).withStyle("Bold"));
    g.drawText("RELIC",
               centre.removeFromTop(juce::roundToInt(70.0f * scale)),
               juce::Justification::centredTop,
               false);

    g.setColour(juce::Colour(0xff8b8f99));
    g.setFont(juce::FontOptions(15.0f * scale));
    g.drawText(juce::String{ "version " } + kVersionString + "  ·  state schema v" +
                   juce::String(kStateSchemaVersion),
               centre.removeFromTop(juce::roundToInt(26.0f * scale)),
               juce::Justification::centredTop,
               false);

    g.setFont(juce::FontOptions(16.0f * scale));
    g.setColour(juce::Colour(0xff6f737d));
    g.drawFittedText("Phase 1 shell: parameters, state and the output stage are in place.\n"
                     "The engine (Phase 4) and the interface (Phase 5) are not built yet, so the\n"
                     "output is silence with the master gain applied to it.",
                     centre.removeFromTop(juce::roundToInt(110.0f * scale)),
                     juce::Justification::centredTop,
                     3,
                     1.0f);

    // Parameter count, as a visible sign that the registry really was built.
    g.setColour(juce::Colour(0xff4e525b));
    g.setFont(juce::FontOptions(13.0f * scale));
    g.drawText(juce::String(processor.parameters().size()) + " parameters registered",
               centre.removeFromBottom(juce::roundToInt(24.0f * scale)),
               juce::Justification::centredBottom,
               false);

    // Output meter: proof that the audio thread is running and talking to the editor.
    auto meterArea = centre.removeFromBottom(juce::roundToInt(40.0f * scale))
                         .reduced(juce::roundToInt(120.0f * scale), juce::roundToInt(14.0f * scale));

    g.setColour(juce::Colour(0xff22242a));
    g.fillRoundedRectangle(meterArea.toFloat(), 3.0f * scale);

    if (meterLevel > 0.0f)
    {
        const auto decibels = juce::Decibels::gainToDecibels(meterLevel, -60.0f);
        const auto proportion = juce::jlimit(0.0f, 1.0f, (decibels + 60.0f) / 66.0f);

        g.setColour(juce::Colour(0xff5ac8a0));
        g.fillRoundedRectangle(meterArea.toFloat().withWidth(meterArea.toFloat().getWidth() * proportion),
                               3.0f * scale);
    }
}

void RelicEditor::resized()
{
    // Nothing to lay out yet; Phase 5 brings the shell. The size itself is the thing being
    // exercised here, and it is persisted in the destructor.
}

} // namespace relic
