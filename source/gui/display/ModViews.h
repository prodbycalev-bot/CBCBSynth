#pragma once

#include "ModRouting.h"
#include "theme/Layout.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace relic::gui
{

/** The node-based MODULATION MATRIX: sources, operators and destinations as pills, routes as
    glowing bezier cables between their ports. Draws the shared ModRouting. */
class ModGraphView final : public juce::Component, private juce::ChangeListener
{
public:
    /** @param origin  the editor-space box this view occupies; node positions in Layout.h are
                       absolute and are converted with it */
    ModGraphView(ModRouting& routing, layout::Box origin);
    ~ModGraphView() override;

    void paint(juce::Graphics& g) override;

    /** Port centres in this view's coordinates, for the cable tests. */
    [[nodiscard]] juce::Point<float> sourcePort(int index) const;
    [[nodiscard]] juce::Point<float> operatorInPort(int index) const;
    [[nodiscard]] juce::Point<float> operatorOutPort(int index) const;
    [[nodiscard]] juce::Point<float> destinationPort(int index) const;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }

    void paintNode(juce::Graphics& g,
                   juce::Rectangle<float> area,
                   const ModRouting::Node& node,
                   const juce::String& suffix,
                   bool inPort,
                   bool outPort,
                   bool chevron) const;

    ModRouting& routing;
    layout::Box origin;
};

/** The right-hand MOD MATRIX list: the first four routes as Source / Amount / Destination rows. */
class ModListView final : public juce::Component, private juce::ChangeListener
{
public:
    ModListView(ModRouting& routing, layout::Box origin);
    ~ModListView() override;

    void paint(juce::Graphics& g) override;

    static constexpr int kRows = 4;

private:
    void changeListenerCallback(juce::ChangeBroadcaster*) override { repaint(); }

    ModRouting& routing;
    layout::Box origin;
};

} // namespace relic::gui
