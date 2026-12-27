#include "ModSource.h"

#include <algorithm>

namespace relic
{

namespace
{

using enum ModScope;

// Indexed by ModSource. The ids follow docs/ARCHITECTURE.md §5.1.
constexpr std::array<ModSourceInfo, kNumModSources> kSources{ {
    { "", "None", Global, false, false },
    { "env.1", "Env 1", PerVoice, false, true },
    { "env.2", "Env 2", PerVoice, false, true },
    { "lfo.v1", "LFO 1", PerVoice, true, true },
    { "vel", "Velocity", PerVoice, false, false },
    { "keyTrack", "Key", PerVoice, true, false },
    { "mpe.pressure", "Pressure", PerVoice, false, false },
    { "mpe.slide", "Slide", PerVoice, false, false },
    { "mpe.bend", "Note Bend", PerVoice, true, false },
    { "noteRandom", "Random", PerVoice, false, false },
    { "unisonSpread", "Unison Spread", PerVoice, true, false },
    { "macro.1", "Macro 1", Global, false, false },
    { "macro.2", "Macro 2", Global, false, false },
    { "macro.3", "Macro 3", Global, false, false },
    { "macro.4", "Macro 4", Global, false, false },
    { "macro.5", "Macro 5", Global, false, false },
    { "macro.6", "Macro 6", Global, false, false },
    { "macro.7", "Macro 7", Global, false, false },
    { "macro.8", "Macro 8", Global, false, false },
    { "modWheel", "Mod Wheel", Global, false, false },
    { "pitchBend", "Pitch Bend", Global, true, false },
    { "chAftertouch", "Aftertouch", Global, false, false },
} };

/** Key track's span: five octaves either side of middle C reach -1 and +1. */
constexpr float kKeyTrackSpanSemitones = 60.0f;
constexpr float kMiddleC = 60.0f;

} // namespace

std::span<const ModSourceInfo> modSources() noexcept
{
    return kSources;
}

const ModSourceInfo& modSourceInfo(ModSource source) noexcept
{
    return kSources[std::min(sourceIndex(source), kSources.size() - 1)];
}

std::optional<ModSource> modSourceFromId(std::string_view id) noexcept
{
    for (std::size_t i = 0; i < kSources.size(); ++i)
    {
        if (kSources[i].id == id)
            return static_cast<ModSource>(i);
    }

    return std::nullopt;
}

void VoiceModSources::start(float note, float velocity, float unisonPosition, float random) noexcept
{
    set(ModSource::Velocity, std::clamp(velocity, 0.0f, 1.0f));
    set(ModSource::KeyTrack, std::clamp((note - kMiddleC) / kKeyTrackSpanSemitones, -1.0f, 1.0f));
    set(ModSource::UnisonSpread, std::clamp(unisonPosition, -1.0f, 1.0f));
    set(ModSource::NoteRandom, std::clamp(random, 0.0f, 1.0f));
}

void VoiceModSources::setExpression(float bendSemitones,
                                    float bendRangeSemitones,
                                    float pressure,
                                    float slide) noexcept
{
    const auto range = bendRangeSemitones > 0.0f ? bendRangeSemitones : 1.0f;
    set(ModSource::NoteBend, std::clamp(bendSemitones / range, -1.0f, 1.0f));
    set(ModSource::Pressure, std::clamp(pressure, 0.0f, 1.0f));
    set(ModSource::Slide, std::clamp(slide, 0.0f, 1.0f));
}

} // namespace relic
