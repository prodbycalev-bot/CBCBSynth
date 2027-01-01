// relic_bench — CPU cost of the DSP building blocks.
//
// Measures each block in isolation, per sample, in 128-sample blocks as a host would drive it.
// Every result carries the machine, compiler and build it ran on (ADR-013): a number without that is
// not comparable with anything. Build it in a release preset; a debug build is reported as such and
// its numbers mean nothing.
//
//   relic_bench                    full run, table to stdout
//   relic_bench --quick            one short repetition per block (a smoke test, numbers meaningless)
//   relic_bench --filter ladder    only blocks whose name contains "ladder"
//   relic_bench --json out.json    also write the results as JSON
//
// TODO(phase-4): whole-engine benchmarks (--engine, --os, voices, mod slots, FX) for the CPU budget
// in docs/PROJECT_BRIEF.md §5, once an engine exists (RELIC-022).

#include "core/dsp/AgeModel.h"
#include "core/dsp/AnalogDrift.h"
#include "core/dsp/DiodeLadderFilter.h"
#include "core/dsp/DiodeLadderFilterLanes.h"
#include "core/dsp/Envelope.h"
#include "core/dsp/LadderFilter.h"
#include "core/dsp/LadderFilterLanes.h"
#include "core/dsp/Oscillator.h"
#include "core/dsp/OtaCascadeFilter.h"
#include "core/dsp/OtaCascadeFilterLanes.h"
#include "core/dsp/Oversampler.h"
#include "core/dsp/SallenKeyFilter.h"
#include "core/dsp/Saturator.h"
#include "core/dsp/StateVariableFilter.h"
#include "core/fx/EffectFactory.h"
#include "core/fx/FxParams.h"
#include "core/fx/FxRack.h"
#include "core/modulation/ModMatrix.h"
#include "core/modulation/ModParams.h"
#include "core/modulation/ModPlan.h"
#include "core/params/ParameterRegistry.h"
#include "core/params/ValueSmoother.h"
#include "core/util/Rng.h"
#include "core/voice/VoiceAllocator.h"
#include "engines/Dream80/Dream80Engine.h"
#include "engines/EngineBase/EngineFactory.h"
#include "engines/EngineBase/HostParameters.h"
#include "engines/EngineBase/PinMatrix.h"
#include "engines/MatrixVC/MatrixVCParams.h"
#include "engines/SixteenSteps/SixteenStepsParams.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(__APPLE__)
    #include <sys/sysctl.h>
#endif

namespace
{

using namespace relic;
using namespace relic::dsp;

constexpr double kRate = 48000.0;
constexpr int kBlock = 128;

/** Samples per repetition: one second at 48 kHz, long enough that timer resolution is irrelevant and
    short enough that a noisy neighbour on a shared machine spoils one repetition, not the run. */
constexpr int kSamplesPerRep = 48000;
constexpr int kReps = 15;
constexpr int kQuickSamples = 1280;

/** The brief's budget (§5): 8 % of one core at 48 kHz for a whole engine. Expressed per host sample
    so that a block's cost can be shown as a share of it. Measured on this machine, not the M1. */
constexpr double kBudgetNsPerHostSample = 0.08 / kRate * 1.0e9;

struct Options
{
    bool quick = false;
    std::string filter;
    std::string jsonPath;
};

struct Result
{
    std::string group;
    std::string name;
    std::string note;
    double medianNs = 0.0; ///< per sample processed, and per voice when voices > 1
    double minNs = 0.0;
    double maxNs = 0.0;
    double samplesPerHostSample = 1.0; ///< 2 for a block running at 2x oversampling, etc.
    int voices = 1;                    ///< voices processed per call; times are per voice
};

/** Input signals, generated once so their cost is not measured. */
struct Signals
{
    std::vector<float> noise;      ///< full-scale white noise
    std::vector<float> loud;       ///< noise at x4, to push saturators into their curves
    std::vector<float> cutoffs;    ///< an exponential cutoff sweep, 80 Hz to 8 kHz at 3 Hz
    std::vector<float> resonances; ///< 0.2 to 0.9

