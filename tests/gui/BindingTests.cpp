// The editor's contract with the parameters (handoff, "Connect every control to a plugin
// parameter"; docs/GUI_PARAMETER_REVIEW.md).
//
// What is checked: which controls are bound and to what; that an unbound control can neither be
// used nor write anything; that every user edit reaches the parameter as exactly one host gesture
// with no write outside it; and that a change made by the host (automation, a preset) reaches the
// control on the next poll.

#include "GuiTestSupport.h"

#include "components/RotaryKnob.h"
#include "components/Widgets.h"
#include "panels/EnginePage.h"
#include "theme/Tokens.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

using namespace relic;
using relic::test::EditorFixture;
using relic::test::mouseEventAt;

namespace tokens = relic::gui::tokens;

namespace
{

int totalWrites(gui::RegistryParameterAccess& access, const ParameterRegistry& registry)
{
    int writes = 0;
    for (int i = 0; i < registry.size(); ++i)
        writes += access.handleFor(registry.spec(i).id)->writes;
    return writes;
}

gui::RotaryKnob& ageKnob(EditorFixture& f)
{
    auto* knob = dynamic_cast<gui::RotaryKnob*>(f.view->control("voice.age"));
    REQUIRE(knob != nullptr);
    return *knob;
}

} // namespace

