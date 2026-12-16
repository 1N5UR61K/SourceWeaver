#include "GridView.h"
#include "Look.h"
#include "source/Timing.h"

using src::kNumSteps;
using src::kNumRows;

namespace
{
constexpr int kGuideArea = 8;   // the guide splits the 32 x 32 grid into 4 x 4 areas of 8 x 8
constexpr int kSub = src::kSubSteps;   // positions are counted in 24ths of a column
constexpr int kBarH = 12;              // the sideways scroll bar under the grid (when it scrolls)

bool inGrid (int r, int c) { return r >= 0 && r < kNumRows && c >= 0 && c < src::gridColumns(); }
src::CellValue& cellOf (src::CellGrid& g, int r, int c) { return g[(size_t) src::cellIndex (r, c)]; }
} // namespace

GridView::GridView (SourceweaverProcessor& p)
    : proc (p)
{
    setOpaque (true);
    setWantsKeyboardFocus (false);
    updateCursor();
    hbar.setAutoHide (false);
    hbar.addListener (this);
    hbar.setColour (juce::ScrollBar::thumbColourId, look::accent.withAlpha (0.55f));
    hbar.setColour (juce::ScrollBar::trackColourId, look::cellOff);
    addChildComponent (hbar);
    startTimerHz (30);
}

int GridView::getColumns() const { return proc.getGridColumns(); }

void GridView::resized()
{
    // Square cells at zoom 1, never narrower than the room the grid has (it fills it). When the columns
    // don't fit (64 steps, zoomed in, or Recursive beside it), the grid scrolls sideways.
    if (inLayout) return;
    const juce::ScopedValueSetter<bool> busy (inLayout, true);
    const int cols = getColumns();
    const float width = (float) getWidth();
    auto layout = [&] (float height)
    {
        cellH = std::floor (height / (float) kNumRows);
        // (Zoomed in, cells may be a fraction of a pixel wider, so the view can end exactly on a step.)
        const float fill = std::floor (width / (float) cols);
        cellW = juce::jmax (4.0f, zoom > 1.0001f ? juce::jmax (cellH * zoom, fill) : std::floor (juce::jmax (cellH * zoom, fill)));
    };
    float height = (float) getHeight();
    layout (height);
    const bool scrolls = cellW * (float) cols > width + 0.5f;
    if (scrolls) { height -= (float) kBarH; layout (height); }
    const float usedW = cellW * (float) cols, usedH = cellH * (float) kNumRows;
    scrollX = juce::jlimit (0.0f, juce::jmax (0.0f, usedW - width), scrollX);
    origin = { -scrollX, std::floor ((height - usedH) * 0.5f) };   // left edge next to the row names
    hbar.setVisible (scrolls);
    if (scrolls)
    {
        hbar.setBounds (0, (int) (origin.y + usedH) + 2, getWidth(), kBarH - 3);
        hbar.setRangeLimits (0.0, (double) usedW, juce::dontSendNotification);
        hbar.setCurrentRange ((double) scrollX, (double) width, juce::dontSendNotification);
    }
    if (onLayoutChanged) onLayoutChanged();
}

void GridView::setScrollX (float x)
{
    const float usedW = cellW * (float) getColumns();
    const float s = juce::jlimit (0.0f, juce::jmax (0.0f, usedW - (float) getWidth()), x);
    if (std::abs (s - scrollX) < 0.01f) return;
    scrollX = s;
    origin.x = -scrollX;
    hbar.setCurrentRange ((double) scrollX, (double) getWidth(), juce::dontSendNotification);
    if (onLayoutChanged) onLayoutChanged();
    repaint();
}

void GridView::scrollBarMoved (juce::ScrollBar*, double newRangeStart) { setScrollX ((float) newRangeStart); }

void GridView::setZoom (float z, float anchorX)
{
    // Keep the column under the mouse where it is.
    const float col = (anchorX + scrollX) / juce::jmax (1.0f, cellW);
    zoom = juce::jlimit (0.25f, 6.0f, z);
    if (onZoomChanged) onZoomChanged();   // the window may give the grid more (or less) room
    resized();
    setScrollX (col * cellW - anchorX);
    repaint();
}

void GridView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (e.mods.isCtrlDown() || e.mods.isCommandDown())
    {
        const float d = w.deltaY != 0.0f ? w.deltaY : w.deltaX;
        if (d != 0.0f && cellH > 0.0f && getWidth() > 0)
        {
            // Each notch shows one step more or fewer (Shift: a quarter step), so the view ends on a whole step.
            const float unit = e.mods.isShiftDown() ? 0.25f : 1.0f;
            const float shown = (float) getWidth() / cellW;
            float target = d > 0.0f ? std::ceil (shown / unit - 1.0e-3f) * unit - unit
                                    : std::floor (shown / unit + 1.0e-3f) * unit + unit;
            target = juce::jmax (unit, target);
            setZoom (((float) getWidth() / target) / cellH, e.position.x);
        }
        return;
    }
    if (hbar.isVisible())
    {
        // The wheel scrolls the grid sideways (a sideways wheel or trackpad swipe too).
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : w.deltaY;
        setScrollX (scrollX - d * cellW * 8.0f);
        return;
    }
    juce::Component::mouseWheelMove (e, w);
}

juce::Rectangle<int> GridView::getCellBounds (int row, int col) const
{
    return { (int) (origin.x + (float) col * cellW), (int) (origin.y + (float) row * cellH),
             (int) cellW, (int) cellH };
}

bool GridView::cellAt (juce::Point<float> p, int& row, int& col) const
{
    col = (int) std::floor ((p.x - origin.x) / cellW);
    row = (int) std::floor ((p.y - origin.y) / cellH);
    return row >= 0 && row < kNumRows && col >= 0 && col < getColumns();
}

bool GridView::lengthEdgeAt (juce::Point<float> p, int& row, int& col) const
{
    if (tool != Tool::draw && tool != Tool::select) return false;
    row = (int) std::floor ((p.y - origin.y) / cellH);
    if (row < 0 || row >= kNumRows) return false;
    const float grab = juce::jmax (4.0f, cellW * 0.22f);
    auto& pattern = proc.getEngine().getPattern();
    const int under = (int) std::floor ((p.x - origin.x) / cellW);
    // The nearest step to the left whose end is right here (a long step can end several cells away).
    for (int c = juce::jmin (under, getColumns() - 1); c >= juce::jmax (0, under - 16); --c)
    {
        const auto v = pattern.get (row, c);
        if (! v.active) continue;
        const int mask = src::hitMask (v);
        int lastQ = 0;
        for (int q = 0; q < kSub; ++q) if ((mask >> q) & 1) lastQ = q;
        const float startCols = (float) c + (float) lastQ / (float) kSub;   // sub-steps: the last hit's end is the edge
        const float end = origin.x + (startCols + v.length) * cellW - 1.0f;
        if (subMode() && under == c && tool == Tool::draw)
        {
            // Drawing sub-steps: an empty part of the cell is for a new hit, not for the edge.
            const int pos = posAt (p);
            if (pos / kSub == c && ! subSlotUsed (v, pos % kSub)) return false;
        }
        if (std::abs (p.x - end) <= grab && p.x > origin.x + startCols * cellW + cellW * 0.25f) { col = c; return true; }
        return false;   // another step is in the way
    }
    return false;
}

