// Offline render test for the Sourceweaver engine.
// Renders patterns to WAV files and checks: silence, NaN/Inf, clipping, timing accuracy,
// block-size independence, pitch, clicks on cut/stop, and safe sample replacement.
//
// Usage: source_render [sampleRate]      (exit code 0 = all checks passed)

#include "source/Engine.h"
#include "source/Timing.h"
#include "source/WavFile.h"
#include "source/WoodClick.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <vector>

using namespace src;

namespace
{
int failures = 0;

void check (bool ok, const std::string& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FAIL", what.c_str());
    if (! ok) ++failures;
}

//--- synthetic test sounds ----------------------------------------------------
std::unique_ptr<SampleData> makeSample (double sr, double seconds, int channels,
                                        float (*gen) (double t, int ch, std::mt19937& rng))
{
    auto s = std::make_unique<SampleData>();
    s->sampleRate = sr;
    s->numChannels = channels;
    s->numFrames = (long long) (sr * seconds);
    std::mt19937 rng (1234);
    for (int ch = 0; ch < channels; ++ch)
    {
        s->channel[ch].resize ((size_t) s->numFrames);
        for (long long i = 0; i < s->numFrames; ++i)
            s->channel[ch][(size_t) i] = gen ((double) i / sr, ch, rng);
    }
    return s;
}

const double kPi = 3.14159265358979;

float genKick (double t, int, std::mt19937&)
{
    const double f = 45.0 + 120.0 * std::exp (-t * 30.0);
    return (float) (0.9 * std::sin (2 * kPi * f * t) * std::exp (-t * 8.0));
}
float genSnare (double t, int, std::mt19937& rng)
{
    std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    return (float) ((0.5 * d (rng) + 0.4 * std::sin (2 * kPi * 190 * t)) * std::exp (-t * 18.0));
}
float genHat (double t, int ch, std::mt19937& rng)
{
    std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    return (float) (0.35 * d (rng) * std::exp (-t * (ch == 0 ? 60.0 : 70.0)));
}
float genPad (double t, int ch, std::mt19937&)
{
    return (float) (0.3 * std::sin (2 * kPi * (220.0 + ch * 0.7) * t) + 0.15 * std::sin (2 * kPi * 330.0 * t));
}
float genMarker (double, int, std::mt19937&) { return 0.5f; }                      // flat block
float genSine (double t, int, std::mt19937&) { return (float) (0.5 * std::sin (2 * kPi * 440.0 * t)); }

//--- rendering helpers --------------------------------------------------------
struct Stereo { std::vector<float> L, R; };

Stereo render (Engine& e, long long frames, int blockSize)
{
    Stereo out;
    out.L.resize ((size_t) frames);
    out.R.resize ((size_t) frames);
    for (long long pos = 0; pos < frames; pos += blockSize)
    {
        const int n = (int) std::min<long long> (blockSize, frames - pos);
        e.process (out.L.data() + pos, out.R.data() + pos, n);
        e.collectGarbage();
    }
    return out;
}

bool allFinite (const Stereo& s)
{
    for (size_t i = 0; i < s.L.size(); ++i)
        if (! std::isfinite (s.L[i]) || ! std::isfinite (s.R[i])) return false;
    return true;
}
float peak (const Stereo& s)
{
    float p = 0;
    for (size_t i = 0; i < s.L.size(); ++i) p = std::max (p, std::max (std::fabs (s.L[i]), std::fabs (s.R[i])));
    return p;
}
float rms (const Stereo& s)
{
    double acc = 0;
    for (size_t i = 0; i < s.L.size(); ++i) acc += s.L[i] * s.L[i] + s.R[i] * s.R[i];
    return (float) std::sqrt (acc / (2.0 * (double) std::max<size_t> (1, s.L.size())));
}
float maxJump (const Stereo& s)
{
    float j = 0;
    for (size_t i = 1; i < s.L.size(); ++i)
        j = std::max (j, std::max (std::fabs (s.L[i] - s.L[i - 1]), std::fabs (s.R[i] - s.R[i - 1])));
    return j;
}
void save (const Stereo& s, const char* name, int sr)
{
    const bool ok = writeStereoWav24 (name, s.L.data(), s.R.data(), (long long) s.L.size(), sr);
    std::printf ("  wrote %s (%s)\n", name, ok ? "ok" : "FAILED");
    if (! ok) ++failures;
}
CellValue on (float vol = 0.8f, float pan = 0.0f, float pitch = 0.0f) { return { true, vol, pan, pitch }; }

//==============================================================================
void testTiming (double sr, float bpm, const char* quant)
{
    Engine e;
    e.prepare (sr, 512);
    e.setTempo (bpm);
    e.setQuantizeIndex (findNoteLength (quant));
    e.setSample (0, makeSample (sr, 0.002, 1, genMarker));   // shorter than any step tested
    for (int c = 0; c < kDefaultSteps; ++c) e.getPattern().set (0, c, on());
    e.setPlaying (true);

    const double sps = e.getSamplesPerStep();
    // Stop just before the pattern loops back to step 1.
    const Stereo out = render (e, (long long) std::ceil (sps * kDefaultSteps - 1e-6), 333);

    int found = 0, worst = 0;
    bool silent = true;
    for (size_t i = 0; i < out.L.size(); ++i)
    {
        const bool nz = out.L[i] != 0.0f;
        if (nz && silent)
        {
            const long long expected = (long long) std::ceil (found * sps - 1e-6);
            worst = std::max (worst, (int) std::llabs ((long long) i - expected));
            ++found;
        }
        silent = ! nz;
    }
    char buf[160];
    std::snprintf (buf, sizeof buf, "timing %.0f BPM %s @%.0f Hz: %d/%d onsets, worst error %d samples",
                   (double) bpm, quant, sr, found, kDefaultSteps, worst);
    check (found == kDefaultSteps && worst == 0, buf);
}

void buildBeat (Engine& e, double sr)
{
    e.setSample (0, makeSample (sr, 0.6, 1, genKick));
    e.setSample (1, makeSample (sr, 0.3, 1, genSnare));
    e.setSample (2, makeSample (44100.0, 0.08, 2, genHat));   // different sample rate on purpose
    e.setSample (3, makeSample (sr, 3.0, 2, genPad));
    auto& p = e.getPattern();
    for (int c = 0; c < kDefaultSteps; ++c)
    {
        if (c % 4 == 0) p.set (0, c, on (0.95f));
        if (c % 8 == 4) p.set (1, c, on (0.8f, 0.1f));
        if (c % 2 == 0) p.set (2, c, on (c % 4 == 2 ? 0.7f : 0.45f, (c % 8 < 4) ? -0.5f : 0.5f));
        if (c % 16 == 0) p.set (3, c, on (0.6f, 0.0f, (float) ((c / 16) * 3 - 5)));
    }
}

void testBeatAndBlockSizes (double sr)
{
    Stereo ref;
    const int blockSizes[] = { 512, 1, 7, 64, 4096 };
    bool identical = true;
    for (int b : blockSizes)
    {
        Engine e;
        e.prepare (sr, b);
        e.setTempo (123.4f);
        buildBeat (e, sr);
        e.setPlaying (true);
        const Stereo out = render (e, (long long) (e.getSamplesPerStep() * kDefaultSteps * 2), b);
        if (ref.L.empty())
        {
            ref = out;
            check (allFinite (out), "beat: no NaN/Inf");
            check (rms (out) > 0.01f, "beat: not silent (rms " + std::to_string (rms (out)) + ")");
            check (peak (out) <= 1.0f, "beat: peak within 0 dBFS (" + std::to_string (peak (out)) + ")");
            save (out, "render_beat.wav", (int) sr);
        }
        else
        {
            float d = 0;
            for (size_t i = 0; i < out.L.size(); ++i)
                d = std::max (d, std::max (std::fabs (out.L[i] - ref.L[i]), std::fabs (out.R[i] - ref.R[i])));
            if (d > 1e-6f) { identical = false; std::printf ("    block size %d differs by %g\n", b, (double) d); }
        }
    }
    check (identical, "beat: identical output for block sizes 1, 7, 64, 512, 4096");
}

void testStress (double sr)
{
    // Every row, every column, extreme pitch, fastest tempo and shortest grid.
    Engine e;
    e.prepare (sr, 256);
    e.setTempo (kMaxTempo);
    e.setQuantizeIndex (findNoteLength ("1/128"));
    for (int s = 0; s < kNumSlots; ++s)
        e.setSample (s, makeSample (sr, 0.25 + 0.01 * s, s % 2 + 1, s % 3 == 0 ? genKick : (s % 3 == 1 ? genPad : genHat)));
    for (int r = 0; r < kNumRows; ++r)
        for (int c = 0; c < kDefaultSteps; ++c)
            e.getPattern().set (r, c, on (1.0f, (r % 2 ? 1.0f : -1.0f), (c % 2) ? kMaxPitch : kMinPitch));
    e.setMasterVolume (1.0f);
    e.setPlaying (true);
    const Stereo out = render (e, (long long) sr * 3, 256);
    check (allFinite (out), "stress (32x32 cells, 360 BPM, 1/128, +/-24 st): no NaN/Inf");
    check (peak (out) <= 1.0f, "stress: limiter keeps peak within 0 dBFS (" + std::to_string (peak (out)) + ")");
    check (rms (out) > 0.01f, "stress: not silent");
    save (out, "render_stress.wav", (int) sr);
}

void testPerformance (double sr)
{
    // How much faster than real time the engine runs in hard cases (a busy beat, and Independent mode on every row).
    auto speed = [&] (bool independent, bool midiRows, int every = 3)
    {
        Engine e;
        e.prepare (sr, 256);
        e.setQuantizeIndex (findNoteLength ("1/16"));
        e.setTempo (174.0f);
        for (int s = 0; s < kNumSlots; ++s)
        {
            if (midiRows && s % 2 == 1) continue;
            e.setSample (s, makeSample (sr, 0.4, 2, s % 3 == 0 ? genKick : (s % 3 == 1 ? genPad : genHat)));
            SlotSettings set;
            set.pitchMode = independent ? PitchMode::independent : PitchMode::tape;
            set.voiceMode = VoiceMode::overlap;
            e.setSlotSettings (s, set);
        }
        for (int r = 0; r < kNumRows; ++r)
            for (int c = (r % 4); c < kDefaultSteps; c += every)
                e.getPattern().set (r, c, on (0.8f, 0.0f, (float) ((r * 7 + c) % 13 - 6)));
        e.setPlaying (true);
        const long long frames = (long long) (sr * 10.0);
        std::vector<float> L (256), R (256);
        const auto t0 = std::chrono::steady_clock::now();
        for (long long p = 0; p < frames; p += 256) e.process (L.data(), R.data(), 256);
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        return 10.0 / std::max (1.0e-6, secs);
    };
    const double tape = speed (false, false), stretch = speed (true, false), mixed = speed (false, true);
    std::printf ("  (Independent, a note every 16 steps per row: %.0fx)\n", speed (true, false, 16));
    char buf[200];
    std::snprintf (buf, sizeof buf, "performance: busy beat %.0fx real time, every row Independent %.0fx, half MIDI rows %.0fx",
                   tape, stretch, mixed);
    // Lenient limits (GitHub's machines are slower); a real-time plugin needs well above 1x.
    const double k = std::min (1.0, 48000.0 / sr);   // higher rates do more work per second
    check (tape > 8.0 * k && stretch > 1.5 && mixed > 8.0 * k, buf);
}

void testClicks (double sr)
{
    // A steady sine retriggered every step (Cut mode), then Stop pressed mid-note.
    Engine e;
    e.prepare (sr, 128);
    e.setTempo (140.0f);
    e.setSample (0, makeSample (sr, 2.0, 1, genSine));
    for (int c = 0; c < kDefaultSteps; ++c) e.getPattern().set (0, c, on (1.0f, 0.0f, (c % 3) * 0.37f));
    e.setPlaying (true);
    Stereo a = render (e, (long long) (e.getSamplesPerStep() * 9.5), 128);
    e.setPlaying (false);
    Stereo b = render (e, (long long) (sr * 0.1), 128);
    a.L.insert (a.L.end(), b.L.begin(), b.L.end());
    a.R.insert (a.R.end(), b.R.begin(), b.R.end());

    // A clean 440 Hz sine at this level moves at most ~0.025 per sample; a hard cut jumps far more.
    const float j = maxJump (a);
    check (j < 0.06f, "clicks: retrigger + stop stay smooth (max step " + std::to_string (j) + ")");
    check (std::fabs (a.L.back()) < 1e-6f, "clicks: silent after stop");
    save (a, "render_clicks.wav", (int) sr);
}

float genRamp (double t, int, std::mt19937&) { return (float) (t * 0.5); }   // the value tells the position

// Sub-steps (two 1/32 hits at Speed 1/4 = 1 s steps): Restart plays the sound again from its start on the
// second hit; Continue picks it up where it would be by then (the owner's "chop one running loop" case).
void testSubHitsContinue (double sr)
{
    auto run = [sr] (bool loop, bool cont, double seconds, int mask, float length)
    {
        Engine e;
        e.prepare (sr, 256);
        e.setTempo (60.0f);
        e.setQuantizeIndex (findNoteLength ("1/4"));
        e.setSample (0, makeSample (sr, seconds, 1, genRamp));
        SlotSettings s;
        s.loop = loop;
        s.subHitsContinue = cont;
        e.setSlotSettings (0, s);
        CellValue c = on (1.0f);
        c.length = length;
        setHitMask (c, mask);
        e.getPattern().set (0, 0, c);
        e.setPlaying (true);
        return render (e, (long long) (sr * 0.9), 256);
    };
    const auto at = [sr] (const Stereo& s, double t) { return s.L[(size_t) (t * sr)]; };

    const auto restart = run (false, false, 1.5, hitsFromEighths (0b00010001), 0.5f);
    const auto cont    = run (false, true,  1.5, hitsFromEighths (0b00010001), 0.5f);
    // A ramp: 0.25 s into the sound reads 1/3 of 0.75 s into it (whatever the output level).
    const float r1 = at (restart, 0.25), r2 = at (restart, 0.75), c1 = at (cont, 0.25), c2 = at (cont, 0.75);
    check (r1 > 0.01f && std::abs (r2 - r1) < 0.01f * r1 * 10.0f && std::abs (c1 - r1) < 0.001f && std::abs (c2 - 3.0f * c1) < 0.03f * c1,
           "sub-steps: Restart replays from the start; Continue plays the second 1/32 from the middle of the sound ("
               + std::to_string (at (restart, 0.25)) + " " + std::to_string (at (restart, 0.75)) + " / " + std::to_string (at (cont, 0.25)) + " " + std::to_string (at (cont, 0.75)) + ")");

    const auto contLoop  = run (true, true, 0.3, hitsFromEighths (0b00010001), 0.5f);
    const auto wholeLoop = run (true, false, 0.3, 0, 1.0f);
    float worst = 0.0f;
    for (double t = 0.6; t < 0.85; t += 0.01) worst = std::max (worst, std::abs (at (contLoop, t) - at (wholeLoop, t)));
    check (worst < 0.002f && std::abs (at (wholeLoop, 0.7)) > 0.001f, "sub-steps: Continue on a loop carries on through the loop like one long note (max diff "
                               + std::to_string (worst) + ")");

    const auto shortCont = run (false, true, 0.3, hitsFromEighths (0b00010001), 0.5f);
    float peak = 0.0f;
    for (double t = 0.5; t < 0.85; t += 0.001) peak = std::max (peak, std::abs (at (shortCont, t)));
    check (peak == 0.0f, "sub-steps: Continue on a one-shot that has already ended stays silent");
}

long long nonZeroLength (const Stereo& s)
{
    long long first = -1, last = -1;
    for (size_t i = 0; i < s.L.size(); ++i)
        if (s.L[i] != 0.0f) { if (first < 0) first = (long long) i; last = (long long) i; }
    return first < 0 ? 0 : last - first + 1;
}

void testPitch (double sr)
{
    const double len = 0.1;   // seconds
    struct Case { float pitch; double srcRate; double expect; const char* name; };
    const Case cases[] = {
        { 0.0f,   sr,      len,                 "0 st" },
        { 12.0f,  sr,      len / 2.0,           "+12 st = half length" },
        { -12.0f, sr,      len * 2.0,           "-12 st = double length" },
        { 0.0f,   44100.0, len,                 "44.1 kHz sample keeps its length" },
    };
    for (const auto& c : cases)
    {
        Engine e;
        e.prepare (sr, 512);
        e.setTempo (30.0f);   // long steps so only one trigger is heard
        e.setSample (0, makeSample (c.srcRate, len, 1, genMarker));
        e.getPattern().set (0, 0, on (0.8f, 0.0f, c.pitch));
        e.setPlaying (true);
        const Stereo out = render (e, (long long) (sr * 0.5), 512);
        const double got = (double) nonZeroLength (out) / sr;
        check (std::fabs (got - c.expect) < 0.0005, std::string ("pitch ") + c.name + ": "
               + std::to_string (got * 1000.0) + " ms (expected " + std::to_string (c.expect * 1000.0) + ")");
    }
}

void testSampleSwap (double sr)
{
    Engine e;
    e.prepare (sr, 256);
    buildBeat (e, sr);
    e.setPlaying (true);
    Stereo all;
    bool finite = true;
    for (int round = 0; round < 20; ++round)
    {
        // Replace slots while they are playing (as when loading a new kit mid-song).
        e.setSample (round % 4, makeSample (sr, 0.2 + 0.05 * round, 1 + round % 2, round % 2 ? genSnare : genKick));
        if (round == 10) e.setSample (3, nullptr);
        Stereo s = render (e, 4096, 256);
        finite = finite && allFinite (s);
        all.L.insert (all.L.end(), s.L.begin(), s.L.end());
        all.R.insert (all.R.end(), s.R.begin(), s.R.end());
    }
    render (e, 4096, 256);
    check (finite, "sample swap while playing: no NaN/Inf");
    check (maxJump (all) < 1.0f, "sample swap: no jumps");
    check (e.getNumPendingGarbage() == 0, "sample swap: old samples freed ("
           + std::to_string (e.getNumPendingGarbage()) + " pending)");
}

void testAuditionAndVoices (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setSample (5, makeSample (sr, 0.3, 2, genSnare));
    e.audition (5, 0.8f, 0.0f, 0.0f);
    const Stereo out = render (e, 4096, 512);
    check (rms (out) > 0.001f, "audition: plays while stopped");

    Engine f;
    f.prepare (sr, 512);
    f.setSample (0, makeSample (sr, 3.0, 1, genPad));
    for (int c = 0; c < kDefaultSteps; ++c) f.getPattern().set (0, c, on());
    f.setPlaying (true);
    render (f, (long long) (f.getSamplesPerStep() * 8.5), 512);
    check (f.getNumActiveVoices() <= 2, "cut mode: a row never piles up voices ("
           + std::to_string (f.getNumActiveVoices()) + " active)");
}
void testPatternState()
{
    // Undo/redo relies on capture/restore giving back exactly the same pattern.
    Pattern p;
    p.set (3, 7, on (0.3f, -0.4f, 5.5f));
    p.set (kNumRows - 1, kDefaultSteps - 1, on (1.0f, 1.0f, kMinPitch));
    const auto before = p.capture();
    p.clear();
    check (p.capture() != before, "undo state: clearing changes the pattern");
    p.restore (before);
    const auto c = p.get (3, 7);
    check (p.capture() == before && c.active && std::fabs (c.pitch - 5.5f) < 0.001f && std::fabs (c.pan + 0.4f) < 0.001f,
           "undo state: restore brings back every cell exactly");
    check (! p.get (kNumRows, 0).active && ! p.get (0, kNumSteps).active, "pattern: out-of-range cells are ignored");

    CellValue c2 = on (0.5f, 0.25f, -3.0f);
    c2.probability = 0.37f;
    c2.timing = findNoteLength ("1/64T");
    p.set (2, 2, c2);
    const auto back = p.get (2, 2);
    check (std::fabs (back.probability - 0.37f) < 0.001f && back.timing == c2.timing,
           "pattern: chance and timing are stored per step");
    check (p.get (5, 5).timing == -1, "pattern: empty steps use the grid timing");
}

//==============================================================================
// Phase 2
//==============================================================================
std::vector<long long> onsets (const Stereo& s)
{
    std::vector<long long> result;
    bool silent = true;
    for (size_t i = 0; i < s.L.size(); ++i)
    {
        const bool nz = s.L[i] != 0.0f;
        if (nz && silent) result.push_back ((long long) i);
        silent = ! nz;
    }
    return result;
}

double frequency (const std::vector<float>& x, size_t from, size_t to, double sr)
{
    // Positive-going zero crossings with sub-sample interpolation.
    double first = -1, last = -1;
    int count = 0;
    for (size_t i = from + 1; i < to && i < x.size(); ++i)
        if (x[i - 1] <= 0.0f && x[i] > 0.0f)
        {
            const double t = (double) (i - 1) + x[i - 1] / (x[i - 1] - x[i]);
            if (first < 0) first = t; else ++count;
            last = t;
        }
    return count > 0 ? sr * count / (last - first) : 0.0;
}

Stereo renderOne (Engine& e, CellValue c, double seconds, double sr, int block = 512)
{
    e.getPattern().clear();
    e.getPattern().set (0, 0, c);
    e.setPlaying (true);
    return render (e, (long long) (seconds * sr), block);
}

void testProbability (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setTempo (240.0f);
    e.setSample (0, makeSample (sr, 0.002, 1, genMarker));
    auto fill = [&] (float prob) {
        for (int c = 0; c < kDefaultSteps; ++c) { auto v = on(); v.probability = prob; e.getPattern().set (0, c, v); }
    };
    const long long len = (long long) std::ceil (e.getSamplesPerStep() * kDefaultSteps * 8 - 1e-6);   // 8 passes = 256 steps

    fill (0.5f); e.setPlaying (true);
    const auto half = onsets (render (e, len, 512)).size();
    e.setPlaying (false); render (e, 2048, 512);
    fill (0.0f); e.setPlaying (true);
    const auto none = onsets (render (e, len, 512)).size();
    e.setPlaying (false); render (e, 2048, 512);
    fill (1.0f); e.setPlaying (true);
    const auto all = onsets (render (e, len, 512)).size();

    check (half > 90 && half < 166, "chance 50%: about half the steps play (" + std::to_string (half) + " of 256)");
    check (none == 0, "chance 0%: never plays");
    check (all == 256, "chance 100%: always plays (" + std::to_string (all) + ")");
}

void testRepeat (double sr)
{
    struct Case { const char* timing; int hits; };
    for (const Case cs : { Case { "1/64", 4 }, Case { "1/32T", 3 }, Case { "1/128", 8 } })
    {
        Engine e;
        e.prepare (sr, 512);
        e.setSample (0, makeSample (sr, 0.0005, 1, genMarker));
        auto c = on(); c.timing = findNoteLength (cs.timing);
        const double sps = e.getSamplesPerStep();
        const auto o = onsets (renderOne (e, c, sps / sr, sr, 333));
        const double interval = e.getSamplesForNoteLength (c.timing);
        int worst = 0;
        for (size_t k = 0; k < o.size(); ++k)
            worst = std::max (worst, (int) std::llabs (o[k] - (long long) std::ceil (k * interval - 1e-6)));
        check ((int) o.size() == cs.hits && worst == 0, std::string ("repeat ") + cs.timing + " on a 1/16 grid: "
               + std::to_string (o.size()) + " hits (expected " + std::to_string (cs.hits) + "), worst error "
               + std::to_string (worst) + " samples");
    }
}

void testStretchTape (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setTempo (60.0f);
    e.setSample (0, makeSample (sr, 0.05, 1, genMarker));
    auto c = on(); c.timing = findNoteLength ("1/4");   // 4x the 1/16 step
    const double got = (double) nonZeroLength (renderOne (e, c, 0.5, sr)) / sr;
    check (std::fabs (got - 0.2) < 0.001, "stretch (tape) 1/4 on 1/16: sound is 4x longer ("
           + std::to_string (got * 1000) + " ms, expected 200)");
}

void testIndependent (double sr)
{
    auto measure = [sr] (float pitch, const char* timing, double srcRate, double& lengthOut, double& freqOut)
    {
        Engine e;
        e.prepare (sr, 512);
        e.setTempo (60.0f);   // 1/16 step = 0.25 s
        e.setSample (0, makeSample (srcRate, 0.5, 1, genSine));
        SlotSettings s; s.pitchMode = PitchMode::independent;
        e.setSlotSettings (0, s);
        auto c = on (0.8f, 0.0f, pitch);
        if (timing != nullptr) c.timing = findNoteLength (timing);
        const Stereo out = renderOne (e, c, 1.6, sr);
        // Length = time until the level falls below half its peak for good. The stretcher
        // smooths the ending over its analysis window, so the half-level point is the fair measure.
        const float p = peak (out);
        long long last = 0;
        for (size_t i = 0; i < out.L.size(); ++i) if (std::fabs (out.L[i]) > 0.5f * p) last = (long long) i;
        lengthOut = (double) last / sr;
        freqOut = frequency (out.L, (size_t) (0.1 * sr), (size_t) (0.35 * sr), sr);
        return allFinite (out);
    };
    double len = 0, f = 0;
    bool ok = measure (12.0f, nullptr, sr, len, f);
    check (ok && std::fabs (len - 0.5) < 0.03 && std::fabs (f - 880.0) < 8.0,
           "independent +12 st: same length (" + std::to_string (len * 1000) + " ms), pitch up an octave ("
           + std::to_string (f) + " Hz)");
    ok = measure (-7.0f, nullptr, sr, len, f);
    check (ok && std::fabs (len - 0.5) < 0.03 && std::fabs (f - 440.0 * std::pow (2.0, -7.0 / 12.0)) < 5.0,
           "independent -7 st: same length (" + std::to_string (len * 1000) + " ms), " + std::to_string (f) + " Hz");
    ok = measure (0.0f, "1/8", sr, len, f);
    check (ok && std::fabs (len - 1.0) < 0.04 && std::fabs (f - 440.0) < 5.0,
           "independent stretch 1/8 on 1/16: 2x longer (" + std::to_string (len * 1000) + " ms), pitch kept ("
           + std::to_string (f) + " Hz)");
    ok = measure (0.0f, nullptr, 44100.0, len, f);
    check (ok && std::fabs (len - 0.5) < 0.03 && std::fabs (f - 440.0) < 5.0,
           "independent with a 44.1 kHz file: right length and pitch (" + std::to_string (f) + " Hz)");
}

void testLoop (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setTempo (120.0f);
    e.setSample (0, makeSample (sr, 0.3, 1, genSine));
    SlotSettings s; s.loop = true; s.start = 0.1f; s.end = 0.37f;   // loop point not on a whole cycle
    e.setSlotSettings (0, s);

    // A normal step: the loop plays for exactly one step, then releases.
    auto c = on (1.0f);
    const double sps = e.getSamplesPerStep();
    double got = (double) nonZeroLength (renderOne (e, c, 0.5, sr)) / sr;
    check (std::fabs (got - (sps / sr + 0.003)) < 0.002, "loop: plays for one step (" + std::to_string (got * 1000)
           + " ms, step " + std::to_string (sps / sr * 1000) + " ms)");

    // A 1/1 step: many passes through the loop point without clicks.
    e.setPlaying (false); render (e, 4096, 512);
    c.timing = findNoteLength ("1/1");
    const Stereo out = renderOne (e, c, 2.2, sr);
    const float j = maxJump (out);
    got = (double) nonZeroLength (out) / sr;
    check (j < 0.045f, "loop: no clicks at the loop point (max step " + std::to_string (j) + ")");
    check (std::fabs (got - 2.003) < 0.01, "loop: a 1/1 step holds the loop for 2 s (" + std::to_string (got) + " s)");
    save (out, "render_loop.wav", (int) sr);

    // Independent + loop runs without problems.
    s.pitchMode = PitchMode::independent;
    e.setSlotSettings (0, s);
    e.setPlaying (false); render (e, 4096, 512);
    c.pitch = 5.0f;
    const Stereo ind = renderOne (e, c, 2.2, sr);
    check (allFinite (ind) && rms (ind) > 0.05f, "loop + independent: plays (rms " + std::to_string (rms (ind)) + ")");
}

void testVoiceModes (double sr)
{
    for (VoiceMode mode : { VoiceMode::cut, VoiceMode::overlap })
    {
        Engine e;
        e.prepare (sr, 512);
        e.setSample (0, makeSample (sr, 3.0, 1, genPad));
        SlotSettings s; s.voiceMode = mode; s.overlapVoices = 4;
        e.setSlotSettings (0, s);
        for (int c = 0; c < kDefaultSteps; ++c) e.getPattern().set (0, c, on());
        e.setPlaying (true);
        render (e, (long long) (e.getSamplesPerStep() * 8.5), 512);
        const int v = e.getNumActiveVoices();
        check (mode == VoiceMode::cut ? v == 1 : v == 4,
               std::string (mode == VoiceMode::cut ? "cut" : "overlap (4)") + ": " + std::to_string (v) + " notes ringing");
    }
}

void testTrimFadesGain (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setTempo (30.0f);
    e.setSample (0, makeSample (sr, 0.2, 1, genMarker));

    SlotSettings s; s.start = 0.25f; s.end = 0.75f;
    e.setSlotSettings (0, s);
    double got = (double) nonZeroLength (renderOne (e, on(), 0.5, sr)) / sr;
    check (std::fabs (got - 0.1) < 0.001, "trim 25%-75%: plays the middle half (" + std::to_string (got * 1000) + " ms)");

    s = SlotSettings {}; s.fadeInMs = 50.0f; s.fadeOutMs = 50.0f;
    e.setSlotSettings (0, s);
    e.setPlaying (false); render (e, 4096, 512);
    Stereo out = renderOne (e, on(), 0.5, sr);
    const float steady = out.L[(size_t) (0.1 * sr)];
    const float at25 = out.L[(size_t) (0.025 * sr)];
    const float before_end = out.L[(size_t) (0.175 * sr)];
    check (std::fabs (at25 / steady - 0.5f) < 0.05f, "fade in 50 ms: half level after 25 ms ("
           + std::to_string (at25 / steady) + ")");
    check (std::fabs (before_end / steady - 0.5f) < 0.05f, "fade out 50 ms: half level 25 ms before the end ("
           + std::to_string (before_end / steady) + ")");

    s = SlotSettings {};
    e.setSlotSettings (0, s);
    e.setPlaying (false); render (e, 4096, 512);
    const float ref = out.L.size() ? renderOne (e, on(), 0.15, sr).L[(size_t) (0.1 * sr)] : 0.0f;
    s.gainDb = -6.0f;
    e.setSlotSettings (0, s);
    e.setPlaying (false); render (e, 4096, 512);
    const float quiet = renderOne (e, on(), 0.15, sr).L[(size_t) (0.1 * sr)];
    check (std::fabs (quiet / ref - 0.501f) < 0.01f, "gain -6 dB: half the level (" + std::to_string (quiet / ref) + ")");
}

void testPhase2BlockSizes (double sr)
{
    // Chance, repeats, stretch, loops, overlap and independent mode must not depend on block size.
    Stereo ref;
    bool identical = true;
    for (int b : { 512, 1, 7, 64, 4096 })
    {
        Engine e;
        e.prepare (sr, b);
        e.setTempo (133.0f);
        buildBeat (e, sr);
        SlotSettings ind; ind.pitchMode = PitchMode::independent; ind.voiceMode = VoiceMode::overlap;
        e.setSlotSettings (3, ind);
        SlotSettings lp; lp.loop = true; lp.end = 0.4f; lp.fadeOutMs = 20.0f;
        e.setSlotSettings (1, lp);
        auto& p = e.getPattern();
        for (int c = 0; c < kDefaultSteps; ++c)
        {
            if (c % 2 == 0) { auto v = p.get (2, c); v.probability = 0.6f; p.set (2, c, v); }
            if (c % 8 == 6) { auto v = on (0.7f); v.timing = findNoteLength ("1/64"); p.set (0, c, v); }
            if (c % 16 == 8) { auto v = on (0.6f, 0.2f, 7.0f); v.timing = findNoteLength ("1/4"); p.set (3, c, v); }
        }
        e.setPlaying (true);
        const Stereo out = render (e, (long long) (e.getSamplesPerStep() * kDefaultSteps * 2), b);
        if (ref.L.empty())
        {
            ref = out;
            check (allFinite (out) && rms (out) > 0.01f && peak (out) <= 1.0f, "phase 2 beat: plays cleanly");
            save (out, "render_phase2.wav", (int) sr);
        }
        else
        {
            float d = 0;
            for (size_t i = 0; i < out.L.size(); ++i)
                d = std::max (d, std::max (std::fabs (out.L[i] - ref.L[i]), std::fabs (out.R[i] - ref.R[i])));
            if (d > 1e-6f) { identical = false; std::printf ("    block size %d differs by %g\n", b, (double) d); }
        }
    }
    check (identical, "phase 2 beat: identical output for block sizes 1, 7, 64, 512, 4096");
}

void testStretchPool (double sr)
{
    // More Independent voices than stretchers: extra ones fall back to tape instead of failing.
    Engine e;
    e.prepare (sr, 256);
    SlotSettings ind; ind.pitchMode = PitchMode::independent; ind.voiceMode = VoiceMode::overlap;
    for (int s = 0; s < kNumSlots; ++s)
    {
        e.setSample (s, makeSample (sr, 0.6, 2, genPad));
        e.setSlotSettings (s, ind);
        for (int c = 0; c < kDefaultSteps; c += 2) e.getPattern().set (s, c, on (0.5f, 0.0f, (float) (s % 12)));
    }
    e.setPlaying (true);
    const Stereo out = render (e, (long long) sr, 256);
    check (allFinite (out) && rms (out) > 0.01f && peak (out) <= 1.0f,
           "32 rows in independent mode at once: plays cleanly (extra voices fall back to tape)");
}
//==============================================================================
// Phase 4: 16 patterns, pattern length, following the DAW
//==============================================================================
float genMarkerQuiet (double, int, std::mt19937&) { return 0.25f; }

/** Renders while pretending to be a DAW: position advances with the audio, `jumpAt` sends it back. */
Stereo renderHost (Engine& e, long long frames, int block, double bpm, double startPpq, double sr,
                   long long jumpAtFrame = -1, double jumpToPpq = 0.0, long long stopAtFrame = -1)
{
    Stereo out;
    out.L.resize ((size_t) frames);
    out.R.resize ((size_t) frames);
    double ppq = startPpq;
    for (long long pos = 0; pos < frames; pos += block)
    {
        const int n = (int) std::min<long long> (block, frames - pos);
        if (jumpAtFrame >= 0 && pos == jumpAtFrame) ppq = jumpToPpq;
        HostPosition h;
        h.valid = true;
        h.playing = stopAtFrame < 0 || pos < stopAtFrame;
        h.bpm = bpm;
        h.ppq = ppq;
        e.setHostPosition (h);
        e.process (out.L.data() + pos, out.R.data() + pos, n);
        e.collectGarbage();
        if (h.playing) ppq += (double) n * bpm / (60.0 * sr);
    }
    return out;
}

void testPatternLength (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setSample (0, makeSample (sr, 0.002, 1, genMarker));
    e.setPatternLength (12);
    e.getPattern().set (0, 0, on());
    e.getPattern().set (0, 20, on());   // past the end: kept, but never plays
    e.setPlaying (true);
    const double sps = e.getSamplesPerStep();
    const auto o = onsets (render (e, (long long) std::ceil (sps * 36 - 1e-6), 333));
    bool exact = o.size() == 3;
    for (size_t k = 0; k < o.size() && exact; ++k)
        exact = o[k] == (long long) std::ceil ((double) k * 12.0 * sps - 1e-6);
    check (exact && e.getPattern().get (0, 20).active,
           "pattern length 12: wraps every 12 steps, steps after the end are kept but silent (" + std::to_string (o.size()) + " hits)");
}

void testQuarterLength (double sr)
{
    // 4.5 steps: the last step (column 5) is cut to half; the loop wraps every 4.5 steps.
    Engine e;
    e.prepare (sr, 512);
    e.setSample (0, makeSample (sr, 0.002, 1, genMarker));
    e.setPatternQuarters (18);
    e.getPattern().set (0, 0, on());
    e.getPattern().set (0, 4, on());   // the cut step still plays (for half a step)
    e.setPlaying (true);
    const double sps = e.getSamplesPerStep();
    const auto o = onsets (render (e, (long long) std::ceil (sps * 13.4), 333));
    const std::vector<double> want { 0.0, 4.0, 4.5, 8.5, 9.0, 13.0 };
    bool exact = o.size() == want.size() && e.getPatternLength() == 5 && std::abs (e.getPatternSteps() - 4.5) < 1e-9;
    for (size_t k = 0; k < o.size() && exact; ++k)
        exact = std::llabs (o[k] - (long long) std::ceil (want[k] * sps - 1e-6)) <= 1;
    check (exact, "pattern length 4.5 steps: the last step is cut to half, the loop wraps every 4.5 steps (" + std::to_string (o.size()) + " hits)");
}

void testPatternSwitch (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setSample (0, makeSample (sr, 0.002, 1, genMarker));
    e.setSample (1, makeSample (sr, 0.002, 1, genMarkerQuiet));
    for (int p : { 0, 1 }) e.setPatternLength (p, 8);
    e.setTempo (0, 120.0f);
    e.setTempo (1, 60.0f);
    e.getPattern (0).set (0, 0, on());
    e.getPattern (1).set (1, 0, on());
    e.selectPattern (0);
    e.setPlaying (true);
    const double sps0 = e.getSamplesPerStep();

    // Ask for pattern 2 during step 3: it must wait for the end of pattern 1's pass.
    Stereo a = render (e, (long long) (sps0 * 3.5), 256);
    e.selectPattern (1);
    check (e.getPlayingPattern() == 0, "pattern switch: still playing pattern 1 until its end");
    const double sps1 = e.getSamplesPerStep();   // pattern 2 is slower (60 BPM)
    Stereo b = render (e, (long long) (sps0 * 4.5 + sps1 * 8.5), 256);
    a.L.insert (a.L.end(), b.L.begin(), b.L.end());
    a.R.insert (a.R.end(), b.R.begin(), b.R.end());
    const auto o = onsets (a);
    const long long t1 = (long long) std::ceil (8.0 * sps0 - 1e-6), t2 = (long long) std::ceil (8.0 * sps0 + 8.0 * sps1 - 1e-6);
    const auto peakAt = [&a] (long long from)
    {
        float p = 0.0f;
        for (long long i = from; i < from + 60 && i < (long long) a.L.size(); ++i) p = std::max (p, std::fabs (a.L[(size_t) i]));
        return p;
    };
    const bool quieter = o.size() == 3 && peakAt (o[1]) < peakAt (o[0]) * 0.6f;
    check (o.size() == 3 && o[0] == 0 && std::llabs (o[1] - t1) <= 1 && std::llabs (o[2] - t2) <= 1 && quieter
               && e.getPlayingPattern() == 1,
           "pattern switch: pattern 2 starts exactly at the end of pattern 1, with its own sound and tempo");

    // Stopped: choosing a pattern takes effect straight away.
    e.setPlaying (false);
    render (e, 2048, 256);
    e.selectPattern (0);
    e.setPlaying (true);
    const auto c = onsets (render (e, 4096, 256));
    check (! c.empty() && e.getPlayingPattern() == 0, "pattern switch: when stopped, the chosen pattern plays at once");
}

void testHostSync (double sr)
{
    const double bpm = 100.0;
    const auto setup = [sr] (Engine& e)
    {
        e.prepare (sr, 512);
        e.setTempo (120.0f);   // must be ignored: the DAW says 100
        e.setSample (0, makeSample (sr, 0.002, 1, genMarker));
        for (int c = 0; c < kDefaultSteps; ++c) e.getPattern().set (0, c, on());
    };
    const double sps = sr * 60.0 / bpm * 0.25;   // 1/16 at 100 BPM

    // Starts with the DAW at the song start: every step lands on the DAW's grid.
    {
        Engine e; setup (e);
        const auto o = onsets (renderHost (e, (long long) (sps * 16.5), 480, bpm, 0.0, sr));
        int worst = 0;
        for (size_t k = 0; k < o.size(); ++k)
            worst = std::max (worst, (int) std::llabs (o[k] - (long long) std::ceil ((double) k * sps - 1e-6)));
        check (o.size() == 17 && worst <= 1 && e.isFollowingHost() && std::abs (e.getEffectiveTempo() - 100.0f) < 0.01f,
               "host sync: follows the DAW's play and tempo (" + std::to_string (o.size()) + " steps, worst error "
                   + std::to_string (worst) + " samples)");
    }
    // DAW starts in the middle of step 5: the next step (6) comes exactly on the DAW's grid.
    {
        Engine e; setup (e);
        const double startPpq = 1.1;   // beat 1.1 = step 4.4
        const auto o = onsets (renderHost (e, (long long) (sps * 3.0), 512, bpm, startPpq, sr));
        const long long expected = (long long) std::ceil ((5.0 * 0.25 - startPpq) * sr * 60.0 / bpm - 1e-6);
        check (! o.empty() && std::llabs (o[0] - expected) <= 1,
               "host sync: starting mid-song lines up with the DAW's position");
    }
    // DAW loops back (jump): the pattern restarts with it.
    {
        Engine e; setup (e);
        e.getPattern().clear();
        e.getPattern().set (0, 0, on());   // only step 1
        const long long jumpAt = 512 * 20;
        const auto o = onsets (renderHost (e, jumpAt + 4096, 512, bpm, 0.0, sr, jumpAt, 0.0));
        check (o.size() == 2 && o[0] == 0 && o[1] == jumpAt, "host sync: when the DAW jumps back, step 1 plays again at once");
    }
    // DAW stops: so does the sequencer.
    {
        Engine e; setup (e);
        const long long stopAt = 512 * 30;
        const Stereo s = renderHost (e, stopAt + (long long) (sr * 0.5), 512, bpm, 0.0, sr, -1, 0.0, stopAt);
        float after = 0.0f;
        for (size_t i = (size_t) stopAt + (size_t) (sr * 0.1); i < s.L.size(); ++i) after = std::max (after, std::fabs (s.L[i]));
        check (after == 0.0f && ! e.isRunning(), "host sync: stops when the DAW stops");
    }
    // Same result whatever the DAW's buffer size.
    {
        Engine a; setup (a);
        Engine b; setup (b);
        const Stereo x = renderHost (a, (long long) (sps * 20), 64, bpm, 0.3, sr);
        const Stereo y = renderHost (b, (long long) (sps * 20), 1024, bpm, 0.3, sr);
        check (x.L == y.L && x.R == y.R, "host sync: identical with 64- and 1024-sample buffers");
    }
    // Sync off: the pattern's own tempo, and the DAW's play button is ignored.
    {
        Engine e; setup (e);
        e.setSyncToHost (false);
        const auto o = onsets (renderHost (e, 4096, 512, bpm, 0.0, sr));
        check (o.empty() && ! e.isRunning(), "host sync off: the DAW's play does not start it");
    }
}

void testMidiRecord (double sr)
{
    Engine e;
    e.prepare (sr, 512);
    e.setSample (0, makeSample (sr, 0.002, 1, genMarker));
    e.setSample (1, makeSample (sr, 0.002, 1, genMarkerQuiet));
    e.setPlaying (true);
    const double sps = e.getSamplesPerStep();

    Stereo out;
    auto run = [&] (long long upTo)
    {
        const long long from = (long long) out.L.size();
        out.L.resize ((size_t) upTo);
        out.R.resize ((size_t) upTo);
        for (long long p = from; p < upTo; p += 256)
        {
            const int n = (int) std::min<long long> (256, upTo - p);
            e.process (out.L.data() + p, out.R.data() + p, n);
        }
    };
    run ((long long) (2.2 * sps));
    const int early = e.recordNote (1, on (0.5f));          // just after step 3 started: goes on step 3 (index 2)
    e.playNote (1, on (0.5f));
    const long long heardAt1 = (long long) out.L.size();
    run ((long long) (2.8 * sps));
    const int late = e.recordNote (1, on (0.5f));           // late in step 3: rounds to step 4 (index 3)
    e.playNote (1, on (0.5f));
    const long long heardAt2 = (long long) out.L.size();
    run ((long long) std::ceil (36.5 * sps));

    const auto quiet = onsets (out);   // only row 1 plays in this test
    auto near = [] (long long a, long long b) { return std::llabs (a - b) <= 1; };
    const long long step34 = (long long) std::ceil (34.0 * sps - 1e-6), step35 = (long long) std::ceil (35.0 * sps - 1e-6);
    const bool ok = early == 2 && late == 3 && e.getPattern().get (1, 2).active && e.getPattern().get (1, 3).active
                 && quiet.size() == 4 && near (quiet[0], heardAt1) && near (quiet[1], heardAt2)
                 && near (quiet[2], step34) && near (quiet[3], step35);
    check (ok, "MIDI record: notes land on the nearest step, heard at once, not twice (" + std::to_string (quiet.size()) + " quiet hits)");

    Engine stopped;
    stopped.prepare (sr, 512);
    check (stopped.recordNote (0, on()) == -1, "MIDI record: nothing recorded while stopped");
}
struct MidiEv { long long at; int status, d1, d2; };

std::vector<MidiEv> renderMidi (Engine& e, long long total, int block)
{
    std::vector<MidiEv> ev;
    std::vector<float> L ((size_t) block), R ((size_t) block);
    for (long long p = 0; p < total; p += block)
    {
        const int n = (int) std::min<long long> (block, total - p);
        e.process (L.data(), R.data(), n);
        for (int k = 0; k < e.getNumMidiOut(); ++k)
        {
            const auto& m = e.getMidiOut()[k];
            if ((m.status & 0xf0) == 0xB0 && m.data1 == 1) continue;   // the mod wheel (step pan) is checked on its own
            ev.push_back ({ p + m.offset, m.status, m.data1, m.data2 });
        }
    }
    return ev;
}

void testMidiOut (double sr)
{
    auto setup = [&] (Engine& e)
    {
        e.prepare (sr, 512);
        CellValue c = on (1.0f);
        e.getPattern().set (0, 0, c);
        e.getPattern().set (0, 4, c);
        c.pitch = 3.0f;
        e.getPattern().set (1, 2, c);                          // note 37 + 3 = 40
        CellValue r = on (0.5f);
        r.timing = findNoteLength ("1/32");
        e.getPattern().set (2, 6, r);                          // two hits inside step 7
        RowMidi m = e.getRowMidi (3);
        m.channel = 10; m.note = 60; m.length = 1.0f;
        e.setRowMidi (3, m);
        e.getPattern().set (3, 1, on (0.8f));
        e.setPlaying (true);
    };

    Engine e;
    setup (e);
    const double sps = e.getSamplesPerStep();
    const auto ev = renderMidi (e, (long long) (8.0 * sps), 512);
    auto near = [] (long long a, double b) { return std::llabs (a - (long long) std::ceil (b - 1e-6)) <= 1; };
    auto find = [&] (int status, int note, double at)
    {
        for (const auto& x : ev) if (x.status == status && x.d1 == note && near (x.at, at)) return true;
        return false;
    };
    const double len = 0.75 * sps;
    const bool ons = find (0x90, 36, 0) && find (0x90, 36, 4 * sps) && find (0x90, 40, 2 * sps)
                  && find (0x90, 38, 6 * sps) && find (0x90, 38, 6.5 * sps) && find (0x99, 60, sps);
    const bool offs = find (0x80, 36, len) && find (0x80, 40, 2 * sps + len) && find (0x80, 38, 6 * sps + 0.5 * len)
                   && find (0x80, 38, 6.5 * sps + 0.5 * len) && find (0x89, 60, 2 * sps);
    int noteOns = 0;
    for (const auto& x : ev) noteOns += (x.status & 0xF0) == 0x90 ? 1 : 0;
    check (ons && noteOns == 6, "MIDI out: empty rows send notes on time (note = row note + pitch, channel per row; "
                                + std::to_string (noteOns) + " notes)");
    check (offs, "MIDI out: notes end after their length (75% of the step, repeats and channel 10 too)");

    bool vel = false;
    for (const auto& x : ev) if (x.status == 0x90 && x.d1 == 40) vel = x.d2 == 127;
    check (vel, "MIDI out: step volume = velocity");

    bool same = true;
    for (int block : { 1, 7, 64, 4096 })
    {
        Engine f;
        setup (f);
        const auto g = renderMidi (f, (long long) (8.0 * sps), block);
        same = same && g.size() == ev.size();
        for (size_t k = 0; same && k < g.size(); ++k)
            same = g[k].at == ev[k].at && g[k].status == ev[k].status && g[k].d1 == ev[k].d1;
    }
    check (same, "MIDI out: identical events for block sizes 1, 7, 64, 512, 4096");

    // Stopping ends held notes at once.
    Engine s;
    setup (s);
    std::vector<float> L (512), R (512);
    long long pos = 0;
    while (pos < (long long) (1.2 * sps)) { const int n = (int) std::min<long long> (256, (long long) (1.2 * sps) - pos); s.process (L.data(), R.data(), n); pos += n; }
    s.setPlaying (false);
    s.process (L.data(), R.data(), 64);
    bool offAtStop = false;
    for (int k = 0; k < s.getNumMidiOut(); ++k)
        offAtStop = offAtStop || (s.getMidiOut()[k].status == 0x89 && s.getMidiOut()[k].offset == 0);
    check (offAtStop && s.getNumHeldMidiNotes() == 0, "MIDI out: Stop ends held notes");

    // A row with a sample plays the sample (Auto), or both when asked.
    Engine b;
    b.prepare (sr, 512);
    b.setSample (0, makeSample (sr, 0.05, 1, genMarker));
    b.getPattern().set (0, 0, on());
    b.setPlaying (true);
    auto evA = renderMidi (b, 256, 256);
    RowMidi m = b.getRowMidi (0);
    m.output = RowOutput::both;
    b.setRowMidi (0, m);
    b.setPlaying (false);
    std::vector<float> L2 (256), R2 (256);
    b.process (L2.data(), R2.data(), 256);
    b.setPlaying (true);
    b.process (L2.data(), R2.data(), 256);
    bool both = b.getNumMidiOut() == 2 && b.getMidiOut()[0].status == 0xB0 && b.getMidiOut()[1].status == 0x90
                && rms (Stereo { L2, R2 }) > 0.0f;
    check (evA.empty() && both, "MIDI out: rows with a sample stay audio-only unless set to Both");

    // A MIDI step's pan is the mod wheel: CC 1 right before the note, only when it changes.
    {
        Engine w;
        w.prepare (sr, 512);
        auto c0 = on(); c0.pan = 1.0f;
        auto c1 = on(); c1.pan = 1.0f;
        auto c2 = on(); c2.pan = -1.0f;
        w.getPattern().set (0, 0, c0);
        w.getPattern().set (0, 1, c1);
        w.getPattern().set (0, 2, c2);
        w.setPlaying (true);
        std::vector<int> mods;
        std::vector<float> L3 (256), R3 (256);
        const auto stepSamples = (long long) w.getSamplesPerStep();
        for (long long p = 0; p < stepSamples * 3 + 256; p += 256)
        {
            w.process (L3.data(), R3.data(), 256);
            for (int k = 0; k < w.getNumMidiOut(); ++k)
                if ((w.getMidiOut()[k].status & 0xf0) == 0xB0 && w.getMidiOut()[k].data1 == 1) mods.push_back (w.getMidiOut()[k].data2);
        }
        check (mods.size() == 2 && mods[0] == 127 && mods[1] == 0, "MIDI out: step pan = mod wheel (CC 1), sent when it changes");
    }

    // Speed changed while playing: the playhead jumps to where the new speed is on the beat clock.
    {
        Engine s;
        s.prepare (sr, 512);
        s.setTempo (120.0f);
        s.setQuantizeIndex (findNoteLength ("1/16"));
        s.setPlaying (true);
        std::vector<float> L4 (100), R4 (100);
        const auto beat = (long long) (sr * 0.5);   // 120 BPM
        long long done = 0;
        while (done < beat * 3 + 100) { const int n = (int) std::min<long long> (100, beat * 3 + 100 - done); s.process (L4.data(), R4.data(), n); done += n; }
        const int before = s.getPlayheadColumn();   // 1/16: beat 3 = step 12
        s.setQuantizeIndex (findNoteLength ("1/8"));
        s.process (L4.data(), R4.data(), 100);
        const int after = s.getPlayheadColumn();    // 1/8: beat 3 = step 6
        s.setQuantizeIndex (findNoteLength ("1/16"));
        s.process (L4.data(), R4.data(), 100);
        const int back = s.getPlayheadColumn();     // and back: step 12 again
        check (before == 12 && after == 6 && back == 12,
               "speed change while playing stays on the beat (" + std::to_string (before) + " -> " + std::to_string (after)
                   + " -> " + std::to_string (back) + ")");
    }

    // Clicking a MIDI row's name sends a short note.
    Engine a;
    a.prepare (sr, 512);
    a.audition (5, 0.8f, 0.0f, 0.0f);
    const auto au = renderMidi (a, (long long) (0.4 * sr), 512);
    check (au.size() == 2 && au[0].status == 0x90 && au[0].d1 == 41 && au[1].status == 0x80,
           "MIDI out: audition of an empty row plays its note");
}
} // namespace

