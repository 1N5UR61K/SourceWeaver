// Every key command of the editor (Settings -> My commands can change any of their keys).
// Ids are stored in the preferences and in exported .xml files: never rename one.
#include "PluginEditor.h"

namespace
{
using KP = juce::KeyPress;
constexpr int ctrl  = juce::ModifierKeys::commandModifier;   // Ctrl on Windows / Linux, Cmd on a Mac
constexpr int shift = juce::ModifierKeys::shiftModifier;
constexpr int alt   = juce::ModifierKeys::altModifier;
KP key (int code, int mods = 0) { return KP (code, juce::ModifierKeys (mods), 0); }
} // namespace

void SourceweaverEditor::pressButton (juce::Button& b)
{
    // Like a click on the button (toggles flip first), straight away.
    if (! b.isEnabled()) return;
    if (b.getClickingTogglesState()) b.setToggleState (! b.getToggleState(), juce::dontSendNotification);
    if (b.onClick) b.onClick();
}

void SourceweaverEditor::nudgeLoop (int dStart, int dEnd)
{
    auto& e = proc.getEngine();
    const int cols = proc.getGridColumns();
    int s = e.getLoopStart(), end = e.getPatternLength();
    if (dStart != 0 && dEnd != 0)   // move the whole loop (it keeps its length)
    {
        const int w = end - s;
        s = juce::jlimit (0, cols - w, s + dStart);
        end = s + w;
    }
    else
    {
        s = juce::jlimit (0, end - 1, s + dStart);
        end = juce::jlimit (s + 1, cols, end + dEnd);
    }
    if (end > e.getPatternLength()) { e.setPatternLength (end); e.setLoopStart (s); }
    else                            { e.setLoopStart (s); e.setPatternLength (end); }
    lengthBox.setValue (e.getPatternLength(), juce::dontSendNotification);
    grid.repaint();
    loopBar.repaint();
}

