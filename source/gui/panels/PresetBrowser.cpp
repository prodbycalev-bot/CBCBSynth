#include "PresetBrowser.h"

#include "theme/Layout.h"
#include "theme/Paint.h"
#include "theme/RelicLookAndFeel.h"
#include "theme/Tokens.h"

namespace relic::gui
{

namespace t = tokens;
namespace B = layout::browser;

namespace
{
constexpr const char* kAllTags = "All tags";
} // namespace

PresetBrowser::PresetBrowser(PresetAccess& accessToUse)
    : access(accessToUse)
{
    setTitle("Preset browser");
    setWantsKeyboardFocus(true);
    setFocusContainerType(FocusContainerType::keyboardFocusContainer);

    search.setTextToShowWhenEmpty("Search presets", t::c(t::colour::kTextDim));
    search.setTitle("Search presets");
    search.onTextChange = [this] { rebuild(); };
    search.onReturnKey = [this]
    {
        if (list.isShowing())
            list.grabKeyboardFocus();
    };
    search.onEscapeKey = [this] { close(false); };
    addAndMakeVisible(search);

    const auto chip = [this](PlateButton& b, Source s)
    {
        b.setClickingTogglesState(false);
        b.onClick = [this, s] { setSource(s); };
        addAndMakeVisible(b);
    };
    chip(allChip, Source::All);
    chip(factoryChip, Source::Factory);
    chip(userChip, Source::User);
    chip(favouriteChip, Source::Favourites);
    allChip.setTitle("All presets");
    factoryChip.setTitle("Factory presets");
    userChip.setTitle("User presets");
    favouriteChip.setTitle("Favourite presets");

    tagBox.setTitle("Tag filter");
    tagBox.onChange = [this]
    {
        const auto text = tagBox.getText();
        setTag(text == kAllTags ? juce::String{} : text);
    };
    addAndMakeVisible(tagBox);

    initButton.setTitle("Load the Init patch");
    initButton.onClick = [this]
    {
        access.loadInit();
        auditioned = true;
        refresh();
    };
    addAndMakeVisible(initButton);

    closeButton.setTitle("Close the browser and keep the sound from when it opened");
    closeButton.onClick = [this] { close(false); };
    addAndMakeVisible(closeButton);

    list.setModel(this);
    list.setRowHeight(B::kRowHeight);
    list.setTitle("Presets");
    list.setColour(juce::ListBox::backgroundColourId, t::c(t::colour::kPanelDeep));
    list.setColour(juce::ListBox::outlineColourId, t::c(t::colour::kPlateBorder));
    list.setOutlineThickness(1);
    addAndMakeVisible(list);

    updateChips();
}

PresetBrowser::~PresetBrowser()
{
    list.setModel(nullptr);
}

void PresetBrowser::open()
{
    stateAtOpen = access.captureState();
    auditioned = false;
    refresh();
    setVisible(true);
    toFront(false);
    if (isShowing())
        list.grabKeyboardFocus();
}

void PresetBrowser::close(bool keep)
{
    if (!keep && auditioned)
        access.restoreState(stateAtOpen);

    auditioned = false;
    stateAtOpen.reset();
    setVisible(false);

    if (onClosed)
        onClosed();
}

void PresetBrowser::refresh()
{
    all = access.presets();

    // The tag menu lists every tag the library has, keeping the current choice if it still exists.
    juce::StringArray tags;
    for (const auto& p : all)
        tags.addArray(p.tags);
    tags.removeDuplicates(true);
    tags.sortNatural();
    tagList = tags;

    tagBox.clear(juce::dontSendNotification);
    tagBox.addItem(kAllTags, 1);
    for (int i = 0; i < tags.size(); ++i)
        tagBox.addItem(tags[i], i + 2);

    if (!tags.contains(tag, true))
        tag = {};
    tagBox.setText(tag.isEmpty() ? juce::String{ kAllTags } : tag, juce::dontSendNotification);

    rebuild();
}

juce::StringArray PresetBrowser::tagChoices() const
{
    juce::StringArray out{ kAllTags };
    out.addArray(tagList);
    return out;
}

bool PresetBrowser::passes(const PresetListing& p) const
{
    if (source == Source::Factory && !p.factory)
        return false;
    if (source == Source::User && p.factory)
        return false;
    if (source == Source::Favourites && !p.favourite)
        return false;
    if (tag.isNotEmpty() && !p.tags.contains(tag, true))
        return false;

    juce::StringArray words;
    words.addTokens(search.getText(), " \t", "\"");
    words.removeEmptyStrings();

    for (const auto& w : words)
    {
        auto found = p.name.containsIgnoreCase(w) || p.author.containsIgnoreCase(w) ||
                     p.description.containsIgnoreCase(w);
        for (const auto& tagText : p.tags)
            found = found || tagText.containsIgnoreCase(w);
        if (!found)
            return false;
    }

    return true;
}

void PresetBrowser::rebuild()
{
    rows.clear();
    for (const auto& p : all)
        if (passes(p))
            rows.push_back(p);

    list.updateContent();

    // Show the current preset selected, without loading it again.
    const auto current = access.currentKey();
    const juce::ScopedValueSetter<bool> quiet{ loadingFromSelection, true };
    list.deselectAllRows();
    for (int i = 0; i < numRows(); ++i)
        if (rows[static_cast<std::size_t>(i)].key == current)
        {
            list.selectRow(i);
            break;
        }

    repaint();
}

void PresetBrowser::setSearchText(const juce::String& text)
{
    // TextEditor posts its change message to the message loop; filter now instead.
    search.setText(text, false);
    rebuild();
}

void PresetBrowser::setSource(Source s)
{
    source = s;
    updateChips();
    rebuild();
}

void PresetBrowser::setTag(const juce::String& newTag)
{
    tag = newTag;
    tagBox.setText(tag.isEmpty() ? juce::String{ kAllTags } : tag, juce::dontSendNotification);
    rebuild();
}

void PresetBrowser::selectRow(int row)
{
    list.selectRow(row);
}

int PresetBrowser::selectedRow() const
{
    return list.getSelectedRow();
}

void PresetBrowser::updateChips()
{
    allChip.setToggleState(source == Source::All, juce::dontSendNotification);
    factoryChip.setToggleState(source == Source::Factory, juce::dontSendNotification);
    userChip.setToggleState(source == Source::User, juce::dontSendNotification);
    favouriteChip.setToggleState(source == Source::Favourites, juce::dontSendNotification);
}

void PresetBrowser::selectedRowsChanged(int lastRowSelected)
{
    repaint(); // the description footer follows the selection

    if (loadingFromSelection || lastRowSelected < 0 || lastRowSelected >= numRows())
        return;

    // Audition: selecting is loading. A preset that fails to load leaves the sound as it was.
    juce::String error;
    if (access.load(rows[static_cast<std::size_t>(lastRowSelected)].key, error))
        auditioned = true;
}

void PresetBrowser::listBoxItemDoubleClicked(int, const juce::MouseEvent&)
{
    close(true);
}

void PresetBrowser::returnKeyPressed(int)
{
    close(true);
}

bool PresetBrowser::keyPressed(const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close(false);
        return true;
    }

