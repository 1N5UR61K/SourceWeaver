#include "PluginEditor.h"
#include "CellEditor.h"
#include "source/Timing.h"

namespace
{
constexpr int kTopBar = 40, kToolBar = 36, kStatusBar = 24, kRowListWidth = 150, kMargin = 8, kSoundPanelWidth = 280;

void styleLabel (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::textDim);
    l.setJustificationType (juce::Justification::centredRight);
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

void NumberBox::mouseDown (const juce::MouseEvent& e)
{
    dragStart = value;
    anchorY = e.position.y;
    dragged = false;
    if (e.mods.isAltDown()) setValue (defaultValue);   // Alt-click = back to default
}

void NumberBox::mouseDrag (const juce::MouseEvent& e)
{
    if (e.mods.isAltDown()) return;
    const double perPixel = e.mods.isCtrlDown() ? fine : coarse;
    dragged = true;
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
    const double step = e.mods.isCtrlDown() ? 0.1 : 1.0;
    setValue (value + (d > 0 ? step : -step));
}

void NumberBox::textWasEdited()
{
    const auto t = getText().retainCharacters ("0123456789.,").replaceCharacter (',', '.');
    if (t.isNotEmpty()) setValue (t.getDoubleValue());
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

//==============================================================================
SourcererEditor::SourcererEditor (SourcererProcessor& p)
    : AudioProcessorEditor (p), proc (p), rowList (p), grid (p), soundPanel (p)
{
    setLookAndFeel (&lnf);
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

    styleLabel (quantizeLabel, "Grid");
    addAndMakeVisible (quantizeLabel);
    for (int i = 0; i < src::getNumNoteLengths(); ++i)
        quantize.addItem (src::getNoteLength (i).name, i + 1);
    quantize.setSelectedId (engine.getQuantizeIndex() + 1, juce::dontSendNotification);
    quantize.setScrollWheelEnabled (true);
    quantize.setTooltip ("Length of one step (one column). At 1/16 the 32 steps are 2 bars.\n"
                         "T = triplet, D = dotted. Scroll the mouse wheel over it to change quickly.");
    quantize.onChange = [this] { proc.getEngine().setQuantizeIndex (quantize.getSelectedId() - 1); };
    addAndMakeVisible (quantize);

    styleLabel (tempoLabel, "BPM");
    addAndMakeVisible (tempoLabel);
    tempo.setValue (engine.getTempo(), juce::dontSendNotification);
    tempo.setDefaultValue (src::kDefaultTempo);
    tempo.setTooltip ("Tempo, 1 to 360 BPM.\nDrag up/down or scroll to change it (hold Ctrl for fine steps).\n"
                      "Double-click to type a value. Alt-click goes back to 120.");
    tempo.onValueChange = [this] { proc.getEngine().setTempo ((float) tempo.getValue()); };
    addAndMakeVisible (tempo);

    sourceButton.setTooltip ("Fill the Source (the 32 sounds, one per row): add files or a folder,\n"
                             "pick at random from a folder tree, or slice one long file.");
    sourceButton.onClick = [this] { showSourceMenu(); };
    addAndMakeVisible (sourceButton);

    styleLabel (volumeLabel, "Volume");
    addAndMakeVisible (volumeLabel);
    volume.setSliderStyle (juce::Slider::LinearHorizontal);
    volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 22);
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
                           "Drag an existing step: up/down = volume, left/right = pan, Alt + drag = pitch,\n"
                           "add Shift for fine moves. Ctrl-click opens the step's settings.");
    eraseButton.setTooltip ("Eraser: click or drag to remove steps. Set the size next to it.");
    timingButton.setTooltip ("Timing (Repeat / Stretch): click or drag over steps to give them the timing chosen next to it.\n"
                             "Shorter than the grid = the step repeats (ratchet); longer = the sound is stretched.\n"
                             "Right-click puts steps back to the grid timing.");
    chanceButton.setTooltip ("Chance: click or drag over steps to set how likely they are to play each time round.\n"
                             "Right-click puts steps back to 100%.");
    for (auto* b : { &drawButton, &eraseButton, &timingButton, &chanceButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1001);
        addAndMakeVisible (*b);
    }
    drawButton.setToggleState (true, juce::dontSendNotification);
    drawButton.onClick   = [this] { selectTool (GridView::Tool::draw); };
    eraseButton.onClick  = [this] { selectTool (GridView::Tool::erase); };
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
                           "in that column, so each moment plays a single sound (good for melodies and wave sequences).");
    monoButton.onClick = [this] { grid.setMono (monoButton.getToggleState()); };
    addAndMakeVisible (monoButton);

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

    clearGridButton.setTooltip ("Remove every step from the grid (the samples stay). You can undo it.");
    clearGridButton.onClick = [this] { editPattern ([this] { proc.getEngine().getPattern().clear(); }); };
    addAndMakeVisible (clearGridButton);

    //--- grid + rows ----------------------------------------------------------
    rowList.onLoadRequest = [this] (int row) { chooseFileForRow (row); };
    rowList.onHover = [this] (int row) { setHoverText (row, -1); };
    rowList.onSelect = [this] (int row) { soundPanel.setSlot (row); };
    addAndMakeVisible (rowList);
    addAndMakeVisible (soundPanel);

    grid.onHover = [this] (int row, int col) { setHoverText (row, col); };
    grid.onEdited = [this] { updateUndoButtons(); };
    grid.onCellDialog = [this] (int row, int col, juce::Rectangle<int> cellArea)
    {
        auto editor = std::make_unique<CellEditor> (proc, row, col);
        juce::CallOutBox::launchAsynchronously (std::move (editor), getLocalArea (&grid, cellArea), this);
    };
    addAndMakeVisible (grid);

    proc.addChangeListener (this);
    updatePlayButton();
    updateUndoButtons();
    setHoverText (-1, -1);
    startTimerHz (15);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (1000, 600, 2600, 1800);
    setSize (1140, 780);
    selectTool (GridView::Tool::draw);
}

