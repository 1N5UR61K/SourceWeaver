#include "source/PatternTools.h"
#include "source/Timing.h"

#include <algorithm>
#include <cmath>

namespace src
{
namespace
{
constexpr float kTwoPi = 6.283185307179586f;

float clamp01 (float v) { return std::min (1.0f, std::max (0.0f, v)); }
float clampPan (float v) { return std::min (1.0f, std::max (-1.0f, v)); }
float clampPitch (float v) { return std::min (kMaxPitch, std::max (kMinPitch, v)); }
int   wrap (int v, int n) { v %= n; return v < 0 ? v + n : v; }
int   gCols = kDefaultSteps;
bool  inGrid (int r, int c) { return r >= 0 && r < kNumRows && c >= 0 && c < gCols; }

/** Moves every selected cell to mapPos(row, col). Cells moved outside the grid are dropped,
    cells that land on unselected cells replace them. The selection follows. */
template <typename MapPos>
void remap (CellGrid& g, Selection& sel, MapPos mapPos)
{
    const CellGrid before = g;
    Selection moved;
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
            if (sel.get (r, c)) g[(size_t) cellIndex (r, c)] = CellValue {};

    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
        {
            if (! sel.get (r, c)) continue;
            int nr = r, nc = c;
            mapPos (nr, nc);
            if (! inGrid (nr, nc)) continue;
            g[(size_t) cellIndex (nr, nc)] = before[(size_t) cellIndex (r, c)];
            moved.set (nr, nc);
        }
    sel = moved;
}

/** Fisher-Yates shuffle driven by the hash, so the same seed gives the same order. */
std::vector<int> shuffledOrder (int n, uint32_t seed, uint32_t salt)
{
    std::vector<int> order ((size_t) n);
    for (int i = 0; i < n; ++i) order[(size_t) i] = i;
    for (int i = n - 1; i > 0; --i)
    {
        const int j = (int) (hashBits (seed, (uint32_t) i, salt) % (uint32_t) (i + 1));
        std::swap (order[(size_t) i], order[(size_t) j]);
    }
    return order;
}
} // namespace

//==============================================================================
int  gridColumns()               { return gCols; }
void setGridColumns (int columns) { gCols = std::clamp (columns, 1, kNumSteps); }

//==============================================================================
uint32_t hashBits (uint32_t seed, uint32_t a, uint32_t b)
{
    // A small integer hash (splitmix / murmur finaliser style).
    uint32_t x = seed * 0x9E3779B9u ^ (a + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (b + 0x165667B1u) * 0xC2B2AE35u;
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

float hashUnit (uint32_t seed, uint32_t a, uint32_t b)   { return (float) (hashBits (seed, a, b) >> 8) / 16777216.0f; }
float hashSigned (uint32_t seed, uint32_t a, uint32_t b) { return hashUnit (seed, a, b) * 2.0f - 1.0f; }

//==============================================================================
CellGrid readGrid (const Pattern& p)
{
    CellGrid g;
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
            g[(size_t) cellIndex (r, c)] = p.get (r, c);
    return g;
}

void writeGrid (Pattern& p, const CellGrid& g)
{
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
        {
            const auto& v = g[(size_t) cellIndex (r, c)];
            const auto now = p.get (r, c);
            // Both words: the sub-step hits (and fine lengths) live in the second one.
            if (Pattern::pack (now) != Pattern::pack (v) || Pattern::packExtra (now) != Pattern::packExtra (v))
                p.set (r, c, v);
        }
}

//==============================================================================
Area Area::between (int r0, int c0, int r1, int c1)
{
    const int top = std::max (0, std::min (r0, r1)), bottom = std::min (kNumRows - 1, std::max (r0, r1));
    const int left = std::max (0, std::min (c0, c1)), right = std::min (gCols - 1, std::max (c0, c1));
    return { top, left, bottom - top + 1, right - left + 1 };
}

bool Selection::get (int row, int col) const
{
    return inGrid (row, col) && bits.test ((size_t) cellIndex (row, col));
}

void Selection::set (int row, int col, bool on)
{
    if (inGrid (row, col)) bits.set ((size_t) cellIndex (row, col), on);
}

void Selection::addArea (const Area& a)
{
    for (int r = a.row; r < a.row + a.rows; ++r)
        for (int c = a.col; c < a.col + a.cols; ++c)
            set (r, c);
}

Area Selection::bounds() const
{
    int top = kNumRows, bottom = -1, left = kNumSteps, right = -1;
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
            if (get (r, c))
            {
                top = std::min (top, r); bottom = std::max (bottom, r);
                left = std::min (left, c); right = std::max (right, c);
            }
    if (bottom < 0) return {};
    return { top, left, bottom - top + 1, right - left + 1 };
}

//==============================================================================
Clip copyCells (const CellGrid& g, const Selection& sel)
{
    Clip clip;
    const auto b = sel.bounds();
    if (b.isEmpty()) return clip;
    clip.rows = b.rows;
    clip.cols = b.cols;
    clip.cells.resize ((size_t) (b.rows * b.cols));
    clip.has.resize ((size_t) (b.rows * b.cols));
    for (int r = 0; r < b.rows; ++r)
        for (int c = 0; c < b.cols; ++c)
        {
            const size_t i = (size_t) (r * b.cols + c);
            clip.has[i] = sel.get (b.row + r, b.col + c) ? 1 : 0;
            if (clip.has[i]) clip.cells[i] = g[(size_t) cellIndex (b.row + r, b.col + c)];
        }
    return clip;
}

void eraseCells (CellGrid& g, const Selection& sel)
{
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
            if (sel.get (r, c)) g[(size_t) cellIndex (r, c)] = CellValue {};
}

void pasteClip (CellGrid& g, const Clip& clip, int row, int col, Selection* pasted)
{
    if (pasted != nullptr) pasted->clear();
    for (int r = 0; r < clip.rows; ++r)
        for (int c = 0; c < clip.cols; ++c)
        {
            const size_t i = (size_t) (r * clip.cols + c);
            if (! clip.has[i] || ! inGrid (row + r, col + c)) continue;
            g[(size_t) cellIndex (row + r, col + c)] = clip.cells[i];
            if (pasted != nullptr) pasted->set (row + r, col + c);
        }
}

int repeatRight (CellGrid& g, const Selection& sel, int times, Selection* result)
{
    const auto b = sel.bounds();
    if (result != nullptr) *result = sel;
    if (b.isEmpty()) return 0;
    const auto clip = copyCells (g, sel);
    int done = 0;
    for (int k = 1; k <= times; ++k)
    {
        const int col = b.col + k * b.cols;
        if (col >= gCols) break;
        Selection pasted;
        pasteClip (g, clip, b.row, col, &pasted);
        if (result != nullptr)
            for (int r = 0; r < kNumRows; ++r)
                for (int c = 0; c < kNumSteps; ++c)
                    if (pasted.get (r, c)) result->set (r, c);
        ++done;
    }
    return done;
}

//==============================================================================
void moveCells (CellGrid& g, Selection& sel, int dRow, int dCol)
{
    remap (g, sel, [dRow, dCol] (int& r, int& c) { r = wrap (r + dRow, kNumRows); c = wrap (c + dCol, gCols); });
}

void moveRow (CellGrid& g, int row, int dCol)
{
    if (row < 0 || row >= kNumRows) return;
    const CellGrid before = g;
    for (int c = 0; c < gCols; ++c)
        g[(size_t) cellIndex (row, wrap (c + dCol, gCols))] = before[(size_t) cellIndex (row, c)];
}

void moveColumn (CellGrid& g, int col, int dRow)
{
    if (col < 0 || col >= gCols) return;
    const CellGrid before = g;
    for (int r = 0; r < kNumRows; ++r)
        g[(size_t) cellIndex (wrap (r + dRow, kNumRows), col)] = before[(size_t) cellIndex (r, col)];
}

//==============================================================================
void applyFunction (CellGrid& g, Selection& sel, Function f, uint32_t seed, float amount)
{
    const auto b = sel.bounds();
    if (b.isEmpty()) return;

    switch (f)
    {
        case Function::mirror:
            remap (g, sel, [b] (int&, int& c) { c = b.col + (b.cols - 1 - (c - b.col)); });
            break;
        case Function::flip:
            remap (g, sel, [b] (int& r, int&) { r = b.row + (b.rows - 1 - (r - b.row)); });
            break;
        case Function::rotate:
            remap (g, sel, [b] (int& r, int& c)
            {
                const int nr = b.row + (c - b.col);
                const int nc = b.col + (b.rows - 1 - (r - b.row));
                r = nr; c = nc;
            });
            break;
        case Function::shuffleRows:
        {
            const auto order = shuffledOrder (b.rows, seed, 11);
            remap (g, sel, [b, &order] (int& r, int&) { r = b.row + order[(size_t) (r - b.row)]; });
            break;
        }
        case Function::shuffleColumns:
        {
            const auto order = shuffledOrder (b.cols, seed, 12);
            remap (g, sel, [b, &order] (int&, int& c) { c = b.col + order[(size_t) (c - b.col)]; });
            break;
        }
        case Function::randomSwitch:
        {
            // Each active step (with chance = amount) trades columns with another active step of the selection.
            // Both keep their own row (sound) and values, so the same columns still play (the rhythm stays)
            // but which sound plays when is shuffled.
            struct Step { int row, col; };
            std::vector<Step> steps;
            for (int r = 0; r < kNumRows; ++r)
                for (int c = 0; c < kNumSteps; ++c)
                    if (sel.get (r, c) && g[(size_t) cellIndex (r, c)].active) steps.push_back ({ r, c });
            if (steps.size() < 2) break;

            // Pick the steps that move (chance = amount), put them in a random order and pair them up:
            // each pair trades columns once (so a swap is never undone by a second one).
            std::vector<size_t> chosen;
            for (size_t k = 0; k < steps.size(); ++k)
                if (hashUnit (seed, (uint32_t) k, 13) < amount) chosen.push_back (k);
            const auto order = shuffledOrder ((int) chosen.size(), seed, 14);

            for (size_t p = 0; p + 1 < chosen.size(); p += 2)
            {
                auto& a = steps[chosen[(size_t) order[p]]];
                auto& b = steps[chosen[(size_t) order[p + 1]]];
                if (a.col == b.col) continue;

                // The two new spots must be in the selection and free (or be each other, on the same row).
                const bool sameRow = a.row == b.row;
                const bool aFree = sel.get (a.row, b.col) && (sameRow || ! g[(size_t) cellIndex (a.row, b.col)].active);
                const bool bFree = sel.get (b.row, a.col) && (sameRow || ! g[(size_t) cellIndex (b.row, a.col)].active);
                if (! aFree || ! bFree) continue;

                const CellValue va = g[(size_t) cellIndex (a.row, a.col)];
                const CellValue vb = g[(size_t) cellIndex (b.row, b.col)];
                g[(size_t) cellIndex (a.row, a.col)] = CellValue {};
                g[(size_t) cellIndex (b.row, b.col)] = CellValue {};
                g[(size_t) cellIndex (a.row, b.col)] = va;
                g[(size_t) cellIndex (b.row, a.col)] = vb;
                std::swap (a.col, b.col);
            }
            break;
        }
    }
}

//==============================================================================
float randomLengthFor (uint32_t randomBits)
{
    static const float lengths[] = { 0.25f, 0.5f, 0.75f, 1.25f, 1.5f, 2.0f, 3.0f, 4.0f };
    return lengths[randomBits % 8u];
}

int randomTimingFor (int quantizeIndex, bool repeat, bool stretch, uint32_t randomBits)
{
    const double stepBeats = getNoteLength (quantizeIndex).beats;
    int options[64];
    int n = 0;
    for (int i = 0; i < getNumNoteLengths() && n < 64; ++i)
    {
        const double ratio = getNoteLength (i).beats / stepBeats;
        const bool shorter = ratio < 0.999 && ratio >= 1.0 / 8.0;   // up to 8 repeats per step
        const bool longer  = ratio > 1.001 && ratio <= 8.0;         // up to 8x stretch
        if ((repeat && shorter) || (stretch && longer)) options[n++] = i;
    }
    return n == 0 ? -1 : options[randomBits % (uint32_t) n];
}

void mutateCells (CellGrid& g, const CellGrid& base, const Selection& sel, const MutateSettings& m, int quantizeIndex)
{
    g = base;
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kNumSteps; ++c)
        {
            const auto i = (uint32_t) cellIndex (r, c);
            auto& cell = g[i];
            if (! sel.get (r, c) || ! cell.active) continue;

            if (m.offset)
            {
                cell.volume      = clamp01 (cell.volume + m.volume);
                cell.pan         = clampPan (cell.pan + m.pan);
                cell.pitch       = clampPitch (cell.pitch + m.pitch);
                cell.probability = clamp01 (cell.probability + m.chance);
                if (m.length != 0.0f)
                    cell.length = std::clamp (std::round ((cell.length + m.length) * (float) kSubSteps) / (float) kSubSteps,
                                              kMinCellLength, kMaxCellLength);
                if (const int notches = (int) std::lround (m.timing); notches != 0)
                {
                    // Along the note-length list (longest first): a step on the grid starts from the Speed.
                    const int from = cell.timing >= 0 ? cell.timing : quantizeIndex;
                    const int to = std::clamp (from + notches, 0, getNumNoteLengths() - 1);
                    cell.timing = to == quantizeIndex ? -1 : to;
                }
                continue;
            }

            cell.volume = clamp01 (cell.volume + hashSigned (m.seed, i, 1) * m.volume);
            cell.pan    = clampPan (cell.pan + hashSigned (m.seed, i, 2) * m.pan);
            float dp = hashSigned (m.seed, i, 3) * m.pitch;
            if (m.wholeSemitones) dp = std::round (dp);
            cell.pitch = clampPitch (cell.pitch + dp);
            // Random chance only lowers it: some steps become less likely to play.
            cell.probability = clamp01 (cell.probability - hashUnit (m.seed, i, 4) * m.chance);
            if (m.length > 0.0f && hashUnit (m.seed, i, 7) < m.length)
                cell.length = randomLengthFor (hashBits (m.seed, i, 8));
            if (m.timing > 0.0f && hashUnit (m.seed, i, 5) < m.timing)
                cell.timing = randomTimingFor (quantizeIndex, true, true, hashBits (m.seed, i, 6));
        }
}

//==============================================================================
float curveValue (const CurveSettings& s, int stepInArea, int areaCols)
{
    const int k = s.flipX ? (areaCols - 1 - stepInArea) : stepInArea;
    const float period = std::max (1.0f, s.period);
    const float t = (float) k / period + s.xOffset;
    const float phase = t - std::floor (t);

    float v = 0.0f;
    switch (s.shape)
    {
        case CurveShape::sine:        v = 0.5f + 0.5f * std::sin (kTwoPi * phase); break;
        case CurveShape::exponential: v = (std::exp (4.0f * phase) - 1.0f) / (std::exp (4.0f) - 1.0f); break;
        case CurveShape::ramp:        v = phase; break;
        case CurveShape::triangle:    v = 1.0f - std::abs (2.0f * phase - 1.0f); break;
        case CurveShape::sampleHold:
        {
            // A new random height 4 times per cycle, held in between.
            const float hold = std::max (1.0f, std::round (period / 4.0f));
            const int seg = (int) std::floor (((float) k + s.xOffset * period) / hold);
            v = hashUnit (s.seed, (uint32_t) (seg + 100000), 21);
            break;
        }
        case CurveShape::noise:
        {
            const int idx = k + (int) std::lround (s.xOffset * period);
            v = hashUnit (s.seed, (uint32_t) (idx + 100000), 22);
            break;
        }
    }
    if (s.flipY) v = 1.0f - v;
    return clamp01 (0.5f + (v - 0.5f) * s.scale + s.yOffset * 0.5f);
}

void drawCurve (CellGrid& g, const CellGrid& base, const Area& area, const CurveSettings& s, const CellValue& cellTemplate)
{
    g = base;
    if (area.isEmpty()) return;
    for (int k = 0; k < area.cols; ++k)
    {
        const int col = area.col + k;
        for (int r = area.row; r < area.row + area.rows; ++r)
            g[(size_t) cellIndex (r, col)] = CellValue {};

        const float y = curveValue (s, k, area.cols);
        const int row = area.row + (int) std::lround ((1.0f - y) * (float) (area.rows - 1));
        auto cell = cellTemplate;
        cell.active = true;
        g[(size_t) cellIndex (row, col)] = cell;
    }
}

//==============================================================================
std::vector<std::pair<int, int>> lineCells (int r0, int c0, int r1, int c1)
{
    std::vector<std::pair<int, int>> out;
    const int dr = std::abs (r1 - r0), dc = std::abs (c1 - c0);
    const int sr = r0 < r1 ? 1 : -1, sc = c0 < c1 ? 1 : -1;
    int err = dc - dr, r = r0, c = c0;
    for (;;)
    {
        out.emplace_back (r, c);
        if (r == r1 && c == c1) break;
        const int e2 = 2 * err;
        if (e2 > -dr) { err -= dr; c += sc; }
        if (e2 < dc)  { err += dc; r += sr; }
    }
    return out;
}
} // namespace src

//==============================================================================
void src::keepOnePerColumn (CellGrid& g, const CellGrid& base, int col, int cols)
{
    const int c0 = std::clamp (col, 0, kNumSteps), c1 = std::clamp (col + cols, 0, kNumSteps);
    for (int c = c0; c < c1; ++c)
    {
        float best = -1.0f;
        std::vector<int> loudest;
        for (int r = 0; r < kNumRows; ++r)
        {
            const auto& v = g[(size_t) cellIndex (r, c)];
            if (! v.active || v == base[(size_t) cellIndex (r, c)]) continue;   // only new steps compete
            if (v.volume > best + 1.0e-6f) { best = v.volume; loudest.clear(); }
            if (v.volume > best - 1.0e-6f) loudest.push_back (r);
        }
        if (loudest.empty()) continue;
        const int keep = loudest[loudest.size() / 2];
        for (int r = 0; r < kNumRows; ++r)
            if (r != keep) g[(size_t) cellIndex (r, c)] = {};
    }
}
