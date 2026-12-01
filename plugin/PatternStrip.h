#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

#include <functional>

/** The 16 pattern buttons. Click = choose (switches at the end of the playing pattern),
    right-click = copy / paste / clear / save / load. */
class PatternStrip : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit PatternStrip (SourceweaverProcessor&);

    /** Called after anything changed a pattern (so the window can refresh). */
    std::function<void()> onChanged;
    std::function<void (int)> onSaveRequest;   // save pattern n to a file
    std::function<void (int)> onLoadRequest;   // load a file into pattern n

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

    // Pattern clipboard (shared by the right-click menu).
    void copyPattern (int index);
    void pastePattern (int index);   // one undo step (the pattern is selected first)
    void clearPattern (int index);   // one undo step

private:
    void timerCallback() override { repaint(); }
    juce::Rectangle<float> boxFor (int index) const;
    int indexAt (juce::Point<float>) const;

    SourceweaverProcessor& proc;
    bool hasClip = false;
    juce::ValueTree clip;
};
