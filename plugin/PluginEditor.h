#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "GridView.h"
#include "RowList.h"
#include "LoopBar.h"
#include "KeyCommands.h"
#include "SoundPanel.h"
#include "ToolPanels.h"
#include "PatternStrip.h"
#include "Look.h"
#include "recursive/RecursiveUI.h"
#include "recursive/ModPanel.h"

/** A number you drag up/down or scroll to change, or double-click to type.
    Hold Ctrl for fine steps. */
class NumberBox : public juce::Label
{
public:
    NumberBox (double minValue, double maxValue, double coarsePerPixel, double finePerPixel);

    void   setValue (double v, juce::NotificationType = juce::sendNotification);
    double getValue() const { return value; }
    void   setDefaultValue (double v) { defaultValue = v; }
    void   setRange (double lo, double hi) { minV = lo; maxV = hi; setValue (value, juce::dontSendNotification); }
    /** Values land on whole units (dragging, scrolling, typing); with Shift held, on `fineUnit` (0 = off). */
    void   setSnap (double unit, double fineUnit) { snapUnit = unit; snapFine = fineUnit; }

    std::function<void()> onValueChange;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void paint (juce::Graphics&) override;

private:
    void textWasEdited() override;
    juce::String format (double v) const;

    double minV, maxV, coarse, fine;
    double value = 0.0, defaultValue = 0.0, dragStart = 0.0, rawDrag = 0.0, snapUnit = 0.0, snapFine = 0.0;
    double snapped (double v, bool fine) const;
    float  anchorY = 0.0f;
    bool   dragged = false;
};

//==============================================================================
/** A button you click (e.g. to export) or drag out of the window (e.g. into a DAW track). */
class DragOutButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    std::function<juce::File()> onDragOut;   // makes the file to drag (empty = nothing to drag)
    std::function<juce::StringArray()> onDragOutFiles;   // or several files at once (used first when set)

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragging || e.getDistanceFromDragStart() < 8 || ! (onDragOut || onDragOutFiles)) { juce::TextButton::mouseDrag (e); return; }
        dragging = true;
        setState (juce::Button::buttonNormal);
        juce::StringArray files;
        if (onDragOutFiles) files = onDragOutFiles();
        else if (const auto f = onDragOut(); f.existsAsFile()) files.add (f.getFullPathName());
        if (! files.isEmpty())
            juce::DragAndDropContainer::performExternalDragDropOfFiles (files, false, this);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (dragging) { dragging = false; setState (juce::Button::buttonNormal); return; }   // a drag is not a click
        juce::TextButton::mouseUp (e);
    }

private:
    bool dragging = false;
};

class SourceweaverEditor;

/** The empty space next to the grid when the window is wide: a faint plus that hides a few secrets. */
class VoidPad : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit VoidPad (bool plus = true) : drawPlus (plus) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    std::function<void()> onClick;
    bool drawPlus;
    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { repaint(); }
    void mouseUp (const juce::MouseEvent& e) override  { if (e.mouseWasClicked() && onClick) onClick(); }
};

/** MIDI Learn mode: covers the window, outlines the controls a knob can move, and links them. */
class LearnOverlay : public juce::Component
{
public:
    LearnOverlay (SourceweaverProcessor&, std::function<void()> onDone);
    void setTargets (std::vector<std::pair<SourceweaverProcessor::LearnTarget, juce::Component*>> t) { targets = std::move (t); repaint(); }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void resized() override;

private:
    SourceweaverProcessor& proc;
    std::vector<std::pair<SourceweaverProcessor::LearnTarget, juce::Component*>> targets;
    juce::TextButton done { "Done" };
    juce::Rectangle<int> areaOf (juce::Component*) const;
};

