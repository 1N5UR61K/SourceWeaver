#include "PluginEditor.h"
#include "CellEditor.h"
#include "source/Timing.h"

namespace
{
constexpr int kPatternBar = 50;   // the logo row (with the pattern buttons)
constexpr int kMinVoid = 150;     // narrower than this, the space next to the grid stays plain
constexpr int kTopBar = 54, kToolBar = 50, kStatusBar = 28, kRowListWidth = 240, kMargin = 10, kSoundPanelWidth = 290;
constexpr int kModPanelWidth = 430, kModulatorsHeight = 520;   // Recursive's modulators (MOD 1-4 and the selected one)
constexpr int kCaption = 14;   // the small spaced-capitals caption above each group of controls

void styleLabel (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::textDim);
    l.setJustificationType (juce::Justification::centredRight);
}

/** The Speed as a multiplier: "1x", "2x", "1.5x", "1/2x", "3/4x". */
juce::String speedText (int noteIndex)
{
    const double m = src::speedMultiplier (noteIndex);
    if (std::abs (m - std::round (m)) < 1.0e-6) return juce::String ((int) std::lround (m)) + "x";
    if (m > 1.0) return juce::String (m, 2).trimCharactersAtEnd ("0") + "x";
    for (int d = 2; d <= 48; ++d)
        if (const double n = m * d; std::abs (n - std::round (n)) < 1.0e-6)
            return juce::String ((int) std::lround (n)) + "/" + juce::String (d) + "x";
    return juce::String (m, 2) + "x";
}
} // namespace

//==============================================================================
NumberBox::NumberBox (double minValue, double maxValue, double coarsePerPixel, double finePerPixel)
    : minV (minValue), maxV (maxValue), coarse (coarsePerPixel), fine (finePerPixel)
{
    setEditable (false, true, false);   // double-click to type
    setJustificationType (juce::Justification::centred);
    setColour (juce::Label::textColourId, look::text);
    setColour (juce::Label::backgroundColourId, look::background);
    setColour (juce::Label::outlineColourId, look::lineBar);
    setColour (juce::Label::backgroundWhenEditingColourId, look::background);
    setColour (juce::Label::textWhenEditingColourId, look::text);
    setColour (juce::Label::outlineWhenEditingColourId, look::accent);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setFont (juce::FontOptions (15.0f));
}

juce::String NumberBox::format (double v) const
{
    const double rounded = std::round (v);
    return std::abs (v - rounded) < 0.005 ? juce::String ((int) rounded) : juce::String (v, 2);
}

void NumberBox::setValue (double v, juce::NotificationType n)
{
    v = juce::jlimit (minV, maxV, std::round (v * 100.0) / 100.0);
    const bool changed = v != value;
    value = v;
    setText (format (v), juce::dontSendNotification);
    if (changed && n != juce::dontSendNotification && onValueChange) onValueChange();
}

double NumberBox::snapped (double v, bool fineSnap) const
{
    const double u = fineSnap && snapFine > 0.0 ? snapFine : snapUnit;
    return u > 0.0 ? std::round (v / u) * u : v;
}

void NumberBox::mouseDown (const juce::MouseEvent& e)
{
    dragStart = value;
    rawDrag = value;
    anchorY = e.position.y;
    dragged = false;
    if (e.mods.isAltDown()) setValue (defaultValue);   // Alt-click = back to default
}

void NumberBox::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isAltDown()) return;
    dragged = true;
    if (snapUnit > 0.0)
    {
        // Snapping: whole units, or Shift's finer ones (the drag adds up underneath, so slow moves still get there).
        const bool fineSnap = e.mods.isShiftDown() || e.mods.isCtrlDown();
        rawDrag = juce::jlimit (minV, maxV, rawDrag + (anchorY - e.position.y) * (fineSnap ? fine : coarse));
        anchorY = e.position.y;
        setValue (snapped (rawDrag, fineSnap));
        return;
    }
    const double perPixel = e.mods.isCtrlDown() ? fine : coarse;
    setValue (dragStart + (anchorY - e.position.y) * perPixel);
    // Re-anchor so switching Ctrl on/off mid-drag doesn't jump.
    dragStart = value;
    anchorY = e.position.y;
}

void NumberBox::mouseUp (const juce::MouseEvent&) {}

void NumberBox::mouseDoubleClick (const juce::MouseEvent& e)
{
    juce::Label::mouseDoubleClick (e);
}

void NumberBox::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : -w.deltaX;
    if (d == 0.0f) return;
    if (snapUnit > 0.0)
    {
        const bool fineSnap = e.mods.isShiftDown() || e.mods.isCtrlDown();
        const double u = fineSnap && snapFine > 0.0 ? snapFine : snapUnit;
        // To the next whole unit up or down (from 31.75, a whole step up is 32).
        setValue (d > 0 ? std::floor (value / u + 1.0e-6) * u + u : std::ceil (value / u - 1.0e-6) * u - u);
        return;
    }
    const double step = e.mods.isCtrlDown() ? 0.1 : 1.0;
    setValue (value + (d > 0 ? step : -step));
}

void NumberBox::textWasEdited()
{
    const auto t = getText().retainCharacters ("0123456789.,").replaceCharacter (',', '.');
    if (t.isNotEmpty()) setValue (snapped (t.getDoubleValue(), true));
    else setValue (value, juce::dontSendNotification);
}

void NumberBox::paint (juce::Graphics& g)
{
    juce::Label::paint (g);
    // Small up/down arrows to hint that it can be dragged.
    auto r = getLocalBounds().toFloat().removeFromRight (12.0f).reduced (2.0f, 8.0f);
    juce::Path p;
    p.addTriangle (r.getCentreX(), r.getY(), r.getRight(), r.getCentreY() - 1.0f, r.getX(), r.getCentreY() - 1.0f);
    p.addTriangle (r.getX(), r.getCentreY() + 1.0f, r.getRight(), r.getCentreY() + 1.0f, r.getCentreX(), r.getBottom());
    g.setColour (look::textDim);
    g.fillPath (p);
}

void VoidPad::paint (juce::Graphics& g)
{
    if (! drawPlus) return;
    // A faint plus, big and centred, that wakes up a little under the mouse.
    const bool over = isMouseOver();
    const auto c = getLocalBounds().toFloat().getCentre();
    const float s = juce::jlimit (22.0f, 70.0f, (float) juce::jmin (getWidth(), getHeight()) * 0.16f);
    juce::Path p;
    p.startNewSubPath (c.x - s, c.y); p.lineTo (c.x + s, c.y);
    p.startNewSubPath (c.x, c.y - s); p.lineTo (c.x, c.y + s);
    look::glowStroke (g, p, look::brass.withAlpha (over ? 0.55f : 0.16f), over ? 1.4f : 1.1f);
    g.setColour (look::brass.withAlpha (over ? 0.5f : 0.14f));
    for (auto pt : { juce::Point<float> (c.x - s, c.y), juce::Point<float> (c.x + s, c.y),
                     juce::Point<float> (c.x, c.y - s), juce::Point<float> (c.x, c.y + s) })
        g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (pt));
}

