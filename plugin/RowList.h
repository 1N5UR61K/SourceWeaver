#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

#include <functional>

/** The sample names next to each grid row. Click = listen, right-click = menu. */
class RowList : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit RowList (SourcererProcessor&);

    /** Keeps the rows lined up with the grid. */
    void setLayout (float originY, float cellSize);
    int  rowAt (float y) const;

    std::function<void (int)> onLoadRequest;   // "Load sample..." for a row
    std::function<void (int)> onHover;         // row under the mouse, or -1
    std::function<void (int)> onSelect;        // row clicked (its settings show in the Sound panel)

    void setSelectedRow (int row) { selectedRow = row; repaint(); }
    int  getSelectedRow() const   { return selectedRow; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    SourcererProcessor& proc;
    float top = 0.0f, cell = 10.0f;
    int hoverRow = -1;
    int selectedRow = 0;
};
