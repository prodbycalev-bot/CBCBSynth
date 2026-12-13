// The editor's displays and bundled assets.
//
// The analyser and the filter curve draw numbers, so they are tested as numbers: the FFT against
// a sine of known level, the curve against the analogue prototypes the DSP tests measure the real
// filters against (tests/dsp, docs/DSP_MEASUREMENTS.md). The assets are checked against the files
// in resources/ so an embedded copy cannot drift from the licensed original.

#include "GuiTestSupport.h"

#include "display/AudioTap.h"
#include "display/FilterCurve.h"
#include "display/Spectrum.h"
#include "theme/Assets.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

using namespace relic;
using relic::gui::FilterModel;

namespace
{

constexpr double kTwoPi = 2.0 * std::numbers::pi;

float dbOf(float gain)
{
    return 20.0f * std::log10(gain);
}

juce::File resourceFile(const char* relativePath)
{
    return juce::File{ RELIC_RESOURCE_DIR }.getChildFile(relativePath);
}

bool embeddedMatchesFile(const juce::File& file)
{
    const auto embedded = gui::assets::file(file.getFileName().toRawUTF8());
    juce::MemoryBlock onDisk;

    if (embedded.empty() || !file.loadFileAsData(onDisk))
        return false;

    return onDisk.getSize() == embedded.size() &&
           std::memcmp(onDisk.getData(), embedded.data(), embedded.size()) == 0;
}

/** Feeds the scope a sine and counts what it takes. */
class SineTap final : public gui::AudioTap
{
public:
    int pull(float* left, float* right, int maxSamples) noexcept override
    {
        for (int i = 0; i < maxSamples; ++i)
        {
            left[i] = right[i] = static_cast<float>(0.5 * std::sin(phase));
            phase += kTwoPi * 220.0 / 48000.0;
        }

        pulled += maxSamples;
        return maxSamples;
    }

    [[nodiscard]] double sampleRate() const noexcept override { return 48000.0; }

    double phase = 0.0;
    long pulled = 0;
};

} // namespace

// -------------------------------------------------------------------------------- Spectrum

TEST_CASE("Spectrum reads a full-scale sine at 0 dB in its bin", "[gui][display][spectrum]")
{
    gui::Spectrum spectrum{ 11 };
    const auto n = spectrum.size();
    REQUIRE(n == 2048);

    for (const int bin : { 16, 100, 512, 1000 })
    {
        DYNAMIC_SECTION("bin " << bin)
        {
            std::vector<float> input(static_cast<std::size_t>(n));
            for (int i = 0; i < n; ++i)
                input[static_cast<std::size_t>(i)] = static_cast<float>(std::sin(kTwoPi * bin * i / n));

            const auto db = spectrum.magnitudesDb(input);
            REQUIRE(db.size() == static_cast<std::size_t>(n / 2 + 1));

            CHECK(db[static_cast<std::size_t>(bin)] == Catch::Approx(0.0f).margin(0.01));

            // A bin-centred sine through a Hann window leaks into its two neighbours only, at
            // -6.02 dB; everything further away is numerical noise.
            CHECK(db[static_cast<std::size_t>(bin + 1)] == Catch::Approx(-6.02f).margin(0.05));
            CHECK(db[static_cast<std::size_t>(bin + 10)] < -100.0f);
        }
    }
}

TEST_CASE("Spectrum's FFT matches the DFT definition", "[gui][display][spectrum]")
{
    constexpr int kSize = 64;
    std::vector<std::complex<float>> data(kSize);
    for (int i = 0; i < kSize; ++i)
        data[static_cast<std::size_t>(i)] = { std::cos(0.3f * static_cast<float>(i)),
                                              0.1f * static_cast<float>(i % 5) };

    const auto input = data;
    gui::Spectrum::transform(data);

    double worst = 0.0;
    for (int k = 0; k < kSize; ++k)
    {
        std::complex<double> expected{};
        for (int i = 0; i < kSize; ++i)
            expected += std::complex<double>(input[static_cast<std::size_t>(i)]) *
                        std::polar(1.0, -kTwoPi * k * i / kSize);

        worst = std::max(worst, std::abs(expected - std::complex<double>(data[static_cast<std::size_t>(k)])));
    }

    CHECK(worst < 1e-4);
}

// ----------------------------------------------------------------------------- Filter curve

TEST_CASE("Filter curve matches each prototype at zero resonance", "[gui][display][filter]")
{
    constexpr float kCutoff = 1000.0f;

    SECTION("four-pole models: -12.04 dB at cutoff, 24 dB/octave above")
    {
        for (const auto model : { FilterModel::Ladder24, FilterModel::Ota24 })
        {
            CHECK(gui::filterMagnitudeDb(model, 1.0f, kCutoff, 0.0f) == Catch::Approx(0.0f).margin(0.001));
            CHECK(gui::filterMagnitudeDb(model, kCutoff, kCutoff, 0.0f) ==
                  Catch::Approx(dbOf(0.25f)).margin(0.001));

            const auto octave = gui::filterMagnitudeDb(model, 32.0f * kCutoff, kCutoff, 0.0f) -
                                gui::filterMagnitudeDb(model, 64.0f * kCutoff, kCutoff, 0.0f);
            CHECK(octave == Catch::Approx(24.08f).margin(0.05));
        }
    }

    SECTION("two-pole models: -6.02 dB at cutoff, 12 dB/octave above")
    {
        for (const auto model : { FilterModel::Snarl12, FilterModel::Morph12 })
        {
            CHECK(gui::filterMagnitudeDb(model, 1.0f, kCutoff, 0.0f) == Catch::Approx(0.0f).margin(0.001));
            CHECK(gui::filterMagnitudeDb(model, kCutoff, kCutoff, 0.0f) ==
                  Catch::Approx(dbOf(0.5f)).margin(0.001));

            const auto octave = gui::filterMagnitudeDb(model, 32.0f * kCutoff, kCutoff, 0.0f) -
                                gui::filterMagnitudeDb(model, 64.0f * kCutoff, kCutoff, 0.0f);
            CHECK(octave == Catch::Approx(12.04f).margin(0.05));
        }
    }
}