void SourceweaverEditor::registerCommands()
{
    auto& c = commands;
    const bool standalone = proc.wrapperType == juce::AudioProcessor::wrapperType_Standalone;

    //--- Transport
    c.add ("transport.play", "Transport", "Play / Stop", { key (KP::spaceKey) }, [this] { togglePlay(); });
    c.add ("transport.tap", "Transport", "Tap tempo", { key ('T', shift) }, [this] { tapTempo(); },
           "Tap it in time, at least twice: the BPM follows.");
    c.add ("transport.click", "Transport", "Metronome (Click) on / off", { key ('K') }, [this] { pressButton (clickButton); });
    c.add ("transport.tempoUp", "Transport", "Tempo +1 BPM", { key ('=', ctrl) },
           [this] { tempo.setValue (tempo.getValue() + 1.0, juce::sendNotificationSync); });
    c.add ("transport.tempoDown", "Transport", "Tempo -1 BPM", { key ('-', ctrl) },
           [this] { tempo.setValue (tempo.getValue() - 1.0, juce::sendNotificationSync); });
    c.add ("transport.sync", "Transport", "Sync to the DAW on / off", {}, [this] { if (syncButton.isVisible()) pressButton (syncButton); });
    c.add ("transport.record", "Transport", "Record the output (Rec)", { key ('R', ctrl) }, [this] { toggleRecording(); });

    //--- Edit
    c.add ("edit.undo", "Edit", "Undo", { key ('Z', ctrl) }, [this] { doUndo(); });
    c.add ("edit.redo", "Edit", "Redo", { key ('Z', ctrl | shift), key ('Y', ctrl) }, [this] { doRedo(); });
    c.add ("edit.copy", "Edit", "Copy the selected steps", { key ('C', ctrl) }, [this] { grid.copySelection(); });
    c.add ("edit.cut", "Edit", "Cut the selected steps", { key ('X', ctrl) }, [this] { grid.cutSelection(); });
    c.add ("edit.paste", "Edit", "Paste", { key ('V', ctrl) }, [this] { grid.paste(); });
    c.add ("edit.duplicate", "Edit", "Duplicate the selected steps", { key ('D', ctrl) }, [this] { grid.duplicate(); });
    c.add ("edit.repeat", "Edit", "Repeat the selected steps", {}, [this] { pressButton (repeatButton); });
    c.add ("edit.selectAll", "Edit", "Select all", { key ('A', ctrl) },
           [this] { selectTool (GridView::Tool::select); grid.selectAll(); });
    c.add ("edit.escape", "Edit", "Leave full screen / select nothing", { key (KP::escapeKey) }, [this]
    {
        if (auto* top = getTopLevelComponent(); top != this && (bool) top->getProperties()["sourceweaverFullScreen"])
            top->postCommandMessage (1);
        else
            grid.clearSelection();
    });
    c.add ("edit.delete", "Edit", "Delete the step under the cursor (or the selected steps)", { key (KP::deleteKey) },
           [this] { if (! grid.deleteAtCursor()) grid.deleteSelection(); });
    c.add ("edit.clear", "Edit", "Delete the selected steps (nothing selected: the whole grid)", { key (KP::backspaceKey) },
           [this] { if (grid.getSelection().any()) grid.deleteSelection(); else grid.clearAll(); });
    c.add ("edit.toggleStep", "Edit", "Add / remove the step under the cursor", { key (KP::returnKey) }, [this] { grid.toggleAtCursor(); });

    //--- The keyboard cursor on the grid
    struct Dir { const char* id; const char* name; int code, dRow, dCol; };
    for (const auto& d : { Dir { "Up", "up", KP::upKey, -1, 0 }, Dir { "Down", "down", KP::downKey, 1, 0 },
                           Dir { "Left", "left", KP::leftKey, 0, -1 }, Dir { "Right", "right", KP::rightKey, 0, 1 } })
    {
        const int dr = d.dRow, dc = d.dCol;
        c.add (juce::String ("cursor.") + d.id, "Grid cursor", juce::String ("Cursor ") + d.name, { key (d.code) },
               [this, dr, dc] { grid.moveCursor (dr, dc, false); });
        c.add (juce::String ("cursor.select") + d.id, "Grid cursor", juce::String ("Select ") + d.name, { key (d.code, shift) },
               [this, dr, dc] { grid.moveCursor (dr, dc, true); });
        c.add (juce::String ("cursor.nudge") + d.id, "Grid cursor", juce::String ("Move the selected steps ") + d.name, { key (d.code, ctrl) },
               [this, dr, dc] { if (grid.getSelection().any() || grid.getTool() == GridView::Tool::move) grid.nudge (dr, dc); },
               "With the Move tool and nothing selected, the whole grid moves.");
    }

    //--- Tools
    c.add ("tool.draw", "Tools", "Draw", { key ('B') }, [this] { selectTool (GridView::Tool::draw); });
    c.add ("tool.line", "Tools", "Line", { key ('L') }, [this] { selectTool (GridView::Tool::line); });
    c.add ("tool.erase", "Tools", "Eraser", { key ('E') }, [this] { selectTool (GridView::Tool::erase); });
    c.add ("tool.select", "Tools", "Select", { key ('S') }, [this] { selectTool (GridView::Tool::select); });
    c.add ("tool.move", "Tools", "Move", { key ('M') }, [this] { selectTool (GridView::Tool::move); });
    c.add ("tool.timing", "Tools", "Timing", { key ('T') }, [this] { selectTool (GridView::Tool::timing); });
    c.add ("tool.chance", "Tools", "Chance", { key ('C') }, [this] { selectTool (GridView::Tool::chance); });
    c.add ("tool.mono", "Tools", "Mono on / off (Draw and Line)", { key ('O') }, [this] { pressButton (monoButton); });

    //--- Weave
    c.add ("weave.pattern", "Weave", "Pattern (generators)", { key ('P', shift) }, [this] { showGenerateMenu(); });
    c.add ("weave.curve", "Weave", "Curve", { key ('C', shift) }, [this] { openCurve(); });
    c.add ("weave.function", "Weave", "Function", { key ('F', shift) }, [this] { showFunctionMenu(); });
    c.add ("weave.mutate", "Weave", "Mutate", { key ('M', shift) }, [this] { openMutate(); });

    //--- Grid
    c.add ("grid.guide", "Grid", "Guide on / off", { key ('G') }, [this] { pressButton (guideButton); });
    c.add ("grid.clear", "Grid", "Clear the grid", { key (KP::backspaceKey, ctrl) }, [this] { if (clearGridButton.onClick) clearGridButton.onClick(); });
    c.add ("grid.width64", "Grid", "Grid 32 / 64 columns", { key ('G', ctrl | shift) }, [this] { toggleGridWidth(); });
    c.add ("grid.zoomIn", "Grid", "Zoom in", { key ('=', ctrl | shift) }, [this] { grid.setZoom (grid.getZoom() * 1.25f); });
    c.add ("grid.zoomOut", "Grid", "Zoom out", { key ('-', ctrl | shift) }, [this] { grid.setZoom (grid.getZoom() / 1.25f); });
    c.add ("grid.zoomReset", "Grid", "Zoom back to square cells", { key ('0', ctrl) }, [this] { grid.setZoom (1.0f); });

    //--- Loop
    c.add ("loop.startEarlier", "Loop", "Loop start one step earlier", { key (KP::leftKey, alt) }, [this] { nudgeLoop (-1, 0); });
    c.add ("loop.startLater", "Loop", "Loop start one step later", { key (KP::rightKey, alt) }, [this] { nudgeLoop (1, 0); });
    c.add ("loop.endEarlier", "Loop", "Loop end one step earlier", { key (KP::leftKey, alt | shift) }, [this] { nudgeLoop (0, -1); });
    c.add ("loop.endLater", "Loop", "Loop end one step later", { key (KP::rightKey, alt | shift) }, [this] { nudgeLoop (0, 1); });
    c.add ("loop.moveLeft", "Loop", "Move the loop one step left", { key (KP::leftKey, alt | ctrl) }, [this] { nudgeLoop (-1, -1); });
    c.add ("loop.moveRight", "Loop", "Move the loop one step right", { key (KP::rightKey, alt | ctrl) }, [this] { nudgeLoop (1, 1); });
    c.add ("loop.whole", "Loop", "Loop the whole pattern (start at step 1)", { key (KP::homeKey, alt) },
           [this] { nudgeLoop (-proc.getEngine().getLoopStart(), 0); });

    //--- Patterns
    for (int i = 0; i < 16; ++i)
    {
        const int code = i < 9 ? '1' + i : (i == 9 ? '0' : '1' + (i - 10));
        c.add ("pattern." + juce::String (i + 1), "Patterns", "Pattern " + juce::String (i + 1),
               { key (code, i < 10 ? 0 : shift) }, [this, i] { proc.selectPattern (i); });
    }
    c.add ("pattern.previous", "Patterns", "Previous pattern", { key (KP::pageUpKey) },
           [this] { proc.selectPattern ((proc.getEngine().getSelectedPattern() + src::kNumPatterns - 1) % src::kNumPatterns); });
    c.add ("pattern.next", "Patterns", "Next pattern", { key (KP::pageDownKey) },
           [this] { proc.selectPattern ((proc.getEngine().getSelectedPattern() + 1) % src::kNumPatterns); });
    c.add ("pattern.save", "Patterns", "Save this pattern to a file...", {}, [this] { fileAction (5); });
    c.add ("pattern.load", "Patterns", "Load a pattern file into this pattern...", {}, [this] { fileAction (6); });

    //--- Source
    c.add ("source.create", "Source", "Create source (menu)", {}, [this] { showSourceMenu(); });
    c.add ("source.save", "Source", "Save Source...", {}, [this] { saveSourceFile(); });
    c.add ("source.load", "Source", "Load Source...", {}, [this] { loadSourceFile(); });
    c.add ("source.clear", "Source", "Clear the Source", {}, [this] { pressButton (clearSourceButton); });
    c.add ("source.prelisten", "Source", "Pre-listen on / off", { key ('P') }, [this] { pressButton (preListenButton); });

    //--- Project and export
    c.add ("project.new", "Project", "New project", { key ('N', ctrl) }, [this] { fileAction (1); });
    c.add ("project.open", "Project", "Open project...", { key ('O', ctrl) }, [this] { fileAction (2); });
    c.add ("project.save", "Project", "Save project", { key ('S', ctrl) }, [this] { fileAction (3); });
    c.add ("project.saveAs", "Project", "Save project as...", { key ('S', ctrl | shift) }, [this] { fileAction (4); });
    c.add ("project.folder", "Project", "Show the Sourceweaver folder", {}, [this] { fileAction (9); });
    c.add ("export.wav", "Project", "Export .wav...", { key ('E', ctrl) }, [this] { exportWavDialog(); });
    c.add ("export.midi", "Project", "Export .mid...", { key ('E', ctrl | shift) }, [this] { exportMidiDialog(); });
    if (standalone)
        c.add ("project.lastState", "Project", "Load last state", {}, [this] { fileAction (10); });

    //--- MIDI
    c.add ("midi.recordNotes", "MIDI", "Record notes into the pattern on / off", { key ('R', ctrl | shift) },
           [this] { proc.setRecordNotes (! proc.getRecordNotes()); midiButton.setToggleState (proc.getRecordNotes(), juce::dontSendNotification); });
    c.add ("midi.learn", "MIDI", "MIDI Learn", { key ('L', ctrl) }, [this] { setLearnMode (true); });
    c.add ("midi.settings", "MIDI", "MIDI settings...", {}, [this] { showMidiSettings(); });

    //--- View
    c.add ("view.myCommands", "View", "Settings: My commands", { key ('K', ctrl) }, [this] { openSettings(); });
    c.add ("view.tooltips", "View", "Tooltips on / off", { key (KP::F1Key) }, [this] { pressButton (tooltipsButton); });
    if (standalone)
        c.add ("view.fullScreen", "View", "Full screen on / off", { key (KP::F11Key) },
               [this] { if (auto* top = getTopLevelComponent(); top != this) top->postCommandMessage (2); });

    // The owner's own keys, kept in the preferences (only the ones changed from the defaults).
    if (const auto saved = proc.getKeyCommandsXml(); saved.isNotEmpty())
        if (const auto xml = juce::parseXML (saved)) commands.fromXml (*xml);
    commands.onChanged = [this] { proc.setKeyCommandsXml (commands.toXml (true)->toString()); };
}

void SourceweaverEditor::openSettings()
{
    if (settings != nullptr) return;
    settings = std::make_unique<SettingsOverlay> (commands, SourceweaverProcessor::getUserFolder ({}));
    settings->onClose = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SourceweaverEditor> (this)]
                                 { if (safe != nullptr) safe->closeSettings(); }); };
    addAndMakeVisible (*settings);
    settings->setBounds (getLocalBounds());
    settings->getSearchBox().grabKeyboardFocus();
}

void SourceweaverEditor::closeSettings()
{
    settings.reset();
    grabKeyboardFocus();
}