    explicit Signals(int n)
    {
        Rng rng{ 1 };
        noise.resize(static_cast<std::size_t>(n));
        loud.resize(noise.size());
        cutoffs.resize(noise.size());
        resonances.resize(noise.size());

        for (std::size_t i = 0; i < noise.size(); ++i)
        {
            noise[i] = rng.nextBipolar();
            loud[i] = 4.0f * noise[i];
            const auto lfo =
                0.5 + 0.5 * std::sin(2.0 * std::numbers::pi * 3.0 * static_cast<double>(i) / kRate);
            cutoffs[i] = static_cast<float>(80.0 * std::pow(100.0, lfo));
            resonances[i] = static_cast<float>(0.2 + 0.7 * lfo);
        }
    }
};

/** Keeps the compiler from discarding work whose result is otherwise unused: every repetition
    writes a checksum of its output here, and a volatile write cannot be optimised away. */
volatile double gSink = 0.0;

/** Runs @p process over @p total samples in 128-sample blocks, repeatedly, and records the time per
    sample. @p process receives the block's offset into the signals and an output block. When one
    call processes several voices at once (SIMD lanes), @p voices divides the time, so the figure
    stays per voice and per sample and can be compared with the scalar rows. */
Result measure(const Options& options,
               std::string group,
               std::string name,
               std::string note,
               double samplesPerHostSample,
               const std::function<void(int offset, std::span<float> out)>& process,
               int voices = 1)
{
    const auto total = options.quick ? kQuickSamples : kSamplesPerRep;
    const auto reps = options.quick ? 1 : kReps;
    std::vector<float> out(kBlock);

    const auto runOnce = [&]
    {
        double sum = 0.0;
        for (int offset = 0; offset < total; offset += kBlock)
        {
            const auto n = std::min(kBlock, total - offset);
            const std::span<float> block{ out.data(), static_cast<std::size_t>(n) };
            process(offset, block);
            sum += static_cast<double>(block[0]) + static_cast<double>(block[block.size() - 1]);
        }
        gSink = gSink + sum;
    };

    if (!options.quick)
        runOnce(); // warm the caches and branch predictors

    std::vector<double> perSample;
    perSample.reserve(static_cast<std::size_t>(reps));

    for (int rep = 0; rep < reps; ++rep)
    {
        const auto start = std::chrono::steady_clock::now();
        runOnce();
        const auto stop = std::chrono::steady_clock::now();
        const auto ns = std::chrono::duration<double, std::nano>(stop - start).count();
        perSample.push_back(ns / (static_cast<double>(total) * static_cast<double>(voices)));
    }

    std::sort(perSample.begin(), perSample.end());

    Result result;
    result.group = std::move(group);
    result.name = std::move(name);
    result.note = std::move(note);
    result.medianNs = perSample[perSample.size() / 2];
    result.minNs = perSample.front();
    result.maxNs = perSample.back();
    result.samplesPerHostSample = samplesPerHostSample;
    result.voices = voices;
    return result;
}

// ------------------------------------------------------------------------------------------------
// Machine description
// ------------------------------------------------------------------------------------------------

std::string cpuModel()
{
#if defined(__APPLE__)
    std::array<char, 256> buffer{};
    auto size = buffer.size();
    if (sysctlbyname("machdep.cpu.brand_string", buffer.data(), &size, nullptr, 0) == 0)
        return buffer.data();
#elif defined(__linux__)
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpuinfo, line))
    {
        if (line.starts_with("model name"))
        {
            const auto colon = line.find(':');
            if (colon != std::string::npos)
                return line.substr(line.find_first_not_of(' ', colon + 1));
        }
    }
#endif
    return "unknown (not detected on this platform)";
}

std::string compilerName()
{
#if defined(__clang__)
    return std::string{ "clang " } + __clang_version__;
#elif defined(__GNUC__)
    return std::string{ "gcc " } + __VERSION__;
#elif defined(_MSC_VER)
    return "msvc " + std::to_string(_MSC_VER);
#else
    return "unknown";
#endif
}

std::string architecture()
{
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#else
    return "other";
#endif
}

std::string operatingSystem()
{
#if defined(__APPLE__)
    return "macOS";
#elif defined(__linux__)
    return "Linux";
#elif defined(_WIN32)
    return "Windows";
#else
    return "other";
#endif
}

std::string buildType()
{
#if defined(NDEBUG)
    return "release";
#else
    return "debug (numbers are not meaningful)";
#endif
}

std::string utcNow()
{
    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    std::array<char, 32> buffer{};
    if (std::strftime(buffer.data(), buffer.size(), "%Y-%m-%dT%H:%M:%SZ", &tm) == 0)
        return "unknown";
    return buffer.data();
}

// ------------------------------------------------------------------------------------------------
// The benchmarks
// ------------------------------------------------------------------------------------------------

