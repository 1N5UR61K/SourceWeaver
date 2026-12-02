#include "source/Generators.h"
#include "source/Timing.h"
#include "source/Scales.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace src
{
namespace
{
//==============================================================================
// Learned drum statistics (numbers only, see DrumStats.inc).
struct DrumRoleStats
{
    int   n;              // patterns of the style that use this role
    float presence;       // share of the style's patterns that use it
    float mean, sd;       // hits per bar when it plays
    float pos[16];        // chance of a hit on each step when it plays
    float kinds[5];       // plays exactly quarters / offbeats / 8ths / 16ths, or something else
};
struct DrumFamilyStats
{
    int   patterns;
    float clash;          // share of snare hits that land on a kick
    DrumRoleStats roles[kNumDrumRoles + 1];   // + accents
};
#include "DrumStats.inc"

constexpr int kRollsTable = 8, kAllTable = 9, kAccent = kNumDrumRoles;

//==============================================================================
/** A small deterministic random stream (xorshift), seeded from the settings' seed. */
struct Rng
{
    explicit Rng (uint32_t seed, uint32_t salt) : s (hashBits (seed, salt, 0x5eedu) | 1u) {}
    uint32_t next()  { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float    unit()  { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
    int      below (int n) { return n <= 1 ? 0 : (int) (next() % (uint32_t) n); }
    float    gauss() { return (unit() + unit() + unit() - 1.5f) * 2.0f; }
    uint32_t s;
};

float frac (double x) { return (float) (x - std::floor (x)); }

CellValue makeCell (const CellValue& tmpl, float humanize, Rng& rng)
{
    CellValue v = tmpl;
    v.active = true;
    v.probability = 1.0f;
    v.timing = -1;
    if (humanize > 0.0f) v.volume = std::clamp (v.volume + (rng.unit() * 2.0f - 1.0f) * humanize * 0.35f, 0.05f, 1.0f);
    return v;
}

int halfStepTiming (int quantizeIndex)
{
    const double target = getNoteLength (quantizeIndex).beats * 0.5;
    int best = -1;
    double bestErr = 1.0e9;
    for (int i = 0; i < getNumNoteLengths(); ++i)
    {
        const double err = std::abs (getNoteLength (i).beats - target);
        if (err < bestErr) { bestErr = err; best = i; }
    }
    return bestErr < target * 0.05 ? best : -1;
}

void clearTarget (CellGrid& g, const GenTarget& t)
{
    for (int r : t.rows)
        for (int c = t.col; c < t.col + t.cols; ++c)
            g[(size_t) cellIndex (r, c)] = CellValue {};
}

//==============================================================================
// Row-wise generators
void genEuclidean (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    const int steps = std::clamp (s.eSteps, 1, kNumSteps);
    for (size_t k = 0; k < t.rows.size(); ++k)
    {
        const int hits = std::clamp (s.eHits + (int) k * s.eSpread, 0, steps);
        const auto pat = euclidean (steps, hits, s.eRotate);
        const auto acc = euclidean (std::max (1, hits), std::clamp (s.eAccents, 0, hits), 0);
        int hitNo = 0;
        for (int c = 0; c < t.cols; ++c)
        {
            if (! pat[(size_t) (c % steps)]) continue;
            auto v = makeCell (tmpl, s.humanize, rng);
            if (s.eAccents > 0)
            {
                const bool accented = acc[(size_t) (hitNo % std::max (1, hits))];
                v.volume = accented ? std::min (1.0f, tmpl.volume + 0.2f) : tmpl.volume * 0.7f;
            }
            ++hitNo;
            g[(size_t) cellIndex (t.rows[k], t.col + c)] = v;
        }
    }
}

void genFibonacci (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    constexpr double phi = 0.6180339887498949;
    if (s.fMode == 0)
    {
        for (size_t k = 0; k < t.rows.size(); ++k)
        {
            const double offset = (double) k * 0.7548776662 + (double) hashUnit (s.seed, (uint32_t) k, 77);
            for (int c = 0; c < t.cols; ++c)
                if (frac ((double) c * phi + offset) < s.fDensity)
                    g[(size_t) cellIndex (t.rows[k], t.col + c)] = makeCell (tmpl, s.humanize, rng);
        }
        return;
    }
    std::vector<int> gaps;
    for (int a = 1, b = 1; a <= std::max (1, s.fMaxGap); )
    {
        gaps.push_back (a);
        const int n = a + b; a = b; b = n;
    }
    for (size_t k = 0; k < t.rows.size(); ++k)
    {
        size_t gi = (k + (size_t) (s.seed % 7u)) % gaps.size();
        for (int c = (int) (hashBits (s.seed, (uint32_t) k, 3) % 2u); c < t.cols; c += gaps[gi], gi = (gi + 1) % gaps.size())
            g[(size_t) cellIndex (t.rows[k], t.col + c)] = makeCell (tmpl, s.humanize, rng);
    }
}

void genWalk (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    const int n = (int) t.rows.size();
    if (n == 0) return;
    int pos = (int) std::lround ((1.0f - std::clamp (s.wStart, 0.0f, 1.0f)) * (float) (n - 1));
    const int jump = std::clamp (s.wJump, 0, 16);
    for (int c = 0; c < t.cols; ++c)
    {
        if (rng.unit() >= s.wRests)
            g[(size_t) cellIndex (t.rows[(size_t) pos], t.col + c)] = makeCell (tmpl, s.humanize, rng);
        if (n > 1)
        {
            pos += rng.below (2 * jump + 1) - jump;
            for (int i = 0; i < 4 && (pos < 0 || pos > n - 1); ++i)   // bounce off the edges
                pos = pos < 0 ? -pos : 2 * (n - 1) - pos;
            pos = std::clamp (pos, 0, n - 1);
        }
    }
}

void genDensity (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    static const float weights[4][4] = { { 1.0f, 1.0f, 1.0f, 1.0f }, { 2.2f, 0.4f, 1.0f, 0.4f },
                                         { 0.4f, 0.8f, 2.2f, 0.6f }, { 0.3f, 1.6f, 0.5f, 1.6f } };
    const auto& w = weights[std::clamp (s.dWeight, 0, 3)];
    for (size_t k = 0; k < t.rows.size(); ++k)
        for (int c = 0; c < t.cols; ++c)
        {
            const float p = std::min (1.0f, s.dDensity * w[c % 4]);
            if (hashUnit (s.seed, (uint32_t) t.rows[k], (uint32_t) c) >= p) continue;
            auto v = makeCell (tmpl, s.humanize, rng);
            if (s.dChance > 0.0f)
                v.probability = std::max (0.05f, 1.0f - s.dChance * hashUnit (s.seed ^ 0xc4a9u, (uint32_t) t.rows[k], (uint32_t) c));
            g[(size_t) cellIndex (t.rows[k], t.col + c)] = v;
        }
}

void genAutomaton (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    const int w = t.cols, h = (int) t.rows.size();
    if (w <= 0 || h <= 0) return;
    std::vector<uint8_t> cur ((size_t) (w * h)), nxt;
    auto at = [&] (std::vector<uint8_t>& v, int r, int c) -> uint8_t& { return v[(size_t) (((r + h) % h) * w + (c + w) % w)]; };

    if (s.aMode == 0)
    {
        // 1-D rule: the first row is the start, each row below is the next generation.
        for (int c = 0; c < w; ++c)
            cur[(size_t) c] = s.aStart == 0 ? (uint8_t) (c == w / 2) : (uint8_t) (rng.unit() < s.aSeedDensity);
        const int rule = std::clamp (s.aRule, 0, 255);
        for (int r = 1; r < h; ++r)
            for (int c = 0; c < w; ++c)
            {
                const int l = at (cur, r - 1, c - 1), m = at (cur, r - 1, c), rr = at (cur, r - 1, c + 1);
                at (cur, r, c) = (uint8_t) ((rule >> (l * 4 + m * 2 + rr)) & 1);
            }
    }
    else
    {
        // Game of Life on the target area (edges wrap around).
        for (auto& v : cur) v = (uint8_t) (rng.unit() < s.aSeedDensity);
        for (int gen = 0; gen < std::clamp (s.aGenerations, 0, 64); ++gen)
        {
            nxt = cur;
            for (int r = 0; r < h; ++r)
                for (int c = 0; c < w; ++c)
                {
                    int n = 0;
                    for (int dr = -1; dr <= 1; ++dr)
                        for (int dc = -1; dc <= 1; ++dc)
                            if (dr != 0 || dc != 0) n += at (cur, r + dr, c + dc);
                    const bool alive = at (cur, r, c) != 0;
                    at (nxt, r, c) = (uint8_t) (alive ? (n == 2 || n == 3) : n == 3);
                }
            cur.swap (nxt);
        }
    }
    for (int r = 0; r < h; ++r)
        for (int c = 0; c < w; ++c)
            if (cur[(size_t) (r * w + c)])
                g[(size_t) cellIndex (t.rows[(size_t) r], t.col + c)] = makeCell (tmpl, s.humanize, rng);
}

void genMarkov (const GenSettings& s, CellGrid& g, const CellGrid& base, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    // Learns, from the steps as they are, how likely a hit is after each combination of the two
    // previous steps, and on each position inside the beat. Pooled over all target rows as a fallback.
    struct Model { float hit[4] {}, all[4] {}, phHit[4] {}, phAll[4] {}; };
    auto learn = [&] (Model& m, int row)
    {
        for (int c = 0; c < t.cols; ++c)
        {
            auto on = [&] (int cc) { return base[(size_t) cellIndex (row, t.col + ((cc % t.cols) + t.cols) % t.cols)].active ? 1 : 0; };
            const int state = on (c - 2) * 2 + on (c - 1);
            m.all[state] += 1.0f;  m.hit[state] += (float) on (c);
            m.phAll[c % 4] += 1.0f; m.phHit[c % 4] += (float) on (c);
        }
    };
    Model pooled;
    for (int r : t.rows) learn (pooled, r);

    for (int row : t.rows)
    {
        Model m;
        learn (m, row);
        std::vector<int> hitsHere;
        for (int c = 0; c < t.cols; ++c)
            if (base[(size_t) cellIndex (row, t.col + c)].active) hitsHere.push_back (c);
        const Model& use = hitsHere.empty() ? pooled : m;

        int prev2 = base[(size_t) cellIndex (row, t.col + (t.cols - 2 + t.cols) % t.cols)].active ? 1 : 0;
        int prev1 = base[(size_t) cellIndex (row, t.col + t.cols - 1)].active ? 1 : 0;
        for (int c = 0; c < t.cols; ++c)
        {
            const auto& orig = base[(size_t) cellIndex (row, t.col + c)];
            CellValue v;
            if (rng.unit() >= s.mChange) v = orig;
            else
            {
                const int state = prev2 * 2 + prev1;
                const float pm = (use.hit[state] + 0.25f) / (use.all[state] + 1.0f);
                const float pp = (use.phHit[c % 4] + 0.25f) / (use.phAll[c % 4] + 1.0f);
                if (rng.unit() < 0.5f * (pm + pp))
                {
                    if (orig.active) v = orig;
                    else if (! hitsHere.empty())
                        v = base[(size_t) cellIndex (row, t.col + hitsHere[(size_t) rng.below ((int) hitsHere.size())])];
                    else v = makeCell (tmpl, s.humanize, rng);
                    v.active = true;
                }
            }
            g[(size_t) cellIndex (row, t.col + c)] = v;
            prev2 = prev1;
            prev1 = v.active ? 1 : 0;
        }
    }
}

void genPolymeter (const GenSettings& s, CellGrid& g, const CellGrid& base, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    for (size_t k = 0; k < t.rows.size(); ++k)
    {
        const int row = t.rows[k];
        const int len = std::clamp (s.pLength + (int) k * s.pSpread, 1, kNumSteps);
        std::vector<CellValue> loop ((size_t) len);
        bool any = false;
        for (int c = 0; c < len && t.col + c < kNumSteps; ++c)
        {
            loop[(size_t) c] = base[(size_t) cellIndex (row, t.col + c)];
            any = any || loop[(size_t) c].active;
        }
        if (! any)   // nothing to loop yet: start from an evenly spread rhythm
        {
            const auto e = euclidean (len, std::max (1, (int) std::lround (len * 0.4)), 0);
            for (int c = 0; c < len; ++c)
                if (e[(size_t) c]) loop[(size_t) c] = makeCell (tmpl, s.humanize, rng);
        }
        for (int c = 0; c < t.cols; ++c)
            g[(size_t) cellIndex (row, t.col + c)] = loop[(size_t) (c % len)];
    }
}

//==============================================================================
// Scales: steps only on the rows whose note is in the scale, lowest note = index 0.
std::string genScales (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, Rng& rng)
{
    const auto rows = rowsInScale (s, t);
    const int n = (int) rows.size();
    if (n == 0) return "No row plays a note of this scale. Try another root or scale, or set the rows' notes.";

    auto put = [&] (int index, int c) { g[(size_t) cellIndex (rows[(size_t) index], t.col + c)] = makeCell (tmpl, s.humanize, rng); };
    auto plays = [&] (int c) { return hashUnit (s.seed ^ 0x5ca1u, 7u, (uint32_t) c) < s.scDensity; };
    const int jump = std::clamp (s.scJump, 1, 12);

    switch (std::clamp (s.scPattern, 0, kNumScalePatterns - 1))
    {
        case 0:   // melody: wanders up and down the scale
        {
            int pos = rng.below (n);
            for (int c = 0; c < t.cols; ++c)
            {
                if (plays (c)) put (pos, c);
                if (n > 1)
                {
                    pos += rng.below (2 * jump + 1) - jump;
                    for (int i = 0; i < 4 && (pos < 0 || pos > n - 1); ++i) pos = pos < 0 ? -pos : 2 * (n - 1) - pos;
                    pos = std::clamp (pos, 0, n - 1);
                }
            }
            break;
        }
        case 1:   // arpeggio up
        case 2:   // arpeggio down
        case 3:   // up and down
        {
            // Climbs in steps of `jump` scale notes over a span of a few octaves' worth of rows.
            const int span = std::max (1, std::min (n, 1 + jump * 3));
            const int start = rng.below (std::max (1, n - span + 1));
            int k = 0;
            for (int c = 0; c < t.cols; ++c)
            {
                if (! plays (c)) continue;
                int idx;
                if (s.scPattern == 3)
                {
                    const int period = std::max (1, 2 * (span - 1));
                    const int p = (k * jump) % period;
                    idx = span <= 1 ? 0 : (p < span ? p : period - p);
                }
                else
                {
                    idx = (k * jump) % span;
                    if (s.scPattern == 2) idx = span - 1 - idx;
                }
                put (std::clamp (start + idx, 0, n - 1), c);
                ++k;
            }
            break;
        }
        case 4:   // random notes from the scale
            for (int c = 0; c < t.cols; ++c)
                if (plays (c)) put (rng.below (n), c);
            break;
        case 5:   // chords: root + third + fifth of the scale, the root moving by the jump
        {
            int root = rng.below (std::max (1, n - 4));
            for (int c = 0; c < t.cols; ++c)
            {
                if (! plays (c)) continue;
                for (int k = 0; k < 3; ++k)
                    if (root + 2 * k < n) put (root + 2 * k, c);
                if (c % 4 == 3)   // a new chord each beat
                {
                    root += rng.below (2 * jump + 1) - jump;
                    root = std::clamp (root, 0, std::max (0, n - 5));
                }
            }
            break;
        }
        default:  // fill: every scale row on its own, like the Density generator
            for (int k = 0; k < n; ++k)
                for (int c = 0; c < t.cols; ++c)
                    if (hashUnit (s.seed, (uint32_t) rows[(size_t) k], (uint32_t) c) < s.scDensity * 0.5f) put (k, c);
            break;
    }
    return {};
}

//==============================================================================
// Drum patterns
const DrumRoleStats* statsFor (int table, int role)
{
    if (kDrumStats[table].roles[role].n >= 3) return &kDrumStats[table].roles[role];
    const bool tom = role == (int) DrumRole::lowTom || role == (int) DrumRole::midTom || role == (int) DrumRole::highTom;
    if (tom) return nullptr;   // toms only play the grooves of styles that use them (and fills)
    if (kDrumStats[kAllTable].roles[role].n >= 3) return &kDrumStats[kAllTable].roles[role];
    return nullptr;
}

const DrumRoleStats* statsWithFallback (int table, int role)
{
    if (auto* st = statsFor (table, role)) return st;
    using R = DrumRole;
    static const std::vector<std::vector<R>> alternatives = {
        {}, {}, { R::snare }, { R::cymbal, R::openHat }, { R::closedHat }, { R::closedHat },
        { R::snare }, { R::rim, R::closedHat }, { R::closedHat }, {}, {}, {}, { R::rim },
    };
    for (auto alt : alternatives[(size_t) role])
        if (auto* st = statsFor (table, (int) alt)) return st;
    return nullptr;
}

bool isHatLike (int role)
{
    using R = DrumRole;
    return role == (int) R::closedHat || role == (int) R::openHat || role == (int) R::cymbal
        || role == (int) R::shaker || role == (int) R::cowbell;
}

using Bar = std::array<bool, 16>;

Bar rollBar (const DrumRoleStats& st, int role, float density, float wild, bool secondary, Rng& rng)
{
    Bar bar {};
    const float scale = std::pow (2.0f, (density - 0.5f) * 2.0f) * (secondary ? 0.5f : 1.0f);

    if (isHatLike (role) && ! secondary)
    {
        // Hats keep a regular grid as often as they do in the style.
        static const int grids[4][2] = { { 0, 4 }, { 2, 4 }, { 0, 2 }, { 0, 1 } };   // start, every
        float u = rng.unit(), acc = 0.0f;
        for (int k = 0; k < 4; ++k)
        {
            acc += st.kinds[k] * (1.0f - 0.6f * wild);
            if (u < acc)
            {
                int kind = k;
                if (density > 0.8f && kind == 2) kind = 3;        // busier: 8ths become 16ths
                if (density < 0.2f && kind == 3) kind = 2;
                for (int i = grids[kind][0]; i < 16; i += grids[kind][1]) bar[(size_t) i] = true;
                return bar;
            }
        }
    }

    int k = (int) std::lround (st.mean * scale + st.sd * (0.5f + wild) * rng.gauss());
    k = std::clamp (k, 0, 16);
    if (k == 0 && st.mean >= 1.0f && density > 0.15f) k = 1;

    int count = 0;
    if (! secondary)   // anchors (e.g. the backbeat): the steps the style almost always plays
        for (int i = 0; i < 16; ++i)
            if (st.pos[i] >= 0.8f && rng.unit() >= wild * 0.35f) { bar[(size_t) i] = true; ++count; }

    if (isHatLike (role))
    {
        // Hats with their own figure: the K most typical steps (with a little noise), so they stay
        // regular instead of scattering. On-beat 8ths get a small head start.
        float score[16];
        for (int i = 0; i < 16; ++i)
            score[i] = bar[(size_t) i] ? 99.0f : st.pos[i] + (i % 2 == 0 ? 0.2f : 0.0f) + (rng.unit() - 0.5f) * (0.1f + 0.5f * wild);
        while (count < k)
        {
            int best = -1;
            for (int i = 0; i < 16; ++i) if (! bar[(size_t) i] && (best < 0 || score[i] > score[best])) best = i;
            if (best < 0) break;
            bar[(size_t) best] = true;
            ++count;
        }
        return bar;
    }

    const float eps = 0.01f + 0.15f * wild, sharp = 2.0f - 1.5f * wild;
    while (count < k)
    {
        float total = 0.0f, w[16];
        for (int i = 0; i < 16; ++i) total += (w[i] = bar[(size_t) i] ? 0.0f : std::pow (st.pos[i] + eps, sharp));
        if (total <= 0.0f) break;
        float u = rng.unit() * total;
        int pick = 15;
        for (int i = 0; i < 16; ++i) { u -= w[i]; if (u <= 0.0f && w[i] > 0.0f) { pick = i; break; } }
        bar[(size_t) pick] = true;
        ++count;
    }
    return bar;
}

struct RoleLook { float volume, pan; };
RoleLook lookFor (int role)
{
    static const RoleLook looks[kNumDrumRoles] = {
        { 0.92f, 0.0f }, { 0.85f, 0.0f }, { 0.8f, 0.05f }, { 0.55f, 0.15f }, { 0.6f, 0.2f }, { 0.55f, -0.2f },
        { 0.7f, 0.1f }, { 0.6f, -0.25f }, { 0.5f, 0.3f }, { 0.8f, -0.35f }, { 0.8f, 0.0f }, { 0.8f, 0.35f }, { 0.7f, -0.15f },
    };
    return looks[std::clamp (role, 0, kNumDrumRoles - 1)];
}

std::string genDrums (const GenSettings& s, CellGrid& g, const GenTarget& t, const CellValue& tmpl, int quantizeIndex,
                      const DrumRole* roles)
{
    if (roles == nullptr) return "No drum sounds.";
    struct Lane { int row, role; bool secondary; };
    std::vector<Lane> lanes;
    std::array<bool, kNumDrumRoles> seen {};
    for (int r : t.rows)
    {
        const int role = (int) roles[r];
        if (role < 0 || role >= kNumDrumRoles) continue;
        lanes.push_back ({ r, role, seen[(size_t) role] });
        seen[(size_t) role] = true;
    }
    if (lanes.empty())
        return "No drum sounds found. Name the rows kick, snare, hat... or right-click a row name to give it a drum role.";

    const int table = s.drStyle >= 0 && s.drStyle < kNumDrumStyles ? s.drStyle : kAllTable;
    const auto& fam = kDrumStats[table];
    const float wild = std::clamp (s.drWild, 0.0f, 1.0f), density = std::clamp (s.drDensity, 0.0f, 1.0f);
    const int bars = (t.cols + 15) / 16;
    const int half = halfStepTiming (quantizeIndex);
    const bool haveSnare = seen[(size_t) DrumRole::snare], haveClap = seen[(size_t) DrumRole::clap];

    const uint32_t styleSalt = (uint32_t) (table + 1) * 7919u;
    Rng rng (s.seed, 101 + styleSalt);
    const auto* accStats = fam.roles[kAccent].n >= 3 ? &fam.roles[kAccent] : &kDrumStats[kAllTable].roles[kAccent];
    std::vector<Bar> accents;
    for (int b = 0; b < bars; ++b)
        accents.push_back (b == 0 || rng.unit() < s.drVariation ? rollBar (*accStats, kAccent, 0.5f, wild, false, rng) : accents[0]);

    // 1. Grooves: bar 1 = A; later bars repeat A, vary it (A') or roll a new one (B).
    std::vector<std::vector<Bar>> lanesBars (lanes.size());
    std::vector<int> barKind ((size_t) bars, 0);   // 0 = A, 1 = A', 2 = B
    for (int b = 1; b < bars; ++b)
    {
        const float u = rng.unit();
        barKind[(size_t) b] = u < s.drVariation * 0.35f ? 2 : u < s.drVariation ? 1 : 0;
    }
    for (size_t li = 0; li < lanes.size(); ++li)
    {
        const auto& lane = lanes[li];
        Rng lr (s.seed, 1000 + (uint32_t) lane.row + styleSalt);
        const auto* st = statsWithFallback (table, lane.role);
        float floorChance = 0.35f;
        switch ((DrumRole) lane.role)
        {
            case DrumRole::kick:      floorChance = 1.0f; break;
            case DrumRole::snare:     floorChance = haveClap ? 0.8f : 1.0f; break;
            case DrumRole::clap:      floorChance = haveSnare ? 0.5f : 1.0f; break;
            case DrumRole::closedHat: floorChance = 0.8f; break;
            case DrumRole::openHat:   floorChance = 0.5f; break;
            case DrumRole::cymbal:    floorChance = 0.4f; break;
            default: break;
        }
        const float presence = fam.roles[lane.role].presence;
        const bool plays = st != nullptr && lr.unit() < std::max (presence, std::min (1.0f, floorChance + wild * 0.2f));
        auto& out = lanesBars[li];
        out.assign ((size_t) bars, Bar {});
        if (! plays) continue;

        out[0] = rollBar (*st, lane.role, density, wild, lane.secondary, lr);
        for (int b = 1; b < bars; ++b)
        {
            if (barKind[(size_t) b] == 2) { out[(size_t) b] = rollBar (*st, lane.role, density, wild, lane.secondary, lr); continue; }
            out[(size_t) b] = out[0];
            if (barKind[(size_t) b] == 1)
                for (int i = 8; i < 16; ++i)
                    if (lr.unit() < 0.3f)
                        out[(size_t) b][(size_t) i] = lr.unit() < st->pos[i] * (0.5f + density);
        }
    }

    // 2. Kick and snare rarely land together (unless the style does it): the snare wins.
    for (size_t a = 0; a < lanes.size(); ++a)
        for (size_t b = 0; b < lanes.size(); ++b)
            if (lanes[a].role == (int) DrumRole::kick && lanes[b].role == (int) DrumRole::snare)
                for (int bar = 0; bar < bars; ++bar)
                    for (int i = 0; i < 16; ++i)
                        if (lanesBars[a][(size_t) bar][(size_t) i] && lanesBars[b][(size_t) bar][(size_t) i]
                            && rng.unit() > fam.clash * 1.5f + wild * 0.3f)
                            lanesBars[a][(size_t) bar][(size_t) i] = false;

    // 3. A fill at the end, learned from the book's drum rolls.
    int fillFrom = 1 << 30;
    if (s.drFill && t.cols >= 8)
    {
        const int fillLen = rng.unit() < 0.3f + 0.3f * wild ? 8 : 4;
        fillFrom = t.cols - fillLen;
        const auto& rolls = kDrumStats[kRollsTable];
        bool anyFill = false;
        std::vector<size_t> fillLanes;
        for (size_t li = 0; li < lanes.size(); ++li)
        {
            const int role = lanes[li].role;
            const bool fillRole = role == (int) DrumRole::snare || role == (int) DrumRole::kick || role == (int) DrumRole::lowTom
                               || role == (int) DrumRole::midTom || role == (int) DrumRole::highTom;
            if (! fillRole || lanes[li].secondary) continue;
            fillLanes.push_back (li);
        }
        const bool haveToms = seen[(size_t) DrumRole::lowTom] || seen[(size_t) DrumRole::midTom] || seen[(size_t) DrumRole::highTom];
        for (int pass = 0; pass < 3 && ! anyFill; ++pass)
            for (auto li : fillLanes)
            {
                const int role = lanes[li].role;
                const auto& st = rolls.roles[role];
                for (int c = fillFrom; c < t.cols; ++c)
                {
                    const int bar = c / 16, i = c % 16;
                    float p = st.pos[16 - (t.cols - c)];   // the end of a learned 16-step roll
                    if (role == (int) DrumRole::snare && ! haveToms) p = std::min (1.0f, p * 1.6f + 0.15f);
                    const bool hit = rng.unit() < std::min (1.0f, p * (0.7f + 0.6f * density) + 0.1f * (float) pass);
                    lanesBars[li][(size_t) bar][(size_t) i] = hit;
                    anyFill = anyFill || hit;
                }
            }
    }

    // 4. Write the steps (role volume and pan, accents, ghost notes, ratchets).
    for (size_t li = 0; li < lanes.size(); ++li)
    {
        const auto& lane = lanes[li];
        const auto look = lookFor (lane.role);
        Rng vr (s.seed, 5000 + (uint32_t) lane.row + styleSalt);
        const auto* st = statsWithFallback (table, lane.role);
        bool used = false;
        for (int b = 0; b < bars; ++b) for (bool h : lanesBars[li][(size_t) b]) used = used || h;

        for (int c = 0; c < t.cols; ++c)
        {
            const int bar = c / 16, i = c % 16;
            const bool hit = lanesBars[li][(size_t) bar][(size_t) i];
            CellValue v;
            if (hit)
            {
                v = makeCell (tmpl, s.humanize, vr);
                v.volume = std::clamp (look.volume * (tmpl.volume / 0.8f) + (v.volume - tmpl.volume), 0.05f, 1.0f);
                if (accents[(size_t) bar][(size_t) i]) v.volume = std::min (1.0f, v.volume + 0.15f);
                else if (lane.secondary) v.volume *= 0.85f;
                v.pan = std::clamp (tmpl.pan + look.pan, -1.0f, 1.0f);
                const bool ratchetable = isHatLike (lane.role) || (c >= fillFrom && lane.role == (int) DrumRole::snare);
                if (half >= 0 && ratchetable && vr.unit() < s.drRatchet * (c >= fillFrom ? 0.6f : 0.3f)) v.timing = half;
            }
            else if (used && lane.role == (int) DrumRole::snare && ! lane.secondary && c < fillFrom && st != nullptr
                     && (i % 2) == 1 && vr.unit() < s.drGhost * 0.35f * (st->pos[i] * 2.0f + 0.25f))
            {
                v = makeCell (tmpl, 0.0f, vr);
                v.volume = 0.2f + 0.12f * vr.unit();
                v.pan = tmpl.pan;
            }
            if (v.active && c < t.cols) g[(size_t) cellIndex (lane.row, t.col + c)] = v;
        }
    }
    return {};
}
} // namespace

//==============================================================================
const char* drumRoleName (DrumRole r)
{
    static const char* names[kNumDrumRoles] = { "Kick", "Snare", "Clap", "Closed hat", "Open hat", "Cymbal / ride",
                                                "Rim", "Cowbell", "Shaker", "Low tom", "Mid tom", "High tom", "Conga / perc" };
    const int i = (int) r;
    return i >= 0 && i < kNumDrumRoles ? names[i] : "None";
}

DrumRole drumRoleForPosition (int position)
{
    using R = DrumRole;
    static const R order[] = { R::kick, R::snare, R::closedHat, R::openHat, R::clap, R::rim, R::cymbal, R::shaker,
                               R::cowbell, R::lowTom, R::midTom, R::highTom, R::conga };
    constexpr int n = (int) (sizeof (order) / sizeof (order[0]));
    return position < 0 ? R::none : order[position % n];
}

const char* drumStyleName (int style)
{
    static const char* names[kNumDrumStyles] = { "Basic / Breaks", "House / Techno", "Hip-Hop", "Funk / Soul / Pop",
                                                 "Electro / Miami", "Afro-Cuban", "Drum & Bass", "Dub / Reggaeton" };
    return style >= 0 && style < kNumDrumStyles ? names[style] : "Any style";
}

DrumRole guessDrumRole (const std::string& name)
{
    // Split the name into lower-case words (letters only), e.g. "BD_909 Hard" -> bd, hard.
    std::vector<std::string> words;
    std::string w, all;
    for (char ch : name + " ")
    {
        const auto c = (unsigned char) ch;
        if (std::isalpha (c)) { w += (char) std::tolower (c); all += (char) std::tolower (c); }
        else
        {
            if (! w.empty()) words.push_back (w);
            w.clear();
            all += ' ';
        }
    }
    auto word = [&] (std::initializer_list<const char*> list)
    {
        for (const auto& x : words) for (auto* l : list) if (x == l) return true;
        return false;
    };
    auto contains = [&] (std::initializer_list<const char*> list)
    {
        for (auto* l : list) if (all.find (l) != std::string::npos) return true;
        return false;
    };
    using R = DrumRole;
    const bool hat = contains ({ "hat", "hihat" }) || word ({ "hh", "chh", "ohh", "ch", "oh", "hho", "hhc" });
    if (hat)
    {
        if (contains ({ "open" }) || word ({ "oh", "ohh", "hho", "op" })) return R::openHat;
        return R::closedHat;
    }
    if (contains ({ "kick", "bassdrum", "bass drum" }) || word ({ "bd", "kik", "kck", "kd" })) return R::kick;
    if (contains ({ "snare" }) || word ({ "sd", "snr", "sn" })) return R::snare;
    if (contains ({ "clap" }) || word ({ "cp", "clp", "hc" })) return R::clap;
    if (contains ({ "rim", "sidestick", "side stick", "stick" }) || word ({ "rs" })) return R::rim;
    if (contains ({ "ride", "crash", "cymbal", "splash", "china" }) || word ({ "cy", "cym", "rd", "cr" })) return R::cymbal;
    if (contains ({ "cowbell", "bell" }) || word ({ "cb" })) return R::cowbell;
    if (contains ({ "shaker", "shake", "maraca", "tamb", "cabasa" }) || word ({ "sh", "shk" })) return R::shaker;
    if (contains ({ "tom" }) || word ({ "lt", "mt", "ht" }))
    {
        if (contains ({ "low", "floor" }) || word ({ "lt", "lo" })) return R::lowTom;
        if (contains ({ "high" }) || word ({ "ht", "hi" })) return R::highTom;
        return R::midTom;
    }
    if (contains ({ "conga", "bongo", "perc", "timbale", "tabla", "djembe" }) || word ({ "lc", "mc" })) return R::conga;
    return R::none;
}

std::vector<bool> euclidean (int steps, int hits, int rotate)
{
    steps = std::max (1, steps);
    hits = std::clamp (hits, 0, steps);
    std::vector<bool> base ((size_t) steps), out ((size_t) steps);
    for (int i = 0; i < steps; ++i) base[(size_t) i] = (i * hits) % steps < hits;
    const int rot = ((rotate % steps) + steps) % steps;
    for (int i = 0; i < steps; ++i) out[(size_t) ((i + rot) % steps)] = base[(size_t) i];
    return out;
}

std::string generate (GenKind kind, const GenSettings& s, CellGrid& grid, const CellGrid& base, const GenTarget& target,
                      const CellValue& tmpl, int quantizeIndex, const DrumRole* roles)
{
    grid = base;
    GenTarget t = target;
    t.col = std::clamp (t.col, 0, gridColumns() - 1);
    t.cols = std::clamp (t.cols, 0, gridColumns() - t.col);
    t.rows.erase (std::remove_if (t.rows.begin(), t.rows.end(), [] (int r) { return r < 0 || r >= kNumRows; }), t.rows.end());
    if (t.rows.empty() || t.cols <= 0) return "Nothing to write into.";

    Rng rng (s.seed, (uint32_t) kind + 1);
    if (kind != GenKind::drum) clearTarget (grid, t);
    switch (kind)
    {
        case GenKind::drum:
        {
            // Any rows: the target rows take the drum parts in order, whatever their sounds are.
            std::array<DrumRole, kNumRows> byOrder;
            byOrder.fill (DrumRole::none);
            if (s.drAnyRows)
            {
                for (size_t k = 0; k < t.rows.size(); ++k) byOrder[(size_t) t.rows[k]] = drumRoleForPosition ((int) k);
                roles = byOrder.data();
            }
            // Only the drum rows are rewritten: other rows in the target stay as they were.
            GenTarget drums = t;
            drums.rows.clear();
            if (roles != nullptr)
                for (int r : t.rows) if (roles[r] != DrumRole::none) drums.rows.push_back (r);
            clearTarget (grid, drums);
            return genDrums (s, grid, t, tmpl, quantizeIndex, roles);
        }
        case GenKind::euclidean:  genEuclidean (s, grid, t, tmpl, rng); break;
        case GenKind::fibonacci:  genFibonacci (s, grid, t, tmpl, rng); break;
        case GenKind::randomWalk: genWalk (s, grid, t, tmpl, rng); break;
        case GenKind::density:    genDensity (s, grid, t, tmpl, rng); break;
        case GenKind::automaton:  genAutomaton (s, grid, t, tmpl, rng); break;
        case GenKind::markov:     genMarkov (s, grid, base, t, tmpl, rng); break;
        case GenKind::polymeter:  genPolymeter (s, grid, base, t, tmpl, rng); break;
        case GenKind::scales:     return genScales (s, grid, t, tmpl, rng);
    }
    return {};
}

const char* scalePatternName (int i)
{
    static const char* names[kNumScalePatterns] = { "Melody (wanders)", "Arpeggio up", "Arpeggio down", "Up and down",
                                                    "Random notes", "Chords (1-3-5)", "Fill the scale rows" };
    return i >= 0 && i < kNumScalePatterns ? names[i] : "";
}

std::vector<int> rowsInScale (const GenSettings& s, const GenTarget& t)
{
    std::vector<std::pair<int, int>> byNote;   // (note, row)
    for (int r : t.rows)
    {
        if (r < 0 || r >= kNumRows) continue;
        const int note = (int) t.rowNotes.size() == kNumRows ? t.rowNotes[(size_t) r] : 36 + r;
        if (Scales::contains (s.scScale, s.scRoot, note)) byNote.push_back ({ note, r });
    }
    std::stable_sort (byNote.begin(), byNote.end(), [] (auto& a, auto& b) { return a.first < b.first; });
    std::vector<int> rows;
    for (auto& [note, r] : byNote) rows.push_back (r);
    return rows;
}
} // namespace src
