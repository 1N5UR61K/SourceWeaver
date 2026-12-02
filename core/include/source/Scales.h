#pragma once
// Scales (12-tone), the same list as the owner's Recursive / Strata FX plugin.
// The order is saved in projects: only ever add new scales at the end.

#include <cstdlib>

namespace src
{
struct Scales
{
    struct Def { const char* name; int len; int deg[12]; };
    static constexpr int kCount = 38;
    static int count() { return kCount; }
    static const Def& get (int i) { return table()[(i >= 0 && i < kCount) ? i : 0]; }
    static const char* name (int i) { return get (i).name; }

    /** True if the note (any octave) belongs to the scale built on `root` (0 = C ... 11 = B). */
    static bool contains (int scale, int root, int note)
    {
        const Def& d = get (scale);
        const int pc = (((note - root) % 12) + 12) % 12;
        for (int k = 0; k < d.len; ++k)
            if (d.deg[k] == pc) return true;
        return false;
    }

    static const Def (&table())[kCount]
    {
        static const Def t[kCount] = {
            { "Major", 7, { 0, 2, 4, 5, 7, 9, 11 } },
            { "Minor", 7, { 0, 2, 3, 5, 7, 8, 10 } },
            { "Pentatonic Major", 5, { 0, 2, 4, 7, 9 } },
            { "Pentatonic Minor", 5, { 0, 3, 5, 7, 10 } },
            { "Dorian", 7, { 0, 2, 3, 5, 7, 9, 10 } },
            { "Phrygian", 7, { 0, 1, 3, 5, 7, 8, 10 } },
            { "Harmonic Minor", 7, { 0, 2, 3, 5, 7, 8, 11 } },
            { "Chromatic", 12, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } },
            { "Root + Fifth", 2, { 0, 7 } },
            { "Lydian", 7, { 0, 2, 4, 6, 7, 9, 11 } },
            { "Mixolydian", 7, { 0, 2, 4, 5, 7, 9, 10 } },
            { "Locrian", 7, { 0, 1, 3, 5, 6, 8, 10 } },
            { "Melodic Minor", 7, { 0, 2, 3, 5, 7, 9, 11 } },
            { "Blues", 6, { 0, 3, 5, 6, 7, 10 } },
            { "Whole Tone", 6, { 0, 2, 4, 6, 8, 10 } },
            { "Diminished", 8, { 0, 1, 3, 4, 6, 7, 9, 10 } },
            { "Augmented", 6, { 0, 3, 4, 7, 8, 11 } },
            { "Hungarian Minor", 7, { 0, 2, 3, 6, 7, 8, 11 } },
            { "Gypsy", 7, { 0, 2, 3, 6, 7, 8, 10 } },
            { "Romanian Minor", 7, { 0, 2, 3, 6, 7, 9, 10 } },
            { "Hijaz / Phrygian Dominant", 7, { 0, 1, 4, 5, 7, 8, 10 } },
            { "Double Harmonic / Bhairav", 7, { 0, 1, 4, 5, 7, 8, 11 } },
            { "Arabian", 7, { 0, 2, 4, 5, 6, 8, 10 } },
            { "Persian", 7, { 0, 1, 4, 5, 6, 8, 11 } },
            { "Neapolitan Minor", 7, { 0, 1, 3, 5, 7, 8, 11 } },
            { "Enigmatic", 7, { 0, 1, 4, 6, 8, 10, 11 } },
            { "Raga Todi", 7, { 0, 1, 3, 6, 7, 8, 11 } },
            { "Raga Purvi", 7, { 0, 1, 4, 6, 7, 8, 11 } },
            { "Raga Marwa", 6, { 0, 1, 4, 6, 9, 11 } },
            { "Raga Bhupali", 5, { 0, 2, 4, 7, 9 } },
            { "Hirajoshi", 5, { 0, 2, 3, 7, 8 } },
            { "In Sen", 5, { 0, 1, 5, 7, 10 } },
            { "Iwato", 5, { 0, 1, 5, 6, 10 } },
            { "Kumoi", 5, { 0, 2, 3, 7, 9 } },
            { "Pelog", 5, { 0, 1, 3, 7, 8 } },
            { "Egyptian", 5, { 0, 2, 5, 7, 10 } },
            { "Chinese", 5, { 0, 4, 6, 7, 11 } },
            { "Prometheus", 6, { 0, 2, 4, 6, 9, 10 } },
        };
        return t;
    }
};
} // namespace src