bool GridView::overStartLine (juce::Point<float> p) const
{
    const int start = proc.getEngine().getLoopStart();
    const float x = origin.x + (float) start * cellW;
    const float grab = juce::jmax (4.0f, cellW * 0.25f);
    const bool inY = p.y >= origin.y - 2.0f && p.y <= origin.y + cellH * (float) kNumRows + 2.0f;
    // At step 1 the line is the grid's left edge: clicks there draw (the loop bar above moves the start).
    return inY && start > 0 && std::abs (p.x - x) <= grab;
}

bool GridView::overEndLine (juce::Point<float> p) const
{
    const float x = juce::jmin (origin.x + (float) proc.getEngine().getPatternLength() * cellW - 1.0f, (float) getWidth() - 2.0f);
    const float grab = juce::jmax (4.0f, cellW * 0.25f);
    return std::abs (p.x - x) <= grab && p.y >= origin.y - 2.0f && p.y <= origin.y + cellH * (float) kNumRows + 2.0f;
}

void GridView::updateCursor()
{
    switch (tool)
    {
        case Tool::draw:
        case Tool::line:
        case Tool::select: setMouseCursor (juce::MouseCursor::CrosshairCursor); break;
        case Tool::move:   setMouseCursor (juce::MouseCursor::DraggingHandCursor); break;
        default:           setMouseCursor (juce::MouseCursor::PointingHandCursor); break;
    }
}