//==============================================================================
SourceweaverEditor::SourceweaverEditor (SourceweaverProcessor& p)
    : AudioProcessorEditor (p), proc (p), patternStrip (p), rowList (p), grid (p), soundPanel (p)
{
    setLookAndFeel (&lnf.get());
    juce::LookAndFeel::setDefaultLookAndFeel (&lnf.get());
    auto& engine = proc.getEngine();
    lastFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    //--- top bar --------------------------------------------------------------
    playButton.setTooltip ("Start / stop the sequencer (Space bar).");
    playButton.onClick = [this] { togglePlay(); };
    addAndMakeVisible (playButton);

    undoButton.setTooltip ("Undo the last change to the grid (Ctrl+Z). Works while playing.");
    undoButton.onClick = [this] { doUndo(); };
    redoButton.setTooltip ("Redo (Ctrl+Y or Ctrl+Shift+Z).");
    redoButton.onClick = [this] { doRedo(); };
    addAndMakeVisible (undoButton);
    addAndMakeVisible (redoButton);

    guideButton.setClickingTogglesState (true);
    guideButton.setToggleState (true, juce::dontSendNotification);
    guideButton.setTooltip ("Show beat lines and the 4 x 4 areas (each area = 8 steps x 8 rows).");
    guideButton.onClick = [this] { grid.setGuide (guideButton.getToggleState()); };
    addAndMakeVisible (guideButton);

    preListenButton.setClickingTogglesState (true);
    preListenButton.setToggleState (proc.getPreListen(), juce::dontSendNotification);
    preListenButton.setTooltip ("Pre-listen: hear each sample (or MIDI row) as soon as the mouse moves over its name,\n"
                                "or as you go through the rows with the Up / Down arrow keys.");
    preListenButton.onClick = [this] { proc.setPreListen (preListenButton.getToggleState()); };
    addAndMakeVisible (preListenButton);

    styleLabel (quantizeLabel, "Speed");
    addAndMakeVisible (quantizeLabel);
    for (int i = 0; i < src::getNumNoteLengths(); ++i)
        drawGrid.addItem (src::getNoteLength (i).name, i + 1);
    quantize.setSliderStyle (juce::Slider::LinearHorizontal);
    quantize.setRange (0.0, (double) (src::getNumNoteLengths() - 1), 1.0);
    quantize.setTextBoxStyle (juce::Slider::TextBoxRight, true, 46, 22);
    quantize.textFromValueFunction = [] (double v) { return speedText (src::speedNoteIndexAt ((int) std::lround (v))); };
    quantize.valueFromTextFunction = [] (const juce::String& s)
    {
        const double want = s.retainCharacters ("0123456789./").contains ("/")
                                ? s.upToFirstOccurrenceOf ("/", false, false).getDoubleValue()
                                      / juce::jmax (1.0, s.fromFirstOccurrenceOf ("/", false, false).getDoubleValue())
                                : s.getDoubleValue();
        int best = src::speedPositionOf (src::getDefaultQuantizeIndex());
        for (int p = 0; p < src::getNumNoteLengths(); ++p)
            if (std::abs (src::speedMultiplier (src::speedNoteIndexAt (p)) - want)
                < std::abs (src::speedMultiplier (src::speedNoteIndexAt (best)) - want)) best = p;
        return (double) best;
    };
    quantize.setValue (src::speedPositionOf (engine.getQuantizeIndex()), juce::dontSendNotification);
    quantize.setDoubleClickReturnValue (true, src::speedPositionOf (src::getDefaultQuantizeIndex()));
    quantize.updateText();
    quantize.setTooltip ("Speed: how fast the pattern plays, slow on the left, fast on the right (1x = normal, 2x = twice as fast).\n"
                         "It only changes the speed: what you draw (the Grid) stays the same.\n"
                         "While playing, it stays on the beat: wherever you stop it, it is in time with the BPM.\n"
                         "Double-click for 1x.");
    quantize.onValueChange = [this]
    {
        auto& e = proc.getEngine();
        const int now = src::speedNoteIndexAt ((int) std::lround (quantize.getValue()));
        if (now == e.getQuantizeIndex()) return;
        e.setQuantizeIndex (now);
        grid.repaint();
    };
    addAndMakeVisible (quantize);

    styleLabel (drawGridLabel, "Grid");
    addAndMakeVisible (drawGridLabel);
    drawGrid.setSelectedId (proc.getDrawGridIndex() + 1, juce::dontSendNotification);
    drawGrid.setScrollWheelEnabled (true);
    drawGrid.setTooltip ("Grid: the size of every new step and where it goes, and the guide lines on the grid.\n"
                         "One column is a 1/16: Grid 1/8 draws steps 2 columns long on every 2nd column, 1/32 draws\n"
                         "half-column steps on every half column, 1/16T draws triplets. Drawing, lines and the Line tool all follow it.\n"
                         "Dragging a step's right edge snaps to it too (hold Shift for the finest steps).\n"
                         "It doesn't change the playback speed.");
    drawGrid.onChange = [this] { proc.setDrawGridIndex (drawGrid.getSelectedId() - 1); grid.repaint(); };
    addAndMakeVisible (drawGrid);

    styleLabel (tempoLabel, "BPM");
    addAndMakeVisible (tempoLabel);
    tempo.setValue (engine.getTempo(), juce::dontSendNotification);
    tempo.setDefaultValue (src::kDefaultTempo);
    tempo.setTooltip ("Tempo, 1 to 360 BPM.\nDrag up/down or scroll to change it (hold Ctrl for fine steps).\n"
                      "Double-click to type a value. Alt-click goes back to 120.");
    tempo.onValueChange = [this] { proc.getEngine().setTempo ((float) tempo.getValue()); };
    addAndMakeVisible (tempo);
    tapButton.setTooltip ("Tap tempo: click it in time (at least twice); the BPM follows your taps.");
    tapButton.onClick = [this] { tapTempo(); };
    addAndMakeVisible (tapButton);
    clickButton.setClickingTogglesState (true);
    clickButton.setToggleState (proc.getClickOn(), juce::dontSendNotification);
    clickButton.setTooltip ("Metronome: a warm woodblock click on every beat while playing (beat 1 of each bar a little higher).\n"
                            "Only for listening: it is not recorded or exported, and the effects don't touch it.");
    clickButton.onClick = [this] { proc.setClickOn (clickButton.getToggleState()); };
    addAndMakeVisible (clickButton);

    styleLabel (lengthLabel, "Steps");
    addAndMakeVisible (lengthLabel);
    lengthBox.setSnap (1.0, 0.25);   // whole steps; Shift: quarter steps (the last step is cut)
    lengthBox.setValue (engine.getPatternSteps(), juce::dontSendNotification);
    lengthBox.setDefaultValue (src::kDefaultSteps);
    lengthBox.setTooltip ("Length of this pattern, in steps (e.g. 12 or 24 for 3/4): where its loop ends.\n"
                          "Steps after the end (or before the loop start, on the bar above the grid) are kept, shaded, but don't play.\n"
                          "Up to 64: going past 32 widens the grid to 64 columns.\n"
                          "Drag up/down or scroll: whole steps. Hold Shift for quarter steps (e.g. 31.75: the last step is cut short).\n"
                          "Double-click to type, Alt-click for 32.");
    lengthBox.onValueChange = [this]
    {
        proc.getEngine().setPatternQuarters ((int) std::lround (lengthBox.getValue() * 4.0));
        fitGridToLength();
        grid.repaint();
    };
    addAndMakeVisible (lengthBox);

    syncButton.setClickingTogglesState (true);
    syncButton.setToggleState (engine.getSyncToHost(), juce::dontSendNotification);
    syncButton.setTooltip ("Sync: follow the DAW's tempo, play/stop and song position.\n"
                           "Off: use each pattern's own tempo, and start/stop with the Play button only.");
    syncButton.onClick = [this] { proc.getEngine().setSyncToHost (syncButton.getToggleState()); };
    addChildComponent (syncButton);
    syncButton.setVisible (proc.wrapperType != juce::AudioProcessor::wrapperType_Standalone);

    fileButton.setTooltip ("New, open and save projects (everything), patterns and Sources.\n"
                           "Ctrl+S saves the project, Ctrl+O opens one.");
    fileButton.onClick = [this] { showFileMenu(); };
    addAndMakeVisible (fileButton);

    patternStrip.onChanged = [this] { refreshPatternControls(); grid.repaint(); updateUndoButtons(); };
    patternStrip.onSaveRequest = [this] (int i) { savePatternFile (i); };
    patternStrip.onLoadRequest = [this] (int i) { loadPatternFile (i); };
    addAndMakeVisible (patternStrip);

    sourceButton.setTooltip ("Create a source of sounds (the 32 sounds, one per row): add files or a folder,\n"
                             "pick at random from a folder tree, or slice one long file (in order or at random places).");
    sourceButton.onClick = [this] { showSourceMenu(); };
    addAndMakeVisible (sourceButton);
    clearSourceButton.setTooltip ("Remove all 32 sounds from the Source (the steps on the grid are kept).");
    clearSourceButton.onClick = [this]
    {
        confirm ("Clear Source", "Remove all samples from the Source?\nThe steps on the grid are kept.", "Clear", [this] { proc.clearSource(); });
    };
    saveSourceButton.setTooltip ("Save the Source (the 32 sounds and their settings) to a file, to load into other projects.");
    saveSourceButton.onClick = [this] { saveSourceFile(); };
    loadSourceButton.setTooltip ("Load a saved Source (replaces all 32 sounds; the patterns are kept).");
    loadSourceButton.onClick = [this] { loadSourceFile(); };
    for (auto* b : { &clearSourceButton, &saveSourceButton, &loadSourceButton }) addAndMakeVisible (*b);

    generateButton.setTooltip ("Generate a pattern: drum patterns, Euclidean rhythms, Fibonacci / golden ratio,\n"
                               "random walks, density, cellular automata, 'learn from this', polymeters and scales.\n"
                               "They write into the selection or the chosen rows, live, as one Undo step.");
    generateButton.onClick = [this] { showGenerateMenu(); };
    addAndMakeVisible (generateButton);

    //--- Phase 6: MIDI, export, recording ----------------------------------------
    midiButton.setTooltip ("MIDI: record notes into the pattern, choose the bank, MIDI Learn\n"
                           "(link knobs and faders to controls), and MIDI settings.");
    midiButton.onClick = [this] { showMidiMenu(); };
    addAndMakeVisible (midiButton);

    recButton.setTooltip ("Record what you hear to a .wav file in Documents\\Sourceweaver\\Output.\nClick again to stop.");
    recButton.onClick = [this] { toggleRecording(); };
    addChildComponent (recButton);
    recButton.setVisible (proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone);

    styleLabel (exportLabel, "Export");
    addAndMakeVisible (exportLabel);
    wavButton.setTooltip ("Export this pattern as a .wav file (click),\nor drag it straight into a DAW track or a folder.");
    midButton.setTooltip ("Export this pattern as a MIDI file, one track per row (click),\nor drag it straight into a DAW track or a folder.");
    wavButton.onClick = [this] { exportWavDialog(); };
    midButton.onClick = [this] { exportMidiDialog(); };
    auto dragFile = [this] (bool midiFile)
    {
        juce::String err;
        const auto f = proc.makeDragFile (proc.getEngine().getSelectedPattern(), midiFile, err);
        if (err.isNotEmpty()) reportErrors ({ err }, "Export failed");
        return f;
    };
    wavButton.onDragOutFiles = [this]
    {
        juce::String err;
        const auto files = proc.makeDragWavFiles (proc.getEngine().getSelectedPattern(), err);
        if (err.isNotEmpty()) reportErrors ({ err }, "Export failed");
        return files;
    };
    fxModeButton.setTooltip ("Recursive in exports and drags:\nDRY = without the effects, WET = as you hear it.\nClick to change.");
    fxModeButton.onClick = [this]
    {
        proc.setExportFxMode ((proc.getExportFxMode() + 1) % 2);
        updateFxModeButton();
    };
    addChildComponent (fxModeButton);
    updateFxModeButton();
    stemsButton.setTooltip (".wav exports and drags:\nALL = every row in one file,\n"
                            "STEMS = one file per row that plays (in a \"stems\" folder; dragging takes them all).\nClick to change.");
    stemsButton.onClick = [this] { proc.setExportStems (! proc.getExportStems()); updateStemsButton(); };
    addAndMakeVisible (stemsButton);
    updateStemsButton();
    midButton.onDragOut = [dragFile] { return dragFile (true); };
    addAndMakeVisible (wavButton);
    addAndMakeVisible (midButton);

    proc.onCellControl = [this] (int which, float v) { return applyCellControl (which, v); };

    styleLabel (volumeLabel, "Volume");
    addAndMakeVisible (volumeLabel);
    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 22);
    volume.setRange (0.0, 1.0, 0.01);
    volume.setValue (engine.getMasterVolume(), juce::dontSendNotification);
    volume.setDoubleClickReturnValue (true, 0.8);
    volume.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    volume.valueFromTextFunction = [] (const juce::String& t) { return t.retainCharacters ("0123456789.").getDoubleValue() / 100.0; };
    volume.updateText();
    volume.setTooltip ("Master volume. A safety limiter stops the output from clipping.");
    volume.onValueChange = [this] { proc.getEngine().setMasterVolume ((float) volume.getValue()); };
    addAndMakeVisible (volume);

    //--- tool bar -------------------------------------------------------------
    drawButton.setTooltip ("Draw: click or drag to place steps. Right-click erases.\n"
                           "Drag an existing step: up/down = volume, left/right = pan, Ctrl + drag = pitch,\n"
                           "add Shift for fine moves. Alt-click opens the step's settings.\n"
                           "MIDI rows: volume = velocity, pan = mod wheel, pitch = the note.");
    lineButton.setTooltip ("Line: drag to draw a straight line of steps (uses the Variation).\n"
                           "Hold Shift for a perfectly horizontal, vertical or diagonal line.");
    eraseButton.setTooltip ("Eraser: click or drag to remove steps. Set the size next to it.");
    selectButton.setTooltip ("Select: drag a rectangle. Ctrl (or Shift) + click / drag adds to the selection.\n"
                             "Drag a selected step to change volume/pan of all selected steps (hold Ctrl while dragging = pitch).\n"
                             "Ctrl+C / X / V copy, cut, paste. Ctrl+D duplicates. Delete removes. Esc selects nothing.\n"
                             "Right-click for more. Function, Mutate and Curve work on the selection.");
    moveButton.setTooltip ("Move: drag to slide the selection (or, with nothing selected, the whole grid).\n"
                           "Ctrl + drag moves just one row left/right, Ctrl+Shift + drag just one column up/down.\n"
                           "Everything wraps around the edges. The arrow keys move by one step.");
    timingButton.setTooltip ("Timing (Repeat / Stretch): click or drag over steps to give them the timing chosen next to it.\n"
                             "Shorter than the grid = the step repeats (ratchet); longer = the sound is stretched.\n"
                             "Right-click puts steps back to the grid timing.");
    chanceButton.setTooltip ("Chance: click or drag over steps to set how likely they are to play each time round.\n"
                             "Right-click puts steps back to 100%.");
    for (auto* b : { &drawButton, &lineButton, &eraseButton, &selectButton, &moveButton, &timingButton, &chanceButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1001);
        addAndMakeVisible (*b);
    }
    drawButton.setToggleState (true, juce::dontSendNotification);
    drawButton.onClick   = [this] { selectTool (GridView::Tool::draw); };
    lineButton.onClick   = [this] { selectTool (GridView::Tool::line); };
    eraseButton.onClick  = [this] { selectTool (GridView::Tool::erase); };
    selectButton.onClick = [this] { selectTool (GridView::Tool::select); };
    moveButton.onClick   = [this] { selectTool (GridView::Tool::move); };
    timingButton.onClick = [this] { selectTool (GridView::Tool::timing); };
    chanceButton.onClick = [this] { selectTool (GridView::Tool::chance); };

    styleLabel (timingToolLabel, "Set to");
    addChildComponent (timingToolLabel);
    timingChoice.setTooltip ("The timing the Timing tool paints. The Random choices pick a different\n"
                             "repeat and/or stretch for every step you touch.");
    timingChoice.setScrollWheelEnabled (true);
    addChildComponent (timingChoice);
    fillTimingChoices();

    styleLabel (chanceToolLabel, "Set to");
    addChildComponent (chanceToolLabel);
    chanceValue.setSliderStyle (juce::Slider::LinearHorizontal);
    chanceValue.setTextBoxStyle (juce::Slider::TextBoxRight, false, 50, 22);
    chanceValue.setRange (0.0, 100.0, 1.0);
    chanceValue.setValue (50.0, juce::dontSendNotification);
    chanceValue.setTextValueSuffix (" %");
    chanceValue.setTooltip ("The chance the Chance tool paints onto steps.");
    chanceValue.onValueChange = [this] { grid.setChanceValue ((float) chanceValue.getValue() / 100.0f); };
    addChildComponent (chanceValue);

    monoButton.setClickingTogglesState (true);
    monoButton.setTooltip ("Mono: only one step per column. Drawing a step removes any other step\n"
                           "in that column, so each moment plays a single sound (good for melodies and wave sequences).\n"
                           "Pattern and Curve follow it too: they keep one step per column (the loudest new one).");
    monoButton.onClick = [this] { grid.setMono (monoButton.getToggleState()); proc.setMonoTool (monoButton.getToggleState()); };
    monoButton.setToggleState (proc.isMonoTool(), juce::dontSendNotification);   // (kept while the window is closed)
    grid.setMono (proc.isMonoTool());
    addAndMakeVisible (monoButton);
    tooltipsButton.setClickingTogglesState (true);
    tooltipsButton.setToggleState (proc.getShowTooltips(), juce::dontSendNotification);
    tooltipsButton.setTooltip ("Show these tips when the mouse rests on a control.");
    tooltipsButton.onClick = [this] { setTooltipsOn (tooltipsButton.getToggleState()); };
    addAndMakeVisible (tooltipsButton);
    for (auto* b : { &tooltipsButton, &preListenButton }) b->getProperties().set ("small", true);
    setTooltipsOn (proc.getShowTooltips());

    styleLabel (eraserLabel, "Size");
    addChildComponent (eraserLabel);
    eraserSize.setSliderStyle (juce::Slider::LinearHorizontal);
    eraserSize.setTextBoxStyle (juce::Slider::TextBoxRight, false, 30, 22);
    eraserSize.setRange (1, 16, 1);
    eraserSize.setValue (1, juce::dontSendNotification);
    eraserSize.setTooltip ("Eraser size: 1 to 16 cells square.");
    eraserSize.onValueChange = [this] { grid.setEraserSize ((int) eraserSize.getValue()); };
    addChildComponent (eraserSize);

    styleLabel (variationLabel, "Variation");
    addAndMakeVisible (variationLabel);
    variation.setSliderStyle (juce::Slider::LinearHorizontal);
    variation.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 22);
    variation.setRange (0.0, 100.0, 1.0);
    variation.setValue (0.0, juce::dontSendNotification);
    variation.setTextValueSuffix ("%");
    variation.setTooltip ("Randomises volume, pan and pitch of each new step you draw.\n0% = every step the same.");
    variation.onValueChange = [this] { grid.setVariation ((float) variation.getValue() / 100.0f); };
    addAndMakeVisible (variation);

    //--- Select tool options ---------------------------------------------------
    copyButton.setTooltip ("Copy the selected steps (Ctrl+C). With nothing selected, copies the whole grid.");
    copyButton.onClick = [this] { grid.copySelection(); };
    cutButton.setTooltip ("Cut the selected steps (Ctrl+X).");
    cutButton.onClick = [this] { grid.cutSelection(); };
    pasteButton.setTooltip ("Paste (Ctrl+V). Pastes where the mouse is over the grid,\n"
                            "or at the selection's top-left corner. Right-click a cell to paste exactly there.");
    pasteButton.onClick = [this] { grid.paste(); };
    duplicateButton.setTooltip ("Duplicate (Ctrl+D): copies the selection straight to its right and selects the copy.\n"
                                "Press again to keep going.");
    duplicateButton.onClick = [this] { grid.duplicate(); };
    repeatButton.setTooltip ("Repeat the selection to its right the number of times next to it (stops at the end of the grid).");
    repeatButton.onClick = [this] { grid.repeat ((int) std::lround (repeatCount.getValue())); };
    repeatCount.setValue (3, juce::dontSendNotification);
    repeatCount.setDefaultValue (3);
    repeatCount.setTooltip ("How many copies Repeat makes. Drag, scroll or double-click to type.");
    for (juce::Component* c : { (juce::Component*) &copyButton, (juce::Component*) &cutButton, (juce::Component*) &pasteButton,
                                (juce::Component*) &duplicateButton, (juce::Component*) &repeatButton, (juce::Component*) &repeatCount })
        addChildComponent (c);

    moveHint.setText ("Ctrl: one row    Ctrl+Shift: one column", juce::dontSendNotification);
    moveHint.setColour (juce::Label::textColourId, look::textDim);
    moveHint.setFont (juce::FontOptions (12.0f));
    addChildComponent (moveHint);

    //--- actions on the selection (or the whole grid) ---------------------------
    functionButton.setTooltip ("Mirror, flip, rotate, shuffle or randomly switch the selected steps\n(or the whole grid when nothing is selected).");
    functionButton.onClick = [this] { showFunctionMenu(); };
    mutateButton.setTooltip ("Randomly change volume, pan, pitch, chance and timing of the selected steps\n"
                             "(or the whole grid), live while it plays. Offset mode moves them all by the same amount.");
    mutateButton.onClick = [this] { openMutate(); };
    curveButton.setTooltip ("Draw a wave shape (sine, ramp, random...) across the selection or the whole grid:\n"
                            "one step per column, so the sounds play one after another like a wave sequence.");
    curveButton.onClick = [this] { openCurve(); };
    for (auto* b : { &functionButton, &mutateButton, &curveButton }) addAndMakeVisible (*b);

    clearGridButton.setTooltip ("Remove every step from the grid (the samples stay). You can undo it.");
    clearGridButton.onClick = [this] { editPattern ([this] { proc.getEngine().getPattern().clear(); }); };
    addAndMakeVisible (clearGridButton);

    //--- grid + rows ----------------------------------------------------------
    rowList.onLoadRequest = [this] (int row) { chooseFileForRow (row); };
    rowList.onHover = [this] (int row) { setHoverText (row, -1); };
    rowList.onSelect = [this] (int row)
    {
        if (modulePage != nullptr) showModulePage (-1);   // back to the sound's settings
        soundPanel.setSlots (row, rowList.getSelectedRows());
        grid.setCursor (row, grid.getCursorCol());
    };
    rowList.onWidthDrag = [this] (int w) { proc.setRowListWidth (w); resized(); repaint(); };
    rowList.onWidthDragEnd = [this] { proc.saveWindowPreferences(); };
    rowList.onFxChanged = [this] { soundPanel.refresh(); };
    addAndMakeVisible (rowList);
    addAndMakeVisible (soundPanel);

    grid.onHover = [this] (int row, int col) { setHoverText (row, col); };
    grid.onEdited = [this] { updateUndoButtons(); };
    grid.onLengthChanged = [this] { lengthBox.setValue (proc.getEngine().getPatternSteps(), juce::dontSendNotification); loopBar.repaint(); };
    grid.onZoomChanged = [this] { resized(); };
    grid.onLayoutChanged = [this]
    {
        loopBar.setLayout (grid.getCellWidth(), proc.getGridColumns(), grid.getColumn0X());
    };
    grid.onCursorMoved = [this] (int row, int col)
    {
        // Up / Down: the row becomes the selected one (settings on the right), and Pre-listen plays it.
        if (row != rowList.getSelectedRow() || rowList.getSelectedRows().size() > 1)
        {
            rowList.setSelectedRow (row);
            soundPanel.setSlots (row, rowList.getSelectedRows());
            rowList.preListen (row);
        }
        setHoverText (row, col);
    };
    grid.onSelectionChanged = [this] { updateSelectButtons(); setHoverText (-1, -1); };
    grid.onCellDialog = [this] (int row, int col, juce::Rectangle<int> cellArea)
    {
        auto editor = std::make_unique<CellEditor> (proc, row, col);
        juce::CallOutBox::launchAsynchronously (std::move (editor), getLocalArea (&grid, cellArea), this);
    };
    addAndMakeVisible (grid);
    addAndMakeVisible (loopBar);
    loopBar.onChanged = [this] { lengthBox.setValue (proc.getEngine().getPatternSteps(), juce::dontSendNotification); grid.repaint(); };

    voidPad.onClick = [this] { showSecretMenu (&voidPad); };
    addChildComponent (voidPad);
    plus2Pad.setTooltip ("Add a second Recursive here. Then choose, for each row in the Sound panel, which Recursive it plays into.");
    plus2Pad.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("\xe2\x80\xa6the weave goes deeper"));
        m.addItem (3, "Add a second Recursive  (rows choose 1, 2 or both)");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&plus2Pad),
                         [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int r)
                         { if (safe != nullptr && r != 0) safe->applySecret (r); });
    };
    addChildComponent (plus2Pad);
    modPad.setTooltip ("Add Recursive Mod here: 8 modulators (LFOs, envelopes, random, steps...) for every Recursive knob.");
    modPad.onClick = [this]
    {
        juce::PopupMenu m;
        m.addSectionHeader (juce::String::fromUTF8 ("\xe2\x80\xa6the weave goes deeper"));
        m.addItem (4, "Add Recursive Mod  (modulators for both Recursives)");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&modPad),
                         [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int r)
                         { if (safe != nullptr && r != 0) safe->applySecret (r); });
    };
    addChildComponent (modPad);
    brandPad.setTooltip (juce::String ("Sourceweaver v") + JucePlugin_VersionString + juce::String::fromUTF8 ("  \xc2\xb7  the Trickster"));
    brandPad.onClick = [this] { showSecretMenu (&brandPad); };
    addAndMakeVisible (brandPad);

    proc.addChangeListener (this);
    updatePlayButton();
    updateUndoButtons();
    setHoverText (-1, -1);
    startTimerHz (15);

    setWantsKeyboardFocus (true);
    keepKeyboardHere (*this);
    modCardView.setScrollBarsShown (true, false);
    modCardView.setScrollBarThickness (8);
    for (auto* v : { &pageView, &modView })
    {
        v->setScrollBarsShown (true, false);
        v->setScrollBarThickness (8);
        addChildComponent (*v);
    }
    modPageButton.setClickingTogglesState (false);
    modPageButton.setWantsKeyboardFocus (false);
    modPageButton.setMouseClickGrabsKeyboardFocus (false);
    modPageButton.setTooltip ("Show the mod matrix in place of the module page. Click a module, or MATRIX again, "
                              "to go back. On a big enough window it gets its own column at the far right instead.");
    modPageButton.onClick = [this] { modPageOpen = ! modPageOpen; resized(); };
    syncRecursive();
    setResizable (true, true);
    setResizeLimits (1270, 640, 2600, 1800);
    {
        // Opens big enough for full-size grid cells, with nothing beside the grid: the plus (and Recursive) only
        // appear once the window is made wider. Smaller screens get as much of that as fits.
        int w = 1590, h = 1250;
        if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            const auto user = d->userArea;
            if (user.getWidth() > 0 && user.getHeight() > 0)
            {
                w = juce::jlimit (1270, w, user.getWidth() - 40);
                h = juce::jlimit (640, h, user.getHeight() - 80);
            }
        }
        setSize (w, h);
    }
    selectTool (GridView::Tool::draw);
    refreshPatternControls();
    registerCommands();

    // Reopened with sounds that have moved? Offer to find them.
    if (! proc.getMissing().empty())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                         { if (safe != nullptr) safe->askAboutMissing(); });
}

