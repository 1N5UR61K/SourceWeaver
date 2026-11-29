#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

#include <array>
#include <functional>

/** The 32 x 32 step grid: drawing, erasing, per-cell volume/pan/pitch dragging. */
class GridView : public juce::Component, private juce::Timer
{
public:
    enum class Tool { draw, erase, timing, chance };

    // Special choices for the Timing tool (otherwise -1 = grid, or a note-length index).
    static constexpr int kTimingRandomRepeat  = -2;
    static constexpr int kTimingRandomStretch = -3;
    static constexpr int kTimingRandomAny     = -4;

    explicit GridView (SourcererProcessor&);

    void setTool (Tool t)               { tool = t; updateCursor(); }
    void setEraserSize (int cells)      { eraserSize = juce::jlimit (1, 16, cells); }
    void setVariation (float amount01)  { variation = juce::jlimit (0.0f, 1.0f, amount01); }
    void setGuide (bool on)             { guide = on; repaint(); }
    /** Mono: drawing allows only one step per column (the newest one wins). */
    void setMono (bool on)              { mono = on; }
    void setTimingChoice (int choice)   { timingChoice = choice; }
    void setChanceValue (float p)       { chanceValue = juce::jlimit (0.0f, 1.0f, p); }

    /** Called with (row, column) under the mouse, or (-1, -1) when it leaves. */
    std::function<void (int, int)> onHover;
    /** After each mouse gesture (so the window can refresh Undo/Redo). */
    std::function<void()> onEdited;
    /** Ctrl-click on a cell. */
    std::function<void (int, int, juce::Rectangle<int>)> onCellDialog;

    juce::Rectangle<int> getCellBounds (int row, int col) const;
    float getCellSize() const { return cellSize; }

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    enum class Gesture { none, paint, erase, editAxes, setTiming, resetTiming, setChance, resetChance };

    void timerCallback() override;
    bool cellAt (juce::Point<float> p, int& row, int& col) const;
    void placeCell (int row, int col);
    void eraseAt (int row, int col);
    void applyAt (int row, int col);
    void applyAlongLine (int r0, int c0, int r1, int c1);
    int  pickTiming();
    void updateCursor();

    SourcererProcessor& proc;
    src::Pattern& pattern;

    Tool tool = Tool::draw;
    int eraserSize = 1;
    float variation = 0.0f;
    bool guide = true;
    bool mono = false;
    int timingChoice = -1;
    float chanceValue = 0.5f;

    float cellSize = 10.0f;
    juce::Point<float> origin;

    Gesture gesture = Gesture::none;
    int lastRow = -1, lastCol = -1;
    int editRow = -1, editCol = -1;
    src::CellValue editStart;
    bool editPitchMode = false;
    juce::Point<float> editAnchor;

    int hoverRow = -1, hoverCol = -1;
    int lastPlayhead = -1;
    std::array<float, src::kNumRows * src::kNumSteps> flash {};
    juce::Random random;
};