//==============================================================================
// v0.0: step lengths and sliced rows
//==============================================================================
void testStepLengths (double sr)
{
    // Shorter than its cell: the sound is cut off (with a short fade), at normal speed.
    Engine e;
    e.prepare (sr, 512);
    e.setSample (0, makeSample (sr, 2.0, 1, genMarker));   // a flat block, 2 s long
    const double sps = e.getSamplesPerStep();
    auto half = on (1.0f);
    half.length = 0.5f;
    const auto s = renderOne (e, half, 3.0 * sps / sr, sr);
    long long last = -1;
    for (size_t i = 0; i < s.L.size(); ++i) if (std::abs (s.L[i]) > 0.01f) last = (long long) i;
    check (last > (long long) (0.5 * sps) && last < (long long) (0.5 * sps + 0.01 * sr) && maxJump (s) < 0.05f,
           "lengths: a half-cell step stops after half a cell, without a click");

    // Longer than its cell: the sound is stretched to fill it (tape: slower).
    Engine t;
    t.prepare (sr, 512);
    t.setSample (0, makeSample (sr, 0.05, 1, genMarker));
    auto twice = on (1.0f);
    twice.length = 2.0f;
    const auto st = renderOne (t, twice, 0.3, sr);
    long long endT = -1;
    for (size_t i = 0; i < st.L.size(); ++i) if (std::abs (st.L[i]) > 0.01f) endT = (long long) i;
    check (std::abs ((double) endT - 0.1 * sr) < 0.004 * sr, "lengths: a two-cell step plays its sound twice as long");

    // MIDI: a two-cell step at the row's 75 % holds for 1.75 cells.
    Engine m;
    m.prepare (sr, 512);
    auto c = on();
    c.length = 2.0f;
    m.getPattern().set (1, 0, c);
    m.setPlaying (true);
    const auto ev = renderMidi (m, (long long) (4.0 * sps), 512);
    long long offAt = -1;
    for (const auto& x : ev) if (x.status == 0x80 && x.d1 == 37 && offAt < 0) offAt = x.at;
    check (std::llabs (offAt - (long long) std::llround (1.75 * sps)) <= 2, "lengths: a two-cell MIDI step lasts 1.75 cells");

    // A sliced row: each step plays its own slice of the take.
    Engine r;
    r.prepare (sr, 512);
    const double spsR = r.getSamplesPerStep();
    auto take = std::make_unique<SampleData>();
    take->numChannels = 1;
    take->numFrames = (long long) (4 * spsR);
    take->sampleRate = sr;
    take->channel[0].resize ((size_t) take->numFrames);
    for (long long i = 0; i < take->numFrames; ++i) take->channel[0][(size_t) i] = 0.1f + 0.2f * (float) (i / (long long) spsR);
    r.setSample (0, std::move (take));
    auto ss = r.getSlotSettings (0);
    ss.slices = 4;
    r.setSlotSettings (0, ss);
    auto sl = on (1.0f);
    sl.slice = 2;            // the third quarter of the take (level 0.5, heard at the 80 % master volume)
    r.getPattern().set (0, 0, sl);
    const auto out = render (r, (long long) (spsR * 0.5), 512);
    r.setPlaying (true);
    const auto out2 = render (r, (long long) (spsR * 0.5), 512);
    const float level = std::abs (out2.L[(size_t) (spsR * 0.25)]);
    check (out.L.size() > 0 && std::abs (level - 0.5f * 0.8f) < 0.05f, "slices: a step plays its own slice of a sliced row (level "
                                                                  + std::to_string (level) + ")");
}

