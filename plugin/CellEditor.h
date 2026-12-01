#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

/** Ctrl-click pop-up: three sliders for one cell, plus "original" and "new" squares
    you can click to hear the before/after. Changes apply live. */
class CellEditor : public juce::Component
{
public:
    CellEditor (SourceweaverProcessor&, int row, int col);
    ~CellEditor() override;   // records one undo step for everything changed in the pop-up

    /** "1/64   repeat x4" etc., relative to the current grid. -1 = grid. */
    static juce::String describeTiming (int noteLengthIndex, int quantizeIndex);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void push();
    void play (const src::CellValue&);

    SourceweaverProcessor& proc;
    int row, col;
    src::CellValue original;

    juce::Label title;
    juce::Slider volume, pan, pitch, chance;
    juce::Label volumeLabel, panLabel, pitchLabel, chanceLabel, timingLabel;
    juce::ComboBox timing;
    juce::TextButton revert { "Revert" };
    juce::Rectangle<int> originalSquare, newSquare;
};