SourceweaverEditor::~SourceweaverEditor()
{
    proc.onCellControl = nullptr;
    proc.learn (SourceweaverProcessor::LearnTarget::numTargets);
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
    if (lnf.getReferenceCount() == 1) juce::LookAndFeel::setDefaultLookAndFeel (nullptr);   // the last window closing
}

//==============================================================================
void SourceweaverEditor::paint (juce::Graphics& g)
{
    // The wall: concrete grain, ink drips and faint tags (made once, bigger than the window).
    if (backdrop.isNull() || backdrop.getWidth() < getWidth() || backdrop.getHeight() < getHeight())
        backdrop = look::backdrop (juce::jmax (1600, getWidth() + 200), juce::jmax (1000, getHeight() + 200));
    g.drawImageAt (backdrop, 0, 0);

    // Top bars: matte panels separated by thin rules (the wall shows faintly through).
    g.setColour (look::panel.withAlpha (0.84f));
    g.fillRect (0, 0, getWidth(), kTopBar + kToolBar);
    g.setColour (look::lineBeat);
    g.fillRect (0, kTopBar - 1, getWidth(), 1);
    g.setColour (look::lineBar);
    g.fillRect (0, kTopBar + kToolBar - 1, getWidth(), 1);
    look::drawScanlines (g, { 0, 0, getWidth(), kTopBar + kToolBar }, 0.06f);

    for (const auto& [name, r] : captions)
        look::drawCaption (g, name, { r.getX(), r.getY() - kCaption, r.getWidth(), kCaption - 2 });

    // The sigil and the name, above the row list.
    {
        const auto b = brandArea.toFloat();
        look::drawSigil (g, b.withWidth (b.getHeight()).expanded (2.0f), look::brass, 1.6f);
        auto t = b.withTrimmedLeft (b.getHeight() + 8.0f);
        g.setFont (look::captionFont (16.0f).withKerningFactor (0.22f));
        g.setColour (look::text);
        g.drawText ("SOURCE", t.removeFromTop (t.getHeight() * 0.5f), juce::Justification::bottomLeft, false);
        g.setColour (look::brass);
        g.drawText ("WEAVER", t, juce::Justification::topLeft, false);
    }

    // Status bar: what is under the mouse, in words, and what the colours mean.
    auto status = getLocalBounds().removeFromBottom (kStatusBar);
    g.setColour (look::panel.withAlpha (0.9f));
    g.fillRect (status);
    g.setColour (look::lineBar);
    g.fillRect (status.removeFromTop (1));
    auto s = status.reduced (kMargin, 0);
    auto& e = proc.getEngine();
    const int held = e.getNumHeldMidiNotes();
    const auto voices = juce::String (e.getNumActiveVoices()) + " VOICES" + (held > 0 ? "  /  " + juce::String (held) + " MIDI NOTES" : juce::String());
    g.setFont (look::captionFont (10.0f));
    g.setColour (held > 0 ? look::phosphor : look::textDim);
    g.drawText (voices, s.removeFromRight (190), juce::Justification::centredRight, false);
    if (statusTextRight > s.getX()) s.setRight (statusTextRight);   // the Mono / Tooltips buttons sit here
    if (getWidth() > 1900)
    {
        g.setColour (look::textDim.withAlpha (0.8f));
        g.drawText (juce::String::fromUTF8 ("BRIGHT = VOLUME   COLOUR = PITCH   TICK = PAN   DOT = CHANCE   BASE = TIMING   GREEN = MIDI"),
                    s.removeFromRight (520), juce::Justification::centredRight, false);
    }
    g.setColour (look::text.withAlpha (0.9f));
    g.setFont (look::font (13.0f));
    g.drawText (statusText, s, juce::Justification::centredLeft, true);
}

