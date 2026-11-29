#include "RowList.h"
#include "Look.h"

RowList::RowList (SourcererProcessor& p) : proc (p)
{
    setTooltip ("The Source: one sample per row.\nClick a name to hear it and show its settings on the right.\n"
                "Double-click or right-click to load or clear a sample. You can also drop audio files here.");
}

void RowList::setLayout (float originY, float cellSize)
{
    top = originY;
    cell = cellSize;
    repaint();
}

int RowList::rowAt (float y) const
{
    const int r = (int) std::floor ((y - top) / cell);
    return juce::isPositiveAndBelow (r, src::kNumRows) ? r : -1;
}

void RowList::paint (juce::Graphics& g)
{
    g.fillAll (look::background);
    const float fontH = juce::jlimit (7.0f, 13.0f, cell - 1.0f);
    g.setFont (juce::FontOptions (fontH));

    for (int row = 0; row < src::kNumRows; ++row)
    {
        const float y = top + (float) row * cell;
        const auto area = juce::Rectangle<float> (0.0f, y, (float) getWidth() - 4.0f, cell - 1.0f);

        if (row == selectedRow)
        {
            g.setColour (look::accent.withAlpha (row == hoverRow ? 0.4f : 0.28f));
            g.fillRect (area);
        }
        else if (row == hoverRow)
        {
            g.setColour (look::panel.brighter (0.15f));
            g.fillRect (area);
        }
        else if (row % 8 == 0 || row % 4 == 0)
        {
            g.setColour (look::panel.withAlpha (row % 8 == 0 ? 0.9f : 0.4f));
            g.fillRect (area);
        }

        const bool empty = proc.isSlotEmpty (row);
        const auto num = juce::String (row + 1).paddedLeft ('0', 2);
        g.setColour (look::textDim);
        g.drawText (num, area.withWidth (20.0f).translated (2.0f, 0.0f), juce::Justification::centredLeft, false);
        g.setColour (empty ? look::textDim.withAlpha (0.5f) : look::text);
        g.drawText (empty ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")) : proc.getSlotName (row),
                    area.withTrimmedLeft (24.0f), juce::Justification::centredLeft, true);
    }
}

void RowList::mouseDown (const juce::MouseEvent& e)
{
    const int row = rowAt (e.position.y);
    if (row < 0) return;

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Row " + juce::String (row + 1));
        m.addItem (1, "Load sample...");
        m.addItem (2, "Listen", ! proc.isSlotEmpty (row));
        m.addItem (3, "Clear this slot", ! proc.isSlotEmpty (row));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                         [this, row] (int result)
                         {
                             if (result == 1 && onLoadRequest) onLoadRequest (row);
                             if (result == 2) proc.auditionSlot (row);
                             if (result == 3) proc.clearSlot (row);
                         });
        return;
    }

    selectedRow = row;
    if (onSelect) onSelect (row);
    repaint();

    if (proc.isSlotEmpty (row))
    {
        if (onLoadRequest) onLoadRequest (row);
    }
    else
    {
        proc.auditionSlot (row);
    }
}

void RowList::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int row = rowAt (e.position.y);
    if (row >= 0 && ! proc.isSlotEmpty (row) && onLoadRequest)
        onLoadRequest (row);
}

void RowList::mouseMove (const juce::MouseEvent& e)
{
    const int row = rowAt (e.position.y);
    if (row != hoverRow)
    {
        hoverRow = row;
        if (onHover) onHover (row);
        repaint();
    }
}

void RowList::mouseExit (const juce::MouseEvent&)
{
    hoverRow = -1;
    if (onHover) onHover (-1);
    repaint();
}