std::vector<Result> runAll(const Options& options)
{
    const auto total = options.quick ? kQuickSamples : kSamplesPerRep;
    const Signals sig{ total };
    std::vector<Result> results;

    const auto wanted = [&](const std::string& group, const std::string& name)
    {
        if (options.filter.empty())
            return true;
        auto haystack = group + " " + name;
        std::transform(haystack.begin(),
                       haystack.end(),
                       haystack.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return haystack.find(options.filter) != std::string::npos;
    };

    const auto add = [&](const std::string& group,
                         const std::string& name,
                         const std::string& note,
                         double samplesPerHostSample,
                         const std::function<void(int, std::span<float>)>& process,
                         int voices = 1)
    {
        if (!wanted(group, name))
            return;
        results.push_back(measure(options, group, name, note, samplesPerHostSample, process, voices));
        const auto& r = results.back();
        std::cerr << "  " << std::left << std::setw(14) << r.group << ' ' << std::setw(56) << r.name
                  << std::right << std::fixed << std::setprecision(2) << std::setw(9) << r.medianNs
                  << " ns\n";
    };

    const auto at = [&](const std::vector<float>& v, int offset, std::size_t i)
    { return v[static_cast<std::size_t>(offset) + i]; };

    // --- Oscillators -----------------------------------------------------------------------------
    for (const auto& [shape, label] : { std::pair{ Oscillator::Shape::Saw, "saw" },
                                        std::pair{ Oscillator::Shape::Pulse, "pulse" },
                                        std::pair{ Oscillator::Shape::Triangle, "triangle" },
                                        std::pair{ Oscillator::Shape::Sine, "sine" } })
    {
        Oscillator osc;
        osc.prepare(kRate);
        osc.setShape(shape);
        osc.setFrequency(220.0f);
        add("oscillator",
            std::string{ label } + ", fixed pitch",
            "PolyBLEP/BLAMP",
            1.0,
            [&](int, std::span<float> out)
            {
                for (auto& s : out)
                    s = osc.nextSample();
            });
    }
    {
        Oscillator osc;
        osc.prepare(kRate);
        osc.setShape(Oscillator::Shape::Pulse);
        add("oscillator",
            "pulse, pitch and width set every sample",
            "PWM and audio-rate FM",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                {
                    osc.setFrequency(at(sig.cutoffs, offset, i));
                    osc.setPulseWidth(0.1f + 0.8f * at(sig.resonances, offset, i));
                    out[i] = osc.nextSample();
                }
            });
    }
    for (const auto& [mode, label] :
         { std::pair{ Oscillator::SyncMode::Hard, "saw, hard-synced to a master" },
           std::pair{ Oscillator::SyncMode::Reverse, "saw, reverse-synced to a master" } })
    {
        // Master and slave together: what a synced pair costs per sample, sync corrections included.
        Oscillator master;
        Oscillator slave;
        master.prepare(kRate);
        slave.prepare(kRate);
        master.setFrequency(220.0f);
        slave.setFrequency(220.0f * 2.71f);
        add("oscillator",
            label,
            "master plus slave, a sync every master cycle",
            1.0,
            [&master, &slave, mode](int, std::span<float> out)
            {
                for (auto& sample : out)
                {
                    (void)master.nextSample();
                    if (master.wrapped())
                        slave.sync(mode, master.samplesSinceWrap());
                    sample = slave.nextSample();
                }
            });
    }

    // --- Filters: static, then with cutoff and resonance set every sample -----------------------
    const auto filterPair = [&](const std::string& name, const std::string& note, auto& filter)
    {
        filter.prepare(kRate);
        filter.setCutoff(1000.0f);
        filter.setResonance(0.5f);
        add("filter",
            name + ", fixed cutoff",
            note,
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = filter.processSample(at(sig.noise, offset, i));
            });
        filter.reset();
        add("filter",
            name + ", cutoff and resonance every sample",
            note,
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                {
                    filter.setCutoff(at(sig.cutoffs, offset, i));
                    filter.setResonance(at(sig.resonances, offset, i));
                    out[i] = filter.processSample(at(sig.noise, offset, i));
                }
            });
    };

    {
        LadderFilter ladder;
        filterPair("transistor ladder", "4-pole, tanh per stage, 1 Newton step", ladder);
    }
    {
        // Four voices per call, one per SIMD lane, each with its own settings; times are per voice.
        LadderFilterLanes lanes;
        lanes.prepare(kRate);
        for (auto lane = 0; lane < LadderFilterLanes::kNumLanes; ++lane)
        {
            lanes.setCutoff(lane, 500.0f * static_cast<float>(lane + 1));
            lanes.setResonance(lane, 0.5f);
        }
        const auto laneInput = [&](int offset, std::size_t i)
        {
            const auto x = at(sig.noise, offset, i);
            return FloatLanes(x, -x, 0.5f * x, -0.5f * x);
        };
        add(
            "filter",
            "transistor ladder, 4 voices per SIMD batch, fixed cutoff",
            "LadderFilterLanes; ns per voice",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = xsimd::reduce_add(lanes.processSample(laneInput(offset, i)));
            },
            LadderFilterLanes::kNumLanes);
        lanes.reset();
        add(
            "filter",
            "transistor ladder, 4 voices per SIMD batch, cutoff and resonance every sample",
            "LadderFilterLanes; ns per voice",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                {
                    for (auto lane = 0; lane < LadderFilterLanes::kNumLanes; ++lane)
                    {
                        lanes.setCutoff(lane, at(sig.cutoffs, offset, i) * static_cast<float>(lane + 1));
                        lanes.setResonance(lane, at(sig.resonances, offset, i));
                    }
                    out[i] = xsimd::reduce_add(lanes.processSample(laneInput(offset, i)));
                }
            },
            LadderFilterLanes::kNumLanes);
    }
    {
        StateVariableFilter svf;
        svf.prepare(kRate);
        svf.setCutoff(1000.0f);
        svf.setResonance(0.5f);
        add("filter",
            "state-variable, fixed cutoff",
            "linear 12 dB, all outputs",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = svf.processLowpass(at(sig.noise, offset, i));
            });
        svf.reset();
        add("filter",
            "state-variable, cutoff and resonance every sample",
            "linear 12 dB, all outputs",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                {
                    svf.setCutoff(at(sig.cutoffs, offset, i));
                    svf.setResonance(at(sig.resonances, offset, i));
                    out[i] = svf.processLowpass(at(sig.noise, offset, i));
                }
            });
    }
    {
        OtaCascadeFilter ota;
        ota.setSlope(OtaCascadeFilter::Slope::FourPole);
        filterPair("OTA cascade 4-pole", "tanh per stage, 1 Newton step", ota);
    }
    {
        // As the ladder's lanes: four voices per call, each with its own settings; ns per voice.
        OtaCascadeFilterLanes lanes;
        lanes.prepare(kRate);
        for (auto lane = 0; lane < OtaCascadeFilterLanes::kNumLanes; ++lane)
        {
            lanes.setCutoff(lane, 500.0f * static_cast<float>(lane + 1));
            lanes.setResonance(lane, 0.5f);
        }
        const auto laneInput = [&](int offset, std::size_t i)
        {
            const auto x = at(sig.noise, offset, i);
            return FloatLanes(x, -x, 0.5f * x, -0.5f * x);
        };
        add(
            "filter",
            "OTA cascade 4-pole, 4 voices per SIMD batch, fixed cutoff",
            "OtaCascadeFilterLanes; ns per voice",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = xsimd::reduce_add(lanes.processSample(laneInput(offset, i)));
            },
            OtaCascadeFilterLanes::kNumLanes);
        lanes.reset();
        add(
            "filter",
            "OTA cascade 4-pole, 4 voices per SIMD batch, cutoff and resonance every sample",
            "OtaCascadeFilterLanes; ns per voice",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                {
                    for (auto lane = 0; lane < OtaCascadeFilterLanes::kNumLanes; ++lane)
                    {
                        lanes.setCutoff(lane, at(sig.cutoffs, offset, i) * static_cast<float>(lane + 1));
                        lanes.setResonance(lane, at(sig.resonances, offset, i));
                    }
                    out[i] = xsimd::reduce_add(lanes.processSample(laneInput(offset, i)));
                }
            },
            OtaCascadeFilterLanes::kNumLanes);
    }
    {
        SallenKeyFilter sk;
        filterPair("Sallen-Key", "clipped buffer, 2 Newton steps", sk);
    }
    {
        DiodeLadderFilter diode;
        filterPair("diode ladder", "coupled 4-pole, tanh per coupling, 2 Newton steps", diode);
    }
    {
        // As the other lanes: four voices per call, each with its own settings; ns per voice.
        DiodeLadderFilterLanes lanes;
        lanes.prepare(kRate);
        for (auto lane = 0; lane < DiodeLadderFilterLanes::kNumLanes; ++lane)
        {
            lanes.setCutoff(lane, 500.0f * static_cast<float>(lane + 1));
            lanes.setResonance(lane, 0.5f);
        }
        const auto laneInput = [&](int offset, std::size_t i)
        {
            const auto x = at(sig.noise, offset, i);
            return FloatLanes(x, -x, 0.5f * x, -0.5f * x);
        };
        add(
            "filter",
            "diode ladder, 4 voices per SIMD batch, fixed cutoff",
            "DiodeLadderFilterLanes; ns per voice",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = xsimd::reduce_add(lanes.processSample(laneInput(offset, i)));
            },
            DiodeLadderFilterLanes::kNumLanes);
        lanes.reset();
        add(
            "filter",
            "diode ladder, 4 voices per SIMD batch, cutoff and resonance every sample",
            "DiodeLadderFilterLanes; ns per voice",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                {
                    for (auto lane = 0; lane < DiodeLadderFilterLanes::kNumLanes; ++lane)
                    {
                        lanes.setCutoff(lane, at(sig.cutoffs, offset, i) * static_cast<float>(lane + 1));
                        lanes.setResonance(lane, at(sig.resonances, offset, i));
                    }
                    out[i] = xsimd::reduce_add(lanes.processSample(laneInput(offset, i)));
                }
            },
            DiodeLadderFilterLanes::kNumLanes);
    }

    // --- Saturators -------------------------------------------------------------------------------
    add("saturator",
        "std::tanh, no anti-aliasing",
        "reference",
        1.0,
        [&](int offset, std::span<float> out)
        {
            for (std::size_t i = 0; i < out.size(); ++i)
                out[i] = std::tanh(at(sig.loud, offset, i));
        });

    const auto saturator = [&](const std::string& name, auto& adaa)
    {
        add("saturator",
            name,
            "input noise x4",
            1.0,
            [&](int offset, std::span<float> out)
            {
                for (std::size_t i = 0; i < out.size(); ++i)
                    out[i] = adaa.processSample(at(sig.loud, offset, i));
            });
    };
    {
        FirstOrderAdaa<TanhCurve> s;
        saturator("tanh, first-order ADAA", s);
    }
    {
        FirstOrderAdaa<HardClipCurve> s;
        saturator("hard clip, first-order ADAA", s);
    }
    {
        SecondOrderAdaa<HardClipCurve> s;
        saturator("hard clip, second-order ADAA", s);
    }
    {
        FirstOrderAdaa<TriangleFoldCurve> s;
        saturator("triangle fold, first-order ADAA", s);
    }
    {
        SecondOrderAdaa<TriangleFoldCurve> s;
        saturator("triangle fold, second-order ADAA", s);
    }

    // --- Oversampling: cost per host sample of the filters alone ---------------------------------
    for (const auto mode : { OversamplingMode::Live, OversamplingMode::HighQuality })
    {
        for (int log2 = 1; log2 <= 3; ++log2)
        {
            const auto label = std::string{ mode == OversamplingMode::Live ? "live" : "HQ" } + " " +
                               std::to_string(1 << log2) + "x";
            const std::string note = mode == OversamplingMode::Live ? "polyphase IIR" : "linear-phase FIR";

            {
                Oversampler os{ 1, log2, mode, OversamplingUse::Source };
                os.prepare(kBlock);
                add("oversampling",
                    label + ", source (down only)",
                    note,
                    1.0,
                    [&](int offset, std::span<float> out)
                    {
                        auto top = os.sourceBlock(0, static_cast<int>(out.size()));
                        for (std::size_t i = 0; i < top.size(); ++i)
                            top[i] = sig.noise[(static_cast<std::size_t>(offset) + i) % sig.noise.size()];
                        os.downsample(0, out);
                    });
            }
            {
                Oversampler os{ 1, log2, mode, OversamplingUse::Effect };
                os.prepare(kBlock);
                add("oversampling",
                    label + ", effect (up and down)",
                    note,
                    1.0,
                    [&](int offset, std::span<float> out)
                    {
                        (void)os.upsample(0, std::span<const float>{ sig.noise.data() + offset, out.size() });
                        os.downsample(0, out);
                    });
            }
        }
    }

    // --- Whole engine: everything one instance does per host sample, at 2x live ------------------
    //
    // The brief's budget is for this row (§5): one engine at its full original polyphony. Each
    // case is the engine at its own rate, through the allocator, plus the 2x downsampler, per host
    // sample, with eight notes held. RELIC-022.
    {
        relic::ParameterRegistry registry;
        relic::addHostParameters(registry);

        if (registry.finalise().empty())
        {
            const auto engineCase = [&](const std::string& name,
                                        const std::string& note,
                                        int voices,
                                        const std::function<void()>& configure,
                                        const relic::ModRouting& routing = {},
                                        std::string_view engineId = "dream80",
                                        const std::function<void(relic::PinMatrix&)>& patch = {})
            {
                registry.resetToDefaults();
                configure();

                // The matrix runs as the processor runs it: prepared at the engine's rate, beginBlock
                // per host block, ticked by the engine. With no routing the plan is empty.
                relic::ModMatrix matrix;
                matrix.prepare(registry, 2.0 * kRate, 32, relic::Dream80Engine::kControlInterval);
                const auto plan = relic::compileModPlan(routing, registry);
                matrix.setPlan(plan.get());

                auto engine = relic::EngineFactory::create(engineId);

                if (patch && engine->pinMatrix() != nullptr)
                    patch(*engine->pinMatrix());

                Oversampler os{ 2, 1, OversamplingMode::Live, OversamplingUse::Source };
                os.prepare(kBlock);
                engine->prepare(relic::EnginePrepare{ 2.0 * kRate, 2 * kBlock, 32, 0 }, registry);

                relic::VoiceAllocator allocator;
                allocator.setTarget(engine.get());
                relic::AllocatorSettings settings;
                settings.voices = voices;
                allocator.setSettings(settings);

                for (int v = 0; v < voices; ++v)
                {
                    relic::NoteOnEvent e;
                    e.noteId = static_cast<std::uint32_t>(v + 1);
                    e.note = static_cast<std::uint8_t>(48 + 5 * v);
                    e.velocity = 0.8f;
                    allocator.noteOn(e);
                }

                std::vector<float> left(kBlock);
                std::vector<float> right(kBlock);
                relic::ModulationContext context{};
                context.matrix = &matrix;

                add("engine",
                    name,
                    note,
                    1.0,
                    [&](int, std::span<float> out)
                    {
                        const auto n = static_cast<int>(out.size());
                        matrix.beginBlock(registry, 0.5f, 0.0f, 0.0f);
                        engine->beginBlock(registry, context);
                        auto l = os.sourceBlock(0, n);
                        auto r = os.sourceBlock(1, n);
                        engine->render(l, r);
                        os.downsample(0, out);
                        os.downsample(1, std::span{ right }.first(out.size()));

                        for (std::size_t i = 0; i < out.size(); ++i)
                            out[i] += right[i];
                    });
            };

            const auto set = [&](std::string_view id, float plain)
            { registry.setPlain(registry.indexOf(id), plain); };

            engineCase(
                "Dream80, 8 voices, default patch", "1 oscillator, transistor ladder, 2x live", 8, [] {});
            engineCase("Dream80, 8 voices, 3 oscillators + noise",
                       "transistor ladder, high-pass, 2x live",
                       8,
                       [&]
                       {
                           set("engine.dream80.osc2.on", 1.0f);
                           set("engine.dream80.osc3.on", 1.0f);
                           set("engine.dream80.noise.level", 20.0f);
                           set("engine.dream80.hpf.cutoff", 80.0f);
                       });
            engineCase("Dream80, 8 voices, 3 oscillators, OTA",
                       "OTA cascade, LFO on cutoff, 2x live",
                       8,
                       [&]
                       {
                           set("engine.dream80.osc2.on", 1.0f);
                           set("engine.dream80.osc3.on", 1.0f);
                           set("engine.dream80.filter.type", 3.0f);
                           set("engine.dream80.lfo.amount", 30.0f);
                       });
            engineCase("Dream80, 8 voices, two layers + ring",
                       "3 oscillators, transistor ladder; layer 2 and the ring modulator on, 2x live",
                       8,
                       [&]
                       {
                           set("engine.dream80.osc2.on", 1.0f);
                           set("engine.dream80.osc3.on", 1.0f);
                           set("engine.dream80.layer2.on", 1.0f);
                           set("engine.dream80.layer2.fine", 7.0f);
                           set("engine.dream80.ring.depth", 30.0f);
                           set("engine.dream80.ring.sweep", 12.0f);
                       });

            // The brief's budget case (§5): 8 mod slots active. Per-voice sources onto per-voice
            // destinations, so every voice evaluates every slot at every tick, two of them on
            // envelope times, which makes each voice reconfigure its envelopes per tick too.
            relic::ModRouting eightSlots;
            {
                using relic::ModSource;
                const std::array<std::pair<ModSource, std::string_view>, 8> routes{ {
                    { ModSource::Velocity, "engine.dream80.filter.cutoff" },
                    { ModSource::Lfo1, "engine.dream80.osc1.fine" },
                    { ModSource::Env2, "engine.dream80.filter.resonance" },
                    { ModSource::KeyTrack, "engine.dream80.osc1.level" },
                    { ModSource::NoteRandom, "engine.dream80.pulseWidth" },
                    { ModSource::Env1, "engine.dream80.filter.drive" },
                    { ModSource::Pressure, "engine.dream80.amp.release" },
                    { ModSource::ModWheel, "engine.dream80.fenv.decay" },
                } };

                for (std::size_t s = 0; s < routes.size(); ++s)
                {
                    eightSlots.slots[s].source = routes[s].first;
                    eightSlots.slots[s].destination = std::string{ routes[s].second };
                    eightSlots.slots[s].lagMs = 5.0f;
                }
            }

            engineCase(
                "Dream80, 8 voices, 8 mod slots",
                "default patch, 8 per-voice slots with lag, 2x live",
                8,
                [&]
                {
                    for (int s = 0; s < 8; ++s)
                        set(relic::modSlotAmountId(s), 25.0f);
                },
                eightSlots);

            // Matrix VC (ADR-033 shares the rate and control interval with Dream80). Its own
            // polyphony is 2; 8 voices compares it with Dream80 at the same count.
            const auto noPatch = std::function<void(relic::PinMatrix&)>{};
            engineCase(
                "Matrix VC, 2 voices, default patch",
                "osc 1 ramp, diode ladder, trapezoid, 2x live",
                2,
                [] {},
                {},
                "matrixvc",
                noPatch);
            engineCase(
                "Matrix VC, 8 voices, default patch",
                "osc 1 ramp, diode ladder, trapezoid, 2x live",
                8,
                [] {},
                {},
                "matrixvc",
                noPatch);
            engineCase(
                "Matrix VC, 8 voices, busy patch",
                "3 oscillators, noise, ring; CVs into cutoff and pitch every sample; filter "
                "feeding osc 2's pitch, 2x live",
                8,
                [] {},
                {},
                "matrixvc",
                [](relic::PinMatrix& m)
                {
                    using relic::matrixvc::Column;
                    using relic::matrixvc::Row;
                    const auto pin = [&](Row r, Column c, float level)
                    { m.setPin(static_cast<int>(r), static_cast<int>(c), level); };
                    pin(Row::Osc1Ramp, Column::FilterInput, 0.6f);
                    pin(Row::Osc2Pulse, Column::FilterInput, 0.4f);
                    pin(Row::Noise, Column::FilterInput, 0.1f);
                    pin(Row::Osc1Sine, Column::RingA, 1.0f);
                    pin(Row::Osc2Triangle, Column::RingB, 1.0f);
                    pin(Row::Ring, Column::FilterInput, 0.3f);
                    pin(Row::Osc3Triangle, Column::FilterCutoff, 0.3f);
                    pin(Row::StickX, Column::Osc1Pitch, 0.1f);
                    pin(Row::Filter, Column::Osc2Pitch, 0.05f);
                    pin(Row::Trapezoid, Column::Osc3Shape, 0.5f);
                });

            // Sixteen Steps (ADR-033, as Matrix VC). Its own polyphony is 4.
            engineCase(
                "Sixteen Steps, 4 voices, default patch",
                "osc 1 saw, transistor ladder, env 1 on the amp, sequencer running, 2x live",
                4,
                [] {},
                {},
                "sixteensteps",
                noPatch);
            engineCase(
                "Sixteen Steps, 8 voices, default patch",
                "osc 1 saw, transistor ladder, env 1 on the amp, sequencer running, 2x live",
                8,
                [] {},
                {},
                "sixteensteps",
                noPatch);
            engineCase(
                "Sixteen Steps, 8 voices, sequenced patch",
                "3 oscillators, noise, ring; sequencer on pitch and cutoff gating the envelopes at "
                "16 steps/s; env 2 and sample-and-hold on the filter, 2x live",
                8,
                [&]
                {
                    set("engine.sixteensteps.seq.gatesEnvelopes", 1.0f);
                    set("engine.sixteensteps.seq.sync", 0.0f);
                    set("engine.sixteensteps.seq.rate", 16.0f);
                    set("engine.sixteensteps.seq.slew", 20.0f);
                    set("engine.sixteensteps.osc2.sync", 1.0f);
                },
                {},
                "sixteensteps",
                [](relic::PinMatrix& m)
                {
                    using relic::sixteensteps::Column;
                    using relic::sixteensteps::Row;
                    const auto pin = [&](Row r, Column c, float level)
                    { m.setPin(static_cast<int>(r), static_cast<int>(c), level); };
                    pin(Row::Osc1Saw, Column::FilterInput, 0.6f);
                    pin(Row::Osc2Pulse, Column::FilterInput, 0.4f);
                    pin(Row::Noise, Column::FilterInput, 0.1f);
                    pin(Row::Osc1Pulse, Column::RingA, 1.0f);
                    pin(Row::Osc3Sine, Column::RingB, 1.0f);
                    pin(Row::Ring, Column::FilterInput, 0.3f);
                    pin(Row::SeqA, Column::Osc1Pitch, 1.0f);
                    pin(Row::SeqB, Column::FilterCutoff, 0.3f);
                    pin(Row::Env2, Column::FilterCutoff, 0.4f);
                    pin(Row::SampleHold, Column::FilterResonance, 0.2f);
                    pin(Row::Osc3Triangle, Column::Osc2Width, 0.3f);
                });
        }
    }

    // --- Analog drift ------------------------------------------------------------------------------
    {
        // A full polysynth's worth: 8 voices of 4 oscillators, advanced and read once per block as
        // an engine would. Measured per host sample, so it compares directly with the rows above.
        constexpr int kVoices = 8;
        AnalogDrift drift;
        drift.prepare(kRate, kVoices, 1);
        AgeModel age;
        age.prepare(kVoices, 1);
        age.setAgePercent(100.0f);
        add("modulation",
            "analog drift, 8 voices x 4 oscillators",
            "advanced and read once per block",
            1.0,
            [&](int, std::span<float> out)
            {
                drift.advance(static_cast<int>(out.size()));
                auto sum = 0.0f;
                for (auto voice = 0; voice < kVoices; ++voice)
                    for (auto osc = 0; osc < AgeModel::kMaxOscillatorsPerVoice; ++osc)
                        sum += drift.pitchOffsetCents(age, voice, osc);
                std::fill(out.begin(), out.end(), sum);
            });
    }

    // --- Envelope and smoothers -------------------------------------------------------------------
    {
        Envelope env;
        EnvelopeParams p;
        p.attack = 0.002f;
        p.decay = 0.05f;
        p.release = 0.05f;
        env.setParams(p);
        env.prepare(kRate);
        int counter = 0;
        add("modulation",
            "envelope, gated every 100 ms",
            "RC segments",
            1.0,
            [&](int, std::span<float> out)
            {
                if (counter++ % 37 == 0)
                    env.gateOn();
                else if (counter % 37 == 20)
                    env.gateOff();
                env.process(out);
            });
    }

    for (const auto& [mode, label] : { std::pair{ SmoothMode::SampleLinear, "linear" },
                                       std::pair{ SmoothMode::SampleGeometric, "geometric" },
                                       std::pair{ SmoothMode::SampleOnePole, "one-pole" } })
    {
        ValueSmoother smoother;
        smoother.snapTo(200.0f);
        smoother.prepare(kRate, 20.0f, mode);
        int block = 0;
        add("modulation",
            std::string{ "smoother, " } + label + ", always moving",
            "new target every block",
            1.0,
            [&](int, std::span<float> out)
            {
                smoother.setTarget((block++ % 2 == 0) ? 4000.0f : 200.0f);
                for (auto& s : out)
                    s = smoother.nextSample();
            });
    }

    // --- Effects --------------------------------------------------------------------------------
    {
        // Each unit at its defaults, stereo, on full-band noise (the worst case for nothing: none of
        // them has a data-dependent path). Then the rack itself with four slots on, the brief's
        // budget case: chorus, tape delay, plate and a second chorus.
        registerAllEffects();
        std::vector<float> noise(8192);
        Rng rng{ 17 };
        for (auto& x : noise)
            x = 0.25f * rng.nextBipolar();

        std::vector<float> right(8192);
        std::size_t position = 0;

        const auto feed = [&](std::span<float> left, std::span<float> r)
        {
            for (std::size_t i = 0; i < left.size(); ++i)
            {
                left[i] = noise[position];
                r[i] = noise[(position + 4096) & 8191];
                position = (position + 1) & 8191;
            }
        };

        for (const auto& entry : EffectFactory::entries())
        {
            const auto& d = entry.describe();
            auto effect = entry.create();
            effect->prepare(kRate, 4096);
            std::vector<float> values;
            for (const auto& param : d.params)
                values.push_back(param.defaultPlain);

            add("fx",
                std::string{ d.displayName } + " (" + std::string{ d.id } + ")",
                "stereo, default parameters",
                1.0,
                [&, fx = effect.get()](int, std::span<float> out)
                {
                    const std::span r{ right.data(), out.size() };
                    feed(out, r);
                    fx->process(values, {}, out, r);
                });
        }

        // Measured as soon as add() is called, so locals outlive every use.
        ParameterRegistry rackRegistry;
        FxRack rack;
        rackRegistry.add(fxParams());
        (void)rackRegistry.finalise();
        rack.prepare(rackRegistry, kRate, 4096);

        const std::array<std::string_view, 4> layout{ "bbdChorus", "tapeDelay", "plateReverb", "bbdChorus" };
        for (int s = 0; s < static_cast<int>(layout.size()); ++s)
        {
            auto effect = EffectFactory::create(layout[static_cast<std::size_t>(s)]);
            effect->prepare(kRate, 4096);
            rack.installNow(s, std::move(effect));
            rackRegistry.setPlain(rackRegistry.indexOf(fxSlotBypassId(s)), 0.0f);
        }

        add("fx",
            "rack, 4 slots on",
            "chorus, tape delay, plate, chorus; mix and parameter reads included",
            1.0,
            [&](int, std::span<float> out)
            {
                const std::span r{ right.data(), out.size() };
                feed(out, r);
                rack.process(rackRegistry, nullptr, {}, out, r);
            });
    }

    return results;
}

