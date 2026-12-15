#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

/** Waveform of one sound with draggable start/end trim handles. */
class WaveformView : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit WaveformView (SourceweaverProcessor&);
    void setSlot (int slot);
    std::function<void()> onTrimChanged;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    void rebuildPeaks();
    float xFor (float fraction) const;

    SourceweaverProcessor& proc;
    int slot = 0;
    const src::SampleData* cachedSample = nullptr;
    int cachedWidth = 0;
    std::vector<std::pair<float, float>> peaks;
    int dragging = 0;   // 1 = start handle, 2 = end handle
};

//==============================================================================
/** Settings for the selected row's sound (right-hand panel). */
class SoundPanel : public juce::Component
{
public:
    explicit SoundPanel (SourceweaverProcessor&);

    void setSlot (int slot);
    /** Several sounds: `main` is shown, and every change is applied to all of `all`. */
    void setSlots (int main, const std::vector<int>& all);
    int  getSlot() const { return slot; }
    const std::vector<int>& getSlots() const { return slots; }

    // For the headless test: switch a choice exactly as a click would.
    void clickIndependent() { independent.setToggleState (true, juce::dontSendNotification); push (Field::pitch); }
    void clickLoopForTest (bool on) { (on ? loop : oneShot).setToggleState (true, juce::dontSendNotification); push (Field::playback); }
    void clickSubHitsForTest (bool cont) { (cont ? continueHits : restartHits).setToggleState (true, juce::dontSendNotification); push (Field::subHits); }
    bool subHitsContinueShown() const { return continueHits.getToggleState(); }
    void clickFxForTest (int route) { fxButtons[(size_t) route].setToggleState (true, juce::dontSendNotification); push (Field::fx); }
    bool fxShownForTest() const { return fxLabel.isVisible(); }
    void setGainForTest (double db) { gain.setValue (db, juce::sendNotificationSync); }
    /** Re-reads the name and settings (after loading a new file, for example). */
    void refresh();

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    enum class Field { playback, pitch, voices, subHits, fx, overlapCount, gain, fadeIn, fadeOut,
                       midiOutput, midiNote, midiChannel, midiLength };
    void push (Field);
    std::vector<int> slots { 0 };
    void setupChoice (juce::TextButton& a, juce::TextButton& b, int group, const char* tipA, const char* tipB);
    void setupSlider (juce::Slider& s, juce::Label& l, const juce::String& name, double lo, double hi, double step,
                      double skewMid, const juce::String& suffix, const juce::String& tip);

    SourceweaverProcessor& proc;
    int slot = 0;
    bool updating = false;

    juce::Label title;
    juce::TextButton listen { "Listen" };
    WaveformView wave;
    juce::Label playbackLabel, pitchLabel, voicesLabel, subHitsLabel;
    juce::TextButton oneShot { "One-shot" }, loop { "Loop" };
    juce::TextButton tape { "Tape" }, independent { "Independent" };
    juce::TextButton cut { "Cut" }, overlap { "Overlap" };
    juce::TextButton restartHits { "Restart" }, continueHits { "Continue" };
    // FX: which Recursive the row plays into (shown while a Recursive is out of the void).
    juce::Label fxLabel;
    std::array<juce::TextButton, 4> fxButtons { juce::TextButton { "1" }, juce::TextButton { "2" },
                                                juce::TextButton { "1+2" }, juce::TextButton { "Dry" } };
    bool fxRowShown = false;
    juce::Slider overlapCount, gain, fadeIn, fadeOut;
    juce::Label overlapLabel, gainLabel, fadeInLabel, fadeOutLabel;
    juce::Label help;
    juce::Rectangle<int> sampleCaption;

    // MIDI sequencer: what this row sends when it has no sample (or is set to MIDI).
    juce::Label midiHeader, outputLabel, noteLabel, channelLabel, lengthLabel;
    juce::ComboBox output;
    juce::Slider note, channel, length;
    juce::TextButton layoutButton { "Note layout..." };
    void showLayoutMenu();
    void updateEnabled();
public:
    void setRowOutputForTest (int index) { output.setSelectedItemIndex (index, juce::sendNotificationSync); }
    void setNoteForTest (int n) { note.setValue (n, juce::sendNotificationSync); }
};
