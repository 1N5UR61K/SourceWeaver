// Tests for the Phase 3 editing tools (core/PatternTools). No audio, no JUCE.
#include "source/Generators.h"
#include "source/PatternTools.h"
#include "source/Timing.h"
#include "source/Scales.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
    std::printf ("Sourceweaver editing tools test\n");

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
        check (! Selection().any() && Selection().orAll().count() == kNumRows * gridColumns(), "selection: empty means the whole grid");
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
        for (int c = 0; c < kDefaultSteps; ++c) hits += active (h, 4, c) ? 1 : 0;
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
        for (int c = 0; c < kDefaultSteps; ++c) sh[(size_t) cellIndex (c % 8, c)] = on();
        auto a = sh; Selection as = Selection().orAll();
        applyFunction (a, as, Function::shuffleRows, 42);
        bool rowsKept = countActive (a) == countActive (sh);
        for (int c = 0; c < kDefaultSteps; ++c)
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
            for (int c = 0; c < kDefaultSteps; ++c) n += active (b, rr, c) ? 1 : 0;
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
            for (int c = 0; c < kDefaultSteps; ++c) { before += active (rnd, r, c) ? 1 : 0; after += active (sw, r, c) ? 1 : 0; }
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
        for (int c = 0; c < kDefaultSteps; ++c) base[(size_t) cellIndex (0, c)] = on (0.5f, 0.0f);
        base[(size_t) cellIndex (1, 0)] = on (0.5f, 0.0f);
        Selection row0; row0.addArea ({ 0, 0, 1, kDefaultSteps });
        const int q = getDefaultQuantizeIndex();

        MutateSettings m;
        m.volume = 0.3f; m.pitch = 7.0f; m.seed = 99;
        CellGrid g;
        mutateCells (g, base, row0, m, q);
        bool inRange = true, changed = false, whole = true;
        for (int c = 0; c < kDefaultSteps; ++c)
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
        for (int c = 0; c < kDefaultSteps; ++c)
            halfway = halfway && std::abs ((at (g2, 0, c).volume - 0.5f) * 2.0f - (at (g, 0, c).volume - 0.5f)) < 1e-4f;
        check (halfway, "mutate: half the amount = half the change for every step");

        MutateSettings off; off.offset = true; off.volume = -0.2f; off.pitch = 12.0f; off.chance = -0.5f;
        mutateCells (g2, base, row0, off, q);
        bool same = true;
        for (int c = 0; c < kDefaultSteps; ++c)
        {
            const auto& v = at (g2, 0, c);
            same = same && std::abs (v.volume - 0.3f) < 1e-4f && std::abs (v.pitch - 12.0f) < 1e-4f
                   && std::abs (v.probability - 0.5f) < 1e-4f;
        }
        check (same, "mutate offset: adds the same amount to every step");

        MutateSettings t; t.timing = 1.0f; t.seed = 3;
        mutateCells (g2, base, row0, t, q);
        bool allTimed = true;
        for (int c = 0; c < kDefaultSteps; ++c) allTimed = allTimed && at (g2, 0, c).timing >= 0;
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
        {
            // Mono: the curve's step is the only one left in each of its columns (rows outside the area too).
            CellGrid mb = base;
            mb[(size_t) cellIndex (20, 5)] = on();
            CellGrid mg;
            drawCurve (mg, mb, area, s, tmpl);
            const bool before = active (mg, 20, 5);
            keepOnePerColumn (mg, mb, area.col, area.cols);
            int most = 0;
            for (int c = 0; c < 16; ++c)
            {
                int n = 0;
                for (int r = 0; r < kNumRows; ++r) n += active (mg, r, c) ? 1 : 0;
                most = std::max (most, n);
            }
            check (before && ! active (mg, 20, 5) && most == 1 && active (mg, 31, 31), "mono: Curve / Pattern keep one step per column");
            // A drum-like column with two new steps: the louder one stays.
            CellGrid d {};
            CellValue soft = on(); soft.volume = 0.4f;
            CellValue loud = on(); loud.volume = 0.9f;
            d[(size_t) cellIndex (2, 0)] = soft;
            d[(size_t) cellIndex (9, 0)] = loud;
            keepOnePerColumn (d, CellGrid {}, 0, 4);
            check (active (d, 9, 0) && ! active (d, 2, 0), "mono: the loudest new step of a column wins");
        }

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

    // --- Generators (Phase 5) ------------------------------------------------------------
    {
        const CellValue tmpl = on();
        auto rowHits = [] (const CellGrid& g, int r, int c0 = 0, int n = kDefaultSteps)
        {
            int k = 0; for (int c = c0; c < c0 + n; ++c) k += active (g, r, c) ? 1 : 0; return k;
        };
        CellGrid base {};
        base[(size_t) cellIndex (20, 3)] = on (0.3f);   // outside every target below
        GenTarget two { { 2, 5 }, 0, 16 };

        const auto e = euclidean (8, 3, 0);
        const auto er = euclidean (8, 3, 1);
        check (e == std::vector<bool> { 1, 0, 0, 1, 0, 0, 1, 0 } && er == std::vector<bool> { 0, 1, 0, 0, 1, 0, 0, 1 },
               "euclidean: 3 in 8 = x..x..x. and Rotate shifts it");

        GenSettings s;
        s.eSteps = 16; s.eHits = 4; s.eSpread = 1;
        CellGrid g;
        generate (GenKind::euclidean, s, g, base, two, tmpl, getDefaultQuantizeIndex());
        check (rowHits (g, 2) == 4 && rowHits (g, 5) == 5 && active (g, 2, 0) && active (g, 2, 12) && active (g, 20, 3)
                   && countActive (g) == 10, "euclidean: hits per row (+1 per row), only the target is written");

        s = {}; s.eSteps = 5; s.eHits = 2;
        GenTarget wide { { 0 }, 0, 32 };
        generate (GenKind::euclidean, s, g, base, wide, tmpl, getDefaultQuantizeIndex());
        bool loops = true;
        for (int c = 5; c < 32; ++c) loops = loops && active (g, 0, c) == active (g, 0, c - 5);
        check (loops && rowHits (g, 0) == 13, "euclidean: a 5-step rhythm keeps looping over 32 steps");

        s = {}; s.fMode = 0; s.fDensity = 0.25f;
        generate (GenKind::fibonacci, s, g, base, wide, tmpl, getDefaultQuantizeIndex());
        const int goldenHits = rowHits (g, 0);
        CellGrid g2;
        generate (GenKind::fibonacci, s, g2, base, wide, tmpl, getDefaultQuantizeIndex());
        s.seed = 99;
        CellGrid g3;
        generate (GenKind::fibonacci, s, g3, base, wide, tmpl, getDefaultQuantizeIndex());
        check (goldenHits >= 7 && goldenHits <= 9 && g == g2 && g3 != g, "golden ratio: density is kept, same seed = same, Roll changes it");

        s = {}; s.fMode = 1; s.fMaxGap = 8; s.seed = 7;   // seed 7 -> starts at the first gap, on step 0
        generate (GenKind::fibonacci, s, g, base, wide, tmpl, getDefaultQuantizeIndex());
        const int start = active (g, 0, 0) ? 0 : 1;
        check (active (g, 0, start + 1) && active (g, 0, start + 2) && active (g, 0, start + 4) && active (g, 0, start + 7)
                   && active (g, 0, start + 12) && active (g, 0, start + 20) && ! active (g, 0, start + 3),
               "fibonacci gaps: 1, 1, 2, 3, 5, 8");

        s = {}; s.wJump = 2; s.wRests = 0.0f;
        GenTarget many { {}, 0, 32 };
        for (int r = 4; r < 20; ++r) many.rows.push_back (r);
        generate (GenKind::randomWalk, s, g, base, many, tmpl, getDefaultQuantizeIndex());
        bool walk = true;
        int prev = -1;
        for (int c = 0; c < 32; ++c)
        {
            int n = 0, row = -1;
            for (int r = 0; r < kNumRows; ++r) if (r != 20 && active (g, r, c)) { ++n; row = r; }
            walk = walk && n == 1 && row >= 4 && row < 20 && (prev < 0 || std::abs (row - prev) <= 2);
            prev = row;
        }
        check (walk, "random walk: one step per column, inside the rows, moves at most Jump rows");

        s = {}; s.dDensity = 0.0f;
        generate (GenKind::density, s, g, base, many, tmpl, getDefaultQuantizeIndex());
        const bool none = countActive (g) == 1;
        s.dDensity = 1.0f;
        generate (GenKind::density, s, g, base, many, tmpl, getDefaultQuantizeIndex());
        const bool all = countActive (g) == 16 * 32 + 1;
        s.dDensity = 0.3f; s.dWeight = 1; s.dChance = 0.5f;
        generate (GenKind::density, s, g, base, many, tmpl, getDefaultQuantizeIndex());
        int down = 0, other = 0;
        bool chances = true;
        for (int r = 4; r < 20; ++r)
            for (int c = 0; c < 32; ++c)
                if (active (g, r, c))
                {
                    (c % 4 == 0 ? down : other) += 1;
                    chances = chances && at (g, r, c).probability >= 0.5f - 1e-4f && at (g, r, c).probability <= 1.0f;
                }
        check (none && all && down > other / 2 && chances, "density: 0% / 100%, downbeat weighting, random Chance values");

        s = {}; s.aMode = 0; s.aRule = 90; s.aStart = 0;
        GenTarget ca { { 0, 1, 2, 3 }, 0, 32 };
        generate (GenKind::automaton, s, g, base, ca, tmpl, getDefaultQuantizeIndex());
        check (active (g, 0, 16) && rowHits (g, 0) == 1 && active (g, 1, 15) && active (g, 1, 17) && ! active (g, 1, 16)
                   && active (g, 2, 14) && active (g, 2, 18) && rowHits (g, 2) == 2 && rowHits (g, 3) == 4,
               "automaton rule 90: each row grows from the one above (Sierpinski)");
        s.aMode = 1; s.aGenerations = 3;
        generate (GenKind::automaton, s, g, base, many, tmpl, getDefaultQuantizeIndex());
        generate (GenKind::automaton, s, g2, base, many, tmpl, getDefaultQuantizeIndex());
        check (g == g2, "game of life: same seed = same result");

        CellGrid groove {};
        for (int c = 0; c < 32; c += 4) groove[(size_t) cellIndex (8, c)] = on (0.6f);
        for (int c = 2; c < 32; c += 8) groove[(size_t) cellIndex (9, c)] = on (0.4f);
        GenTarget mt { { 8, 9 }, 0, 32 };
        s = {}; s.mChange = 0.0f;
        generate (GenKind::markov, s, g, groove, mt, tmpl, getDefaultQuantizeIndex());
        const bool keep = g == groove;
        s.mChange = 1.0f; s.seed = 5;
        generate (GenKind::markov, s, g, groove, mt, tmpl, getDefaultQuantizeIndex());
        const int n8 = rowHits (g, 8), n9 = rowHits (g, 9);
        bool learned = true;
        for (int c = 0; c < 32; ++c) if (active (g, 8, c)) learned = learned && std::abs (at (g, 8, c).volume - 0.6f) < 1e-4f;
        check (keep && n8 >= 3 && n8 <= 16 && n9 >= 1 && n9 <= 10 && learned && g != groove,
               "markov: 0% keeps it, 100% rolls a new variation with similar density and the row's own sound");

        s = {}; s.pLength = 3; s.pSpread = 2;
        GenTarget pm { { 8, 9 }, 0, 32 };
        generate (GenKind::polymeter, s, g, groove, pm, tmpl, getDefaultQuantizeIndex());
        bool poly = true;
        for (int c = 3; c < 32; ++c) poly = poly && active (g, 8, c) == active (g, 8, c - 3);
        for (int c = 5; c < 32; ++c) poly = poly && active (g, 9, c) == active (g, 9, c - 5);
        check (poly && active (g, 8, 0) && active (g, 8, 3) && active (g, 9, 2) && active (g, 9, 7),
               "polymeter: each row loops its own first 3, 5 ... steps");

        // Scales: only rows whose note is in the scale get steps.
        {
            GenTarget all32 { {}, 0, 32 };
            for (int r = 0; r < kNumRows; ++r) all32.rows.push_back (r);   // notes 36 (C1) .. 67 (G3)
            s = {}; s.scScale = 0; s.scRoot = 0; s.scDensity = 1.0f;         // C major
            const auto inC = rowsInScale (s, all32);
            check (inC.size() == 19 && inC.front() == 0 && inC[1] == 2 && inC[2] == 4 && inC[3] == 5,
                   "scales: 19 of the 32 rows (C1..G3) are in C major, lowest note first");
            bool onlyScale = true, wrote = true;
            for (int p = 0; p < kNumScalePatterns; ++p)
            {
                s.scPattern = p; s.seed = 11u + (uint32_t) p;
                generate (GenKind::scales, s, g, base, all32, tmpl, getDefaultQuantizeIndex());
                int n = 0;
                for (int r = 0; r < kNumRows; ++r)
                    for (int c = 0; c < kDefaultSteps; ++c)
                        if (active (g, r, c)) { ++n; onlyScale = onlyScale && Scales::contains (0, 0, 36 + r); }
                wrote = wrote && n > 0;
            }
            check (onlyScale && wrote, "scales: every pattern writes steps, all on rows in the scale (row 21 of the base cleared)");

            // Rows with their own notes: D minor pentatonic picks D, F, G, A, C.
            s = {}; s.scScale = 3; s.scRoot = 2; s.scPattern = 6; s.scDensity = 1.0f;
            GenTarget custom { { 0, 1, 2, 3, 4, 5 }, 0, 16 };
            custom.rowNotes.assign (kNumRows, 0);
            const int notes[] = { 62, 63, 65, 66, 69, 72 };   // D, D#, F, F#, A, C
            for (int r = 0; r < 6; ++r) custom.rowNotes[(size_t) r] = notes[r];
            const auto inD = rowsInScale (s, custom);
            check (inD == std::vector<int> { 0, 2, 4, 5 }, "scales: uses each row's own MIDI note (D minor pentatonic)");
            s.scScale = 7;   // chromatic but no rows: nothing to write
            GenTarget none0 { {}, 0, 16 };
            check (! generate (GenKind::scales, s, g, base, none0, tmpl, getDefaultQuantizeIndex()).empty(),
                   "scales: says so when there is nothing to write into");
        }

        // Drum roles from file names.
        check (guessDrumRole ("BD_909 hard") == DrumRole::kick && guessDrumRole ("Snare Tight") == DrumRole::snare
                   && guessDrumRole ("open hat 2") == DrumRole::openHat && guessDrumRole ("HH closed") == DrumRole::closedHat
                   && guessDrumRole ("Ride 01") == DrumRole::cymbal && guessDrumRole ("Tom Lo") == DrumRole::lowTom
                   && guessDrumRole ("Clap-01") == DrumRole::clap && guessDrumRole ("Kick") == DrumRole::kick
                   && guessDrumRole ("pad_C3") == DrumRole::none && guessDrumRole ("Shaker") == DrumRole::shaker,
               "drum roles: guessed from file names");

        // Drum generator.
        std::array<DrumRole, kNumRows> roles;
        roles.fill (DrumRole::none);
        roles[0] = DrumRole::kick; roles[1] = DrumRole::snare; roles[2] = DrumRole::closedHat; roles[3] = DrumRole::lowTom;
        CellGrid other5 {};
        other5[(size_t) cellIndex (5, 5)] = on (0.5f);
        GenTarget all32 { {}, 0, 32 };
        for (int r = 0; r < kNumRows; ++r) all32.rows.push_back (r);
        int backbeats = 0, runs = 0, clashes = 0, kicks = 0, hatsOk = 0, fills = 0;
        bool untouched = true, deterministic = true, differ = false;
        CellGrid first;
        for (int style = -1; style < kNumDrumStyles; ++style)
            for (uint32_t seed = 1; seed <= 12; ++seed)
            {
                s = {}; s.drStyle = style; s.seed = seed; s.drWild = 0.0f; s.drGhost = 0.0f;
                const auto note = generate (GenKind::drum, s, g, other5, all32, tmpl, getDefaultQuantizeIndex(), roles.data());
                generate (GenKind::drum, s, g2, other5, all32, tmpl, getDefaultQuantizeIndex(), roles.data());
                deterministic = deterministic && g == g2 && note.empty();
                if (style == -1 && seed == 1) first = g;
                else if (style == -1) differ = differ || g != first;
                untouched = untouched && active (g, 5, 5) && rowHits (g, 4) == 0;
                ++runs;
                kicks += rowHits (g, 0, 0, 16) > 0 ? 1 : 0;
                backbeats += (active (g, 1, 4) || active (g, 1, 12)) ? 1 : 0;
                hatsOk += (rowHits (g, 2, 0, 16) == 0 || rowHits (g, 2, 0, 16) >= 2) ? 1 : 0;
                fills += rowHits (g, 3, 24, 8) + rowHits (g, 1, 28, 4) > 0 ? 1 : 0;
                if (style == 0)
                    for (int c = 0; c < 24; ++c) clashes += active (g, 0, c) && active (g, 1, c) ? 1 : 0;
            }
        std::printf ("    drums: %d runs, kick %d, backbeat %d, hats ok %d, fills %d, clashes %d\n", runs, kicks, backbeats, hatsOk, fills, clashes);
        check (deterministic && differ && untouched, "drums: same seed = same beat, Roll changes it, other rows untouched");
        check (kicks == runs && backbeats >= runs * 8 / 10 && hatsOk == runs && fills >= runs * 9 / 10 && clashes == 0,
               "drums: kick every bar, snare backbeat, regular hats, a fill at the end, no kick+snare clash (breaks)");

        if (std::getenv ("SRC_PRINT_DRUMS") != nullptr)   // eyeball a few beats per style
            for (int style = -1; style < kNumDrumStyles; ++style)
                for (uint32_t seed = 1; seed <= 2; ++seed)
                {
                    s = {}; s.drStyle = style; s.seed = seed;
                    generate (GenKind::drum, s, g, {}, all32, tmpl, getDefaultQuantizeIndex(), roles.data());
                    int timed = 0;
                    for (auto& v : g) timed += v.active && v.timing >= 0 ? 1 : 0;
                    std::printf ("  %s, seed %u (%d ratchets, ratchet %.2f)\n", drumStyleName (style), seed, timed, s.drRatchet);
                    for (int r = 0; r < 4; ++r)
                    {
                        std::printf ("    %-10s ", drumRoleName (roles[(size_t) r]));
                        for (int c = 0; c < 32; ++c)
                        {
                            const auto& v = at (g, r, c);
                            std::printf ("%s%c", c == 16 ? " " : "", ! v.active ? '.' : v.timing >= 0 ? 'r' : v.volume < 0.4f ? 'g' : v.volume > 0.95f ? 'X' : 'x');
                        }
                        std::printf ("\n");
                    }
                }

        roles.fill (DrumRole::none);
        const auto msg = generate (GenKind::drum, s, g, other5, all32, tmpl, getDefaultQuantizeIndex(), roles.data());
        check (! msg.empty() && g == other5, "drums: no drum rows = a message and no change");

        // Any rows, in order: works on sounds that aren't drums at all.
        s = {}; s.drAnyRows = true; s.seed = 3; s.drFill = false;
        GenTarget pads { { 10, 12, 14 }, 0, 32 };
        const auto msg2 = generate (GenKind::drum, s, g, other5, pads, tmpl, getDefaultQuantizeIndex(), roles.data());
        int backbeat2 = 0;
        for (uint32_t seed = 1; seed <= 20; ++seed)
        {
            s.seed = seed;
            generate (GenKind::drum, s, g2, other5, pads, tmpl, getDefaultQuantizeIndex(), roles.data());
            backbeat2 += (active (g2, 12, 4) || active (g2, 12, 12)) ? 1 : 0;
        }
        check (msg2.empty() && rowHits (g, 10) > 0 && rowHits (g, 12) > 0 && active (g, 5, 5) && rowHits (g, 11) == 0
                   && backbeat2 >= 16 && drumRoleForPosition (0) == DrumRole::kick && drumRoleForPosition (2) == DrumRole::closedHat,
               "drums on any rows: 1st row plays the kick part, 2nd the snare part (backbeat), rows between untouched");
    }

    std::printf (failures == 0 ? "ALL EDIT CHECKS PASSED\n" : "%d EDIT CHECK(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