// ------------------------------------------------------------------------------------------------
// Output
// ------------------------------------------------------------------------------------------------

double percentOfCore(double nsPerSample, double rate)
{
    return nsPerSample * rate / 1.0e9 * 100.0;
}

void printTable(const std::vector<Result>& results)
{
    std::cout
        << "| Group | Block | Median ns/sample | Fastest | Slowest | % of a core at 48 kHz | at 96 kHz (2x) "
           "| Share of 8 % budget, one instance at 2x |\n"
        << "|---|---|---:|---:|---:|---:|---:|---:|\n";

    for (const auto& r : results)
    {
        // Oversampling and whole-engine rows are already per host sample; everything else runs at
        // the oversampled rate inside an engine, so its budget share is shown at 2x.
        const auto oversamplingRow = r.group == "oversampling" || r.group == "engine";
        const auto perHostSample = oversamplingRow ? r.medianNs : 2.0 * r.medianNs;

        std::cout << std::fixed << "| " << r.group << " | " << r.name << " | " << std::setprecision(2)
                  << r.medianNs << " | " << r.minNs << " | " << r.maxNs << " | " << std::setprecision(3)
                  << percentOfCore(r.medianNs, kRate) << " | ";
        if (oversamplingRow)
            std::cout << "n/a";
        else
            std::cout << percentOfCore(r.medianNs, 2.0 * kRate);
        std::cout << " | " << std::setprecision(1) << 100.0 * perHostSample / kBudgetNsPerHostSample
                  << " % |\n";
    }
}