SourcererEditor::~SourcererEditor()
{
    proc.removeChangeListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void SourcererEditor::paint (juce::Graphics& g)
{
    g.fillAll (look::background);
    g.setColour (look::panel);
    g.fillRect (0, 0, getWidth(), kTopBar + kToolBar);
    g.setColour (look::lineBar);
    g.fillRect (0, kTopBar + kToolBar - 1, getWidth(), 1);

    auto status = getLocalBounds().removeFromBottom (kStatusBar);
    g.setColour (look::panel);
    g.fillRect (status);
    g.setColour (look::textDim);
    g.setFont (juce::FontOptions (13.0f));
    const auto voices = juce::String (proc.getEngine().getNumActiveVoices()) + " voices";
    g.drawText (statusText, status.reduced (kMargin, 0), juce::Justification::centredLeft, true);
    g.drawText (voices, status.reduced (kMargin, 0), juce::Justification::centredRight, false);
}

void SourcererEditor::resized()
{
    auto area = getLocalBounds();

    auto top = area.removeFromTop (kTopBar).reduced (kMargin, 6);
    playButton.setBounds (top.removeFromLeft (64));
    top.removeFromLeft (8);
    undoButton.setBounds (top.removeFromLeft (52));
    top.removeFromLeft (2);
    redoButton.setBounds (top.removeFromLeft (52));
    top.removeFromLeft (8);
    guideButton.setBounds (top.removeFromLeft (56));
    quantizeLabel.setBounds (top.removeFromLeft (40));
    quantize.setBounds (top.removeFromLeft (78));
    tempoLabel.setBounds (top.removeFromLeft (40));
    tempo.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (10);
    sourceButton.setBounds (top.removeFromLeft (70));
    volume.setBounds (top.removeFromRight (130));
    volumeLabel.setBounds (top.removeFromRight (54));

    auto tools = area.removeFromTop (kToolBar).reduced (kMargin, 6);
    for (auto* b : { &drawButton, &eraseButton, &timingButton, &chanceButton })
    {
        b->setBounds (tools.removeFromLeft (62));
        tools.removeFromLeft (3);
    }
    tools.removeFromLeft (8);
    monoButton.setBounds (tools.removeFromLeft (54));
    clearGridButton.setBounds (tools.removeFromRight (84));

    // The options area shows the settings of the selected tool.
    auto options = tools.withTrimmedLeft (4);
    const auto optLabel = options.removeFromLeft (66);
    for (auto* l : { &variationLabel, &eraserLabel, &timingToolLabel, &chanceToolLabel }) l->setBounds (optLabel);
    variation.setBounds (options.withWidth (170));
    eraserSize.setBounds (options.withWidth (150));
    timingChoice.setBounds (options.withWidth (210));
    chanceValue.setBounds (options.withWidth (170));

    area.removeFromBottom (kStatusBar);
    soundPanel.setBounds (area.removeFromRight (kSoundPanelWidth));
    area.reduce (kMargin, kMargin);
    auto rows = area.removeFromLeft (kRowListWidth);
    grid.setBounds (area);

    // Line the sample names up with the grid's rows.
    const auto gridCell0 = grid.getCellBounds (0, 0);
    rowList.setBounds (rows.getX(), area.getY(), rows.getWidth(), area.getHeight());
    rowList.setLayout ((float) gridCell0.getY(), grid.getCellSize());
}

bool SourcererEditor::keyPressed (const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();
    if (key == juce::KeyPress::spaceKey) { togglePlay(); return true; }
    if (mods.isCommandDown() && key.getKeyCode() == 'Z')
    {
        if (mods.isShiftDown()) doRedo(); else doUndo();
        return true;
    }
    if (mods.isCommandDown() && key.getKeyCode() == 'Y') { doRedo(); return true; }
    return false;
}

//==============================================================================
void SourcererEditor::togglePlay()
{
    auto& e = proc.getEngine();
    e.setPlaying (! e.isPlaying());
    updatePlayButton();
}

void SourcererEditor::updatePlayButton()
{
    const bool playing = proc.getEngine().isPlaying();
    playButton.setButtonText (playing ? "Stop" : "Play");
    playButton.setColour (juce::TextButton::buttonColourId,
                          playing ? look::accent.darker (0.3f) : look::panel.brighter (0.1f));
}

void SourcererEditor::updateUndoButtons()
{
    undoButton.setEnabled (proc.getHistory().canUndo());
    redoButton.setEnabled (proc.getHistory().canRedo());
}

void SourcererEditor::doUndo()
{
    if (proc.getHistory().undo()) grid.repaint();
    updateUndoButtons();
}

void SourcererEditor::doRedo()
{
    if (proc.getHistory().redo()) grid.repaint();
    updateUndoButtons();
}

void SourcererEditor::editPattern (const std::function<void()>& change)
{
    auto& h = proc.getHistory();
    h.begin();
    change();
    h.commit();
    grid.repaint();
    updateUndoButtons();
}

void SourcererEditor::selectTool (GridView::Tool t)
{
    using T = GridView::Tool;
    grid.setTool (t);
    drawButton.setToggleState (t == T::draw, juce::dontSendNotification);
    eraseButton.setToggleState (t == T::erase, juce::dontSendNotification);
    timingButton.setToggleState (t == T::timing, juce::dontSendNotification);
    chanceButton.setToggleState (t == T::chance, juce::dontSendNotification);

    variationLabel.setVisible (t == T::draw);   variation.setVisible (t == T::draw);
    eraserLabel.setVisible (t == T::erase);     eraserSize.setVisible (t == T::erase);
    timingToolLabel.setVisible (t == T::timing); timingChoice.setVisible (t == T::timing);
    chanceToolLabel.setVisible (t == T::chance); chanceValue.setVisible (t == T::chance);
}

void SourcererEditor::fillTimingChoices()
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

void SourcererEditor::setHoverText (int row, int col)
{
    if (row < 0)
        statusText = "Click a row name to hear it. Drop audio files or folders anywhere to add them.";
    else
    {
        const auto name = proc.isSlotEmpty (row) ? juce::String ("(empty)") : proc.getSlotName (row);
        statusText = "Row " + juce::String (row + 1) + "  " + name;
        if (col >= 0)
        {
            statusText << "    Step " << (col + 1);
            const auto c = proc.getEngine().getPattern().get (row, col);
            if (c.active) statusText << "    " << look::describeCell (c);
        }
    }
    repaint (getLocalBounds().removeFromBottom (kStatusBar));
}

void SourcererEditor::timerCallback()
{
    updatePlayButton();
    updateUndoButtons();
    if (proc.getEngine().getQuantizeIndex() != lastQuantizeForTiming)
        fillTimingChoices();   // "repeat x4" / "stretch x2" labels follow the grid step
    const int v = proc.getEngine().getNumActiveVoices();
    if (v != lastVoiceCount)
    {
        lastVoiceCount = v;
        repaint (getLocalBounds().removeFromBottom (kStatusBar));
    }
}

void SourcererEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rowList.repaint();
    soundPanel.refresh();
}

