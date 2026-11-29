#include "GridView.h"
#include "Look.h"
#include "source/Timing.h"

using src::kNumSteps;
using src::kNumRows;

namespace
{
constexpr int kGuideArea = 8;   // the guide splits the 32 x 32 grid into 4 x 4 areas of 8 x 8
}

GridView::GridView (SourcererProcessor& p)
    : proc (p), pattern (p.getEngine().getPattern())
{
    setOpaque (true);
    setWantsKeyboardFocus (false);
    updateCursor();
    startTimerHz (30);
}

void GridView::resized()
{
    const float side = (float) juce::jmin (getWidth(), getHeight());
    cellSize = std::floor (side / (float) kNumSteps);
    const float used = cellSize * (float) kNumSteps;
    origin = { std::floor (((float) getWidth() - used) * 0.5f), std::floor (((float) getHeight() - used) * 0.5f) };
}

juce::Rectangle<int> GridView::getCellBounds (int row, int col) const
{
    return { (int) (origin.x + (float) col * cellSize), (int) (origin.y + (float) row * cellSize),
             (int) cellSize, (int) cellSize };
}

bool GridView::cellAt (juce::Point<float> p, int& row, int& col) const
{
    col = (int) std::floor ((p.x - origin.x) / cellSize);
    row = (int) std::floor ((p.y - origin.y) / cellSize);
    return row >= 0 && row < kNumRows && col >= 0 && col < kNumSteps;
}

void GridView::updateCursor()
{
    setMouseCursor (tool == Tool::draw ? juce::MouseCursor::CrosshairCursor
                                       : juce::MouseCursor::PointingHandCursor);
}

//==============================================================================
void GridView::paint (juce::Graphics& g)
{
    g.fillAll (look::background);

    const float gap = cellSize >= 6.0f ? 1.0f : 0.0f;
    const float inner = cellSize - gap;
    const int playCol = proc.getEngine().getPlayheadColumn();
    const double stepBeats = src::getNoteLength (proc.getEngine().getQuantizeIndex()).beats;

    for (int row = 0; row < kNumRows; ++row)
    {
        for (int col = 0; col < kNumSteps; ++col)
        {
            const float x = origin.x + (float) col * cellSize;
            const float y = origin.y + (float) row * cellSize;
            const auto c = pattern.get (row, col);

            if (! c.active)
            {
                const bool alt = guide && (((row / kGuideArea) + (col / kGuideArea)) % 2 == 1);
                g.setColour (alt ? look::cellOffAlt : look::cellOff);
                g.fillRect (x, y, inner, inner);
            }
            else
            {
                g.setColour (look::cellColour (c));
                g.fillRect (x, y, inner, inner);

                // Pan tick: where the sound sits left-to-right.
                const float tickW = juce::jmax (1.0f, inner * 0.14f);
                const float tx = x + (c.pan + 1.0f) * 0.5f * (inner - tickW);
                g.setColour (juce::Colours::black.withAlpha (0.55f));
                g.fillRect (tx, y + inner * 0.2f, tickW, inner * 0.6f);

                // Chance below 100 %: a corner dot that gets fainter as the chance drops.
                if (c.probability < 0.995f)
                {
                    const float d = juce::jmax (3.0f, inner * 0.24f);
                    g.setColour (juce::Colours::white.withAlpha (0.35f + 0.6f * (1.0f - c.probability)));
                    g.fillEllipse (x + inner - d - 1.0f, y + 1.0f, d, d);
                }

                // Own timing: dashes along the bottom for repeats, a solid bar for stretch.
                if (c.timing >= 0)
                {
                    const double ratio = src::getNoteLength (c.timing).beats / stepBeats;
                    const float h = juce::jmax (2.0f, inner * 0.13f);
                    g.setColour (juce::Colours::black.withAlpha (0.7f));
                    if (ratio < 0.999)
                    {
                        const int hits = juce::jlimit (2, 8, (int) std::floor (1.0 / ratio + 1.0e-9));
                        const float w = inner / (float) (hits * 2 - 1);
                        for (int k = 0; k < hits; ++k)
                            g.fillRect (x + (float) (k * 2) * w, y + inner - h, w, h);
                    }
                    else if (ratio > 1.001)
                    {
                        g.fillRect (x, y + inner - h, inner, h);
                        g.fillRect (x + inner - h, y + inner - h * 2.5f, h, h * 2.5f);
                    }
                }
            }

            const float f = flash[(size_t) (row * kNumSteps + col)];
            if (f > 0.02f)
            {
                g.setColour (juce::Colours::white.withAlpha (f * 0.75f));
                g.fillRect (x, y, inner, inner);
            }
        }
    }

    // Grid guide: beat lines every 4 steps, stronger lines around the 4 x 4 areas.
    if (guide && gap > 0.0f)
    {
        const float used = cellSize * (float) kNumSteps;
        for (int i = 4; i < kNumSteps; i += 4)
        {
            const bool area = i % kGuideArea == 0;
            g.setColour (area ? look::lineBar : look::lineBeat);
            const float pos = (float) i * cellSize - 1.0f;
            g.fillRect (origin.x + pos, origin.y, 1.0f, used);
            if (area) g.fillRect (origin.x, origin.y + pos, used, 1.0f);
        }
    }

    if (playCol >= 0)
    {
        g.setColour (look::playhead);
        g.fillRect (origin.x + (float) playCol * cellSize, origin.y, inner, cellSize * (float) kNumRows);
    }

    // Hover outline (shows the eraser size in eraser mode).
    if (hoverRow >= 0 && hoverCol >= 0)
    {
        int size = tool == Tool::erase ? eraserSize : 1;
        const int r0 = hoverRow - (size - 1) / 2, c0 = hoverCol - (size - 1) / 2;
        g.setColour (juce::Colours::white.withAlpha (0.6f));
        g.drawRect (juce::Rectangle<float> (origin.x + (float) c0 * cellSize - 1.0f, origin.y + (float) r0 * cellSize - 1.0f,
                                            (float) size * cellSize + 1.0f, (float) size * cellSize + 1.0f), 1.0f);
    }
}