//==============================================================================
void GridView::paint (juce::Graphics& g)
{
    g.fillAll (look::background);

    const float gap = cellW >= 6.0f ? 1.0f : 0.0f;
    const float innerW = cellW - gap, innerH = cellH - gap;
    const float inner = juce::jmin (innerW, innerH);
    const int cols = getColumns();
    const float usedW = cellW * (float) cols, usedH = cellH * (float) kNumRows;
    auto& engine = proc.getEngine();
    // The playhead only shows on the pattern you're looking at when that's the one playing.
    const int playCol = engine.getPlayingPattern() == engine.getSelectedPattern() ? engine.getPlayheadColumn() : -1;
    const double stepBeats = src::getNoteLength (engine.getQuantizeIndex()).beats;
    const int length = engine.getPatternLength();
    // The drawing grid (Grid next to Speed): one unit in columns. The guides follow it.
    const double unit = juce::jlimit (1.0 / 16.0, 64.0, proc.drawGridColumns());
    // How wide a step of `len` columns starting at x is drawn (at least one cell, never past the grid).
    auto stepWidth = [&] (float x, float len, float usedWidth)
    {
        return juce::jmax (innerW, juce::jmin (len * cellW - gap, origin.x + usedWidth - x - gap));
    };

    // Empty cells first, so long steps can be drawn over the cells they reach into.
    for (int row = 0; row < kNumRows; ++row)
        for (int col = 0; col < cols; ++col)
        {
            const int areaCol = (int) std::floor (((double) col + 1.0e-6) / (unit * kGuideArea));
            const bool alt = guide && (((row / kGuideArea) + areaCol) % 2 == 1);
            g.setColour (alt ? look::cellOffAlt : look::cellOff);
            g.fillRect (origin.x + (float) col * cellW, origin.y + (float) row * cellH, innerW, innerH);
        }

    for (int row = 0; row < kNumRows; ++row)
    {
        const bool midiRow = proc.rowSendsMidi (row) && proc.isSlotEmpty (row);
        for (int col = 0; col < cols; ++col)
        {
            const float x = origin.x + (float) col * cellW;
            const float y = origin.y + (float) row * cellH;
            const auto c = pat().get (row, col);

            if (c.active)
            {
                const auto colour = look::cellColour (c, midiRow);
                if (const int hitBits = src::hitMask (c); hitBits != 0)
                {
                    // Sub-steps: each hit is its own block, where it starts in the cell and as long as it lasts
                    // (it may reach into the next cells).
                    const float subW = juce::jmax (2.0f, cellW * c.length - gap);
                    for (int q = 0; q < kSub; ++q)
                    {
                        if (((hitBits >> q) & 1) == 0) continue;
                        const float hx = x + (float) q * cellW / (float) kSub;
                        g.setColour (colour);
                        g.fillRect (hx, y, juce::jmax (1.0f, juce::jmin (subW, origin.x + usedW - gap - hx)), innerH);
                    }
                    if (c.probability < 0.995f)
                    {
                        const float d = juce::jmax (3.0f, inner * 0.24f);
                        g.setColour (look::background.withAlpha (0.5f + 0.5f * (1.0f - c.probability)));
                        g.fillEllipse (x + innerW - d - 1.0f, y + 1.0f, d, d);
                    }
                }
                else
                {
                // The step is as wide as its length: longer ones fill the cells they reach into,
                // shorter ones only part of their cell.
                const float bodyW = stepWidth (x, c.length, usedW);
                const float stepW = c.length < 1.0f ? juce::jmax (2.0f, innerW * c.length) : bodyW;

                // Own timing longer than the step (stretch): the cells the sound is stretched over are shaded,
                // with a bar along the bottom running to where it ends.
                double stretch = 1.0;
                if (c.timing >= 0) stretch = src::getNoteLength (c.timing).beats / stepBeats;
                if (stretch > 1.001)
                {
                    const float endW = stepWidth (x, (float) (stretch * (double) c.length), usedW);
                    if (endW > stepW)
                    {
                        g.setColour (colour.withAlpha (0.2f));
                        g.fillRect (x + stepW, y, endW - stepW, innerH);
                        const float h = juce::jmax (2.0f, innerH * 0.13f);
                        g.setColour (colour.withAlpha (0.75f));
                        g.fillRect (x + stepW, y + innerH - h, endW - stepW, h);
                        g.fillRect (x + endW - h, y + innerH - h * 2.5f, h, h * 2.5f);
                    }
                }

                g.setColour (colour);
                g.fillRect (x, y, stepW, innerH);
                if (midiRow && inner >= 8.0f)
                {
                    // MIDI steps: a thin inner frame, like a lit segment on a display.
                    g.setColour (look::background.withAlpha (0.45f));
                    if (stepW >= 6.0f) g.drawRect (x + 2.0f, y + 2.0f, stepW - 4.0f, innerH - 4.0f, 1.0f);
                }

                // Pan tick: where the sound sits left-to-right.
                const float tickW = juce::jmax (1.0f, innerW * 0.14f);
                const float tickArea = juce::jmin (innerW, stepW);
                const float tx = x + (c.pan + 1.0f) * 0.5f * juce::jmax (0.0f, tickArea - tickW);
                g.setColour (look::background.withAlpha (0.7f));
                g.fillRect (tx, y + innerH * 0.2f, tickW, innerH * 0.6f);

                // Chance below 100 %: a corner dot that gets fainter as the chance drops.
                if (c.probability < 0.995f)
                {
                    const float d = juce::jmax (3.0f, inner * 0.24f);
                    g.setColour (look::background.withAlpha (0.5f + 0.5f * (1.0f - c.probability)));
                    g.fillEllipse (x + innerW - d - 1.0f, y + 1.0f, d, d);
                }

                // Own timing: dashes along the bottom for repeats, a solid bar for stretch.
                if (c.timing >= 0)
                {
                    const double ratio = src::getNoteLength (c.timing).beats / stepBeats;
                    const float h = juce::jmax (2.0f, innerH * 0.13f);
                    g.setColour (look::background.withAlpha (0.8f));
                    if (ratio < 0.999)
                    {
                        const int hits = juce::jlimit (2, 8, (int) std::floor (1.0 / ratio + 1.0e-9));
                        const float w = innerW / (float) (hits * 2 - 1);
                        for (int k = 0; k < hits; ++k)
                            g.fillRect (x + (float) (k * 2) * w, y + innerH - h, w, h);
                    }
                    else if (ratio > 1.001)
                    {
                        // Stretch: the bar starts here and carries on over the shaded cells (drawn above).
                        g.fillRect (x, y + innerH - h, stepW, h);
                    }
                }
                }
            }

            const float f = flash[(size_t) (row * kNumSteps + col)];
            if (f > 0.02f)
            {
                const float fw = c.active && src::hitMask (c) == 0 ? (c.length < 1.0f ? juce::jmax (2.0f, innerW * c.length) : stepWidth (x, c.length, usedW)) : innerW;
                g.setColour ((midiRow ? look::phosphor : look::text).withAlpha (f * 0.8f));
                g.fillRect (x, y, fw, innerH);
            }
        }
    }

    // Muted rows (or rows left out by a solo) are dimmed.
    for (int row = 0; row < kNumRows; ++row)
        if (! engine.rowAudible (row))
        {
            g.setColour (look::background.withAlpha (0.55f));
            g.fillRect (origin.x, origin.y + (float) row * cellH, usedW, innerH);
        }

    // Grid guide, following the drawing grid: a faint line at every grid unit (when it isn't one column),
    // beat lines every 4 units, stronger lines around the areas of 8 units, brass every 32.
    if (guide && gap > 0.0f)
    {
        const double unitPx = unit * (double) cellW;
        const int maxUnits = (int) std::floor ((double) cols / unit + 1.0e-6);
        for (int i = 1; i <= maxUnits; ++i)
        {
            const double colPos = (double) i * unit;
            if (colPos >= (double) cols - 1.0e-6) break;
            const bool beat = i % 4 == 0;
            if (! beat && (std::abs (unit - 1.0) < 1.0e-6 || unitPx < 5.0)) continue;   // too dense, or the cells show it
            const bool area = i % kGuideArea == 0;
            g.setColour (i % 32 == 0 ? look::brass.withAlpha (0.55f) : area ? look::lineBar : beat ? look::lineBeat
                                                                         : look::lineBeat.withAlpha (0.85f));
            const float lx = origin.x + (float) (colPos * (double) cellW);
            const bool onEdge = std::abs (colPos - std::round (colPos)) < 1.0e-6;
            g.fillRect (onEdge ? lx - 1.0f : lx - 0.5f, origin.y, 1.0f, usedH);
        }
        for (int i = kGuideArea; i < kNumRows; i += kGuideArea)
        {
            g.setColour (look::lineBar);
            g.fillRect (origin.x, origin.y + (float) i * cellH - 1.0f, usedW, 1.0f);
        }
    }

    // Steps after the pattern's end are kept but don't play: shade them. The end line is always there
    // (drag it to change the number of steps), with a small handle at the top and the bottom.
    {
        const float x0 = juce::jmin (origin.x + (float) length * cellW - 1.0f, (float) getWidth() - 2.0f);
        if (length < cols)
        {
            g.setColour (look::background.withAlpha (0.62f));
            g.fillRect (x0, origin.y, cellW * (float) (cols - length) + 1.0f, usedH);
        }
        const bool hot = gesture == Gesture::dragEnd || hoverEnd;
        g.setColour (look::accent.withAlpha (hot ? 1.0f : 0.7f));
        g.fillRect (x0, origin.y, hot ? 3.0f : 2.0f, usedH);
        const float hw = juce::jmax (3.0f, juce::jmin (6.0f, cellW * 0.45f));
        juce::Path handle;
        handle.addTriangle (x0 + 1.0f - hw, origin.y, x0 + 1.0f + hw, origin.y, x0 + 1.0f, origin.y + hw * 1.4f);
        handle.addTriangle (x0 + 1.0f - hw, origin.y + usedH, x0 + 1.0f + hw, origin.y + usedH, x0 + 1.0f, origin.y + usedH - hw * 1.4f);
        g.fillPath (handle);

        // The loop start: steps before it are kept but don't play (shaded too), and its line drags the same way.
        const int loopStart = engine.getLoopStart();
        const float xs = origin.x + (float) loopStart * cellW;
        if (loopStart > 0)
        {
            g.setColour (look::background.withAlpha (0.62f));
            g.fillRect (origin.x, origin.y, xs - origin.x, usedH);
        }
        const bool hotS = gesture == Gesture::dragStart || hoverStart;
        if (loopStart > 0 || hotS)
        {
            g.setColour (look::accent.withAlpha (hotS ? 1.0f : 0.7f));
            g.fillRect (xs - 1.0f, origin.y, hotS ? 3.0f : 2.0f, usedH);
            juce::Path sh;
            sh.addTriangle (xs - hw, origin.y, xs + hw, origin.y, xs, origin.y + hw * 1.4f);
            sh.addTriangle (xs - hw, origin.y + usedH, xs + hw, origin.y + usedH, xs, origin.y + usedH - hw * 1.4f);
            g.fillPath (sh);
        }
    }

    if (playCol >= 0)
    {
        // Playhead: a phosphor scan column with bright edges, like an oscilloscope trace.
        const float px = origin.x + (float) playCol * cellW;
        g.setColour (look::playhead);
        g.fillRect (px, origin.y, innerW, usedH);
        g.setColour (look::phosphor.withAlpha (0.55f));
        g.fillRect (px - 1.0f, origin.y - 3.0f, 1.0f, usedH + 6.0f);
        g.fillRect (px + innerW, origin.y - 3.0f, 1.0f, usedH + 6.0f);
    }

    paintSelection (g);

    // Keyboard cursor: a faint band along its row and column, and a bright frame on the cell.
    if (cursorShown && inGrid (cursorRow, cursorCol))
    {
        g.setColour (look::brass.withAlpha (0.07f));
        g.fillRect (origin.x, origin.y + (float) cursorRow * cellH, usedW, innerH);
        g.fillRect (origin.x + (float) cursorCol * cellW, origin.y, innerW, usedH);
        const juce::Rectangle<float> cr (origin.x + (float) cursorCol * cellW - 1.5f, origin.y + (float) cursorRow * cellH - 1.5f,
                                         cellW + 2.0f, cellH + 2.0f);
        g.setColour (look::background);
        g.drawRect (cr.expanded (1.0f), 1.0f);
        g.setColour (look::brass);
        g.drawRect (cr, 2.0f);
    }

    // Hover outline (shows the eraser size in eraser mode, the row/column for Move + Ctrl).
    if (hoverRow >= 0 && hoverCol >= 0 && gesture == Gesture::none && ! overLengthEdge)
    {
        juce::Rectangle<float> r;
        const auto mods = juce::ModifierKeys::getCurrentModifiers();
        if (tool == Tool::move && mods.isCtrlDown())
            r = mods.isShiftDown() ? juce::Rectangle<float> (origin.x + (float) hoverCol * cellW, origin.y, cellW, usedH)
                                   : juce::Rectangle<float> (origin.x, origin.y + (float) hoverRow * cellH, usedW, cellH);
        else
        {
            const int size = tool == Tool::erase ? eraserSize : 1;
            const int r0 = hoverRow - (size - 1) / 2, c0 = hoverCol - (size - 1) / 2;
            r = { origin.x + (float) c0 * cellW, origin.y + (float) r0 * cellH, (float) size * cellW, (float) size * cellH };
        }
        g.setColour (look::text.withAlpha (0.75f));
        g.drawRect (r.translated (-1.0f, -1.0f).withSizeKeepingCentre (r.getWidth() + 1.0f, r.getHeight() + 1.0f), 1.0f);
    }
}

