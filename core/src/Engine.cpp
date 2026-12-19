#include "source/Engine.h"
#include "source/Timing.h"

#include "signalsmith-stretch.h"

#include <algorithm>
#include <cmath>

namespace src
{
namespace
{
constexpr uint64_t kActiveBit = 1ull << 63;
// Bits: volume 0-10, pan 11-21, pitch 22-33, (34-37 unused), chance 38-44, timing 45-49, length 50-55, slice 56-62, on 63.
// The sub-step hits and the length's extra eighth live in a second, 16-bit word per cell (Pattern::packExtra).
constexpr double   kQ = 2046.0;                // 11-bit volume / pan (even, so pan 0 lands on an exact code)
constexpr double   kQPitch = 4032.0;           // 12-bit pitch: 84 codes per semitone, whole and half semitones exact
constexpr int      kPanShift = 11, kPitchShift = 22;

constexpr int      kProbShift = 38;            // 7 bits: probability 0..100 %
constexpr int      kTimingShift = 45;          // 5 bits: 0 = grid, 1..31 = note-length index + 1
constexpr int      kLengthShift = 50;          // 6 bits: 0 = one cell, else the length in quarter cells (1..63)
constexpr int      kSliceShift = 56;           // 7 bits: 0 = own column, else slice index + 1

constexpr float kAntiClickInSeconds  = 0.0005f;  // minimum fade on every voice start
constexpr float kAntiClickOutSeconds = 0.002f;   // minimum fade when a sample runs out
constexpr float kChokeSeconds     = 0.003f;      // a new note cutting an older one in the row
constexpr float kMinGateRelease   = 0.003f;      // shortest release when a loop's note ends
constexpr float kStopSeconds      = 0.010f;      // pressing Stop
constexpr float kStaleSeconds     = 0.003f;      // slot replaced while a voice was playing
constexpr float kLoopXfadeSeconds = 0.005f;      // crossfade at the loop point
constexpr float kAuditionGateSeconds = 2.0f;     // how long a looped sound previews
constexpr float kLimiterThreshold = 0.95f;
constexpr int   kAuditionGroup    = kNumRows;    // auditions choke each other, not the rows
constexpr double kEps = 1.0e-6;

constexpr int kStretchChunk = 128;               // stretch voices render in fixed chunks
constexpr int kStretchMaxInput = 32768;          // input frames per stretcher call (pre-roll included)

uint64_t quantise (double x01, double q = kQ) { return (uint64_t) std::lround (std::clamp (x01, 0.0, 1.0) * q); }
double   unquantise (uint64_t v, double q = kQ) { return (double) v / q; }

template <typename T> T clampT (T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }

inline float readCubic (const float* d, long long n, double pos) noexcept
{
    const long long i = (long long) std::floor (pos);
    const float f = (float) (pos - (double) i);
    float xm1, x0, x1, x2;
    if (i >= 1 && i + 2 < n)
    {
        xm1 = d[i - 1]; x0 = d[i]; x1 = d[i + 1]; x2 = d[i + 2];
    }
    else
    {
        auto at = [d, n] (long long k) { return (k >= 0 && k < n) ? d[k] : 0.0f; };
        xm1 = at (i - 1); x0 = at (i); x1 = at (i + 1); x2 = at (i + 2);
    }
    const float c1 = 0.5f * (x1 - xm1);
    const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
    const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
    return ((c3 * f + c2) * f + c1) * f + x0;
}
} // namespace

//==============================================================================
struct Engine::StretchSlot
{
    explicit StretchSlot (long seed) : stretcher (seed) {}