//==============================================================================
void SourcererEditor::showSourceMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Fill the Source (" + juce::String (src::kNumSlots) + " sounds)");
    m.addItem (1, "Add files...  (fills the empty rows)");
    m.addItem (2, "Add folder...  (fills the empty rows)");
    m.addItem (3, "Random from folder tree...  (replaces all)");
    if (randomFolder.isDirectory())
        m.addItem (4, "Re-roll random from \"" + randomFolder.getFileName() + "\"");
    m.addItem (5, "Slice one long file into " + juce::String (src::kNumSlots) + "...  (replaces all)");
    m.addSeparator();
    m.addItem (6, "Clear Source");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&sourceButton),
                     [this] (int result)
                     {
                         switch (result)
                         {
                             case 1: chooseFiles(); break;
                             case 2: chooseFolder(); break;
                             case 3: chooseRandomFolder(); break;
                             case 4: rerollRandom(); break;
                             case 5: chooseFileToSlice(); break;
                             case 6:
                                 confirm ("Clear Source", "Remove all samples from the Source?\nThe steps on the grid are kept.",
                                          "Clear", [this] { proc.clearSource(); });
                                 break;
                             default: break;
                         }
                     });
}

void SourcererEditor::chooseFiles()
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

void SourcererEditor::chooseFolder()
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

