#pragma once
// The loop bar above the grid (like Recursive's sampler loop bar): the part of the pattern that plays.
// Drag its left edge = loop start, its right edge = loop end (the number of steps), the middle = move the
// whole loop (it keeps its length, and keeps playing, so it can be played like a grain position).
// Ctrl + drag anywhere on the bar always moves it; Ctrl + click outside the loop jumps it there.
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "Look.h"

class LoopBar : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    explicit LoopBar (SourceweaverProcessor& p) : proc (p)
    {
        setTooltip ("Loop: drag the left edge to set where the pattern starts looping, the right edge for where it ends "
                    "(the number of steps). Drag the bar to move the loop (it keeps its length and keeps playing, like a "
                    "grain position). Ctrl + drag anywhere on the bar always moves it; Ctrl + click jumps it there.");
        startTimerHz (15);
    }

    /** Lines the bar up with the grid: the width of one column, how many there are, and where column 0 is
        (left of the bar when the grid is scrolled). */
    void setLayout (float columnWidth, int numColumns, float column0X = 0.0f)
    {
        cellW = columnWidth; cols = numColumns; x0 = column0X; repaint();
    }
    std::function<void()> onChanged;

    // For the headless test.
    enum Handle { none, start, end, move };
    Handle handleAt (juce::Point<float> p, bool ctrl) const
    {
        const float xs = xOf (loopStart()), xe = x0 + (float) loopEndSteps() * cellW;
        if (ctrl) return move;
        const float grab = juce::jmax (5.0f, juce::jmin (8.0f, cellW * 0.4f));
        if (std::abs (p.x - xe) <= grab) return end;
        if (std::abs (p.x - xs) <= grab) return start;
        if (p.x > xs && p.x < xe) return move;
        return none;
    }

    void paint (juce::Graphics& g) override
    {
        auto bar = getLocalBounds().toFloat().withX (x0).withWidth (cellW * (float) cols);
        g.setColour (look::cellOff);
        g.fillRoundedRectangle (bar, 3.0f);
        const float xs = xOf (loopStart()), xe = x0 + (float) loopEndSteps() * cellW;   // (may end on a quarter step)
        auto lp = juce::Rectangle<float> (xs, bar.getY(), juce::jmax (2.0f, xe - xs), bar.getHeight());
        g.setColour (look::accent.withAlpha (drag == move ? 0.75f : 0.5f));
        g.fillRoundedRectangle (lp, 3.0f);
        g.setColour (look::accent.brighter (0.3f));
        g.fillRect (juce::Rectangle<float> (xs, bar.getY(), drag == start || hover == start ? 4.0f : 3.0f, bar.getHeight()));
        const float ew = drag == end || hover == end ? 4.0f : 3.0f;
        g.fillRect (juce::Rectangle<float> (xe - ew, bar.getY(), ew, bar.getHeight()));
        if (lp.getWidth() > 70.0f)
        {
            g.setColour (look::background);
            g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            g.drawText ("LOOP  " + juce::String (loopStart() + 1) + " - " + stepsText (loopEndSteps()), lp, juce::Justification::centred);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        const auto h = handleAt (e.position, e.mods.isCtrlDown() || e.mods.isCommandDown());
        if (h != hover) { hover = h; repaint(); }
        setMouseCursor (h == start || h == end ? juce::MouseCursor::LeftRightResizeCursor
                        : h == move           ? juce::MouseCursor::DraggingHandCursor
                                              : juce::MouseCursor::NormalCursor);
    }
    void mouseExit (const juce::MouseEvent&) override { hover = none; repaint(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const bool ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
        drag = handleAt (e.position, ctrl);
        s0 = loopStart();
        e0 = loopEnd();
        grab = colAt (e.position.x);
        // Ctrl + click outside the loop: the loop jumps there (centred on the click), then follows the drag.
        if (ctrl && (grab < s0 || grab >= e0))
        {
            const int w = e0 - s0;
            setLoop (juce::jlimit (0, cols - w, (int) std::lround (grab - w * 0.5)), w);
            s0 = loopStart(); e0 = loopEnd();
        }
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        const double c = colAt (e.position.x);
        if (drag == start)    setEdges (juce::jlimit (0, e0 - 1, (int) std::lround (c)), e0);
        else if (drag == end) setEdges (s0, juce::jlimit (s0 + 1, cols, (int) std::lround (c)));
        else if (drag == move)
        {
            const int w = e0 - s0;
            setLoop (juce::jlimit (0, cols - w, s0 + (int) std::lround (c - grab)), w);
        }
    }

    void mouseUp (const juce::MouseEvent&) override { drag = none; repaint(); }

    int loopStart() const { return proc.getEngine().getLoopStart(); }
    int loopEnd() const   { return proc.getEngine().getPatternLength(); }
    double loopEndSteps() const { return proc.getEngine().getPatternSteps(); }
    static juce::String stepsText (double v)
    {
        return std::abs (v - std::round (v)) < 0.01 ? juce::String ((int) std::lround (v)) : juce::String (v, 2);
    }

private:
    float xOf (int col) const { return x0 + (float) col * cellW; }
    double colAt (float x) const { return cellW > 0.0f ? (double) (x - x0) / (double) cellW : 0.0; }
    void setLoop (int startCol, int width) { setEdges (startCol, startCol + width); }
    void setEdges (int s, int e)
    {
        auto& engine = proc.getEngine();
        if (s == loopStart() && e == loopEnd()) return;
        // The end first when growing to the right, the start first otherwise, so the start never passes the end.
        // (An unchanged end keeps a length that ends on a quarter step.)
        if (e > loopEnd()) { engine.setPatternLength (e); engine.setLoopStart (s); }
        else               { engine.setLoopStart (s); if (e != loopEnd()) engine.setPatternLength (e); }
        repaint();
        if (onChanged) onChanged();
    }
    void timerCallback() override
    {
        const int s = loopStart(), e = proc.getEngine().getPatternQuarters();
        if (s != shownS || e != shownE) { shownS = s; shownE = e; repaint(); }
    }

    SourceweaverProcessor& proc;
    float cellW = 16.0f, x0 = 0.0f;
    int cols = 32;
    Handle drag = none, hover = none;
    int s0 = 0, e0 = 32, shownS = -1, shownE = -1;
    double grab = 0.0;
};
