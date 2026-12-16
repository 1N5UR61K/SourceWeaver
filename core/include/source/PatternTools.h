#pragma once
// Editing tools for the 32 x 32 pattern (Phase 3): selection, clipboard, move, functions,
// mutate and curves. Pure functions on a plain copy of the grid, so they are easy to test and
// can be previewed live (recompute from a saved "base" copy on every slider move).
// JUCE-free. Message thread only (never called from the audio thread).

#include "Engine.h"

#include <array>
#include <bitset>
#include <utility>
#include <cstdint>
#include <vector>

namespace src
{
constexpr int kNumCells = kNumRows * kNumSteps;

/** How many columns the grid shows (32, or 64 when widened). Every tool works inside these columns:
    "the whole grid", wrapping, pasting... Columns past it are kept but left alone. Message thread only. */
int  gridColumns();
void setGridColumns (int columns);

inline bool operator== (const CellValue& a, const CellValue& b)
{
    return a.active == b.active && a.volume == b.volume && a.pan == b.pan && a.pitch == b.pitch
        && a.probability == b.probability && a.timing == b.timing && a.length == b.length && a.slice == b.slice && a.hits == b.hits;
}
inline bool operator!= (const CellValue& a, const CellValue& b) { return ! (a == b); }

/** A plain (non-atomic) copy of every cell. */
using CellGrid = std::array<CellValue, kNumCells>;

inline int cellIndex (int row, int col) { return row * kNumSteps + col; }

CellGrid readGrid (const Pattern&);
/** Writes only the cells that changed (keeps the audio thread's view stable). */
void     writeGrid (Pattern&, const CellGrid&);

//==============================================================================
struct Area
{
    int row = 0, col = 0, rows = 0, cols = 0;
    bool isEmpty() const { return rows <= 0 || cols <= 0; }
    bool contains (int r, int c) const { return r >= row && r < row + rows && c >= col && c < col + cols; }
    static Area whole() { return { 0, 0, kNumRows, gridColumns() }; }
    /** The rectangle between two corner cells (in any order), clipped to the grid. */
    static Area between (int r0, int c0, int r1, int c1);
};

/** Which cells are selected. An empty selection means "the whole grid" for the tools. */
class Selection
{
public:
    bool get (int row, int col) const;
    void set (int row, int col, bool on = true);
    void clear()                 { bits.reset(); }
    bool any() const             { return bits.any(); }
    int  count() const           { return (int) bits.count(); }
    void addArea (const Area&);
    void selectAll()             { addArea (Area::whole()); }
    /** The smallest rectangle around the selected cells (empty if nothing is selected). */
    Area bounds() const;
    /** The selection, or every cell when nothing is selected. */
    Selection orAll() const      { Selection s = *this; if (! s.any()) s.selectAll(); return s; }
    bool operator== (const Selection& o) const { return bits == o.bits; }

private:
    std::bitset<kNumCells> bits;
};

//==============================================================================
/** Copied cells. `has` says which positions of the rectangle were part of the selection. */
struct Clip
{
    int rows = 0, cols = 0;
    std::vector<CellValue> cells;
    std::vector<uint8_t>   has;
    bool isEmpty() const { return rows == 0 || cols == 0; }
};

Clip copyCells (const CellGrid&, const Selection&);
void eraseCells (CellGrid&, const Selection&);
/** Pastes with the clip's top-left at (row, col). Cells past the grid edge are dropped.
    `pasted` (optional) receives the cells that were written. */
void pasteClip (CellGrid&, const Clip&, int row, int col, Selection* pasted = nullptr);
/** Copies the selection `times` times to the right, each copy straight after the previous one
    (stops at the end of the grid). Returns how many copies fitted. */
int  repeatRight (CellGrid&, const Selection&, int times, Selection* result = nullptr);

/** Moves the selected cells (wrapping around the grid edges). The selection moves with them. */
void moveCells (CellGrid&, Selection&, int dRow, int dCol);
/** Rotates one row left/right (wrapping), or one column up/down (wrapping). */
void moveRow (CellGrid&, int row, int dCol);
void moveColumn (CellGrid&, int col, int dRow);

//==============================================================================
enum class Function
{
    mirror,          // reverse in time (left <-> right)
    flip,            // upside down (top <-> bottom)
    rotate,          // 90 degrees clockwise inside the selection's rectangle
    shuffleRows,
    shuffleColumns,
    randomSwitch     // active steps trade columns at random (each keeps its row): rhythm stays, sounds shuffle
};

/** Applies a function to the selected cells (the selection follows them). */
void applyFunction (CellGrid&, Selection&, Function, uint32_t seed, float amount = 0.0f);

//==============================================================================
struct MutateSettings
{
    bool  offset = false;   // false = random amounts, true = add the same fixed amount to every cell
    // Random mode: the largest change in each direction. Offset mode: the change itself (+/-).
    float volume = 0.0f;    // fraction of full volume (0..1, or -1..1 for offset)
    float pan    = 0.0f;    // fraction of full pan (0..1 / -1..1)
    float pitch  = 0.0f;    // semitones (0..24 / -24..24)
    float chance = 0.0f;    // fraction (0..1 / -1..1)
    float timing = 0.0f;    // random: chance (0..1) that a cell gets a random repeat/stretch;
                            // offset: notches every cell's timing moves (+ = faster repeats, - = longer stretch)
    float length = 0.0f;    // random: chance (0..1) that a cell gets a random length (1/4 to 4 cells);
                            // offset: cells added to (or taken from) every cell's length
    bool  wholeSemitones = true;
    uint32_t seed = 1;
};

/** Writes `base` mutated into `grid` for the selected active cells (other cells copied from base).
    The same seed always gives the same result, so moving a slider scales the change smoothly. */
void mutateCells (CellGrid& grid, const CellGrid& base, const Selection&, const MutateSettings&, int quantizeIndex);

/** A random step length (in cells, quarter steps from 1/4 to 4, never exactly 1). */
float randomLengthFor (uint32_t randomBits);

/** A random repeat (shorter than the grid) or stretch (longer), up to 8x either way, or -1 if none. */
int  randomTimingFor (int quantizeIndex, bool repeat, bool stretch, uint32_t randomBits);

//==============================================================================
enum class CurveShape { sine, exponential, ramp, triangle, sampleHold, noise };

struct CurveSettings
{
    CurveShape shape = CurveShape::sine;
    float period = 16.0f;    // steps per cycle (1..64)
    float scale = 1.0f;      // height, 0..1 of the area
    float xOffset = 0.0f;    // shifts the curve along time, in cycles (0..1)
    float yOffset = 0.0f;    // moves it up/down, -1..+1 of the area height
    bool  flipX = false, flipY = false;
    uint32_t seed = 1;       // Sample & Hold / Noise
};

/** The curve's height (0 = bottom, 1 = top) at a step of the area. */
float curveValue (const CurveSettings&, int stepInArea, int areaCols);

/** Draws one step per column inside `area` following the curve (the other steps in those columns
    of the area are removed: wave sequencing). New steps copy `cellTemplate`. */
void drawCurve (CellGrid& grid, const CellGrid& base, const Area& area, const CurveSettings&,
                const CellValue& cellTemplate);

/** Mono: one step per column. In every column from col to col + cols - 1 where `grid` has a step that is new
    (not in `base`), only one step is kept: the loudest new one (ties: the middle one of them); every other
    step of that column, old or new, is cleared. Columns with nothing new are left alone. */
void keepOnePerColumn (CellGrid& grid, const CellGrid& base, int col, int cols);

//==============================================================================
/** Cells along a straight line between two cells (Bresenham, no gaps). */
std::vector<std::pair<int, int>> lineCells (int r0, int c0, int r1, int c1);

/** Small deterministic random helpers (the same inputs always give the same number). */
uint32_t hashBits (uint32_t seed, uint32_t a, uint32_t b = 0);
float    hashSigned (uint32_t seed, uint32_t a, uint32_t b = 0);   // -1..1
float    hashUnit (uint32_t seed, uint32_t a, uint32_t b = 0);     // 0..1
} // namespace src
