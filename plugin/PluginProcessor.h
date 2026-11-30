#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "source/Engine.h"
#include "source/Generators.h"
#include "PatternHistory.h"

#include <array>

/** Wraps the JUCE-free engine and owns the Source (sample slots + their names/files). */
class SourcererProcessor : public juce::AudioProcessor,
                           public juce::ChangeBroadcaster,
                           private juce::Timer
{
public:
    SourcererProcessor();
    ~SourcererProcessor() override;

    //--- AudioProcessor -------------------------------------------------------
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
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

    //--- patterns (message thread) -------------------------------------------------
    /** Shows / edits a pattern; while playing, playback moves to it at the end of the current pass.
        Undo history starts fresh for each pattern. */
    void selectPattern (int index);
    bool isPatternEmpty (int index);

    //--- files: project (.srcproj), pattern (.srcpat), source (.src) -------------
    static juce::File getUserFolder (const juce::String& sub);   // Documents/Sourcerer/<sub>, created if needed
    juce::ValueTree projectToTree (const juce::File& savedAs = {});
    juce::ValueTree patternToTree (int pattern, const juce::File& savedAs = {});
    juce::ValueTree sourceToTree (const juce::File& savedAs = {});
    /** Loading returns an error message (empty = fine). Missing samples are listed in getMissing(). */
    juce::String loadProjectTree (const juce::ValueTree&, const juce::File& loadedFrom = {});
    juce::String loadPatternTree (int pattern, const juce::ValueTree&);
    juce::String loadSourceTree (const juce::ValueTree&, const juce::File& loadedFrom = {});

    juce::String saveToFile (const juce::ValueTree&, const juce::File&);
    /** Reads any Sourcerer file and loads it (a pattern goes into the selected pattern, as one undo step). */
    juce::String loadFile (const juce::File&);
    static bool isSourcererFile (const juce::File& f) { return f.hasFileExtension ("srcproj;srcpat;src"); }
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
        saved as .wav files in Documents/Sourcerer/Waves. At most maxCount files. */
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
    /** Cuts one long file into 32 equal slices, saves them as .wav files (in
        Documents/Sourcerer/Waves) and loads them into the 32 rows. */
    int sliceFileIntoSource (const juce::File& file, juce::StringArray& errors,
                             const juce::File& outputRoot = getSlicesFolder());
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

private:
    void timerCallback() override { engine.collectGarbage(); }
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
    SliceToGrid sliceToGrid = SliceToGrid::off;
    std::vector<float> scratch;   // only used if a host gives us a mono output

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourcererProcessor)
};