void SourceweaverEditor::resized()
{
    auto area = getLocalBounds();
    if (settings != nullptr) settings->setBounds (area);
    captions.clear();
    // Each group of controls gets a caption above it (drawn in paint()).
    auto group = [this] (const juce::String& name, std::initializer_list<juce::Component*> comps)
    {
        juce::Rectangle<int> u;
        for (auto* c : comps)
            if (c->isVisible() && ! c->getBounds().isEmpty()) u = u.isEmpty() ? c->getBounds() : u.getUnion (c->getBounds());
        if (! u.isEmpty()) captions.push_back ({ name, u });
    };

    auto topBar = area.removeFromTop (kTopBar);
    topBar.removeFromTop (kCaption + 4);
    auto top = topBar.reduced (kMargin, 0).withTrimmedBottom (6);
    const int gapG = 14;   // between groups
    fileButton.setBounds (top.removeFromLeft (52));   // first thing, top-left (right under the window's Options)
    group ("PROJECT", { &fileButton });
    top.removeFromLeft (gapG);
    playButton.setBounds (top.removeFromLeft (58));
    if (recButton.isVisible()) { top.removeFromLeft (3); recButton.setBounds (top.removeFromLeft (54)); }
    top.removeFromLeft (3);
    undoButton.setBounds (top.removeFromLeft (48));
    top.removeFromLeft (3);
    redoButton.setBounds (top.removeFromLeft (48));
    group ("TRANSPORT", { &playButton, &recButton, &undoButton, &redoButton });
    top.removeFromLeft (gapG - 6);
    quantizeLabel.setBounds (top.removeFromLeft (40));
    quantize.setBounds (top.removeFromLeft (112));
    drawGridLabel.setBounds (top.removeFromLeft (32));
    drawGrid.setBounds (top.removeFromLeft (64));
    tempoLabel.setBounds (top.removeFromLeft (32));
    tempo.setBounds (top.removeFromLeft (52));
    top.removeFromLeft (2);
    tapButton.setBounds (top.removeFromLeft (34));
    lengthLabel.setBounds (top.removeFromLeft (40));
    lengthBox.setBounds (top.removeFromLeft (44));
    if (syncButton.isVisible()) { top.removeFromLeft (3); syncButton.setBounds (top.removeFromLeft (44)); }
    top.removeFromLeft (3);
    clickButton.setBounds (top.removeFromLeft (44));
    group ("TIME", { &quantizeLabel, &quantize, &drawGridLabel, &drawGrid, &tempoLabel, &tempo, &tapButton, &lengthLabel, &lengthBox, &syncButton, &clickButton });
    top.removeFromLeft (gapG);
    midiButton.setBounds (top.removeFromLeft (46));
    group ("MIDI", { &midiButton });
    top.removeFromLeft (gapG);
    exportLabel.setBounds ({});
    wavButton.setBounds (top.removeFromLeft (42));
    top.removeFromLeft (3);
    midButton.setBounds (top.removeFromLeft (42));
    top.removeFromLeft (3);
    stemsButton.setBounds (top.removeFromLeft (54));
    if (fxModeButton.isVisible()) { top.removeFromLeft (3); fxModeButton.setBounds (top.removeFromLeft (42)); }
    group ("EXPORT / DRAG", { &wavButton, &midButton, &stemsButton, &fxModeButton });
    volume.setBounds (top.removeFromRight (juce::jlimit (84, 220, top.getWidth() - 10)));
    volumeLabel.setBounds ({});
    group ("OUTPUT", { &volume });

    auto toolBar = area.removeFromTop (kToolBar);
    toolBar.removeFromTop (kCaption + 2);
    auto tools = toolBar.reduced (kMargin, 0).withTrimmedBottom (6);
    const int gapT = 10;   // between groups on this row (it is full on the smallest window)
    sourceButton.setBounds (tools.removeFromLeft (100));
    for (auto [b, w] : std::initializer_list<std::pair<juce::Button*, int>> { { &clearSourceButton, 44 }, { &saveSourceButton, 40 }, { &loadSourceButton, 40 } })
    {
        tools.removeFromLeft (3);
        b->setBounds (tools.removeFromLeft (w));
    }
    group ("SOURCE", { &sourceButton, &clearSourceButton, &saveSourceButton, &loadSourceButton });
    tools.removeFromLeft (gapT);
    for (auto* b : { &drawButton, &lineButton, &eraseButton, &selectButton, &moveButton, &timingButton, &chanceButton })
    {
        b->setBounds (tools.removeFromLeft (50));
        tools.removeFromLeft (3);
    }
    group ("TOOLS", { &drawButton, &lineButton, &eraseButton, &selectButton, &moveButton, &timingButton, &chanceButton });
    clearGridButton.setBounds (tools.removeFromRight (74));
    tools.removeFromRight (3);
    guideButton.setBounds (tools.removeFromRight (52));
    group ("GRID", { &guideButton, &clearGridButton });
    tools.removeFromRight (gapT);
    for (auto [b, w] : std::initializer_list<std::pair<juce::Button*, int>> {
             { &functionButton, 64 }, { &curveButton, 46 }, { &generateButton, 56 }, { &mutateButton, 56 } })
    {
        b->setBounds (tools.removeFromRight (w));
        tools.removeFromRight (3);
    }
    group ("WEAVE", { &generateButton, &curveButton, &functionButton, &mutateButton });
    tools.removeFromRight (gapT - 3);

    // The options area shows the settings of the selected tool.
    auto options = tools.withTrimmedLeft (gapT);
    captions.push_back ({ "TOOL OPTIONS", options });
    {
        auto o = options;
        const auto optLabel = o.removeFromLeft (52);
        for (auto* l : { &variationLabel, &eraserLabel, &timingToolLabel, &chanceToolLabel }) l->setBounds (optLabel);
        const int w = o.getWidth();
        variation.setBounds (o.withWidth (juce::jmin (w - 56, 160)));
        monoButton.setBounds (juce::Rectangle<int> (variation.getRight() + 6, o.getY() + 1, 50, o.getHeight() - 2));
        eraserSize.setBounds (o.withWidth (juce::jmin (w, 150)));
        timingChoice.setBounds (o.withWidth (juce::jmin (w, 210)));
        chanceValue.setBounds (o.withWidth (juce::jmin (w, 180)));
    }
    {
        auto o = options;
        for (auto [c, w] : std::initializer_list<std::pair<juce::Component*, int>> {
                 { &copyButton, 40 }, { &cutButton, 34 }, { &pasteButton, 42 }, { &duplicateButton, 34 },
                 { &repeatButton, 50 }, { &repeatCount, 36 } })
        {
            c->setBounds (o.removeFromLeft (w));
            o.removeFromLeft (2);
        }
    }
    moveHint.setBounds (options);

    {
        // The status bar: what is under the mouse on the left; options and the voice count on the right.
        auto status = area.removeFromBottom (kStatusBar).reduced (kMargin, 4);
        status.removeFromRight (190);   // the voice count (painted)
        tooltipsButton.setBounds (status.removeFromRight (68));
        statusTextRight = status.getRight() - 8;
    }
    // The grid comes first: Recursive (its rack, module page and Modulation panel) only shows in the room the
    // grid leaves over, so on a small window it steps aside (still playing) and comes back when the window grows.
    // Up to two racks side by side; Recursive Mod's card goes under them (at least 300 wide, for the matrix).
    constexpr int kOneRack = 260;
    const int numRacks = (rack != nullptr ? 1 : 0) + (rack2 != nullptr ? 1 : 0);
    const int racksWidth = numRacks * kOneRack + juce::jmax (0, numRacks - 1) * kMargin;
    // (Recursive Mod's card is as wide as the modulators like when there is room, else at least 300.)
    int kRackWidth = numRacks == 0 ? 0 : juce::jmax (racksWidth, modCard != nullptr ? 300 : 0);
    const int cols = proc.getGridColumns();
    bool showRack = false, showMod = false;
    {
        const int gridH = area.getHeight() - kPatternBar - 2 * kMargin - 26;
        const int rowsMin = proc.getRowListWidth() > 0 ? proc.getRowListWidth() : kRowListWidth;
        // The grid scrolls sideways when its columns don't fit, so Recursive (and its modulators) can show
        // beside it as soon as the grid keeps a useful width.
        constexpr int kMinGridWidth = 360;
        const int gridMin = juce::jmin (kMinGridWidth, GridView::widthFor (gridH, juce::jmin (cols, src::kDefaultSteps)) + 1);
        const int needBase = 2 * kMargin + rowsMin + gridMin + kMargin;   // everything but the racks
        const int avail = area.getWidth() - kSoundPanelWidth;
        showRack = numRacks > 0 && avail >= needBase + kRackWidth;
        if (showRack && modCard != nullptr)
            kRackWidth = juce::jmax (kRackWidth, juce::jmin (kModPanelWidth, avail - needBase));
        // The matrix's own column: only once everything else has its full room (it goes first when shrinking).
        showMod = showRack && modMatrix != nullptr && kRackWidth >= kModPanelWidth
                  && avail - kModPanelWidth >= needBase + kRackWidth;
    }
    // The modulators sit in Recursive Mod's card under the racks. The mod matrix gets its own column at the far
    // right on a big window (the first thing to go when the window shrinks); otherwise, with MATRIX pressed, it
    // shows in the module page's place. The module page (or the Sound panel) sits beside it.
    modColumnShown = showMod;
    const bool modsInPage = ! showMod && showRack && modMatrix != nullptr && modPageOpen;
    {
        juce::Component* inCol = showMod ? modMatrix.get() : nullptr;
        juce::Component* inPage = modsInPage ? (juce::Component*) modMatrix.get() : (showRack ? (juce::Component*) modulePage.get() : nullptr);
        if (modView.getViewedComponent() != inCol) modView.setViewedComponent (nullptr, false);
        if (pageView.getViewedComponent() != inPage) pageView.setViewedComponent (nullptr, false);
        if (inCol != nullptr && modView.getViewedComponent() != inCol) modView.setViewedComponent (inCol, false);
        if (inPage != nullptr && pageView.getViewedComponent() != inPage) pageView.setViewedComponent (inPage, false);
    }
    modView.setVisible (showMod);
    if (showMod)
    {
        modView.setBounds (area.removeFromRight (kModPanelWidth).reduced (4, 6));
        modMatrix->setSize (modView.getWidth(), modView.getHeight());   // (the matrix scrolls its own rows)
    }
    soundPanel.setBounds (area.removeFromRight (kSoundPanelWidth));
    const bool pageShown = pageView.getViewedComponent() != nullptr;
    soundPanel.setVisible (! pageShown);
    pageView.setVisible (pageShown);
    for (auto* r : { rack.get(), rack2.get() })
        if (r != nullptr) r->setVisible (showRack);
    if (modCard != nullptr) modCard->setVisible (showRack);
    modPageButton.setVisible (modMatrix != nullptr && ! showMod);   // only needed when the matrix has no column
    modPageButton.setToggleState (modsInPage, juce::dontSendNotification);
    const int reserve = showRack ? kRackWidth + kMargin : 0;   // the rack's room, kept from the names and the grid
    if (pageShown)
    {
        // A Recursive module's controls (or the modulators) take the Sound panel's place (scrolling if the window is short).
        pageView.setBounds (soundPanel.getBounds().reduced (4, 6));
        const int w = pageView.getWidth() - pageView.getScrollBarThickness();
        if (modsInPage) modMatrix->setSize (pageView.getWidth(), pageView.getHeight());
        else modulePage->setSize (w, juce::jmax (pageView.getHeight(), modulePage->heightFor (w)));
    }
    // The names get the room the square grid doesn't need (or the width dragged by hand).
    int rowsWidth;
    {
        const int w = area.getWidth() - 2 * kMargin - reserve, h = area.getHeight() - kPatternBar - 2 * kMargin;
        rowsWidth = proc.getRowListWidth() > 0 ? proc.getRowListWidth() : juce::jlimit (kRowListWidth, 320, w - h);
        rowsWidth = juce::jlimit (kRowListWidth, juce::jmax (kRowListWidth, w - 320), rowsWidth);
    }
    {
        auto pb = area.removeFromTop (kPatternBar).reduced (kMargin, 4);
        auto left = pb.removeFromLeft (rowsWidth - 62);
        brandArea = left.removeFromLeft (156).reduced (0, 1);
        brandPad.setBounds (brandArea);
        patternStrip.setBounds (pb.withSizeKeepingCentre (pb.getWidth(), 26));
    }
    area.reduce (kMargin, kMargin);
    // Under the row names: the Pre-listen option.
    auto underRows = area.removeFromBottom (24).withWidth (rowsWidth);
    preListenButton.setBounds (underRows.removeFromLeft (84).withTrimmedTop (4));
    area.removeFromBottom (2);
    auto rows = area.removeFromLeft (rowsWidth);
    {
        // The grid: square cells (times the zoom). With 64 columns it fills its room; when the columns don't fit
        // it scrolls sideways instead of squeezing them.
        const int room = area.getWidth() - reserve;
        const int cell = (int) (std::floor ((float) area.getHeight() / (float) src::kNumRows) * grid.getZoom());
        const int natural = cell * cols + 1, natural32 = cell * src::kDefaultSteps + 1;
        int gridW = juce::jmin (room, natural);
        if (cols == src::kNumSteps)
        {
            // 64 columns fill their room and scroll. Without Recursive they still leave the void (and its plus)
            // wherever 32 columns would, so Recursive can always be called, whatever the number of steps.
            gridW = room;
            if (numRacks == 0 && room - natural32 >= kMinVoid) gridW = juce::jmax (natural32, room - 250 - kMargin);
        }
        grid.setBounds (area.removeFromLeft (gridW));
        // What is left over (a wide or maximised window): the void, or Recursive's rack when it has been called.
        area.removeFromLeft (kMargin);
        // The void (and its plus, the way into Recursive) only appears when the window is big enough.
        // (Whatever the number of columns: with 64 the plus used to vanish, and Recursive could not come back.)
        voidPad.setVisible (numRacks == 0 && area.getWidth() >= kMinVoid);
        voidPad.setBounds (area);
        bool plus2 = false, modPlus = false;
        if (showRack)
        {
            // The racks side by side (Recursive, then Recursive 2), Recursive Mod's card under them.
            auto* first = rack != nullptr ? rack.get() : rack2.get();
            const int rackH = juce::jmin (area.getHeight(), first->preferredHeight());
            int x = area.getX();
            for (auto* r : { rack.get(), rack2.get() })
                if (r != nullptr)
                {
                    r->setBounds (x, area.getY(), juce::jmin (kOneRack, area.getRight() - x), rackH);
                    x += kOneRack + kMargin;
                }
            const int under = area.getY() + rackH + kMargin;
            if (modCard != nullptr)
                modCard->setBounds (area.getX(), under, juce::jmin (kRackWidth, area.getWidth()), juce::jmax (120, area.getBottom() - under));
            // The pluses (only where there is room): beside the rack, a second Recursive; under it, Recursive Mod.
            if (numRacks == 1 && area.getRight() - x >= kMinVoid)
            {
                plus2 = true;
                plus2Pad.setBounds (x, area.getY(), juce::jmin (kOneRack, area.getRight() - x), rackH);
            }
            if (modCard == nullptr && area.getBottom() - under >= 120)
            {
                modPlus = true;
                modPad.setBounds (area.getX(), under, racksWidth, area.getBottom() - under);
            }
        }
        plus2Pad.setVisible (plus2);
        modPad.setVisible (modPlus);
    }

    // Line the sample names up with the grid's rows.
    const auto gridCell0 = grid.getCellBounds (0, 0);
    rowList.setBounds (rows.getX(), area.getY(), rows.getWidth(), area.getHeight());
    rowList.setLayout ((float) gridCell0.getY(), grid.getCellSize());
    // The loop bar: just above the grid's first row, as wide as its columns.
    loopBar.setBounds (grid.getX(), grid.getY() + gridCell0.getY() - 15, grid.getWidth(), 11);
    loopBar.setLayout (grid.getCellWidth(), cols, grid.getColumn0X());
    if (learnOverlay != nullptr) learnOverlay->setBounds (getLocalBounds());
}

void SourceweaverEditor::keepKeyboardHere (juce::Component& c)
{
    // Clicking a button or a box must not take the keys away from the window, or Space would
    // press that button again instead of starting / stopping playback.
    for (auto* child : c.getChildren())
    {
        if (dynamic_cast<juce::Button*> (child) != nullptr || dynamic_cast<juce::ComboBox*> (child) != nullptr
            || dynamic_cast<juce::Slider*> (child) != nullptr)
        {
            child->setWantsKeyboardFocus (false);
            child->setMouseClickGrabsKeyboardFocus (false);
        }
        keepKeyboardHere (*child);
    }
}

void SourceweaverEditor::visibilityChanged()
{
    if (isShowing())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                         { if (safe != nullptr && safe->isShowing()) safe->grabKeyboardFocus(); });
}

void SourceweaverEditor::mouseDown (const juce::MouseEvent&)
{
    grabKeyboardFocus();
}

void SourceweaverEditor::showSecretMenu (juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader (juce::String::fromUTF8 ("\xe2\x80\xa6the weave goes deeper"));
    // (The 64-column grid is no longer here: set Steps past 32, or Grid 32 / 64, Ctrl+Shift+G.)
    m.addItem (2, proc.isRecursiveOn() ? juce::String ("Send Recursive back into the void")
                                       : juce::String ("Add Recursive  (its five effect modules, after the sequencer)"));
    if (proc.isRecursiveOn (1))
        m.addItem (3, "Send Recursive 2 back into the void");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
                     [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int r)
                     {
                         if (safe != nullptr && r != 0) safe->applySecret (r);
                     });
}