// The metronome: a click on every beat (sample-exact, any block size), beat 1 of each 4 accented; and the
// woodblock sound itself: starts softly (no click), warm (no harsh highs) and short.
// Sub-steps (drawn on a Grid finer than the Speed): only the chosen quarters of a step play, each its own length;
// and the hit pattern survives the cell packing next to volume / pan / pitch.
// Loop start: the pattern plays from its loop start to its end and wraps back to the loop start (never step 1),
// free-running and when following the DAW (beat 0 = the loop's first step).
static void testLoopStart (double sr)
{
    for (int block : { 512, 41 })
    {
        Engine e;
        e.prepare (sr, block);
        for (int c = 0; c < 8; ++c) e.getPattern().set (c, c, on (1.0f));   // row c (note 36 + c) on step c
        e.setPatternLength (8);
        e.setLoopStart (4);
        e.setPlaying (true);
        const double sps = e.getSamplesPerStep();
        const auto ev = renderMidi (e, (long long) (10.0 * sps), block);
        std::vector<std::pair<long long, int>> ons;
        for (const auto& x : ev) if ((x.status & 0xF0) == 0x90) ons.push_back ({ x.at, x.d1 - 36 });
        bool ok = ons.size() == 10;
        for (size_t k = 0; k < ons.size() && ok; ++k)
            ok = ons[k].second == 4 + (int) (k % 4) && std::llabs (ons[k].first - (long long) std::ceil ((double) k * sps - 1e-6)) <= 1;
        check (ok, "loop start: steps 5-8 loop (5 6 7 8 5 6 ...), steps 1-4 never play (block " + std::to_string (block) + ", "
                       + std::to_string (ons.size()) + " notes)");
    }
    {
        Engine e;
        e.prepare (sr, 256);
        e.setPatternLength (8);
        e.setLoopStart (6);
        e.setPatternLength (4);   // the end moved before the start: the loop is just the last step
        check (e.getLoopStart() == 3, "loop start: always before the end (" + std::to_string (e.getLoopStart()) + ")");
    }
}