TEST_CASE("Exactly the controls with a registered parameter are bound", "[gui][binding]")
{
    EditorFixture f;

    std::map<std::string, std::string> bound;
    for (const auto* control : f.view->controls().controls)
    {
        const auto& binding = control->binding();

        // A control that names a parameter must find it: a typo in the catalogue would otherwise
        // leave a control silently dead.
        if (!binding.definition().paramId.empty())
            CHECK(binding.isBound());

        if (binding.isBound())
            bound.emplace(std::string{ binding.definition().key }, std::string{ binding.spec()->id });
    }

    // Written out rather than derived from the catalogue, so a binding changed by mistake fails
    // here (docs/GUI_PARAMETER_REVIEW.md). The built-in panels bind to the globals and to Dream80,
    // Matrix VC's view to Matrix VC and the unison globals, and the effect panels to FX slots.
    const std::map<std::string, std::string> expected{
        { "display.filter.cutoff", std::string{ "engine.dream80.filter.cutoff" } },
        { "display.filter.drive", std::string{ "engine.dream80.filter.drive" } },
        { "display.filter.keytrack", std::string{ "engine.dream80.filter.keyTrack" } },
        { "display.filter.model", std::string{ "engine.dream80.filter.type" } },
        { "display.filter.resonance", std::string{ "engine.dream80.filter.resonance" } },
        { "env1.attack", std::string{ "engine.dream80.amp.attack" } },
        { "env1.decay", std::string{ "engine.dream80.amp.decay" } },
        { "env1.release", std::string{ "engine.dream80.amp.release" } },
        { "env1.sustain", std::string{ "engine.dream80.amp.sustain" } },
        { "env2.attack", std::string{ "engine.dream80.fenv.attack" } },
        { "env2.decay", std::string{ "engine.dream80.fenv.decay" } },
        { "env2.release", std::string{ "engine.dream80.fenv.release" } },
        { "env2.sustain", std::string{ "engine.dream80.fenv.sustain" } },
        { "filter.cutoff", std::string{ "engine.dream80.filter.cutoff" } },
        { "fx.chorus.depth", std::string{ "fx.slot1.p03" } },
        { "fx.chorus.mix", std::string{ "fx.slot1.mix" } },
        { "fx.chorus.on", std::string{ "fx.slot1.bypass" } },
        { "fx.chorus.rate", std::string{ "fx.slot1.p02" } },
        { "fx.chorus.type", std::string{ "fx.slot1.p01" } },
        { "fx.delay.feedback", std::string{ "fx.slot2.p03" } },
        { "fx.delay.hpf", std::string{ "fx.slot2.p04" } },
        { "fx.delay.lpf", std::string{ "fx.slot2.p05" } },
        { "fx.delay.mix", std::string{ "fx.slot2.mix" } },
        { "fx.delay.on", std::string{ "fx.slot2.bypass" } },
        { "fx.delay.sync", std::string{ "fx.slot2.p02" } },
        { "fx.delay.time", std::string{ "fx.slot2.p01" } },
        { "fx.reverb.damp", std::string{ "fx.slot3.p04" } },
        { "fx.reverb.decay", std::string{ "fx.slot3.p03" } },
        { "fx.reverb.mix", std::string{ "fx.slot3.mix" } },
        { "fx.reverb.on", std::string{ "fx.slot3.bypass" } },
        { "fx.reverb.size", std::string{ "fx.slot3.p02" } },
        { "filter.drive", std::string{ "engine.dream80.filter.drive" } },
        { "filter.keytrack", std::string{ "engine.dream80.filter.keyTrack" } },
        { "filter.resonance", std::string{ "engine.dream80.filter.resonance" } },
        { "filter.type", std::string{ "engine.dream80.filter.type" } },
        { "lfo.amount", std::string{ "engine.dream80.lfo.amount" } },
        { "lfo.phase", std::string{ "engine.dream80.lfo.phase" } },
        { "lfo.rate", std::string{ "engine.dream80.lfo.rate" } },
        { "lfo.retrig", std::string{ "engine.dream80.lfo.retrigger" } },
        { "lfo.sync", std::string{ "engine.dream80.lfo.sync" } },
        { "lfo.wave", std::string{ "engine.dream80.lfo.wave" } },
        { "mix.noise", std::string{ "engine.dream80.noise.level" } },
        { "osc1.fine", std::string{ "engine.dream80.osc1.fine" } },
        { "osc1.level", std::string{ "engine.dream80.osc1.level" } },
        { "osc1.on", std::string{ "engine.dream80.osc1.on" } },
        { "osc1.range", std::string{ "engine.dream80.osc1.range" } },
        { "osc1.wave", std::string{ "engine.dream80.osc1.wave" } },
        { "osc2.fine", std::string{ "engine.dream80.osc2.fine" } },
        { "osc2.level", std::string{ "engine.dream80.osc2.level" } },
        { "osc2.on", std::string{ "engine.dream80.osc2.on" } },
        { "osc2.range", std::string{ "engine.dream80.osc2.range" } },
        { "osc2.wave", std::string{ "engine.dream80.osc2.wave" } },
        { "osc3.fine", std::string{ "engine.dream80.osc3.fine" } },
        { "osc3.level", std::string{ "engine.dream80.osc3.level" } },
        { "osc3.on", std::string{ "engine.dream80.osc3.on" } },
        { "osc3.range", std::string{ "engine.dream80.osc3.range" } },
        { "osc3.wave", std::string{ "engine.dream80.osc3.wave" } },
        { "unison.detune", std::string{ ids::kUnisonDetune } },
        { "unison.voices", std::string{ ids::kUnison } },
        { "page.fenv.amount", std::string{ "engine.dream80.filter.envAmount" } },
        { "page.fenv.attackLevel", std::string{ "engine.dream80.fenv.attackLevel" } },
        { "page.fenv.initial", std::string{ "engine.dream80.fenv.initial" } },
        { "page.glissando", std::string{ "engine.dream80.glissando" } },
        { "page.hpf.cutoff", std::string{ "engine.dream80.hpf.cutoff" } },
        { "page.hpf.resonance", std::string{ "engine.dream80.hpf.resonance" } },
        { "page.layer2.attack", std::string{ "engine.dream80.layer2.attack" } },
        { "page.layer2.brilliance", std::string{ "engine.dream80.layer2.brilliance" } },
        { "page.layer2.decay", std::string{ "engine.dream80.layer2.decay" } },
        { "page.layer2.fine", std::string{ "engine.dream80.layer2.fine" } },
        { "page.layer2.level", std::string{ "engine.dream80.layer2.level" } },
        { "page.layer2.on", std::string{ "engine.dream80.layer2.on" } },
        { "page.layer2.range", std::string{ "engine.dream80.layer2.range" } },
        { "page.layer2.release", std::string{ "engine.dream80.layer2.release" } },
        { "page.layer2.resonance", std::string{ "engine.dream80.layer2.resonance" } },
        { "page.layer2.sustain", std::string{ "engine.dream80.layer2.sustain" } },
        { "page.layer2.wave", std::string{ "engine.dream80.layer2.wave" } },
        { "page.pressure.cutoff", std::string{ "engine.dream80.filter.pressure" } },
        { "page.pressure.level", std::string{ "engine.dream80.pressure.level" } },
        { "page.pressure.pitch", std::string{ "engine.dream80.pressure.pitch" } },
        { "page.pulseWidth", std::string{ "engine.dream80.pulseWidth" } },
        { "page.ribbon", std::string{ "engine.dream80.ribbon" } },
        { "page.ribbon.range", std::string{ "engine.dream80.ribbon.range" } },
        { "page.ring.attack", std::string{ "engine.dream80.ring.attack" } },
        { "page.ring.decay", std::string{ "engine.dream80.ring.decay" } },
        { "page.ring.depth", std::string{ "engine.dream80.ring.depth" } },
        { "page.ring.speed", std::string{ "engine.dream80.ring.speed" } },
        { "page.ring.sweep", std::string{ "engine.dream80.ring.sweep" } },
        { "page.velocity", std::string{ "engine.dream80.amp.velocity" } },
        { "page.wheel.vibrato", std::string{ "engine.dream80.lfo.wheelVibrato" } },
        // Matrix VC's view (engine_views/MatrixVC, ADR-034).
        { "mvc.env.attack", std::string{ "engine.matrixvc.env.attack" } },
        { "mvc.env.decay", std::string{ "engine.matrixvc.env.decay" } },
        { "mvc.env.mode", std::string{ "engine.matrixvc.env.mode" } },
        { "mvc.env.off", std::string{ "engine.matrixvc.env.off" } },
        { "mvc.env.on", std::string{ "engine.matrixvc.env.on" } },
        { "mvc.env.signal", std::string{ "engine.matrixvc.env.signalLevel" } },
        { "mvc.env.trapezoid", std::string{ "engine.matrixvc.env.trapezoidLevel" } },
        { "mvc.env.velocity", std::string{ "engine.matrixvc.env.velocity" } },
        { "mvc.filter.cutoff", std::string{ "engine.matrixvc.filter.cutoff" } },
        { "mvc.filter.drive", std::string{ "engine.matrixvc.filter.drive" } },
        { "mvc.filter.key", std::string{ "engine.matrixvc.filter.keyTrack" } },
        { "mvc.filter.level", std::string{ "engine.matrixvc.filter.level" } },
        { "mvc.filter.resonance", std::string{ "engine.matrixvc.filter.resonance" } },
        { "mvc.instability", std::string{ "engine.matrixvc.osc.instability" } },
        { "mvc.noise.colour", std::string{ "engine.matrixvc.noise.colour" } },
        { "mvc.noise.level", std::string{ "engine.matrixvc.noise.level" } },
        { "mvc.osc1.key", std::string{ "engine.matrixvc.osc1.keyTrack" } },
        { "mvc.osc1.pitch", std::string{ "engine.matrixvc.osc1.pitch" } },
        { "mvc.osc1.ramp", std::string{ "engine.matrixvc.osc1.rampLevel" } },
        { "mvc.osc1.shape", std::string{ "engine.matrixvc.osc1.shape" } },
        { "mvc.osc1.sine", std::string{ "engine.matrixvc.osc1.sineLevel" } },
        { "mvc.osc2.key", std::string{ "engine.matrixvc.osc2.keyTrack" } },
        { "mvc.osc2.pitch", std::string{ "engine.matrixvc.osc2.pitch" } },
        { "mvc.osc2.pulse", std::string{ "engine.matrixvc.osc2.pulseLevel" } },
        { "mvc.osc2.shape", std::string{ "engine.matrixvc.osc2.shape" } },
        { "mvc.osc2.triangle", std::string{ "engine.matrixvc.osc2.triangleLevel" } },
        { "mvc.osc3.key", std::string{ "engine.matrixvc.osc3.keyTrack" } },
        { "mvc.osc3.pitch", std::string{ "engine.matrixvc.osc3.pitch" } },
        { "mvc.osc3.pulse", std::string{ "engine.matrixvc.osc3.pulseLevel" } },
        { "mvc.osc3.shape", std::string{ "engine.matrixvc.osc3.shape" } },
        { "mvc.osc3.triangle", std::string{ "engine.matrixvc.osc3.triangleLevel" } },
        { "mvc.ring.level", std::string{ "engine.matrixvc.ring.level" } },
        { "mvc.stick.x", std::string{ "engine.matrixvc.stick.x" } },
        { "mvc.stick.y", std::string{ "engine.matrixvc.stick.y" } },
        { "mvc.unison.detune", std::string{ "global.unisonDetune" } },
        { "mvc.unison.voices", std::string{ "global.unison" } },
        // Sixteen Steps' view (engine_views/SixteenSteps, ADR-034).
        { "ss.amp.gain", std::string{ "engine.sixteensteps.amp.gain" } },
        { "ss.amp.velocity", std::string{ "engine.sixteensteps.amp.velocity" } },
        { "ss.env1.attack", std::string{ "engine.sixteensteps.env1.attack" } },
        { "ss.env1.decay", std::string{ "engine.sixteensteps.env1.decay" } },
        { "ss.env1.release", std::string{ "engine.sixteensteps.env1.release" } },
        { "ss.env1.sustain", std::string{ "engine.sixteensteps.env1.sustain" } },
        { "ss.env2.attack", std::string{ "engine.sixteensteps.env2.attack" } },
        { "ss.env2.decay", std::string{ "engine.sixteensteps.env2.decay" } },
        { "ss.env2.release", std::string{ "engine.sixteensteps.env2.release" } },
        { "ss.env2.sustain", std::string{ "engine.sixteensteps.env2.sustain" } },
        { "ss.filter.cutoff", std::string{ "engine.sixteensteps.filter.cutoff" } },
        { "ss.filter.drive", std::string{ "engine.sixteensteps.filter.drive" } },
        { "ss.filter.key", std::string{ "engine.sixteensteps.filter.keyTrack" } },
        { "ss.filter.level", std::string{ "engine.sixteensteps.filter.level" } },
        { "ss.filter.resonance", std::string{ "engine.sixteensteps.filter.resonance" } },
        { "ss.hold.clock", std::string{ "engine.sixteensteps.hold.clock" } },
        { "ss.hold.rate", std::string{ "engine.sixteensteps.hold.rate" } },
        { "ss.noise.colour", std::string{ "engine.sixteensteps.noise.colour" } },
        { "ss.noise.level", std::string{ "engine.sixteensteps.noise.level" } },
        { "ss.osc1.key", std::string{ "engine.sixteensteps.osc1.keyTrack" } },
        { "ss.osc1.pitch", std::string{ "engine.sixteensteps.osc1.pitch" } },
        { "ss.osc1.pulse", std::string{ "engine.sixteensteps.osc1.pulseLevel" } },
        { "ss.osc1.saw", std::string{ "engine.sixteensteps.osc1.sawLevel" } },
        { "ss.osc1.width", std::string{ "engine.sixteensteps.osc1.width" } },
        { "ss.osc2.key", std::string{ "engine.sixteensteps.osc2.keyTrack" } },
        { "ss.osc2.pitch", std::string{ "engine.sixteensteps.osc2.pitch" } },
        { "ss.osc2.pulse", std::string{ "engine.sixteensteps.osc2.pulseLevel" } },
        { "ss.osc2.saw", std::string{ "engine.sixteensteps.osc2.sawLevel" } },
        { "ss.osc2.sync", std::string{ "engine.sixteensteps.osc2.sync" } },
        { "ss.osc2.width", std::string{ "engine.sixteensteps.osc2.width" } },
        { "ss.osc3.key", std::string{ "engine.sixteensteps.osc3.keyTrack" } },
        { "ss.osc3.pitch", std::string{ "engine.sixteensteps.osc3.pitch" } },
        { "ss.osc3.sine", std::string{ "engine.sixteensteps.osc3.sineLevel" } },
        { "ss.osc3.triangle", std::string{ "engine.sixteensteps.osc3.triangleLevel" } },
        { "ss.ring.level", std::string{ "engine.sixteensteps.ring.level" } },
        { "ss.seq.direction", std::string{ "engine.sixteensteps.seq.direction" } },
        { "ss.seq.division", std::string{ "engine.sixteensteps.seq.division" } },
        { "ss.seq.gateLength", std::string{ "engine.sixteensteps.seq.gateLength" } },
        { "ss.seq.gatesEnvelopes", std::string{ "engine.sixteensteps.seq.gatesEnvelopes" } },
        { "ss.seq.keyReset", std::string{ "engine.sixteensteps.seq.keyReset" } },
        { "ss.seq.length", std::string{ "engine.sixteensteps.seq.length" } },
        { "ss.seq.quantize", std::string{ "engine.sixteensteps.seq.quantize" } },
        { "ss.seq.rate", std::string{ "engine.sixteensteps.seq.rate" } },
        { "ss.seq.run", std::string{ "engine.sixteensteps.seq.run" } },
        { "ss.seq.slew", std::string{ "engine.sixteensteps.seq.slew" } },
        { "ss.seq.sync", std::string{ "engine.sixteensteps.seq.sync" } },
        { "voice.age", std::string{ ids::kAge } },
        { "voice.glide", std::string{ ids::kGlide } },
        { "voice.mode", std::string{ ids::kVoiceMode } },
        { "voice.voices", std::string{ ids::kVoices } },
    };
    CHECK(bound == expected);
}