    signalsmith::stretch::SignalsmithStretch<float> stretcher;
    std::vector<float> in[2];
    float out[2][kStretchChunk] {};
    int outRead = kStretchChunk;
    bool inUse = false;
};

//==============================================================================
Pattern::Pattern()
{
    for (auto& c : cells) c.store (0);
    for (auto& x : extra) x.store (0);
}

uint64_t Pattern::pack (const CellValue& v)
{
    const uint64_t vol    = quantise (v.volume);
    const uint64_t pan    = quantise ((v.pan + 1.0) * 0.5);
    const uint64_t pitch  = quantise ((v.pitch - kMinPitch) / (kMaxPitch - kMinPitch), kQPitch);
    const uint64_t prob   = (uint64_t) std::lround (std::clamp (v.probability, 0.0f, 1.0f) * 100.0f);
    const int      tIndex = (v.timing >= 0 && v.timing < getNumNoteLengths() && v.timing < 31) ? v.timing + 1 : 0;
    const int      l24 = (int) std::lround (std::clamp (v.length, kMinCellLength, kMaxCellLength) * 24.0f);
    const int      quarters = l24 / 6;   // the rest (1/24 steps) is in packExtra
    const uint64_t lCode = (quarters == 4 && l24 % 6 == 0) ? 0 : (uint64_t) quarters;
    return (v.active ? kActiveBit : 0) | vol | (pan << kPanShift) | (pitch << kPitchShift)
         | (prob << kProbShift) | ((uint64_t) tIndex << kTimingShift) | (lCode << kLengthShift)
         | ((uint64_t) (v.slice >= 0 && v.slice < kNumSteps ? v.slice + 1 : 0) << kSliceShift);
}

CellValue Pattern::unpack (uint64_t b)
{
    CellValue v;
    v.active = (b & kActiveBit) != 0;
    v.volume = (float) unquantise (b & 0x7ff);
    v.pan    = (float) (unquantise ((b >> kPanShift) & 0x7ff) * 2.0 - 1.0);
    v.pitch  = (float) (kMinPitch + unquantise ((b >> kPitchShift) & 0xfff, kQPitch) * (kMaxPitch - kMinPitch));
    v.probability = (float) std::min<uint64_t> (100, (b >> kProbShift) & 0x7f) / 100.0f;
    v.timing = (int) ((b >> kTimingShift) & 0x1f) - 1;
    const auto lCode = (b >> kLengthShift) & 0x3f;
    v.length = lCode == 0 ? 1.0f : (float) lCode * 0.25f;
    v.slice = (int) ((b >> kSliceShift) & 0x7f) - 1;
    return v;
}

uint32_t Pattern::packExtra (const CellValue& v)
{
    const int l24 = (int) std::lround (std::clamp (v.length, kMinCellLength, kMaxCellLength) * 24.0f);
    return (uint32_t) (v.hits & kAllHits) | ((uint32_t) (l24 % 6) << 24);
}

CellValue Pattern::unpack (uint64_t b, uint32_t x)
{
    CellValue v = unpack (b);
    v.hits = (int) (x & (uint32_t) kAllHits);
    if (const int fine = (int) ((x >> 24) & 7); fine != 0)
        v.length = (float) ((double) ((b >> kLengthShift) & 0x3f) * 0.25 + fine / 24.0);
    return v;
}

CellValue Pattern::get (int row, int step) const
{
    if (row < 0 || row >= kNumRows || step < 0 || step >= kNumSteps) return {};
    const auto i = (size_t) (row * kNumSteps + step);
    return unpack (cells[i].load (std::memory_order_relaxed), extra[i].load (std::memory_order_relaxed));
}

void Pattern::set (int row, int step, const CellValue& v)
{
    if (row < 0 || row >= kNumRows || step < 0 || step >= kNumSteps) return;
    extra[(size_t) (row * kNumSteps + step)].store (packExtra (v), std::memory_order_relaxed);
    cells[(size_t) (row * kNumSteps + step)].store (pack (v), std::memory_order_relaxed);
}

void Pattern::clear()
{
    for (auto& c : cells) c.store (0, std::memory_order_relaxed);
    for (auto& x : extra) x.store (0, std::memory_order_relaxed);
}

Pattern::State Pattern::capture() const
{
    State s;
    for (size_t i = 0; i < cells.size(); ++i) s.cells[i] = cells[i].load (std::memory_order_relaxed);
    for (size_t i = 0; i < extra.size(); ++i) s.extra[i] = extra[i].load (std::memory_order_relaxed);
    return s;
}

void Pattern::restore (const State& s)
{
    for (size_t i = 0; i < cells.size(); ++i) cells[i].store (s.cells[i], std::memory_order_relaxed);
    for (size_t i = 0; i < extra.size(); ++i) extra[i].store (s.extra[i], std::memory_order_relaxed);
}

//==============================================================================
Engine::Engine()
{
    for (auto& s : slots) s.store (nullptr);
    for (int p = 0; p < kNumPatterns; ++p)
    {
        patTempo[(size_t) p].store (kDefaultTempo);
        patQuantize[(size_t) p].store (getDefaultQuantizeIndex());
        patLength[(size_t) p].store (kDefaultSteps);
        patQuarters[(size_t) p].store (kDefaultSteps * 4);
        patLoopStart[(size_t) p].store (0);
    }
    for (int r = 0; r < kNumRows; ++r)
        rowMidi[(size_t) r].note.store (36 + r);   // like MIDI in "by note": C1 = row 1
    prepare (48000.0, 512);
}

Engine::~Engine()
{
    for (auto& s : slots)
        delete s.exchange (nullptr);
}

void Engine::prepare (double newSampleRate, int)
{
    sampleRate = newSampleRate > 0 ? newSampleRate : 48000.0;
    const float sr = (float) sampleRate;
    antiClickInSamples  = std::max (1.0f, kAntiClickInSeconds * sr);
    antiClickOutSamples = std::max (1.0f, kAntiClickOutSeconds * sr);
    masterCoeff    = std::exp (-1.0f / (0.02f * sr));     // ~20 ms volume smoothing
    limiterRelease = std::exp (-1.0f / (0.15f * sr));     // 150 ms limiter release
    slotGainStep   = 1.0f / (0.02f * sr);                 // per-sound gain glides over ~20 ms
    smoothedMaster = masterVolume.load();
    limiterEnv = 0.0f;
    for (auto& v : voices) v = Voice {};
    for (auto& r : ratchets) r = Ratchet {};
    for (auto& h : held) h = HeldNote {};
    numMidiOut = 0;
    heldMidiPublic.store (0);
    wasPlaying = false;
    wasFollowing = false;
    running.store (false);
    column = -1;
    playIdx = selectedPattern.load();
    playingPatternPublic.store (playIdx);
    playheadColumn.store (-1);
    lastSamplesPerStep = 0.0;
    rng = randomSeed;

    if (bothL.empty()) { bothL.assign (2048, 0.0f); bothR.assign (2048, 0.0f); }
    stretchLimit = sampleRate > 50000.0 ? kMaxStretchVoices / 2 : kMaxStretchVoices;
    // Time-stretchers for Independent mode (all memory is reserved here, not on the audio thread).
    if (stretchers.empty())
        for (int i = 0; i < kMaxStretchVoices; ++i)
            stretchers.push_back (std::make_unique<StretchSlot> (1234 + i));
    for (auto& s : stretchers)
    {
        // Signalsmith's "cheaper" preset (100 ms blocks, 40 ms hops): about half the work of 80/20 ms,
        // so 24 Independent voices stay comfortably real-time even at 96 kHz.
        s->stretcher.configure (2, (int) (sampleRate * 0.10), (int) (sampleRate * 0.04));
        for (auto& ch : s->in) ch.assign ((size_t) kStretchMaxInput, 0.0f);
        s->outRead = kStretchChunk;
        s->inUse = false;
    }
}

void Engine::setTempo (int p, float bpm)
{
    patTempo[(size_t) clampIndex (p)].store (clampT (bpm, kMinTempo, kMaxTempo));
}

void Engine::setQuantizeIndex (int p, int index)
{
    patQuantize[(size_t) clampIndex (p)].store (clampT (index, 0, getNumNoteLengths() - 1));
}

void Engine::setLoopStart (int p, int step)
{
    patLoopStart[(size_t) clampIndex (p)].store (clampT (step, 0, kNumSteps - 1));
}

int Engine::getLoopStart (int p) const
{
    const auto i = (size_t) clampIndex (p);
    const int len = std::max (1, patLength[i].load (std::memory_order_relaxed));
    return clampT (patLoopStart[i].load (std::memory_order_relaxed), 0, len - 1);
}

void Engine::setPatternLength (int p, int steps)
{
    setPatternQuarters (p, 4 * clampT (steps, 1, kNumSteps));
}

void Engine::setPatternQuarters (int p, int quarters)
{
    const auto i = (size_t) clampIndex (p);
    const int q = clampT (quarters, 1, 4 * kNumSteps);
    patQuarters[i].store (q);
    patLength[i].store ((q + 3) / 4);
}

double Engine::stepFraction (int col) const noexcept
{
    const int q = patQuarters[(size_t) playIdx].load (std::memory_order_relaxed);
    const int rest = q % 4;
    return (rest != 0 && col == (q + 3) / 4 - 1) ? (double) rest / 4.0 : 1.0;
}

void Engine::selectPattern (int index)
{
    selectedPattern.store (clampIndex (index));
}

double Engine::getSamplesForNoteLength (int index) const
{
    return sampleRate * 60.0 / (double) getTempo() * getNoteLength (index).beats;
}

double Engine::getSamplesPerStep() const
{
    return getSamplesForNoteLength (getQuantizeIndex());
}

double Engine::playingSamplesPerStep() const noexcept
{
    const double beats = getNoteLength (patQuantize[(size_t) playIdx].load (std::memory_order_relaxed)).beats;
    return std::max (1.0, sampleRate * 60.0 / effectiveTempo * beats);
}

//==============================================================================
void Engine::setSlotSettings (int slot, const SlotSettings& s)
{
    if (slot < 0 || slot >= kNumSlots) return;
    auto& a = slotSettings[(size_t) slot];
    const float start = clampT (s.start, 0.0f, 0.999f);
    a.loop.store (s.loop);
    a.pitchMode.store ((int) s.pitchMode);
    a.voiceMode.store ((int) s.voiceMode);
    a.overlapVoices.store (clampT (s.overlapVoices, 1, kMaxOverlapVoices));
    a.fadeInMs.store (clampT (s.fadeInMs, 0.0f, kMaxFadeMs));
    a.fadeOutMs.store (clampT (s.fadeOutMs, 0.0f, kMaxFadeMs));
    a.start.store (start);
    a.end.store (clampT (s.end, start + 0.001f, 1.0f));
    a.gainDb.store (clampT (s.gainDb, kMinGainDb, kMaxGainDb));
    a.slices.store (clampT (s.slices, 0, kNumSteps));
    a.subHitsContinue.store (s.subHitsContinue);
    a.fxRoute.store (clampT (s.fxRoute, 0, (int) fxRouteCount - 1));
}

SlotSettings Engine::getSlotSettings (int slot) const
{
    SlotSettings s;
    if (slot < 0 || slot >= kNumSlots) return s;
    const auto& a = slotSettings[(size_t) slot];
    s.loop = a.loop.load();
    s.pitchMode = (PitchMode) a.pitchMode.load();
    s.voiceMode = (VoiceMode) a.voiceMode.load();
    s.overlapVoices = a.overlapVoices.load();
    s.fadeInMs = a.fadeInMs.load();
    s.fadeOutMs = a.fadeOutMs.load();
    s.start = a.start.load();
    s.end = a.end.load();
    s.gainDb = a.gainDb.load();
    s.slices = a.slices.load();
    s.subHitsContinue = a.subHitsContinue.load();
    s.fxRoute = a.fxRoute.load();
    return s;
}

void Engine::setSample (int slot, std::unique_ptr<SampleData> data)
{
    if (slot < 0 || slot >= kNumSlots) return;
    const SampleData* old = slots[(size_t) slot].exchange (data.release(), std::memory_order_acq_rel);
    if (old != nullptr)
    {
        // Publish the swap; the audio thread acknowledges this epoch only once no voice
        // references any sample that is no longer in its slot.
        const uint64_t e = swapEpoch.fetch_add (1, std::memory_order_acq_rel) + 1;
        retired.push_back ({ std::unique_ptr<SampleData> (const_cast<SampleData*> (old)), e });
    }
}

const SampleData* Engine::getSample (int slot) const
{
    if (slot < 0 || slot >= kNumSlots) return nullptr;
    return slots[(size_t) slot].load (std::memory_order_acquire);
}

void Engine::collectGarbage()
{
    const uint64_t acked = ackEpoch.load (std::memory_order_acquire);
    retired.erase (std::remove_if (retired.begin(), retired.end(),
                                   [acked] (const Retired& r) { return r.epoch <= acked; }),
                   retired.end());
}

void Engine::audition (int slot, float volume, float pan, float pitch)
{
    const int w = fifoWrite.load (std::memory_order_relaxed);
    const int next = (w + 1) % kFifoSize;
    if (next == fifoRead.load (std::memory_order_acquire)) return;   // full: drop it
    fifo[(size_t) w] = { slot, volume, pan, pitch };
    fifoWrite.store (next, std::memory_order_release);
}

//==============================================================================
void Engine::playNote (int slot, const CellValue& cell) noexcept
{
    if (slot < 0 || slot >= kNumSlots) return;
    const double sps = wasPlaying ? playingSamplesPerStep() : sampleRate * 0.125;
    triggerCell (slot, cell, 1.0, (long long) std::ceil (sps));
}

int Engine::recordNote (int row, const CellValue& cell, CellValue* previous) noexcept
{
    if (row < 0 || row >= kNumRows || ! wasPlaying || column < 0) return -1;
    // Round to the nearest step: late in a step = the next one (then skip it once, it was heard live).
    const double sps = playingSamplesPerStep();
    int col = column;
    const bool early = samplesToNextStep < sps * 0.5;
    if (early)
    {
        col = column + 1;
        if (col >= patLength[(size_t) playIdx].load (std::memory_order_relaxed)) col = getLoopStart (playIdx);
    }
    CellValue c = cell;
    c.active = true;
    if (previous != nullptr) *previous = patterns[(size_t) playIdx].get (row, col);
    patterns[(size_t) playIdx].set (row, col, c);
    skipColumn[(size_t) row] = early ? col : -1;
    return col;
}

//==============================================================================
float Engine::nextRandom01() noexcept
{
    // xorshift64*: fast, allocation-free, and repeatable from the seed.
    rng ^= rng >> 12; rng ^= rng << 25; rng ^= rng >> 27;
    return (float) ((rng * 0x2545F4914F6CDD1Dull) >> 40) / (float) (1ull << 24);
}

void Engine::freeVoice (Voice& v) noexcept
{
    if (v.stretch >= 0)
    {
        stretchers[(size_t) v.stretch]->inUse = false;
        v.stretch = -1;
    }
    v.sample = nullptr;
}

Engine::Voice* Engine::allocateVoice() noexcept
{
    for (auto& v : voices)
        if (v.sample == nullptr) return &v;

    // Pool full: steal the quietest fading voice, otherwise the oldest one.
    Voice* best = nullptr;
    for (auto& v : voices)
        if (v.releasing && (best == nullptr || v.env < best->env)) best = &v;
    if (best == nullptr)
        for (auto& v : voices)
            if (best == nullptr || v.order < best->order) best = &v;
    if (best != nullptr) freeVoice (*best);
    return best;
}

int Engine::allocateStretcher() noexcept
{
    // Each time-stretcher costs twice as much at 88.2/96 kHz, so fewer run at once there (others use Tape).
    int busy = 0;
    for (const auto& s : stretchers) busy += s->inUse ? 1 : 0;
    if (busy >= stretchLimit) return -1;
    for (size_t i = 0; i < stretchers.size(); ++i)
        if (! stretchers[i]->inUse) { stretchers[i]->inUse = true; return (int) i; }
    return -1;
}

void Engine::releaseVoiceSteps (Voice& v, float step) noexcept
{
    if (! v.releasing || step > v.releaseStep)
    {
        v.releasing = true;
        v.releaseStep = step;
    }
}

void Engine::releaseVoice (Voice& v, float seconds) noexcept
{
    releaseVoiceSteps (v, 1.0f / std::max (1.0f, seconds * (float) sampleRate));
}

void Engine::makeRoomInGroup (int group, int keep) noexcept
{
    // Release the oldest still-sounding voices of this row until only `keep` are left.
    for (;;)
    {
        int count = 0;
        Voice* oldest = nullptr;
        for (auto& v : voices)
            if (v.sample != nullptr && v.chokeGroup == group && ! v.releasing)
            {
                ++count;
                if (oldest == nullptr || v.order < oldest->order) oldest = &v;
            }
        if (count <= keep || oldest == nullptr) return;
        releaseVoice (*oldest, kChokeSeconds);
    }
}

//==============================================================================
void Engine::startVoice (int slot, int chokeGroup, const CellValue& cell, double stretchFactor, long long gate,
                         bool gateOneShots, double offsetSamples) noexcept
{
    const SampleData* s = slots[(size_t) slot].load (std::memory_order_acquire);
    if (s == nullptr || s->numFrames < 2) return;
    const SlotSettings set = getSlotSettings (slot);

    if (chokeGroup == kAuditionGroup || set.voiceMode == VoiceMode::cut)
        makeRoomInGroup (chokeGroup, 0);
    else
        makeRoomInGroup (chokeGroup, set.overlapVoices - 1);

    const double frames = (double) s->numFrames;
    double rs = std::floor (set.start * frames);
    double re = std::floor (set.end * frames);
    if (set.slices > 0 && chokeGroup != kAuditionGroup)
    {
        // A sliced row (recorded into itself): each step plays its own slice of the take.
        const int k = std::max (0, cell.slice) % set.slices;
        const double sliceLen = (re - rs) / (double) set.slices;
        rs = std::floor (rs + sliceLen * k);
        re = std::floor (rs + sliceLen);
    }
    if (re - rs < 4.0) re = std::min (frames, rs + 4.0);
    if (re - rs < 4.0) rs = std::max (0.0, re - 4.0);

    const float amp   = cell.volume * cell.volume;                // gentle, musical volume curve
    const float theta = (clampT (cell.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * 3.14159265f;
    const float norm  = 1.41421356f;                              // centre = unity per side
    const float sr    = (float) sampleRate;
    const double srcRatio = s->sampleRate / sampleRate;
    const double pitchFactor = std::pow (2.0, (double) clampT (cell.pitch, kMinPitch, kMaxPitch) / 12.0);
    stretchFactor = std::max (1.0e-3, stretchFactor);
    const double inc = srcRatio * pitchFactor / stretchFactor;
    const double loopXfade = set.loop ? std::min ((double) kLoopXfadeSeconds * s->sampleRate, (re - rs) * 0.25) : 0.0;

    // Sub-steps in Continue mode: start where the sound would be by now (a loop wraps; a one-shot that
    // would already have ended stays silent).
    double startPos = rs;
    if (offsetSamples > 0.0)
    {
        const bool independentPitch = set.pitchMode == PitchMode::independent;
        startPos = rs + offsetSamples * (independentPitch ? srcRatio / stretchFactor : inc);
        if (startPos >= re)
        {
            if (! set.loop) return;
            const double period = std::max (1.0, re - rs - loopXfade);
            startPos -= period * std::floor ((startPos - re) / period + 1.0);
        }
    }

    Voice* v = allocateVoice();
    if (v == nullptr) return;

    v->sample = s;
    v->slot = slot;
    v->chokeGroup = chokeGroup;
    v->order = ++voiceCounter;
    v->regionStart = rs;
    v->regionEnd = re;
    v->loop = set.loop;
    v->loopXfade = loopXfade;
    v->gainL = amp * std::cos (theta) * norm;
    v->gainR = amp * std::sin (theta) * norm;
    v->slotGain = dbToGain (set.gainDb);
    v->env = 0.0f;
    v->fadeInStep = 1.0f / std::max (antiClickInSamples, set.fadeInMs * 0.001f * sr);
    v->endFadeSamples = std::max (antiClickOutSamples, set.fadeOutMs * 0.001f * sr);
    v->releaseOnGateStep = 1.0f / std::max (kMinGateRelease * sr, set.fadeOutMs * 0.001f * sr);
    v->releasing = false;
    v->releaseStep = 0.0f;
    // Loops always end with their step; a one-shot only when its step was made shorter than a cell.
    v->gateRemaining = (set.loop || gateOneShots) ? std::max<long long> (1, gate) : -1;
    v->stretch = -1;
    v->pos = startPos;
    v->inc = inc;

    if (set.pitchMode == PitchMode::independent)
    {
        const int idx = allocateStretcher();
        if (idx >= 0)
        {
            // The stretcher runs at the engine rate, so a different file rate is corrected
            // inside the transpose factor; the time-stretch comes from the input rate.
            auto& st = *stretchers[(size_t) idx];
            v->stretch = idx;
            v->inRate = srcRatio / stretchFactor;
            v->inAcc = 0.0;
            v->inPos = (long long) startPos;
            v->tailRemaining = -1;
            v->inFadeLen = (float) std::max (1.0, (double) v->endFadeSamples * v->inRate);
            st.stretcher.setTransposeFactor ((float) (srcRatio * pitchFactor));

            const int preRoll = std::min (kStretchMaxInput, st.stretcher.outputSeekLength ((float) v->inRate));
            v->stretchLag = (long long) std::ceil (preRoll / v->inRate);
            fillStretchInput (*v, st, preRoll);
            float* ins[2] = { st.in[0].data(), st.in[1].data() };
            st.stretcher.outputSeek (ins, preRoll);
            st.outRead = kStretchChunk;
        }
    }
}

void Engine::triggerCell (int row, const CellValue& c, double stretchFactor, long long gate, bool gateOneShots,
                          double offsetSamples) noexcept
{
    if (rowPlaysSample (row)) startVoice (row, row, c, stretchFactor, gate, gateOneShots, offsetSamples);
    if (rowSendsMidi (row))   startMidiNote (row, c, gate);
}

//==============================================================================
void Engine::setRowMidi (int row, const RowMidi& m)
{
    if (row < 0 || row >= kNumRows) return;
    auto& a = rowMidi[(size_t) row];
    a.output.store (clampT ((int) m.output, 0, 3));
    a.channel.store (clampT (m.channel, 1, 16));
    a.note.store (clampT (m.note, 0, 127));
    a.length.store (clampT (m.length, 0.05f, 1.0f));
}

RowMidi Engine::getRowMidi (int row) const
{
    RowMidi m;
    if (row < 0 || row >= kNumRows) return m;
    const auto& a = rowMidi[(size_t) row];
    m.output = (RowOutput) a.output.load (std::memory_order_relaxed);
    m.channel = a.channel.load (std::memory_order_relaxed);
    m.note = a.note.load (std::memory_order_relaxed);
    m.length = a.length.load (std::memory_order_relaxed);
    return m;
}

bool Engine::rowSendsMidi (int row) const
{
    if (row < 0 || row >= kNumRows) return false;
    const auto o = (RowOutput) rowMidi[(size_t) row].output.load (std::memory_order_relaxed);
    if (o == RowOutput::automatic) return slots[(size_t) row].load (std::memory_order_acquire) == nullptr;
    return o == RowOutput::midi || o == RowOutput::both;
}

bool Engine::rowPlaysSample (int row) const
{
    if (row < 0 || row >= kNumRows) return false;
    const auto o = (RowOutput) rowMidi[(size_t) row].output.load (std::memory_order_relaxed);
    return o == RowOutput::automatic || o == RowOutput::sample || o == RowOutput::both;
}

void Engine::addMidi (uint8_t status, uint8_t d1, uint8_t d2) noexcept
{
    if (midiOutDone) { numMidiOut = 0; midiOutDone = false; }   // the last block's events were already taken
    if (numMidiOut >= kMaxMidiOutEvents) return;
    midiOut[(size_t) numMidiOut++] = { segmentOffset, status, d1, d2 };
}

void Engine::endMidiNote (HeldNote& h) noexcept
{
    if (! h.on) return;
    addMidi ((uint8_t) (0x80 | h.channel), h.note, 0);
    h.on = false;
}

void Engine::endAllMidiNotes() noexcept
{
    for (auto& h : held) endMidiNote (h);
}

void Engine::endDueMidiNotes() noexcept
{
    for (auto& h : held)
        if (h.on && h.remaining <= 0) endMidiNote (h);
}

void Engine::startMidiNote (int row, const CellValue& c, long long gate) noexcept
{
    const RowMidi m = getRowMidi (row);
    const auto channel = (uint8_t) (m.channel - 1);
    const auto note = (uint8_t) clampT (m.note + (int) std::lround (c.pitch), 0, 127);
    const auto vel = (uint8_t) clampT ((int) std::lround (c.volume * 127.0f), 1, 127);
    const bool cut = slotSettings[(size_t) row].voiceMode.load (std::memory_order_relaxed) == (int) VoiceMode::cut;

    HeldNote* freeSlot = nullptr;
    HeldNote* shortest = nullptr;
    for (auto& h : held)
    {
        // A new step ends its row's last note (Cut), and the same note on the same channel always restarts.
        if (h.on && ((cut && h.row == row) || (h.channel == channel && h.note == note))) endMidiNote (h);
        if (! h.on) { if (freeSlot == nullptr) freeSlot = &h; }
        else if (shortest == nullptr || h.remaining < shortest->remaining) shortest = &h;
    }
    if (freeSlot == nullptr) { endMidiNote (*shortest); freeSlot = shortest; }

    // The step's pan axis is the mod wheel (CC 1) for MIDI rows: sent before the note, when it changes.
    const int mod = clampT ((int) std::lround ((c.pan + 1.0f) * 63.5f), 0, 127);
    if (lastModWheel[channel] != mod)
    {
        addMidi ((uint8_t) (0xB0 | channel), 1, (uint8_t) mod);
        lastModWheel[channel] = mod;
    }
    addMidi ((uint8_t) (0x90 | channel), note, vel);
    freeSlot->on = true;
    freeSlot->channel = channel;
    freeSlot->note = note;
    freeSlot->row = row;
    // The row's note length is the share of the last cell the note holds: a 2-cell step at 75 % lasts 1.75 cells.
    const double len = clampT ((double) c.length, (double) kMinCellLength, (double) kMaxCellLength);
    const double share = len > 1.0 ? (len - (1.0 - (double) m.length)) / len : (double) m.length;
    freeSlot->remaining = std::max<long long> (1, (long long) std::llround ((double) gate * share));
}

bool Engine::anyRowSolo() const
{
    for (const auto& s : rowSolo) if (s.load (std::memory_order_relaxed)) return true;
    return false;
}

bool Engine::rowAudible (int row) const
{
    if (row < 0 || row >= kNumRows || rowMute[(size_t) row].load (std::memory_order_relaxed)) return false;
    return rowSolo[(size_t) row].load (std::memory_order_relaxed) || ! anyRowSolo();
}

// Plays a repeat / sub-step hit that is due now and schedules the next one.
void Engine::fireRatchet (int row, Ratchet& r) noexcept
{
    // Sub-steps in Continue mode: each hit picks the sound up at its own time inside the step.
    const bool cont = r.quarterMask != 0 && slotSettings[(size_t) row].subHitsContinue.load (std::memory_order_relaxed);
    triggerCell (row, r.cell, r.stretch, r.gate, r.shortened, cont ? r.interval * r.quarter : 0.0);
    if (r.quarterMask != 0)
    {
        int next = r.quarter + 1;
        while (next < kSubSteps && ((r.quarterMask >> next) & 1) == 0) ++next;
        if (next >= kSubSteps) { r.active = false; return; }
        r.samplesUntil += r.interval * (next - r.quarter);
        r.quarter = next;
        return;
    }
    r.samplesUntil += r.interval;
    if (--r.remaining <= 0) r.active = false;
}

void Engine::fireColumn (int col, double sps) noexcept
{
    const bool soloing = anyRowSolo();
    playheadColumn.store (col, std::memory_order_relaxed);
    const double stepBeats = getNoteLength (patQuantize[(size_t) playIdx].load (std::memory_order_relaxed)).beats;
    const Pattern& pattern = patterns[(size_t) playIdx];

    for (int row = 0; row < kNumRows; ++row)
    {
        ratchets[(size_t) row].active = false;   // a new step always takes over its row

        CellValue c = pattern.get (row, col);
        if (! c.active) continue;
        if (rowMute[(size_t) row].load (std::memory_order_relaxed)
            || (soloing && ! rowSolo[(size_t) row].load (std::memory_order_relaxed))) continue;   // muted / not soloed
        if (c.slice < 0) c.slice = col;   // sliced rows: a step plays the slice of its own column
        if (skipColumn[(size_t) row] == col)
        {
            // Just recorded from MIDI a moment early (and already heard live): don't play it twice.
            skipColumn[(size_t) row] = -1;
            continue;
        }
        if (c.probability < 1.0f && nextRandom01() >= c.probability) continue;

        // The step's own length (dragged on the grid): longer = the sound is stretched to fill it,
        // shorter = it is cut off (no stretch). MIDI notes simply last that long.
        const double cellLen = clampT ((double) c.length, (double) kMinCellLength, (double) kMaxCellLength);
        const bool shortened = cellLen < 1.0 - 1.0e-6;
        const double lenStretch = shortened ? 1.0 : cellLen;

        if (const int mask = hitMask (c); mask != 0)
        {
            // Sub-steps: a hit at each chosen 24th of the column.
            const double quarter = sps / (double) kSubSteps;
            // Each hit is `length` long (it may reach past the column, like a long step: then it is stretched too).
            const double hitLen = cellLen;
            const long long gate = (long long) std::ceil (sps * hitLen);
            const bool hitShort = hitLen < 1.0 - 1.0e-6;
            CellValue one = c;
            one.hits = 0;
            int first = 0;
            while (((mask >> first) & 1) == 0) ++first;
            auto& r = ratchets[(size_t) row];
            r.cell = one;
            r.gate = gate;
            r.stretch = hitShort ? 1.0 : hitLen;
            r.shortened = hitShort;
            r.interval = quarter;
            r.remaining = 0;
            r.quarterMask = mask;
            r.quarter = first;
            r.samplesUntil = quarter * first;
            r.active = true;
            if (first == 0) fireRatchet (row, r);   // the first quarter plays now
            continue;
        }

        if (c.timing < 0)
        {
            triggerCell (row, c, lenStretch, (long long) std::ceil (sps * cellLen), shortened);
            continue;
        }

        const double ratio = getNoteLength (c.timing).beats / stepBeats;
        const double len = sps * ratio;
        if (ratio < 1.0 - 1.0e-9)
        {
            // Shorter than the grid: repeat inside the step (ratchet / beat repeat).
            const int hits = std::max (1, (int) std::floor (1.0 / ratio + 1.0e-9));
            CellValue one = c;
            one.length = 1.0f;   // repeats keep their own size
            triggerCell (row, one, 1.0, (long long) std::ceil (len));
            if (hits > 1)
            {
                auto& r = ratchets[(size_t) row];
                r = Ratchet {};
                r.active = true;
                r.samplesUntil = len;
                r.interval = len;
                r.remaining = hits - 1;
                r.cell = one;
                r.gate = (long long) std::ceil (len);
            }
        }
        else if (ratio > 1.0 + 1.0e-9)
        {
            // Longer than the grid: stretch the sound to match (tape slows down, independent keeps pitch).
            triggerCell (row, c, ratio * lenStretch, (long long) std::ceil (len * cellLen), shortened);
        }
        else
        {
            triggerCell (row, c, lenStretch, (long long) std::ceil (sps * cellLen), shortened);
        }
    }
}

//==============================================================================
float Engine::readRegion (const Voice& v, const float* data, double pos) const noexcept
{
    const long long n = v.sample->numFrames;
    if (v.loop && v.loopXfade > 0.0 && pos >= v.regionEnd - v.loopXfade)
    {
        const double into = pos - (v.regionEnd - v.loopXfade);
        const float t = (float) (into / v.loopXfade);
        return (1.0f - t) * readCubic (data, n, pos) + t * readCubic (data, n, v.regionStart + into);
    }
    return readCubic (data, n, pos);
}

void Engine::fillStretchInput (Voice& v, StretchSlot& s, int frames) noexcept
{
    const SampleData& smp = *v.sample;
    const float* dl = smp.left();
    const float* dr = smp.right();
    const long long rs = (long long) v.regionStart, re = (long long) v.regionEnd;
    const long long xf = (long long) v.loopXfade;
    const long long period = std::max<long long> (1, re - rs - xf);

    for (int i = 0; i < frames; ++i)
    {
        float l = 0.0f, r = 0.0f;
        if (v.loop)
        {
            l = readRegion (v, dl, (double) v.inPos);
            r = (dr == dl) ? l : readRegion (v, dr, (double) v.inPos);
            if (++v.inPos >= re) v.inPos -= period;
        }
        else
        {
            if (v.inPos < re)
            {
                const float g = std::min (1.0f, (float) (re - v.inPos) / v.inFadeLen);
                l = dl[v.inPos] * g;
                r = dr[v.inPos] * g;
            }
            ++v.inPos;
        }
        s.in[0][(size_t) i] = l;
        s.in[1][(size_t) i] = r;
    }
}

void Engine::renderTapeVoice (Voice& v, float* L, float* R, int n) noexcept
{
    const float* dl = v.sample->left();
    const float* dr = v.sample->right();
    const double period = std::max (1.0, v.regionEnd - v.regionStart - v.loopXfade);
    const float target = dbToGain (slotSettings[(size_t) v.slot].gainDb.load (std::memory_order_relaxed));

    for (int i = 0; i < n; ++i)
    {
        if (! v.loop && v.pos >= v.regionEnd) { freeVoice (v); return; }

        if (v.gateRemaining > 0 && --v.gateRemaining == 0) releaseVoiceSteps (v, v.releaseOnGateStep);
        if (v.releasing)
        {
            v.env -= v.releaseStep;
            if (v.env <= 0.0f) { freeVoice (v); return; }
        }
        else if (v.env < 1.0f)
        {
            v.env = std::min (1.0f, v.env + v.fadeInStep);
        }
        v.slotGain += clampT (target - v.slotGain, -slotGainStep, slotGainStep);

        float endGain = 1.0f;
        if (! v.loop)
        {
            const float remaining = (float) ((v.regionEnd - v.pos) / v.inc);
            if (remaining < v.endFadeSamples) endGain = remaining / v.endFadeSamples;
        }
        const float g = v.env * endGain * v.slotGain;

        const float sl = readRegion (v, dl, v.pos);
        const float sr = (dr == dl) ? sl : readRegion (v, dr, v.pos);
        L[i] += sl * v.gainL * g;
        R[i] += sr * v.gainR * g;

        v.pos += v.inc;
        if (v.loop)
            while (v.pos >= v.regionEnd) v.pos -= period;
    }
}

void Engine::renderStretchVoice (Voice& v, float* L, float* R, int n) noexcept
{
    auto& s = *stretchers[(size_t) v.stretch];
    const float target = dbToGain (slotSettings[(size_t) v.slot].gainDb.load (std::memory_order_relaxed));

    for (int i = 0; i < n; ++i)
    {
        if (s.outRead >= kStretchChunk)
        {
            // Generate the next fixed-size chunk, so the result never depends on the host's block size.
            if (v.tailRemaining == 0) { freeVoice (v); return; }
            v.inAcc += kStretchChunk * v.inRate;
            const int nIn = std::min (kStretchMaxInput, (int) v.inAcc);
            v.inAcc -= nIn;
            fillStretchInput (v, s, nIn);
            float* ins[2]  = { s.in[0].data(), s.in[1].data() };
            float* outs[2] = { s.out[0], s.out[1] };
            s.stretcher.process (ins, nIn, outs, kStretchChunk);
            s.outRead = 0;

            // The stretcher reads ahead of what it plays by the pre-roll, so once the input has
            // run out there is still that much (in output time) to come.
            if (! v.loop && v.tailRemaining < 0 && (double) v.inPos >= v.regionEnd)
                v.tailRemaining = v.stretchLag + 2 * kStretchChunk;
            if (v.tailRemaining > 0)
                v.tailRemaining = std::max<long long> (0, v.tailRemaining - kStretchChunk);
        }

        if (v.gateRemaining > 0 && --v.gateRemaining == 0) releaseVoiceSteps (v, v.releaseOnGateStep);
        if (v.releasing)
        {
            v.env -= v.releaseStep;
            if (v.env <= 0.0f) { freeVoice (v); return; }
        }
        else if (v.env < 1.0f)
        {
            v.env = std::min (1.0f, v.env + v.fadeInStep);
        }
        v.slotGain += clampT (target - v.slotGain, -slotGainStep, slotGainStep);

        const float g = v.env * v.slotGain;
        L[i] += s.out[0][s.outRead] * v.gainL * g;
        R[i] += s.out[1][s.outRead] * v.gainR * g;
        ++s.outRead;
    }
}

void Engine::renderVoices (float* L, float* R, int n, int at) noexcept
{
    auto render = [this] (Voice& v, float* l, float* r, int len)
    {
        if (v.stretch >= 0) renderStretchVoice (v, l, r, len);
        else                renderTapeVoice (v, l, r, len);
    };
    for (auto& v : voices)
    {
        if (v.sample == nullptr) continue;
        const int route = (! sending || v.chokeGroup == kAuditionGroup || v.slot < 0 || v.slot >= kNumSlots)
                              ? (int) fxRouteDry : slotSettings[(size_t) v.slot].fxRoute.load (std::memory_order_relaxed);
        if (route == fxRoute1 || route == fxRoute2)
            render (v, sendL[route] + at, sendR[route] + at, n);
        else if (route == fxRouteBoth)
        {
            // Rendered once, then half into each Recursive (both untouched = the row at its own level).
            const int chunk = (int) bothL.size();
            for (int pos = 0; pos < n; pos += chunk)
            {
                const int len = std::min (chunk, n - pos);
                std::fill (bothL.begin(), bothL.begin() + len, 0.0f);
                std::fill (bothR.begin(), bothR.begin() + len, 0.0f);
                render (v, bothL.data(), bothR.data(), len);
                for (int b = 0; b < 2; ++b)
                    for (int k = 0; k < len; ++k)
                    {
                        sendL[b][at + pos + k] += 0.5f * bothL[(size_t) k];
                        sendR[b][at + pos + k] += 0.5f * bothR[(size_t) k];
                    }
            }
        }
        else
            render (v, L, R, n);
    }
}

void Engine::scanStaleVoices (uint64_t epochAtStart) noexcept
{
    bool anyStale = false;
    for (auto& v : voices)
    {
        if (v.sample == nullptr) continue;
        if (v.sample != slots[(size_t) v.slot].load (std::memory_order_acquire))
        {
            anyStale = true;
            releaseVoice (v, kStaleSeconds);
        }
    }
    if (! anyStale)
        ackEpoch.store (epochAtStart, std::memory_order_release);
}

void Engine::handleTransport (int numSamples) noexcept
{
    const bool sync = syncToHost.load (std::memory_order_relaxed) && host.valid;
    const bool follow = sync && host.playing;
    const bool play = follow || playingRequest.load (std::memory_order_relaxed);

    // With sync on, the DAW's tempo is used even when only the Play button runs the sequencer.
    effectiveTempo = sync ? clampT (host.bpm, 1.0, 999.0)
                          : (double) patTempo[(size_t) playIdx].load (std::memory_order_relaxed);

    if (play && ! wasPlaying)
    {
        playIdx = selectedPattern.load (std::memory_order_relaxed);
        if (! sync) effectiveTempo = (double) patTempo[(size_t) playIdx].load (std::memory_order_relaxed);
        column = getLoopStart (playIdx) - 1;
        samplesToNextStep = 0.0;   // fire the loop's first step on the very first sample
        for (auto& r : ratchets) r.active = false;
        skipColumn.fill (-1);
        freeBeats = passBeat = 0.0;
        clickBeat = 0.0;
        lastClickIndex = -1000000;
        lastQuantize = patQuantize[(size_t) playIdx].load (std::memory_order_relaxed);
    }
    else if (! play && wasPlaying)
    {
        for (auto& v : voices)
            if (v.sample != nullptr && v.chokeGroup != kAuditionGroup)
                releaseVoice (v, kStopSeconds);
        for (auto& r : ratchets) r.active = false;
        endAllMidiNotes();
        column = -1;
        playheadColumn.store (-1, std::memory_order_relaxed);
    }
    wasPlaying = play;

    // Following the DAW: line up with its position when it starts, or when it jumps (loops, locating).
    if (follow)
    {
        const bool jumped = std::abs (host.ppq - expectedPpq) > 1.0e-3;
        if (! wasFollowing || jumped)
        {
            resyncToBeat (host.ppq, playingSamplesPerStep());
            clickBeat = host.ppq;
            lastClickIndex = (long long) std::ceil (host.ppq - 1.0e-7) - 1;   // a DAW jump: the next whole beat clicks
            lastSamplesPerStep = playingSamplesPerStep();   // already computed at the new tempo
            lastQuantize = patQuantize[(size_t) playIdx].load (std::memory_order_relaxed);
        }
        expectedPpq = host.ppq + (double) numSamples * effectiveTempo / (60.0 * sampleRate);
    }
    wasFollowing = follow;

    running.store (play, std::memory_order_relaxed);
    followingHostPublic.store (follow, std::memory_order_relaxed);
    hostTempoPublic.store (sync, std::memory_order_relaxed);
    effectiveTempoPublic.store ((float) effectiveTempo, std::memory_order_relaxed);
    playingPatternPublic.store (playIdx, std::memory_order_relaxed);
}

void Engine::resyncToBeat (double beats, double sps) noexcept
{
    const double stepBeats = getNoteLength (patQuantize[(size_t) playIdx].load (std::memory_order_relaxed)).beats;
    const double steps = std::max (0.25, patQuarters[(size_t) playIdx].load (std::memory_order_relaxed) / 4.0);
    const int start = getLoopStart (playIdx);
    const double loopLen = std::max (0.25, steps - (double) start);   // beat 0 = the loop's first step (may end on a quarter step)
    const int lastCol = std::max (start, (int) std::ceil (steps - 1.0e-9) - 1);
    double pos = std::fmod (beats / stepBeats, loopLen);
    if (pos < 0.0) pos += loopLen;
    const int idx = std::min ((int) std::floor (pos), lastCol - start);
    const int col = start + idx;
    const double into = (pos - (double) idx) * sps;            // samples since this step began
    const double stepLen = stepFraction (col) * sps;

    for (auto& r : ratchets) r.active = false;
    if (into < 0.5)
    {
        // Right on a step: it fires on this block's first sample.
        column = col > start ? col - 1 : lastCol;
        samplesToNextStep = 0.0;
    }
    else if (into > stepLen - 0.5)
    {
        // Right at the end of this step: the next one fires now.
        column = col;
        samplesToNextStep = 0.0;
    }
    else
    {
        // In the middle of a step: wait for the next one (the current one's start was missed).
        column = col;
        samplesToNextStep = stepLen - into;
        playheadColumn.store (column, std::memory_order_relaxed);
    }
}

void Engine::process (float* L, float* R, int n) noexcept
{
    const uint64_t epochAtStart = swapEpoch.load (std::memory_order_acquire);

    std::fill (L, L + n, 0.0f);
    std::fill (R, R + n, 0.0f);
    sending = sendL[0] != nullptr && sendR[0] != nullptr && sendL[1] != nullptr && sendR[1] != nullptr && ! bothL.empty();
    if (sending)
        for (int b = 0; b < 2; ++b)
        {
            std::fill (sendL[b], sendL[b] + n, 0.0f);
            std::fill (sendR[b], sendR[b] + n, 0.0f);
        }

    if (midiOutDone) { numMidiOut = 0; midiOutDone = false; }
    segmentOffset = 0;
    if (midiPanic.exchange (false, std::memory_order_acq_rel))
    {
        endAllMidiNotes();
        for (uint8_t ch = 0; ch < 16; ++ch) addMidi ((uint8_t) (0xB0 | ch), 123, 0);   // All Notes Off
    }

    passStartOffset = -1;
    beatStartOffset = -1;
    numClicks = 0;
    handleTransport (n);

    // Auditions requested by the GUI start at the top of the block.
    for (int r = fifoRead.load (std::memory_order_relaxed);
         r != fifoWrite.load (std::memory_order_acquire);
         r = (r + 1) % kFifoSize)
    {
        const AuditionRequest& a = fifo[(size_t) r];
        if (a.slot >= 0 && a.slot < kNumSlots)
        {
            const CellValue cell { true, a.volume, a.pan, a.pitch, 1.0f, -1 };
            if (rowPlaysSample (a.slot))
                startVoice (a.slot, kAuditionGroup, cell, 1.0, (long long) (kAuditionGateSeconds * sampleRate));
            if (rowSendsMidi (a.slot))
                startMidiNote (a.slot, cell, (long long) (0.3 * sampleRate));
        }
        fifoRead.store ((r + 1) % kFifoSize, std::memory_order_release);
    }

    // A new Speed while playing: the playhead moves to where that speed would be on the beat clock
    // (so stopping on any speed stays in time with the tempo). The DAW's clock when following it.
    double sps = playingSamplesPerStep();
    const int q = patQuantize[(size_t) playIdx].load (std::memory_order_relaxed);
    if (wasPlaying && column >= 0 && q != lastQuantize)
    {
        const bool following = syncToHost.load (std::memory_order_relaxed) && host.valid && host.playing;
        resyncToBeat (following ? host.ppq : freeBeats - passBeat, sps);
        lastSamplesPerStep = sps;
    }
    lastQuantize = q;
    // Tempo changes keep the current position inside the step (and inside repeats).
    if (lastSamplesPerStep > 0.0 && sps != lastSamplesPerStep && wasPlaying && column >= 0)
    {
        const double k = sps / lastSamplesPerStep;
        samplesToNextStep *= k;
        for (auto& r : ratchets)
            if (r.active) { r.samplesUntil *= k; r.interval *= k; }
    }
    lastSamplesPerStep = sps;

    // Render in segments split exactly at step boundaries and repeat hits (sample-accurate).
    // The tiny tolerance makes an event that falls exactly on a sample fire on that sample.
    int i = 0;
    while (i < n)
    {
        segmentOffset = i;
        endDueMidiNotes();   // before new notes, so a note that ends right on the next step is off first

        if (wasPlaying)
        {
            if (samplesToNextStep <= kEps)
            {
                // Wrap at the pattern's end back to its loop start; at the start of each pass, move to the selected pattern.
                int next = column + 1;
                if (next >= patLength[(size_t) playIdx].load (std::memory_order_relaxed)) next = getLoopStart (playIdx);
                const bool passStart = next == getLoopStart (playIdx);
                // A cut last step (the length ends on a quarter step): its sub-hits past the cut don't play.
                if (passStart && stepFraction (column) < 1.0)
                    for (auto& r : ratchets) r.active = false;
                if (passStart)
                {
                    const int want = selectedPattern.load (std::memory_order_relaxed);
                    if (want != playIdx)
                    {
                        playIdx = want;
                        playingPatternPublic.store (playIdx, std::memory_order_relaxed);
                        if (! (syncToHost.load (std::memory_order_relaxed) && host.valid))
                            effectiveTempo = (double) patTempo[(size_t) playIdx].load (std::memory_order_relaxed);
                        sps = playingSamplesPerStep();
                        lastSamplesPerStep = sps;
                        lastQuantize = patQuantize[(size_t) playIdx].load (std::memory_order_relaxed);
                        next = getLoopStart (playIdx);   // the new pattern's own loop start
                    }
                    passBeat = freeBeats;
                }
                column = next;
                if (passStart && passStartOffset < 0) passStartOffset = i;
                if (beatStartOffset < 0)
                {
                    // Does this step start on a whole beat (counted from the pattern's start)?
                    const double b = (double) (next - getLoopStart (playIdx)) * getNoteLength (patQuantize[(size_t) playIdx].load (std::memory_order_relaxed)).beats;
                    if (std::abs (b - std::round (b)) < 1.0e-6) { beatStartOffset = i; beatStartColumn = next; }
                }
                fireColumn (column, sps);
                samplesToNextStep += sps * stepFraction (column);
            }
            for (int row = 0; row < kNumRows; ++row)
            {
                auto& r = ratchets[(size_t) row];
                if (r.active && r.samplesUntil <= kEps)
                    fireRatchet (row, r);
            }
        }

        // Metronome: a click on every whole beat (split the segment there, like the steps).
        const double beatsPerSample = effectiveTempo / (60.0 * sampleRate);
        const bool clicking = wasPlaying && clickOn.load (std::memory_order_relaxed) && beatsPerSample > 0.0;
        double samplesToClick = 1.0e18;
        if (clicking)
        {
            double nextBeat = std::ceil (clickBeat - 1.0e-7);   // the next whole beat (now, if right on it)
            long long beatIndex = (long long) std::llround (nextBeat);
            if (beatIndex <= lastClickIndex) { ++beatIndex; nextBeat = (double) beatIndex; }   // that one has clicked
            samplesToClick = (nextBeat - clickBeat) / beatsPerSample;
            if (samplesToClick <= kEps)
            {
                if (numClicks < (int) clicks.size())
                    clicks[(size_t) numClicks++] = { i, ((beatIndex % 4) + 4) % 4 == 0 };
                lastClickIndex = beatIndex;
                samplesToClick = (nextBeat + 1.0 - clickBeat) / beatsPerSample;
            }
        }

        int seg = n - i;
        if (clicking) seg = std::min (seg, std::max (1, (int) std::ceil (samplesToClick - kEps)));
        if (wasPlaying)
        {
            seg = std::min (seg, std::max (1, (int) std::ceil (samplesToNextStep - kEps)));
            for (const auto& r : ratchets)
                if (r.active) seg = std::min (seg, std::max (1, (int) std::ceil (r.samplesUntil - kEps)));
        }
        for (const auto& h : held)
            if (h.on) seg = std::min (seg, (int) std::max<long long> (1, h.remaining));

        renderVoices (L + i, R + i, seg, i);
        if (wasPlaying)
        {
            freeBeats += (double) seg * effectiveTempo / (60.0 * sampleRate);
            clickBeat += (double) seg * beatsPerSample;
            samplesToNextStep -= seg;
            for (auto& r : ratchets)
                if (r.active) r.samplesUntil -= seg;
        }
        for (auto& h : held)
            if (h.on) h.remaining -= seg;
        i += seg;
    }
    segmentOffset = 0;   // MIDI from playNote() before the next process() lands at its start
    midiOutDone = true;
    {
        int heldCount = 0;
        for (const auto& h : held) heldCount += h.on ? 1 : 0;
        heldMidiPublic.store (heldCount, std::memory_order_relaxed);
    }

    // Master volume (smoothed) -> soft safety limiter.
    const float target = clampT (masterVolume.load (std::memory_order_relaxed), 0.0f, 1.0f);
    if (sending)
    {
        // The sends get the same volume; the limiter waits for the final mix (limit()).
        for (int k = 0; k < n; ++k)
        {
            smoothedMaster = target + (smoothedMaster - target) * masterCoeff;
            L[k] *= smoothedMaster;
            R[k] *= smoothedMaster;
            for (int b = 0; b < 2; ++b) { sendL[b][k] *= smoothedMaster; sendR[b][k] *= smoothedMaster; }
        }
        sendL[0] = sendL[1] = sendR[0] = sendR[1] = nullptr;
        sending = false;
    }
    else
    for (int k = 0; k < n; ++k)
    {
        smoothedMaster = target + (smoothedMaster - target) * masterCoeff;
        float l = L[k] * smoothedMaster;
        float r = R[k] * smoothedMaster;
        if (! std::isfinite (l)) l = 0.0f;
        if (! std::isfinite (r)) r = 0.0f;

        const float peak = std::max (std::fabs (l), std::fabs (r));
        limiterEnv = peak > limiterEnv ? peak : peak + (limiterEnv - peak) * limiterRelease;
        const float g = limiterEnv > kLimiterThreshold ? kLimiterThreshold / limiterEnv : 1.0f;
        L[k] = l * g;
        R[k] = r * g;
    }

    scanStaleVoices (epochAtStart);

    int count = 0;
    for (auto& v : voices) count += v.sample != nullptr ? 1 : 0;
    activeVoices.store (count, std::memory_order_relaxed);
}

void Engine::limit (float* L, float* R, int n) noexcept
{
    for (int k = 0; k < n; ++k)
    {
        float l = std::isfinite (L[k]) ? L[k] : 0.0f;
        float r = std::isfinite (R[k]) ? R[k] : 0.0f;
        const float peak = std::max (std::fabs (l), std::fabs (r));
        limiterEnv = peak > limiterEnv ? peak : peak + (limiterEnv - peak) * limiterRelease;
        const float g = limiterEnv > kLimiterThreshold ? kLimiterThreshold / limiterEnv : 1.0f;
        L[k] = l * g;
        R[k] = r * g;
    }
}
} // namespace src