    if (key == juce::KeyPress::returnKey)
    {
        close(true);
        return true;
    }

    return false;
}

void PresetBrowser::paintListBoxItem(int rowNumber, juce::Graphics& g, int width, int height, bool selected)
{
    if (rowNumber < 0 || rowNumber >= numRows())
        return;

    const auto& p = rows[static_cast<std::size_t>(rowNumber)];
    auto area = juce::Rectangle<int>{ 0, 0, width, height };

    if (selected)
    {
        g.setColour(t::c(t::colour::kAccentDeep));
        g.fillRect(area);
    }

    // The star, filled for a favourite; drawn as a shape as well as a colour (accessibility).
    const auto starArea = area.removeFromLeft(B::kStarWidth).toFloat().reduced(5.0f);
    juce::Path star;
    star.addStar(starArea.getCentre(), 5, starArea.getWidth() * 0.22f, starArea.getWidth() * 0.5f);
    g.setColour(p.favourite ? t::c(t::colour::kAccent)
                            : t::c(t::colour::kTextDim).withAlpha(t::alpha::kDisabledText));
    if (p.favourite)
        g.fillPath(star);
    else
        g.strokePath(star, juce::PathStrokeType{ 1.0f });

    const auto sourceArea = area.removeFromRight(B::kSourceWidth);
    const auto categoryArea = area.removeFromRight(B::kCategoryWidth);

    g.setFont(juce::Font{ RelicLookAndFeel::fontFor(list, TextStyle::Control) });
    g.setColour(selected ? t::c(t::colour::kLogoPink) : t::c(t::colour::kText));
    g.drawFittedText(p.name, area.reduced(4, 0), juce::Justification::centredLeft, 1);

    g.setFont(juce::Font{ RelicLookAndFeel::fontFor(list, TextStyle::Small) });
    g.setColour(t::c(t::colour::kTextDim));
    g.drawFittedText(p.category, categoryArea, juce::Justification::centredLeft, 1);
    g.drawFittedText(
        p.factory ? "Factory" : "User", sourceArea.reduced(4, 0), juce::Justification::centredRight, 1);
}

