#pragma once

#include "Panel.h"

#include <array>

namespace relic::gui
{

/** OSCILLATORS: three rows of on/off, Range, Wave, Fine, Level; then mix, noise, unison, detune. */
class OscillatorPanel final : public Panel
{
public:
    explicit OscillatorPanel(ControlSet& set);

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    // Controls whose captions the panel draws, so the captions can follow them.
    std::array<const juce::Component*, 3> waveSwitches{};
    const juce::Component* mixKnob = nullptr;
    const juce::Component* unisonSwitch = nullptr;
};

/** LFO: wave switch, Rate, Amount, Sync, Retrig, Phase. */
class LfoPanel final : public Panel
{
public:
    explicit LfoPanel(ControlSet& set);
};

/** Voice: the mode dropdown, Voices, Glide, Legato and Age (the reference's "Analog"). */
class VoicePanel final : public Panel
{
public:
    explicit VoicePanel(ControlSet& set);

protected:
    void paintDecorations(juce::Graphics& g) override;

private:
    const juce::Component* modeChoice = nullptr;
};

/** FILTER: type column, Cutoff, Resonance, Drive, Key Track. */
class FilterPanel final : public Panel
{
public:
    explicit FilterPanel(ControlSet& set);
};

/** ENVELOPES: ENV 1 (amp) and ENV 2 (filter), each ADSR. */
class EnvelopePanel final : public Panel
{
public:
    explicit EnvelopePanel(ControlSet& set);

protected:
    void paintDecorations(juce::Graphics& g) override;
};

} // namespace relic::gui
