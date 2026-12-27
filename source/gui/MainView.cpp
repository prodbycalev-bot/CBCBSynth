#include "MainView.h"

#include "panels/CentrePanels.h"
#include "panels/EffectPanels.h"
#include "panels/HeaderBar.h"
#include "panels/SynthPanels.h"
#include "theme/Layout.h"
#include "theme/Paint.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace L = layout;

MainView::MainView(ParameterAccess* parameters, AudioTap* tap, const Options& options)
{
    setLookAndFeel(&lookAndFeel);
    setSize(L::kWidth, L::kHeight);
    setTitle("Relic");
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);

    const auto add = [this](auto section) -> auto&
    {
        auto& ref = *section;
        addAndMakeVisible(ref);
        sections.push_back(std::move(section));
        return ref;
    };

    // Back to front: the centre frame first, so the displays sit on it.
    add(std::make_unique<CentreFrame>());
    add(std::make_unique<HeaderBar>(controlSet, options.dimUnbound, options.engineName));
    add(std::make_unique<OscillatorPanel>(controlSet));
    add(std::make_unique<LfoPanel>(controlSet));
    add(std::make_unique<VoicePanel>(controlSet));
    scopePanel = &add(std::make_unique<ScopePanel>(controlSet));
    filterDisplay = &add(std::make_unique<FilterDisplayPanel>(controlSet));
    add(std::make_unique<ModGraphPanel>(controlSet, modRouting, options.dimUnbound));
    add(std::make_unique<FilterPanel>(controlSet));
    add(std::make_unique<EnvelopePanel>(controlSet));
    add(std::make_unique<ModListPanel>(controlSet, modRouting, options.dimUnbound));
    add(std::make_unique<ChainPanel>(controlSet, options.dimUnbound));
    effectPanels.push_back(&add(std::make_unique<EffectPanel>(controlSet, EffectPanel::Kind::Chorus)));
    effectPanels.push_back(&add(std::make_unique<EffectPanel>(controlSet, EffectPanel::Kind::Delay)));
    effectPanels.push_back(&add(std::make_unique<EffectPanel>(controlSet, EffectPanel::Kind::Reverb)));

    for (auto* c : controlSet.controls)
        c->connect(parameters, options.dimUnbound);

    scopePanel->scope().setTap(tap);
    filterDisplay->refresh();
    for (auto* fx : effectPanels)
        fx->refresh();

    addChildComponent(popup);

    if (options.startTimer)
        startTimerHz(t::motion::kDisplayHz);
}

MainView::~MainView()
{
    stopTimer();
    setLookAndFeel(nullptr);
}

BindableControl* MainView::control(std::string_view key) const noexcept
{
    for (auto* c : controlSet.controls)
        if (c->binding().definition().key == key)
            return c;

    return nullptr;
}

void MainView::tick()
{
    scopePanel->scope().update();

    if (++frame % t::motion::kPollDivider != 0)
        return;

    for (auto* c : controlSet.controls)
        c->pollParameter();

    filterDisplay->refresh();
    for (auto* fx : effectPanels)
        fx->refresh();
}

void MainView::showValue(juce::Component& source, const juce::String& text)
{
    popupOwner = &source;
    popup.show(getLocalArea(&source, source.getLocalBounds()), text);
}

void MainView::hideValue(juce::Component& source)
{
    if (popupOwner == &source)
    {
        popup.setVisible(false);
        popupOwner = nullptr;
    }
}

void MainView::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    g.fillAll(t::c(t::colour::kBgOuter));

    // Chrome rails down both edges, lit from the front: the reference's pink-tinted metal frame.
    const auto rail = [&](float x)
    {
        const juce::Rectangle<float> r{
            x, 0.0f, static_cast<float>(L::kRailWidth), static_cast<float>(L::kRailBottom)
        };
        juce::ColourGradient metal{
            t::c(t::colour::kAccentDeep), r.getTopLeft(), t::c(t::colour::kAccentDeep), r.getTopRight(), false
        };
        metal.addColour(0.5, t::c(t::colour::kRailHighlight));
        g.setGradientFill(metal);
        g.fillRoundedRectangle(r, static_cast<float>(L::kRailWidth) * 0.5f);
    };
    rail(0.0f);
    rail(bounds.getWidth() - static_cast<float>(L::kRailWidth));
}

} // namespace relic::gui