//==============================================================================
class SourceweaverEditor : public juce::AudioProcessorEditor,
                        public juce::FileDragAndDropTarget,
                        private juce::ChangeListener,
                        private juce::Timer
{
public:
    explicit SourceweaverEditor (SourceweaverProcessor&);
    ~SourceweaverEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void visibilityChanged() override;
    void mouseDown (const juce::MouseEvent&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    GridView& getGrid() { return grid; }   // for the headless test
    NumberBox& getLengthBoxForTest() { return lengthBox; }
    /** For Recursive's knobs (right-click = modulate): the processor, and a line in the status bar. */
    SourceweaverProcessor& processor() { return proc; }
    void showHint (const juce::String& text);
    /** Redraws the modulation bands on the knobs now (while a modulation amount is being dragged). */
    void refreshModRings() { if (rack != nullptr || rack2 != nullptr) updateModRings(); }
    RowList& getRowList() { return rowList; }   // for the headless test
    LoopBar& getLoopBar() { return loopBar; }
    KeyCommandSet& getCommandsForTest() { return commands; }
    SettingsOverlay* getSettingsForTest() { return settings.get(); }
    void openSettings();
    void closeSettings();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void togglePlay();
    void updatePlayButton();
    void updateUndoButtons();
    void doUndo();
    void doRedo();
    void editPattern (const std::function<void()>& change);   // one undo step

    void showSourceMenu();
    void chooseFiles();
    void chooseFolder();
    void chooseRandomFolder();
    void rerollRandom();
    void chooseFileToSlice (bool randomPlaces);
    void chooseFileForRow (int row);
    void reportErrors (const juce::StringArray& errors, const juce::String& title = "Some files were not loaded");
    void confirm (const juce::String& title, const juce::String& message, const juce::String& okText,
                  std::function<void()> action);
    void setHoverText (int row, int col);
    void selectTool (GridView::Tool);
    void fillTimingChoices();   // labels depend on the current grid step
    int  lastQuantizeForTiming = -1;
    juce::Array<juce::File> expandDroppedFiles (const juce::StringArray& paths) const;

    SourceweaverProcessor& proc;
    juce::SharedResourcePointer<look::LookAndFeel> lnf;   // also the default look, so dialogs and pop-ups match

    juce::TextButton playButton { "Play" };
    juce::TextButton undoButton { "Undo" }, redoButton { "Redo" };
    juce::TextButton guideButton { "Guide" };
    juce::TextButton preListenButton { "Pre-listen" };
    juce::Label quantizeLabel, tempoLabel, volumeLabel;
    juce::Slider quantize;             // Speed: how long one column lasts (a slider over the note lengths)
    juce::TextButton tapButton { "Tap" };
    juce::TextButton clickButton { "Click" };   // the metronome
    std::vector<double> tapTimes;      // Tap tempo: the last few taps (ms)
    void tapTempo();
    juce::Label drawGridLabel;
    juce::ComboBox drawGrid;           // Grid: what new steps snap to, and the guide lines
    NumberBox tempo { src::kMinTempo, src::kMaxTempo, 0.5, 0.02 };
    juce::TextButton sourceButton { "Create source" };
    juce::Slider volume;

    juce::TextButton drawButton { "Draw" }, lineButton { "Line" }, eraseButton { "Eraser" }, selectButton { "Select" },
                     moveButton { "Move" }, timingButton { "Timing" }, chanceButton { "Chance" }, monoButton { "Mono" },
                     tooltipsButton { "Tooltips" };
    void setTooltipsOn (bool on);
    juce::Label eraserLabel, variationLabel, timingToolLabel, chanceToolLabel, moveHint;
    juce::Slider eraserSize, variation, chanceValue;
    juce::ComboBox timingChoice;
    juce::TextButton copyButton { "Copy" }, cutButton { "Cut" }, pasteButton { "Paste" }, duplicateButton { "Dup" },
                     repeatButton { "Repeat" };
    NumberBox repeatCount { 1, 31, 0.1, 0.05 };
    juce::TextButton functionButton { "Function" }, mutateButton { "Mutate" }, curveButton { "Curve" };
    juce::TextButton clearGridButton { "Clear Grid" };

    // Phase 4: patterns and files.
    PatternStrip patternStrip;
    juce::Label lengthLabel;
    NumberBox lengthBox { 1, src::kNumSteps, 0.15, 0.05 };
    juce::TextButton syncButton { "Sync" }, fileButton { "File" };
    int shownPattern = -1, shownLength = -1;
    bool shownHostTempo = false;
    void refreshPatternControls();
    void showFileMenu();
    void openProject();
    void saveProject (bool askForName);
    void savePatternFile (int pattern);
    void loadPatternFile (int pattern);
    void saveSourceFile();
    void loadSourceFile();
    void afterLoad (const juce::String& error);
    void askAboutMissing();
    void loadDroppedSourceweaverFile (const juce::File&);

    MutatePanel::State mutateState;
    src::CurveSettings curveSettings;
    src::GenSettings genSettings;
    juce::TextButton generateButton { "Pattern" };
    juce::TextButton clearSourceButton { "Clear" }, saveSourceButton { "Save" }, loadSourceButton { "Load" };
    void showGenerateMenu();

    // Phase 6: MIDI, export, recording.
    juce::TextButton midiButton { "MIDI" }, recButton { "Rec" };
    juce::Label exportLabel;
    DragOutButton wavButton { ".wav" }, midButton { ".mid" };
    juce::TextButton fxModeButton;   // DRY / WET: shown while Recursive is on
    juce::TextButton stemsButton;    // ALL (one file) / STEMS (one file per row)
    void updateStemsButton();
    void updateFxModeButton();
    std::unique_ptr<LearnOverlay> learnOverlay;
    void showMidiMenu();
    void showMidiSettings();
    void exportWavDialog();
    void exportMidiDialog();
    void toggleRecording();
    void setLearnMode (bool on);
    bool applyCellControl (int which, float value01);
public:
    bool isLearning() const { return learnOverlay != nullptr; }
    void startLearnForTest() { setLearnMode (true); }
private:
public:
    void openGenerator (src::GenKind);   // public for the headless test
private:
    void showFunctionMenu();
    void openMutate();
    void openCurve();
    void updateSelectButtons();
    void keepKeyboardHere (juce::Component&);   // buttons etc. never take the keys (Space = play)
    void showSecretMenu (juce::Component* target);
    juce::Image backdrop;                      // the textured wall behind everything
    juce::Rectangle<int> sigilArea;
    VoidPad voidPad, brandPad { false };
    VoidPad plus2Pad, modPad;                    // beside the rack: a second Recursive; under it: Recursive Mod
    // Recursive (and Recursive 2), when they have been called out of the void.
    std::unique_ptr<recursive::Rack> rack, rack2;
    std::unique_ptr<recursive::ModulePage> modulePage;
    std::unique_ptr<recursive::ModCard> modCard; // Recursive Mod, under the racks: MATRIX and the modulators
    std::unique_ptr<ModPanel> modPanel;          // Recursive Mod's modulators, in its card (modCardView)
    std::unique_ptr<ModPanel> modMatrix;         // the mod matrix: far-right column, or the module page's place
    juce::Viewport modCardView;                  // scrolls the modulators inside the card
    std::unique_ptr<recursive::Rack> makeRack (int unit);
    recursive::Rack* rackFor (int unit) { return unit == 1 ? rack2.get() : rack.get(); }
    juce::TextButton modPageButton { "MATRIX" };   // shows the mod matrix in the module page's place
    bool modPageOpen = false, modColumnShown = false;
    juce::Viewport pageView, modView;
    void showModulation (bool show);
    void closeModulation();
    void updateModRings();                       // knobs show where the modulators push them
    void syncRecursive();               // shows / hides the rack to match the processor
    void showModulePage (int moduleId, int unit = 0); // -1 = back to the Sound panel
public:
    recursive::Rack* getRackForTest() { return rack.get(); }
    recursive::Rack* getRack2ForTest() { return rack2.get(); }
    recursive::ModCard* getModCardForTest() { return modCard.get(); }
    bool plus2ShownForTest() const { return plus2Pad.isVisible(); }
    bool modPlusShownForTest() const { return modPad.isVisible(); }
    void showModulePageForTest (int moduleId, int unit) { showModulePage (moduleId, unit); }
    SoundPanel& getSoundPanelForTest() { return soundPanel; }
    bool voidShownForTest() const { return voidPad.isVisible(); }
    bool modShownForTest() const { return modView.isVisible(); }
    bool pageShownForTest() const { return pageView.isVisible(); }
    recursive::ModulePage* getModulePageForTest() { return modulePage.get(); }
    ModPanel* getModPanelForTest() { return modPanel.get(); }
    ModPanel* getModMatrixForTest() { return modMatrix.get(); }
    juce::TextButton& getModPageButtonForTest() { return modPageButton; }
    void showModulationForTest (bool show) { showModulation (show); }
    void updateModRingsForTest() { updateModRings(); }
    void showSecretMenuForTest (int choice) { applySecret (choice); }
private:
    void applySecret (int choice);
    void fitGridToLength();   // 64 columns only while the pattern is longer than 32 steps
    void toggleGridWidth();   // 32 <-> 64 columns (Ctrl+Shift+G)
    int shownGridColumns = -1;

    RowList rowList;
    GridView grid;
    LoopBar loopBar { proc };   // above the grid: loop start / end, drag to move the loop

    // Key commands (PluginCommands.cpp) and the Settings page that changes them.
    KeyCommandSet commands { "Sourceweaver" };
    std::unique_ptr<SettingsOverlay> settings;
    void registerCommands();
    void pressButton (juce::Button&);
    void nudgeLoop (int dStart, int dEnd);
    void fileAction (int item);   // the File menu's items (1 = New ... 11 = Close)
    juce::String keysFor (const juce::String& id) const;
    SoundPanel soundPanel;
    juce::String statusText;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> captions;   // group captions (set in resized)
    juce::Rectangle<int> brandArea;
    int statusTextRight = 0;   // where the status text must stop (the option buttons start)
    int lastVoiceCount = -1;

    juce::File lastFolder, randomFolder;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::TooltipWindow> tooltips;   // none while tooltips are switched off

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceweaverEditor)
};
