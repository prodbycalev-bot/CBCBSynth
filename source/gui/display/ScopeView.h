#pragma once

#include "AudioTap.h"
#include "Spectrum.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace relic::gui
{

/** The WAVEFORM screen: oscilloscope, spectrum analyser or phase (Lissajous) view of the plugin's
    output, as pulled from an AudioTap.

    Updated from the editor's display timer, never from the audio thread. Repaints only when new
    audio arrived and something on screen would change, so a silent plugin costs nothing.
*/
class ScopeView final : public juce::Component
{
public:
    enum class Mode
    {
        Scope,
        Spectrum,
        Phase
    };

    /** The TIME selector's choices, in milliseconds per division, and AMP's in full-scale units
        per division (the reference's "V/div": 1.0 = one division per unit of amplitude). */
    static constexpr float kTimeChoicesMs[] = { 1.0f, 2.0f, 5.0f, 10.0f, 20.0f };
    static constexpr float kAmpChoices[] = { 0.25f, 0.5f, 1.0f, 2.0f };
    static constexpr int kDefaultTime = 3; ///< 10 ms/div, as in the reference
    static constexpr int kDefaultAmp = 2;  ///< 1.0 V/div

    ScopeView();

    /** May be null: the view then shows an empty screen. */
    void setTap(AudioTap* source) noexcept { tap = source; }

    void setMode(Mode newMode);
    void setTimeChoice(int index);
    void setAmpChoice(int index);
    void setTriggered(bool shouldTrigger);

    /** Pulls new audio. Returns true if the view repainted. Called at tokens::motion::kDisplayHz. */
    bool update();

    void paint(juce::Graphics& g) override;

    [[nodiscard]] Mode mode() const noexcept { return currentMode; }

private:
    void paintGrid(juce::Graphics& g, juce::Rectangle<float> area) const;
    [[nodiscard]] juce::Path scopePath(juce::Rectangle<float> area) const;
    [[nodiscard]] juce::Path spectrumPath(juce::Rectangle<float> area);
    [[nodiscard]] juce::Path phasePath(juce::Rectangle<float> area) const;

    /** Sample at @p age samples before the newest one (0 = newest). */
    [[nodiscard]] float mono(int age) const noexcept;

    AudioTap* tap = nullptr;
    Mode currentMode = Mode::Scope;
    int timeChoice = kDefaultTime;
    int ampChoice = kDefaultAmp;
    bool triggered = false;

    std::vector<float> left, right; ///< history rings, power-of-two length
    int writePos = 0;
    std::vector<float> scratchLeft, scratchRight, analysis;
    Spectrum spectrum;
    bool showingSilence = true;
};

} // namespace relic::gui