TEST_CASE("Every control has a unique key", "[gui][binding]")
{
    EditorFixture f;

    std::set<std::string> keys;
    for (const auto* control : f.view->controls().controls)
    {
        const std::string key{ control->binding().definition().key };
        CHECK_FALSE(key.empty());
        CHECK(keys.insert(key).second);
    }

    for (const auto& [key, component] : f.view->controls().actions)
        CHECK(keys.insert(key.toStdString()).second);

    // Looking a control up by its key finds that control.
    for (auto* control : f.view->controls().controls)
        CHECK(f.view->control(control->binding().definition().key) == control);
}

TEST_CASE("Unbound controls are disabled, faded and show no value", "[gui][binding]")
{
    EditorFixture f;

    for (auto* control : f.view->controls().controls)
    {
        const auto& binding = control->binding();
        const std::string key{ binding.definition().key };
        CAPTURE(key);

        if (binding.isBound() || control->isViewState())
        {
            CHECK(control->isEnabled());
            CHECK(control->getAlpha() == 1.0f);
            continue;
        }

        CHECK_FALSE(control->isEnabled());
        CHECK_FALSE(control->getWantsKeyboardFocus());
        CHECK(control->getAlpha() == Catch::Approx(tokens::alpha::kUnbound).margin(0.01));
        CHECK(binding.text() == juce::String::fromUTF8("\xe2\x80\x94")); // an em dash, not a made-up value
        CHECK(control->getDescription().isNotEmpty());                   // screen readers say why
    }
}