std::string jsonEscape(const std::string& s)
{
    std::string out;
    for (const auto c : s)
    {
        if (c == '"' || c == '\\')
            out += '\\';
        out += c;
    }
    return out;
}

/** A JSON string literal, quotes included. */
std::string quoted(const std::string& text)
{
    return '"' + jsonEscape(text) + '"';
}

bool writeJson(const std::string& path, const std::vector<Result>& results, const Options& options)
{
    std::ofstream file(path);
    if (!file)
        return false;

    const auto field = [&](const char* name, const std::string& jsonValue, bool last = false)
    { file << "  " << quoted(name) << ": " << jsonValue << (last ? "\n" : ",\n"); };

    file << "{\n";
    field("timestampUtc", quoted(utcNow()));
    field("cpu", quoted(cpuModel()));
    field("logicalCores", std::to_string(std::thread::hardware_concurrency()));
    field("os", quoted(operatingSystem()));
    field("architecture", quoted(architecture()));
    field("compiler", quoted(compilerName()));
    field("build", quoted(buildType()));
    field("quick", options.quick ? "true" : "false");
    field("sampleRate", std::to_string(kRate));
    field("blockSize", std::to_string(kBlock));
    file << "  " << quoted("results") << ": [\n";
    for (std::size_t i = 0; i < results.size(); ++i)
    {
        const auto& r = results[i];
        file << "    { " << quoted("group") << ": " << quoted(r.group) << ", " << quoted("name") << ": "
             << quoted(r.name) << ", " << quoted("note") << ": " << quoted(r.note) << ", "
             << quoted("medianNsPerSample") << ": " << r.medianNs << ", " << quoted("minNsPerSample") << ": "
             << r.minNs << ", " << quoted("maxNsPerSample") << ": " << r.maxNs << ", " << quoted("voices")
             << ": " << r.voices << " }" << (i + 1 < results.size() ? "," : "") << "\n";
    }
    file << "  ]\n}\n";
    return static_cast<bool>(file);
}

