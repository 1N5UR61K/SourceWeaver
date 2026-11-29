#include "PluginEditor.h"
#include "CellEditor.h"
#include "source/Timing.h"

namespace
{
constexpr int kTopBar = 40, kToolBar = 36, kStatusBar = 24, kRowListWidth = 150, kMargin = 8;

void styleLabel (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::textDim);
    l.setJustificationType (juce::Justification::centredRight);
}
} // namespace

SourcererEditor::SourcererEditor (SourcererProcessor& p)
    : AudioProcessorEditor (p), proc (p), rowList (p), grid (p)
{
    setLookAndFeel (&lnf);
    auto& engine = proc.getEngine();
    lastFolder = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

    //--- top bar --------------------------------------------------------------
    playButton.setClickingTogglesState (false);
    playButton.setTooltip ("Start / stop the sequencer (Space bar).");
    playButton.onClick = [this] { togglePlay(); };
    addAndMakeVisible (playButton);

    guideButton.setClickingTogglesState (true);
    guideButton.setToggleState (true, juce::dontSendNotification);
    guideButton.setTooltip ("Show beat lines and the 4 x 4 areas (each area = 16 steps x 16 rows).");
    guideButton.onClick = [this] { grid.setGuide (guideButton.getToggleState()); };
    addAndMakeVisible (guideButton);

    styleLabel (quantizeLabel, "Grid");
    addAndMakeVisible (quantizeLabel);
    for (int i = 0; i < src::getNumNoteLengths(); ++i)
        quantize.addItem (src::getNoteLength (i).name, i + 1);
    quantize.setSelectedId (engine.getQuantizeIndex() + 1, juce::dontSendNotification);
    quantize.setScrollWheelEnabled (true);
    quantize.setTooltip ("Length of one step (one column). 1/16 = 4 bars across the grid.\n"
                         "T = triplet, D = dotted. Scroll the mouse wheel over it to change quickly.");
    quantize.onChange = [this] { proc.getEngine().setQuantizeIndex (quantize.getSelectedId() - 1); };
    addAndMakeVisible (quantize);

    styleLabel (tempoLabel, "BPM");
    addAndMakeVisible (tempoLabel);
    tempo.setSliderStyle (juce::Slider::LinearHorizontal);
    tempo.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 56, 22);
    tempo.setRange (src::kMinTempo, src::kMaxTempo, 0.01);
    tempo.setNumDecimalPlacesToDisplay (2);
    tempo.setValue (engine.getTempo(), juce::dontSendNotification);
    tempo.setDoubleClickReturnValue (true, src::kDefaultTempo);
    tempo.setTooltip ("Tempo, 1 to 360 BPM. Hold Ctrl while dragging for fine steps.\n"
                      "Double-click to go back to 120. You can also type a value.");
    tempo.onValueChange = [this] { proc.getEngine().setTempo ((float) tempo.getValue()); };
    addAndMakeVisible (tempo);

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
    for (auto* b : { &drawButton, &eraseButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (1001);
        addAndMakeVisible (*b);
    }
    drawButton.setToggleState (true, juce::dontSendNotification);
    drawButton.onClick  = [this] { selectTool (GridView::Tool::draw); };
    eraseButton.onClick = [this] { selectTool (GridView::Tool::erase); };

    styleLabel (eraserLabel, "Size");
    addAndMakeVisible (eraserLabel);
    eraserSize.setSliderStyle (juce::Slider::LinearHorizontal);
    eraserSize.setTextBoxStyle (juce::Slider::TextBoxRight, false, 30, 22);
    eraserSize.setRange (1, 16, 1);
    eraserSize.setValue (1, juce::dontSendNotification);
    eraserSize.setTooltip ("Eraser size: 1 to 16 cells square.");
    eraserSize.onValueChange = [this] { grid.setEraserSize ((int) eraserSize.getValue()); };
    addAndMakeVisible (eraserSize);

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

    addFilesButton.setTooltip ("Add audio files to the first empty rows of the Source.");
    addFilesButton.onClick = [this] { chooseFiles(); };
    addFolderButton.setTooltip ("Add every audio file in a folder to the empty rows of the Source.");
    addFolderButton.onClick = [this] { chooseFolder(); };
    clearSourceButton.setTooltip ("Remove all samples from the Source (the steps on the grid stay).");
    clearSourceButton.onClick = [this]
    {
        confirm ("Clear Source", "Remove all 64 samples from the Source?\nThe steps on the grid are kept.", "Clear",
                 [this] { proc.clearSource(); });
    };
    clearGridButton.setTooltip ("Remove every step from the grid (the samples stay).");
    clearGridButton.onClick = [this]
    {
        confirm ("Clear Grid", "Remove every step from the grid?\n(Undo arrives in a later version.)", "Clear",
                 [this] { proc.getEngine().getPattern().clear(); grid.repaint(); });
    };
    for (auto* b : { &addFilesButton, &addFolderButton, &clearSourceButton, &clearGridButton })
        addAndMakeVisible (*b);

    //--- grid + rows ----------------------------------------------------------
    rowList.onLoadRequest = [this] (int row) { chooseFileForRow (row); };
    rowList.onHover = [this] (int row) { setHoverText (row, -1); };
    addAndMakeVisible (rowList);

    grid.onHover = [this] (int row, int col) { setHoverText (row, col); };
    grid.onCellDialog = [this] (int row, int col, juce::Rectangle<int> cellArea)
    {
        auto editor = std::make_unique<CellEditor> (proc, row, col);
        juce::CallOutBox::launchAsynchronously (std::move (editor),
                                                getLocalArea (&grid, cellArea), this);
    };
    addAndMakeVisible (grid);

    proc.addChangeListener (this);
    updatePlayButton();
    setHoverText (-1, -1);
    startTimerHz (15);

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (700, 600, 2400, 1800);
    setSize (820, 760);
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
    playButton.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (6);
    guideButton.setBounds (top.removeFromLeft (60));
    top.removeFromLeft (10);
    quantizeLabel.setBounds (top.removeFromLeft (36));
    quantize.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (10);
    volume.setBounds (top.removeFromRight (150));
    volumeLabel.setBounds (top.removeFromRight (56));
    top.removeFromRight (10);
    tempoLabel.setBounds (top.removeFromLeft (36));
    tempo.setBounds (top);

    auto tools = area.removeFromTop (kToolBar).reduced (kMargin, 6);
    drawButton.setBounds (tools.removeFromLeft (60));
    tools.removeFromLeft (4);
    eraseButton.setBounds (tools.removeFromLeft (60));
    eraserLabel.setBounds (tools.removeFromLeft (38));
    eraserSize.setBounds (tools.removeFromLeft (100));
    variationLabel.setBounds (tools.removeFromLeft (66));
    variation.setBounds (tools.removeFromLeft (130));
    clearGridButton.setBounds (tools.removeFromRight (80));
    tools.removeFromRight (4);
    clearSourceButton.setBounds (tools.removeFromRight (90));
    tools.removeFromRight (4);
    addFolderButton.setBounds (tools.removeFromRight (80));
    tools.removeFromRight (4);
    addFilesButton.setBounds (tools.removeFromRight (74));

    area.removeFromBottom (kStatusBar);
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
    if (key == juce::KeyPress::spaceKey) { togglePlay(); return true; }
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

void SourcererEditor::selectTool (GridView::Tool t)
{
    grid.setTool (t);
    drawButton.setToggleState (t == GridView::Tool::draw, juce::dontSendNotification);
    eraseButton.setToggleState (t == GridView::Tool::erase, juce::dontSendNotification);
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
}

//==============================================================================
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

void SourcererEditor::reportErrors (const juce::StringArray& errors)
{
    if (errors.isEmpty()) return;
    juce::StringArray shown;
    for (int i = 0; i < juce::jmin (10, errors.size()); ++i) shown.add (errors[i]);
    if (errors.size() > 10) shown.add ("...and " + juce::String (errors.size() - 10) + " more.");
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("Some files were not loaded")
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
