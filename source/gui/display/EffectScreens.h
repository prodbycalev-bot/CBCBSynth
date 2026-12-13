#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace relic::gui
{

/** The small screens in the effects strip: a chorus voice trace, the delay's L/R/FB readout and
    the reverb's decay curve. Each is told what to draw by functions the owning panel supplies,
    reading the same bindings as the knobs beside it, so a screen can never show a value its
    knobs do not have. */
class EffectScreen final : public juce::Component
{
public:
    enum class Kind
    {
        Chorus,
        Delay,
        Reverb
    };

    struct Source
    {
        std::function<juce::StringArray()> lines; ///< text, top to bottom
        std::function<float()> shapeA;            ///< chorus: rate; reverb: decay (normalised)
        std::function<float()> shapeB;            ///< chorus: depth; reverb: damping (normalised)
    };

    EffectScreen(Kind kind, Source source);

    void paint(juce::Graphics& g) override;
    void refresh();

private:
    Kind kind;
    Source source;
    juce::StringArray shownLines;
    float shownA = -1.0f, shownB = -1.0f;
};

} // namespace relic::gui