TEST_CASE("Action buttons for systems that do not exist yet are disabled", "[gui][binding]")
{
    EditorFixture f;

    REQUIRE_FALSE(f.view->controls().actions.empty());
    for (const auto& [key, component] : f.view->controls().actions)
    {
        CAPTURE(key);
        CHECK_FALSE(component->isEnabled());
    }
}

TEST_CASE("Unbound controls never write a parameter", "[gui][binding]")
{
    EditorFixture f;

    for (auto* control : f.view->controls().controls)
    {
        if (control->binding().isBound())
            continue;

        if (auto* knob = dynamic_cast<gui::RotaryKnob*>(control))
        {
            knob->nudge(1);
            knob->mouseDoubleClick(mouseEventAt(*knob, knob->knobCentre(), {}, 2));
        }

        control->binding().setAsGesture(1.0f);
    }

    CHECK(totalWrites(*f.access, f.registry) == 0);
}

TEST_CASE("A knob drag is one gesture, and shift makes it finer", "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);
    const auto centre = knob.knobCentre();

    const auto drag = [&](float pixelsUp, juce::ModifierKeys mods)
    {
        const auto start = f.registry.normalised(index);
        knob.mouseDown(mouseEventAt(knob, centre, mods));
        for (int step = 1; step <= 4; ++step)
            knob.mouseDrag(mouseEventAt(
                knob, centre.translated(0.0f, -pixelsUp * static_cast<float>(step) / 4.0f), mods));
        knob.mouseUp(mouseEventAt(knob, centre.translated(0.0f, -pixelsUp), mods));
        return f.registry.normalised(index) - start;
    };

    const auto coarse = drag(36.0f, {});
    CHECK(handle->gesturesBegun == 1);
    CHECK(handle->gesturesEnded == 1);
    CHECK(handle->writes == 4);
    CHECK(handle->writesOutsideGesture == 0);
    CHECK(coarse == Catch::Approx(36.0f / tokens::knob::kDragPixels).margin(1e-5));

    const auto fine = drag(36.0f, juce::ModifierKeys::shiftModifier);
    CHECK(handle->gesturesBegun == 2);
    CHECK(handle->gesturesEnded == 2);
    CHECK(handle->writesOutsideGesture == 0);
    CHECK(fine == Catch::Approx(36.0f / tokens::knob::kFineDragPixels).margin(1e-5));
}