//==============================================================================
void GridView::placeCell (int row, int col)
{
    auto existing = pattern.get (row, col);
    if (existing.active) return;

    // Mono: only one step per column, so drawing a new one removes the others in that column.
    if (mono)
        for (int r = 0; r < kNumRows; ++r)
            if (r != row) pattern.set (r, col, {});

    const auto r = [this] { return random.nextFloat() * 2.0f - 1.0f; };
    src::CellValue c;
    c.active = true;
    c.volume = juce::jlimit (0.05f, 1.0f, 0.8f + variation * r() * 0.5f);
    c.pan    = juce::jlimit (-1.0f, 1.0f, variation * r());
    c.pitch  = juce::jlimit (src::kMinPitch, src::kMaxPitch, variation * r() * 12.0f);
    pattern.set (row, col, c);

    // Let you hear what you just placed when the sequencer is stopped.
    if (! proc.getEngine().isPlaying() && ! proc.isSlotEmpty (row))
        proc.getEngine().audition (row, c.volume, c.pan, c.pitch);
}

void GridView::eraseAt (int row, int col)
{
    const int size = tool == Tool::erase ? eraserSize : 1;
    const int r0 = row - (size - 1) / 2, c0 = col - (size - 1) / 2;
    for (int r = r0; r < r0 + size; ++r)
        for (int c = c0; c < c0 + size; ++c)
            if (r >= 0 && r < kNumRows && c >= 0 && c < kNumSteps)
                pattern.set (r, c, {});
}

int GridView::pickTiming()
{
    if (timingChoice >= -1) return timingChoice;

    // Random choices: pick a note length shorter (repeat) and/or longer (stretch) than the grid.
    const double stepBeats = src::getNoteLength (proc.getEngine().getQuantizeIndex()).beats;
    juce::Array<int> options;
    for (int i = 0; i < src::getNumNoteLengths(); ++i)
    {
        const double ratio = src::getNoteLength (i).beats / stepBeats;
        const bool shorter = ratio < 0.999 && ratio >= 1.0 / 8.0;   // up to 8 repeats per step
        const bool longer  = ratio > 1.001 && ratio <= 8.0;         // up to 8x stretch
        if ((timingChoice == kTimingRandomRepeat && shorter)
            || (timingChoice == kTimingRandomStretch && longer)
            || (timingChoice == kTimingRandomAny && (shorter || longer)))
            options.add (i);
    }
    return options.isEmpty() ? -1 : options[random.nextInt (options.size())];
}

void GridView::applyAt (int row, int col)
{
    switch (gesture)
    {
        case Gesture::paint: placeCell (row, col); return;
        case Gesture::erase: eraseAt (row, col);   return;
        default: break;
    }

    auto c = pattern.get (row, col);
    if (! c.active) return;   // timing and chance only change steps that exist
    switch (gesture)
    {
        case Gesture::setTiming:   c.timing = pickTiming(); break;
        case Gesture::resetTiming: c.timing = -1; break;
        case Gesture::setChance:   c.probability = chanceValue; break;
        case Gesture::resetChance: c.probability = 1.0f; break;
        default: return;
    }
    pattern.set (row, col, c);
}

void GridView::applyAlongLine (int r0, int c0, int r1, int c1)
{
    // Bresenham line so fast drags don't leave gaps.
    int dr = std::abs (r1 - r0), dc = std::abs (c1 - c0);
    int sr = r0 < r1 ? 1 : -1, sc = c0 < c1 ? 1 : -1;
    int err = dc - dr;
    int r = r0, c = c0;
    for (;;)
    {
        applyAt (r, c);
        if (r == r1 && c == c1) break;
        const int e2 = 2 * err;
        if (e2 > -dr) { err -= dr; c += sc; }
        if (e2 < dc)  { err += dc; r += sr; }
    }
}

