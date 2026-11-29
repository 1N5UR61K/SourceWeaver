#pragma once
// Sourcerer sound engine (JUCE-free).
//
// Threading rules
//  - "message thread" = the one GUI/editing thread. Everything marked [msg] must only be
//    called from that one thread.
//  - process() runs on the audio thread. It never allocates, never locks, never frees.
//  - Cells, transport settings and sample slots are shared through atomics, so every edit
//    works while playing.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace src
{
constexpr int kNumRows   = 32;          // sounds (one Source slot each)
constexpr int kNumSteps  = 32;          // 2 bars at the default 1/16 grid
constexpr int kNumSlots  = kNumRows;
constexpr int kMaxVoices = 128;

constexpr float kMinPitch = -24.0f;
constexpr float kMaxPitch =  24.0f;

constexpr float kDefaultTempo = 120.0f;
constexpr float kMinTempo = 1.0f;
constexpr float kMaxTempo = 360.0f;

//==============================================================================
/** Decoded audio for one slot. Immutable once handed to the engine. */
struct SampleData
{
    int numChannels = 0;              // 1 or 2
    long long numFrames = 0;
    double sampleRate = 44100.0;
    std::vector<float> channel[2];    // channel[1] is empty for mono

    const float* left()  const { return channel[0].data(); }
    const float* right() const { return numChannels > 1 ? channel[1].data() : channel[0].data(); }
};

//==============================================================================
struct CellValue
{
    bool  active = false;
    float volume = 0.8f;   // 0..1
    float pan    = 0.0f;   // -1..+1
    float pitch  = 0.0f;   // semitones, -24..+24
};

/** 32 rows x 32 steps. Each cell is one lock-free 64-bit atomic. */
class Pattern
{
public:
    /** A plain copy of the whole pattern, used for undo/redo. */
    struct State
    {
        std::array<uint64_t, kNumRows * kNumSteps> cells {};
        bool operator== (const State& o) const { return cells == o.cells; }
        bool operator!= (const State& o) const { return ! (*this == o); }
    };

    Pattern();
    CellValue get (int row, int step) const;
    void      set (int row, int step, const CellValue& v);
    void      clear();

    State capture() const;
    void  restore (const State&);

    static uint64_t  pack (const CellValue& v);
    static CellValue unpack (uint64_t bits);

private:
    std::array<std::atomic<uint64_t>, kNumRows * kNumSteps> cells;
};

//==============================================================================
class Engine
{
public:
    Engine();
    ~Engine();

    //--- setup (call when audio is not running) -------------------------------
    void prepare (double sampleRate, int maxBlockSize);

    //--- audio thread ---------------------------------------------------------
    /** Overwrites left/right with numSamples of output. */
    void process (float* left, float* right, int numSamples) noexcept;

    //--- transport (any thread) -----------------------------------------------
    void  setPlaying (bool shouldPlay)     { playingRequest.store (shouldPlay); }
    bool  isPlaying() const                { return playingRequest.load(); }
    void  setTempo (float bpm);
    float getTempo() const                 { return tempo.load(); }
    void  setQuantizeIndex (int index);
    int   getQuantizeIndex() const         { return quantizeIndex.load(); }
    void  setMasterVolume (float gain01)   { masterVolume.store (gain01); }
    float getMasterVolume() const          { return masterVolume.load(); }
    /** Step the playhead is on (0-31), or -1 when stopped. */
    int   getPlayheadColumn() const        { return playheadColumn.load(); }

    //--- pattern --------------------------------------------------------------
    Pattern&       getPattern()            { return pattern; }
    const Pattern& getPattern() const      { return pattern; }

    //--- the Source: 64 sample slots [msg] ------------------------------------
    /** Replace a slot's sample (nullptr clears it). Old data is freed later, safely. */
    void setSample (int slot, std::unique_ptr<SampleData> data);
    const SampleData* getSample (int slot) const;
    /** Frees replaced samples once the audio thread no longer uses them. Call often. */
    void collectGarbage();
    int  getNumPendingGarbage() const      { return (int) retired.size(); }

    /** Play one sound right now (for previewing a slot or a cell). [msg] */
    void audition (int slot, float volume, float pan, float pitch);

    //--- info -----------------------------------------------------------------
    int  getNumActiveVoices() const        { return activeVoices.load(); }
    double getSampleRate() const           { return sampleRate; }

    /** Samples per grid column at the current tempo and quantize. */
    double getSamplesPerStep() const;

private:
    struct Voice
    {
        const SampleData* sample = nullptr;   // nullptr = free voice
        int slot = -1;
        int chokeGroup = -1;
        double pos = 0.0, inc = 1.0;
        float gainL = 0.0f, gainR = 0.0f;
        float env = 0.0f;
        bool  releasing = false;
        float releaseStep = 0.0f;
        uint64_t order = 0;
    };

    struct AuditionRequest { int slot; float volume, pan, pitch; };

    void handleTransport() noexcept;
    void fireColumn (int column) noexcept;
    void startVoice (int slot, int chokeGroup, const CellValue& v) noexcept;
    void chokeGroupVoices (int group) noexcept;
    void releaseVoice (Voice& v, float seconds) noexcept;
    Voice* allocateVoice() noexcept;
    void renderVoices (float* left, float* right, int numSamples) noexcept;
    void scanStaleVoices (uint64_t epochAtStart) noexcept;

    Pattern pattern;
    std::array<std::atomic<const SampleData*>, kNumSlots> slots;

    // Message-thread-only bookkeeping for safe deletion.
    struct Retired { std::unique_ptr<SampleData> data; uint64_t epoch; };
    std::vector<Retired> retired;
    std::atomic<uint64_t> swapEpoch { 0 };
    std::atomic<uint64_t> ackEpoch  { 0 };

    // Audition FIFO: single producer (message thread), single consumer (audio thread).
    static constexpr int kFifoSize = 64;
    std::array<AuditionRequest, kFifoSize> fifo {};
    std::atomic<int> fifoWrite { 0 }, fifoRead { 0 };

    // Shared settings.
    std::atomic<bool>  playingRequest { false };
    std::atomic<float> tempo { kDefaultTempo };
    std::atomic<int>   quantizeIndex;
    std::atomic<float> masterVolume { 0.8f };
    std::atomic<int>   playheadColumn { -1 };
    std::atomic<int>   activeVoices { 0 };

    // Audio-thread state.
    double sampleRate = 48000.0;
    bool   wasPlaying = false;
    int    column = -1;
    double samplesToNextStep = 0.0;
    double lastSamplesPerStep = 0.0;
    std::array<Voice, kMaxVoices> voices {};
    uint64_t voiceCounter = 0;
    float fadeInStep = 1.0f;
    float endFadeSamples = 1.0f;
    float smoothedMaster = 0.8f;
    float masterCoeff = 0.0f;
    float limiterEnv = 0.0f;
    float limiterRelease = 0.0f;
};
} // namespace src