TEST_CASE("Double-click resets to the default as one gesture", "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);

    f.registry.setNormalised(index, 0.9f);
    f.pollFrames();
    REQUIRE(knob.binding().value() == Catch::Approx(0.9f));

    // A double-click arrives as down, up, double-click: the down/up pair is an empty gesture, and
    // the reset is its own.
    const auto centre = knob.knobCentre();
    knob.mouseDown(mouseEventAt(knob, centre));
    knob.mouseUp(mouseEventAt(knob, centre));
    knob.mouseDoubleClick(mouseEventAt(knob, centre, {}, 2));

    CHECK(f.registry.normalised(index) == Catch::Approx(knob.binding().defaultValue()));
    CHECK(handle->gesturesBegun == 2);
    CHECK(handle->gesturesEnded == 2);
    CHECK(handle->writesOutsideGesture == 0);
}

TEST_CASE("Wheel and arrow keys step a knob one gesture at a time", "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);
    const auto start = f.registry.normalised(index);

    CHECK(knob.keyPressed(juce::KeyPress{ juce::KeyPress::upKey }));
    CHECK(knob.keyPressed(juce::KeyPress{ juce::KeyPress::upKey }));
    CHECK(knob.keyPressed(juce::KeyPress{ juce::KeyPress::downKey }));

    juce::MouseWheelDetails wheel{};
    wheel.deltaY = 0.1f;
    knob.mouseWheelMove(mouseEventAt(knob, knob.knobCentre()), wheel);

    CHECK(f.registry.normalised(index) ==
          Catch::Approx(start + 2.0f * tokens::knob::kWheelStep).margin(1e-5));
    CHECK(handle->gesturesBegun == 4);
    CHECK(handle->gesturesEnded == 4);
    CHECK(handle->writes == 4);
    CHECK(handle->writesOutsideGesture == 0);
}

