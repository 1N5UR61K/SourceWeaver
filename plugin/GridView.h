#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "source/PatternTools.h"

#include <array>
#include <functional>

/** The step grid (32 x 32, or 32 rows x 64 columns when widened): drawing, lines, erasing, selecting,
    moving, step lengths (drag a step's right edge) and per-cell editing. Scrolls sideways when its columns
    don't fit; Ctrl + mouse wheel zooms. */
class GridView : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    enum class Tool { draw, line, erase, select, move, timing, chance };

    // Special choices for the Timing tool (otherwise -1 = grid, or a note-length index).
    static constexpr int kTimingRandomRepeat  = -2;
    static constexpr int kTimingRandomStretch = -3;
    static constexpr int kTimingRandomAny     = -4;

    explicit GridView (SourceweaverProcessor&);

    void setTool (Tool t)               { tool = t; updateCursor(); repaint(); }
    Tool getTool() const                { return tool; }
    void setEraserSize (int cells)      { eraserSize = juce::jlimit (1, 16, cells); }
    void setVariation (float amount01)  { variation = juce::jlimit (0.0f, 1.0f, amount01); }
    float getVariation() const          { return variation; }
    void setGuide (bool on)             { guide = on; repaint(); }
    /** Mono: drawing allows only one step per column (the newest one wins). */
    void setMono (bool on)              { mono = on; }
    void setTimingChoice (int choice)   { timingChoice = choice; }
    void setChanceValue (float p)       { chanceValue = juce::jlimit (0.0f, 1.0f, p); }

    //--- selection and clipboard (each change is one undo step) -------------------
    const src::Selection& getSelection() const { return selection; }
    void setSelection (const src::Selection& s) { selection = s; selectionChanged(); }
    void selectAll();
    void clearSelection();
    bool hasClipboard() const { return ! clipboard.isEmpty(); }
    void copySelection();
    void cutSelection();
    void deleteSelection();
    /** Pastes at the cell under the mouse, or at the selection's corner (or the top-left). */
    void paste();
    void pasteAt (int row, int col);
    /** Copies the selection straight to its right and selects the copy (press again to continue). */
    void duplicate();
    /** Copies the selection `times` times to the right. */
    void repeat (int times);
    /** Moves the selection (or, with nothing selected, the whole grid) by whole cells, wrapping. */
    void nudge (int dRow, int dCol);
    void applyFunction (src::Function f, float amount = 0.0f);
    /** The cells the tools act on: the selected ones, or the whole grid with nothing selected. */
    src::Area getToolArea() const;

    /** A new step as drawn now (default values plus the Variation). */
    src::CellValue makeNewCell (juce::Random&) const;
    /** The length new steps get: one Grid unit (in columns, 1/24 steps). */
    float drawLength() const;
    /** Where a new step drawn at this column starts (on the Grid's lines when the Grid is whole columns). */
    int snapColumn (int col) const;
    /** True when the cell lies inside a longer step that starts to its left. */
    static bool coveredBy (const src::CellGrid&, int row, int col);
    /** True when the point in time (in 24ths of a column) is inside a step or hit that starts before it. */
    static bool coveredAt (const src::CellGrid&, int row, int pos);
    /** The Grid size in 24ths of a column (a column is a 1/16: 1/16 = 24, 1/32 = 12, 1/8 = 48, 1/16T = 16). */
    int  unit24() const;
    /** Puts a new step of the Grid's size at `pos` (24ths of a column, on the Grid). False if there is no room. */
    bool placeAt (src::CellGrid&, int row, int pos, const src::CellValue& fresh) const;

    /** Zoom (Ctrl + mouse wheel): 1 = square cells. Columns never get narrower than the grid's room allows. */
    void  setZoom (float z, float anchorX = 0.0f);
    float getZoom() const { return zoom; }
    void  setScrollX (float x);
    float getScrollX() const { return scrollX; }
    float getColumn0X() const { return origin.x; }
    bool  isScrollable() const { return hbar.isVisible(); }
    /** The zoom changed (the window may give the grid more room). */
    std::function<void()> onZoomChanged;
    /** Cell size or scroll position changed (the loop bar follows). */
    std::function<void()> onLayoutChanged;

    /** Called with (row, column) under the mouse, or (-1, -1) when it leaves. */
    std::function<void (int, int)> onHover;
    /** After each edit (so the window can refresh Undo/Redo). */
    std::function<void()> onEdited;
    std::function<void()> onSelectionChanged;
    /** Keyboard cursor (arrow keys). Up / Down change the row, Left / Right the column. */
    void moveCursor (int dRow, int dCol, bool extendSelection);
    void setCursor (int row, int col);
    int  getCursorRow() const { return cursorRow; }
    int  getCursorCol() const { return cursorCol; }
    bool isCursorShown() const { return cursorShown; }
    /** Enter: adds a step at the cursor, or removes the one there (one undo step). */
    void toggleAtCursor();
    /** Delete: removes the step at the cursor (returns false if the cursor isn't showing). */
    bool deleteAtCursor();
    /** Backspace with nothing selected: removes every step (one undo step). */
    void clearAll();
    /** The cursor moved to (row, column). */
    std::function<void (int, int)> onCursorMoved;

    /** The end line was dragged to a new number of steps. */
    std::function<void()> onLengthChanged;

    /** Alt-click on a cell. */
    std::function<void (int, int, juce::Rectangle<int>)> onCellDialog;

    juce::Rectangle<int> getCellBounds (int row, int col) const;
    float getCellSize() const { return cellH; }     // row height
    float getCellWidth() const { return cellW; }
    int   getColumns() const;
    /** The width the grid needs for its columns at a given height (square cells). */
    static int widthFor (int height, int columns) { return (int) std::floor ((float) height / (float) src::kNumRows) * columns; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    juce::ScrollBar hbar { false };
    float zoom = 1.0f, scrollX = 0.0f;
    bool  inLayout = false;
    enum class Gesture { none, paint, erase, editAxes, setTiming, resetTiming, setChance, resetChance,
                         line, selectRect, editSelection, moveAll, moveRow, moveColumn, resizeLength, dragEnd, dragStart };

    void timerCallback() override;
    bool cellAt (juce::Point<float> p, int& row, int& col) const;
    /** A new step at `pos` (24ths of a column; -1 = on the Grid at this column), heard when stopped. */
    void placeCell (int row, int col, int pos = -1);
    void eraseAt (int row, int col, int pos = -1);
    /** True when the Grid isn't whole columns (steps then start inside columns: sub-steps). */
    bool subMode() const;
    /** The Grid position under the point, in 24ths of a column (the start of the Grid step it is in). */
    int  posAt (juce::Point<float> p) const;
    int  snapPos (int pos) const;
    static bool subSlotUsed (const src::CellValue&, int offset);   // does a hit (or the step) play at that 24th?
    /** Draws (or erases) every Grid step between two positions, on the rows of the line between them. */
    void applyAlongPositions (int r0, int p0, int r1, int p1);
    void applyAt (int row, int col);
    void applyAlongLine (int r0, int c0, int r1, int c1);
    int  pickTiming();
    void updateCursor();
    void drawLinePreview (int row, int pos, bool snap);
    void edit (const std::function<void (src::CellGrid&)>& change);   // one undo step
    void selectionChanged();
    void paintSelection (juce::Graphics&);
    /** The active step whose right end (its length) is under the point, or false. */
    bool lengthEdgeAt (juce::Point<float> p, int& row, int& col) const;
    /** True when the point is on the pattern's end line (which can be dragged). */
    bool overEndLine (juce::Point<float> p) const;
    bool overStartLine (juce::Point<float> p) const;   // the loop start line (drag it like the end line)
    bool hoverEnd = false, hoverStart = false;

    SourceweaverProcessor& proc;
    src::Pattern& pat() { return proc.getEngine().getPattern(); }

    Tool tool = Tool::draw;
    int eraserSize = 1;
    float variation = 0.0f;
    bool guide = true;
    bool mono = false;
    int timingChoice = -1;
    float chanceValue = 0.5f;

    float cellW = 10.0f, cellH = 10.0f;
    juce::Point<float> origin;

    Gesture gesture = Gesture::none;
    int lastRow = -1, lastCol = -1, lastPos = 0;
    int anchorRow = -1, anchorCol = -1, anchorPos = 0;
    int editRow = -1, editCol = -1;
    src::CellValue editStart;
    bool editPitchMode = false;
    bool overLengthEdge = false;
    juce::Point<float> editAnchor;

    // Saved at the start of a drag, so the preview can be recomputed from it on every move.
    src::CellGrid baseGrid {};
    src::Selection baseSelection;
    int64_t lineSeed = 1;

    src::Selection selection;
    src::Clip clipboard;

    int hoverRow = -1, hoverCol = -1;
    int cursorRow = 0, cursorCol = 0, cursorAnchorRow = -1, cursorAnchorCol = -1;
    bool cursorShown = false;
    int lastPlayhead = -1;
    std::array<float, src::kNumRows * src::kNumSteps> flash {};
    juce::Random random;
};