void GridView::mouseDown (const juce::MouseEvent& e)
{
    int row, col;
    gesture = Gesture::none;
    if (! cellAt (e.position, row, col)) return;

    // Everything one mouse gesture changes becomes a single undo step (committed on mouse up).
    auto& history = proc.getHistory();
    history.begin();

    if (tool == Tool::timing || tool == Tool::chance)
    {
        // Paint a timing / chance onto existing steps; right-click puts them back to normal.
        const bool reset = e.mods.isPopupMenu();
        gesture = tool == Tool::timing ? (reset ? Gesture::resetTiming : Gesture::setTiming)
                                       : (reset ? Gesture::resetChance : Gesture::setChance);
        applyAt (row, col);
    }
    else if (e.mods.isPopupMenu() || tool == Tool::erase)
    {
        gesture = Gesture::erase;
        eraseAt (row, col);
    }
    else if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        placeCell (row, col);
        history.commit();   // the settings pop-up records its own undo step
        if (onCellDialog) onCellDialog (row, col, getCellBounds (row, col));
    }
    else if (pattern.get (row, col).active)
    {
        gesture = Gesture::editAxes;
        editRow = row; editCol = col;
        editStart = pattern.get (row, col);
        editPitchMode = e.mods.isAltDown();
        editAnchor = e.position;
    }
    else
    {
        gesture = Gesture::paint;
        placeCell (row, col);
    }

    lastRow = row; lastCol = col;
    repaint();
}

void GridView::mouseDrag (const juce::MouseEvent& e)
{
    int row, col;
    cellAt (e.position, row, col);   // drags outside the grid stick to its edge
    row = juce::jlimit (0, kNumRows - 1, row);
    col = juce::jlimit (0, kNumSteps - 1, col);

    if (gesture == Gesture::editAxes)
    {
        const bool pitchMode = e.mods.isAltDown();
        if (pitchMode != editPitchMode)
        {
            // Switching between volume/pan and pitch mid-drag: continue from where we are.
            editPitchMode = pitchMode;
            editStart = pattern.get (editRow, editCol);
            editAnchor = e.position;
        }

        const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;
        const float dx = (e.position.x - editAnchor.x) * fine;
        const float dy = (e.position.y - editAnchor.y) * fine;
        auto c = editStart;
        if (editPitchMode)
            c.pitch = juce::jlimit (src::kMinPitch, src::kMaxPitch, editStart.pitch - dy * 0.1f);
        else
        {
            c.volume = juce::jlimit (0.0f, 1.0f, editStart.volume - dy / 150.0f);
            c.pan    = juce::jlimit (-1.0f, 1.0f, editStart.pan + dx / 150.0f);
        }
        pattern.set (editRow, editCol, c);
        if (onHover) onHover (editRow, editCol);
    }
    else if (gesture != Gesture::none)
    {
        if (row != lastRow || col != lastCol)
            applyAlongLine (lastRow, lastCol, row, col);
        lastRow = row; lastCol = col;
        hoverRow = row; hoverCol = col;
        if (onHover) onHover (row, col);
    }
    repaint();
}

void GridView::mouseUp (const juce::MouseEvent&)
{
    gesture = Gesture::none;
    proc.getHistory().commit();
    if (onEdited) onEdited();
}

void GridView::mouseMove (const juce::MouseEvent& e)
{
    int row, col;
    if (! cellAt (e.position, row, col)) row = col = -1;
    if (row != hoverRow || col != hoverCol)
    {
        hoverRow = row; hoverCol = col;
        if (onHover) onHover (row, col);
        repaint();
    }
}

void GridView::mouseExit (const juce::MouseEvent&)
{
    hoverRow = hoverCol = -1;
    if (onHover) onHover (-1, -1);
    repaint();
}

//==============================================================================
void GridView::timerCallback()
{
    const int playCol = proc.getEngine().getPlayheadColumn();
    if (playCol >= 0 && playCol != lastPlayhead)
    {
        // At fast tempos several columns can pass between two screen refreshes.
        int steps = lastPlayhead < 0 ? 1 : (playCol - lastPlayhead + kNumSteps) % kNumSteps;
        steps = juce::jlimit (1, kNumSteps, steps);
        for (int s = steps - 1; s >= 0; --s)
        {
            const int col = (playCol - s + kNumSteps) % kNumSteps;
            for (int row = 0; row < kNumRows; ++row)
                if (pattern.get (row, col).active)
                    flash[(size_t) (row * kNumSteps + col)] = 1.0f;
        }
    }
    lastPlayhead = playCol;

    for (auto& f : flash) f *= 0.78f;
    repaint();
}
