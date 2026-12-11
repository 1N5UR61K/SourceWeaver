#include "source/Timing.h"
#include <cstring>
#include <utility>

namespace src
{
namespace
{
// Longest to shortest. Dotted = x1.5, triplet = x2/3.
const NoteLength kLengths[] = {
    { "1/1",    4.0 },
    { "1/2D",   3.0 },
    { "1/2",    2.0 },
    { "1/2T",   4.0 / 3.0 },
    { "1/4D",   1.5 },
    { "1/4",    1.0 },
    { "1/4T",   2.0 / 3.0 },
    { "1/8D",   0.75 },
    { "1/8",    0.5 },
    { "1/8T",   1.0 / 3.0 },
    { "1/16D",  0.375 },
    { "1/16",   0.25 },
    { "1/16T",  1.0 / 6.0 },
    { "1/32D",  0.1875 },
    { "1/32",   0.125 },
    { "1/32T",  1.0 / 12.0 },
    { "1/64",   0.0625 },
    { "1/64T",  1.0 / 24.0 },
    { "1/128",  0.03125 },
};
constexpr int kNum = (int) (sizeof (kLengths) / sizeof (kLengths[0]));
} // namespace

int getNumNoteLengths() { return kNum; }

const NoteLength& getNoteLength (int index)
{
    if (index < 0) index = 0;
    if (index >= kNum) index = kNum - 1;
    return kLengths[index];
}

int findNoteLength (const char* name)
{
    for (int i = 0; i < kNum; ++i)
        if (std::strcmp (kLengths[i].name, name) == 0)
            return i;
    return -1;
}

int getDefaultQuantizeIndex() { return findNoteLength ("1/16"); }

namespace
{
struct SpeedOrder
{
    int at[kNum] {}, pos[kNum] {};
    SpeedOrder()
    {
        for (int i = 0; i < kNum; ++i) at[i] = i;
        // Longest column first (slowest), stable for equal lengths.
        for (int i = 1; i < kNum; ++i)
            for (int j = i; j > 0 && kLengths[at[j]].beats > kLengths[at[j - 1]].beats; --j)
                std::swap (at[j], at[j - 1]);
        for (int i = 0; i < kNum; ++i) pos[at[i]] = i;
    }
};
const SpeedOrder& speedOrder() { static const SpeedOrder o; return o; }
} // namespace

int speedNoteIndexAt (int position)
{
    if (position < 0) position = 0;
    if (position >= kNum) position = kNum - 1;
    return speedOrder().at[position];
}

int speedPositionOf (int noteIndex)
{
    if (noteIndex < 0) noteIndex = 0;
    if (noteIndex >= kNum) noteIndex = kNum - 1;
    return speedOrder().pos[noteIndex];
}

double speedMultiplier (int noteIndex) { return 0.25 / getNoteLength (noteIndex).beats; }
} // namespace src
