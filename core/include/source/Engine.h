#pragma once
// Sourceweaver sound engine (JUCE-free).
//
// Threading rules
//  - "message thread" = the one GUI/editing thread. Everything marked [msg] must only be
//    called from that one thread.
//  - process() runs on the audio thread. It never allocates, never locks, never frees.
//  - Cells, transport settings, slot settings and sample slots are shared through atomics,
//    so every edit works while playing.
#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace src
{
constexpr int kNumRows   = 32;          // sounds (one Source slot each)
constexpr int kNumSteps  = 64;          // columns stored per pattern (the grid shows 32, or 64 when widened)
constexpr int kDefaultSteps = 32;       // the usual grid: 2 bars at the default 1/16
constexpr int kNumSlots  = kNumRows;
constexpr int kNumPatterns = 16;
constexpr int kMaxVoices = 128;
constexpr int kMaxStretchVoices = 24;   // voices that can use Independent mode at once

constexpr float kMinPitch = -24.0f;
constexpr float kMaxPitch =  24.0f;

constexpr float kDefaultTempo = 120.0f;
constexpr float kMinTempo = 1.0f;
constexpr float kMaxTempo = 360.0f;

constexpr float kMinGainDb = -36.0f;
constexpr float kMaxGainDb =  12.0f;
constexpr float kMaxFadeMs = 2000.0f;
constexpr int   kMaxOverlapVoices = 8;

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
enum class PitchMode { tape = 0, independent = 1 };
enum class VoiceMode { cut = 0, overlap = 1 };

/** Per-sound (per-row) settings. */
struct SlotSettings
{
    bool      loop = false;                    // false = one-shot
    PitchMode pitchMode = PitchMode::tape;     // tape = pitch changes speed; independent = time-stretcher
    VoiceMode voiceMode = VoiceMode::cut;      // cut = new note stops the last one in this row
    int       overlapVoices = 4;               // max ringing notes per row in overlap mode
    float     fadeInMs = 0.0f;
    float     fadeOutMs = 0.0f;
    float     start = 0.0f, end = 1.0f;        // trim, as a fraction of the file
    float     gainDb = 0.0f;
    int       slices = 0;                      // > 0: the sample is cut into this many equal slices, one per step
    bool      subHitsContinue = false;         // sub-steps: false = each hit restarts the sound; true = each hit plays
                                               // the sound from where it would be at that moment (gate-like)
    int       fxRoute = 0;                     // which Recursive this row plays into (see FxRoute)
};

/** Where a row's sound goes when Recursive is in the void: Recursive 1, Recursive 2, both (half into each),
    or around them (dry). Only used when process() is given send buses (setSends). */
enum FxRoute { fxRoute1 = 0, fxRoute2 = 1, fxRouteBoth = 2, fxRouteDry = 3, fxRouteCount = 4 };

//==============================================================================
/** What a row does when one of its steps plays. Auto = its sample if it has one, otherwise a MIDI note
    (so with no samples loaded, Sourceweaver is a MIDI sequencer). */
enum class RowOutput { automatic = 0, sample = 1, midi = 2, both = 3 };

/** A row's MIDI note settings (used when the row sends MIDI). */
struct RowMidi
{
    RowOutput output = RowOutput::automatic;
    int   channel = 1;       // 1..16
    int   note = 36;         // 0..127; the step's pitch is added in semitones
    float length = 0.75f;    // note length as a fraction of the step (or repeat / stretch) length, 0.05..1
};

/** One MIDI message for the host, at a sample offset inside the last process() call. */
struct MidiOutEvent
{
    int     offset = 0;
    uint8_t status = 0, data1 = 0, data2 = 0;
};

constexpr int kMaxMidiOutEvents = 1024;   // per process() call
constexpr int kMaxMidiNotes = 128;        // MIDI notes held at once

//==============================================================================
struct CellValue
{
    bool  active = false;
    float volume = 0.8f;        // 0..1
    float pan    = 0.0f;        // -1..+1
    float pitch  = 0.0f;        // semitones, -24..+24
    float probability = 1.0f;   // 0..1, rolled every time the playhead reaches the cell
    int   timing = -1;          // -1 = same as the grid, else an index into the note-length table
    float length = 1.0f;        // in cells, 1/24 steps from 1/24 to 15.75 (longer = stretched / longer note)
    int   slice = -1;           // sliced rows (recorded into the row): which slice plays, -1 = its own column's
    int   hits = 0;             // sub-steps (steps drawn off the column lines, or smaller than a column): bit k = a hit
                                // that starts k/24 into the column (24 = room for halves, quarters, eighths and triplets),
                                // each `length` long (which may reach past the column). 0 = one normal hit.
};
constexpr int kSubSteps = 24;   // sub-step positions in a column
constexpr int kAllHits = (1 << kSubSteps) - 1;
/** The 24ths of a column where hits start (0 = the whole step, as usual). */
inline int  hitMask (const CellValue& c) noexcept            { return c.hits & kAllHits; }
inline void setHitMask (CellValue& c, int mask) noexcept     { c.hits = mask & kAllHits; }
/** A bit of the old 8-part hit mask (eighths) as a bit of the 24-part one. */
inline int  hitsFromEighths (int eighths) noexcept { int m = 0; for (int e = 0; e < 8; ++e) if ((eighths >> e) & 1) m |= 1 << (3 * e); return m; }
constexpr float kMinCellLength = 1.0f / 24.0f, kMaxCellLength = 15.75f;

/** 32 rows x 64 steps. Each cell is one lock-free 64-bit atomic. */
class Pattern
{
public:
    /** A plain copy of the whole pattern, used for undo/redo. */
    struct State
    {
        std::array<uint64_t, kNumRows * kNumSteps> cells {};
        std::array<uint32_t, kNumRows * kNumSteps> extra {};   // see Pattern::packExtra
        bool operator== (const State& o) const { return cells == o.cells && extra == o.extra; }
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
    /** The rest of a cell that doesn't fit in its 64 bits: the sub-step hits (bits 0-23) and the length's
        1/24 steps past its quarters (bits 24-26). */
    static uint32_t  packExtra (const CellValue& v);
    static CellValue unpack (uint64_t bits, uint32_t extra);

private:
    std::array<std::atomic<uint64_t>, kNumRows * kNumSteps> cells;
    std::array<std::atomic<uint32_t>, kNumRows * kNumSteps> extra;
};

//==============================================================================
/** Where the DAW is, given to the engine before every block (audio thread). */
struct HostPosition
{
    bool   valid = false;     // false = no host info (standalone)
    bool   playing = false;
    double bpm = 120.0;
    double ppq = 0.0;         // position in quarter-note beats at the start of the block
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
    /** For the next process() call only: rows are split by their FX route. Left/right get the dry rows (and
        the auditions); send 1 / 2 get the rows for Recursive 1 / 2 (each also overwritten). All three get the
        master volume, but no limiter: call limit() on the final mix. */
    void setSends (float* l1, float* r1, float* l2, float* r2) noexcept { sendL[0] = l1; sendR[0] = r1; sendL[1] = l2; sendR[1] = r2; }
    /** The safety limiter on its own (after the sends have been mixed back). */
    void limit (float* left, float* right, int numSamples) noexcept;

    //--- transport (any thread) -----------------------------------------------
    /** The Play button. (With "sync to host", the DAW's play also starts the sequencer.) */
    void  setPlaying (bool shouldPlay)     { playingRequest.store (shouldPlay); }
    bool  isPlaying() const                { return playingRequest.load(); }
    /** True while the sequencer actually runs (Play button or the DAW). */
    bool  isRunning() const                { return running.load(); }
    void  setMasterVolume (float gain01)   { masterVolume.store (gain01); }
    float getMasterVolume() const          { return masterVolume.load(); }
    /** Step the playhead is on (in the playing pattern), or -1 when stopped. */
    int   getPlayheadColumn() const        { return playheadColumn.load(); }

    //--- the 16 patterns ------------------------------------------------------
    /** The selected pattern: the one shown and edited. While playing, playback moves to it
        when the current pattern reaches its end (straight away when stopped). [msg] */
    void selectPattern (int index);
    int  getSelectedPattern() const        { return selectedPattern.load(); }
    /** The pattern being heard (follows the selected one at the end of each pass). */
    int  getPlayingPattern() const         { return playingPatternPublic.load(); }

    Pattern&       getPattern()            { return patterns[(size_t) selectedPattern.load()]; }
    const Pattern& getPattern() const      { return patterns[(size_t) selectedPattern.load()]; }
    Pattern&       getPattern (int index)  { return patterns[(size_t) clampIndex (index)]; }

    // Per-pattern settings. Without an index they apply to the selected pattern.
    void  setTempo (float bpm)             { setTempo (selectedPattern.load(), bpm); }
    float getTempo() const                 { return getTempo (selectedPattern.load()); }
    void  setQuantizeIndex (int index)     { setQuantizeIndex (selectedPattern.load(), index); }
    int   getQuantizeIndex() const         { return getQuantizeIndex (selectedPattern.load()); }
    void  setPatternLength (int steps)     { setPatternLength (selectedPattern.load(), steps); }
    int   getPatternLength() const         { return getPatternLength (selectedPattern.load()); }
    /** Loop start: the step the pattern wraps back to (0 = the first). Always before the end (the length). */
    void  setLoopStart (int step)          { setLoopStart (selectedPattern.load(), step); }
    int   getLoopStart() const             { return getLoopStart (selectedPattern.load()); }
    void  setLoopStart (int pattern, int step);
    int   getLoopStart (int pattern) const;
    int   getPlayingLoopStart() const noexcept { return getLoopStart (playIdx); }

    void  setTempo (int pattern, float bpm);
    float getTempo (int pattern) const     { return patTempo[(size_t) clampIndex (pattern)].load(); }
    void  setQuantizeIndex (int pattern, int index);
    int   getQuantizeIndex (int pattern) const { return patQuantize[(size_t) clampIndex (pattern)].load(); }
    void  setPatternLength (int pattern, int steps);
    /** The number of columns the pattern uses (its length rounded up to a whole step). */
    int   getPatternLength (int pattern) const { return patLength[(size_t) clampIndex (pattern)].load(); }
    /** The exact length in quarter steps (4 = one step): the last step can be cut to 1/4, 1/2 or 3/4. */
    void  setPatternQuarters (int pattern, int quarters);
    int   getPatternQuarters (int pattern) const { return patQuarters[(size_t) clampIndex (pattern)].load(); }
    void  setPatternQuarters (int quarters)  { setPatternQuarters (selectedPattern.load(), quarters); }
    int   getPatternQuarters() const         { return getPatternQuarters (selectedPattern.load()); }
    /** The length in steps (e.g. 31.75). */
    double getPatternSteps (int pattern) const { return getPatternQuarters (pattern) / 4.0; }
    double getPatternSteps() const         { return getPatternSteps (selectedPattern.load()); }

    //--- following the DAW ----------------------------------------------------
    /** On: use the DAW's tempo, and its play/stop and position whenever it plays. */
    void  setSyncToHost (bool on)          { syncToHost.store (on); }
    bool  getSyncToHost() const            { return syncToHost.load(); }
    /** Call on the audio thread right before process(). */
    void  setHostPosition (const HostPosition& p) noexcept { host = p; }
    /** The tempo actually used right now (the DAW's when following it). */
    float getEffectiveTempo() const        { return effectiveTempoPublic.load(); }
    bool  isFollowingHost() const          { return followingHostPublic.load(); }
    /** True when the DAW's tempo is used (sync on, inside a DAW), even while the DAW is stopped. */
    bool  isUsingHostTempo() const         { return hostTempoPublic.load(); }

    //--- the Source: 32 sample slots ------------------------------------------
    /** Replace a slot's sample (nullptr clears it). Old data is freed later, safely. [msg] */
    void setSample (int slot, std::unique_ptr<SampleData> data);
    const SampleData* getSample (int slot) const;
    /** Frees replaced samples once the audio thread no longer uses them. Call often. [msg] */
    void collectGarbage();
    int  getNumPendingGarbage() const      { return (int) retired.size(); }

    /** Per-sound settings (any thread; values are clamped). */
    void         setSlotSettings (int slot, const SlotSettings&);
    SlotSettings getSlotSettings (int slot) const;

    /** Play one sound right now (for previewing a slot or a cell). [msg] */
    void audition (int slot, float volume, float pan, float pitch);

    /** MIDI input, audio thread only (call right before process() for that moment).
        playNote plays a row's sound now, like a drum pad (a new note in the row takes over, as a step would).
        recordNote also switches the step on at the nearest column of the playing pattern;
        returns that column, or -1 when not running. */
    void playNote (int slot, const CellValue& cell) noexcept;
    int  recordNote (int row, const CellValue& cell, CellValue* previous = nullptr) noexcept;

    //--- MIDI out (rows without a sample, or set to MIDI) -------------------------
    /** Per-row MIDI settings (any thread; values are clamped). Default: row r = note 36 + r, channel 1. */
    void    setRowMidi (int row, const RowMidi&);
    RowMidi getRowMidi (int row) const;
    /** Whether a row sends MIDI notes / plays its sample right now (depends on Auto and whether it has a sample). */
    bool    rowSendsMidi (int row) const;
    bool    rowPlaysSample (int row) const;
    /** Mute / solo a row (any thread). While any row is soloed, only soloed rows play. */
    void    setRowMute (int row, bool on)      { if (row >= 0 && row < kNumRows) rowMute[(size_t) row].store (on); }
    bool    getRowMute (int row) const         { return row >= 0 && row < kNumRows && rowMute[(size_t) row].load(); }
    void    setRowSolo (int row, bool on)      { if (row >= 0 && row < kNumRows) rowSolo[(size_t) row].store (on); }
    bool    getRowSolo (int row) const         { return row >= 0 && row < kNumRows && rowSolo[(size_t) row].load(); }
    bool    anyRowSolo() const;
    /** False when the row is muted, or another row is soloed. */
    bool    rowAudible (int row) const;
    /** The MIDI messages made by the last process() call (audio thread, right after process()). */
    int     getNumMidiOut() const noexcept     { return numMidiOut; }
    const MidiOutEvent* getMidiOut() const noexcept { return midiOut.data(); }
    /** Ends every MIDI note at the start of the next block (any thread). */
    void    allMidiNotesOff()                  { midiPanic.store (true); }
    int     getNumHeldMidiNotes() const        { return heldMidiPublic.load(); }
    //--- recording into rows (audio thread, right after process()) ----------------
    /** Where (sample offset) the playing pattern started a new pass during the last process() call, or -1. */
    int    getPassStartOffset() const noexcept    { return passStartOffset; }
    /** Where (sample offset) a step on a whole beat started during the last process() call, or -1, and its column. */
    int    getBeatStartOffset() const noexcept    { return beatStartOffset; }
    int    getBeatStartColumn() const noexcept    { return beatStartColumn; }
    //--- metronome ------------------------------------------------------------------
    /** Click on: process() reports where each beat falls (the beat clock since Play, or the DAW's when following it). */
    void   setClickOn (bool on)                   { clickOn.store (on); }
    bool   isClickOn() const                      { return clickOn.load(); }
    struct ClickEvent { int offset; bool accent; };   // accent = beat 1 of a 4-beat bar
    /** The beats of the last process() call (audio thread, right after process()). */
    int    getNumClicks() const noexcept          { return numClicks; }
    const ClickEvent* getClicks() const noexcept  { return clicks.data(); }
    /** The pattern being played, its length and its step size (audio thread). */
    int    getPlayingIndex() const noexcept       { return playIdx; }
    int    getPlayingLength() const noexcept      { return patLength[(size_t) playIdx].load (std::memory_order_relaxed); }
    double getPlayingSteps() const noexcept       { return patQuarters[(size_t) playIdx].load (std::memory_order_relaxed) / 4.0; }
    double getPlayingSamplesPerStep() const noexcept { return playingSamplesPerStep(); }

    //--- info -----------------------------------------------------------------
    int  getNumActiveVoices() const        { return activeVoices.load(); }
    double getSampleRate() const           { return sampleRate; }

    /** Samples per grid column at the selected pattern's tempo and quantize. */
    double getSamplesPerStep() const;
    /** Samples for one note length from the timing table at the current tempo. */
    double getSamplesForNoteLength (int index) const;

    /** Seed for the probability dice (the same seed gives the same "random" pattern). */
    void setRandomSeed (uint64_t seed)     { randomSeed = seed ? seed : 1; }

private:
    struct StretchSlot;   // the time-stretcher for one Independent-mode voice (in Engine.cpp)

    struct Voice
    {
        const SampleData* sample = nullptr;   // nullptr = free voice
        int slot = -1;
        int chokeGroup = -1;
        uint64_t order = 0;

        // Region of the file being played (source frames).
        double regionStart = 0.0, regionEnd = 0.0;
        bool   loop = false;
        double loopXfade = 0.0;               // crossfade length at the loop point (source frames)

        // Tape mode: read position and speed in source frames.
        double pos = 0.0, inc = 1.0;

        // Independent mode.
        int    stretch = -1;                  // index into the stretcher pool, -1 = tape mode
        long long inPos = 0;                  // next input frame to feed the stretcher
        double inRate = 1.0;                  // input frames consumed per output sample
        double inAcc = 0.0;
        long long tailRemaining = -1;         // output samples left after the input ran out
        long long stretchLag = 0;             // how far (output samples) the stretcher reads ahead
        float  inFadeLen = 1.0f;              // end-of-region fade, in input frames

        // Levels and envelope.
        float gainL = 0.0f, gainR = 0.0f;     // volume + pan
        float slotGain = 1.0f;                // smoothed per-sound gain
        float env = 0.0f;
        float fadeInStep = 1.0f;
        float endFadeSamples = 1.0f;          // tape: fade length before the region end
        float releaseOnGateStep = 1.0f;
        bool  releasing = false;
        float releaseStep = 0.0f;
        long long gateRemaining = -1;         // loops: output samples until release (-1 = none)
    };

    /** Repeats of one row inside its step ("Repeat" timing). */
    struct Ratchet
    {
        bool active = false;
        double samplesUntil = 0.0;
        double interval = 0.0;
        int remaining = 0;
        CellValue cell;
        long long gate = 0;
        int quarterMask = 0;      // sub-steps: the 24ths of the step to play (0 = evenly spaced repeats)
        int quarter = 0;          // sub-steps: the 24th that plays next
        double stretch = 1.0;
        bool shortened = false;
    };

    struct AuditionRequest { int slot; float volume, pan, pitch; };

    struct AtomicSlotSettings
    {
        std::atomic<bool>  loop { false };
        std::atomic<int>   pitchMode { 0 }, voiceMode { 0 }, overlapVoices { 4 };
        std::atomic<float> fadeInMs { 0.0f }, fadeOutMs { 0.0f }, start { 0.0f }, end { 1.0f }, gainDb { 0.0f };
        std::atomic<int>   slices { 0 };
        std::atomic<bool>  subHitsContinue { false };
        std::atomic<int>   fxRoute { 0 };
    };

    static int clampIndex (int i) { return i < 0 ? 0 : (i >= kNumPatterns ? kNumPatterns - 1 : i); }
    void handleTransport (int numSamples) noexcept;
    /** Puts the playhead where `beats` (quarter notes from the pattern's start) falls at the current speed. */
    void resyncToBeat (double beats, double sps) noexcept;
    /** How much of a step this column of the playing pattern lasts: 1, or 1/4..3/4 for a cut last step. */
    double stepFraction (int col) const noexcept;
    double playingSamplesPerStep() const noexcept;
    void fireColumn (int column, double samplesPerStep) noexcept;
    void triggerCell (int row, const CellValue& c, double stretchFactor, long long gate, bool gateOneShots = false,
                      double offsetSamples = 0.0) noexcept;
    /** offsetSamples: start that many (engine-rate) samples into the sound, as if it had been playing since then. */
    void startVoice (int slot, int chokeGroup, const CellValue& v, double stretchFactor, long long gate,
                     bool gateOneShots = false, double offsetSamples = 0.0) noexcept;
    void makeRoomInGroup (int group, int maxVoices) noexcept;
    void releaseVoice (Voice& v, float seconds) noexcept;
    void releaseVoiceSteps (Voice& v, float step) noexcept;
    void freeVoice (Voice& v) noexcept;
    Voice* allocateVoice() noexcept;
    int  allocateStretcher() noexcept;
    void renderVoices (float* left, float* right, int numSamples, int at) noexcept;
    float* sendL[2] {}, *sendR[2] {};             // setSends(): only for the current process() call
    bool sending = false;
    std::vector<float> bothL, bothR;              // a row going into both Recursives (rendered once, split)
    void renderTapeVoice (Voice& v, float* left, float* right, int numSamples) noexcept;
    void renderStretchVoice (Voice& v, float* left, float* right, int numSamples) noexcept;
    void fillStretchInput (Voice& v, StretchSlot& s, int frames) noexcept;
    void scanStaleVoices (uint64_t epochAtStart) noexcept;
    float readRegion (const Voice& v, const float* data, double pos) const noexcept;
    float nextRandom01() noexcept;

    struct HeldNote { bool on = false; uint8_t channel = 0, note = 0; int row = -1; long long remaining = 0; };
    struct AtomicRowMidi
    {
        std::atomic<int> output { 0 }, channel { 1 }, note { 36 };
        std::atomic<float> length { 0.75f };
    };
    void addMidi (uint8_t status, uint8_t d1, uint8_t d2) noexcept;
    void startMidiNote (int row, const CellValue& c, long long gate) noexcept;
    void endMidiNote (HeldNote& h) noexcept;
    void endAllMidiNotes() noexcept;
    void endDueMidiNotes() noexcept;
    std::array<AtomicRowMidi, kNumRows> rowMidi;
    std::array<std::atomic<bool>, kNumRows> rowMute {}, rowSolo {};
    std::array<MidiOutEvent, kMaxMidiOutEvents> midiOut {};
    int numMidiOut = 0;
    bool midiOutDone = false;              // the list belongs to the last process() call
    int segmentOffset = 0;                 // where in the current process() call events land
    std::array<HeldNote, kMaxMidiNotes> held {};
    std::array<int, 16> lastModWheel = [] { std::array<int, 16> a {}; a.fill (-1); return a; }();
    std::atomic<bool> midiPanic { false };
    std::atomic<int>  heldMidiPublic { 0 };

    std::array<Pattern, kNumPatterns> patterns;
    std::array<std::atomic<float>, kNumPatterns> patTempo;
    std::array<std::atomic<int>,   kNumPatterns> patQuantize;
    std::array<std::atomic<int>,   kNumPatterns> patLength;     // columns used (= ceil (quarters / 4))
    std::array<std::atomic<int>,   kNumPatterns> patQuarters;   // exact length, in quarter steps
    std::array<std::atomic<int>,   kNumPatterns> patLoopStart;
    std::atomic<int>  selectedPattern { 0 };
    std::atomic<int>  playingPatternPublic { 0 };
    std::atomic<bool> syncToHost { true };
    std::atomic<bool> clickOn { false };
    std::array<ClickEvent, 16> clicks {};
    int    numClicks = 0;
    double clickBeat = 0.0;
    long long lastClickIndex = -1000000;              // the metronome's beat position (0 at Play, or the DAW's ppq when following)
    std::atomic<bool> running { false };
    std::atomic<bool> followingHostPublic { false };
    std::atomic<bool> hostTempoPublic { false };
    std::atomic<float> effectiveTempoPublic { kDefaultTempo };
    std::array<std::atomic<const SampleData*>, kNumSlots> slots;
    std::array<AtomicSlotSettings, kNumSlots> slotSettings;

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
    std::atomic<float> masterVolume { 0.8f };
    std::atomic<int>   playheadColumn { -1 };
    std::atomic<int>   activeVoices { 0 };

    // Audio-thread state.
    double sampleRate = 48000.0;
    bool   wasPlaying = false;
    bool   wasFollowing = false;
    int    playIdx = 0;                 // pattern being played
    HostPosition host;
    double expectedPpq = 0.0;           // where the DAW should be at the next block if nothing jumped
    double effectiveTempo = kDefaultTempo;
    int    column = -1;
    int    passStartOffset = -1;
    int    beatStartOffset = -1, beatStartColumn = 0;
    double samplesToNextStep = 0.0;
    double lastSamplesPerStep = 0.0;
    double freeBeats = 0.0;             // beats played since Play (the beat clock when not following the DAW)
    double passBeat = 0.0;              // freeBeats when the current pass of the pattern started
    int    lastQuantize = -1;           // the playing pattern's speed last block
    std::array<Voice, kMaxVoices> voices {};
    std::array<Ratchet, kNumRows> ratchets {};
    void fireRatchet (int row, Ratchet& r) noexcept;
    std::array<int, kNumRows> skipColumn = [] { std::array<int, kNumRows> a {}; a.fill (-1); return a; }();
    std::vector<std::unique_ptr<StretchSlot>> stretchers;   // sized in prepare()
    int stretchLimit = kMaxStretchVoices;                    // how many may run at once (fewer at 88.2/96 kHz)
    uint64_t voiceCounter = 0;
    uint64_t randomSeed = 0x9E3779B97F4A7C15ull, rng = 0x9E3779B97F4A7C15ull;
    float antiClickInSamples = 1.0f;
    float antiClickOutSamples = 1.0f;
    float smoothedMaster = 0.8f;
    float masterCoeff = 0.0f;
    float limiterEnv = 0.0f;
    float limiterRelease = 0.0f;
    float slotGainStep = 0.0f;
};
} // namespace src