void SourcererEditor::chooseRandomFolder()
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

void SourcererEditor::rerollRandom()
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

void SourcererEditor::chooseFileToSlice()
{
    chooser = std::make_unique<juce::FileChooser> ("Pick one long file to cut into " + juce::String (src::kNumSlots) + " slices",
                                                   lastFolder, proc.getAudioWildcard());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto file = fc.getResult();
                              if (! file.existsAsFile()) return;
                              lastFolder = file.getParentDirectory();
                              juce::StringArray errors;
                              juce::MouseCursor::showWaitCursor();
                              proc.sliceFileIntoSource (file, errors);
                              juce::MouseCursor::hideWaitCursor();
                              reportErrors (errors, "Slicing");
                          });
}

void SourcererEditor::chooseFileForRow (int row)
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

void SourcererEditor::reportErrors (const juce::StringArray& errors, const juce::String& title)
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

void SourcererEditor::confirm (const juce::String& title, const juce::String& message, const juce::String& okText,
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
juce::Array<juce::File> SourcererEditor::expandDroppedFiles (const juce::StringArray& paths) const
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

bool SourcererEditor::isInterestedInFileDrag (const juce::StringArray& paths)
{
    for (const auto& p : paths)
    {
        const juce::File f (p);
        if (f.isDirectory() || proc.isAudioFile (f)) return true;
    }
    return false;
}

void SourcererEditor::filesDropped (const juce::StringArray& paths, int x, int y)
{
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