void PresetBrowser::paint(juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();
    paint::panel(g, *this, bounds);

    // The selected preset's description and tags, under the list.
    auto footer = getLocalBounds().reduced(B::kPad).removeFromBottom(B::kDescriptionHeight);
    const auto selected = selectedRow();

    if (selected >= 0 && selected < numRows())
    {
        const auto& p = rows[static_cast<std::size_t>(selected)];
        g.setColour(t::c(t::colour::kText));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Small) });
        const auto tagsLine = p.tags.joinIntoString("  ·  ");
        g.drawFittedText(
            p.description, footer.removeFromTop(footer.getHeight() * 2 / 3), juce::Justification::topLeft, 2);
        g.setColour(t::c(t::colour::kAccentMid));
        g.drawFittedText(tagsLine + (p.author.isNotEmpty() ? "   by " + p.author : juce::String{}),
                         footer,
                         juce::Justification::centredLeft,
                         1);
    }
    else if (numRows() == 0)
    {
        g.setColour(t::c(t::colour::kTextDim));
        g.setFont(juce::Font{ RelicLookAndFeel::fontFor(*this, TextStyle::Small) });
        g.drawFittedText("No presets match.", footer, juce::Justification::centredLeft, 1);
    }
}

void PresetBrowser::resized()
{
    auto area = getLocalBounds().reduced(B::kPad);
    auto top = area.removeFromTop(B::kControlHeight);

    search.setBounds(top.removeFromLeft(B::kSearchWidth));
    top.removeFromLeft(B::kRowGap);
    for (auto* chip : { &allChip, &factoryChip, &userChip, &favouriteChip })
    {
        chip->setBounds(top.removeFromLeft(B::kChipWidth));
        top.removeFromLeft(B::kRowGap / 2);
    }
    top.removeFromLeft(B::kRowGap);
    closeButton.setBounds(top.removeFromRight(B::kButtonWidth));
    top.removeFromRight(B::kRowGap / 2);
    initButton.setBounds(top.removeFromRight(B::kButtonWidth));
    top.removeFromRight(B::kRowGap);
    tagBox.setBounds(top.removeFromRight(B::kTagWidth));

    area.removeFromTop(B::kRowGap);
    area.removeFromBottom(B::kDescriptionHeight + B::kRowGap);
    list.setBounds(area);
}

} // namespace relic::gui
