// Component variance tests.
//
// The property that matters most here is reproducibility: golden-file regression renders are only
// meaningful if the same unit seed produces the same instrument every time, on every platform. A
// drifting tolerance draw would make every golden file fail for a reason that has nothing to do
// with the DSP under test.

#include "core/dsp/AgeModel.h"
#include "core/dsp/DspMath.h"
#include "core/util/RtGuard.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

using Catch::Approx;
using namespace relic;
using namespace relic::dsp;

namespace
{

constexpr int kNumVoices = 16;
constexpr std::uint32_t kUnitA = 0;
constexpr std::uint32_t kUnitB = 7;

[[nodiscard]] AgeModel makeModel(std::uint32_t unitSeed, float agePercent)
{
    AgeModel model;
    model.prepare(kNumVoices, unitSeed);
    model.setAgePercent(agePercent);
    return model;
}

} // namespace

TEST_CASE("At Age 0 the instrument is factory fresh")
{
    const auto model = makeModel(kUnitA, 0.0f);

    for (int voice = 0; voice < kNumVoices; ++voice)
    {
        for (int osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            CHECK(model.oscTuningCents(voice, osc) == Approx(0.0f));

        CHECK(model.filterCutoffRatio(voice) == Approx(1.0f));
        CHECK(model.filterResonanceRatio(voice) == Approx(1.0f));
        CHECK(model.vcaGainRatio(voice) == Approx(1.0f));
        CHECK(model.envelopeTimeRatio(voice) == Approx(1.0f));
    }

    CHECK(model.crosstalkRatio() == Approx(0.0f));
    CHECK(model.driftDepthCents() == Approx(0.0f));
    CHECK(model.noiseFloorGain() == Approx(dbToGain(AgeModel::kNoiseFloorAtZeroDb)));
}

TEST_CASE("At Age 100 every deviation stays inside its documented maximum")
{
    // The maxima are the contract the rest of the DSP relies on: a filter coefficient computed
    // from a cutoff ratio outside this range could go unstable.
    const auto model = makeModel(kUnitA, 100.0f);

    for (int voice = 0; voice < kNumVoices; ++voice)
    {
        for (int osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            CHECK(std::fabs(model.oscTuningCents(voice, osc)) <= AgeModel::kMaxOscTuningCents);

        CHECK(std::fabs(model.filterCutoffRatio(voice) - 1.0f) <= AgeModel::kMaxFilterCutoffDeviation);
        CHECK(std::fabs(model.filterResonanceRatio(voice) - 1.0f) <= AgeModel::kMaxFilterResonanceDeviation);
        CHECK(std::fabs(model.vcaGainRatio(voice) - 1.0f) <= AgeModel::kMaxVcaGainDeviation);
        CHECK(std::fabs(model.envelopeTimeRatio(voice) - 1.0f) <= AgeModel::kMaxEnvelopeTimeDeviation);

        // A cutoff ratio must never reach zero or go negative, whatever the draw.
        CHECK(model.filterCutoffRatio(voice) > 0.0f);
        CHECK(model.vcaGainRatio(voice) > 0.0f);
        CHECK(model.envelopeTimeRatio(voice) > 0.0f);
    }
}

TEST_CASE("The same unit seed gives the same instrument, every time")
{
    // Without this, golden-file renders are worthless.
    const auto first = makeModel(kUnitB, 73.0f);
    const auto second = makeModel(kUnitB, 73.0f);

    for (int voice = 0; voice < kNumVoices; ++voice)
    {
        for (int osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            CHECK(first.oscTuningCents(voice, osc) == Approx(second.oscTuningCents(voice, osc)));

        CHECK(first.filterCutoffRatio(voice) == Approx(second.filterCutoffRatio(voice)));
        CHECK(first.driftPhaseOffset(voice) == Approx(second.driftPhaseOffset(voice)));
    }
}

TEST_CASE("A different unit seed gives a different instrument")
{
    const auto unitA = makeModel(kUnitA, 100.0f);
    const auto unitB = makeModel(kUnitB, 100.0f);

    int differences = 0;
    for (int voice = 0; voice < kNumVoices; ++voice)
        for (int osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            if (std::fabs(unitA.oscTuningCents(voice, osc) - unitB.oscTuningCents(voice, osc)) > 0.01f)
                ++differences;

    // Not "all differ": two draws can legitimately land close. But most must.
    CHECK(differences > kNumVoices * AgeModel::kMaxOscillatorsPerVoice / 2);
}

TEST_CASE("Reseeding redraws without resizing")
{
    AgeModel model;
    model.prepare(kNumVoices, kUnitA);
    model.setAgePercent(100.0f);

    const auto before = model.oscTuningCents(3, 1);
    model.reseed(kUnitB);

    CHECK(model.numVoices() == kNumVoices);
    CHECK(model.unitSeed() == kUnitB);
    CHECK(model.oscTuningCents(3, 1) != Approx(before));

    SECTION("and reseeding back restores the original instrument")
    {
        model.reseed(kUnitA);
        CHECK(model.oscTuningCents(3, 1) == Approx(before));
    }
}

TEST_CASE("Age scales deviations linearly and does not redraw them")
{
    // Sweeping Age must sound like the same instrument ageing, not like a different instrument at
    // every setting. So the deviation at 50% has to be exactly half the deviation at 100%.
    AgeModel model;
    model.prepare(kNumVoices, kUnitB);

    model.setAgePercent(100.0f);
    std::vector<float> atFull;
    atFull.reserve(static_cast<std::size_t>(kNumVoices));
    for (int voice = 0; voice < kNumVoices; ++voice)
        atFull.push_back(model.oscTuningCents(voice, 0));

    model.setAgePercent(50.0f);
    for (int voice = 0; voice < kNumVoices; ++voice)
        CHECK(model.oscTuningCents(voice, 0) == Approx(atFull[static_cast<std::size_t>(voice)] * 0.5f));

    model.setAgePercent(25.0f);
    for (int voice = 0; voice < kNumVoices; ++voice)
        CHECK(model.oscTuningCents(voice, 0) == Approx(atFull[static_cast<std::size_t>(voice)] * 0.25f));

    SECTION("and the ratios scale about 1.0, not about 0")
    {
        model.setAgePercent(100.0f);
        const auto fullDeviation = model.filterCutoffRatio(5) - 1.0f;
        model.setAgePercent(50.0f);
        CHECK(model.filterCutoffRatio(5) - 1.0f == Approx(fullDeviation * 0.5f));
    }
}

TEST_CASE("Voices differ from one another")
{
    // The whole point: a chord should not be N identical voices.
    const auto model = makeModel(kUnitA, 100.0f);

    std::vector<float> tunings;
    tunings.reserve(static_cast<std::size_t>(kNumVoices));
    for (int voice = 0; voice < kNumVoices; ++voice)
        tunings.push_back(model.oscTuningCents(voice, 0));

    auto allSame = true;
    for (std::size_t i = 1; i < tunings.size(); ++i)
        if (std::fabs(tunings[i] - tunings[0]) > 0.01f)
            allSame = false;

    CHECK_FALSE(allSame);

    SECTION("and the two oscillators of one voice differ, or they would not beat")
    {
        CHECK(model.oscTuningCents(0, 0) != Approx(model.oscTuningCents(0, 1)));
    }

    SECTION("and drift phases are spread rather than clustered")
    {
        // Uniform, not gaussian: a normal draw would bunch every voice near the same phase and
        // they would drift in lockstep.
        auto low = 0;
        auto high = 0;
        for (int voice = 0; voice < kNumVoices; ++voice)
        {
            const auto phase = model.driftPhaseOffset(voice);
            CHECK(phase >= 0.0f);
            CHECK(phase < 1.0f);
            phase < 0.5f ? ++low : ++high;
        }

        // With 16 uniform draws, an all-or-nothing split would be a 1-in-32768 accident.
        CHECK(low > 0);
        CHECK(high > 0);
    }
}

TEST_CASE("Deviations are centred, so ageing does not detune the whole instrument")
{
    // If the mean were non-zero, raising Age would shift overall pitch rather than spread it.
    AgeModel model;
    model.prepare(256, kUnitA);
    model.setAgePercent(100.0f);

    double sum = 0.0;
    for (int voice = 0; voice < 256; ++voice)
        for (int osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
            sum += static_cast<double>(model.oscTuningCents(voice, osc));

    const auto mean = sum / (256.0 * AgeModel::kMaxOscillatorsPerVoice);
    CHECK(std::fabs(mean) < 0.5); // cents, against a +/-8 cent spread
}

TEST_CASE("The noise floor interpolates in decibels")
{
    AgeModel model;
    model.prepare(kNumVoices, kUnitA);

    model.setAgePercent(50.0f);
    const auto midpointDb = gainToDb(model.noiseFloorGain());
    const auto expectedDb = 0.5f * (AgeModel::kNoiseFloorAtZeroDb + AgeModel::kNoiseFloorAtFullDb);

    // Halfway up the control should be halfway between the floors in loudness terms, which means
    // in dB. Interpolating the amplitudes instead would put the midpoint far too loud.
    CHECK(midpointDb == Approx(expectedDb).margin(0.01));

    model.setAgePercent(100.0f);
    CHECK(gainToDb(model.noiseFloorGain()) == Approx(AgeModel::kNoiseFloorAtFullDb).margin(0.01));
}

TEST_CASE("Age is clamped to its parameter range")
{
    AgeModel model;
    model.prepare(kNumVoices, kUnitA);

    model.setAgePercent(-50.0f);
    CHECK(model.agePercent() == Approx(0.0f));
    CHECK(model.oscTuningCents(0, 0) == Approx(0.0f));

    model.setAgePercent(1000.0f);
    CHECK(model.agePercent() == Approx(100.0f));
    CHECK(std::fabs(model.oscTuningCents(0, 0)) <= AgeModel::kMaxOscTuningCents);
}

TEST_CASE("Out-of-range indices return the neutral value rather than reading out of bounds")
{
    // A voice allocator bug should not become a crash in a release build.
    const auto model = makeModel(kUnitA, 100.0f);

    for (const int voice : { -1, kNumVoices, kNumVoices + 1000 })
    {
        CHECK(model.oscTuningCents(voice, 0) == Approx(0.0f));
        CHECK(model.filterCutoffRatio(voice) == Approx(1.0f));
        CHECK(model.filterResonanceRatio(voice) == Approx(1.0f));
        CHECK(model.vcaGainRatio(voice) == Approx(1.0f));
        CHECK(model.envelopeTimeRatio(voice) == Approx(1.0f));
        CHECK(model.driftPhaseOffset(voice) == Approx(0.0f));
    }

    for (const int osc : { -1, AgeModel::kMaxOscillatorsPerVoice, 9999 })
        CHECK(model.oscTuningCents(0, osc) == Approx(0.0f));
}

TEST_CASE("Accessors are safe to call from the audio thread")
{
    auto model = makeModel(kUnitA, 60.0f);

    // Catch2's macros can allocate, so observations are recorded and asserted after the scope.
    auto violationsBefore = RtGuard::violationCount();
    float accumulated = 0.0f;

    {
        const RtGuard::Scope scope;

        for (int block = 0; block < 64; ++block)
        {
            model.setAgePercent(static_cast<float>(block));

            for (int voice = 0; voice < kNumVoices; ++voice)
            {
                accumulated += model.oscTuningCents(voice, 0);
                accumulated += model.filterCutoffRatio(voice);
                accumulated += model.vcaGainRatio(voice);
                accumulated += model.envelopeTimeRatio(voice);
                accumulated += model.driftPhaseOffset(voice);
            }

            accumulated += model.noiseFloorGain();
            accumulated += model.crosstalkRatio();
            accumulated += model.driftDepthCents();
        }
    }

    CHECK(RtGuard::violationCount() == violationsBefore);
    CHECK(std::isfinite(accumulated));
}
