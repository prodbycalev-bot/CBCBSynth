#pragma once

#include "binding/PresetAccess.h"
#include "components/Widgets.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

namespace relic::gui
{

/** The preset browser (ARCHITECTURE.md §9, Phase 7): search, source and favourite filters, a tag
    filter, Init, and the list.

    Selecting a row loads it straight away, so moving through the list with the arrow keys
    auditions each preset. Enter or a double-click keeps the one selected and closes; Escape or
    CLOSE puts back the sound that was playing when the browser opened. Message thread only.
*/
class PresetBrowser final : public juce::Component, private juce::ListBoxModel
{
public:
    enum class Source
    {
        All,
        Factory,
        User,
        Favourites
    };

    explicit PresetBrowser(PresetAccess& access);
    ~PresetBrowser() override;

    PresetBrowser(const PresetBrowser&) = delete;
    PresetBrowser& operator=(const PresetBrowser&) = delete;
    PresetBrowser(PresetBrowser&&) = delete;
    PresetBrowser& operator=(PresetBrowser&&) = delete;

    /** Shows the browser, remembering the current sound so a cancel can put it back. */
    void open();

    /** Hides it. With @p keep false, a browse that auditioned anything restores the sound from
        open(). */
    void close(bool keep);

    /** Re-reads the list from the library (after a save, a delete, a favourite). */
    void refresh();

    /** Called after the browser closes. */
    std::function<void()> onClosed;

    // Driven by the controls; public so the tests can drive them without a mouse.
    void setSearchText(const juce::String& text);
    void setSource(Source source);
    void setTag(const juce::String& tag);
    void selectRow(int row);

    [[nodiscard]] int numRows() const noexcept { return static_cast<int>(rows.size()); }

    [[nodiscard]] const PresetListing& row(int index) const { return rows[static_cast<std::size_t>(index)]; }

    [[nodiscard]] int selectedRow() const;
    [[nodiscard]] juce::StringArray tagChoices() const;

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    // ListBoxModel
    int getNumRows() override { return numRows(); }

    void paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool selected) override;
    void selectedRowsChanged(int lastRowSelected) override;
    void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    void returnKeyPressed(int lastRowSelected) override;

    void rebuild();
    void updateChips();
    [[nodiscard]] bool passes(const PresetListing& p) const;

    PresetAccess& access;
    std::vector<PresetListing> all;
    std::vector<PresetListing> rows;

    juce::TextEditor search;
    PlateButton allChip{ "ALL", TextStyle::Small };
    PlateButton factoryChip{ "FACTORY", TextStyle::Small };
    PlateButton userChip{ "USER", TextStyle::Small };
    PlateButton favouriteChip{ "FAV", TextStyle::Small };
    juce::ComboBox tagBox;
    PlateButton initButton{ "INIT", TextStyle::Small };
    PlateButton closeButton{ "CLOSE", TextStyle::Small };
    juce::ListBox list;

    Source source = Source::All;
    juce::String tag;
    juce::StringArray tagList; ///< every tag in the library, as the tag menu lists them
    juce::MemoryBlock stateAtOpen;
    bool auditioned = false;
    bool loadingFromSelection = false;
};

} // namespace relic::gui
