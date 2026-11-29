#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "source/Engine.h"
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

    // Saving inside the DAW project arrives in phase 4.
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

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

    void auditionSlot (int slot) { engine.audition (slot, 0.8f, 0.0f, 0.0f); }

private:
    void timerCallback() override { engine.collectGarbage(); }

    src::Engine engine;
    PatternHistory history { engine.getPattern() };
    juce::AudioFormatManager formats;
    juce::Random random;
    std::array<juce::String, src::kNumSlots> slotNames;
    std::array<juce::File,   src::kNumSlots> slotFiles;
    std::vector<float> scratch;   // only used if a host gives us a mono output

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourcererProcessor)
};