static void testSubSteps (double sr)
{
    {
        Pattern p;
        CellValue c = on (0.8f);
        c.pan = -0.5f; c.pitch = 7.5f; c.length = 0.5f;
        setHitMask (c, hitsFromEighths (0b10001000));
        p.set (4, 9, c);
        const auto b = p.get (4, 9);
        CellValue e8 = on (0.5f);
        e8.length = 0.125f;
        setHitMask (e8, hitsFromEighths (0b00101000));
        p.set (5, 9, e8);
        CellValue third = on (0.5f);
        third.length = 1.0f / 3.0f;
        setHitMask (third, (1 << 23) | (1 << 8));
        p.set (5, 8, third);
        const auto b8 = p.get (5, 9);
        const auto st = p.capture();
        p.clear();
        p.restore (st);
        check (hitMask (b8) == hitsFromEighths (0b00101000) && b8.length == 0.125f && hitMask (p.get (5, 9)) == hitsFromEighths (0b00101000) && p.get (5, 9).length == 0.125f
                   && std::abs (p.get (5, 8).length - 1.0f / 3.0f) < 1.0e-5f && hitMask (p.get (5, 8)) == ((1 << 23) | (1 << 8)),
               "sub-steps: eighth hits and 1/8-step lengths are stored, and kept by undo");
        check (hitMask (b) == hitsFromEighths (0b10001000) && std::abs (b.volume - 0.8f) < 0.001f && std::abs (b.pan + 0.5f) < 0.001f
                   && std::abs (b.pitch - 7.5f) < 0.001f && b.length == 0.5f && b.active,
               "sub-steps: the hits are stored with the step (volume, pan, half-semitone pitch exact)");
    }
    for (int block : { 512, 29 })
    {
        Engine e;
        e.prepare (sr, block);
        CellValue c = on (1.0f);
        c.length = 0.5f;
        setHitMask (c, hitsFromEighths (0b00010001));             // 1/32 at Speed 1/16: both halves of step 1
        e.getPattern().set (0, 0, c);
        CellValue late = on (1.0f);
        late.length = 0.5f;
        setHitMask (late, hitsFromEighths (0b00010000));          // only the second half of step 3
        e.getPattern().set (0, 2, late);
        CellValue q = on (1.0f);
        q.length = 0.25f;
        setHitMask (q, hitsFromEighths (0b01010101));             // 1/64: four hits in step 5
        e.getPattern().set (0, 4, q);
        CellValue t = on (1.0f);
        t.length = 0.125f;
        setHitMask (t, hitsFromEighths (0b00001010));             // eighths (Speed 1/4, Grid 1/32): hits at 1/8 and 3/8 of step 6
        CellValue tri = on (1.0f);
        tri.length = 1.0f / 3.0f;
        setHitMask (tri, (1 << 0) | (1 << 8) | (1 << 16));       // thirds (1/32T at 1x): hits at 0, 1/3 and 2/3 of step 7
        e.getPattern().set (0, 5, t);
        e.getPattern().set (0, 6, tri);
        e.setPlaying (true);
        const double sps = e.getSamplesPerStep();
        const auto ev = renderMidi (e, (long long) (6.95 * sps), block);
        std::vector<long long> ons, offs;
        for (const auto& x : ev)
        {
            if ((x.status & 0xF0) == 0x90) ons.push_back (x.at);
            if ((x.status & 0xF0) == 0x80) offs.push_back (x.at);
        }
        const std::vector<double> want { 0.0, 0.5, 2.5, 4.0, 4.25, 4.5, 4.75, 5.125, 5.375, 6.0, 6.0 + 1.0 / 3.0, 6.0 + 2.0 / 3.0 };
        bool ok = ons.size() == want.size();
        for (size_t k = 0; k < want.size() && ok; ++k)
            ok = std::llabs (ons[k] - (long long) std::ceil (want[k] * sps - 1e-6)) <= 1;
        check (ok, "sub-steps: hits on the chosen halves / quarters / eighths / thirds only, at any block size (block " + std::to_string (block)
                       + ", " + std::to_string (ons.size()) + " notes)");
        // Each note lasts its own length (75 % of a half step for MIDI rows), not the whole step.
        bool shortNotes = offs.size() == ons.size();
        for (size_t k = 0; k < ons.size() && k < offs.size() && shortNotes; ++k)
            shortNotes = offs[k] > ons[k] && (double) (offs[k] - ons[k]) <= 0.5 * sps * 0.75 + 2.0;
        check (shortNotes, "sub-steps: each hit is as short as its Grid size");
    }
}