int usage()
{
    std::cerr << "usage: relic_bench [--quick] [--filter TEXT] [--json PATH]\n";
    return 2;
}

} // namespace

int main(int argc, char** argv)
{
    Options options;
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        if (arg == "--quick")
            options.quick = true;
        else if (arg == "--filter" && i + 1 < argc)
            options.filter = argv[++i];
        else if (arg == "--json" && i + 1 < argc)
            options.jsonPath = argv[++i];
        else
            return usage();
    }

    std::transform(options.filter.begin(),
                   options.filter.end(),
                   options.filter.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

    std::cout << "# relic_bench\n\n"
              << "- When (UTC): " << utcNow() << "\n"
              << "- CPU: " << cpuModel() << " (" << std::thread::hardware_concurrency() << " logical cores)\n"
              << "- OS / arch: " << operatingSystem() << ", " << architecture() << "\n"
              << "- Compiler: " << compilerName() << "\n"
              << "- Build: " << buildType() << (options.quick ? ", QUICK (smoke test only)" : "") << "\n"
              << "- Method: " << kBlock << "-sample blocks at 48 kHz, " << (options.quick ? 1 : kReps)
              << " repetition(s) of " << (options.quick ? kQuickSamples : kSamplesPerRep) << " samples"
              << (options.quick ? ", no warm-up" : " after a warm-up") << "; one thread\n\n";

    const auto results = runAll(options);
    if (results.empty())
    {
        std::cerr << "no benchmark matched --filter " << quoted(options.filter) << "\n";
        return 1;
    }

    printTable(results);

    if (!options.jsonPath.empty() && !writeJson(options.jsonPath, results, options))
    {
        std::cerr << "could not write " << options.jsonPath << "\n";
        return 1;
    }

    return 0;
}