void GridView::paintSelection (juce::Graphics& g)
{
    if (! selection.any()) return;

    // A light tint over the selected cells and an outline around the selected shape.
    g.setColour (look::brass.withAlpha (0.14f));
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < getColumns(); ++c)
            if (selection.get (r, c))
                g.fillRect (origin.x + (float) c * cellW, origin.y + (float) r * cellH, cellW - 1.0f, cellH - 1.0f);

    g.setColour (look::accent);
    const float t = 1.5f;
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < getColumns(); ++c)
        {
            if (! selection.get (r, c)) continue;
            const float x = origin.x + (float) c * cellW - 1.0f, y = origin.y + (float) r * cellH - 1.0f;
            if (! selection.get (r - 1, c)) g.fillRect (x, y, cellW + 1.0f, t);
            if (! selection.get (r + 1, c)) g.fillRect (x, y + cellH - t + 1.0f, cellW + 1.0f, t);
            if (! selection.get (r, c - 1)) g.fillRect (x, y, t, cellH + 1.0f);
            if (! selection.get (r, c + 1)) g.fillRect (x + cellW - t + 1.0f, y, t, cellH + 1.0f);
        }
}

//==============================================================================
src::CellValue GridView::makeNewCell (juce::Random& rnd) const
{
    const auto r = [&rnd] { return rnd.nextFloat() * 2.0f - 1.0f; };
    src::CellValue c;
    c.active = true;
    c.volume = juce::jlimit (0.05f, 1.0f, 0.8f + variation * r() * 0.5f);
    c.pan    = juce::jlimit (-1.0f, 1.0f, variation * r());
    c.pitch  = juce::jlimit (src::kMinPitch, src::kMaxPitch, variation * r() * 12.0f);
    c.length = drawLength();
    return c;
}

float GridView::drawLength() const
{
    // New steps are one Grid unit long (in 24ths of a column).
    return juce::jlimit (src::kMinCellLength, src::kMaxCellLength, (float) unit24() / (float) kSub);
}

int GridView::unit24() const
{
    return juce::jlimit (1, 16 * kSub, (int) std::lround (proc.drawGridColumns() * (double) kSub));
}

bool GridView::subMode() const { return unit24() % kSub != 0; }

int GridView::snapPos (int pos) const
{
    const int u = unit24();
    return juce::jmax (0, pos) / u * u;
}

int GridView::posAt (juce::Point<float> p) const
{
    const int maxPos = getColumns() * kSub - 1;
    const int raw = juce::jlimit (0, maxPos, (int) std::floor ((p.x - origin.x) / cellW * (float) kSub));
    return snapPos (raw);
}

int GridView::snapColumn (int col) const
{
    // A Grid of whole columns (1/8 = 2): new steps start on its lines.
    const int u = unit24();
    if (u % kSub == 0 && u > kSub) return (col * kSub) / u * u / kSub;
    return col;
}

bool GridView::coveredAt (const src::CellGrid& g, int row, int pos)
{
    // Any step (or sub-step hit) in this row that starts before `pos` and is still sounding there.
    const int col = pos / kSub;
    for (int c = col; c >= juce::jmax (0, col - 16); --c)
    {
        const auto& v = g[(size_t) src::cellIndex (row, c)];
        if (! v.active) continue;
        const int len = juce::jmax (1, (int) std::lround (v.length * (float) kSub));
        const int mask = src::hitMask (v);
        for (int q = 0; q < kSub; ++q)
        {
            if (mask != 0 ? ((mask >> q) & 1) == 0 : q != 0) continue;
            const int s = c * kSub + q;
            if (s < pos && s + len > pos) return true;
        }
    }
    return false;
}

bool GridView::coveredBy (const src::CellGrid& g, int row, int col) { return coveredAt (g, row, col * kSub); }

bool GridView::subSlotUsed (const src::CellValue& v, int offset)
{
    if (! v.active || offset < 0) return false;
    const int mask = src::hitMask (v);
    return mask != 0 ? ((mask >> offset) & 1) != 0 : (float) offset / (float) kSub < v.length - 1.0e-3f;
}