static void testMetronome (double sr)
{
    for (int block : { 512, 37 })
    {
        Engine e;
        e.prepare (sr, block);
        e.setTempo (120.0f);
        e.setSyncToHost (false);
        e.setClickOn (true);
        e.setPlaying (true);
        std::vector<float> L ((size_t) block), R ((size_t) block);
        std::vector<std::pair<long long, bool>> got;
        const long long total = (long long) (sr * 2.2);
        for (long long pos = 0; pos < total; pos += block)
        {
            e.process (L.data(), R.data(), block);
            for (int k = 0; k < e.getNumClicks(); ++k) got.push_back ({ pos + e.getClicks()[k].offset, e.getClicks()[k].accent });
        }
        const long long beat = (long long) std::llround (sr * 0.5);
        bool exact = got.size() == 5;
        for (size_t k = 0; k < got.size() && exact; ++k)
            exact = std::llabs (got[k].first - (long long) k * beat) <= 1 && got[k].second == (k % 4 == 0);
        check (exact, "metronome: a click on every beat at 120 BPM, beat 1 accented (block " + std::to_string (block) + ", "
                          + std::to_string (got.size()) + " clicks)");
        e.setClickOn (false);
        int after = 0;
        for (int b = 0; b < 200; ++b) { e.process (L.data(), R.data(), block); after += e.getNumClicks(); }
        check (after == 0, "metronome: off = no clicks");
    }
    {
        WoodClick c;
        c.prepare (sr);
        const int n = (int) (sr * 0.5);
        std::vector<float> L ((size_t) n, 0.0f), R ((size_t) n, 0.0f);
        c.trigger (false);
        c.render (L.data(), R.data(), 0, n);
        float peak = 0.0f, early = 0.0f, late = 0.0f, diff = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            peak = std::max (peak, std::abs (L[(size_t) i]));
            if (i < (int) (sr * 0.02)) early += L[(size_t) i] * L[(size_t) i];
            if (i > (int) (sr * 0.15) && i < (int) (sr * 0.17)) late += L[(size_t) i] * L[(size_t) i];
            if (i > 0) diff = std::max (diff, std::abs (L[(size_t) i] - L[(size_t) i - 1]));
        }
        // vox2midi's click: quiet (peak ~0.1), dry, gone in 40 ms.
        float tail = 0.0f;
        for (int i = (int) (sr * 0.045); i < n; ++i) tail = std::max (tail, std::abs (L[(size_t) i]));
        check (std::abs (L[0]) < 0.01f && peak > 0.05f && peak < 0.25f && late < early * 0.01f && tail == 0.0f && diff < 0.12f && ! c.isActive(),
               "metronome: vox2midi's dry wooden tick, starts softly, peaks at " + std::to_string (peak) + ", dies away, no sharp edges (max step "
                   + std::to_string (diff) + ")");
        writeStereoWav24 ("metronome_click.wav", L.data(), R.data(), n, (int) sr);
    }
}