TEST_CASE("The voice mode menu offers the parameter's choices and writes one gesture",
          "[gui][binding][gesture]")
{
    EditorFixture f;
    auto* menu = dynamic_cast<gui::ChoiceBox*>(f.view->control("voice.mode"));
    REQUIRE(menu != nullptr);

    auto& box = menu->comboBox();
    REQUIRE(box.getNumItems() == 4);
    CHECK(box.getItemText(0) == "Poly");
    CHECK(box.getItemText(1) == "Mono");
    CHECK(box.getItemText(2) == "Legato");
    CHECK(box.getItemText(3) == "Unison");

    box.setSelectedItemIndex(2, juce::sendNotificationSync);

    const auto index = f.registry.indexOf(ids::kVoiceMode);
    auto* handle = f.access->handleFor(ids::kVoiceMode);
    CHECK(f.registry.plain(index) == Catch::Approx(2.0f));
    CHECK(handle->gesturesBegun == 1);
    CHECK(handle->gesturesEnded == 1);
    CHECK(handle->writes == 1);
    CHECK(handle->writesOutsideGesture == 0);
}

TEST_CASE("Host changes reach the controls on the next poll", "[gui][binding][poll]")
{
    EditorFixture f;
    const auto age = f.registry.indexOf(ids::kAge);
    const auto mode = f.registry.indexOf(ids::kVoiceMode);
    auto* menu = dynamic_cast<gui::ChoiceBox*>(f.view->control("voice.mode"));
    REQUIRE(menu != nullptr);

    // As automation or a preset load would: straight into the parameter, no GUI involved.
    f.registry.setPlain(age, 80.0f);
    f.registry.setPlain(mode, 3.0f);

    // Not before the poll frame...
    for (int i = 1; i < tokens::motion::kPollDivider; ++i)
        f.view->tick();
    CHECK(menu->comboBox().getSelectedItemIndex() == 0);

    // ...and on it.
    f.view->tick();
    CHECK(menu->comboBox().getSelectedItemIndex() == 3);
    CHECK(f.view->control("voice.age")->binding().value() == Catch::Approx(f.registry.normalised(age)));
    CHECK(f.view->control("voice.age")->binding().text().contains("80"));

    // The poll reads; it never writes back.
    CHECK(totalWrites(*f.access, f.registry) == 0);
}