TEST_CASE("Filter curve shows each model's resonance behaviour", "[gui][display][filter]")
{
    constexpr float kCutoff = 1000.0f;

    // Ladder: the peak at cutoff rises, and the passband sags by 1/(1 + k) as the real one does
    // (LadderFilter tests, "passband sag").
    const auto ladderPeak = gui::filterMagnitudeDb(FilterModel::Ladder24, kCutoff, kCutoff, 1.0f);
    const auto ladderDc = gui::filterMagnitudeDb(FilterModel::Ladder24, 1.0f, kCutoff, 1.0f);
    CHECK(ladderPeak > 15.0f);
    CHECK(ladderDc == Catch::Approx(-dbOf(1.0f + 3.85f)).margin(0.01));

    // Sallen-Key: the passband gets louder instead (DC gain = K).
    CHECK(gui::filterMagnitudeDb(FilterModel::Snarl12, 1.0f, kCutoff, 1.0f) ==
          Catch::Approx(dbOf(2.9f)).margin(0.01));

    // State-variable: the gain at cutoff is Q.
    CHECK(gui::filterMagnitudeDb(FilterModel::Morph12, kCutoff, kCutoff, 1.0f) ==
          Catch::Approx(dbOf(12.0f)).margin(0.01));

    // Peaks are finite at full resonance: the display never draws an infinity.
    constexpr int kSweepPoints = 1000;
    for (const auto model :
         { FilterModel::Ladder24, FilterModel::Snarl12, FilterModel::Morph12, FilterModel::Ota24 })
        for (int point = 0; point < kSweepPoints; ++point)
        {
            // Log-spaced, 20 Hz to 24 kHz.
            const auto f =
                20.0f * std::pow(1200.0f, static_cast<float>(point) / static_cast<float>(kSweepPoints - 1));
            const auto db = gui::filterMagnitudeDb(model, f, kCutoff, 1.0f);
            REQUIRE(std::isfinite(db));
            REQUIRE(db < 40.0f);
        }
}

// ------------------------------------------------------------------------------------ Assets

TEST_CASE("The logo is the bundled CBCB image", "[gui][assets]")
{
    const auto file = resourceFile("images/cbcb_logo_pink.png");
    REQUIRE(file.existsAsFile());
    CHECK(embeddedMatchesFile(file));

    const auto logo = gui::assets::logo();
    const auto fromDisk = juce::ImageFileFormat::loadFrom(file);
    REQUIRE(logo.isValid());
    CHECK(logo.getWidth() == fromDisk.getWidth());
    CHECK(logo.getHeight() == fromDisk.getHeight());
}

TEST_CASE("Every bundled font is embedded and has its OFL licence", "[gui][assets]")
{
    const auto fonts = resourceFile("fonts").findChildFiles(juce::File::findFiles, false, "*.otf;*.ttf");
    REQUIRE(fonts.size() >= 4);

    for (const auto& font : fonts)
    {
        CAPTURE(font.getFileName().toStdString());
        CHECK(embeddedMatchesFile(font));

        // ADR-014: only OFL fonts ship, each next to its licence text (Inter-*.otf -> Inter-OFL.txt).
        const auto family = font.getFileNameWithoutExtension().upToFirstOccurrenceOf("-", false, false);
        CHECK(font.getSiblingFile(family + "-OFL.txt").existsAsFile());
    }
}

// --------------------------------------------------------------------------------- Rendering

TEST_CASE("The editor renders at its base size and at 2x", "[gui][render]")
{
    test::EditorFixture f;
    f.view->setBounds(0, 0, 1200, 760);

    const auto image = f.view->createComponentSnapshot(f.view->getLocalBounds(), true, 1.0f);
    REQUIRE(image.getWidth() == 1200);
    REQUIRE(image.getHeight() == 760);

    // Something was drawn: a blank or single-colour frame would mean a panel failed to paint.
    const juce::Image::BitmapData pixels{ image, juce::Image::BitmapData::readOnly };
    const auto first = pixels.getPixelColour(0, 0);
    bool varied = false;
    for (int y = 0; y < image.getHeight() && !varied; y += 7)
        for (int x = 0; x < image.getWidth() && !varied; x += 7)
            varied = pixels.getPixelColour(x, y) != first;
    CHECK(varied);

    const auto hiDpi = f.view->createComponentSnapshot(f.view->getLocalBounds(), true, 2.0f);
    CHECK(hiDpi.getWidth() == 2400);
    CHECK(hiDpi.getHeight() == 1520);
}

TEST_CASE("The scope pulls audio from the tap each frame", "[gui][render]")
{
    ParameterRegistry registry;
    registry.add(globalParams());
    REQUIRE(registry.finalise().empty());
    gui::RegistryParameterAccess access{ registry };
    SineTap tap;

    {
        gui::MainView view{ &access,
                            &tap,
                            gui::MainView::Options{ .dimUnbound = true, .startTimer = false } };
        view.setBounds(0, 0, 1200, 760);

        // This tap never runs dry, so each frame returning at all is the check that the scope
        // bounds its reads; and it did read.
        for (int frame = 0; frame < 10; ++frame)
            view.tick();

        CHECK(tap.pulled > 0);

        // And draws with that audio in it.
        CHECK(view.createComponentSnapshot(view.getLocalBounds()).isValid());
    }
}