bool GridView::placeAt (src::CellGrid& g, int row, int pos, const src::CellValue& fresh) const
{
    const int col = pos / kSub, off = pos % kSub;
    if (! inGrid (row, col)) return false;
    auto& cell = cellOf (g, row, col);
    const float len = drawLength();
    if (off == 0 && ! subMode())
    {
        // Whole columns: a normal step, one Grid unit long.
        if (cell.active || coveredAt (g, row, pos)) return false;
        if (mono)
            for (int r = 0; r < kNumRows; ++r)
                if (r != row) cellOf (g, r, col) = {};
        cell = fresh;
        cell.length = len;
        return true;
    }
    // Off the column lines (or smaller than a column): a hit inside the column, one Grid unit long.
    if (coveredAt (g, row, pos)) return false;
    if (cell.active)
    {
        int mask = src::hitMask (cell);
        if (mask == 0)
        {
            // A step at the column's start that is no longer than the Grid is the same as a hit there.
            if (cell.timing >= 0 || cell.length > len + 1.0e-3f) return false;
            mask = 1;
        }
        if (((mask >> off) & 1) != 0) return false;
        src::setHitMask (cell, mask | (1 << off));
        cell.length = juce::jmin (cell.length, len);   // the hits of one cell share their length
    }
    else
    {
        cell = fresh;
        cell.length = len;
        src::setHitMask (cell, 1 << off);
    }
    if (mono)
        for (int r = 0; r < kNumRows; ++r)
        {
            if (r == row) continue;
            auto& o = cellOf (g, r, col);
            if (! o.active) continue;
            const int m = src::hitMask (o);
            if (m == 0) { o = {}; continue; }
            src::setHitMask (o, m & ~(1 << off));
            if (src::hitMask (o) == 0) o = {};
        }
    return true;
}

void GridView::applyAlongPositions (int r0, int p0, int r1, int p1)
{
    // Every Grid step between the two positions, on the rows of the line between them.
    const int u = unit24();
    const int lo = juce::jmin (p0, p1), hi = juce::jmax (p0, p1);
    const auto cells = src::lineCells (r0, p0 / kSub, r1, p1 / kSub);
    if (gesture == Gesture::erase)
    {
        for (const auto& [r, c] : cells)
            for (int pos = (c * kSub + u - 1) / u * u; pos < (c + 1) * kSub; pos += u)
                if (pos >= lo && pos <= hi) eraseAt (r, c, pos);
        return;
    }
    auto g = src::readGrid (pat());
    int heardRow = -1;
    src::CellValue heard;
    for (const auto& [r, c] : cells)
        for (int pos = (c * kSub + u - 1) / u * u; pos < (c + 1) * kSub; pos += u)
            if (pos >= lo && pos <= hi && placeAt (g, r, pos, makeNewCell (random)))
            {
                heardRow = r;
                heard = cellOf (g, r, pos / kSub);
            }
    if (heardRow < 0) return;
    src::writeGrid (pat(), g);
    // Let you hear what you just placed when the sequencer is stopped.
    if (! proc.getEngine().isPlaying() && (! proc.isSlotEmpty (heardRow) || proc.rowSendsMidi (heardRow)))
        proc.getEngine().audition (heardRow, heard.volume, heard.pan, heard.pitch);
}

void GridView::placeCell (int row, int col, int pos)
{
    if (pos < 0) pos = snapPos (col * kSub);
    const auto saved = gesture;
    gesture = Gesture::paint;
    applyAlongPositions (row, pos, row, pos);
    gesture = saved;
}

void GridView::eraseAt (int row, int col, int pos)
{
    const int size = tool == Tool::erase ? eraserSize : 1;
    if (size == 1 && pos >= 0 && subMode())
    {
        // Sub-steps: erase just that Grid step (the cell goes when its last hit does).
        col = pos / kSub;
        if (! inGrid (row, col)) return;
        auto v = pat().get (row, col);
        const int m = src::hitMask (v);
        if (v.active && m != 0)
        {
            const int off = pos % kSub;
            int clearBits = 0;
            for (int q = off; q < off + unit24() && q < kSub; ++q) clearBits |= 1 << q;
            src::setHitMask (v, m & ~clearBits);
            pat().set (row, col, src::hitMask (v) == 0 ? src::CellValue {} : v);
            return;
        }
    }
    const int r0 = row - (size - 1) / 2, c0 = col - (size - 1) / 2;
    for (int r = r0; r < r0 + size; ++r)
        for (int c = c0; c < c0 + size; ++c)
            if (inGrid (r, c))
                pat().set (r, c, {});
}
int GridView::pickTiming()
{
    if (timingChoice >= -1) return timingChoice;
    return src::randomTimingFor (proc.getEngine().getQuantizeIndex(),
                                 timingChoice != kTimingRandomStretch, timingChoice != kTimingRandomRepeat,
                                 (uint32_t) random.nextInt());
}

void GridView::applyAt (int row, int col)
{
    switch (gesture)
    {
        case Gesture::paint: placeCell (row, col); return;
        case Gesture::erase: eraseAt (row, col);   return;
        default: break;
    }

    auto c = pat().get (row, col);
    if (! c.active) return;   // timing and chance only change steps that exist
    switch (gesture)
    {
        case Gesture::setTiming:   c.timing = pickTiming(); break;
        case Gesture::resetTiming: c.timing = -1; break;
        case Gesture::setChance:   c.probability = chanceValue; break;
        case Gesture::resetChance: c.probability = 1.0f; break;
        default: return;
    }
    pat().set (row, col, c);
}

void GridView::applyAlongLine (int r0, int c0, int r1, int c1)
{
    for (const auto& [r, c] : src::lineCells (r0, c0, r1, c1))
        applyAt (r, c);
}

void GridView::drawLinePreview (int row, int pos, bool snap)
{
    int col = pos / kSub;
    // Shift snaps to a straight horizontal, vertical or 45-degree line.
    if (snap)
    {
        const int dr = row - anchorRow, dc = col - anchorCol;
        if (std::abs (dr) > 2 * std::abs (dc))      col = anchorCol;
        else if (std::abs (dc) > 2 * std::abs (dr)) row = anchorRow;
        else
        {
            const int d = juce::jmin (std::abs (dr), std::abs (dc));
            row = anchorRow + (dr < 0 ? -d : d);
            col = anchorCol + (dc < 0 ? -d : d);
        }
        if (col != pos / kSub) pos = snapPos (juce::jlimit (0, getColumns() - 1, col) * kSub);
    }

    // Redraw from the saved grid every time, with the same random numbers, so the line just follows the mouse.
    auto g = baseGrid;
    juce::Random rnd (lineSeed);
    // One step per Grid unit along the line (each the Grid's size), on the row the line is at there.
    const int u = unit24();
    const int lo = juce::jmin (anchorPos, pos), hi = juce::jmax (anchorPos, pos);
    for (const auto& [r, c] : src::lineCells (anchorRow, anchorPos / kSub, row, pos / kSub))
        for (int p = (c * kSub + u - 1) / u * u; p < (c + 1) * kSub; p += u)
            if (p >= lo && p <= hi) placeAt (g, r, p, makeNewCell (rnd));
    src::writeGrid (pat(), g);
}