TEST_CASE("Bound controls announce the parameter's name", "[gui][binding][accessibility]")
{
    EditorFixture f;

    CHECK(f.view->control("voice.age")->getTitle() == "Age");
    CHECK(f.view->control("voice.age")->getWantsKeyboardFocus());
    CHECK(f.view->control("voice.age")->getDescription().isEmpty());
}

TEST_CASE("Typing a value sets it as one gesture; bad text and Escape change nothing",
          "[gui][binding][gesture]")
{
    EditorFixture f;
    auto& knob = ageKnob(f);
    auto* handle = f.access->handleFor(ids::kAge);
    const auto index = f.registry.indexOf(ids::kAge);

    const auto openTypeIn = [&]() -> juce::TextEditor&
    {
        REQUIRE(knob.keyPressed(juce::KeyPress{ juce::KeyPress::returnKey }));
        juce::TextEditor* editor = nullptr;
        for (auto* child : knob.getChildren())
            if (auto* e = dynamic_cast<juce::TextEditor*>(child))
                editor = e;
        REQUIRE(editor != nullptr);
        return *editor;
    };

    auto& typed = openTypeIn();
    typed.setText("60", false);
    REQUIRE(typed.onReturnKey != nullptr);
    typed.onReturnKey();

    CHECK(f.registry.plain(index) == Catch::Approx(60.0f));
    CHECK(handle->gesturesBegun == 1);
    CHECK(handle->gesturesEnded == 1);
    CHECK(handle->writes == 1);
    CHECK(handle->writesOutsideGesture == 0);

    auto& garbage = openTypeIn();
    garbage.setText("loud", false);
    garbage.onReturnKey();
    CHECK(handle->writes == 1);

    auto& cancelled = openTypeIn();
    cancelled.setText("10", false);
    REQUIRE(cancelled.onEscapeKey != nullptr);
    cancelled.onEscapeKey();
    CHECK(handle->writes == 1);
    CHECK(f.registry.plain(index) == Catch::Approx(60.0f));
}

TEST_CASE("A bound knob's scale labels are its parameter's range, not the design's", "[gui][binding]")
{
    EditorFixture f;

    const auto labels = [&f](std::string_view key)
    {
        auto* knob = dynamic_cast<gui::RotaryKnob*>(f.view->control(key));
        REQUIRE(knob != nullptr);
        return std::pair{ knob->minLabel().toStdString(), knob->maxLabel().toStdString() };
    };

    // The reference image draws 64' to 2' and -12 to +12; Dream80's range is 32' to 1' and its fine
    // tune is +/-100 cents. A knob must not claim a range its parameter does not have.
    CHECK(labels("osc1.range") == std::pair<std::string, std::string>{ "32'", "1'" });
    CHECK(labels("osc1.fine") == std::pair<std::string, std::string>{ "-100", "+100" });
    CHECK(labels("osc1.level") == std::pair<std::string, std::string>{ "0", "100" });
    CHECK(labels("voice.voices") == std::pair<std::string, std::string>{ "1", "32" });

    // The filter display's small knobs show their value instead of a scale, as the design does.
    CHECK(labels("display.filter.cutoff") == std::pair<std::string, std::string>{ "", "" });

    // An unbound knob keeps the design's labels.
    const auto chorus = labels("fx.chorus.rate");
    CHECK_FALSE(chorus.first.empty());
}

