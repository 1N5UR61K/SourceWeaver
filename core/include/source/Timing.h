#pragma once
// Note-length table shared by the main quantize and (from phase 2) per-cell timing.
// JUCE-free.

namespace src
{
struct NoteLength
{
    const char* name;   // e.g. "1/16", "1/8T", "1/4D"
    double beats;       // length in quarter-note beats (1/4 = 1.0)
};

int               getNumNoteLengths();
const NoteLength& getNoteLength (int index);   // index is clamped to the valid range
int               getDefaultQuantizeIndex();   // 1/16
int               findNoteLength (const char* name); // -1 if not found
} // namespace src