int main (int argc, char** argv)
{
    const double sr = argc > 1 ? std::atof (argv[1]) : 48000.0;
    std::printf ("Sourceweaver offline render test @ %.0f Hz\n", sr);

    testTiming (sr, 120.0f, "1/16");
    testTiming (sr, 97.3f, "1/16");
    testTiming (sr, 333.0f, "1/32T");
    testTiming (44100.0, 61.0f, "1/8D");
    testBeatAndBlockSizes (sr);
    testStress (sr);
    testClicks (sr);
    testPitch (sr);
    testSampleSwap (sr);
    testAuditionAndVoices (sr);
    testPatternState();

    std::printf ("Phase 2\n");
    testProbability (sr);
    testRepeat (sr);
    testStretchTape (sr);
    testIndependent (sr);
    testLoop (sr);
    testVoiceModes (sr);
    testTrimFadesGain (sr);
    testPhase2BlockSizes (sr);
    testStretchPool (sr);

    std::printf ("Phase 4\n");
    testPatternLength (sr);
    testQuarterLength (sr);
    testPatternSwitch (sr);
    testHostSync (sr);

    std::printf ("Phase 6\n");
    testMidiRecord (sr);

    std::printf ("MIDI sequencer\n");
    testMidiOut (sr);

    std::printf ("Step lengths and slices\n");
    testStepLengths (sr);

    std::printf ("Performance\n");
    testPerformance (sr);

    std::printf ("Loop start\n");
    testLoopStart (sr);

    std::printf ("Sub-steps\n");
    testSubSteps (sr);
    testSubHitsContinue (sr);

    std::printf ("Metronome\n");
    testMetronome (sr);

    std::printf (failures == 0 ? "ALL CHECKS PASSED\n" : "%d CHECK(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
