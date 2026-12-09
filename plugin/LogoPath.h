// The Recursive / Sourceweaver mark (after the owner's "recursive logo idea" drawing): a tall stem falling
// to the point of a downward triangle; a shorter stem on its left turns into the triangle's top bar, runs
// down to the point, back up the left side and ends in a bar across the stem. Monoline, one path.
#pragma once
#include <juce_graphics/juce_graphics.h>

namespace logo {

/** The mark's path, centred on c, `h` = half its height. */
inline juce::Path path (juce::Point<float> c, float h)
{
    auto P = [c, h] (float x, float y) { return juce::Point<float> (c.x + (x - 0.09f) * h, c.y + y * h); };
    juce::Path p;
    p.startNewSubPath (P (0.0f, -1.0f));      // the tall stem
    p.lineTo (P (0.0f, 0.97f));
    p.startNewSubPath (P (-0.19f, -0.63f));   // the short stem...
    p.lineTo (P (-0.19f, 0.13f));
    p.lineTo (P (0.55f, 0.13f));              // ...the top bar
    p.lineTo (P (0.0f, 0.97f));               // down to the point
    p.lineTo (P (-0.37f, 0.43f));             // back up the left side
    p.lineTo (P (0.14f, 0.43f));              // the bar across the stem
    return p;
}

} // namespace logo