//==============================================================================
void GridView::edit (const std::function<void (src::CellGrid&)>& change)
{
    auto& history = proc.getHistory();
    history.begin();
    auto g = src::readGrid (pat());
    change (g);
    src::writeGrid (pat(), g);
    history.commit();
    repaint();
    if (onEdited) onEdited();
}

void GridView::selectionChanged()
{
    repaint();
    if (onSelectionChanged) onSelectionChanged();
}

void GridView::selectAll()      { selection.selectAll(); selectionChanged(); }
void GridView::clearSelection() { selection.clear(); selectionChanged(); }

src::Area GridView::getToolArea() const
{
    return selection.any() ? selection.bounds() : src::Area::whole();
}

void GridView::copySelection()
{
    clipboard = src::copyCells (src::readGrid (pat()), selection.orAll());
    if (onSelectionChanged) onSelectionChanged();
}

void GridView::cutSelection()
{
    copySelection();
    const auto sel = selection.orAll();
    edit ([&sel] (src::CellGrid& g) { src::eraseCells (g, sel); });
}

void GridView::deleteSelection()
{
    if (! selection.any()) return;
    const auto sel = selection;
    edit ([&sel] (src::CellGrid& g) { src::eraseCells (g, sel); });
}

void GridView::paste()
{
    if (! hasClipboard()) return;
    if (inGrid (hoverRow, hoverCol))   pasteAt (hoverRow, hoverCol);
    else if (selection.any())          pasteAt (selection.bounds().row, selection.bounds().col);
    else                               pasteAt (0, 0);
}

void GridView::pasteAt (int row, int col)
{
    if (! hasClipboard()) return;
    src::Selection pasted;
    edit ([&] (src::CellGrid& g) { src::pasteClip (g, clipboard, row, col, &pasted); });
    selection = pasted;
    selectionChanged();
}

void GridView::duplicate()
{
    if (! selection.any()) return;
    const auto b = selection.bounds();
    if (b.col + b.cols >= getColumns()) return;   // already at the end of the grid
    const auto clip = src::copyCells (src::readGrid (pat()), selection);
    src::Selection pasted;
    edit ([&] (src::CellGrid& g) { src::pasteClip (g, clip, b.row, b.col + b.cols, &pasted); });
    selection = pasted;
    selectionChanged();
}

void GridView::repeat (int times)
{
    if (! selection.any()) return;
    src::Selection result;
    edit ([&] (src::CellGrid& g) { src::repeatRight (g, selection, times, &result); });
    selection = result;
    selectionChanged();
}

void GridView::setCursor (int row, int col)
{
    cursorRow = juce::jlimit (0, kNumRows - 1, row);
    cursorCol = juce::jlimit (0, getColumns() - 1, col);
    repaint();
}

void GridView::moveCursor (int dRow, int dCol, bool extendSelection)
{
    if (extendSelection)
    {
        // Shift + arrows: a rectangle from where the cursor was to where it goes.
        if (! cursorShown || cursorAnchorRow < 0 || ! selection.any()) { cursorAnchorRow = cursorRow; cursorAnchorCol = cursorCol; }
    }
    else
        cursorAnchorRow = cursorAnchorCol = -1;

    // The first press only shows the cursor where it is.
    if (cursorShown)
    {
        cursorRow = juce::jlimit (0, kNumRows - 1, cursorRow + dRow);
        cursorCol = juce::jlimit (0, getColumns() - 1, cursorCol + dCol);
    }
    cursorShown = true;

    if (extendSelection)
    {
        selection.clear();
        selection.addArea (src::Area::between (cursorAnchorRow, cursorAnchorCol, cursorRow, cursorCol));
        selectionChanged();
    }
    repaint();
    if (onCursorMoved) onCursorMoved (cursorRow, cursorCol);
}

void GridView::toggleAtCursor()
{
    cursorShown = true;
    const int r = cursorRow, c = cursorCol;
    if (pat().get (r, c).active)
    {
        edit ([r, c] (src::CellGrid& g) { cellOf (g, r, c) = {}; });
        return;
    }
    auto& history = proc.getHistory();
    history.begin();
    placeCell (r, c);
    history.commit();
    repaint();
    if (onEdited) onEdited();
}

bool GridView::deleteAtCursor()
{
    if (! cursorShown) return false;
    if (! pat().get (cursorRow, cursorCol).active) return true;
    const int r = cursorRow, c = cursorCol;
    edit ([r, c] (src::CellGrid& g) { cellOf (g, r, c) = {}; });
    return true;
}

void GridView::clearAll()
{
    edit ([] (src::CellGrid& g)
    {
        // Only the columns on show (with 32 columns, anything kept past them stays).
        for (int r = 0; r < kNumRows; ++r)
            for (int c = 0; c < src::gridColumns(); ++c) cellOf (g, r, c) = {};
    });
}

void GridView::nudge (int dRow, int dCol)
{
    edit ([&] (src::CellGrid& g)
    {
        if (selection.any()) src::moveCells (g, selection, dRow, dCol);
        else { auto all = src::Selection().orAll(); src::moveCells (g, all, dRow, dCol); }
    });
    selectionChanged();
}

void GridView::applyFunction (src::Function f, float amount)
{
    const bool had = selection.any();
    auto sel = selection.orAll();
    const auto seed = (uint32_t) random.nextInt();
    edit ([&] (src::CellGrid& g) { src::applyFunction (g, sel, f, seed, amount); });
    if (had) { selection = sel; selectionChanged(); }
}