TEST_CASE("Effect panel controls present the effect's own parameters", "[gui][binding][fx]")
{
    EditorFixture f;

    SECTION("the chorus type menu lists the chorus's modes and writes its slot parameter")
    {
        auto* menu = dynamic_cast<gui::ChoiceBox*>(f.view->control("fx.chorus.type"));
        REQUIRE(menu != nullptr);
        auto& box = menu->comboBox();
        REQUIRE(box.getNumItems() == 5);
        CHECK(box.getItemText(0) == "I");
        CHECK(box.getItemText(3) == "Ensemble");

        box.setSelectedItemIndex(3, juce::sendNotificationSync);
        // Five steps over a 0 to 100 % slot parameter: step 3 is 75 %.
        CHECK(f.registry.plain(f.registry.indexOf("fx.slot1.p01")) == Catch::Approx(75.0f));
    }

    SECTION("knobs show the effect's units, not the slot's percentage")
    {
        const auto& time = f.view->control("fx.delay.time")->binding();
        CHECK(time.text(0.0f).contains("10"));
        CHECK(time.text(0.0f).contains("ms"));
        CHECK(time.name() == "Time");

        const auto& rate = f.view->control("fx.chorus.rate")->binding();
        CHECK(rate.text(1.0f).contains("Hz"));

        // Typed values parse in the effect's units: 2000 ms is the top of the range.
        CHECK(time.parse("2000 ms").value_or(-1.0f) == Catch::Approx(1.0f));
    }

    SECTION("the on LED is the slot's bypass, upside down")
    {
        auto* led = f.view->control("fx.reverb.on");
        auto& binding = led->binding();
        const auto bypass = f.registry.indexOf("fx.slot3.bypass");

        CHECK(f.registry.plain(bypass) == 1.0f); // bypassed by default
        CHECK(binding.value() == 0.0f);          // so the LED is off

        binding.setAsGesture(1.0f); // switch the LED on
        CHECK(f.registry.plain(bypass) == 0.0f);
        CHECK(binding.value() == 1.0f);
    }
}

TEST_CASE("Every Dream80 parameter has a control in the editor", "[gui][binding]")
{
    EditorFixture f;

    std::set<std::string> bound;
    for (const auto* control : f.view->controls().controls)
        if (control->binding().isBound())
            bound.emplace(control->binding().spec()->id);

    int checked = 0;
    for (int i = 0; i < f.registry.size(); ++i)
    {
        const std::string id{ f.registry.spec(i).id };
        if (!id.starts_with("engine.dream80."))
            continue;

        CAPTURE(id);
        CHECK(bound.count(id) == 1);
        ++checked;
    }

    CHECK(checked > 0);
}

TEST_CASE("Without an engine the engine page cannot open", "[gui][binding]")
{
    test::EditorFixture f; // no engine name
    REQUIRE(f.view->enginePage() != nullptr);
    CHECK_FALSE(f.view->enginePage()->isVisible());

    auto* button = f.view->action("header.engine.page");
    auto* close = f.view->action("page.close");
    REQUIRE(button != nullptr);
    REQUIRE(close != nullptr);
    CHECK_FALSE(button->isEnabled());
    CHECK_FALSE(close->isEnabled());
}

TEST_CASE("The ENGINE button and CLOSE open and close the engine page", "[gui][binding]")
{
    ParameterRegistry registry;
    addHostParameters(registry);
    REQUIRE(registry.finalise().empty());
    gui::RegistryParameterAccess access{ registry };
    gui::MainView view{ &access,
                        nullptr,
                        gui::MainView::Options{
                            .dimUnbound = true, .startTimer = false, .engineName = "Dream80" } };

    auto* page = view.enginePage();
    auto* button = view.action("header.engine.page");
    auto* close = view.action("page.close");
    REQUIRE(page != nullptr);
    REQUIRE(button != nullptr);
    REQUIRE(close != nullptr);
    REQUIRE(button->onClick);
    REQUIRE(close->onClick);
    CHECK_FALSE(page->isVisible());

    // onClick is what a click runs once JUCE dispatches it (triggerClick needs a message loop).
    button->onClick();
    CHECK(page->isVisible());
    CHECK(button->getToggleState());

    button->onClick();
    CHECK_FALSE(page->isVisible());
    CHECK_FALSE(button->getToggleState());

    button->onClick();
    close->onClick();
    CHECK_FALSE(page->isVisible());
    CHECK_FALSE(button->getToggleState());
}
