#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

#include <array>
#include <functional>
#include <vector>

/** The sample names next to each grid row. Click = listen, right-click = menu. */
class RowList : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit RowList (SourceweaverProcessor&);

    /** Keeps the rows lined up with the grid. */
    void setLayout (float originY, float cellSize);
    int  rowAt (float y) const;

    std::function<void (int)> onLoadRequest;   // "Load sample..." for a row
    std::function<void (int)> onHover;         // row under the mouse, or -1
    std::function<void (int)> onSelect;        // selection changed; the row passed is the main one shown
    std::function<void (int)> onWidthDrag;     // dragging the right edge: the new width wanted
    std::function<void()>     onWidthDragEnd;
    std::function<void()>     onFxChanged;     // a row's FX route changed (the Sound panel shows it too)

    /** Selects just this row. */
    void setSelectedRow (int row);
    int  getSelectedRow() const   { return selectedRow; }
    /** Every selected row (Ctrl-click adds/removes one, Shift-click selects a range). Always includes the main row. */
    std::vector<int> getSelectedRows() const;
    bool isRowSelected (int row) const { return juce::isPositiveAndBelow (row, src::kNumRows) && selected[(size_t) row]; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::String getTooltip() override;

    /** Plays the row's sample (or MIDI note) if Pre-listen is on. */
    void preListen (int row);
    static constexpr int kEdge = 6;   // the draggable right edge
    static constexpr int kMSWidth = 15;    // the mute (M) and solo (S) boxes, far left
    static constexpr int kArmWidth = 16;   // the record-arm circle before each row number
    static constexpr int kLead = 2 * kMSWidth + kArmWidth;   // everything before the row number
    static constexpr int kFxWidth = 26;    // the FX tag (1 / 2 / 1+2 / Dry) at the end of a row, while a Recursive is on
    /** Where a row's FX tag sits (empty when it has none: no Recursive, or no sample in the row). */
    juce::Rectangle<float> fxTagBounds (int row) const;
    /** Sets the FX route (0 = 1, 1 = 2, 2 = 1+2, 3 = Dry) of this row, or of every selected row if it is selected. */
    void setFxRoute (int row, int route);
    /** How lit a row is by incoming MIDI (1 = a note held or just played, fading to 0). */
    float getMidiGlow (int row) const { return juce::isPositiveAndBelow (row, src::kNumRows) ? midiGlow[(size_t) row] : 0.0f; }
    void  updateMidiIn();   // (the timer calls this; tests can too)

private:
    SourceweaverProcessor& proc;
    float top = 0.0f, cell = 10.0f;
    int hoverRow = -1;
    bool overEdge = false, draggingEdge = false, overArm = false;
    int armHover = -1;
    int msHover = 0, msHoverRow = -1;   // 1 = over M, 2 = over S
    int fxHoverRow = -1;
    int dragStartWidth = 0;
    juce::String generalTip;
    int selectedRow = 0;
    std::array<bool, src::kNumRows> selected { true };
    std::array<float, src::kNumRows> midiGlow {};
    std::array<juce::uint32, src::kNumRows> midiSeen {};
    void timerCallback() override { updateMidiIn(); }
};
