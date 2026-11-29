#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

/** Ctrl-click pop-up: three sliders for one cell, plus "original" and "new" squares
    you can click to hear the before/after. Changes apply live. */
class CellEditor : public juce::Component
{
public:
    CellEditor (SourcererProcessor&, int row, int col);
    ~CellEditor() override;   // records one undo step for everything changed in the pop-up

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void push();
    void play (const src::CellValue&);

    SourcererProcessor& proc;
    int row, col;
    src::CellValue original;

    juce::Label title;
    juce::Slider volume, pan, pitch;
    juce::Label volumeLabel, panLabel, pitchLabel;
    juce::TextButton revert { "Revert" };
    juce::Rectangle<int> originalSquare, newSquare;
};