void SourceweaverEditor::fitGridToLength()
{
    // Steps past 32 widen the grid to 64 columns; back to 32 or fewer, it shrinks again (the steps past
    // the end are kept, they just aren't shown), giving the window's room back to the void and Recursive.
    // Other patterns keep their own lengths (they widen the grid again when picked).
    auto& e = proc.getEngine();
    shownLength = e.getPatternQuarters();
    const int want = e.getPatternLength() > src::kDefaultSteps ? src::kNumSteps : src::kDefaultSteps;
    if (want != proc.getGridColumns())
    {
        proc.setGridColumns (want, false);
        grid.clearSelection();
    }
}

void SourceweaverEditor::toggleGridWidth()
{
    proc.setGridColumns (proc.getGridColumns() == src::kNumSteps ? src::kDefaultSteps : src::kNumSteps);
    grid.clearSelection();
}

void SourceweaverEditor::applySecret (int choice)
{
    if (choice == 2 || choice == 3)
    {
        const int unit = choice == 3 ? 1 : 0;
        proc.setRecursiveOn (! proc.isRecursiveOn (unit), unit);
        syncRecursive();
        if (auto* r = rackFor (unit)) r->select (mmfx::Chain::defaultOrder()[0]);
    }
    if (choice == 4)
        showModulation (! proc.isModOn());
    resized();
    repaint();
}

void SourceweaverEditor::updateStemsButton()
{
    stemsButton.setButtonText (proc.getExportStems() ? "STEMS" : "ALL");
    stemsButton.setWantsKeyboardFocus (false);
    stemsButton.setMouseClickGrabsKeyboardFocus (false);
}

void SourceweaverEditor::setTooltipsOn (bool on)
{
    proc.setShowTooltips (on);
    tooltipsButton.setToggleState (on, juce::dontSendNotification);
    if (on && tooltips == nullptr) tooltips = std::make_unique<juce::TooltipWindow> (this, 600);
    if (! on) tooltips.reset();
}

void SourceweaverEditor::tapTempo()
{
    // The tempo from the average gap between the last few taps; a pause of 2 s starts over.
    const double now = juce::Time::getMillisecondCounterHiRes();
    if (! tapTimes.empty() && now - tapTimes.back() > 2000.0) tapTimes.clear();
    tapTimes.push_back (now);
    if (tapTimes.size() > 6) tapTimes.erase (tapTimes.begin());
    if (tapTimes.size() < 2 || proc.getEngine().isUsingHostTempo()) return;
    const double gap = (tapTimes.back() - tapTimes.front()) / (double) (tapTimes.size() - 1);
    if (gap <= 0.0) return;
    tempo.setValue (juce::jlimit ((double) src::kMinTempo, (double) src::kMaxTempo, std::round (60000.0 / gap * 10.0) / 10.0));
}

void SourceweaverEditor::updateFxModeButton()
{
    static const char* names[] = { "DRY", "WET" };
    fxModeButton.setButtonText (names[juce::jlimit (0, 1, proc.getExportFxMode())]);
    fxModeButton.setVisible (proc.anyRecursiveOn());
    fxModeButton.setWantsKeyboardFocus (false);
    fxModeButton.setMouseClickGrabsKeyboardFocus (false);
}

std::unique_ptr<recursive::Rack> SourceweaverEditor::makeRack (int unit)
{
    auto r = std::make_unique<recursive::Rack> (proc, unit);
    r->onSelect = [this, unit] (int id)
    {
        if (id >= 0)
            if (auto* other = rackFor (1 - unit)) other->clearSelection();   // one module page at a time
        showModulePage (id, unit);
    };
    r->onClose = [this, unit]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SourceweaverEditor> (this), unit]
        {
            if (safe == nullptr) return;
            safe->proc.setRecursiveOn (false, unit);
            safe->syncRecursive();
            safe->resized();
        });
    };
    r->setModulationShown (modCard != nullptr);
    addAndMakeVisible (*r);
    return r;
}

void SourceweaverEditor::syncRecursive()
{
    updateFxModeButton();
    for (int unit = 0; unit < SourceweaverProcessor::kUnits; ++unit)
    {
        auto& r = unit == 1 ? rack2 : rack;
        const bool on = proc.isRecursiveOn (unit);
        if (on && r == nullptr) r = makeRack (unit);
        if (! on && r != nullptr)
        {
            if (modulePage != nullptr && modulePage->getUnit() == unit) showModulePage (-1);
            r.reset();
        }
    }
    // Recursive Mod follows the processor (it leaves with the last Recursive).
    if (proc.isModOn() && modCard == nullptr) showModulation (true);
    if (! proc.isModOn() && modCard != nullptr) closeModulation();
    soundPanel.refresh();   // the FX choice shows only while a Recursive is out
    rowList.repaint();      // so do the rows' FX tags
}

void SourceweaverEditor::showModulePage (int moduleId, int unit)
{
    modPageOpen = false;   // clicking a module shows its page (in place of the modulators)
    pageView.setViewedComponent (nullptr, false);
    modulePage.reset();
    if (moduleId >= 0)
        modulePage = std::make_unique<recursive::ModulePage> (proc, moduleId, unit);
    else
        for (auto* r : { rack.get(), rack2.get() })
            if (r != nullptr && r->getSelected() >= 0) r->select (-1);
    resized();
}

void SourceweaverEditor::showModulation (bool show)
{
    show = show && proc.anyRecursiveOn();
    proc.setModOn (show);   // remembered with the project
    if (show && modCard == nullptr)
    {
        modCard = std::make_unique<recursive::ModCard>();
        modCard->onExtraArea = [this] (juce::Rectangle<int> r)
        {
            // MATRIX (when the matrix has no column of its own), then the modulators (scrolling if the card is short).
            if (modPageButton.isVisible()) { modPageButton.setBounds (r.removeFromTop (24).removeFromLeft (110)); r.removeFromTop (4); }
            modCardView.setBounds (r.withTrimmedLeft (-6).withTrimmedRight (-6).withTrimmedBottom (-6));
            if (modPanel != nullptr)
            {
                const bool scroll = modCardView.getHeight() < kModulatorsHeight;
                modPanel->setSize (modCardView.getWidth() - (scroll ? modCardView.getScrollBarThickness() : 0),
                                   juce::jmax (modCardView.getHeight(), kModulatorsHeight));
            }
        };
        modCard->onClose = [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
            {
                if (safe != nullptr) safe->showModulation (false);
            });
        };
        modPanel = std::make_unique<ModPanel> (proc, ModPanel::Part::modulators);
        modMatrix = std::make_unique<ModPanel> (proc, ModPanel::Part::matrix);
        modCardView.setViewedComponent (modPanel.get(), false);
        modCard->addAndMakeVisible (modCardView);
        modCard->addChildComponent (modPageButton);
        addAndMakeVisible (*modCard);
    }
    else if (! show)
        closeModulation();
    for (auto* r : { rack.get(), rack2.get() })
        if (r != nullptr) r->setModulationShown (modCard != nullptr);
    resized();   // decides where the modulators go and whether MOD PAGE shows
    resized();
}

void SourceweaverEditor::closeModulation()
{
    modPageOpen = false;
    modView.setViewedComponent (nullptr, false);
    if (pageView.getViewedComponent() == modMatrix.get() && modMatrix != nullptr) pageView.setViewedComponent (nullptr, false);
    modCardView.setViewedComponent (nullptr, false);
    if (modCardView.getParentComponent() != nullptr) modCardView.getParentComponent()->removeChildComponent (&modCardView);
    modPanel.reset();
    modMatrix.reset();
    if (modPageButton.getParentComponent() != nullptr) modPageButton.getParentComponent()->removeChildComponent (&modPageButton);
    modCard.reset();
    modView.setVisible (false);
    for (auto* r : { rack.get(), rack2.get() })
        if (r != nullptr) r->setModulationShown (false);
}

void SourceweaverEditor::showHint (const juce::String& text)
{
    statusText = text;
    repaint (getLocalBounds().removeFromBottom (kStatusBar));
}

// Modulation rings: Recursive's knobs whose parameter is a matrix target show the range the modulators
// can push them over (a soft band: the knob's own value plus / minus the amounts) and, while it plays,
// where they push it right now (a bright arc and a dot).
void SourceweaverEditor::updateModRings()
{
    struct Live { float lo = 2.0f, hi = -1.0f, pos = -1.0f; juce::uint32 col = 0; };
    std::map<juce::String, Live> live;
    const auto& dests = params::modDestinations();
    for (int r = 0; r < SourceweaverProcessor::kRows; ++r)
    {
        const int d = juce::roundToInt (proc.apvts.getRawParameterValue (params::rowId (r, "dst"))->load()) - 1;
        const int s = juce::roundToInt (proc.apvts.getRawParameterValue (params::rowId (r, "src"))->load()) - 1;
        if (d < 0 || d >= (int) dests.size() || s < 0 || s >= SourceweaverProcessor::kMods) continue;
        auto* prm = proc.apvts.getParameter (dests[(size_t) d]);
        if (prm == nullptr) continue;
        const int type = juce::roundToInt (proc.apvts.getRawParameterValue (params::modId (s, "type"))->load());
        const float amt = proc.apvts.getRawParameterValue (params::rowId (r, "amt"))->load();
        auto& l = live[dests[(size_t) d]];
        if (l.hi < l.lo) { l.lo = l.hi = prm->getValue(); l.col = ModPanel::slotColour (s).getARGB(); }
        // Bipolar swings both ways around the knob; Unipolar only pushes one way (the amount's sign).
        const bool bip = proc.apvts.getRawParameterValue (params::modId (s, "bip"))->load() > 0.5f;
        juce::ignoreUnused (type);
        const float down = bip ? -std::abs (amt) : juce::jmin (0.0f, amt);
        const float up   = bip ?  std::abs (amt) : juce::jmax (0.0f, amt);
        l.lo += down;
        l.hi += up;
        const float v = proc.rowShown[(size_t) r].load (std::memory_order_relaxed);
        if (v >= 0.0f) l.pos = v;
    }
    std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
    {
        if (c == nullptr) return;
        if (auto* sl = dynamic_cast<juce::Slider*> (c); sl != nullptr && sl->getComponentID().isNotEmpty())
        {
            auto& props = sl->getProperties();
            auto num = [&props] (const char* k) { return props[k].isVoid() ? -9.0f : (float) (double) props[k]; };
            auto it = live.find (sl->getComponentID());
            if (it != live.end())
            {
                const auto& l = it->second;
                const float lo = juce::jlimit (0.0f, 1.0f, l.lo), hi = juce::jlimit (0.0f, 1.0f, l.hi);
                if (std::abs (num ("modLo") - lo) > 0.002f || std::abs (num ("modHi") - hi) > 0.002f
                    || std::abs (num ("modPos") - l.pos) > 0.002f || (int) props["modCol"] != (int) l.col)
                {
                    props.set ("modLo", lo);
                    props.set ("modHi", hi);
                    if (l.pos >= 0.0f) props.set ("modPos", l.pos); else props.remove ("modPos");
                    props.set ("modCol", (int) l.col);
                    sl->repaint();
                }
            }
            else if (props.contains ("modLo") || props.contains ("modPos"))
            {
                for (auto* k : { "modLo", "modHi", "modPos", "modCol" }) props.remove (k);
                sl->repaint();
            }
            return;
        }
        for (auto* ch : c->getChildren()) walk (ch);
    };
    walk (modulePage.get());
    walk (modPanel.get());
    walk (modMatrix.get());
    walk (rack.get());
    walk (rack2.get());
}
bool SourceweaverEditor::keyPressed (const juce::KeyPress& key)
{
    src::setGridColumns (proc.getGridColumns());
    if (learnOverlay != nullptr && key == juce::KeyPress::escapeKey) { setLearnMode (false); return true; }
    if (settings != nullptr) return true;   // Settings takes its own keys
    // Every shortcut is a key command (PluginCommands.cpp; Settings -> My commands changes them).
    if (! commands.perform (key)) return false;
    updateUndoButtons();
    return true;
}

//==============================================================================
void SourceweaverEditor::updateSelectButtons()
{
    const bool any = grid.getSelection().any();
    duplicateButton.setEnabled (any);
    repeatButton.setEnabled (any);
    repeatCount.setEnabled (any);
    pasteButton.setEnabled (grid.hasClipboard());
}

void SourceweaverEditor::showFunctionMenu()
{
    const bool any = grid.getSelection().any();
    const int varPct = juce::roundToInt (grid.getVariation() * 100.0f);
    juce::PopupMenu m;
    m.addSectionHeader (any ? "On the selected steps" : "On the whole grid (nothing selected)");
    m.addItem (1, "Mirror  (reverse in time)");
    m.addItem (2, "Flip  (upside down)");
    m.addItem (3, "Rotate 90 degrees");
    m.addItem (4, "Shuffle rows");
    m.addItem (5, "Shuffle columns");
    juce::PopupMenu sw;
    sw.addItem (10, "Variation amount (" + juce::String (varPct) + "% of the steps)", varPct > 0);
    for (int pct : { 25, 50, 100 }) sw.addItem (10 + pct, juce::String (pct) + "% of the steps");
    m.addSubMenu ("Random switch  (steps trade places: same rhythm, sounds shuffled)", sw);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&functionButton),
                     [safe = juce::Component::SafePointer<SourceweaverEditor> (this), varPct] (int r)
                     {
                         if (safe == nullptr || r == 0) return;
                         auto& g = safe->grid;
                         switch (r)
                         {
                             case 1: g.applyFunction (src::Function::mirror); break;
                             case 2: g.applyFunction (src::Function::flip); break;
                             case 3: g.applyFunction (src::Function::rotate); break;
                             case 4: g.applyFunction (src::Function::shuffleRows); break;
                             case 5: g.applyFunction (src::Function::shuffleColumns); break;
                             case 10: g.applyFunction (src::Function::randomSwitch, (float) varPct / 100.0f); break;
                             default: g.applyFunction (src::Function::randomSwitch, (float) (r - 10) / 100.0f); break;
                         }
                         safe->updateUndoButtons();
                     });
}