//==============================================================================
void GridView::mouseDown (const juce::MouseEvent& e)
{
    int row, col;
    gesture = Gesture::none;

    // Grabbing the right end of a step changes its length (all selected steps together if it is selected).
    const bool onStepEdge = ! e.mods.isPopupMenu() && ! e.mods.isCtrlDown() && ! e.mods.isCommandDown()
                            && lengthEdgeAt (e.position, row, col);
    // The pattern's end line: drag it to change the number of steps.
    if (! onStepEdge && ! e.mods.isPopupMenu() && overEndLine (e.position))
    {
        gesture = Gesture::dragEnd;
        return;
    }
    // The loop start line: drag it to choose where the pattern starts looping.
    if (! onStepEdge && ! e.mods.isPopupMenu() && overStartLine (e.position))
    {
        gesture = Gesture::dragStart;
        return;
    }
    if (onStepEdge)
    {
        proc.getHistory().begin();
        gesture = Gesture::resizeLength;
        editRow = row; editCol = col;
        editAnchor = e.position;
        baseGrid = src::readGrid (pat());
        return;
    }
    if (! cellAt (e.position, row, col)) return;
    cursorRow = row;   // the keyboard cursor continues from the last cell clicked
    cursorCol = col;

    // Everything one mouse gesture changes becomes a single undo step (committed on mouse up).
    auto& history = proc.getHistory();
    history.begin();
    lastRow = anchorRow = row;
    lastCol = anchorCol = col;
    lastPos = anchorPos = posAt (e.position);
    editAnchor = e.position;
    const bool ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();

    if (tool == Tool::timing || tool == Tool::chance)
    {
        // Paint a timing / chance onto existing steps; right-click puts them back to normal.
        const bool reset = e.mods.isPopupMenu();
        gesture = tool == Tool::timing ? (reset ? Gesture::resetTiming : Gesture::setTiming)
                                       : (reset ? Gesture::resetChance : Gesture::setChance);
        applyAt (row, col);
    }
    else if (tool == Tool::select)
    {
        if (e.mods.isPopupMenu())
        {
            history.commit();
            juce::PopupMenu m;
            const bool any = selection.any();
            m.addItem (1, "Copy", true);
            m.addItem (2, "Cut", true);
            m.addItem (3, "Paste here", hasClipboard());
            m.addItem (4, "Duplicate", any);
            m.addItem (5, "Delete", any);
            m.addSeparator();
            m.addItem (6, "Select all");
            m.addItem (7, "Select nothing", any);
            juce::Component::SafePointer<GridView> safe (this);
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe, row, col] (int result)
            {
                if (safe == nullptr) return;
                switch (result)
                {
                    case 1: safe->copySelection(); break;
                    case 2: safe->cutSelection(); break;
                    case 3: safe->pasteAt (row, col); break;
                    case 4: safe->duplicate(); break;
                    case 5: safe->deleteSelection(); break;
                    case 6: safe->selectAll(); break;
                    case 7: safe->clearSelection(); break;
                    default: break;
                }
            });
            return;
        }

        const bool adding = e.mods.isShiftDown() || ctrl;   // Ctrl (or Shift) + click / drag adds to the selection
        if (selection.get (row, col) && pat().get (row, col).active && ! adding)
        {
            // Drag a selected step: changes volume / pan (hold Ctrl = pitch) of all selected steps together.
            gesture = Gesture::editSelection;
            baseGrid = src::readGrid (pat());
            editPitchMode = false;
        }
        else
        {
            gesture = Gesture::selectRect;
            baseSelection = adding ? selection : src::Selection();
            selection = baseSelection;
            selection.addArea (src::Area::between (row, col, row, col));
            selectionChanged();
        }
    }
    else if (tool == Tool::move)
    {
        baseGrid = src::readGrid (pat());
        baseSelection = selection;
        gesture = ctrl ? (e.mods.isShiftDown() ? Gesture::moveColumn : Gesture::moveRow) : Gesture::moveAll;
    }
    else if (e.mods.isPopupMenu() || tool == Tool::erase)
    {
        gesture = Gesture::erase;
        if (subMode()) eraseAt (row, col, lastPos);
        else applyAlongLine (row, col, row, col);
    }
    else if (tool == Tool::line)
    {
        gesture = Gesture::line;
        baseGrid = src::readGrid (pat());
        lineSeed = random.nextInt64();
        drawLinePreview (row, lastPos, false);
    }
    else if (e.mods.isAltDown())
    {
        // Alt-click: the step's settings (on an empty cell a new step is placed first).
        placeCell (row, col);
        history.commit();   // the settings pop-up records its own undo step
        if (onCellDialog) onCellDialog (row, col, getCellBounds (row, col));
    }
    else if (subMode() ? subSlotUsed (pat().get (row, lastPos / kSub), lastPos % kSub) : pat().get (row, col).active)
    {
        // Drag a step: up/down = volume, left/right = pan; Ctrl + drag = pitch.
        gesture = Gesture::editAxes;
        editRow = row; editCol = subMode() ? lastPos / kSub : col;
        editStart = pat().get (editRow, editCol);
        editPitchMode = ctrl;
    }
    else
    {
        gesture = Gesture::paint;
        applyAlongPositions (row, lastPos, row, lastPos);
    }

    repaint();
}

