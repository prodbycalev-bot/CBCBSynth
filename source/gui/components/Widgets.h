#pragma once

#include "BindableControl.h"
#include "theme/Icons.h"
#include "theme/RelicLookAndFeel.h"

#include <functional>

namespace relic::gui
{

/** A dropdown bound to a Choice parameter (voice mode, filter model). Unbound, it shows its
    design text and is disabled. */
class ChoiceBox final : public BindableControl
{
public:
    /** @param placeholder  text shown while there is no parameter (the reference's label) */
    ChoiceBox(const ControlDef& definition, juce::String placeholder, TextStyle style = TextStyle::Control);

    void resized() override;

    [[nodiscard]] juce::ComboBox& comboBox() noexcept { return box; }

protected:
    void valueChanged() override;

    /** A new parameter or presented effect may list other choices: refill on the next value. */
    void parameterBound() override { builtFor = -1; }

private:
    void rebuildChoices();

    juce::ComboBox box;
    juce::String placeholder;
    int builtFor = -1; ///< number of choices the box was last filled with
};

/** A push button showing a vector icon (header favourite/save/copy/delete, matrix toolbar). */
class IconButton final : public juce::Button
{
public:
    IconButton(const juce::String& name, Icon icon, bool accent = false);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    Icon icon;
    bool accent;
};

/** A push button with a text label on a raised plate (CLEAR, RANDOM, RESET, A, B). */
class PlateButton final : public juce::Button
{
public:
    /** Plain buttons centre their text. A menu button (the preset field) opens a menu instead of
        acting, so it is drawn like a dropdown: text from the left and the arrow well on the right. */
    enum class Look
    {
        Plain,
        Menu
    };

    explicit PlateButton(const juce::String& label,
                         TextStyle style = TextStyle::Control,
                         Look look = Look::Plain);

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override;

private:
    TextStyle style;
    Look look;
};

/** A borderless "LABEL value v" selector for view state (the scope's TIME and AMP). Opens a
    menu of choices; not a parameter. */
class FlatChoice final : public juce::Component
{
public:
    FlatChoice(juce::String label,
               juce::StringArray choiceTexts,
               int initial,
               std::function<void(int)> onChange);

    void paint(juce::Graphics& g) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;

    [[nodiscard]] int selected() const noexcept { return index; }

    void select(int newIndex);

private:
    juce::String label;
    juce::StringArray choices;
    int index;
    std::function<void(int)> changed;
};

/** The value tooltip while a control is dragged, drawn over everything else. */
class ValuePopup final : public juce::Component
{
public:
    ValuePopup();

    /** Shows @p text above @p anchor (in the popup's parent's coordinates). */
    void show(juce::Rectangle<int> anchor, const juce::String& text);

    void paint(juce::Graphics& g) override;

private:
    juce::String text;
};

/** The CBCB logo, drawn from the shipped PNG and resampled once per pixel size (handoff: "Draw
    cbcb_logo_pink.png as-is, scaled with high-quality resampling"). */
class LogoView final : public juce::Component
{
public:
    LogoView();

    void paint(juce::Graphics& g) override;

    /** The image as it is drawn at @p pixelWidth x @p pixelHeight physical pixels. Exposed for the
        test that checks the logo is the shipped bitmap. */
    [[nodiscard]] juce::Image imageFor(int pixelWidth, int pixelHeight);

private:
    juce::Image source;
    juce::Image cached;
};

/** Marks a component as an action that has nothing behind it yet: disabled and faded. Used for
    the header and matrix buttons whose features arrive in later phases. */
void markUnavailable(juce::Component& component, bool dim = true);

} // namespace relic::gui