void SourceweaverEditor::openMutate()
{
    auto panel = std::make_unique<MutatePanel> (proc, grid.getSelection(), mutateState,
                                                [safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                                { if (safe != nullptr) safe->updateUndoButtons(); });
    juce::CallOutBox::launchAsynchronously (std::move (panel), mutateButton.getBounds(), this);
}

void SourceweaverEditor::openCurve()
{
    src::CellValue tmpl;
    tmpl.active = true;
    auto panel = std::make_unique<CurvePanel> (proc, grid.getToolArea(), curveSettings, tmpl,
                                               [safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                               { if (safe != nullptr) safe->updateUndoButtons(); });
    juce::CallOutBox::launchAsynchronously (std::move (panel), curveButton.getBounds(), this);
}

void SourceweaverEditor::showGenerateMenu()
{
    using K = src::GenKind;
    juce::PopupMenu m;
    m.addSectionHeader ("Generate into the selection / rows");
    const std::pair<K, const char*> items[] = {
        { K::drum, "Drum pattern..." }, { K::euclidean, "Euclidean rhythm..." }, { K::fibonacci, "Fibonacci / golden ratio..." },
        { K::randomWalk, "Random walk..." }, { K::density, "Density..." }, { K::automaton, "Cellular automaton..." },
        { K::markov, "Learn from this (Markov)..." }, { K::polymeter, "Polymeter..." }, { K::scales, "Scales..." } };
    for (auto& [k, name] : items)
    {
        m.addItem (1 + (int) k, name);
        if (k == K::drum || k == K::polymeter) m.addSeparator();
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&generateButton),
                     [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int r)
                     {
                         if (safe != nullptr && r > 0) safe->openGenerator ((src::GenKind) (r - 1));
                     });
}

void SourceweaverEditor::openGenerator (src::GenKind kind)
{
    GeneratorPanel::Targets t;
    const auto& sel = grid.getSelection();
    t.hasSelection = sel.any();
    t.selection = sel.bounds();
    t.selectedRows = rowList.getSelectedRows();
    for (int r = 0; r < src::kNumRows; ++r)
        if (! proc.isSlotEmpty (r) || proc.isSlotMissing (r) || proc.getRowMidi (r).output == src::RowOutput::midi
            || proc.getRowMidi (r).output == src::RowOutput::both)
            t.soundRows.push_back (r);
    if (t.soundRows.empty()) for (int r = 0; r < src::kNumRows; ++r) t.soundRows.push_back (r);
    t.length = proc.getEngine().getPatternLength();

    src::CellValue tmpl;
    tmpl.active = true;
    auto panel = std::make_unique<GeneratorPanel> (proc, kind, genSettings, t, tmpl,
                                                   [safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                                   {
                                                       if (safe != nullptr) { safe->updateUndoButtons(); safe->grid.repaint(); }
                                                   });
    juce::CallOutBox::launchAsynchronously (std::move (panel), generateButton.getBounds(), this);
}

//==============================================================================
// Phase 6: MIDI, export, recording
//==============================================================================
void SourceweaverEditor::showMidiMenu()
{
    const auto ms = proc.getMidiSettings();
    juce::PopupMenu m;
    m.addSectionHeader (ms.rowMode == 0 ? "Notes from " + juce::MidiMessage::getMidiNoteName (ms.lowestNote, true, true, 3)
                                              + " up play rows 1-32"
                                        : juce::String ("MIDI channels 1-16 play rows, the note sets the pitch"));
    m.addItem (1, "Record notes into the pattern (while playing)", true, proc.getRecordNotes());
    m.addSeparator();
    m.addItem (2, "Bank 1: channels play rows 1-16", ms.rowMode == 1, proc.getMidiBank() == 0);
    m.addItem (3, "Bank 2: channels play rows 17-32", ms.rowMode == 1, proc.getMidiBank() == 1);
    m.addSeparator();
    m.addItem (4, "MIDI Learn (link knobs and faders)...");
    m.addItem (5, "MIDI settings...");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&midiButton),
                     [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int r)
                     {
                         if (safe == nullptr) return;
                         auto& p = safe->proc;
                         if (r == 1) p.setRecordNotes (! p.getRecordNotes());
                         if (r == 2 || r == 3) p.setMidiBank (r - 2);
                         if (r == 4) safe->setLearnMode (true);
                         if (r == 5) safe->showMidiSettings();
                         safe->midiButton.setToggleState (p.getRecordNotes(), juce::dontSendNotification);
                     });
}

void SourceweaverEditor::showMidiSettings()
{
    const auto ms = proc.getMidiSettings();
    auto* w = new juce::AlertWindow ("MIDI settings", "How incoming MIDI plays Sourceweaver. These settings are kept for every project.",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addComboBox ("mode", { "By note: each note plays a row", "By channel: channels 1-16 play rows, the note sets the pitch" },
                    "Notes choose rows");
    w->getComboBoxComponent ("mode")->setSelectedItemIndex (ms.rowMode);
    juce::StringArray notes;
    for (int n = 0; n <= 127 - 31; ++n) notes.add (juce::MidiMessage::getMidiNoteName (n, true, true, 3) + "  (" + juce::String (n) + ")");
    w->addComboBox ("low", notes, "By note: the note for row 1");
    w->getComboBoxComponent ("low")->setSelectedItemIndex (ms.lowestNote);
    w->addComboBox ("vel", { "Sets the step's volume", "Ignored (always 80%)" }, "Velocity");
    w->getComboBoxComponent ("vel")->setSelectedItemIndex (ms.velocityToVolume ? 0 : 1);
    juce::StringArray ccs { "Off" };
    for (int c = 1; c <= 119; ++c) ccs.add ("CC " + juce::String (c));
    const std::pair<const char*, int> ccFields[] = { { "Knob for step volume", ms.ccVolume }, { "Knob for step pan", ms.ccPan },
                                                     { "Knob for step pitch", ms.ccPitch } };
    int k = 0;
    for (auto& [label, value] : ccFields)
    {
        const auto id = "cc" + juce::String (k++);
        w->addComboBox (id, ccs, label);
        w->getComboBoxComponent (id)->setSelectedItemIndex (juce::jlimit (0, 119, value));
    }
    w->addTextBlock ("The step knobs change the selected steps (or, by channel, the row the channel plays).");
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
    {
        if (result == 1)
        {
            SourceweaverProcessor::MidiSettings s;
            s.rowMode = w->getComboBoxComponent ("mode")->getSelectedItemIndex();
            s.lowestNote = w->getComboBoxComponent ("low")->getSelectedItemIndex();
            s.velocityToVolume = w->getComboBoxComponent ("vel")->getSelectedItemIndex() == 0;
            s.ccVolume = w->getComboBoxComponent ("cc0")->getSelectedItemIndex();
            s.ccPan = w->getComboBoxComponent ("cc1")->getSelectedItemIndex();
            s.ccPitch = w->getComboBoxComponent ("cc2")->getSelectedItemIndex();
            proc.setMidiSettings (s);
        }
    }), true);
}

bool SourceweaverEditor::applyCellControl (int which, float v)
{
    const auto& sel = grid.getSelection();
    if (! sel.any()) return false;
    auto& pat = proc.getEngine().getPattern();
    for (int r = 0; r < src::kNumRows; ++r)
        for (int c = 0; c < src::kNumSteps; ++c)
        {
            if (! sel.get (r, c)) continue;
            auto cell = pat.get (r, c);
            if (! cell.active) continue;
            if (which == 0) cell.volume = v;
            if (which == 1) cell.pan = v * 2.0f - 1.0f;
            if (which == 2) cell.pitch = (float) std::lround (v * 48.0f - 24.0f);
            pat.set (r, c, cell);
        }
    grid.repaint();
    return true;
}

void SourceweaverEditor::exportWavDialog()
{
    auto* w = new juce::AlertWindow ("Export WAV", "Pattern " + juce::String (proc.getEngine().getSelectedPattern() + 1)
                                                       + ", rendered faster than real time.",
                                     juce::MessageBoxIconType::NoIcon, this);
    w->addComboBox ("rate", { "44.1 kHz", "48 kHz" }, "Sample rate");
    w->getComboBoxComponent ("rate")->setSelectedItemIndex (1);
    w->addComboBox ("bits", { "16-bit", "24-bit", "32-bit float" }, "Bit depth");
    w->getComboBoxComponent ("bits")->setSelectedItemIndex (1);
    w->addComboBox ("end", { "Ends cleanly: ready to loop (tails continue at the start)", "Let sounds ring out at the end" }, "Ending");
    w->addComboBox ("what", { "All rows in one file", "Stems: one file per row that plays" }, "Export");
    w->getComboBoxComponent ("what")->setSelectedItemIndex (proc.getExportStems() ? 1 : 0);
    if (proc.anyRecursiveOn())
    {
        w->addComboBox ("fx", { "Dry: without Recursive", "Wet: with Recursive, as you hear it" }, "Recursive");
        w->getComboBoxComponent ("fx")->setSelectedItemIndex (proc.getExportFxMode());
    }
    w->addButton ("Export...", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int result)
    {
        if (result != 1) return;
        SourceweaverProcessor::ExportOptions opt;
        opt.sampleRate = w->getComboBoxComponent ("rate")->getSelectedItemIndex() == 0 ? 44100.0 : 48000.0;
        opt.bits = std::array<int, 3> { 16, 24, 32 }[(size_t) juce::jlimit (0, 2, w->getComboBoxComponent ("bits")->getSelectedItemIndex())];
        opt.ringOut = w->getComboBoxComponent ("end")->getSelectedItemIndex() == 1;
        if (auto* fxBox = w->getComboBoxComponent ("fx"))
        {
            proc.setExportFxMode (fxBox->getSelectedItemIndex());
            updateFxModeButton();
        }
        proc.setExportStems (w->getComboBoxComponent ("what")->getSelectedItemIndex() == 1);
        updateStemsButton();
        const bool stems = proc.getExportStems();
        const int fxMode = proc.anyRecursiveOn() ? proc.getExportFxMode() : 0;
        const int pattern = proc.getEngine().getSelectedPattern();
        chooser = std::make_unique<juce::FileChooser> ("Export WAV", SourceweaverProcessor::getUserFolder ("Output")
                                                                         .getChildFile (proc.suggestedExportName (pattern) + ".wav"), "*.wav");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
                              [this, opt, pattern, fxMode, stems] (const juce::FileChooser& fc)
                              {
                                  auto f = fc.getResult();
                                  if (f == juce::File()) return;
                                  f = f.withFileExtension ("wav");
                                  juce::StringArray written;
                                  const auto err = proc.exportWavWithFx (pattern, opt, fxMode, stems, f, written);
                                  if (err.isNotEmpty()) reportErrors ({ err }, "Export failed");
                                  else
                                  {
                                      statusText = written.size() > 1 ? "Saved " + juce::String (written.size()) + " stems in "
                                                                            + juce::File (written[0]).getParentDirectory().getFullPathName()
                                                                      : "Saved " + written.joinIntoString ("  +  ");
                                      repaint();
                                  }
                              });
    }), true);
}

void SourceweaverEditor::exportMidiDialog()
{
    const int pattern = proc.getEngine().getSelectedPattern();
    chooser = std::make_unique<juce::FileChooser> ("Export MIDI (one track per row)", SourceweaverProcessor::getUserFolder ("MIDI")
                                                       .getChildFile (proc.suggestedExportName (pattern) + ".mid"), "*.mid");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, pattern] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("mid");
                              const auto err = proc.exportMidi (pattern, f);
                              if (err.isNotEmpty()) reportErrors ({ err }, "Export failed");
                              else { statusText = "Saved " + f.getFullPathName(); repaint(); }
                          });
}

void SourceweaverEditor::toggleRecording()
{
    if (proc.isRecording())
    {
        const auto f = proc.getRecordingFile();
        proc.stopRecording();
        statusText = "Recorded " + f.getFullPathName();
        repaint();
        return;
    }
    const auto name = "Sourceweaver recording " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".wav";
    const auto err = proc.startRecording (SourceweaverProcessor::getUserFolder ("Output").getChildFile (name));
    if (err.isNotEmpty()) reportErrors ({ err }, "Could not record");
    recButton.setToggleState (proc.isRecording(), juce::dontSendNotification);
}

void SourceweaverEditor::setLearnMode (bool on)
{
    if (! on)
    {
        proc.learn (SourceweaverProcessor::LearnTarget::numTargets);
        learnOverlay.reset();
        return;
    }
    using T = SourceweaverProcessor::LearnTarget;
    learnOverlay = std::make_unique<LearnOverlay> (proc, [safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                                   {
                                                       if (safe != nullptr)
                                                           juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->setLearnMode (false); });
                                                   });
    learnOverlay->setTargets ({ { T::play, &playButton }, { T::tempo, &tempo }, { T::grid, &quantize }, { T::steps, &lengthBox },
                                { T::volume, &volume }, { T::pattern, &patternStrip }, { T::bank, &midiButton } });
    addAndMakeVisible (*learnOverlay);
    learnOverlay->setBounds (getLocalBounds());
    learnOverlay->toFront (true);
}

//==============================================================================
LearnOverlay::LearnOverlay (SourceweaverProcessor& p, std::function<void()> onDone) : proc (p)
{
    done.onClick = std::move (onDone);
    done.setTooltip ("Finish MIDI Learn (or press Esc).");
    addAndMakeVisible (done);
    setWantsKeyboardFocus (false);
}

juce::Rectangle<int> LearnOverlay::areaOf (juce::Component* c) const
{
    return getLocalArea (c, c->getLocalBounds()).expanded (2);
}

void LearnOverlay::resized()
{
    done.setBounds (getLocalBounds().removeFromBottom (24).removeFromRight (90).reduced (4, 2));
}

void LearnOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.45f));
    auto bar = getLocalBounds().removeFromBottom (24);
    g.setColour (look::panel);
    g.fillRect (bar);
    g.setColour (look::accent);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    const bool waiting = proc.getLearning() != SourceweaverProcessor::LearnTarget::numTargets;
    g.drawText (waiting ? "MIDI Learn: now move a knob, fader or button on your controller..."
                        : "MIDI Learn: click a control, then move a knob or fader. Right-click a control to unlink it.",
                bar.reduced (8, 0), juce::Justification::centredLeft, true);

    g.setFont (juce::FontOptions (11.0f));
    for (auto& [t, c] : targets)
    {
        if (c == nullptr || ! c->isVisible()) continue;
        const auto r = areaOf (c);
        const bool isWaiting = proc.getLearning() == t;
        g.setColour (look::accent.withAlpha (isWaiting ? 0.5f : 0.15f));
        g.fillRect (r);
        g.setColour (look::accent);
        g.drawRect (r, isWaiting ? 2 : 1);
        const auto text = proc.mappingText (t);
        const auto label = isWaiting ? juce::String ("move a knob") : text.isNotEmpty() ? text : SourceweaverProcessor::learnTargetName (t);
        auto tag = juce::Rectangle<int> (r.getX(), r.getBottom() + 1, juce::jmax (r.getWidth(), 70), 14);
        g.setColour (look::background);
        g.fillRect (tag);
        g.setColour (text.isNotEmpty() || isWaiting ? look::accent : look::text);
        g.drawText (label, tag, juce::Justification::centred, true);
    }
}

void LearnOverlay::mouseDown (const juce::MouseEvent& e)
{
    for (auto& [t, c] : targets)
        if (c != nullptr && areaOf (c).contains (e.getPosition()))
        {
            if (e.mods.isPopupMenu()) proc.forgetMapping (t);
            else proc.learn (proc.getLearning() == t ? SourceweaverProcessor::LearnTarget::numTargets : t);
            repaint();
            return;
        }
}

//==============================================================================
void SourceweaverEditor::togglePlay()
{
    auto& e = proc.getEngine();
    e.setPlaying (! e.isPlaying());
    updatePlayButton();
}

void SourceweaverEditor::updatePlayButton()
{
    const bool playing = proc.getEngine().isPlaying() || proc.getEngine().isRunning();
    playButton.setButtonText (playing ? "Stop" : "Play");
    playButton.setColour (juce::TextButton::buttonColourId,
                          playing ? look::accent.darker (0.3f) : look::panel.brighter (0.1f));
}

void SourceweaverEditor::updateUndoButtons()
{
    undoButton.setEnabled (proc.getHistory().canUndo());
    redoButton.setEnabled (proc.getHistory().canRedo());
}

void SourceweaverEditor::doUndo()
{
    if (proc.getHistory().undo()) grid.repaint();
    updateUndoButtons();
}

void SourceweaverEditor::doRedo()
{
    if (proc.getHistory().redo()) grid.repaint();
    updateUndoButtons();
}

void SourceweaverEditor::editPattern (const std::function<void()>& change)
{
    auto& h = proc.getHistory();
    h.begin();
    change();
    h.commit();
    grid.repaint();
    updateUndoButtons();
}

void SourceweaverEditor::selectTool (GridView::Tool t)
{
    using T = GridView::Tool;
    grid.setTool (t);
    drawButton.setToggleState (t == T::draw, juce::dontSendNotification);
    lineButton.setToggleState (t == T::line, juce::dontSendNotification);
    eraseButton.setToggleState (t == T::erase, juce::dontSendNotification);
    selectButton.setToggleState (t == T::select, juce::dontSendNotification);
    moveButton.setToggleState (t == T::move, juce::dontSendNotification);
    timingButton.setToggleState (t == T::timing, juce::dontSendNotification);
    chanceButton.setToggleState (t == T::chance, juce::dontSendNotification);

    const bool drawing = t == T::draw || t == T::line;
    variationLabel.setVisible (drawing);        variation.setVisible (drawing);
    monoButton.setVisible (drawing);   // Mono is an option of Draw and Line (Pattern and Curve follow it too)
    for (juce::Component* c : { (juce::Component*) &copyButton, (juce::Component*) &cutButton, (juce::Component*) &pasteButton,
                                (juce::Component*) &duplicateButton, (juce::Component*) &repeatButton, (juce::Component*) &repeatCount })
        c->setVisible (t == T::select);
    moveHint.setVisible (t == T::move);
    updateSelectButtons();
    eraserLabel.setVisible (t == T::erase);     eraserSize.setVisible (t == T::erase);
    timingToolLabel.setVisible (t == T::timing); timingChoice.setVisible (t == T::timing);
    chanceToolLabel.setVisible (t == T::chance); chanceValue.setVisible (t == T::chance);
}

void SourceweaverEditor::fillTimingChoices()
{
    const int q = proc.getEngine().getQuantizeIndex();
    lastQuantizeForTiming = q;
    const int selected = timingChoice.getSelectedId();
    timingChoice.clear (juce::dontSendNotification);
    timingChoice.addItem ("Random repeat", GridView::kTimingRandomRepeat + 2 + 100);
    timingChoice.addItem ("Random stretch", GridView::kTimingRandomStretch + 2 + 100);
    timingChoice.addItem ("Random (either)", GridView::kTimingRandomAny + 2 + 100);
    timingChoice.addSeparator();
    timingChoice.addItem (CellEditor::describeTiming (-1, q), 1);
    for (int i = 0; i < src::getNumNoteLengths(); ++i)
        timingChoice.addItem (CellEditor::describeTiming (i, q), i + 2);

    // Ids: 1 = grid, 2.. = note lengths, 96..98 = random choices (id - 2 - 100 gives the code).
    timingChoice.onChange = [this]
    {
        const int id = timingChoice.getSelectedId();
        grid.setTimingChoice (id > 50 ? id - 2 - 100 : id - 2);
    };
    timingChoice.setSelectedId (selected != 0 ? selected : src::findNoteLength ("1/64") + 2, juce::sendNotification);
}

void SourceweaverEditor::setHoverText (int row, int col)
{
    if (row < 0)
        statusText = "Create a source of sounds. Create a pattern. Weave it. Click a row name to hear it. "
                     "Drop audio files/folders anywhere to add them. With no audio, sends MIDI.";
    else
    {
        const auto name = ! proc.isSlotEmpty (row) ? proc.getSlotName (row)
                        : proc.rowSendsMidi (row) ? "MIDI " + proc.rowMidiText (row) : juce::String ("(empty)");
        statusText = "Row " + juce::String (row + 1) + "  " + name;
        if (col >= 0)
        {
            statusText << "    Step " << (col + 1);
            const auto c = proc.getEngine().getPattern().get (row, col);
            if (c.active) statusText << "    " << look::describeCell (c, proc.rowSendsMidi (row) && ! proc.getEngine().rowPlaysSample (row));
        }
    }
    const int selected = grid.getSelection().count();
    if (selected > 0)
        statusText = juce::String (selected) + " cells selected (Esc = none)    " + statusText;
    repaint (getLocalBounds().removeFromBottom (kStatusBar));
}

void SourceweaverEditor::timerCallback()
{
    updatePlayButton();
    updateUndoButtons();
    if (isMouseOverOrDragging (true) || hasKeyboardFocus (true))
        src::setGridColumns (proc.getGridColumns());   // this window's grid width is the one the tools use
    if (isShowing() && juce::Component::getCurrentlyFocusedComponent() == nullptr && juce::Process::isForegroundProcess())
        grabKeyboardFocus();
    if (proc.anyRowArmed() || proc.getTakeState() != SourceweaverProcessor::TakeState::idle) rowList.repaint();
    if (proc.isRecording())
    {
        const int secs = proc.getRecordingSeconds();
        recButton.setButtonText (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x8f ")) + juce::String (secs / 60) + ":"
                                 + juce::String (secs % 60).paddedLeft ('0', 2));
    }
    if (proc.getRecordNotes()) grid.repaint();   // notes arriving from MIDI
    if (rack != nullptr || rack2 != nullptr) updateModRings();
    if (proc.isModOn() != (modCard != nullptr)) { syncRecursive(); resized(); }   // e.g. right-click > Modulate added it
    auto& e = proc.getEngine();
    if (e.getSelectedPattern() != shownPattern || e.isUsingHostTempo() != shownHostTempo || e.isUsingHostTempo())
        refreshPatternControls();
    if (proc.getEngine().getQuantizeIndex() != lastQuantizeForTiming)
        fillTimingChoices();   // "repeat x4" / "stretch x2" labels follow the grid step
    const int v = proc.getEngine().getNumActiveVoices() + 1000 * proc.getEngine().getNumHeldMidiNotes();
    if (v != lastVoiceCount)
    {
        lastVoiceCount = v;
        repaint (getLocalBounds().removeFromBottom (kStatusBar));
    }
}

void SourceweaverEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rowList.repaint();
    soundPanel.refresh();
    if (proc.isRecursiveOn (0) != (rack != nullptr) || proc.isRecursiveOn (1) != (rack2 != nullptr)
        || proc.isModOn() != (modCard != nullptr)) { syncRecursive(); resized(); }
    shownPattern = -1;   // force a full refresh (a file may have changed tempo, grid or length)
    refreshPatternControls();
    volume.setValue (proc.getEngine().getMasterVolume(), juce::dontSendNotification);
    syncButton.setToggleState (proc.getEngine().getSyncToHost(), juce::dontSendNotification);
    patternStrip.repaint();
    grid.repaint();
    updateUndoButtons();
    if (learnOverlay != nullptr) learnOverlay->repaint();
    recButton.setToggleState (proc.isRecording(), juce::dontSendNotification);
    if (! proc.isRecording()) recButton.setButtonText ("Rec");
}

void SourceweaverEditor::refreshPatternControls()
{
    auto& e = proc.getEngine();
    const bool host = e.isUsingHostTempo();
    // The grid follows the pattern's length: 64 columns only while it is longer than 32 steps.
    // (Not in the middle of a mouse drag, e.g. the loop bar's end: the grid would change under the mouse.)
    if ((e.getPatternQuarters() != shownLength || e.getSelectedPattern() != shownPattern)
        && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        fitGridToLength();
    if (proc.getGridColumns() != shownGridColumns)
    {
        shownGridColumns = proc.getGridColumns();
        src::setGridColumns (shownGridColumns);
        lengthBox.setRange (1, src::kNumSteps);
        lengthBox.setValue (e.getPatternSteps(), juce::dontSendNotification);
        resized();
        repaint();
    }
    if (e.getSelectedPattern() != shownPattern)
    {
        // A different pattern: its grid step and length, and a fresh selection.
        shownPattern = e.getSelectedPattern();
        quantize.setValue (src::speedPositionOf (e.getQuantizeIndex()), juce::dontSendNotification);
        drawGrid.setSelectedId (proc.getDrawGridIndex() + 1, juce::dontSendNotification);
        lengthBox.setRange (1, src::kNumSteps);
        lengthBox.setValue (e.getPatternSteps(), juce::dontSendNotification);
        grid.clearSelection();
        updateUndoButtons();
    }
    if (! tempo.isBeingEdited())
        tempo.setValue (host ? e.getEffectiveTempo() : e.getTempo(), juce::dontSendNotification);
    if (host != shownHostTempo)
    {
        shownHostTempo = host;
        tempo.setEnabled (! host);
        tempo.setTooltip (host ? "Following the DAW's tempo. Turn Sync off to use the pattern's own tempo."
                               : "Tempo of this pattern, 1 to 360 BPM.\nDrag up/down or scroll to change it (hold Ctrl for fine steps).\n"
                                 "Double-click to type a value. Alt-click goes back to 120.");
    }
    patternStrip.repaint();
}

//==============================================================================
void SourceweaverEditor::showSourceMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Fill the Source (" + juce::String (src::kNumSlots) + " sounds)");
    m.addItem (1, "Add files...  (fills the empty rows)");
    m.addItem (2, "Add folder...  (fills the empty rows)");
    m.addItem (3, "Random from folder tree...  (replaces all)");
    if (randomFolder.isDirectory())
        m.addItem (4, "Re-roll random from \"" + randomFolder.getFileName() + "\"");
    m.addItem (5, "Slice one long file into " + juce::String (src::kNumSlots) + ", in order...  (replaces all, writes a ladder)");
    m.addItem (9, "Slice one long file into " + juce::String (src::kNumSlots) + " at random places...  (replaces all, writes a ladder)");
    using S = SourceweaverProcessor::SliceToGrid;
    const auto slice = proc.getSliceToGrid();
    juce::PopupMenu sliceMenu;
    sliceMenu.addItem (20, "Off: load every file whole", true, slice == S::off);
    sliceMenu.addItem (21, "Longer than 1 step", true, slice == S::step);
    sliceMenu.addItem (22, "Longer than 1 beat", true, slice == S::beat);
    sliceMenu.addItem (23, "Longer than 1 bar", true, slice == S::bar);
    m.addSubMenu ("Slice longer samples to grid", sliceMenu, true, nullptr, slice != S::off);

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sourceButton),
                     [this] (int result)
                     {
                         if (result >= 20 && result <= 23)
                         {
                             proc.setSliceToGrid ((SourceweaverProcessor::SliceToGrid) (result - 20));
                             return;
                         }
                         switch (result)
                         {
                             case 1: chooseFiles(); break;
                             case 2: chooseFolder(); break;
                             case 3: chooseRandomFolder(); break;
                             case 4: rerollRandom(); break;
                             case 5: chooseFileToSlice (false); break;
                             case 9: chooseFileToSlice (true); break;
                             default: break;
                         }
                     });
}

//==============================================================================
// Files
//==============================================================================
void SourceweaverEditor::showFileMenu()
{
    const auto project = proc.getProjectFile();
    const int pat = proc.getEngine().getSelectedPattern() + 1;
    juce::PopupMenu m;
    m.addSectionHeader (project == juce::File() ? juce::String ("Project (not saved yet)") : "Project: " + project.getFileNameWithoutExtension());
    m.addItem (1, "New project" + keysFor ("project.new"));
    m.addItem (2, "Open project..." + keysFor ("project.open"));
    m.addItem (3, "Save project" + keysFor ("project.save"));
    m.addItem (4, "Save project as..." + keysFor ("project.saveAs"));
    m.addSeparator();
    m.addItem (5, "Save pattern " + juce::String (pat) + " to a file...");
    m.addItem (6, "Load a pattern file into pattern " + juce::String (pat) + "...");
    m.addSeparator();
    m.addItem (7, "Save Source...");
    m.addItem (8, "Load Source...");
    m.addSeparator();
    m.addItem (9, "Show the Sourceweaver folder");
    m.addSeparator();
    m.addItem (12, "Settings: My commands (key commands)..." + keysFor ("view.myCommands"));
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
    if (standalone)
    {
        m.addSeparator();
        m.addItem (10, "Load last state   (what was open when the app last closed)", proc.hasLastState());
        m.addItem (11, "Close");
    }

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&fileButton),
                     [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int r) { if (safe != nullptr) safe->fileAction (r); });
}

