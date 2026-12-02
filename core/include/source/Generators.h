#pragma once
// Pattern generators (Phase 5): drum patterns (statistics learned from the Pocket Operations book),
// Euclidean, Fibonacci / golden ratio, random walk, density, cellular automata, Markov ("learn from
// this") and polymeter. Pure functions on a plain copy of the grid, deterministic per seed, so the
// pop-up can recompute live from the grid as it was when it opened. JUCE-free, message thread only.

#include "PatternTools.h"

#include <array>
#include <string>
#include <vector>

namespace src
{
//==============================================================================
/** Drum roles. The order matches the learned statistics table. */
enum class DrumRole
{
    kick, snare, clap, closedHat, openHat, cymbal, rim, cowbell, shaker, lowTom, midTom, highTom, conga,
    numRoles,
    none = -1
};
constexpr int kNumDrumRoles = (int) DrumRole::numRoles;

const char* drumRoleName (DrumRole);          // "Kick", "Snare", ...
/** Guesses a role from a sample's file name ("BD_01", "Snare tight", "open hat"...), or none. */
DrumRole    guessDrumRole (const std::string& name);

/** The role a row plays when the drum generator uses any rows in order (kick, snare, closed hat, open hat,
    clap, rim, cymbal, shaker, cowbell, low/mid/high tom, conga, then round again). */
DrumRole    drumRoleForPosition (int position);

/** Style families learned from the book. -1 = any style (all of them together). */
constexpr int kNumDrumStyles = 8;
const char* drumStyleName (int style);        // "Basic / Breaks", "House / Techno", ...

//==============================================================================
enum class GenKind { drum, euclidean, fibonacci, randomWalk, density, automaton, markov, polymeter, scales };

/** Scales generator patterns. */
constexpr int kNumScalePatterns = 7;
const char* scalePatternName (int);   // "Melody (walk)", "Arpeggio up", ...

struct GenSettings
{
    uint32_t seed = 1;
    float humanize = 0.0f;          // 0..1: random volume changes on the new steps

    // Euclidean
    int eSteps = 16, eHits = 5, eRotate = 0;
    int eSpread = 0;                // hits added (or removed) per row: polyrhythms across rows
    int eAccents = 0;               // that many of the hits (spread evenly) are louder

    // Fibonacci / golden ratio
    int   fMode = 0;                // 0 = golden ratio (never quite repeats), 1 = Fibonacci gaps
    float fDensity = 0.4f;          // golden mode: share of steps that play
    int   fMaxGap = 8;              // gaps mode: 1, 1, 2, 3, 5, 8 ... up to this, then again

    // Random walk
    int   wJump = 2;                // largest move up/down per step, in rows
    float wRests = 0.1f;            // chance of a silent step
    float wStart = 0.5f;            // where it starts (0 = bottom row of the target, 1 = top)

    // Density
    float dDensity = 0.3f;
    int   dWeight = 0;              // 0 even, 1 downbeats, 2 offbeats, 3 syncopated
    float dChance = 0.0f;           // random Chance values on the new steps (0 = all 100%)

    // Cellular automaton
    int   aMode = 0;                // 0 = 1-D rule (each row grows from the one above), 1 = Game of Life
    int   aRule = 30;               // 0..255
    int   aStart = 0;               // 0 = one cell in the middle, 1 = random first row
    float aSeedDensity = 0.3f;      // random start / Life start
    int   aGenerations = 4;         // Life: how many generations to run

    // Markov ("learn from this")
    float mChange = 0.5f;           // 0 = keep the pattern, 1 = roll every step from what was learned

    // Polymeter
    int pLength = 5;                // loop length of the first row
    int pSpread = 1;                // added per row (5, 6, 7 ...)

    // Scales: only rows whose note is in the scale get steps
    int   scScale = 1;              // index into Scales (1 = Minor)
    int   scRoot = 0;               // 0 = C ... 11 = B
    int   scPattern = 0;            // see scalePatternName
    float scDensity = 0.75f;        // share of the steps that play
    int   scJump = 2;               // melody: largest move, in scale notes

    // Drum pattern
    int   drStyle = -1;             // -1 = any style
    bool  drAnyRows = false;        // false = only rows with a drum role; true = any target rows, in order
                                    // (1st = kick, 2nd = snare, 3rd = closed hat ...: see drumRoleForPosition)
    float drDensity = 0.5f;         // 0.5 = typical for the style
    float drWild = 0.25f;           // how far to depart from the typical
    float drVariation = 0.4f;       // how different the second bar (and later) is from the first
    bool  drFill = true;            // a fill at the end of the pattern
    float drGhost = 0.25f;          // quiet extra snare notes
    float drRatchet = 0.1f;         // quick repeats on hats (uses Repeat timing)
};

/** Where a generator writes: these rows (in this order, top to bottom on screen) and these columns. */
struct GenTarget
{
    std::vector<int> rows;
    int col = 0, cols = kDefaultSteps;
    /** The MIDI note of each row (kNumRows entries) for the Scales generator. Empty = 36 + row. */
    std::vector<int> rowNotes;
};

/** Scales generator: the target rows whose note is in the scale (lowest note first). */
std::vector<int> rowsInScale (const GenSettings&, const GenTarget&);

/** Writes the generated steps into `grid` (a copy of `base` with the target rows/columns replaced).
    `tmpl` is the look of a new step (volume, pan, pitch). `roles` (drum generator only, kNumRows
    entries) gives each row's drum role. Returns a short note for the user ("" if all went well). */
std::string generate (GenKind, const GenSettings&, CellGrid& grid, const CellGrid& base, const GenTarget&,
                      const CellValue& tmpl, int quantizeIndex, const DrumRole* roles = nullptr);

/** Single-row helpers (also used by the tests). */
std::vector<bool> euclidean (int steps, int hits, int rotate);
} // namespace src
