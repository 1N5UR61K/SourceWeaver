#include "source/Engine.h"
#include "source/Timing.h"

#include <algorithm>
#include <cmath>

namespace src
{
namespace
{
constexpr uint64_t kActiveBit = 1ull << 63;
constexpr double   kQ = 65534.0;               // 16-bit fields, so 0 lands on an exact code

constexpr float kFadeInSeconds    = 0.0005f;   // anti-click on every voice start
constexpr float kEndFadeSeconds   = 0.002f;    // anti-click when a sample runs out
constexpr float kChokeSeconds     = 0.003f;    // a new note cutting the previous one in a row
constexpr float kStopSeconds      = 0.010f;    // pressing Stop
constexpr float kStaleSeconds     = 0.003f;    // slot replaced while a voice was playing
constexpr float kLimiterThreshold = 0.95f;
constexpr int   kAuditionGroup    = kNumRows;  // auditions choke each other, not the rows

uint64_t quantise (double x01) { return (uint64_t) std::lround (std::clamp (x01, 0.0, 1.0) * kQ); }
double   unquantise (uint64_t q) { return (double) q / kQ; }

template <typename T> T clampT (T v, T lo, T hi) { return v < lo ? lo : (v > hi ? hi : v); }

inline float readCubic (const float* d, long long n, double pos) noexcept
{
    const long long i = (long long) pos;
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
Pattern::Pattern()
{
    for (auto& c : cells) c.store (0);
}

uint64_t Pattern::pack (const CellValue& v)
{
    const uint64_t vol   = quantise (v.volume);
    const uint64_t pan   = quantise ((v.pan + 1.0) * 0.5);
    const uint64_t pitch = quantise ((v.pitch - kMinPitch) / (kMaxPitch - kMinPitch));
    return (v.active ? kActiveBit : 0) | vol | (pan << 16) | (pitch << 32);
}

CellValue Pattern::unpack (uint64_t b)
{
    CellValue v;
    v.active = (b & kActiveBit) != 0;
    v.volume = (float) unquantise (b & 0xffff);
    v.pan    = (float) (unquantise ((b >> 16) & 0xffff) * 2.0 - 1.0);
    v.pitch  = (float) (kMinPitch + unquantise ((b >> 32) & 0xffff) * (kMaxPitch - kMinPitch));
    return v;
}

CellValue Pattern::get (int row, int step) const
{
    if (row < 0 || row >= kNumRows || step < 0 || step >= kNumSteps) return {};
    return unpack (cells[(size_t) (row * kNumSteps + step)].load (std::memory_order_relaxed));
}

void Pattern::set (int row, int step, const CellValue& v)
{
    if (row < 0 || row >= kNumRows || step < 0 || step >= kNumSteps) return;
    cells[(size_t) (row * kNumSteps + step)].store (pack (v), std::memory_order_relaxed);
}

void Pattern::clear()
{
    for (auto& c : cells) c.store (0, std::memory_order_relaxed);
}

Pattern::State Pattern::capture() const
{
    State s;
    for (size_t i = 0; i < cells.size(); ++i) s.cells[i] = cells[i].load (std::memory_order_relaxed);
    return s;
}

void Pattern::restore (const State& s)
{
    for (size_t i = 0; i < cells.size(); ++i) cells[i].store (s.cells[i], std::memory_order_relaxed);
}

//==============================================================================
Engine::Engine()
{
    for (auto& s : slots) s.store (nullptr);
    quantizeIndex.store (getDefaultQuantizeIndex());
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
    fadeInStep     = 1.0f / std::max (1.0f, kFadeInSeconds * sr);
    endFadeSamples = std::max (1.0f, kEndFadeSeconds * sr);
    masterCoeff    = std::exp (-1.0f / (0.02f * sr));     // ~20 ms volume smoothing
    limiterRelease = std::exp (-1.0f / (0.15f * sr));     // 150 ms limiter release
    smoothedMaster = masterVolume.load();
    limiterEnv = 0.0f;
    for (auto& v : voices) v = Voice {};
    wasPlaying = false;
    column = -1;
    playheadColumn.store (-1);
    lastSamplesPerStep = 0.0;
}

void Engine::setTempo (float bpm)            { tempo.store (clampT (bpm, kMinTempo, kMaxTempo)); }
void Engine::setQuantizeIndex (int index)    { quantizeIndex.store (clampT (index, 0, getNumNoteLengths() - 1)); }

double Engine::getSamplesPerStep() const
{
    const double beats = getNoteLength (quantizeIndex.load()).beats;
    return sampleRate * 60.0 / (double) tempo.load() * beats;
}

//==============================================================================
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
Engine::Voice* Engine::allocateVoice() noexcept
{
    for (auto& v : voices)
        if (v.sample == nullptr) return &v;

    // Pool full: steal the quietest fading voice, otherwise the oldest one.
    Voice* best = nullptr;
    for (auto& v : voices)
        if (v.releasing && (best == nullptr || v.env < best->env)) best = &v;
    if (best != nullptr) return best;
    for (auto& v : voices)
        if (best == nullptr || v.order < best->order) best = &v;
    return best;
}

void Engine::releaseVoice (Voice& v, float seconds) noexcept
{
    const float step = 1.0f / std::max (1.0f, seconds * (float) sampleRate);
    if (! v.releasing || step > v.releaseStep)
    {
        v.releasing = true;
        v.releaseStep = step;
    }
}

void Engine::chokeGroupVoices (int group) noexcept
{
    for (auto& v : voices)
        if (v.sample != nullptr && v.chokeGroup == group)
            releaseVoice (v, kChokeSeconds);
}

void Engine::startVoice (int slot, int chokeGroup, const CellValue& cell) noexcept
{
    const SampleData* s = slots[(size_t) slot].load (std::memory_order_acquire);
    if (s == nullptr || s->numFrames < 2) return;

    chokeGroupVoices (chokeGroup);   // Cut mode (the phase-1 default for every row)

    Voice* v = allocateVoice();
    if (v == nullptr) return;

    const float amp   = cell.volume * cell.volume;                // gentle, musical volume curve
    const float theta = (clampT (cell.pan, -1.0f, 1.0f) + 1.0f) * 0.25f * 3.14159265f;
    const float norm  = 1.41421356f;                              // centre = unity per side

    v->sample = s;
    v->slot = slot;
    v->chokeGroup = chokeGroup;
    v->pos = 0.0;
    v->inc = (s->sampleRate / sampleRate) * std::pow (2.0, (double) clampT (cell.pitch, kMinPitch, kMaxPitch) / 12.0);
    v->gainL = amp * std::cos (theta) * norm;
    v->gainR = amp * std::sin (theta) * norm;
    v->env = 0.0f;
    v->releasing = false;
    v->releaseStep = 0.0f;
    v->order = ++voiceCounter;
}

void Engine::fireColumn (int col) noexcept
{
    playheadColumn.store (col, std::memory_order_relaxed);
    for (int row = 0; row < kNumRows; ++row)
    {
        const CellValue c = pattern.get (row, col);
        if (c.active)
            startVoice (row, row, c);
    }
}

void Engine::renderVoices (float* L, float* R, int n) noexcept
{
    for (auto& v : voices)
    {
        if (v.sample == nullptr) continue;

        const SampleData& s = *v.sample;
        const float* dl = s.left();
        const float* dr = s.right();
        const long long frames = s.numFrames;
        const double last = (double) (frames - 1);

        for (int i = 0; i < n; ++i)
        {
            if (v.pos >= last) { v.sample = nullptr; break; }

            if (v.releasing)
            {
                v.env -= v.releaseStep;
                if (v.env <= 0.0f) { v.sample = nullptr; break; }
            }
            else if (v.env < 1.0f)
            {
                v.env = std::min (1.0f, v.env + fadeInStep);
            }

            const float remaining = (float) ((last - v.pos) / v.inc);
            const float endGain = remaining < endFadeSamples ? remaining / endFadeSamples : 1.0f;
            const float g = v.env * endGain;

            const float sl = readCubic (dl, frames, v.pos);
            const float sr = (dr == dl) ? sl : readCubic (dr, frames, v.pos);
            L[i] += sl * v.gainL * g;
            R[i] += sr * v.gainR * g;
            v.pos += v.inc;
        }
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

void Engine::handleTransport() noexcept
{
    const bool play = playingRequest.load (std::memory_order_relaxed);
    if (play && ! wasPlaying)
    {
        column = -1;
        samplesToNextStep = 0.0;   // fire column 0 on the very first sample
    }
    else if (! play && wasPlaying)
    {
        for (auto& v : voices)
            if (v.sample != nullptr && v.chokeGroup != kAuditionGroup)
                releaseVoice (v, kStopSeconds);
        column = -1;
        playheadColumn.store (-1, std::memory_order_relaxed);
    }
    wasPlaying = play;
}

void Engine::process (float* L, float* R, int n) noexcept
{
    const uint64_t epochAtStart = swapEpoch.load (std::memory_order_acquire);

    std::fill (L, L + n, 0.0f);
    std::fill (R, R + n, 0.0f);

    handleTransport();

    // Auditions requested by the GUI start at the top of the block.
    for (int r = fifoRead.load (std::memory_order_relaxed);
         r != fifoWrite.load (std::memory_order_acquire);
         r = (r + 1) % kFifoSize)
    {
        const AuditionRequest& a = fifo[(size_t) r];
        if (a.slot >= 0 && a.slot < kNumSlots)
            startVoice (a.slot, kAuditionGroup, { true, a.volume, a.pan, a.pitch });
        fifoRead.store ((r + 1) % kFifoSize, std::memory_order_release);
    }

    // Tempo / quantize changes keep the current position inside the step.
    const double sps = std::max (1.0, getSamplesPerStep());
    if (lastSamplesPerStep > 0.0 && sps != lastSamplesPerStep && wasPlaying && column >= 0)
        samplesToNextStep *= sps / lastSamplesPerStep;
    lastSamplesPerStep = sps;

    // Render in segments split exactly at step boundaries (sample-accurate triggering).
    int i = 0;
    while (i < n)
    {
        // The tiny tolerance makes a boundary that falls exactly on a sample fire on that
        // sample, whatever rounding the running sum picked up.
        if (wasPlaying && samplesToNextStep <= 1.0e-6)
        {
            column = (column + 1) % kNumSteps;
            fireColumn (column);
            samplesToNextStep += sps;
        }
        int seg = n - i;
        if (wasPlaying)
            seg = std::min (seg, std::max (1, (int) std::ceil (samplesToNextStep - 1.0e-6)));

        renderVoices (L + i, R + i, seg);
        if (wasPlaying) samplesToNextStep -= seg;
        i += seg;
    }

    // Master volume (smoothed) -> soft safety limiter.
    const float target = clampT (masterVolume.load (std::memory_order_relaxed), 0.0f, 1.0f);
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
} // namespace src
