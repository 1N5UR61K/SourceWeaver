// Tests for the Phase 3 editing tools (core/PatternTools). No audio, no JUCE.
#include "source/PatternTools.h"
#include "source/Timing.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace src;

namespace
{
int failures = 0;
void check (bool ok, const std::string& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    if (! ok) ++failures;
}

CellValue on (float vol = 0.8f, float pitch = 0.0f)
{
    CellValue c; c.active = true; c.volume = vol; c.pitch = pitch; return c;
}
bool active (const CellGrid& g, int r, int c) { return g[(size_t) cellIndex (r, c)].active; }
int  countActive (const CellGrid& g) { int n = 0; for (auto& c : g) n += c.active ? 1 : 0; return n; }
const CellValue& at (const CellGrid& g, int r, int c) { return g[(size_t) cellIndex (r, c)]; }
} // namespace

int main()
{
    std::printf ("Sourcerer editing tools test\n");

    // --- Pattern <-> grid round trip ------------------------------------------------
    {
        Pattern p;
        CellGrid g {};
        g[(size_t) cellIndex (3, 7)] = on (0.5f, 2.0f);
        writeGrid (p, g);
        const auto back = readGrid (p);
        check (back[(size_t) cellIndex (3, 7)].active && std::abs (back[(size_t) cellIndex (3, 7)].pitch - 2.0f) < 0.01f
               && countActive (back) == 1, "grid: write and read back");
    }

    // --- Selection ------------------------------------------------------------------
    {
        Selection s;
        s.addArea (Area::between (5, 9, 2, 3));   // corners in any order
        const auto b = s.bounds();
        check (b.row == 2 && b.col == 3 && b.rows == 4 && b.cols == 7 && s.count() == 28, "selection: rectangle and bounds");
        check (! Selection().any() && Selection().orAll().count() == kNumCells, "selection: empty means the whole grid");
    }

    // --- Copy / paste / repeat --------------------------------------------------------
    {
        CellGrid g {};
        g[(size_t) cellIndex (0, 0)] = on (0.3f);
        g[(size_t) cellIndex (1, 1)] = on (0.6f);
        Selection s; s.addArea ({ 0, 0, 2, 4 });   // 2 rows x 4 steps
        const auto clip = copyCells (g, s);
        check (clip.rows == 2 && clip.cols == 4, "copy: keeps the shape");

        Selection pasted;
        pasteClip (g, clip, 10, 30, &pasted);   // only 2 of the 4 steps fit
        check (active (g, 10, 30) && active (g, 11, 31) && std::abs (at (g, 10, 30).volume - 0.3f) < 0.01f
               && pasted.count() == 4, "paste: lands at the target, cut off at the grid edge");

        // Pasting empty cells from the clip overwrites (it's a copy of the area, not just the steps).
        g[(size_t) cellIndex (11, 30)] = on();
        pasteClip (g, clip, 10, 30);
        check (! active (g, 11, 30), "paste: the copied empty cells clear what was there");

        CellGrid h {};
        h[(size_t) cellIndex (4, 0)] = on();
        Selection s2; s2.addArea ({ 4, 0, 1, 4 });
        Selection result;
        const int copies = repeatRight (h, s2, 20, &result);
        int hits = 0;
        for (int c = 0; c < kNumSteps; ++c) hits += active (h, 4, c) ? 1 : 0;
        check (copies == 7 && hits == 8 && active (h, 4, 28) && result.count() == 32,
               "repeat x N: fills to the end of the grid (" + std::to_string (copies) + " copies)");

        CellGrid e = g;
        eraseCells (e, s);
        check (! active (e, 0, 0) && ! active (e, 1, 1) && active (e, 10, 30), "erase: removes only the selected cells");
        eraseCells (e, Selection().orAll());
        check (countActive (e) == 0, "erase: with nothing selected = the whole grid");
    }

    // --- Move (wraps around) -------------------------------------------------------------
    {
        CellGrid g {};
        g[(size_t) cellIndex (0, 31)] = on();
        g[(size_t) cellIndex (5, 5)] = on();
        Selection s; s.set (0, 31);
        moveCells (g, s, -1, 2);
        check (active (g, 31, 1) && ! active (g, 0, 31) && s.get (31, 1) && s.count() == 1 && active (g, 5, 5),
               "move: wraps around the edges, the selection follows, others stay");

        Selection all = Selection().orAll();
        CellGrid h = g;
        moveCells (h, all, 0, 32);
        check (h[(size_t) cellIndex (5, 5)].active && countActive (h) == countActive (g), "move: a full lap changes nothing");

        CellGrid r {};
        r[(size_t) cellIndex (2, 0)] = on();
        r[(size_t) cellIndex (3, 0)] = on();
        moveRow (r, 2, -1);
        check (active (r, 2, 31) && active (r, 3, 0), "move row: only that row moves (and wraps)");
        moveColumn (r, 0, 1);
        check (active (r, 4, 0) && ! active (r, 3, 0) && active (r, 2, 31), "move column: only that column moves");
    }

    // --- Functions ------------------------------------------------------------------------
    {
        CellGrid g {};
        g[(size_t) cellIndex (0, 0)] = on (0.2f);
        g[(size_t) cellIndex (0, 1)] = on (0.4f);
        Selection s; s.addArea ({ 0, 0, 2, 4 });

        auto m = g; auto ms = s;
        applyFunction (m, ms, Function::mirror, 1);
        check (active (m, 0, 3) && active (m, 0, 2) && ! active (m, 0, 0) && std::abs (at (m, 0, 3).volume - 0.2f) < 0.01f,
               "mirror: reverses the selection in time");

        auto f = g; auto fs = s;
        applyFunction (f, fs, Function::flip, 1);
        check (active (f, 1, 0) && active (f, 1, 1) && ! active (f, 0, 0), "flip: upside down");

        CellGrid r {};
        r[(size_t) cellIndex (0, 0)] = on();   // top-left of a 4x4 square
        r[(size_t) cellIndex (0, 3)] = on();   // top-right
        Selection rs; rs.addArea ({ 0, 0, 4, 4 });
        applyFunction (r, rs, Function::rotate, 1);
        check (active (r, 0, 3) && active (r, 3, 3) && countActive (r) == 2, "rotate: 90 degrees clockwise");
        for (int i = 0; i < 3; ++i) applyFunction (r, rs, Function::rotate, 1);
        check (active (r, 0, 0) && active (r, 0, 3) && countActive (r) == 2, "rotate: 4 times = back to the start");

        // Shuffles keep every step (and keep rows intact for row shuffle).
        CellGrid sh {};
        for (int c = 0; c < kNumSteps; ++c) sh[(size_t) cellIndex (c % 8, c)] = on();
        auto a = sh; Selection as = Selection().orAll();
        applyFunction (a, as, Function::shuffleRows, 42);
        bool rowsKept = countActive (a) == countActive (sh);
        for (int c = 0; c < kNumSteps; ++c)
        {
            int n = 0;
            for (int rr = 0; rr < kNumRows; ++rr) n += active (a, rr, c) ? 1 : 0;
            rowsKept = rowsKept && n == 1;   // still one step in every column
        }
        check (rowsKept && a != sh, "shuffle rows: same steps, rows in a new order");

        auto b = sh; Selection bs = Selection().orAll();
        applyFunction (b, bs, Function::shuffleColumns, 42);
        bool colsKept = countActive (b) == countActive (sh);
        for (int rr = 0; rr < 8; ++rr)
        {
            int n = 0;
            for (int c = 0; c < kNumSteps; ++c) n += active (b, rr, c) ? 1 : 0;
            colsKept = colsKept && n == 4;   // each row still has its 4 steps
        }
        check (colsKept && b != sh, "shuffle columns: same steps, columns in a new order");

        auto again = sh; Selection ag = Selection().orAll();
        applyFunction (again, ag, Function::shuffleColumns, 42);
        check (again == b, "shuffle: the same seed gives the same result");

        // Random switch: steps trade columns, each keeping its row (sound) and values.
        // The same columns still play (rhythm kept), but which sound plays when changes.
        CellGrid rnd {};
        for (int k = 0; k < 8; ++k)
        {
            const int row = k % 4;
            auto v = on (0.1f * (float) (row + 1), (float) row);   // values belong to the row's step
            rnd[(size_t) cellIndex (row, k * 2)] = v;
        }
        rnd[(size_t) cellIndex (20, 20)] = on();   // outside the selection
        Selection box; box.addArea ({ 0, 0, 4, 16 });
        auto sw = rnd; auto swSel = box;
        applyFunction (sw, swSel, Function::randomSwitch, 7, 1.0f);
        bool rhythmKept = true, rowCountsKept = true, valuesTravel = true;
        int changedColumns = 0;
        for (int c = 0; c < 16; ++c)
        {
            int before = 0, after = 0, rowBefore = -1, rowAfter = -1;
            for (int r = 0; r < 4; ++r)
            {
                if (active (rnd, r, c)) { ++before; rowBefore = r; }
                if (active (sw, r, c))
                {
                    ++after; rowAfter = r;
                    valuesTravel = valuesTravel && std::abs (at (sw, r, c).volume - 0.1f * (float) (r + 1)) < 1e-4f
                                   && std::abs (at (sw, r, c).pitch - (float) r) < 1e-4f;
                }
            }
            rhythmKept = rhythmKept && before == after;
            changedColumns += rowBefore != rowAfter ? 1 : 0;
        }
        for (int r = 0; r < 4; ++r)
        {
            int before = 0, after = 0;
            for (int c = 0; c < kNumSteps; ++c) { before += active (rnd, r, c) ? 1 : 0; after += active (sw, r, c) ? 1 : 0; }
            rowCountsKept = rowCountsKept && before == after;
        }
        check (rhythmKept && rowCountsKept && valuesTravel && changedColumns > 0 && active (sw, 20, 20),
               "random switch: same rhythm, each sound keeps its values, which sound plays when is shuffled ("
                   + std::to_string (changedColumns) + " columns changed)");
        auto none = rnd; auto noneSel = box;
        applyFunction (none, noneSel, Function::randomSwitch, 7, 0.0f);
        check (none == rnd, "random switch 0%: nothing moves");
    }

    // --- Mutate -------------------------------------------------------------------------
    {
        CellGrid base {};
        for (int c = 0; c < kNumSteps; ++c) base[(size_t) cellIndex (0, c)] = on (0.5f, 0.0f);
        base[(size_t) cellIndex (1, 0)] = on (0.5f, 0.0f);
        Selection row0; row0.addArea ({ 0, 0, 1, kNumSteps });
        const int q = getDefaultQuantizeIndex();

        MutateSettings m;
        m.volume = 0.3f; m.pitch = 7.0f; m.seed = 99;
        CellGrid g;
        mutateCells (g, base, row0, m, q);
        bool inRange = true, changed = false, whole = true;
        for (int c = 0; c < kNumSteps; ++c)
        {
            const auto& v = at (g, 0, c);
            inRange = inRange && v.volume >= 0.2f - 1e-4f && v.volume <= 0.8f + 1e-4f && std::abs (v.pitch) <= 7.0f;
            changed = changed || std::abs (v.volume - 0.5f) > 0.05f;
            whole = whole && std::abs (v.pitch - std::round (v.pitch)) < 1e-4f;
        }
        check (inRange && changed && whole, "mutate: random changes stay within the amounts, whole semitones");
        check (std::abs (at (g, 1, 0).volume - 0.5f) < 1e-6f, "mutate: unselected steps are left alone");

        CellGrid g2;
        mutateCells (g2, base, row0, m, q);
        check (g2 == g, "mutate: same seed = same result (sliders scale smoothly)");
        m.seed = 100;
        mutateCells (g2, base, row0, m, q);
        check (g2 != g, "mutate: Mutate again rolls new values");

        MutateSettings half = m; half.seed = 99; half.volume = 0.15f; half.pitch = 0.0f;
        mutateCells (g2, base, row0, half, q);
        bool halfway = true;
        for (int c = 0; c < kNumSteps; ++c)
            halfway = halfway && std::abs ((at (g2, 0, c).volume - 0.5f) * 2.0f - (at (g, 0, c).volume - 0.5f)) < 1e-4f;
        check (halfway, "mutate: half the amount = half the change for every step");

        MutateSettings off; off.offset = true; off.volume = -0.2f; off.pitch = 12.0f; off.chance = -0.5f;
        mutateCells (g2, base, row0, off, q);
        bool same = true;
        for (int c = 0; c < kNumSteps; ++c)
        {
            const auto& v = at (g2, 0, c);
            same = same && std::abs (v.volume - 0.3f) < 1e-4f && std::abs (v.pitch - 12.0f) < 1e-4f
                   && std::abs (v.probability - 0.5f) < 1e-4f;
        }
        check (same, "mutate offset: adds the same amount to every step");

        MutateSettings t; t.timing = 1.0f; t.seed = 3;
        mutateCells (g2, base, row0, t, q);
        bool allTimed = true;
        for (int c = 0; c < kNumSteps; ++c) allTimed = allTimed && at (g2, 0, c).timing >= 0;
        check (allTimed, "mutate timing 100%: every step gets a repeat or stretch");
    }

    // --- Curves ---------------------------------------------------------------------------
    {
        CellGrid base {};
        base[(size_t) cellIndex (31, 31)] = on();   // outside the area, must stay
        base[(size_t) cellIndex (3, 2)] = on();     // inside, gets replaced
        const Area area { 0, 0, 16, 16 };
        CellValue tmpl; tmpl.volume = 0.7f;

        CurveSettings s; s.shape = CurveShape::ramp; s.period = 16.0f;
        CellGrid g;
        drawCurve (g, base, area, s, tmpl);
        bool onePerColumn = true;
        for (int c = 0; c < 16; ++c)
        {
            int n = 0;
            for (int r = 0; r < 16; ++r) n += active (g, r, c) ? 1 : 0;
            onePerColumn = onePerColumn && n == 1;
        }
        check (onePerColumn && active (g, 31, 31) && ! active (g, 3, 2), "curve: exactly one step per column, outside untouched");
        check (active (g, 15, 0) && active (g, 1, 15) && std::abs (at (g, 15, 0).volume - 0.7f) < 1e-4f,
               "curve ramp: rises from the bottom to the top");

        s.flipY = true;
        drawCurve (g, base, area, s, tmpl);
        check (active (g, 0, 0) && active (g, 14, 15), "curve: Flip Y turns it upside down");
        s.flipY = false; s.flipX = true;
        drawCurve (g, base, area, s, tmpl);
        check (active (g, 15, 15) && active (g, 1, 0), "curve: Flip X reverses it");

        CurveSettings sine; sine.period = 8.0f;
        const float a0 = curveValue (sine, 0, 32), a2 = curveValue (sine, 2, 32), a8 = curveValue (sine, 8, 32);
        check (std::abs (a0 - 0.5f) < 1e-4f && std::abs (a2 - 1.0f) < 1e-4f && std::abs (a8 - a0) < 1e-4f,
               "curve sine: period 8 repeats every 8 steps");
        sine.scale = 0.5f; sine.yOffset = 0.2f;
        check (std::abs (curveValue (sine, 2, 32) - (0.5f + 0.25f + 0.1f)) < 1e-4f, "curve: Scale and Y offset");

        CurveSettings tri; tri.shape = CurveShape::triangle; tri.period = 16.0f; tri.xOffset = 0.5f;
        check (std::abs (curveValue (tri, 0, 32) - 1.0f) < 1e-4f, "curve: X offset shifts it along time");

        CurveSettings sh; sh.shape = CurveShape::sampleHold; sh.period = 16.0f; sh.seed = 5;
        bool held = true;
        for (int k = 0; k < 32; k += 4)
            for (int j = 1; j < 4; ++j) held = held && curveValue (sh, k, 32) == curveValue (sh, k + j, 32);
        const float before = curveValue (sh, 0, 32);
        sh.seed = 6;
        check (held && curveValue (sh, 0, 32) != before, "curve sample & hold: holds 4 steps, re-roll changes it");

        CurveSettings ex; ex.shape = CurveShape::exponential; ex.period = 32.0f;
        check (curveValue (ex, 8, 32) < 0.25f * 0.7f && curveValue (ex, 0, 32) == 0.0f, "curve exponential: starts slow");
    }

    // --- Line -----------------------------------------------------------------------------
    {
        const auto l = lineCells (0, 0, 3, 9);
        bool connected = true;
        for (size_t i = 1; i < l.size(); ++i)
            connected = connected && std::abs (l[i].first - l[i - 1].first) <= 1 && std::abs (l[i].second - l[i - 1].second) <= 1;
        check (l.size() == 10 && connected && l.back() == std::make_pair (3, 9), "line: no gaps, ends where you let go");
    }

    // --- Random timing helper ------------------------------------------------------------
    {
        const int q = getDefaultQuantizeIndex();   // 1/16
        bool ok = true;
        for (uint32_t i = 0; i < 50; ++i)
        {
            const int rep = randomTimingFor (q, true, false, hashBits (1, i));
            const int str = randomTimingFor (q, false, true, hashBits (2, i));
            ok = ok && rep >= 0 && getNoteLength (rep).beats < 0.25 && str >= 0 && getNoteLength (str).beats > 0.25;
        }
        check (ok, "random timing: repeats are shorter than the grid, stretches longer");
    }

    std::printf (failures == 0 ? "ALL EDIT CHECKS PASSED\n" : "%d EDIT CHECK(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