juce::String SourceweaverEditor::keysFor (const juce::String& id) const
{
    const int i = commands.indexOf (id);
    return i >= 0 && ! commands[i].keys.isEmpty() ? "   (" + KeyCommandSet::describe (commands[i].keys) + ")" : juce::String();
}

void SourceweaverEditor::fileAction (int r)
{
    {
        const int p = proc.getEngine().getSelectedPattern();
        switch (r)
        {
            case 10:
                confirm ("Load last state", "Load what was open when Sourceweaver last closed?\nAnything not saved now is lost.", "Load",
                         [this]
                         {
                             juce::MouseCursor::showWaitCursor();
                             const auto err = proc.loadLastState();
                             juce::MouseCursor::hideWaitCursor();
                             afterLoad (err);
                         });
                break;
            case 11:
                if (auto* top = getTopLevelComponent()) top->postCommandMessage (3);
                break;
            case 1:
                confirm ("New project", "Start a new, empty project?\nAnything not saved in the current one is lost.", "New",
                         [this] { proc.newProject(); afterLoad ({}); });
                break;
            case 2: openProject(); break;
            case 3: saveProject (proc.getProjectFile() == juce::File()); break;
            case 4: saveProject (true); break;
            case 5: savePatternFile (p); break;
            case 6: loadPatternFile (p); break;
            case 7: saveSourceFile(); break;
            case 8: loadSourceFile(); break;
            case 9: SourceweaverProcessor::getUserFolder ({}).revealToUser(); break;
            case 12: openSettings(); break;
            default: break;
        }
    }
}

void SourceweaverEditor::openProject()
{
    chooser = std::make_unique<juce::FileChooser> ("Open a Sourceweaver project", SourceweaverProcessor::getUserFolder ("Projects"),
                                                   "*.srcproj");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              juce::MouseCursor::showWaitCursor();
                              const auto err = proc.loadFile (f);
                              juce::MouseCursor::hideWaitCursor();
                              afterLoad (err);
                          });
}

void SourceweaverEditor::saveProject (bool askForName)
{
    const auto current = proc.getProjectFile();
    if (! askForName && current != juce::File())
    {
        const auto err = proc.saveToFile (proc.projectToTree (current), current);
        if (err.isNotEmpty()) reportErrors ({ err }, "Saving");
        else
        {
            statusText = "Saved " + current.getFileName();
            repaint (getLocalBounds().removeFromBottom (kStatusBar));
        }
        return;
    }
    const auto start = current != juce::File() ? current : SourceweaverProcessor::getUserFolder ("Projects").getChildFile ("My project.srcproj");
    chooser = std::make_unique<juce::FileChooser> ("Save the project (Source + 16 patterns)", start, "*.srcproj");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("srcproj");
                              const auto err = proc.saveToFile (proc.projectToTree (f), f);
                              if (err.isEmpty()) proc.setProjectFile (f);
                              else reportErrors ({ err }, "Saving");
                          });
}

void SourceweaverEditor::savePatternFile (int pattern)
{
    chooser = std::make_unique<juce::FileChooser> ("Save pattern " + juce::String (pattern + 1),
                                                   SourceweaverProcessor::getUserFolder ("Patterns").getChildFile ("Pattern " + juce::String (pattern + 1) + ".srcpat"),
                                                   "*.srcpat");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, pattern] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("srcpat");
                              juce::ValueTree t ("SourceweaverPattern");
                              t.setProperty ("version", 1, nullptr);
                              t.appendChild (proc.patternToTree (pattern, f), nullptr);
                              const auto err = proc.saveToFile (t, f);
                              if (err.isNotEmpty()) reportErrors ({ err }, "Saving");
                          });
}

void SourceweaverEditor::loadPatternFile (int pattern)
{
    chooser = std::make_unique<juce::FileChooser> ("Load a pattern into pattern " + juce::String (pattern + 1),
                                                   SourceweaverProcessor::getUserFolder ("Patterns"), "*.srcpat");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, pattern] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              proc.selectPattern (pattern);
                              afterLoad (proc.loadFile (f));   // one undo step
                          });
}

void SourceweaverEditor::saveSourceFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Save the Source (the 32 sounds and their settings)",
                                                   SourceweaverProcessor::getUserFolder ("Sources").getChildFile ("My kit.src"), "*.src");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              f = f.withFileExtension ("src");
                              juce::ValueTree t ("SourceweaverSource");
                              t.setProperty ("version", 1, nullptr);
                              t.appendChild (proc.sourceToTree (f), nullptr);
                              const auto err = proc.saveToFile (t, f);
                              if (err.isNotEmpty()) reportErrors ({ err }, "Saving");
                          });
}

void SourceweaverEditor::loadSourceFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a Source (replaces all 32 sounds)",
                                                   SourceweaverProcessor::getUserFolder ("Sources"), "*.src");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (! f.existsAsFile()) return;
                              proc.getEngine().setPlaying (false);
                              juce::MouseCursor::showWaitCursor();
                              const auto err = proc.loadFile (f);
                              juce::MouseCursor::hideWaitCursor();
                              afterLoad (err);
                          });
}

void SourceweaverEditor::loadDroppedSourceweaverFile (const juce::File& f)
{
    if (! f.hasFileExtension ("srcpat")) proc.getEngine().setPlaying (false);
    juce::MouseCursor::showWaitCursor();
    const auto err = proc.loadFile (f);
    juce::MouseCursor::hideWaitCursor();
    afterLoad (err);
}

void SourceweaverEditor::afterLoad (const juce::String& error)
{
    shownPattern = -1;
    refreshPatternControls();
    rowList.setSelectedRow (rowList.getSelectedRow());
    soundPanel.setSlots (rowList.getSelectedRow(), rowList.getSelectedRows());
    grid.repaint();
    updateUndoButtons();
    if (error.isNotEmpty()) reportErrors ({ error }, "Loading");
    else if (! proc.getMissing().empty()) askAboutMissing();
}

void SourceweaverEditor::askAboutMissing()
{
    const auto& m = proc.getMissing();
    if (m.empty()) return;
    juce::StringArray names;
    for (size_t i = 0; i < juce::jmin<size_t> (8, m.size()); ++i) names.add ("  " + m[i].file.getFileName());
    if (m.size() > 8) names.add ("  ...and " + juce::String ((int) m.size() - 8) + " more");

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Some sounds were not found")
                                      .withMessage (juce::String ((int) m.size()) + " sound file(s) have moved or been renamed:\n"
                                                    + names.joinIntoString ("\n")
                                                    + "\n\nSearch a folder (and its subfolders) for them?\n"
                                                      "They stay in red in the row list until found.")
                                      .withButton ("Search a folder...")
                                      .withButton ("Not now")
                                      .withAssociatedComponent (this),
                                  [safe = juce::Component::SafePointer<SourceweaverEditor> (this)] (int result)
                                  {
                                      if (safe == nullptr || result != 1) return;
                                      auto* ed = safe.getComponent();
                                      ed->chooser = std::make_unique<juce::FileChooser> ("Where are the missing sounds?", ed->lastFolder);
                                      ed->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                                                [safe] (const juce::FileChooser& fc)
                                                                {
                                                                    if (safe == nullptr || ! fc.getResult().isDirectory()) return;
                                                                    auto* e2 = safe.getComponent();
                                                                    const int before = (int) e2->proc.getMissing().size();
                                                                    juce::MouseCursor::showWaitCursor();
                                                                    const int found = e2->proc.relinkMissing (fc.getResult());
                                                                    juce::MouseCursor::hideWaitCursor();
                                                                    e2->soundPanel.refresh();
                                                                    e2->reportErrors ({ "Found " + juce::String (found) + " of " + juce::String (before) + " sounds."
                                                                                        + (found < before ? "\nThe others are still shown in red: right-click one to load a sound by hand." : "") },
                                                                                      "Missing sounds");
                                                                });
                                  });
}

void SourceweaverEditor::chooseFiles()
{
    chooser = std::make_unique<juce::FileChooser> ("Add samples to the Source", lastFolder, proc.getAudioWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto files = fc.getResults();
                              if (files.isEmpty()) return;
                              lastFolder = files[0].getParentDirectory();
                              juce::StringArray errors;
                              proc.addFiles (files, errors);
                              reportErrors (errors);
                          });
}

void SourceweaverEditor::chooseFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Add a folder of samples", lastFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto folder = fc.getResult();
                              if (! folder.isDirectory()) return;
                              lastFolder = folder;
                              const auto files = proc.findAudioFiles (folder);
                              juce::StringArray errors;
                              if (files.isEmpty())
                                  errors.add ("No audio files (.wav, .aif, .flac) directly inside that folder.");
                              else
                                  proc.addFiles (files, errors);
                              reportErrors (errors);
                          });
}

void SourceweaverEditor::chooseRandomFolder()
{
    chooser = std::make_unique<juce::FileChooser> ("Pick a folder: sounds are chosen at random from it and all its subfolders",
                                                   randomFolder.isDirectory() ? randomFolder : lastFolder);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto folder = fc.getResult();
                              if (! folder.isDirectory()) return;
                              randomFolder = folder;
                              rerollRandom();
                          });
}

void SourceweaverEditor::rerollRandom()
{
    if (! randomFolder.isDirectory()) return;
    juce::StringArray errors;
    {
        juce::MouseCursor::showWaitCursor();
        proc.randomFromFolderTree (randomFolder, errors);
        juce::MouseCursor::hideWaitCursor();
    }
    reportErrors (errors, "Random Source");
}

void SourceweaverEditor::chooseFileToSlice (bool randomPlaces)
{
    chooser = std::make_unique<juce::FileChooser> ("Pick one long file to cut into " + juce::String (src::kNumSlots) + " slices",
                                                   lastFolder, proc.getAudioWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, randomPlaces] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (! file.existsAsFile()) return;
                              lastFolder = file.getParentDirectory();
                              juce::StringArray errors;
                              juce::MouseCursor::showWaitCursor();
                              proc.sliceFileIntoSource (file, errors, SourceweaverProcessor::getSlicesFolder(), randomPlaces);
                              juce::MouseCursor::hideWaitCursor();
                              grid.repaint();
                              updateUndoButtons();
                              reportErrors (errors, "Slicing");
                          });
}

void SourceweaverEditor::chooseFileForRow (int row)
{
    const auto start = proc.getSlotFile (row).existsAsFile() ? proc.getSlotFile (row) : lastFolder;
    chooser = std::make_unique<juce::FileChooser> ("Load a sample into row " + juce::String (row + 1),
                                                   start, proc.getAudioWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this, row] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (! file.existsAsFile()) return;
                              lastFolder = file.getParentDirectory();
                              const auto err = proc.loadIntoSlot (row, file);
                              if (err.isEmpty()) proc.auditionSlot (row);
                              else reportErrors ({ err });
                          });
}

void SourceweaverEditor::reportErrors (const juce::StringArray& errors, const juce::String& title)
{
    if (errors.isEmpty()) return;
    juce::StringArray shown;
    for (int i = 0; i < juce::jmin (10, errors.size()); ++i) shown.add (errors[i]);
    if (errors.size() > 10) shown.add ("...and " + juce::String (errors.size() - 10) + " more.");
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle (title)
                                      .withMessage (shown.joinIntoString ("\n"))
                                      .withButton ("OK")
                                      .withAssociatedComponent (this),
                                  nullptr);
}

void SourceweaverEditor::confirm (const juce::String& title, const juce::String& message, const juce::String& okText,
                               std::function<void()> action)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::QuestionIcon)
                                      .withTitle (title)
                                      .withMessage (message)
                                      .withButton (okText)
                                      .withButton ("Cancel")
                                      .withAssociatedComponent (this),
                                  [action] (int result) { if (result == 1 && action) action(); });
}

//==============================================================================
juce::Array<juce::File> SourceweaverEditor::expandDroppedFiles (const juce::StringArray& paths) const
{
    juce::Array<juce::File> files;
    for (const auto& p : paths)
    {
        const juce::File f (p);
        if (f.isDirectory()) files.addArray (proc.findAudioFiles (f));
        else if (proc.isAudioFile (f)) files.add (f);
    }
    return files;
}

bool SourceweaverEditor::isInterestedInFileDrag (const juce::StringArray& paths)
{
    for (const auto& p : paths)
    {
        const juce::File f (p);
        if (f.isDirectory() || proc.isAudioFile (f) || SourceweaverProcessor::isSourceweaverFile (f)) return true;
    }
    return false;
}

void SourceweaverEditor::filesDropped (const juce::StringArray& paths, int x, int y)
{
    // A project, pattern or Source file: load it.
    for (const auto& p : paths)
        if (SourceweaverProcessor::isSourceweaverFile (juce::File (p)))
        {
            loadDroppedSourceweaverFile (juce::File (p));
            return;
        }

    const auto files = expandDroppedFiles (paths);
    juce::StringArray errors;
    if (files.isEmpty()) errors.add ("No audio files found in what you dropped.");

    // Dropped onto a row (names or grid): load there, one file per row going down.
    // Dropped anywhere else: fill the empty rows.
    const auto pos = juce::Point<int> (x, y);
    int row = -1;
    if (rowList.getBounds().contains (pos))
        row = rowList.rowAt ((float) (y - rowList.getY()));
    else if (grid.getBounds().contains (pos))
    {
        const auto cell0 = grid.getCellBounds (0, 0).translated (grid.getX(), grid.getY());
        const int r = (int) std::floor ((float) (y - cell0.getY()) / grid.getCellSize());
        if (juce::isPositiveAndBelow (r, src::kNumRows)) row = r;
    }

    if (! files.isEmpty())
    {
        if (row >= 0) proc.loadFilesAt (row, files, errors);
        else proc.addFiles (files, errors);
        lastFolder = files[0].getParentDirectory();
    }
    reportErrors (errors);
}