void GridView::mouseDrag (const juce::MouseEvent& e)
{
    int row, col;
    cellAt (e.position, row, col);   // drags outside the grid stick to its edge
    row = juce::jlimit (0, kNumRows - 1, row);
    col = juce::jlimit (0, getColumns() - 1, col);
    const float fine = e.mods.isShiftDown() ? 0.2f : 1.0f;

    switch (gesture)
    {
        case Gesture::editAxes:
        {
            const bool pitchMode = e.mods.isCtrlDown() || e.mods.isCommandDown();
            if (pitchMode != editPitchMode)
            {
                // Switching between volume/pan and pitch mid-drag: continue from where we are.
                editPitchMode = pitchMode;
                editStart = pat().get (editRow, editCol);
                editAnchor = e.position;
            }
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
            pat().set (editRow, editCol, c);
            if (onHover) onHover (editRow, editCol);
            break;
        }

        case Gesture::editSelection:
        {
            const bool pitchMode = e.mods.isCtrlDown() || e.mods.isCommandDown();
            if (pitchMode != editPitchMode)
            {
                editPitchMode = pitchMode;
                baseGrid = src::readGrid (pat());
                editAnchor = e.position;
            }
            const float dx = (e.position.x - editAnchor.x) * fine;
            const float dy = (e.position.y - editAnchor.y) * fine;
            auto g = baseGrid;
            for (int r = 0; r < kNumRows; ++r)
                for (int c = 0; c < getColumns(); ++c)
                {
                    auto& v = cellOf (g, r, c);
                    if (! selection.get (r, c) || ! v.active) continue;
                    if (editPitchMode)
                        v.pitch = juce::jlimit (src::kMinPitch, src::kMaxPitch, v.pitch - dy * 0.1f);
                    else
                    {
                        v.volume = juce::jlimit (0.0f, 1.0f, v.volume - dy / 150.0f);
                        v.pan    = juce::jlimit (-1.0f, 1.0f, v.pan + dx / 150.0f);
                    }
                }
            src::writeGrid (pat(), g);
            if (onHover) onHover (anchorRow, anchorCol);
            break;
        }

        case Gesture::resizeLength:
        {
            // Snaps to the Grid (Shift = the finest steps); the whole move is recomputed from where the drag started.
            const float rawDelta = (e.position.x - editAnchor.x) / cellW;
            const float unit = e.mods.isShiftDown() ? 1.0f / (float) kSub : (float) unit24() / (float) kSub;
            auto g = baseGrid;
            const bool together = selection.get (editRow, editCol);
            auto stretch = [&] (int r, int c)
            {
                auto& v = cellOf (g, r, c);
                if (! v.active) return;
                const float snapped = std::round ((v.length + rawDelta) / unit) * unit;
                v.length = juce::jlimit (src::kMinCellLength, src::kMaxCellLength, std::round (snapped * (float) kSub) / (float) kSub);
            };
            if (together)
            {
                for (int r = 0; r < kNumRows; ++r)
                    for (int c = 0; c < getColumns(); ++c)
                        if (selection.get (r, c)) stretch (r, c);
            }
            else
                stretch (editRow, editCol);
            src::writeGrid (pat(), g);
            if (onHover) onHover (editRow, editCol);
            break;
        }

        case Gesture::dragEnd:
        {
            // The end line follows the mouse, on column edges (at least 1 step).
            const int len = juce::jlimit (1, getColumns(), (int) std::lround ((e.position.x - origin.x) / cellW));
            if (len != proc.getEngine().getPatternLength())
            {
                proc.getEngine().setPatternLength (len);
                if (onLengthChanged) onLengthChanged();
            }
            break;
        }

        case Gesture::dragStart:
        {
            auto& engine = proc.getEngine();
            const int s = juce::jlimit (0, engine.getPatternLength() - 1, (int) std::lround ((e.position.x - origin.x) / cellW));
            if (s != engine.getLoopStart())
            {
                engine.setLoopStart (s);
                if (onLengthChanged) onLengthChanged();
            }
            break;
        }

        case Gesture::line:
            drawLinePreview (row, posAt (e.position), e.mods.isShiftDown());
            lastRow = row; lastCol = col;
            break;

        case Gesture::selectRect:
            selection = baseSelection;
            selection.addArea (src::Area::between (anchorRow, anchorCol, row, col));
            selectionChanged();
            break;

        case Gesture::moveAll:
        case Gesture::moveRow:
        case Gesture::moveColumn:
        {
            const int dCol = (int) std::lround ((e.position.x - editAnchor.x) / cellW);
            const int dRow = (int) std::lround ((e.position.y - editAnchor.y) / cellH);
            auto g = baseGrid;
            if (gesture == Gesture::moveRow)         src::moveRow (g, anchorRow, dCol);
            else if (gesture == Gesture::moveColumn) src::moveColumn (g, anchorCol, dRow);
            else if (baseSelection.any())
            {
                auto sel = baseSelection;
                src::moveCells (g, sel, dRow, dCol);
                if (! (sel == selection)) { selection = sel; selectionChanged(); }
            }
            else
            {
                auto all = src::Selection().orAll();
                src::moveCells (g, all, dRow, dCol);
            }
            src::writeGrid (pat(), g);
            break;
        }

        case Gesture::none:
            break;

        default:
        {
            // Drawing (and erasing sub-steps) follows the Grid: one step per Grid unit along the way.
            const int q = posAt (e.position);
            if (gesture == Gesture::paint || (gesture == Gesture::erase && subMode()))
            {
                if (row != lastRow || q != lastPos)
                    applyAlongPositions (lastRow, lastPos, row, q);
            }
            else if (row != lastRow || col != lastCol)
                applyAlongLine (lastRow, lastCol, row, col);
            lastRow = row; lastCol = col; lastPos = q;
            hoverRow = row; hoverCol = col;
            if (onHover) onHover (row, col);
            break;
        }
    }
    repaint();
}

void GridView::mouseUp (const juce::MouseEvent&)
{
    gesture = Gesture::none;
    proc.getHistory().commit();
    repaint();
    if (onEdited) onEdited();
}

void GridView::mouseMove (const juce::MouseEvent& e)
{
    int row, col;
    int er, ec;
    const bool overEnd = ! lengthEdgeAt (e.position, er, ec) && overEndLine (e.position);
    const bool overStart = ! overEnd && ! lengthEdgeAt (e.position, er, ec) && overStartLine (e.position);
    const bool edge = overEnd || overStart || lengthEdgeAt (e.position, er, ec);
    if (overEnd != hoverEnd) { hoverEnd = overEnd; repaint(); }
    if (overStart != hoverStart) { hoverStart = overStart; repaint(); }
    if (edge != overLengthEdge)
    {
        overLengthEdge = edge;
        if (edge) setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        else updateCursor();
        repaint();
    }
    if (! cellAt (e.position, row, col)) row = col = -1;
    if (row != hoverRow || col != hoverCol || tool == Tool::move)
    {
        hoverRow = row; hoverCol = col;
        if (onHover) onHover (row, col);
        repaint();
    }
}

void GridView::mouseExit (const juce::MouseEvent&)
{
    hoverRow = hoverCol = -1;
    hoverEnd = hoverStart = false;
    if (onHover) onHover (-1, -1);
    repaint();
}

//==============================================================================
void GridView::timerCallback()
{
    auto& engine = proc.getEngine();
    const int playCol = engine.getPlayingPattern() == engine.getSelectedPattern() ? engine.getPlayheadColumn() : -1;
    const int len = engine.getPatternLength();
    const int loopStart = engine.getLoopStart(), loopLen = juce::jmax (1, len - loopStart);
    if (playCol >= loopStart && playCol < len && playCol != lastPlayhead)
    {
        // At fast tempos several columns can pass between two screen refreshes (counted inside the loop).
        const bool inLoop = lastPlayhead >= loopStart && lastPlayhead < len;
        int steps = ! inLoop ? 1 : (playCol - lastPlayhead + loopLen) % loopLen;
        steps = juce::jlimit (1, loopLen, steps);
        for (int s = steps - 1; s >= 0; --s)
        {
            const int col = loopStart + (playCol - loopStart - s + loopLen) % loopLen;
            for (int row = 0; row < kNumRows; ++row)
                if (pat().get (row, col).active)
                    flash[(size_t) (row * kNumSteps + col)] = 1.0f;
        }
    }
    lastPlayhead = playCol;

    for (auto& f : flash) f *= 0.78f;
    repaint();
}
