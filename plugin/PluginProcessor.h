#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "source/Engine.h"
#include "source/WoodClick.h"
#include "source/Timing.h"
#include "source/Generators.h"
#include "PatternHistory.h"
#include "recursive/RecursiveParams.h"
#include "chain.h"
#include <map>
#include <string_view>
#include "common/wavetable.h"
#include "recursive/RecursiveMod.h"

#include <array>

/** Wraps the JUCE-free engine and owns the Source (sample slots + their names/files). */
class SourceweaverProcessor : public juce::AudioProcessor,
                           public juce::ChangeBroadcaster,
                           private juce::Timer
{
public:
    SourceweaverProcessor();
    ~SourceweaverProcessor() override;

    //--- AudioProcessor -------------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return true; }   // the MIDI sequencer's notes
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    /** Everything (Source, 16 patterns, settings) is saved inside the DAW project / standalone settings. */
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    /** Standalone: the app opens fresh, and the session from last time can be loaded from the File menu. */
    bool hasLastState() const          { return lastState.isValid(); }
    juce::String loadLastState();

    //--- patterns (message thread) -------------------------------------------------
    /** Shows / edits a pattern; while playing, playback moves to it at the end of the current pass.
        Undo history starts fresh for each pattern. */
    void selectPattern (int index);
    bool isPatternEmpty (int index);

    //--- files: project (.srcproj), pattern (.srcpat), source (.src) -------------
    static juce::File getUserFolder (const juce::String& sub);   // Documents/Sourceweaver/<sub>, created if needed
    juce::ValueTree projectToTree (const juce::File& savedAs = {});
    juce::ValueTree patternToTree (int pattern, const juce::File& savedAs = {});
    juce::ValueTree sourceToTree (const juce::File& savedAs = {});
    /** Loading returns an error message (empty = fine). Missing samples are listed in getMissing(). */
    juce::String loadProjectTree (const juce::ValueTree&, const juce::File& loadedFrom = {});
    juce::String loadPatternTree (int pattern, const juce::ValueTree&);
    juce::String loadSourceTree (const juce::ValueTree&, const juce::File& loadedFrom = {});

    juce::String saveToFile (const juce::ValueTree&, const juce::File&);
    /** Reads any Sourceweaver file and loads it (a pattern goes into the selected pattern, as one undo step). */
    juce::String loadFile (const juce::File&);
    static bool isSourceweaverFile (const juce::File& f) { return f.hasFileExtension ("srcproj;srcpat;src"); }
    void newProject();

    juce::File getProjectFile() const      { return projectFile; }
    void setProjectFile (const juce::File& f) { projectFile = f; }

    /** Samples that a loaded file refers to but that weren't found. */
    struct Missing { int slot; juce::File file; };
    const std::vector<Missing>& getMissing() const { return missing; }
    bool isSlotMissing (int slot) const;
    /** Looks for the missing samples (by file name) in a folder and its subfolders. Returns how many were found. */
    int  relinkMissing (const juce::File& folder);
    void forgetMissing();

    //--- "Slice longer samples to grid" (for Add files / Add folder / Random / drops) ---
    enum class SliceToGrid { off = 0, step, beat, bar };
    void setSliceToGrid (SliceToGrid s) { sliceToGrid = s; }
    SliceToGrid getSliceToGrid() const  { return sliceToGrid; }
    /** The file itself, or (when slice-to-grid is on and it's longer than the chosen length) its slices,
        saved as .wav files in Documents/Sourceweaver/Waves. At most maxCount files. */
    juce::Array<juce::File> filesForSlots (const juce::File& file, int maxCount, juce::StringArray& errors,
                                           const juce::File& outputRoot = getSlicesFolder());
    double getSliceSeconds() const;

    //--- The Source (message thread) ------------------------------------------
    src::Engine& getEngine() { return engine; }
    PatternHistory& getHistory() { return history; }

    bool  isSlotEmpty (int slot) const      { return engine.getSample (slot) == nullptr; }
    juce::String getSlotName (int slot) const;
    juce::File   getSlotFile (int slot) const;

    /** Loads one file into one slot (replacing). Returns an error message, or empty on success. */
    juce::String loadIntoSlot (int slot, const juce::File& file);
    /** Fills the first free slots. Returns how many files were loaded. */
    int addFiles (const juce::Array<juce::File>& files, juce::StringArray& errors);
    /** Loads files into consecutive slots starting at firstSlot (replacing). */
    int loadFilesAt (int firstSlot, const juce::Array<juce::File>& files, juce::StringArray& errors);
    /** Every audio file directly inside the folder (or in all subfolders too), sorted by name. */
    juce::Array<juce::File> findAudioFiles (const juce::File& folder, bool includeSubfolders = false) const;

    /** Replaces the whole Source with sounds picked at random from a folder and all its
        subfolders. Returns how many slots were filled. */
    int randomFromFolderTree (const juce::File& folder, juce::StringArray& errors);
    /** Cuts one long file into 32 equal slices (in order, or from random places), saves them as .wav files
        (in Documents/Sourceweaver/Waves), loads slice 1 into row 1, slice 2 into row 2..., and writes a
        ladder into the pattern (row 1 on step 1, row 2 on step 2...) so Play runs through them in order. */
    int sliceFileIntoSource (const juce::File& file, juce::StringArray& errors,
                             const juce::File& outputRoot = getSlicesFolder(), bool randomPlaces = false);
    static juce::File getSlicesFolder();
    bool isAudioFile (const juce::File& f) const;
    juce::String getAudioWildcard() const { return "*.wav;*.aif;*.aiff;*.flac"; }

    void clearSlot (int slot);
    void clearSource();

    /** The drum role of a row for the drum generator: set by hand, or guessed from the file name. */
    src::DrumRole getDrumRole (int slot) const;
    bool isDrumRoleSetByHand (int slot) const { return roleOverride[(size_t) slot] != kAutoRole; }
    /** kAutoRole = guess from the name, (int) DrumRole::none = not a drum, else a role. */
    void setDrumRoleOverride (int slot, int role);
    static constexpr int kAutoRole = -2;

    void auditionSlot (int slot) { engine.audition (slot, 0.8f, 0.0f, 0.0f); }

    /** Window preferences (kept between sessions, not saved in projects). */
    bool getPreListen() const          { return preListen; }
    void setPreListen (bool on)        { preListen = on; savePreferences(); }
    bool getShowTooltips() const       { return showTooltips; }
    void setShowTooltips (bool on)     { showTooltips = on; savePreferences(); }
    int  getRowListWidth() const       { return rowListWidth; }
    void setRowListWidth (int w)       { rowListWidth = w <= 0 ? 0 : juce::jlimit (160, 520, w); }   // 0 = automatic
    void saveWindowPreferences()       { savePreferences(); }

    //--- MIDI sequencer: rows without a sample (or set to MIDI) send notes ----------
    static src::RowMidi defaultRowMidi (int row) { src::RowMidi m; m.note = 36 + row; return m; }
    src::RowMidi getRowMidi (int row) const          { return engine.getRowMidi (row); }
    void setRowMidi (int row, const src::RowMidi& m) { engine.setRowMidi (row, m); sendChangeMessage(); }
    bool rowSendsMidi (int row) const                { return engine.rowSendsMidi (row); }
    /** True when no row has a sample: Sourceweaver is purely a MIDI sequencer. */
    bool isMidiOnly() const;
    static juce::String noteName (int note)          { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }
    /** "C1 · ch 1" for a MIDI row. */
    juce::String rowMidiText (int row) const;
    /** Note layouts for several rows at once (scale from a root note, or a General MIDI drum map). */
    enum class NoteLayout { chromatic, major, minor, minorPentatonic, majorPentatonic, dorian, gmDrums };
    static juce::StringArray noteLayoutNames();
    void applyNoteLayout (const std::vector<int>& rows, NoteLayout, int lowestNote, int channel, bool highOnTop);
    void sendAllNotesOff() { engine.allMidiNotesOff(); }

    //--- MIDI (Phase 6) ----------------------------------------------------------
    /** How incoming notes pick a row. Saved as preferences (for every project). */
    struct MidiSettings
    {
        int  rowMode = 0;          // 0 = by note (lowest note = row 1), 1 = by channel (ch 1-16 = rows, + bank)
        int  lowestNote = 36;      // C1
        bool velocityToVolume = true;
        int  ccVolume = 16, ccPan = 17, ccPitch = 18;   // 0 = off
    };
    MidiSettings getMidiSettings() const;
    void setMidiSettings (const MidiSettings&);   // also saves the preferences

    /** The row a note goes to (-1 = none), and the step it makes. */
    int midiRow (int channel, int note) const;
    src::CellValue midiCell (int note, int velocity) const;
    /** The note a row sends in Export MIDI (and its channel, 1-16). */
    int midiNoteForRow (int row, float pitch, int& channel) const;

    void setMidiBank (int b)           { midiBank.store (juce::jlimit (0, 1, b)); }
    int  getMidiBank() const           { return midiBank.load(); }
    /** Record notes into the pattern while it plays (one Undo step per burst of playing). */
    void setRecordNotes (bool on)      { recordNotes.store (on); }
    bool getRecordNotes() const        { return recordNotes.load(); }

    /** MIDI Learn: controls a knob or fader can move. */
    enum class LearnTarget { play, tempo, grid, steps, volume, pattern, bank, numTargets };
    static juce::String learnTargetName (LearnTarget);
    struct MidiMapping { int channel, cc; LearnTarget target; };
    const std::vector<MidiMapping>& getMidiMappings() const { return mappings; }
    /** The next knob/fader moved is linked to this target (numTargets = stop waiting). */
    void learn (LearnTarget t)         { learning = t; }
    LearnTarget getLearning() const    { return learning; }
    void forgetMapping (LearnTarget t);
    juce::String mappingText (LearnTarget t) const;   // e.g. "CC 21 ch 1", or "" if not linked
    /** Called on the message thread for CC 'volume/pan/pitch' moves; return true if the editor used it
        (on the selected steps). Otherwise, in channel mode, they change the row the channel points at. */
    std::function<bool (int which, float value01)> onCellControl;   // which: 0 volume, 1 pan, 2 pitch

    /** Feed a CC as if it came from MIDI (for tests; normally from processBlock). [msg] */
    void handleControlChange (int channel, int cc, int value);
    void runMessageTasksForTest() { timerCallback(); }
    juce::ValueTree recursiveStateForTest() const { return recursiveToTree(); }
    void loadRecursiveForTest (const juce::ValueTree& t) { loadRecursive (t); }
    void applyLearnTarget (LearnTarget, float value01);

    //--- export (Phase 6) ---------------------------------------------------------
    struct ExportOptions
    {
        double sampleRate = 48000.0;
        int    bits = 24;            // 16, 24, or 32 (float)
        bool   ringOut = false;      // false = ends cleanly (tails wrap to the start, ready to loop)
        /** Recursive's effects (only while Recursive is on): none, as heard, or the wet stem
            (what you hear minus the dry pattern). */
        enum class Fx { dry, wet, wetOnly } fx = Fx::dry;
        int    onlyRow = -1;         // >= 0: render just this row (a stem)
    };
    /** Renders one pattern offline (faster than real time) into a buffer. */
    juce::String renderPattern (int pattern, const ExportOptions&, juce::AudioBuffer<float>& out);
    juce::String exportWav (int pattern, const ExportOptions&, const juce::File&);
    juce::String exportMidi (int pattern, const juce::File&);
    /** A ready-to-drag file in Documents/Sourceweaver/Output (made fresh). */
    juce::File makeDragFile (int pattern, bool midi, juce::String& error);
    /** How .wav files come out while Recursive is on: 0 = dry, 1 = wet (as you hear it). */
    int  getExportFxMode() const       { return exportFxMode; }
    void setExportFxMode (int m)       { exportFxMode = juce::jlimit (0, 1, m); }
    /** Stems: one .wav per row that plays (instead of all rows in one file). */
    bool getExportStems() const        { return exportStems; }
    void setExportStems (bool on)      { exportStems = on; }
    /** The rows a stem export writes: rows with steps in the pattern that you can hear. */
    std::vector<int> stemRows (int pattern);
    /** Exports with the chosen Recursive mode (0 dry, 1 wet). With stems, writes one file per row into
        a "<name> stems" folder next to `file`. Returns an error, or empty; `written` gets every file made. */
    juce::String exportWavWithFx (int pattern, ExportOptions opt, int fxMode, bool stems, const juce::File& file,
                                  juce::StringArray& written);
    /** The ready-to-drag .wav file(s) (one per row for stems). */
    juce::StringArray makeDragWavFiles (int pattern, juce::String& error);
    juce::String suggestedExportName (int pattern) const;

    //--- the grid's width (a secret: 32 columns, or 64 when there is room) ----------------
    int  getGridColumns() const        { return gridColumns; }
    /** Mono (the Tools option): one step per column, for drawing and for Pattern / Curve. Not saved. */
    bool isMonoTool() const            { return monoTool; }
    void setMonoTool (bool on)         { monoTool = on; }
    void setGridColumns (int columns, bool trim = true);   // 32 to 64 (one column per step past 32); trim: longer patterns end at the edge

    //--- the drawing grid (note length new steps snap to; guides follow it) ----------------
    int  getDrawGridIndex() const      { return drawGridIndex; }
    void setDrawGridIndex (int index)  { drawGridIndex = juce::jlimit (0, src::getNumNoteLengths() - 1, index); sendChangeMessage(); }
    /** One drawing-grid unit, in columns of the selected pattern (e.g. Grid 1/8 at Speed 1/16 = 2). */
    double drawGridColumns() const;

    /** Row mute / solo changed (repaints, and marks the project changed). */
    void rowStatesChanged()            { sendChangeMessage(); }
private:
    int  drawGridIndex = src::getDefaultQuantizeIndex();
public:

    //--- audio input ----------------------------------------------------------------
    /** Peak level of the audio input (0..1, decays), for the meters. */
    float getInputLevel() const        { return inputLevel.load(); }
    /** Metronome: a warm woodblock click on every beat while playing (after the effects; not recorded or exported). */
    /** The owner's key commands (only those changed from the defaults), as XML, kept in the preferences. */
    juce::String getKeyCommandsXml() const          { return keyCommandsXml; }
    void setKeyCommandsXml (const juce::String& x)  { keyCommandsXml = x; savePreferences(); }
    bool getClickOn() const            { return engine.isClickOn(); }
    void setClickOn (bool on)          { engine.setClickOn (on); savePreferences(); }
    /** MIDI coming in, per row: notes held now, and a count of note-ons (the row list lights up with them). */
    int  getMidiInHeld (int row) const { return juce::isPositiveAndBelow (row, src::kNumRows) ? midiInHeld[(size_t) row].load (std::memory_order_relaxed) : 0; }
    juce::uint32 getMidiInHits (int row) const { return juce::isPositiveAndBelow (row, src::kNumRows) ? midiInHits[(size_t) row].load (std::memory_order_relaxed) : 0u; }

    //--- recording into rows: an armed row records the input for one pass of the pattern,
    //    then the take is cut into one slice per step and the row plays it back ----------
    void setRowArmed (int row, bool armed);
    bool isRowArmed (int row) const    { return juce::isPositiveAndBelow (row, src::kNumRows) && ((armedRows.load() >> row) & 1u) != 0; }
    bool anyRowArmed() const           { return armedRows.load() != 0; }
    enum class TakeState { idle = 0, waiting = 1, recording = 2, done = 3 };
    TakeState getTakeState() const     { return (TakeState) takeState.load(); }
    /** 0..1 while recording. */
    float getTakeProgress() const;
    /** Finishes a take the audio thread has completed (called by the timer; public for the tests). */
    void collectTake();
    /** Where takes are saved: Documents/Sourceweaver/Recordings. */
    static juce::File getTakesFolder();

    //--- Recursive (hidden in the void): its five modules after the sequencer -------------
    //    Up to two of them (unit 0 = Recursive, unit 1 = Recursive 2, knobs "r2_*"); each row picks which
    //    one it plays into (its FX route). Recursive Mod (the modulators + matrix) is shared by both.
    static constexpr int kUnits = params::kUnits;
    /** A unit's knobs by their plain IDs (no lookups by name on the audio thread). */
    struct UnitRaw
    {
        std::map<std::string, std::atomic<float>*, std::less<>> raw;
        std::atomic<float>* operator() (const char* id) const noexcept
        {
            auto it = raw.find (std::string_view (id));
            return it != raw.end() ? it->second : nullptr;
        }
        /** A slot's knobs for one module type, by plain id (slot 1's Morphic: "s1_wrp_algo" under "wrp_algo"). */
        std::array<std::array<std::map<std::string, std::atomic<float>*, std::less<>>, mmfx::MODULE_COUNT>, mmfx::Chain::kSlots> slot;
        std::atomic<float>* at (int sl, int type, const char* id) const noexcept
        {
            const auto& m = slot[(size_t) sl][(size_t) type];
            auto it = m.find (std::string_view (id));
            return it != m.end() ? it->second : nullptr;
        }
    };
    juce::AudioProcessorValueTreeState apvts;   // Recursive's knobs (the same IDs as the Recursive plugin)
    mmfx::Chain& getChain (int unit = 0)            { return chains[(size_t) juce::jlimit (0, kUnits - 1, unit)]; }
    bool isRecursiveOn (int unit = 0) const         { return juce::isPositiveAndBelow (unit, kUnits) && recursiveOn[(size_t) unit].load(); }
    bool anyRecursiveOn() const                     { return recursiveOn[0].load() || recursiveOn[1].load(); }
    void setRecursiveOn (bool on, int unit = 0);    // saved with the project
    std::array<int, mmfx::Chain::kSlots> getRecursiveOrder (int unit = 0) const;
    void setRecursiveOrder (const std::array<int, mmfx::Chain::kSlots>&, int unit = 0);
    /** Any module in any slot (Recursive v1.1): the module type each slot holds (a ModuleId; default 0 1 2 3 4). */
    std::array<int, mmfx::Chain::kSlots> getRecursiveTypes (int unit = 0) const;
    int  getRecursiveType (int unit, int slot) const;
    void setRecursiveTypes (const std::array<int, mmfx::Chain::kSlots>&, int unit = 0);   // saved with the project
    void setRecursiveType (int unit, int slot, int type);
    std::atomic<int> typesVersion { 0 };   // goes up on every type change (the mod matrix menus follow it)
    void resetRecursive();             // every knob back to its default, the default order
    void resetRecursiveUnit (int unit);   // one Recursive's knobs back to their defaults, the default order
    /** Recursive Mod: the 8 modulators and the matrix, added from the void like Recursive (shared by both). */
    bool isModOn() const               { return modOn.load(); }
    void setModOn (bool on);
    std::atomic<float> hostBpm { 0.0f }, activeBpm { 120.0f };   // for the Sediment page
    std::atomic<bool>  hostHasTempo { false };

    //--- Recursive's modulation: 4 modulators + a 32-row matrix ("mod<i>_*" / "mm<r>_*" knobs) ---
    static constexpr int kMods = params::kMods, kRows = params::kModRows;
    int  freeModRow() const;                         // first unused matrix row, -1 = full
    /** Sets a matrix row (source 0..4, target = modDestinations index + 1). */
    void setModRow (int row, int src, int dst, float amount, const juce::String& undoName = {});
    mmfx::Modulator& modulator (int i)              { return modulation.modulator (i); }
    const mmfx::ModData& getModData (int i) const   { return modData[(size_t) i]; }
    void setModData (int i, const mmfx::ModData&);  // a drawn curve / step pattern (saved with the project)
    void previewModData (int i, const mmfx::ModData& d) { setModData (i, d); }
    void commitModData (int, const mmfx::ModData&, const juce::String&) {}   // (Sourceweaver: no undo for Recursive)
    /** Each matrix row's target right now (normalised 0..1, -1 = idle): for the knob rings. */
    std::array<std::atomic<float>, kRows>& rowShown { modulation.rowShown };

    //--- Morphic's wavetable ---------------------------------------------------------------
    //    (every Morphic has its own: per Recursive (unit 0 / 1) and per slot; Morphic's own slot is 2)
    static constexpr int kWtSlot = mmfx::MODULE_WARPS;
    bool loadWavetable (const juce::File&, juce::String& error, int unit = 0, int slot = kWtSlot);
    /** Makes a wavetable from a row's sample (cut into 64 waves; also saved as a .wav). */
    bool wavetableFromRow (int row, juce::String& error, int unit = 0, int slot = kWtSlot);
    /** That Morphic's loaded wavetable (message thread only: for Morphic's display), or nullptr. */
    const mmfx::Wavetable* getWavetable (int unit = 0, int slot = kWtSlot) const { return wtOwned[wtIndex (unit, slot)].get(); }
    juce::String wavetableName (int unit = 0, int slot = kWtSlot) const { return wtName[wtIndex (unit, slot)]; }
    /** "wavetablePath" / "wavetablePath2" for Morphic's own slot (as before), "..._s<N>" for the others. */
    static juce::String wavetableKey (int unit, int slot = kWtSlot)
    {
        const juce::String k = unit == 1 ? "wavetablePath2" : "wavetablePath";
        return slot == kWtSlot ? k : k + "_s" + juce::String (slot + 1);
    }

    //--- recording the output (standalone) -------------------------------------------
    juce::String startRecording (const juce::File&);
    void stopRecording();
    bool isRecording() const           { return recWriter.load() != nullptr; }
    juce::File getRecordingFile() const { return recFile; }
    int  getRecordingSeconds() const   { return isRecording() ? (int) (juce::Time::getCurrentTime() - recStart).inSeconds() : 0; }

private:
    void timerCallback() override;
    void handleNoteOn (const juce::MidiMessage&) noexcept;
    void renderSegment (juce::AudioBuffer<float>&, int start, int len, const src::HostPosition&) noexcept;
    void loadPreferences();
    void savePreferences();
    juce::ValueTree mappingsToTree() const;
    void loadMappings (const juce::ValueTree&);

    // MIDI state shared with the audio thread.
    std::atomic<int>  midiRowMode { 0 }, midiLowestNote { 36 }, midiBank { 0 };
    std::atomic<bool> midiVelocity { true }, recordNotes { false };
    std::atomic<int>  midiCcVolume { 16 }, midiCcPan { 17 }, midiCcPitch { 18 };
    bool preListen = false, showTooltips = true;
    juce::String keyCommandsXml;
    int  rowListWidth = 0;   // 0 = automatic
    int  gridColumns = src::kDefaultSteps;
    bool monoTool = false;

    // Audio input and takes (row recording). The buffers are sized on the message thread when a
    // row is armed; the audio thread only writes into them while takeState says so.
    std::vector<float> inputCopy[2];
    std::atomic<float> inputLevel { 0.0f };
    std::atomic<juce::uint32> armedRows { 0 };
    std::atomic<int> takeState { 0 };
    std::vector<float> takeBuf[2];
    std::atomic<long long> takeFrames { 0 }, takeTarget { 0 };
    std::atomic<int> takePattern { 0 }, takeSteps { 0 }, takeStartColumn { 0 }, takeLoopStart { 0 };
    int blockBeatStart = -1, blockBeatColumn = 0;
    src::WoodClick woodClick;                                  // the metronome's voice (audio thread)
    std::array<src::Engine::ClickEvent, 64> pendingClicks {};  // this block's beats (offsets in the block)
    int numPendingClicks = 0;
    std::array<std::atomic<int>, src::kNumRows> midiInHeld {};
    std::array<std::atomic<juce::uint32>, src::kNumRows> midiInHits {};
    void noteMidiIn (const juce::MidiMessage&) noexcept;       // keeps midiInHeld / midiInHits
    void renderClicks (juce::AudioBuffer<float>&, int n) noexcept;   // audio thread: where in this block a step on a beat started
    std::atomic<juce::uint32> takeRows { 0 };   // the rows the current take goes into (set when it starts)
    int blockPassStart = -1;     // audio thread: where in this block the playing pattern started over
    double takeRate = 48000.0;
    void prepareTakeBuffers();

    std::array<mmfx::Chain, kUnits> chains;
    recursive::Modulation modulation { apvts };
    std::array<UnitRaw, kUnits> unitRaw;
    std::atomic<bool> modOn { false };
    // The sends (audio thread): each Recursive's rows, and the dry rows delayed by the effects' latency.
    std::array<std::vector<float>, 4> sendBuf;
    std::array<std::vector<float>, 2> dryDelay;
    int dryDelayPos = 0, fxLatency = 0;
    bool fxSplit = false;                                 // this block's rows went to the sends
    std::array<std::vector<float>, 2> fxListen;           // what the envelope followers hear (all of it)
    void updateLatency();
    std::array<mmfx::ModData, kMods> modData;        // message thread copy (the audio thread gets it through modulation)
    bool modWasPaused = false;
    void writeModDataToState (int i);
    void modStateLoaded();
    static size_t wtIndex (int unit, int slot)
    {
        return (size_t) (juce::jlimit (0, kUnits - 1, unit) * mmfx::Chain::kSlots + juce::jlimit (0, mmfx::Chain::kSlots - 1, slot));
    }
    std::array<std::unique_ptr<mmfx::Wavetable>, kUnits * mmfx::Chain::kSlots> wtOwned;
    std::array<juce::String, kUnits * mmfx::Chain::kSlots> wtPath, wtName;
    void installWavetable (std::unique_ptr<mmfx::Wavetable>, const juce::String& path, const juce::String& name, int unit, int slot);
    void loadWavetableFromState();
    std::array<std::atomic<bool>, kUnits> recursiveOn {};
    std::array<std::array<std::atomic<int>, mmfx::Chain::kSlots>, kUnits> recursiveOrder;
    std::array<std::array<std::atomic<int>, mmfx::Chain::kSlots>, kUnits> recursiveTypes;   // (set to 0 1 2 3 4 at start)
    int fxMaxBlock = 512;
    std::vector<float> fxScratch;
    double fxPpq = 0.0;
    bool fxWasRunning = false, fxMidiSeen = false, fxNoteOn = false;
    int fxNotesHeld = 0;
    float fxLastNote = 48.0f;
    std::array<bool, 128> fxHeld {};
    std::array<bool, kUnits> fxForceFree {};
    std::array<double, kUnits> fxFreeBpm { 120.0, 120.0 };
    void pullRecursiveParams() noexcept;
    static void applyRecursiveParams (const UnitRaw&, mmfx::Chain&,
                                      const std::array<int, mmfx::Chain::kSlots>& order,
                                      const std::array<int, mmfx::Chain::kSlots>& types,
                                      const recursive::Modulation* mod = nullptr) noexcept;
    int exportFxMode = 1;
    bool exportStems = false;
    void fxMidi (const juce::MidiMessage&) noexcept;
    void processRecursive (juce::AudioBuffer<float>&, int numSamples, const src::HostPosition&) noexcept;
    juce::ValueTree recursiveToTree() const;
    void loadRecursive (const juce::ValueTree&);
    void recordInput (const juce::AudioBuffer<float>& in, int numSamples) noexcept;

    struct CCEvent { uint8_t channel, cc, value; };
    struct RecordedNote { int pattern, row, col; src::CellValue previous; };
    std::array<CCEvent, 512> ccQueue {};
    juce::AbstractFifo ccFifo { 512 };
    std::array<RecordedNote, 256> recQueue {};
    juce::AbstractFifo recFifo { 256 };
    std::atomic<int> ccQueueOverflow { 0 };

    std::vector<MidiMapping> mappings;
    LearnTarget learning = LearnTarget::numTargets;
    float lastPlayValue = 0.0f;

    // Record burst -> one undo step (message thread).
    bool burstOpen = false;
    int  burstPattern = -1;
    src::Pattern::State burstBefore;
    juce::uint32 lastRecordedMs = 0;
    // CC edits on cells -> one undo step.
    bool ccEditOpen = false;
    juce::uint32 lastCcEditMs = 0;

    // Recording the output.
    juce::TimeSliceThread recThread { "Sourceweaver recorder" };
    std::unique_ptr<juce::AudioFormatWriter::ThreadedWriter> recWriterOwner;
    std::atomic<juce::AudioFormatWriter::ThreadedWriter*> recWriter { nullptr };
    std::atomic<int> recBusy { 0 };
    juce::File recFile;
    juce::Time recStart;
    void resetSlotInfo (int slot);
    bool writeWavSlice (juce::AudioFormatReader&, juce::int64 start, juce::int64 length, const juce::File& out,
                        juce::StringArray& errors);
    juce::ValueTree slotToTree (int slot, const juce::File& savedAs) const;
    void loadSlotFromTree (const juce::ValueTree&, const juce::File& loadedFrom);
    void applyState (const juce::ValueTree& state);

    src::Engine engine;
    PatternHistory history { engine.getPattern() };
    juce::AudioFormatManager formats;
    juce::Random random;
    std::array<juce::String, src::kNumSlots> slotNames;
    std::array<juce::File,   src::kNumSlots> slotFiles;
    std::array<int, src::kNumSlots> roleOverride = makeAutoRoles();
    static std::array<int, src::kNumSlots> makeAutoRoles() { std::array<int, src::kNumSlots> a; a.fill (kAutoRole); return a; }
    std::vector<Missing> missing;
    juce::File projectFile;
    juce::ValueTree lastState;          // standalone: the session saved when the app last closed
    bool applyingLastState = false;
    SliceToGrid sliceToGrid = SliceToGrid::off;
    std::vector<float> scratch;   // only used if a host gives us a mono output
    juce::MidiBuffer midiOutBuffer;   // notes sent by the MIDI sequencer (reserved in prepareToPlay)
    void collectMidiOut (int offset) noexcept;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceweaverProcessor)
};
