#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace relic::gui
{

/** The text roles the GUI uses. Each maps to one typeface, weight and size in Tokens.h. */
enum class TextStyle
{
    PanelTitle,   ///< OSCILLATORS, FILTER, ...
    DisplayTitle, ///< WAVEFORM, MODULATION MATRIX
    HeaderLabel,  ///< MODEL, PRESET
    HeaderValue,  ///< the text inside the header dropdowns
    Caption,      ///< knob captions
    Scale,        ///< knob min/max numbers
    Control,      ///< dropdowns, buttons, node labels
    Small,        ///< tabs, chips, segmented buttons
    Readout,      ///< mono value readouts (ADR-014: values in the mono face)
    LogoCaption,  ///< VINTAGE SYNTHESIZER SUITE
    Popup         ///< the value tooltip while dragging
};

/** Draws JUCE's stock widgets (dropdowns, popup menus, the type-in editor) in the CBCB style, and
    owns the bundled typefaces (ADR-014).

    Our own controls paint from the same tokens; this class covers the JUCE widgets we
    reuse rather than rewrite, so the two cannot drift apart.
*/
class RelicLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    RelicLookAndFeel();

    [[nodiscard]] juce::FontOptions font(TextStyle style) const;

    /** The font for @p style as seen from @p component: the RelicLookAndFeel's if one is in
        effect there, otherwise a sized default (so a component still draws under a stock
        LookAndFeel, e.g. in a test that does not install ours). */
    [[nodiscard]] static juce::FontOptions fontFor(const juce::Component& component, TextStyle style);

    // ------------------------------------------------------------------------------- ComboBox

    void drawComboBox(juce::Graphics&,
                      int width,
                      int height,
                      bool isButtonDown,
                      int buttonX,
                      int buttonY,
                      int buttonW,
                      int buttonH,
                      juce::ComboBox&) override;
    juce::Font getComboBoxFont(juce::ComboBox&) override;
    void positionComboBoxText(juce::ComboBox&, juce::Label&) override;
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox&, juce::Label&) override;

    // ------------------------------------------------------------------------------ PopupMenu

    void drawPopupMenuBackground(juce::Graphics&, int width, int height) override;
    void drawPopupMenuItem(juce::Graphics&,
                           const juce::Rectangle<int>& area,
                           bool isSeparator,
                           bool isActive,
                           bool isHighlighted,
                           bool isTicked,
                           bool hasSubMenu,
                           const juce::String& text,
                           const juce::String& shortcutKeyText,
                           const juce::Drawable* icon,
                           const juce::Colour* textColour) override;
    juce::Font getPopupMenuFont() override;

    // ----------------------------------------------------------------------------- TextEditor

    void fillTextEditorBackground(juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline(juce::Graphics&, int width, int height, juce::TextEditor&) override;

private:
    juce::Typeface::Ptr regular, semiBold, bold, mono;
};

} // namespace relic::gui
