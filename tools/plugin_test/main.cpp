// Headless test of the Sourceweaver plugin classes.
// Usage: SourceweaverPluginTest <folder with long.wav and tree/> <output folder>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Look.h"

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}
int countLoaded (SourceweaverProcessor& p)
{
    int n = 0;
    for (int s = 0; s < src::kNumSlots; ++s) n += p.isSlotEmpty (s) ? 0 : 1;
    return n;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: SourceweaverPluginTest <input folder> <output folder>\n"); return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File in { juce::String (argv[1]) }, out { juce::String (argv[2]) };
    out.createDirectory();

    juce::SharedResourcePointer<look::LookAndFeel> lookForTest;   // as in the app: every panel uses the Sourceweaver look
    juce::LookAndFeel::setDefaultLookAndFeel (&lookForTest.get());
    SourceweaverProcessor proc;
    proc.prepareToPlay (48000.0, 256);
    juce::StringArray errors;

    // 1. Random from folder tree (3 files spread over subfolders).
    const int found = proc.randomFromFolderTree (in.getChildFile ("tree"), errors);
    check (found == 3 && countLoaded (proc) == 3, "random from folder tree: picks files from all subfolders (" + juce::String (found) + ")");
    check (errors.size() == 1, "random: tells you when there are fewer files than rows");

    // 2. Slice one long file into all rows.
    errors.clear();
    const int slices = proc.sliceFileIntoSource (in.getChildFile ("long.wav"), errors, out);
    const auto sliceDir = out.getChildFile ("long slices");
    const int written = sliceDir.getNumberOfChildFiles (juce::File::findFiles, "*.wav");
    check (slices == src::kNumSlots && countLoaded (proc) == src::kNumSlots && errors.isEmpty(),
           "slice: fills all " + juce::String (src::kNumSlots) + " rows (" + juce::String (slices) + ")");
    check (written == src::kNumSlots, "slice: saves " + juce::String (written) + " .wav files");
    const auto* s0 = proc.getEngine().getSample (0);
    const auto* s31 = proc.getEngine().getSample (src::kNumSlots - 1);
    check (s0 != nullptr && s31 != nullptr && s0->numFrames == s31->numFrames && s0->numFrames > 1000,
           "slice: all slices the same length (" + juce::String (s0 ? s0->numFrames : 0) + " frames)");
    check (proc.getSlotName (4) == "long 05", "slice: slots named after the file (" + proc.getSlotName (4) + ")");
    {
        // A ladder: row r has one step, on step r, with default volume / pan / pitch, as long as the slice sounds.
        const auto& pat = proc.getEngine().getPattern();
        const double sliceSec = (double) (s0 ? s0->numFrames : 0) / (s0 ? s0->sampleRate : 48000.0);
        const double stepSec = proc.getEngine().getSamplesPerStep() / proc.getEngine().getSampleRate();
        const float wantLen = juce::jlimit (src::kMinCellLength, src::kMaxCellLength, (float) (std::round (sliceSec / stepSec * 4.0) / 4.0));
        bool ladder = true;
        for (int r = 0; r < src::kNumRows; ++r)
            for (int c = 0; c < src::kDefaultSteps; ++c)
            {
                const auto v = pat.get (r, c);
                if (v.active != (r == c)) ladder = false;
                if (r == c && (std::abs (v.volume - 0.8f) > 1.0e-4f || v.pan != 0.0f || v.pitch != 0.0f || std::abs (v.length - wantLen) > 1.0e-4f))
                    ladder = false;
            }
        check (ladder, "slice: writes a ladder (row 1 on step 1 ... row 32 on step 32), plain steps as long as the slices ("
                           + juce::String (wantLen, 2) + " steps)");
        proc.getHistory().undo();
    }
    {
        // At random places: 32 slices of the same length, from different places in the file.
        errors.clear();
        proc.sliceFileIntoSource (in.getChildFile ("long.wav"), errors, out, true);
        const auto* r0 = proc.getEngine().getSample (0);
        const auto* r1 = proc.getEngine().getSample (1);
        bool differ = r0 != nullptr && r1 != nullptr && r0->numFrames == r1->numFrames;
        if (differ)
        {
            double d = 0.0;
            for (long long i = 0; i < r0->numFrames; ++i) d += std::abs (r0->channel[0][(size_t) i] - r1->channel[0][(size_t) i]);
            differ = d > 1.0e-3;
        }
        check (differ && errors.isEmpty() && proc.getEngine().getPattern().get (7, 7).active,
               "slice at random places: 32 equal slices from different places, and the same ladder");
        proc.getHistory().undo();
    }

    // 3. Add files when full, then clear.
    errors.clear();
    proc.addFiles ({ in.getChildFile ("long.wav") }, errors);
    check (errors.size() == 1, "add files: reports when the Source is full");
    proc.clearSource();
    check (countLoaded (proc) == 0, "clear source: all rows empty");
    errors.clear();
    proc.addFiles (proc.findAudioFiles (in.getChildFile ("tree"), true), errors);
    check (countLoaded (proc) == 3 && errors.isEmpty(), "add files: fills the first empty rows");

    // 4. Undo / redo.
    auto& pat = proc.getEngine().getPattern();
    auto& h = proc.getHistory();
    h.begin(); pat.set (0, 0, { true, 0.8f, 0.0f, 0.0f }); h.commit();
    h.begin(); pat.set (1, 4, { true, 0.5f, 0.5f, 3.0f }); h.commit();
    h.begin(); h.commit();   // a click that changed nothing
    h.begin(); pat.clear(); h.commit();
    check (! pat.get (0, 0).active, "undo: pattern cleared");
    h.undo();
    check (pat.get (0, 0).active && pat.get (1, 4).active, "undo: brings back the cleared steps");
    h.undo();
    check (pat.get (0, 0).active && ! pat.get (1, 4).active, "undo: no empty steps recorded");
    h.redo(); h.redo();
    check (! pat.get (0, 0).active && ! h.canRedo(), "redo: back to the latest state");
    h.undo();

    // 5. Audio through the processor with real loaded files.
    for (int c = 0; c < src::kDefaultSteps; c += 2) pat.set (c % 3, c, { true, 0.8f, 0.0f, 0.0f });
    proc.getEngine().setPlaying (true);
    juce::AudioBuffer<float> buf (2, 256);
    juce::MidiBuffer midi;
    double energy = 0.0;
    bool finite = true;
    for (int b = 0; b < 400; ++b)
    {
        proc.processBlock (buf, midi);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 256; ++i)
            {
                const float v = buf.getSample (ch, i);
                finite = finite && std::isfinite (v);
                energy += v * v;
            }
    }
    check (finite && energy > 1.0, "processor: plays the loaded files (energy " + juce::String (energy, 1) + ")");

    // 6. Sound settings survive a new file (except the trim) and reset when the slot is cleared.
    {
        auto& eng = proc.getEngine();
        src::SlotSettings s;
        s.loop = true; s.pitchMode = src::PitchMode::independent; s.start = 0.2f; s.end = 0.6f; s.gainDb = -3.0f;
        eng.setSlotSettings (5, s);
        proc.loadIntoSlot (5, in.getChildFile ("long.wav"));
        auto after = eng.getSlotSettings (5);
        check (after.loop && after.pitchMode == src::PitchMode::independent && after.start == 0.0f && after.end == 1.0f
               && std::abs (after.gainDb + 3.0f) < 0.01f, "sound settings: a new file keeps the settings, resets the trim");
        proc.clearSlot (5);
        after = eng.getSlotSettings (5);
        check (! after.loop && after.pitchMode == src::PitchMode::tape && after.gainDb == 0.0f,
               "sound settings: clearing a slot resets them");
    }

    // 6a. Several sounds selected: a change sets only that setting, on all of them.
    {
        auto& eng = proc.getEngine();
        for (int s : { 1, 2, 3 })
        {
            src::SlotSettings st;
            st.gainDb = (float) -s;   // each sound has its own gain
            eng.setSlotSettings (s, st);
        }
        SoundPanel panel (proc);
        panel.setSlots (1, { 1, 2, 3 });
        panel.clickIndependent();
        bool allIndependent = true, gainsKept = true;
        for (int s : { 1, 2, 3 })
        {
            allIndependent = allIndependent && eng.getSlotSettings (s).pitchMode == src::PitchMode::independent;
            gainsKept = gainsKept && std::abs (eng.getSlotSettings (s).gainDb + (float) s) < 0.01f;
        }
        check (allIndependent && gainsKept && eng.getSlotSettings (4).pitchMode == src::PitchMode::tape,
               "several sounds: Independent set on all 3, their own gains kept, others untouched");
        panel.setGainForTest (-6.0);
        check (std::abs (eng.getSlotSettings (3).gainDb + 6.0f) < 0.01f && std::abs (eng.getSlotSettings (1).gainDb + 6.0f) < 0.01f,
               "several sounds: moving Gain sets it on all of them");
        // Sub-step hits: Loop switches the rows to Continue, One-shot back to Restart, and the switch works by itself.
        panel.clickLoopForTest (true);
        const bool loopCont = eng.getSlotSettings (1).subHitsContinue && eng.getSlotSettings (3).subHitsContinue && panel.subHitsContinueShown();
        panel.clickSubHitsForTest (false);
        const bool manualRestart = ! eng.getSlotSettings (2).subHitsContinue && eng.getSlotSettings (2).loop;
        panel.clickLoopForTest (false);
        panel.clickSubHitsForTest (true);
        const bool oneShotCont = eng.getSlotSettings (1).subHitsContinue && ! eng.getSlotSettings (1).loop;
        juce::MemoryBlock saved;
        proc.getStateInformation (saved);
        eng.setSlotSettings (1, {});
        proc.setStateInformation (saved.getData(), (int) saved.getSize());
        check (loopCont && manualRestart && oneShotCont && eng.getSlotSettings (1).subHitsContinue && ! eng.getSlotSettings (5).subHitsContinue,
               "Sub-hits switch: Loop sets Continue, Restart / Continue can be set by hand, saved with the project (default Restart)");
        for (int s : { 1, 2, 3 }) eng.setSlotSettings (s, {});
    }

    // 6b. Phase 3 editing tools through the real window classes (each action is one undo step).
    {
        pat.clear();
        h.clearHistory();
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        auto& grid = dynamic_cast<SourceweaverEditor&> (*ed).getGrid();
        const auto activeCount = [&pat]
        {
            int n = 0;
            for (int r = 0; r < src::kNumRows; ++r)
                for (int c = 0; c < src::kDefaultSteps; ++c) n += pat.get (r, c).active ? 1 : 0;
            return n;
        };

        pat.set (2, 0, { true, 0.8f, 0.0f, 0.0f });
        pat.set (3, 1, { true, 0.4f, 0.0f, 5.0f });
        src::Selection sel;
        sel.addArea ({ 2, 0, 2, 4 });   // rows 3-4, steps 1-4
        grid.setSelection (sel);
        grid.copySelection();
        grid.pasteAt (10, 8);
        check (pat.get (10, 8).active && pat.get (11, 9).active && std::abs (pat.get (11, 9).pitch - 5.0f) < 0.01f
               && grid.getSelection().count() == 8, "copy + paste: steps land at the target, the pasted cells are selected");
        h.undo();
        check (! pat.get (10, 8).active && activeCount() == 2, "paste: undo removes it");

        grid.setSelection (sel);
        grid.duplicate();
        check (pat.get (2, 4).active && pat.get (3, 5).active && grid.getSelection().bounds().col == 4,
               "duplicate: copies right next to the selection and selects the copy");
        grid.duplicate();
        check (pat.get (2, 8).active && activeCount() == 6, "duplicate again: keeps going");

        grid.setSelection (sel);
        grid.repeat (7);
        check (pat.get (2, 28).active && pat.get (3, 29).active && activeCount() == 16, "repeat x7: fills the 2 bars");

        grid.clearSelection();
        grid.nudge (0, 1);   // nothing selected = whole grid moves
        check (pat.get (2, 1).active && pat.get (3, 2).active && pat.get (2, 29).active && ! pat.get (2, 0).active,
               "nudge: with nothing selected the whole grid moves one step");
        grid.nudge (0, -1);

        grid.setSelection (sel);
        grid.applyFunction (src::Function::mirror);
        check (pat.get (2, 3).active && pat.get (3, 2).active && ! pat.get (2, 0).active, "function mirror: on the selection");
        h.undo();
        check (pat.get (2, 0).active && ! pat.get (2, 3).active, "function: undo puts it back");

        grid.setSelection (sel);
        grid.applyFunction (src::Function::randomSwitch, 1.0f);
        int inSel = 0;
        for (int r = 2; r < 4; ++r)
            for (int c = 0; c < 4; ++c) inSel += pat.get (r, c).active ? 1 : 0;
        check (inSel == 2 && activeCount() == 16 && pat.get (2, 1).active && pat.get (3, 0).active
               && std::abs (pat.get (3, 0).pitch - 5.0f) < 0.01f,
               "random switch: the two steps trade columns, keeping their rows and values");
        h.undo();

        grid.cutSelection();
        check (! pat.get (2, 0).active && ! pat.get (3, 1).active && pat.get (2, 4).active, "cut: removes only the selection");
        h.undo();

        // Mutate box: live changes from the steps as they were, one undo step for the whole visit.
        {
            src::Selection row2; row2.addArea ({ 2, 0, 1, src::kDefaultSteps });
            MutatePanel::State state;
            {
                MutatePanel mp (proc, row2, state, nullptr);
                mp.getVolumeSlider().setValue (60.0, juce::sendNotificationSync);
                bool changed = false, row3same = std::abs (pat.get (3, 1).volume - 0.4f) < 0.001f;
                for (int c = 0; c < src::kDefaultSteps; ++c)
                    if (pat.get (2, c).active && std::abs (pat.get (2, c).volume - 0.8f) > 0.02f) changed = true;
                check (changed && row3same, "mutate box: changes the selected steps live, others untouched");
                const auto rolled = pat.capture();
                mp.pressReroll();
                check (pat.capture() != rolled, "mutate box: Re-roll rolls new values");
                const auto applied = pat.capture();
                const auto appliedCells = src::readGrid (pat);
                mp.pressMutate();
                check (pat.capture() == applied && mp.getVolumeSlider().getValue() == 0.0,
                       "mutate box: Mutate applies the changes and sets the sliders back to zero");
                mp.getVolumeSlider().setValue (30.0, juce::sendNotificationSync);
                bool fromApplied = true;   // a new mutation starts from the mutated steps
                for (int c = 0; c < src::kDefaultSteps; ++c)
                    if (pat.get (2, c).active && std::abs (pat.get (2, c).volume - appliedCells[(size_t) src::cellIndex (2, c)].volume) > 0.31f) fromApplied = false;
                check (fromApplied && pat.capture() != applied, "mutate box: the next mutation starts from the mutated steps");
            }
            h.undo();
            check (std::abs (pat.get (2, 0).volume - 0.8f) < 0.001f, "mutate box: undo brings the old volumes back");
            {
                // Opening it again starts from zero: nothing changes on its own (another row, another mutation).
                src::Selection row3; row3.addArea ({ 3, 0, 1, src::kDefaultSteps });
                const auto before = pat.capture();
                MutatePanel mp (proc, row3, state, nullptr);
                check (pat.capture() == before && mp.getVolumeSlider().getValue() == 0.0,
                       "mutate box: opens with the sliders at zero (the last mutation is not applied again)");
            }
            h.undo();
        }

        // Curve box: one step per column across the whole grid, drawn as soon as it opens.
        {
            src::CurveSettings cs;
            cs.shape = src::CurveShape::triangle;
            src::CellValue tmpl; tmpl.active = true;
            const auto before = pat.capture();
            {
                CurvePanel cp (proc, src::Area::whole(), cs, tmpl, nullptr);
                bool onePerColumn = true;
                for (int c = 0; c < src::kDefaultSteps; ++c)
                {
                    int n = 0;
                    for (int r = 0; r < src::kNumRows; ++r) n += pat.get (r, c).active ? 1 : 0;
                    onePerColumn = onePerColumn && n == 1;
                }
                check (onePerColumn, "curve box: one step in every column");
                const auto first = pat.capture();
                cp.chooseShape (src::CurveShape::sampleHold);
                const auto sh1 = pat.capture();
                cp.chooseShape (src::CurveShape::sampleHold);   // again = new random heights
                check (first != sh1 && sh1 != pat.capture(), "curve box: shapes redraw it, S&H again re-rolls");
            }
            h.undo();
            check (pat.capture() == before, "curve box: undo takes the whole curve back");
        }
    }

    // 7. Draw the window into a picture (with chance / timing marks and the Sound panel).
    {
        pat.clear();
        for (int c = 0; c < src::kDefaultSteps; ++c)
        {
            src::CellValue v { true, 0.5f + 0.5f * (float) (c % 4 == 0), 0.0f, (float) ((c % 5) - 2) * 4.0f };
            if (c % 4 == 0) pat.set (0, c, v);
            if (c % 8 == 4) pat.set (1, c, v);
            if (c % 2 == 1) { v.probability = (c % 4 == 1) ? 0.5f : 0.2f; pat.set (2, c, v); }
            if (c % 8 == 6) { v.timing = src::findNoteLength ("1/64"); pat.set (3, c, v); }
            if (c % 16 == 2) { v.timing = src::findNoteLength ("1/4"); v.probability = 1.0f; pat.set (4, c, v); }
        }
        src::SlotSettings s;
        s.loop = true; s.start = 0.1f; s.end = 0.7f; s.voiceMode = src::VoiceMode::overlap; s.fadeOutMs = 120.0f;
        proc.getEngine().setSlotSettings (0, s);
    }
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1270, 800);
        src::Selection shown;
        shown.addArea ({ 0, 8, 5, 8 });
        dynamic_cast<SourceweaverEditor&> (*ed).getGrid().setSelection (shown);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::PNGImageFormat png;
        auto pngFile = out.getChildFile ("window.png");
        pngFile.deleteFile();
        juce::FileOutputStream os (pngFile);
        check (os.openedOk() && png.writeImageToStream (img, os), "window: drawn to " + pngFile.getFullPathName());
    }

    // 8. Phase 4: patterns, saving and loading.
    {
        auto& eng = proc.getEngine();
        eng.setPlaying (false);
        const auto dir = out.getChildFile ("phase4");
        dir.deleteRecursively();
        dir.createDirectory();

        // A project folder with its own sound, so it can be moved as a whole.
        const auto projDir = dir.getChildFile ("My song");
        projDir.getChildFile ("sounds").createDirectory();
        const auto kick = projDir.getChildFile ("sounds").getChildFile ("kick.wav");
        in.getChildFile ("long.wav").copyFileTo (kick);

        proc.newProject();
        check (proc.isPatternEmpty (0) && countLoaded (proc) == 0, "new project: empty");
        proc.loadIntoSlot (0, kick);
        src::SlotSettings ss; ss.loop = true; ss.pitchMode = src::PitchMode::independent; ss.start = 0.25f; ss.end = 0.5f; ss.gainDb = -4.5f;
        eng.setSlotSettings (0, ss);

        eng.getPattern (0).set (0, 0, { true, 0.6f, -0.5f, 3.0f, 0.5f, src::findNoteLength ("1/64") });
        proc.selectPattern (3);
        check (eng.getSelectedPattern() == 3 && ! h.canUndo(), "patterns: choosing one starts its own undo history");
        h.begin(); eng.getPattern().set (5, 7, { true, 0.9f, 0.0f, -2.0f }); h.commit();
        eng.setTempo (95.5f);
        eng.setQuantizeIndex (src::findNoteLength ("1/8T"));
        eng.setPatternLength (24);
        check (eng.getPattern (0).get (0, 0).active && ! eng.getPattern (0).get (5, 7).active,
               "patterns: each pattern keeps its own steps");
        h.undo();
        check (! eng.getPattern (3).get (5, 7).active && eng.getPattern (0).get (0, 0).active, "patterns: undo only touches the shown pattern");
        h.redo();

        // Project round trip.
        const auto projFile = projDir.getChildFile ("song.srcproj");
        check (proc.saveToFile (proc.projectToTree (projFile), projFile).isEmpty() && projFile.existsAsFile(), "project: saved");
        proc.newProject();
        const auto err = proc.loadFile (projFile);
        const auto c0 = eng.getPattern (0).get (0, 0);
        const auto s0 = eng.getSlotSettings (0);
        check (err.isEmpty() && c0.active && std::abs (c0.pitch - 3.0f) < 0.01f && std::abs (c0.probability - 0.5f) < 0.01f
                   && c0.timing == src::findNoteLength ("1/64") && eng.getPattern (3).get (5, 7).active,
               "project: steps of every pattern come back (with chance and timing)");
        check (std::abs (eng.getTempo (3) - 95.5f) < 0.01f && eng.getQuantizeIndex (3) == src::findNoteLength ("1/8T")
                   && eng.getPatternLength (3) == 24 && eng.getSelectedPattern() == 3,
               "project: each pattern's tempo, grid and length come back");
        check (! proc.isSlotEmpty (0) && s0.loop && s0.pitchMode == src::PitchMode::independent && std::abs (s0.start - 0.25f) < 0.001f
                   && std::abs (s0.gainDb + 4.5f) < 0.01f && proc.getMissing().empty(),
               "project: sounds and their settings (trim too) come back");

        // Plugin state (what the DAW saves in its project).
        {
            juce::MemoryBlock state;
            proc.getStateInformation (state);
            SourceweaverProcessor other;
            other.prepareToPlay (48000.0, 256);
            other.setStateInformation (state.getData(), (int) state.getSize());
            check (other.getEngine().getPattern (3).get (5, 7).active && ! other.isSlotEmpty (0)
                       && other.getEngine().getPatternLength (3) == 24 && other.getEngine().getSlotSettings (0).loop,
                   "DAW state: everything comes back in a new plugin instance");
        }

        // Moving the whole project folder: the sounds are found next to the project.
        const auto moved = dir.getChildFile ("Moved song");
        projDir.moveFileTo (moved);
        proc.newProject();
        proc.loadFile (moved.getChildFile ("song.srcproj"));
        check (! proc.isSlotEmpty (0) && proc.getMissing().empty() && proc.getSlotFile (0).isAChildOf (moved),
               "project: still finds its sounds after the folder was moved");

        // A sound that really went missing: listed, kept, and found again with "Search a folder".
        const auto hidden = dir.getChildFile ("elsewhere");
        hidden.createDirectory();
        proc.getSlotFile (0).moveFileTo (hidden.getChildFile ("kick.wav"));
        proc.newProject();
        proc.loadFile (moved.getChildFile ("song.srcproj"));
        check (proc.isSlotEmpty (0) && proc.isSlotMissing (0) && proc.getMissing().size() == 1 && eng.getSlotSettings (0).loop,
               "missing sound: reported, its name and settings kept");
        const auto resaved = dir.getChildFile ("resaved.srcproj");
        proc.saveToFile (proc.projectToTree (resaved), resaved);
        check (resaved.loadFileAsString().contains ("kick.wav"), "missing sound: saving again doesn't lose it");
        const int found = proc.relinkMissing (hidden);
        check (found == 1 && ! proc.isSlotEmpty (0) && ! proc.isSlotMissing (0) && std::abs (eng.getSlotSettings (0).start - 0.25f) < 0.001f,
               "missing sound: found by searching a folder, settings kept");

        // Pattern file into another pattern (one undo step).
        const auto patFile = dir.getChildFile ("p4.srcpat");
        {
            juce::ValueTree t ("SourceweaverPattern");
            t.appendChild (proc.patternToTree (3, patFile), nullptr);
            proc.saveToFile (t, patFile);
        }
        proc.selectPattern (9);
        proc.loadFile (patFile);
        check (eng.getPattern (9).get (5, 7).active && eng.getPatternLength (9) == 24, "pattern file: loads into the shown pattern");
        h.undo();
        check (! eng.getPattern (9).get (5, 7).active, "pattern file: undo takes it back");

        // Source file.
        const auto srcFile = dir.getChildFile ("kit.src");
        {
            juce::ValueTree t ("SourceweaverSource");
            t.appendChild (proc.sourceToTree (srcFile), nullptr);
            proc.saveToFile (t, srcFile);
        }
        proc.clearSource();
        proc.loadFile (srcFile);
        check (! proc.isSlotEmpty (0) && eng.getSlotSettings (0).loop && countLoaded (proc) == 1 && eng.getPattern (3).get (5, 7).active,
               "Source file: brings the sounds back, patterns untouched");

        // Slice longer samples to grid: a long file fills several rows with 1-beat pieces.
        proc.clearSource();
        proc.selectPattern (0);
        eng.setTempo (120.0f);
        proc.setSliceToGrid (SourceweaverProcessor::SliceToGrid::beat);
        juce::StringArray errs;
        const int n = proc.addFiles ({ in.getChildFile ("long.wav") }, errs);
        std::unique_ptr<juce::AudioFormatReader> rd (juce::WavAudioFormat().createReaderFor (in.getChildFile ("long.wav").createInputStream().release(), true));
        const auto beatFrames = (juce::int64) std::llround (0.5 * rd->sampleRate);
        const auto expected = (int) juce::jmin<juce::int64> (src::kNumSlots, rd->lengthInSamples / beatFrames
                                                             + ((rd->lengthInSamples % beatFrames) >= beatFrames / 2 ? 1 : 0));
        const auto* first = eng.getSample (0);
        check (n == expected && countLoaded (proc) == expected && first != nullptr && first->numFrames == beatFrames,
               "slice to grid: a " + juce::String (rd->lengthInSamples / rd->sampleRate, 1) + " s file becomes "
                   + juce::String (n) + " one-beat slices");
        proc.setSliceToGrid (SourceweaverProcessor::SliceToGrid::off);
        proc.clearSource();
        proc.addFiles ({ in.getChildFile ("long.wav") }, errs);
        check (countLoaded (proc) == 1, "slice to grid off: the file loads whole");
        proc.newProject();
    }

    // 9. Phase 5: generators.
    {
        auto& eng = proc.getEngine();
        auto& pat = eng.getPattern();
        auto& h = proc.getHistory();
        const auto dir = out.getChildFile ("phase5");
        dir.deleteRecursively();
        dir.createDirectory();
        proc.newProject();
        int slot = 0;
        for (auto name : { "Kick 01", "Snare", "HH closed", "pad", "Tom Lo" })
        {
            const auto f = dir.getChildFile (juce::String (name) + ".wav");
            in.getChildFile ("long.wav").copyFileTo (f);
            proc.loadIntoSlot (slot++, f);
        }
        check (proc.getDrumRole (0) == src::DrumRole::kick && proc.getDrumRole (1) == src::DrumRole::snare
                   && proc.getDrumRole (2) == src::DrumRole::closedHat && proc.getDrumRole (3) == src::DrumRole::none
                   && proc.getDrumRole (4) == src::DrumRole::lowTom && proc.getDrumRole (9) == src::DrumRole::none,
               "drum roles: guessed from the file names");
        proc.setDrumRoleOverride (4, -1);   // the tom is "not a drum" now
        check (proc.getDrumRole (4) == src::DrumRole::none && proc.isDrumRoleSetByHand (4), "drum roles: can be set by hand");

        // Saved with the project.
        const auto projFile = dir.getChildFile ("gen.srcproj");
        proc.saveToFile (proc.projectToTree (projFile), projFile);
        proc.setDrumRoleOverride (4, SourceweaverProcessor::kAutoRole);
        proc.loadFile (projFile);
        check (proc.getDrumRole (4) == src::DrumRole::none && proc.isDrumRoleSetByHand (4) && proc.getDrumRole (0) == src::DrumRole::kick,
               "drum roles: saved and loaded with the project");

        // Drum pattern box: writes only the drum rows, live, one undo step.
        pat.clear();
        pat.set (3, 5, src::CellValue { true, 0.4f });   // the pad's step stays
        h.commit();
        const auto before = pat.capture();
        GeneratorPanel::Targets t;
        for (int r = 0; r < 5; ++r) t.soundRows.push_back (r);
        t.selectedRows = { 0 };
        t.length = 32;
        src::GenSettings gs;
        src::CellValue tmpl; tmpl.active = true;
        {
            GeneratorPanel gp (proc, src::GenKind::drum, gs, t, tmpl, nullptr);
            auto rowCount = [&] (int r) { int n = 0; for (int c = 0; c < 32; ++c) n += pat.get (r, c).active ? 1 : 0; return n; };
            check (rowCount (0) > 0 && rowCount (1) > 0 && pat.get (3, 5).active && rowCount (3) == 1 && rowCount (4) == 0,
                   "drum box: a beat on the kick/snare/hat rows, other rows untouched");
            check (gp.getNote().contains ("Kick 1") && gp.getNote().contains ("Snare 2"), "drum box: says which rows it used (" + gp.getNote() + ")");
            const auto first = pat.capture();
            gp.roll();
            check (pat.capture() != first, "drum box: Roll makes a new beat");
            {
                juce::PNGImageFormat png;
                auto f = out.getChildFile ("generate_drum.png");
                f.deleteFile();
                juce::FileOutputStream os (f);
                png.writeImageToStream (gp.createComponentSnapshot (gp.getLocalBounds()), os);
            }
            for (int i = 0; i < gp.getNumSliders(); ++i) gp.getSlider (i).setValue (gp.getSlider (i).getMaximum());
            check (pat.capture() != first, "drum box: the sliders change it live");
        }
        h.undo();
        check (pat.capture() == before, "drum box: one undo takes the whole visit back");

        // Euclidean box on the selected row.
        {
            gs.eSteps = 16; gs.eHits = 3; gs.eRotate = 0;
            GeneratorPanel gp (proc, src::GenKind::euclidean, gs, t, tmpl, nullptr);
            check (pat.get (0, 0).active && pat.get (0, 6).active && pat.get (0, 11).active && ! pat.get (0, 1).active
                       && pat.get (3, 5).active, "euclidean box: 3 in 16 on the selected row");
        }
        h.undo();

        // Every generator opens and writes something without trouble.
        bool allWrite = true;
        juce::String which;
        for (int k = 0; k <= (int) src::GenKind::scales; ++k)
        {
            pat.clear();
            for (int c = 0; c < 32; c += 4) pat.set (1, c, src::CellValue { true, 0.7f });   // something for Markov to learn
            h.commit();
            const auto start = pat.capture();
            src::GenSettings fresh;
            GeneratorPanel::Targets all = t;
            all.selectedRows = { 0, 1, 2, 3 };
            {
                GeneratorPanel gp (proc, (src::GenKind) k, fresh, all, tmpl, nullptr);
                gp.roll();
                if (k == (int) src::GenKind::automaton)
                {
                    juce::PNGImageFormat png;
                    auto f = out.getChildFile ("generate_automaton.png");
                    f.deleteFile();
                    juce::FileOutputStream os (f);
                    png.writeImageToStream (gp.createComponentSnapshot (gp.getLocalBounds()), os);
                }
                if (pat.capture() == start) { allWrite = false; which << GeneratorPanel::titleFor ((src::GenKind) k) << " "; }
            }
            h.undo();
            allWrite = allWrite && pat.capture() == start;
        }
        check (allWrite, "generators: all 9 write steps and undo cleanly " + which);
        proc.newProject();
    }

    // 10. Phase 6: MIDI in, MIDI Learn, export, recording.
    {
        auto& eng = proc.getEngine();
        auto& pat = eng.getPattern();
        auto& h = proc.getHistory();
        const auto savedMidi = proc.getMidiSettings();   // restored at the end (they're the user's preferences)
        const auto dir = out.getChildFile ("phase6");
        dir.deleteRecursively();
        dir.createDirectory();
        proc.newProject();
        proc.loadIntoSlot (0, in.getChildFile ("long.wav"));
        proc.loadIntoSlot (2, in.getChildFile ("long.wav"));
        eng.setPlaying (false);

        auto block = [&] (juce::MidiBuffer& m, int n = 256)
        {
            juce::AudioBuffer<float> b (2, n);
            proc.processBlock (b, m);
            return b;
        };
        auto silent = [] (const juce::AudioBuffer<float>& b, int from, int to)
        {
            for (int i = from; i < to; ++i) if (b.getSample (0, i) != 0.0f || b.getSample (1, i) != 0.0f) return false;
            return true;
        };
        {
            // Let anything still ringing from before die away.
            juce::MidiBuffer none;
            for (int i = 0; i < 400; ++i) block (none);
        }

        // Notes by note number: lowest note (C1 = 36) plays row 1, exactly where it was played.
        auto ms = savedMidi;
        ms.rowMode = 0; ms.lowestNote = 36; ms.velocityToVolume = true; ms.ccVolume = 16;
        proc.setMidiSettings (ms);
        {
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 100);
            const auto b = block (m);
            check (silent (b, 0, 100) && ! silent (b, 100, 256), "MIDI notes: a note plays its row at the exact sample");
        }
        check (proc.midiRow (1, 36) == 0 && proc.midiRow (1, 67) == 31 && proc.midiRow (1, 35) == -1 && proc.midiRow (1, 68) == -1,
               "MIDI notes: C1 = row 1 ... G3 = row 32, others ignored");

        // Recording notes while playing: they land in the pattern, and one Undo takes the take back.
        pat.clear();
        h.clearHistory();
        proc.setRecordNotes (true);
        eng.setPlaying (true);
        juce::MidiBuffer none;
        block (none);
        {
            juce::MidiBuffer m;
            m.addEvent (juce::MidiMessage::noteOn (1, 38, (juce::uint8) 64), 10);
            block (m);
        }
        proc.runMessageTasksForTest();
        bool recorded = false;
        for (int c = 0; c < 2; ++c) recorded = recorded || (pat.get (2, c).active && std::abs (pat.get (2, c).volume - 64.0f / 127.0f) < 0.01f);
        proc.setRecordNotes (false);
        proc.runMessageTasksForTest();
        check (recorded && h.canUndo(), "MIDI record: a played note becomes a step (velocity = volume)");
        h.undo();
        check (! pat.get (2, 0).active && ! pat.get (2, 1).active, "MIDI record: Undo takes the recorded notes back");
        eng.setPlaying (false);

        // Channel mode: channel 3 = row 3, the note = the pitch; bank 2 = rows 17-32.
        ms.rowMode = 1;
        proc.setMidiSettings (ms);
        const auto cell = proc.midiCell (62, 127);
        proc.setMidiBank (1);
        const int bankRow = proc.midiRow (3, 50);
        proc.setMidiBank (0);
        check (proc.midiRow (3, 50) == 2 && bankRow == 18 && std::abs (cell.pitch - 2.0f) < 0.01f && std::abs (cell.volume - 1.0f) < 0.01f,
               "MIDI channels: channel 3 = row 3 (bank 2: row 19), D3 = +2 semitones");

        // Step knobs (channel mode, nothing selected): CC 16 sets the volume of the steps in the channel's row.
        pat.clear();
        pat.set (2, 4, { true, 0.8f });
        h.clearHistory();
        proc.handleControlChange (3, 16, 32);
        check (std::abs (pat.get (2, 4).volume - 32.0f / 127.0f) < 0.01f, "MIDI knobs: CC 16 changes the volume of the row's steps");
        juce::Thread::sleep (900);
        proc.runMessageTasksForTest();
        check (h.canUndo(), "MIDI knobs: knob moves are one Undo step");

        // MIDI Learn: the next knob moved is linked; saved with the project.
        proc.learn (SourceweaverProcessor::LearnTarget::volume);
        proc.handleControlChange (1, 21, 10);
        proc.handleControlChange (1, 21, 127);
        const bool learned = std::abs (eng.getMasterVolume() - 1.0f) < 0.001f && proc.mappingText (SourceweaverProcessor::LearnTarget::volume) == "CC 21 ch 1";
        proc.learn (SourceweaverProcessor::LearnTarget::pattern);
        proc.handleControlChange (2, 22, 0);
        proc.handleControlChange (2, 22, 127);
        check (learned && eng.getSelectedPattern() == 15, "MIDI Learn: links a knob to Volume and another to Pattern");
        proc.selectPattern (0);
        const auto projFile = dir.getChildFile ("learn.srcproj");
        proc.saveToFile (proc.projectToTree (projFile), projFile);
        proc.forgetMapping (SourceweaverProcessor::LearnTarget::volume);
        proc.loadFile (projFile);
        check (proc.mappingText (SourceweaverProcessor::LearnTarget::volume) == "CC 21 ch 1", "MIDI Learn: links are saved with the project");
        proc.forgetMapping (SourceweaverProcessor::LearnTarget::volume);
        proc.forgetMapping (SourceweaverProcessor::LearnTarget::pattern);

        // Export WAV: one pattern, exact length, offline.
        proc.selectPattern (0);
        pat.clear();
        pat.set (0, 0, { true, 0.8f });
        eng.setTempo (120.0f);
        eng.setQuantizeIndex (src::getDefaultQuantizeIndex());
        eng.setPatternLength (16);   // 16 x 1/16 at 120 BPM = 2 seconds
        SourceweaverProcessor::ExportOptions opt;
        opt.sampleRate = 44100.0; opt.bits = 16;
        const auto wavFile = dir.getChildFile ("loop.wav");
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const auto err = proc.exportWav (0, opt, wavFile);
        const auto ms1 = juce::Time::getMillisecondCounterHiRes() - t0;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (wavFile));
            juce::AudioBuffer<float> b (2, 1000);
            if (r != nullptr) r->read (&b, 0, 1000, 0, true, true);
            check (err.isEmpty() && r != nullptr && r->lengthInSamples == 88200 && r->sampleRate == 44100.0 && r->bitsPerSample == 16
                       && b.getMagnitude (0, 1000) > 0.01f,
                   "export WAV: 2 s pattern = exactly 88200 frames at 44.1 kHz, 16-bit (" + juce::String (ms1, 0) + " ms)");
        }
        opt.ringOut = true; opt.bits = 32; opt.sampleRate = 48000.0;
        const auto tailFile = dir.getChildFile ("tail.wav");
        proc.exportWav (0, opt, tailFile);
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (tailFile));
            check (r != nullptr && r->lengthInSamples > 96000 && r->usesFloatingPointData && r->sampleRate == 48000.0,
                   "export WAV ring out: longer than the pattern (the sound rings on), 32-bit float");
        }

        // Export MIDI: format 1, a conductor track + 32 named tracks.
        pat.set (2, 4, { true, 0.5f });
        const auto midFile = dir.getChildFile ("pattern.mid");
        const auto merr = proc.exportMidi (0, midFile);
        juce::MidiFile mf;
        juce::FileInputStream mis (midFile);
        const bool readOk = mis.openedOk() && mf.readFrom (mis);
        bool noteOk = false;
        juce::String trackName;
        if (readOk && mf.getNumTracks() == 33)
        {
            for (const auto* e : *mf.getTrack (3))
            {
                if (e->message.isTrackNameEvent()) trackName = e->message.getTextFromTextMetaEvent();
                if (e->message.isNoteOn()) noteOk = (int) std::lround (e->message.getTimeStamp()) == 4 * 240;
            }
        }
        check (merr.isEmpty() && readOk && mf.getNumTracks() == 33 && noteOk && trackName == "long",
               "export MIDI: 33 tracks, row 3 named after its sound, the step on beat 2");

        // Drag file.
        juce::String derr;
        const auto drag = proc.makeDragFile (0, false, derr);
        check (derr.isEmpty() && drag.existsAsFile() && drag.isAChildOf (SourceweaverProcessor::getUserFolder ("Output")),
               "drag & drop: makes a fresh file in Documents\\Sourceweaver\\Output");
        drag.deleteFile();

        // Recording the output.
        const auto recFile = dir.getChildFile ("rec.wav");
        check (proc.startRecording (recFile).isEmpty() && proc.isRecording(), "record: starts");
        eng.setPlaying (true);
        for (int i = 0; i < 100; ++i) block (none);
        proc.stopRecording();
        eng.setPlaying (false);
        {
            std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (recFile));
            check (! proc.isRecording() && r != nullptr && r->lengthInSamples == 25600, "record: writes what was played (25600 frames)");
        }

        // MIDI Learn mode on screen.
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
            ed->setSize (1270, 800);
            auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
            proc.learn (SourceweaverProcessor::LearnTarget::tempo);
            se.startLearnForTest();
            proc.handleControlChange (1, 30, 64);
            se.startLearnForTest();
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto f = out.getChildFile ("learn.png");
            f.deleteFile();
            juce::FileOutputStream os (f);
            png.writeImageToStream (img, os);
            check (se.isLearning() && proc.mappingText (SourceweaverProcessor::LearnTarget::tempo).isNotEmpty(), "MIDI Learn mode: drawn to learn.png");
        }
        proc.forgetMapping (SourceweaverProcessor::LearnTarget::tempo);
        proc.setMidiSettings (savedMidi);
        proc.newProject();
    }

    // 11. MIDI sequencer: rows without samples send MIDI notes.
    {
        auto& eng = proc.getEngine();
        auto& pat = eng.getPattern();
        proc.newProject();
        eng.setPlaying (false);
        auto run = [&] (juce::MidiBuffer& m, int n = 512)
        {
            juce::AudioBuffer<float> b (2, n);
            proc.processBlock (b, m);
            return b;
        };
        {
            juce::MidiBuffer m;
            for (int i = 0; i < 4; ++i) { m.clear(); run (m); }
        }
        check (proc.isMidiOnly() && proc.rowSendsMidi (0) && proc.getRowMidi (4).note == 40,
               "MIDI sequencer: an empty project is a MIDI sequencer (row 5 = E1)");

        pat.clear();
        pat.set (0, 0, { true, 1.0f });
        pat.set (1, 0, { true, 0.5f, 0.0f, 7.0f });
        eng.setPlaying (true);
        juce::MidiBuffer m;
        run (m);
        int ons = 0, n36 = -1, n44 = -1, vel = 0;
        for (const auto meta : m)
        {
            const auto msg = meta.getMessage();
            if (! msg.isNoteOn()) continue;
            ++ons;
            if (msg.getNoteNumber() == 36) { n36 = meta.samplePosition; vel = msg.getVelocity(); }
            if (msg.getNoteNumber() == 44) n44 = meta.samplePosition;
        }
        check (ons == 2 && n36 == 0 && n44 == 0 && vel == 127,
               "MIDI sequencer: steps come out of the plugin as notes (row 2 + 7 semitones = G#1)");
        const auto audio = run (m);
        check (audio.getMagnitude (0, 512) == 0.0f, "MIDI sequencer: no audio from MIDI rows");
        eng.setPlaying (false);
        m.clear();
        run (m);
        int offs = 0;
        for (const auto meta : m) offs += meta.getMessage().isNoteOff() ? 1 : 0;
        // Notes may already have ended; after Stop nothing is left hanging.
        check (eng.getNumHeldMidiNotes() == 0, "MIDI sequencer: Stop leaves no hanging notes");

        // A row with a sample still plays audio; set to Both it does both.
        proc.loadIntoSlot (0, in.getChildFile ("long.wav"));
        check (! proc.rowSendsMidi (0) && ! proc.isMidiOnly(), "MIDI sequencer: loading a sample turns the row back to audio");
        auto rm = proc.getRowMidi (0);
        rm.output = src::RowOutput::both;
        proc.setRowMidi (0, rm);
        check (proc.rowSendsMidi (0) && eng.rowPlaysSample (0), "MIDI sequencer: Sample + MIDI note");

        // Note layouts and GM drum roles.
        std::vector<int> rows;
        for (int r = 8; r < 16; ++r) rows.push_back (r);
        proc.applyNoteLayout (rows, SourceweaverProcessor::NoteLayout::minor, 48, 2, false);
        check (proc.getRowMidi (8).note == 48 && proc.getRowMidi (9).note == 50 && proc.getRowMidi (10).note == 51
                   && proc.getRowMidi (15).note == 60 && proc.getRowMidi (12).channel == 2,
               "MIDI sequencer: minor scale layout from C2 on channel 2");
        proc.applyNoteLayout (rows, SourceweaverProcessor::NoteLayout::chromatic, 48, 2, true);
        check (proc.getRowMidi (8).note == 55 && proc.getRowMidi (15).note == 48, "MIDI sequencer: high notes on top");
        proc.clearSlot (0);   // MIDI-only again (row 1 stays set to Sample + MIDI)
        check (proc.getDrumRole (2) == src::DrumRole::snare && proc.getDrumRole (6) == src::DrumRole::closedHat
                   && proc.getDrumRole (7) == src::DrumRole::lowTom,
               "MIDI sequencer: drum roles from the General MIDI note (38 snare, 42 closed hat, 43 low tom)");

        // Saved with the project; the .mid export uses the rows' notes.
        const auto f = out.getChildFile ("midiseq.srcproj");
        proc.saveToFile (proc.projectToTree (f), f);
        proc.newProject();
        const bool resetOk = proc.getRowMidi (8).note == 44 && proc.getRowMidi (0).output == src::RowOutput::automatic;
        proc.loadFile (f);
        check (resetOk && proc.getRowMidi (8).note == 55 && proc.getRowMidi (12).channel == 2
                   && proc.getRowMidi (0).output == src::RowOutput::both,
               "MIDI sequencer: row notes, channels and outputs are saved with the project");

        pat.clear();
        pat.set (8, 0, { true, 0.8f, 0.0f, 2.0f });
        const auto mid = out.getChildFile ("midiseq.mid");
        proc.exportMidi (eng.getSelectedPattern(), mid);
        juce::MidiFile mf;
        juce::FileInputStream mis (mid);
        int note = -1, chan = -1;
        if (mis.openedOk() && mf.readFrom (mis) && mf.getNumTracks() == 33)
            for (const auto* e : *mf.getTrack (9))
                if (e->message.isNoteOn()) { note = e->message.getNoteNumber(); chan = e->message.getChannel(); }
        check (note == 57 && chan == 2, "MIDI sequencer: Export .mid uses each row's note and channel");

        // The Sound panel's MIDI controls.
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
            ed->setSize (1270, 800);
            SoundPanel sp (proc);
            sp.setSize (280, 760);
            sp.setSlot (20);
            sp.setRowOutputForTest (2);
            sp.setNoteForTest (61);
            check (proc.getRowMidi (20).output == src::RowOutput::midi && proc.getRowMidi (20).note == 61,
                   "MIDI sequencer: Sound panel sets Output and Note");
            proc.newProject();
            // Drawing speed: the whole window with a full grid.
            for (int r = 0; r < src::kNumRows; ++r)
                for (int c = 0; c < src::kDefaultSteps; ++c)
                    if ((r + c) % 2 == 0) eng.getPattern().set (r, c, { true, 0.7f, 0.2f, (float) (r - 16), 0.5f, c % 5 == 0 ? 3 : -1 });
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            auto paintOnce = [] (juce::Component& c)
            {
                juce::Image im (juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
                juce::Graphics gg (im);
                c.paintEntireComponent (gg, true);
            };
            for (int i = 0; i < 20; ++i) paintOnce (*ed);
            const double msPerFrame = (juce::Time::getMillisecondCounterHiRes() - t0) / 20.0;
            if (std::getenv ("SW_PROFILE") != nullptr)
                for (auto* child : ed->getChildren())
                {
                    if (! child->isVisible() || child->getWidth() < 200) continue;
                    const auto t1 = juce::Time::getMillisecondCounterHiRes();
                    for (int i = 0; i < 10; ++i) paintOnce (*child);
                    std::printf ("    %-28s %6.1f ms  (%d x %d)\n", typeid (*child).name(), (juce::Time::getMillisecondCounterHiRes() - t1) / 10.0,
                                 child->getWidth(), child->getHeight());
                }
            check (msPerFrame < 33.0, "drawing: the whole window with 512 steps takes " + juce::String (msPerFrame, 1) + " ms");
            eng.getPattern().clear();
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("midi_window.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }
        proc.newProject();
    }

    // 12. Keyboard: arrows move a cursor over rows and columns, Enter adds / removes a step.
    {
        proc.newProject();
        auto& pat = proc.getEngine().getPattern();
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1270, 800);
        auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
        auto& grid = se.getGrid();
        using KP = juce::KeyPress;
        se.keyPressed (KP (KP::downKey));    // first press: shows the cursor at row 1, step 1
        se.keyPressed (KP (KP::downKey));
        se.keyPressed (KP (KP::downKey));
        se.keyPressed (KP (KP::rightKey));
        check (grid.isCursorShown() && grid.getCursorRow() == 2 && grid.getCursorCol() == 1 && se.getRowList().getSelectedRow() == 2,
               "keys: Up / Down move through the rows (the row list follows), Left / Right through the steps");
        se.keyPressed (KP (KP::returnKey));
        const bool added = pat.get (2, 1).active;
        se.keyPressed (KP (KP::returnKey));
        check (added && ! pat.get (2, 1).active, "keys: Enter adds a step at the cursor, and removes it again");
        se.keyPressed (KP (KP::rightKey, juce::ModifierKeys::shiftModifier, 0));
        se.keyPressed (KP (KP::downKey, juce::ModifierKeys::shiftModifier, 0));
        const auto b = grid.getSelection().bounds();
        check (b.row == 2 && b.col == 1 && b.rows == 2 && b.cols == 2, "keys: Shift + arrows select cells");
        pat.set (3, 2, { true, 0.8f });
        se.keyPressed (KP (KP::rightKey, juce::ModifierKeys::commandModifier, 0));
        check (pat.get (3, 3).active && ! pat.get (3, 2).active, "keys: Ctrl + arrows move the selected steps");
        se.keyPressed (KP (KP::escapeKey));
        for (int i = 0; i < 40; ++i) se.keyPressed (KP (KP::upKey));
        check (grid.getCursorRow() == 0, "keys: the cursor stops at the top row");

        // Pre-listen and the row-name width are window preferences.
        const bool wasPre = proc.getPreListen();
        const int wasWidth = proc.getRowListWidth();
        proc.setRowListWidth (400);
        se.resized();
        const int wide = se.getRowList().getWidth();
        proc.setRowListWidth (wasWidth);
        se.resized();
        check (wide == 400 && se.getRowList().getWidth() >= 240, "row names: the list can be made wider");
        proc.setPreListen (wasPre);
        proc.newProject();
    }

    // 13. v0.0 "the Trickster": Delete / Backspace, the 64-column grid, step lengths, recording into rows.
    {
        proc.newProject();
        auto& eng = proc.getEngine();
        auto& pat = eng.getPattern();
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1270, 800);
        auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
        auto& grid = se.getGrid();
        using KP = juce::KeyPress;
        pat.set (0, 0, { true, 0.8f });
        pat.set (4, 9, { true, 0.8f });
        se.keyPressed (KP (KP::downKey));   // shows the cursor on row 1, step 1
        se.keyPressed (KP (KP::deleteKey));
        check (! pat.get (0, 0).active && pat.get (4, 9).active, "keys: Delete removes only the step at the cursor");
        se.keyPressed (KP (KP::backspaceKey));
        check (! pat.get (4, 9).active, "keys: Backspace with nothing selected clears the grid");
        proc.getHistory().undo();
        check (pat.get (4, 9).active, "keys: ...and Undo brings it back");

        check (proc.getGridColumns() == 32 && grid.getColumns() == 32, "grid: 32 columns to begin with");
        se.setSize (1900, 1050);
        auto snap = [&] (const char* name)
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile (name);
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        };
        snap ("window_wide.png");
        // The 64-step grid: asked for (the plus / Steps past 32), it fills its room and scrolls sideways when needed.
        proc.setGridColumns (64);
        se.resized();
        check (proc.getGridColumns() == 64 && grid.getColumns() == 64, "grid: 64 columns when widened");
        const auto f = out.getChildFile ("wide.srcproj");
        {
            eng.setPatternLength (48);
            proc.saveToFile (proc.projectToTree (f), f);
            proc.newProject();
            const bool back = proc.getGridColumns() == 32;
            proc.loadFile (f);
            check (back && proc.getGridColumns() == 64 && eng.getPatternLength() == 48, "grid: a 64-step project opens at 64 (a new one at 32)");
            proc.setGridColumns (32);
            se.resized();
            check (eng.getPatternLength() == 32, "grid: back to 32 ends longer patterns at 32");
            {
                // The grid follows Steps one column at a time past 32 (and shrinks back); steps past the end are kept.
                auto& box = se.getLengthBoxForTest();
                auto colsAt = [&] (int steps) { box.setValue (steps); se.resized(); return proc.getGridColumns() == juce::jmax (32, steps) && grid.getColumns() == juce::jmax (32, steps); };
                const bool grow = colsAt (33) && colsAt (40) && colsAt (63) && colsAt (64);
                eng.getPattern().set (0, 38, { true, 0.7f });
                const int wAt40 = (colsAt (40), grid.getWidth());
                const bool shrink = colsAt (39) && grid.getWidth() <= wAt40 && colsAt (32) && colsAt (12);
                const bool kept = eng.getPattern().get (0, 38).active;
                // Whole steps only (Shift too).
                box.setValue (32);
                const auto now2 = juce::Time::getCurrentTime();
                juce::MouseEvent ev (juce::Desktop::getInstance().getMainMouseSource(), {}, juce::ModifierKeys (juce::ModifierKeys::shiftModifier),
                                     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &box, &box, now2, {}, now2, 0, false);
                box.mouseWheelMove (ev, { 0.0f, 0.5f, false, false, false });
                const bool whole = eng.getPatternLength() == 33 && eng.getPatternQuarters() == 33 * 4 && proc.getGridColumns() == 33;
                check (grow && shrink && kept && whole,
                       "grid: Steps past 32 grows the grid one column per step (33, 40, 63, 64) and shrinks it back step by step; "
                       "steps past the end kept; whole steps only");
                eng.getPattern().set (0, 38, {});
                colsAt (64);
            }
            // Zoom (Ctrl + wheel) and sideways scrolling; the loop bar follows the scroll.
            const float w0 = grid.getCellWidth();
            const auto mid = grid.getLocalBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            juce::MouseEvent we (juce::Desktop::getInstance().getMainMouseSource(), mid, juce::ModifierKeys (juce::ModifierKeys::ctrlModifier),
                                 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &grid, &grid, now, mid, now, 0, false);
            juce::MouseWheelDetails wheel { 0.0f, 0.5f, false, false, false };
            for (int k = 0; k < 6; ++k) grid.mouseWheelMove (we, wheel);
            const bool zoomed = grid.getCellWidth() > w0 * 1.5f && grid.isScrollable();
            grid.setScrollX (200.0f);
            auto& lb = se.getLoopBar();
            const float endX = grid.getColumn0X() + grid.getCellWidth() * (float) eng.getPatternLength()
                               + (float) (grid.getX() - lb.getX());
            check (zoomed && std::abs (grid.getColumn0X() + 200.0f) < 0.5f
                       && lb.handleAt ({ endX, 5.0f }, false) == LoopBar::end,
                   "grid: Ctrl + wheel zooms in, the grid scrolls sideways and the loop bar follows it ("
                       + juce::String (w0) + " -> " + juce::String (grid.getCellWidth()) + " px)");
            snap ("window_64_zoomed.png");
            grid.setZoom (1.0f);
            grid.setScrollX (0.0f);
            proc.setGridColumns (32);
            se.resized();
        }        // Step lengths: saved, and randomised by Mutate.
        proc.newProject();
        src::CellValue lv { true, 0.8f };
        lv.length = 2.75f;
        pat.set (1, 2, lv);
        proc.saveToFile (proc.projectToTree (f), f);
        proc.newProject();
        proc.loadFile (f);
        check (std::abs (eng.getPattern().get (1, 2).length - 2.75f) < 1.0e-4f, "lengths: a step's length is saved with the project");
        for (int c = 0; c < 32; ++c) pat.set (6, c, { true, 0.8f });
        {
            MutatePanel::State ms;
            MutatePanel mp (proc, src::Selection(), ms, nullptr);
            mp.getLengthSlider().setValue (100.0, juce::sendNotificationSync);
            int changed = 0;
            for (int c = 0; c < 32; ++c) changed += std::abs (pat.get (6, c).length - 1.0f) > 1.0e-4f ? 1 : 0;
            mp.getLengthSlider().setValue (25.0, juce::sendNotificationSync);
            int some = 0;
            for (int c = 0; c < 32; ++c) some += std::abs (pat.get (6, c).length - 1.0f) > 1.0e-4f ? 1 : 0;
            check (changed == 32 && some > 2 && some < 20, "lengths: Mutate gives all steps (100%) or some (25%: "
                                                               + juce::String (some) + ") a random length (100%: " + juce::String (changed) + ")");
        }

        // Recording into a row: arm, play, one pass of the input becomes a sliced row.
        proc.newProject();
        proc.prepareToPlay (48000.0, 512);
        eng.setTempo (120.0f);
        eng.setPatternLength (8);
        proc.setRowArmed (5, true);
        check (proc.isRowArmed (5) && proc.getTakeState() == SourceweaverProcessor::TakeState::waiting, "takes: an armed row waits for Play");
        eng.setPlaying (true);
        juce::AudioBuffer<float> io (2, 512);
        juce::MidiBuffer noMidi;
        double phase = 0.0;
        for (int b = 0; b < 200 && proc.getTakeState() != SourceweaverProcessor::TakeState::done; ++b)
        {
            for (int i = 0; i < 512; ++i)
            {
                const float s = 0.5f * (float) std::sin (phase);
                phase += 2.0 * juce::MathConstants<double>::pi * 220.0 / 48000.0;
                io.setSample (0, i, s);
                io.setSample (1, i, s);
            }
            proc.processBlock (io, noMidi);
        }
        const bool finished = proc.getTakeState() == SourceweaverProcessor::TakeState::done;
        eng.setPlaying (false);
        proc.collectTake();
        const auto* smp = eng.getSample (5);
        const auto s5 = eng.getSlotSettings (5);
        bool cells = true;
        for (int c = 0; c < 8; ++c) cells = cells && pat.get (5, c).active && pat.get (5, c).slice == c;
        check (finished && smp != nullptr && std::abs ((double) smp->numFrames - 8 * 6000.0) < 2.0 && s5.slices == 8 && cells
                   && proc.getSlotFile (5).existsAsFile() && ! proc.isRowArmed (5),
               "takes: one pass (8 steps = 48000 samples) is recorded, cut into 8 slices and laid on the row");
        float peak = 0.0f;
        if (smp != nullptr) for (long long i = 0; i < smp->numFrames; ++i) peak = juce::jmax (peak, std::abs (smp->channel[0][(size_t) i]));
        check (peak > 0.4f, "takes: the take holds the input");
        proc.getSlotFile (5).deleteFile();
        proc.newProject();
    }

    // 14. Recursive, called out of the void.
    {
        proc.newProject();
        auto& eng = proc.getEngine();
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1900, 1050);
        auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
        check (! proc.isRecursiveOn() && se.getRackForTest() == nullptr && se.voidShownForTest(), "Recursive: hidden to begin with, the void shows on a big window");
        ed->setSize (1270, 800);
        check (! se.voidShownForTest(), "Layout: on a small window there is no void (and no plus)");
        {
            // The opening size (owner's screenshot, 15 Dec): full-size grid, no plus until the window is widened.
            std::unique_ptr<juce::AudioProcessorEditor> fresh (proc.createEditor());
            fresh->setSize (1590, 1250);
            auto& fe = dynamic_cast<SourceweaverEditor&> (*fresh);
            check (! fe.voidShownForTest(), "Layout: at the opening size there is no plus beside the grid");
            auto img = fresh->createComponentSnapshot (fresh->getLocalBounds());
            juce::PNGImageFormat png;
            auto f = out.getChildFile ("window_default.png");
            f.deleteFile();
            juce::FileOutputStream os (f);
            png.writeImageToStream (img, os);
        }
        ed->setSize (1900, 1050);
        se.showSecretMenuForTest (2);
        check (proc.isRecursiveOn() && se.getRackForTest() != nullptr && se.getRackForTest()->getWidth() > 200
                   && se.getModulePageForTest() != nullptr,
               "Recursive: Add Recursive puts the rack in the void and shows the first module's page");

        // Sound through all five modules (every one switched on).
        for (auto* id : { "drv_on", "flt_on", "wrp_on", "rng_on", "sed_on" })
            proc.apvts.getParameter (id)->setValueNotifyingHost (1.0f);
        proc.loadIntoSlot (0, in.getChildFile ("long.wav"));
        for (int c = 0; c < 32; c += 2) eng.getPattern().set (0, c, { true, 0.9f });
        eng.getPattern().set (1, 4, { true, 0.9f });   // a MIDI row: plays Plangent / Morphic
        eng.setPlaying (true);
        juce::AudioBuffer<float> io (2, 512);
        juce::MidiBuffer midi;
        bool finite = true;
        float peak = 0.0f;
        for (int b = 0; b < 400; ++b)
        {
            io.clear();
            proc.processBlock (io, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i)
                {
                    const float v = io.getSample (ch, i);
                    finite = finite && std::isfinite (v);
                    peak = juce::jmax (peak, std::abs (v));
                }
        }
        eng.setPlaying (false);
        check (finite && peak > 0.01f && peak <= 1.0f, "Recursive: all five modules play the sequencer (peak "
                                                          + juce::String (peak, 2) + ", no bad numbers)");

        // Every module's page (screens, choices, knobs) can be drawn.
        bool pages = true;
        for (int id = 0; id < mmfx::Chain::kSlots; ++id)
        {
            se.getRackForTest()->select (id);
            auto* page = se.getModulePageForTest();
            pages = pages && page != nullptr && page->getModuleId() == id && page->getHeight() > 300;
            if (page != nullptr)
            {
                juce::Image im (juce::Image::ARGB, page->getWidth(), page->getHeight(), true);
                juce::Graphics gg (im);
                page->paintEntireComponent (gg, true);
            }
        }
        check (pages, "Recursive: every module's page opens where the Sound panel was");

        // Exports: dry, wet (as heard), wet-only, and stems (one file per row).
        {
            using Fx = SourceweaverProcessor::ExportOptions::Fx;
            SourceweaverProcessor::ExportOptions o;
            juce::AudioBuffer<float> dry, wet, wetOnly;
            o.fx = Fx::dry;     proc.renderPattern (eng.getSelectedPattern(), o, dry);
            o.fx = Fx::wet;     proc.renderPattern (eng.getSelectedPattern(), o, wet);
            o.fx = Fx::wetOnly; proc.renderPattern (eng.getSelectedPattern(), o, wetOnly);
            auto diff = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
            {
                double d = 0.0;
                const int n = juce::jmin (a.getNumSamples(), b.getNumSamples());
                for (int i = 0; i < n; ++i) d += std::abs (a.getSample (0, i) - b.getSample (0, i));
                return d / juce::jmax (1, n);
            };
            const bool sameLength = dry.getNumSamples() == wet.getNumSamples() && wet.getNumSamples() == wetOnly.getNumSamples();
            check (sameLength && dry.getNumSamples() > 0 && diff (dry, wet) > 1.0e-3 && diff (wet, wetOnly) > 1.0e-4
                       && wet.getMagnitude (0, wet.getNumSamples()) > 0.01f && wetOnly.getMagnitude (0, wetOnly.getNumSamples()) > 0.01f,
                   "export: dry, wet and wet-only renders differ and have the same length");
            juce::AudioBuffer<float> sum (wetOnly);
            for (int ch = 0; ch < 2; ++ch) sum.addFrom (ch, 0, dry, ch, 0, dry.getNumSamples());
            check (diff (sum, wet) < 1.0e-5, "export: the wet stem plus the dry file is exactly what you hear");
            juce::StringArray written;
            const auto target = out.getChildFile ("stem test.wav");
            out.getChildFile ("stem test stems").deleteRecursively();
            const auto stemRows = proc.stemRows (eng.getSelectedPattern());
            const auto err = proc.exportWavWithFx (eng.getSelectedPattern(), o, 1, true, target, written);
            check (err.isEmpty() && ! stemRows.empty() && written.size() == (int) stemRows.size()
                       && out.getChildFile ("stem test stems").getNumberOfChildFiles (juce::File::findFiles) == (int) stemRows.size(),
                   "export: Stems writes one file per row that plays (" + juce::String ((int) stemRows.size()) + " rows)");
            // A stem is that row alone: every stem summed (dry) is the whole pattern (dry).
            {
                juce::AudioBuffer<float> sumStems (2, dry.getNumSamples());
                sumStems.clear();
                bool lengths = true;
                for (int r : stemRows)
                {
                    SourceweaverProcessor::ExportOptions so;
                    so.fx = Fx::dry;
                    so.onlyRow = r;
                    juce::AudioBuffer<float> one;
                    proc.renderPattern (eng.getSelectedPattern(), so, one);
                    lengths = lengths && one.getNumSamples() == dry.getNumSamples();
                    for (int ch = 0; ch < 2; ++ch) sumStems.addFrom (ch, 0, one, ch, 0, juce::jmin (one.getNumSamples(), dry.getNumSamples()));
                }
                check (lengths && diff (sumStems, dry) < 2.0e-3, "export: the stems add up to the whole pattern, all the same length");
            }
            juce::StringArray written2;
            const auto err2 = proc.exportWavWithFx (eng.getSelectedPattern(), o, 0, false, out.getChildFile ("all test.wav"), written2);
            check (err2.isEmpty() && written2.size() == 1 && out.getChildFile ("all test.wav").existsAsFile(), "export: All writes one file");
            proc.setExportStems (true);
            juce::String dragErr;
            const auto dragged = proc.makeDragWavFiles (eng.getSelectedPattern(), dragErr);
            check (dragErr.isEmpty() && dragged.size() == (int) stemRows.size(), "export: dragging out in Stems mode drops one file per row");
            proc.setExportStems (false);
            proc.setExportFxMode (1);
        }
        se.getRackForTest()->select (3);
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("window_recursive.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }

        // Modulation (Recursive v1.0): the MODULATION button opens the page where the Sound panel was.
        auto setPlain = [&proc] (const juce::String& id, float v)
        {
            auto* p = proc.apvts.getParameter (id);
            p->setValueNotifyingHost (p->convertTo0to1 (v));
        };
        se.getRackForTest()->select (1);
        se.showModulationForTest (true);
        check (se.getModPanelForTest() != nullptr && se.getModulePageForTest() != nullptr && se.getModPanelForTest()->getWidth() > 380
                   && se.getModulePageForTest()->isVisible()
                   && ! se.getModPanelForTest()->getScreenBounds().intersects (se.getModulePageForTest()->getScreenBounds()),
               "Recursive modulation: the MODULATION panel shows beside the module page (both at once)");
        {
            // The modulators sit in Recursive Mod's card, under the rack; the matrix has its own column at the far
            // right on a big window (so MATRIX is not needed).
            auto* mx = se.getModMatrixForTest();
            auto* mp = se.getModPanelForTest();
            auto* card = se.getModCardForTest();
            auto shown = [e = (juce::Component*) ed.get()] (juce::Component* c)
            {
                for (; c != nullptr && c != e; c = c->getParentComponent())
                    if (! c->isVisible()) return false;
                return c == e;
            };
            const auto pageB = se.getModulePageForTest()->getScreenBounds();
            check (mx != nullptr && mp != nullptr && card != nullptr && card->isParentOf (mp) && mp->getWidth() > 380
                       && card->getY() >= se.getRackForTest()->getBottom() && proc.isModOn()
                       && se.modShownForTest() && shown (mx) && mx->getScreenBounds().getX() > pageB.getRight() - 2
                       && mx->getHeight() > 300 && ! se.getModPageButtonForTest().isVisible(),
                   "Recursive Mod: the modulators show in its card under the rack, the matrix in the far-right column ("
                       + juce::String (mp != nullptr ? mp->getWidth() : 0) + " / " + juce::String (mx != nullptr ? mx->getHeight() : 0) + " px)");
            // A smaller window: the matrix's column goes first; MATRIX shows it in the module page's place.
            ed->setSize (1500, 900);
            const bool rackShown = se.getRackForTest()->isVisible() && shown (mp);
            const bool pageBtn = se.getModPageButtonForTest().isVisible() && ! se.modShownForTest();
            se.getModPageButtonForTest().triggerClick();
            juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
            const bool matrixInPage = se.modShownForTest() == false && shown (mx) && se.pageShownForTest() && mx->getWidth() > 200;
            {
                auto img = ed->createComponentSnapshot (ed->getLocalBounds());
                juce::PNGImageFormat png;
                auto pf = out.getChildFile ("window_modpage.png");
                pf.deleteFile();
                juce::FileOutputStream os (pf);
                png.writeImageToStream (img, os);
            }
            se.getRackForTest()->select (2);   // clicking a module goes back to its page
            const bool backToModule = se.getModulePageForTest() != nullptr && ! se.getModPageButtonForTest().getToggleState();
            check (rackShown && pageBtn && matrixInPage && backToModule,
                   "Recursive Mod: on a smaller window the matrix column goes first (modulators stay); MATRIX shows the matrix in the module page's place");
            ed->setSize (1900, 1050);
            se.getRackForTest()->select (1);
        }
        auto findCombo = [] (juce::Component* root, int index)
        {
            std::vector<juce::ComboBox*> boxes;
            std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
            {
                if (auto* cb = dynamic_cast<juce::ComboBox*> (c); cb != nullptr && cb->getTextWhenNothingSelected() == "None") boxes.push_back (cb);
                for (auto* ch : c->getChildren()) walk (ch);
            };
            walk (root);
            return index < (int) boxes.size() ? boxes[(size_t) index] : nullptr;
        };
        {
            setPlain ("mod1_type", (float) mmfx::Modulator::LFO);
            setPlain ("mod1_bip", 1.0f);      // Bipolar: swings both ways
            setPlain ("mod1_sync", 0.0f);     // Free: 4 Hz
            setPlain ("mod1_rate", 4.0f);
            const int cutoff = (int) (std::find (params::modDestinations().begin(), params::modDestinations().end(), "flt_cutoff")
                                      - params::modDestinations().begin());
            const int row = proc.freeModRow();
            proc.setModRow (row, 1, cutoff + 1, 0.8f);
            se.getModPanelForTest()->repaint();
            {
                // The matrix shows that target by name (the timer keeps it in step; one tick by hand here).
                auto* dstBox = findCombo (se.getModMatrixForTest(), row);
                if (dstBox != nullptr) dstBox->setSelectedId (cutoff + 2, juce::dontSendNotification);
                check (dstBox != nullptr && dstBox->getText() == "Magma Cutoff",
                       "Recursive modulation: the matrix row names its target (" + (dstBox ? dstBox->getText() : juce::String ("?")) + ")");
                // Picking a target in the menu sets that target.
                const int drvDrive = (int) (std::find (params::modDestinations().begin(), params::modDestinations().end(), "drv_drive")
                                            - params::modDestinations().begin());
                auto* other = findCombo (se.getModMatrixForTest(), row + 1);
                if (other != nullptr) other->setSelectedId (drvDrive + 2, juce::sendNotificationSync);
                check (juce::roundToInt (proc.apvts.getRawParameterValue (params::rowId (row + 1, "dst"))->load()) == drvDrive + 1,
                       "Recursive modulation: choosing Erosion Drive in the matrix targets Erosion Drive");
                if (other != nullptr) other->setSelectedId (1, juce::sendNotificationSync);
            }
            setPlain ("flt_cutoff", 800.0f);
            eng.setPlaying (true);
            float lo = 1.0e9f, hi = 0.0f;
            for (int b = 0; b < 60; ++b)
            {
                io.clear();
                midi.clear();   // (a host hands in a fresh MIDI buffer every block)
                proc.processBlock (io, midi);
                const float c = proc.getChain().filter.params.cutoffHz;
                lo = juce::jmin (lo, c);
                hi = juce::jmax (hi, c);
            }
            eng.setPlaying (false);
            check (hi > 2.0f * lo && proc.rowShown[(size_t) row].load() >= 0.0f,
                   "Recursive modulation: an LFO on Magma's cutoff sweeps it (" + juce::String (juce::roundToInt (lo)) + " .. "
                       + juce::String (juce::roundToInt (hi)) + " Hz)");
            {
                // 8 modulators (Dec 2026): the same row driven by Mod 8 sweeps the cutoff too.
                setPlain ("mod8_type", (float) mmfx::Modulator::LFO);
                setPlain ("mod8_bip", 1.0f);
                setPlain ("mod8_sync", 0.0f);
                setPlain ("mod8_rate", 4.0f);
                setPlain (params::rowId (row, "src"), 8.0f);
                float lo8 = 1.0e9f, hi8 = 0.0f;
                eng.setPlaying (true);
                for (int b = 0; b < 60; ++b)
                {
                    io.clear();
                    midi.clear();
                    proc.processBlock (io, midi);
                    const float c = proc.getChain().filter.params.cutoffHz;
                    lo8 = juce::jmin (lo8, c);
                    hi8 = juce::jmax (hi8, c);
                }
                eng.setPlaying (false);
                auto* srcChoice = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (params::rowId (row, "src")));
                check (SourceweaverProcessor::kMods == 8 && srcChoice != nullptr && srcChoice->choices.size() == 9 && hi8 > 2.0f * lo8,
                       "Recursive modulation: 8 modulators, Mod 8 sweeps the cutoff (" + juce::String (juce::roundToInt (lo8)) + " .. "
                           + juce::String (juce::roundToInt (hi8)) + " Hz)");
                setPlain (params::rowId (row, "src"), 1.0f);
                setPlain ("mod8_type", 0.0f);
            }
            // The modulation ring shows on the knob.
            se.getRackForTest()->select (1);
            for (int i = 0; i < 3; ++i) { io.clear(); eng.setPlaying (true); proc.processBlock (io, midi); }
            eng.setPlaying (false);
            juce::Slider* cutoffKnob = nullptr;
            std::function<void (juce::Component*)> find = [&] (juce::Component* c)
            {
                if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->getComponentID() == "flt_cutoff") cutoffKnob = s;
                for (auto* ch : c->getChildren()) find (ch);
            };
            find (se.getModulePageForTest());
            se.updateModRingsForTest();   // (the editor's timer does this while it plays)
            check (cutoffKnob != nullptr && cutoffKnob->getProperties().contains ("modPos"),
                   "Recursive modulation: the Cutoff knob shows a modulation ring");
            {
                // The band shows the range: knob value -/+ the amount (an LFO swings both ways), and follows the amount.
                const float base = proc.apvts.getParameter ("flt_cutoff")->getValue();
                auto band = [&] { auto& p = cutoffKnob->getProperties(); return std::make_pair ((float) (double) p["modLo"], (float) (double) p["modHi"]); };
                setPlain (params::rowId (row, "amt"), 0.2f);
                se.updateModRingsForTest();
                const auto b1 = band();
                setPlain (params::rowId (row, "amt"), 0.4f);
                se.updateModRingsForTest();
                const auto b2 = band();
                check (cutoffKnob != nullptr && std::abs (b1.first - (base - 0.2f)) < 0.01f && std::abs (b1.second - (base + 0.2f)) < 0.01f
                           && b2.second - b2.first > b1.second - b1.first + 0.3f,
                       "Recursive modulation: the knob shows the amount as a band that grows with it ("
                           + juce::String (b1.first, 2) + ".." + juce::String (b1.second, 2) + " -> " + juce::String (b2.first, 2) + ".." + juce::String (b2.second, 2) + ")");
                juce::Image im (juce::Image::ARGB, cutoffKnob->getWidth(), cutoffKnob->getHeight(), true);
                juce::Graphics gk (im);
                gk.fillAll (juce::Colour (0xff1b1f1d));
                cutoffKnob->getProperties().set ("modDragging", true);
                juce::ignoreUnused (gk);
                im = ed->createComponentSnapshot (ed->getLocalArea (cutoffKnob, cutoffKnob->getLocalBounds()).expanded (10));
                cutoffKnob->getProperties().remove ("modDragging");
                juce::PNGImageFormat png;
                auto kf = out.getChildFile ("knob_mod_band.png");
                kf.deleteFile();
                juce::FileOutputStream ks (kf);
                png.writeImageToStream (im.rescaled (im.getWidth() * 3, im.getHeight() * 3), ks);

                // Unipolar: the band only goes one way (up for a positive amount), and so does the sound.
                setPlain ("mod1_bip", 0.0f);
                setPlain (params::rowId (row, "amt"), 0.2f);
                se.updateModRingsForTest();
                const auto b3 = band();
                check (std::abs (b3.first - base) < 0.01f && std::abs (b3.second - (base + 0.2f)) < 0.01f,
                       "Recursive modulation: Unipolar shows the band on one side only (" + juce::String (b3.first, 2) + ".." + juce::String (b3.second, 2) + ")");
                setPlain (params::rowId (row, "amt"), 0.8f);
                float ulo = 1.0e9f, bhi = 0.0f;
                eng.setPlaying (true);
                for (int b = 0; b < 60; ++b)
                {
                    io.clear(); midi.clear();
                    proc.processBlock (io, midi);
                    ulo = juce::jmin (ulo, proc.getChain().filter.params.cutoffHz);
                }
                setPlain ("mod1_bip", 1.0f);
                float blo = 1.0e9f;
                for (int b = 0; b < 60; ++b)
                {
                    io.clear(); midi.clear();
                    proc.processBlock (io, midi);
                    blo = juce::jmin (blo, proc.getChain().filter.params.cutoffHz);
                    bhi = juce::jmax (bhi, proc.getChain().filter.params.cutoffHz);
                }
                eng.setPlaying (false);
                check (ulo >= 790.0f && blo < 400.0f,
                       "Recursive modulation: Unipolar never pulls the cutoff below the knob, Bipolar does (lowest "
                           + juce::String (juce::roundToInt (ulo)) + " vs " + juce::String (juce::roundToInt (blo)) + " Hz)");
                juce::ignoreUnused (bhi);

                // Projects saved before the switch: LFO and Random come back Bipolar, the others Unipolar (same sound as before).
                auto tree = proc.recursiveStateForTest();
                auto st = tree.getChildWithName (proc.apvts.state.getType());
                for (int m = 1; m <= 4; ++m) st.removeChild (st.getChildWithProperty ("id", "mod" + juce::String (m) + "_bip"), nullptr);
                setPlain ("mod1_bip", 0.0f);
                proc.loadRecursiveForTest (tree);
                check (proc.apvts.getRawParameterValue ("mod1_bip")->load() > 0.5f && proc.apvts.getRawParameterValue ("mod2_bip")->load() < 0.5f,
                       "Recursive modulation: older projects keep their sound (LFO loads as Bipolar)");
                // A saved switch is kept as it was.
                setPlain ("mod1_bip", 0.0f);
                auto tree2 = proc.recursiveStateForTest();
                setPlain ("mod1_bip", 1.0f);
                proc.loadRecursiveForTest (tree2);
                check (proc.apvts.getRawParameterValue ("mod1_bip")->load() < 0.5f, "Recursive modulation: the Unipolar / Bipolar switch is saved with the project");
                setPlain ("mod1_bip", 1.0f);
            }
            // Exports hear it too: the wet render with the LFO differs from the one without.
            using Fx = SourceweaverProcessor::ExportOptions::Fx;
            SourceweaverProcessor::ExportOptions o;
            o.fx = Fx::wet;
            juce::AudioBuffer<float> withMod, without;
            proc.renderPattern (eng.getSelectedPattern(), o, withMod);
            setPlain ("mod1_type", 0.0f);
            proc.renderPattern (eng.getSelectedPattern(), o, without);
            double d = 0.0;
            for (int i = 0; i < juce::jmin (withMod.getNumSamples(), without.getNumSamples()); ++i)
                d += std::abs (withMod.getSample (0, i) - without.getSample (0, i));
            check (d / juce::jmax (1, withMod.getNumSamples()) > 1.0e-4, "Recursive modulation: the .wav export is modulated too");
            setPlain ("mod1_type", (float) mmfx::Modulator::STEP);
            auto steps = proc.getModData (0);
            steps.steps[3] = 0.125f;
            proc.setModData (0, steps);
        }
        // Morphic's new waves: Square and Wavetable (made from a row's sound) play.
        {
            juce::String err;
            const bool made = proc.wavetableFromRow (0, err);
            bool sound = made;
            for (int carrier : { 4, 5 })
            {
                setPlain ("wrp_carrier", (float) carrier);
                setPlain ("wrp_mode", 2.0f);   // Cross-mod + Synth
                eng.setPlaying (true);
                float pk = 0.0f;
                bool fin = true;
                for (int b = 0; b < 80; ++b)
                {
                    io.clear();
                    proc.processBlock (io, midi);
                    for (int i = 0; i < 512; ++i) { fin = fin && std::isfinite (io.getSample (0, i)); pk = juce::jmax (pk, std::abs (io.getSample (0, i))); }
                }
                eng.setPlaying (false);
                sound = sound && fin && pk > 0.001f;
            }
            check (sound && proc.wavetableName().contains ("WT"),
                   "Morphic: Square and Wavetable (from a row's sound: " + proc.wavetableName() + ") play " + err);
        }
        // Recursive v1.3: the three FM waves play in Synth mode with each FM type (Algorithm thirds).
        {
            bool ok = true;
            juce::String peaks;
            for (int carrier : { 15, 16, 17 })
                for (float algo : { 0.1f, 0.5f, 0.9f })
                {
                    setPlain ("wrp_carrier", (float) carrier);
                    setPlain ("wrp_mode", 1.0f);   // Synth
                    setPlain ("wrp_algo", algo);
                    eng.setPlaying (true);
                    float pk = 0.0f;
                    bool fin = true;
                    for (int b = 0; b < 60; ++b)
                    {
                        io.clear();
                        proc.processBlock (io, midi);
                        for (int i = 0; i < 512; ++i) { fin = fin && std::isfinite (io.getSample (0, i)); pk = juce::jmax (pk, std::abs (io.getSample (0, i))); }
                    }
                    eng.setPlaying (false);
                    ok = ok && fin && pk > 0.001f && pk < 4.0f;
                    peaks << juce::String (pk, 2) << " ";
                }
            setPlain ("wrp_carrier", 4.0f);
            setPlain ("wrp_mode", 2.0f);
            setPlain ("wrp_algo", 0.3f);
            check (ok, "Morphic: FM Stack, FM Bell and FM Duo play with expo, linear and through-zero FM (peaks " + peaks + ")");
        }
        // Recursive v1.5: Magma's ADSR opens the cutoff on the sequencer's notes (or hits); the resonance stays tame below 100%.
        {
            setPlain ("flt_on", 1.0f);
            setPlain ("flt_cutoff", 200.0f);
            setPlain ("flt_res", 0.9f);
            setPlain ("flt_edec", 200.0f);
            bool fin = true;
            auto sweep = [&] (float amount)   // highest cutoff reached over a few notes
            {
                setPlain ("flt_eamt", amount);
                eng.setPlaying (true);
                float hi = 0.0f;
                for (int b = 0; b < 200; ++b)
                {
                    io.clear();
                    proc.processBlock (io, midi);
                    hi = juce::jmax (hi, proc.getChain (0).filter.displayCutoff.load());
                    for (int i = 0; i < 512; ++i) fin = fin && std::isfinite (io.getSample (0, i));
                }
                eng.setPlaying (false);
                return hi;
            };
            const float lo = sweep (0.0f), hi = sweep (1.0f);
            se.showModulePageForTest (1, 0);
            {
                auto img = se.createComponentSnapshot (se.getLocalBounds());
                juce::PNGImageFormat png;
                auto pf = out.getChildFile ("window_magma.png");
                pf.deleteFile();
                juce::FileOutputStream os (pf);
                png.writeImageToStream (img, os);
            }
            setPlain ("flt_eamt", 0.0f);
            setPlain ("flt_res", 0.2f);
            setPlain ("flt_cutoff", 8000.0f);
            setPlain ("flt_on", 0.0f);
            const auto& dd = params::modDestinations();
            const bool targets = std::find (dd.begin(), dd.end(), juce::String ("r2_s3_flt_eamt")) != dd.end();
            check (fin && hi > lo * 4.0f && targets && proc.getChain (0).filter.params.adsrDecayMs > 100.0f,
                   "Magma: the ADSR opens the cutoff on the notes (highest " + juce::String (lo, 0) + " Hz without it, " + juce::String (hi, 0) + " Hz with it)");
        }
        // Recursive v1.4: in Synth the Algorithm knob has a job on more waves (Square = Sub, Harmonics = Odd / Even, ...),
        // and the wave menu lists the FM family under FM (linked by id, not by position).
        {
            auto playPeakDiff = [&] (int carrier)
            {
                setPlain ("wrp_carrier", (float) carrier);
                setPlain ("wrp_mode", 1.0f);
                std::vector<float> a[2];
                for (int k = 0; k < 2; ++k)
                {
                    setPlain ("wrp_algo", k == 0 ? 0.05f : 0.95f);
                    eng.setPlaying (true);
                    for (int b = 0; b < 40; ++b)
                    {
                        io.clear();
                        proc.processBlock (io, midi);
                        if (b >= 30) for (int i = 0; i < 512; ++i) a[k].push_back (io.getSample (0, i));
                    }
                    eng.setPlaying (false);
                }
                double rmsA = 0, rmsB = 0;
                for (size_t i = 0; i < a[0].size(); ++i) { rmsA += a[0][i] * a[0][i]; rmsB += a[1][i] * a[1][i]; }
                return std::abs (std::sqrt (rmsA) - std::sqrt (rmsB)) / juce::jmax (1.0e-6, std::sqrt (rmsA) + std::sqrt (rmsB));
            };
            const double sub = playPeakDiff (4), harm = playPeakDiff (11);
            setPlain ("wrp_carrier", 4.0f);
            setPlain ("wrp_mode", 2.0f);
            setPlain ("wrp_algo", 0.3f);
            se.showModulePageForTest (2, 0);
            juce::ComboBox* waves = nullptr;
            if (auto* page = se.getModulePageForTest())
                for (auto* c : page->getChildren())
                    if (auto* cb = dynamic_cast<juce::ComboBox*> (c); cb != nullptr && cb->getNumItems() == 18) waves = cb;
            const bool order = waves != nullptr && waves->getItemId (8) == 16 && waves->getItemText (8) == "FM Stack"
                               && waves->getSelectedId() == 5;   // Square (value 4) still selected by id
            check (sub > 0.01 && harm > 0.01 && order,
                   "Morphic: Algorithm changes Square (Sub) and Harmonics (Odd / Even) in Synth; the wave menu lists FM Stack under FM ("
                       + juce::String (sub, 3) + ", " + juce::String (harm, 3) + ", menu "
                       + (waves == nullptr ? juce::String ("none") : juce::String (waves->getItemId (8)) + " " + waves->getItemText (8) + " sel " + juce::String (waves->getSelectedId())) + ")");
        }
        se.getRackForTest()->select (2);
        {
            // Lay the Modulation panel out again (the app's timer does this), then the switch shows on the picture.
            juce::TextButton* pol = nullptr;
            std::function<void (juce::Component*)> relayout = [&] (juce::Component* c)
            {
                c->resized();
                if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && (b->getButtonText() == "BIPOLAR" || b->getButtonText() == "UNIPOLAR") && b->isVisible())
                    pol = b;
                for (auto* ch : c->getChildren()) relayout (ch);
            };
            relayout (se.getModPanelForTest());
            check (pol != nullptr, "Recursive modulation: the Unipolar / Bipolar switch shows on the modulator's picture ("
                                       + (pol != nullptr ? pol->getButtonText() : juce::String ("missing")) + ")");
        }
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("window_modulation.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }
        ed->setSize (1270, 800);   // the smallest window: Recursive stays beside the grid, which scrolls sideways
        {
            const int natural = GridView::widthFor (se.getGrid().getHeight(), 32);
            check (se.getRackForTest()->isVisible() && se.getGrid().getWidth() >= 300 && proc.isRecursiveOn()
                       && (se.getGrid().getWidth() >= natural || se.getGrid().isScrollable()),
                   "Layout: on a small window Recursive stays beside the grid, and the grid scrolls when it doesn't fit ("
                       + juce::String (se.getGrid().getWidth()) + " / " + juce::String (natural) + " px)");
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("window_modulation_small.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }
        ed->setSize (1900, 1050);
        check (se.getRackForTest()->isVisible() && se.modShownForTest() && se.pageShownForTest(),
               "Layout: on a big window Recursive comes back (rack, module page and Modulation)");
        se.showModulationForTest (false);
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("window_morphic.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }

        // Saved with the project (on / off, knobs, order, modulation, drawn steps, wavetable).
        proc.apvts.getParameter ("flt_res")->setValueNotifyingHost (0.9f);
        proc.setRecursiveOrder ({ 4, 3, 2, 1, 0 });
        const auto f = out.getChildFile ("recursive.srcproj");
        proc.saveToFile (proc.projectToTree (f), f);
        proc.newProject();
        const bool off = ! proc.isRecursiveOn() && proc.apvts.getParameter ("flt_res")->getValue() < 0.5f;
        proc.loadFile (f);
        check (off && proc.isRecursiveOn() && proc.apvts.getParameter ("flt_res")->getValue() > 0.85f
                   && proc.getRecursiveOrder()[0] == 4,
               "Recursive: on/off, knobs and order are saved with the project (a new project starts without it)");
        check (juce::roundToInt (proc.apvts.getRawParameterValue ("mod1_type")->load()) == mmfx::Modulator::STEP
                   && proc.freeModRow() == 1 && std::abs (proc.getModData (0).steps[3] - 0.125f) < 1.0e-3f
                   && proc.wavetableName().contains ("WT"),
               "Recursive modulation: modulators, matrix, drawn steps and the wavetable are saved with the project ("
                   + juce::String (proc.apvts.getRawParameterValue ("mod1_type")->load()) + " / " + juce::String (proc.freeModRow()) + " / "
                   + juce::String (proc.getModData (0).steps[3]) + " / " + proc.wavetableName() + ")");
        se.showSecretMenuForTest (2);
        check (! proc.isRecursiveOn() && se.getRackForTest() == nullptr, "Recursive: sent back into the void");
        // With 64 columns the plus must stay, so Recursive can always be called (and called back) out of the void.
        proc.setGridColumns (64);
        se.resized();
        check (se.voidShownForTest(), "64 columns: the void and its plus still show on a big window");
        se.showSecretMenuForTest (2);
        check (proc.isRecursiveOn() && se.getRackForTest() != nullptr, "64 columns: Recursive can be added");
        se.showSecretMenuForTest (2);
        check (! proc.isRecursiveOn() && se.voidShownForTest(), "64 columns: after removing Recursive the plus comes back");
        se.showSecretMenuForTest (2);
        check (proc.isRecursiveOn() && se.getRackForTest() != nullptr, "64 columns: Recursive can be added again");
        se.showSecretMenuForTest (2);
        proc.setGridColumns (32);
        proc.newProject();
    }

    // 14b. Recursive 2 and Recursive Mod (Dec 2026): a second rack beside the first, rows choose 1 / 2 / both / dry.
    {
        proc.newProject();
        auto& eng = proc.getEngine();
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (2560, 1300);
        auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
        check (! se.plus2ShownForTest() && ! se.modPlusShownForTest() && ! se.getSoundPanelForTest().fxShownForTest(),
               "Recursive 2: no extra pluses (and no FX choice) before Recursive is out");
        se.showSecretMenuForTest (2);
        check (proc.isRecursiveOn() && se.plus2ShownForTest() && se.modPlusShownForTest() && se.getSoundPanelForTest().fxShownForTest(),
               "Recursive 2: with Recursive out, a plus beside it (Recursive 2), a plus under it (Recursive Mod), FX in the Sound panel");
        se.showSecretMenuForTest (3);
        auto* r1 = se.getRackForTest();
        auto* r2 = se.getRack2ForTest();
        check (proc.isRecursiveOn (1) && r1 != nullptr && r2 != nullptr && r2->isVisible() && r2->getX() >= r1->getRight()
                   && ! se.plus2ShownForTest() && se.modPlusShownForTest(),
               "Recursive 2: the plus beside Recursive adds Recursive 2 next to it");
        se.showSecretMenuForTest (4);
        auto* card = se.getModCardForTest();
        check (proc.isModOn() && card != nullptr && card->isVisible() && card->getY() >= r1->getBottom() && ! se.modPlusShownForTest()
                   && se.getModPanelForTest() != nullptr,
               "Recursive Mod: the plus under the racks adds Recursive Mod (its card under them, the modulators beside the page)");
        // Recursive 2's module page, its knobs carry the r2_ IDs (for modulation and the rings).
        r2->select (1);
        auto* page = se.getModulePageForTest();
        bool r2Ids = page != nullptr && page->getUnit() == 1;
        if (page != nullptr)
        {
            std::function<void (juce::Component*)> walk = [&] (juce::Component* c)
            {
                if (dynamic_cast<juce::Slider*> (c) != nullptr && c->getComponentID().isNotEmpty())
                    r2Ids = r2Ids && c->getComponentID().startsWith ("r2_");
                for (auto* k : c->getChildren()) walk (k);
            };
            walk (page);
        }
        check (r2Ids, "Recursive 2: its module page drives its own knobs (r2_...)");
        {
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("window_recursive2.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }

        // The routing, checked offline (exports): Recursive 1 = Magma low-pass at 200 Hz, Recursive 2 = every module off.
        proc.loadIntoSlot (0, in.getChildFile ("long.wav"));
        for (int c = 0; c < 32; c += 2) eng.getPattern().set (0, c, { true, 0.9f });
        auto setP = [&] (const char* id, float plain) { auto* p = proc.apvts.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (plain)); };
        setP ("flt_on", 1.0f); setP ("flt_cutoff", 200.0f); setP ("flt_mix", 1.0f);
        using Fx = SourceweaverProcessor::ExportOptions::Fx;
        auto diff = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            double d = 0.0;
            const int n = juce::jmin (a.getNumSamples(), b.getNumSamples());
            for (int i = 0; i < n; ++i) d += std::abs (a.getSample (0, i) - b.getSample (0, i));
            return d / juce::jmax (1, n);
        };
        auto render = [&] (Fx fx)
        {
            SourceweaverProcessor::ExportOptions o;
            o.fx = fx;
            juce::AudioBuffer<float> b;
            proc.renderPattern (eng.getSelectedPattern(), o, b);
            return b;
        };
        auto route = [&] (int r) { auto set = eng.getSlotSettings (0); set.fxRoute = r; eng.setSlotSettings (0, set); };
        const auto dry = render (Fx::dry);
        route (src::fxRoute1);   const auto via1 = render (Fx::wet);
        route (src::fxRoute2);   const auto via2 = render (Fx::wet);
        route (src::fxRouteDry); const auto viaDry = render (Fx::wet);
        route (src::fxRouteBoth); const auto viaBoth = render (Fx::wet);
        check (dry.getMagnitude (0, dry.getNumSamples()) > 0.01f && diff (via1, dry) > 1.0e-3,
               "FX routes: a row on 1 goes through Recursive 1 (filtered: " + juce::String (diff (via1, dry), 5) + ")");
        check (diff (via2, dry) < 1.0e-4 && diff (viaDry, dry) < 1.0e-4,
               "FX routes: on 2 (all modules off) or Dry it comes out untouched and in time ("
                   + juce::String (diff (via2, dry), 6) + " / " + juce::String (diff (viaDry, dry), 6) + ")");
        check (diff (viaBoth, via1) > 1.0e-4 && diff (viaBoth, dry) > 1.0e-4,
               "FX routes: 1+2 is half through each (between the two)");
        route (src::fxRoute1);
        proc.setRecursiveOn (false, 0);
        const auto noR1 = render (Fx::wet);
        check (diff (noR1, dry) < 1.0e-4, "FX routes: rows on 1 play dry while Recursive 1 is away");
        proc.setRecursiveOn (true, 0);

        // Live: Recursive 2 plays its rows, with no bad numbers; the latency is reported.
        route (src::fxRoute2);
        setP ("r2_drv_on", 1.0f);
        eng.setPlaying (true);
        juce::AudioBuffer<float> io (2, 512);
        juce::MidiBuffer midi;
        bool finite = true;
        float peak = 0.0f;
        for (int b = 0; b < 200; ++b)
        {
            io.clear();
            proc.processBlock (io, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 512; ++i) { finite = finite && std::isfinite (io.getSample (ch, i)); peak = juce::jmax (peak, std::abs (io.getSample (ch, i))); }
        }
        check (finite && peak > 0.01f && peak <= 1.0f && proc.getLatencySamples() == proc.getChain (1).latency(),
               "Recursive 2: plays its rows live (peak " + juce::String (peak, 2) + ", latency " + juce::String (proc.getLatencySamples()) + ")");

        // Recursive Mod moves Recursive 2's knobs too.
        const auto& dests = params::modDestinations();
        const int cutoff2 = (int) (std::find (dests.begin(), dests.end(), juce::String ("r2_flt_cutoff")) - dests.begin());
        setP ("r2_flt_on", 1.0f);
        setP ("mod1_type", 1.0f);   // LFO
        setP ("mod1_sync", 0.0f);
        setP ("mod1_rate", 8.0f);
        proc.setModRow (0, 1, cutoff2 + 1, 0.8f);
        float lo = 1.0e9f, hi = 0.0f;
        for (int b = 0; b < 100; ++b)
        {
            io.clear();
            proc.processBlock (io, midi);
            lo = juce::jmin (lo, proc.getChain (1).filter.params.cutoffHz);
            hi = juce::jmax (hi, proc.getChain (1).filter.params.cutoffHz);
        }
        eng.setPlaying (false);
        check (cutoff2 < (int) dests.size() && hi > lo * 1.5f,
               "Recursive Mod: an LFO sweeps Recursive 2's cutoff (" + juce::String (lo, 0) + " .. " + juce::String (hi, 0) + " Hz)");

        // Each Morphic has its own wavetable.
        {
            juce::String err;
            const bool made = proc.wavetableFromRow (0, err, 1);
            check (made && proc.wavetableName (1).contains ("WT") && proc.wavetableName (0).isEmpty()
                       && proc.getChain (1).warps.wavetable.load() != nullptr && proc.getChain (0).warps.wavetable.load() == nullptr,
                   "Recursive 2: its Morphic gets its own wavetable (" + proc.wavetableName (1) + "), Recursive 1's stays as it was");
        }
        // Any module in any slot (Recursive v1.1): Recursive 2's first slot (Erosion's) holds a Morphic with its own knobs.
        {
            const int lat0 = proc.getLatencySamples();
            proc.setRecursiveType (1, 0, mmfx::MODULE_WARPS);
            setP ("r2_s1_wrp_algo", 0.9f);
            setP ("r2_drv_on", 1.0f);
            juce::String err;
            const bool wt = proc.wavetableFromRow (0, err, 1, 0);
            bool finite = true;
            for (int b = 0; b < 40; ++b)
            {
                io.clear();
                proc.processBlock (io, midi);
                for (int ch = 0; ch < 2; ++ch)
                    for (int i = 0; i < 512; ++i) finite = finite && std::isfinite (io.getSample (ch, i));
            }
            auto& c1 = proc.getChain (1);
            check (c1.type (0) == mmfx::MODULE_WARPS && std::abs (c1.warpsAt[0].params.algorithm - 0.9f) < 1.0e-3f
                       && std::abs (c1.warps.params.algorithm - 0.9f) > 0.1f && proc.getChain (0).type (0) == mmfx::MODULE_DRIVE
                       && wt && c1.warpsAt[0].wavetable.load() != nullptr && proc.wavetableName (1, 0).contains ("WT")
                       && finite && proc.getLatencySamples() == lat0 && lat0 == c1.latency(),
                   "any module in any slot: Recursive 2's slot 1 plays a Morphic with its own knobs and wavetable (latency stays "
                       + juce::String (lat0) + ")");
            const auto& d2 = params::modDestinations();
            const bool inList = std::find (d2.begin(), d2.end(), juce::String ("r2_s1_wrp_algo")) != d2.end()
                                && std::find (d2.begin(), d2.end(), juce::String ("s3_drv_drive")) != d2.end();
            se.getRack2ForTest()->select (0);
            auto* page = se.getModulePageForTest();
            bool pageIds = false;
            if (page != nullptr)
                for (auto* c : page->getChildren())
                    pageIds = pageIds || c->getComponentID() == "r2_s1_wrp_algo";
            check (inList && page != nullptr && page->getType() == mmfx::MODULE_WARPS && pageIds,
                   "any module in any slot: the slot's page shows Morphic's knobs (its own copies), and the matrix can target them");
            {
                auto img = ed->createComponentSnapshot (ed->getLocalBounds());
                juce::PNGImageFormat png;
                auto pf = out.getChildFile ("window_slot_types.png");
                pf.deleteFile();
                juce::FileOutputStream os (pf);
                png.writeImageToStream (img, os);
            }
        }
        // User scales (Recursive v1.2): User 1 / User 2 in any Scale menu play the notes picked on the keyboard.
        {
            setP ("usr1_notes", (float) 0x91);        // root, major third, fifth
            setP ("r2_s1_wrp_scale", (float) mmfx::Scales::kUser1);
            setP ("rng_scale", (float) mmfx::Scales::kUser2);
            for (int b = 0; b < 2; ++b) { io.clear(); proc.processBlock (io, midi); }
            const auto d = mmfx::Scales::get (proc.getChain (1).warpsAt[0].params.scale);
            const bool notes = d.len == 3 && d.deg[0] == 0 && d.deg[1] == 4 && d.deg[2] == 7;
            const bool minor = proc.getChain (0).rings.params.scale == mmfx::Scales::fromMask (mmfx::Scales::kUser2Default);
            auto* page = se.getModulePageForTest();
            if (page != nullptr) page->resized();
            bool notesButton = false;
            if (page != nullptr)
                for (auto* c : page->getChildren())
                    if (auto* tb = dynamic_cast<juce::TextButton*> (c); tb != nullptr && tb->getButtonText() == "Notes")
                        notesButton = tb->isVisible();
            check (notes && minor && notesButton && juce::String (mmfx::Scales::name (mmfx::Scales::kUser1)) == "User 1",
                   "user scales: User 1 plays its picked notes (C E G) in Recursive 2's slot-1 Morphic, User 2 starts as Minor; Notes button on the page");
        }
        // Saved with the project: both Recursives, Recursive Mod, each row's FX choice.
        const auto f = out.getChildFile ("two recursives.srcproj");
        proc.saveToFile (proc.projectToTree (f), f);
        proc.newProject();
        const bool fresh = ! proc.isRecursiveOn (1) && ! proc.isModOn() && eng.getSlotSettings (0).fxRoute == 0;
        proc.loadFile (f);
        check (fresh && proc.isRecursiveOn (0) && proc.isRecursiveOn (1) && proc.isModOn() && eng.getSlotSettings (0).fxRoute == src::fxRoute2
                   && proc.apvts.getParameter ("r2_drv_on")->getValue() > 0.5f
                   && proc.wavetableName (1).contains ("WT") && proc.wavetableName (0).isEmpty()
                   && proc.getRecursiveType (1, 0) == mmfx::MODULE_WARPS && proc.getRecursiveType (0, 0) == mmfx::MODULE_DRIVE
                   && proc.wavetableName (1, 0).contains ("WT")
                   && juce::roundToInt (proc.apvts.getRawParameterValue ("usr1_notes")->load()) == 0x91,
               "Recursive 2: saved with the project (both Recursives, Recursive Mod, the rows' FX, its own wavetables, the slot's Morphic)");
        se.showSecretMenuForTest (2);   // Recursive 1 away: Recursive 2 stays, alone
        check (! proc.isRecursiveOn (0) && proc.isRecursiveOn (1) && se.getRackForTest() == nullptr && se.getRack2ForTest() != nullptr
                   && se.getModCardForTest() != nullptr,
               "Recursive 2: stays when Recursive 1 leaves (with Recursive Mod)");
        se.showSecretMenuForTest (3);
        check (! proc.anyRecursiveOn() && ! proc.isModOn() && se.getModCardForTest() == nullptr && se.voidShownForTest(),
               "Recursive Mod leaves with the last Recursive; the void's plus is back");
        proc.newProject();
    }

    // 15. Mute / solo, Speed vs Grid.
    {
        proc.newProject();
        auto& eng = proc.getEngine();
        auto wavs = in.findChildFiles (juce::File::findFiles, true, "*.wav");
        wavs.sort();
        const bool loaded = ! wavs.isEmpty() && proc.loadIntoSlot (0, wavs[0]).isEmpty() && proc.loadIntoSlot (1, wavs[0]).isEmpty();
        auto& pat = eng.getPattern();
        pat.set (0, 0, { true, 0.8f });
        pat.set (1, 4, { true, 0.8f });
        eng.setPatternLength (8);
        SourceweaverProcessor::ExportOptions o;
        o.sampleRate = 48000.0;
        auto render = [&]
        {
            juce::AudioBuffer<float> b;
            proc.renderPattern (eng.getSelectedPattern(), o, b);
            return b;
        };
        auto same = [] (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
        {
            if (a.getNumSamples() != b.getNumSamples()) return false;
            for (int i = 0; i < a.getNumSamples(); ++i)
                if (std::abs (a.getSample (0, i) - b.getSample (0, i)) > 1.0e-6f) return false;
            return true;
        };
        const auto both = render();
        pat.set (0, 0, {});
        const auto only1 = render();
        pat.set (0, 0, { true, 0.8f });
        pat.set (1, 4, {});
        const auto only0 = render();
        pat.set (1, 4, { true, 0.8f });
        eng.setRowMute (0, true);
        const auto muted = render();
        eng.setRowMute (0, false);
        eng.setRowSolo (0, true);
        const auto soloed = render();
        check (loaded && both.getMagnitude (0, both.getNumSamples()) > 0.01f && ! same (both, only1) && ! same (both, only0)
                   && same (muted, only1) && same (soloed, only0),               "mute silences its row, solo leaves only the soloed row playing (exports too)");
        eng.setRowMute (2, true);
        const auto f = out.getChildFile ("mutesolo.srcproj");
        proc.setDrawGridIndex (src::findNoteLength ("1/8"));
        proc.saveToFile (proc.projectToTree (f), f);
        proc.newProject();
        const bool cleared = ! eng.getRowSolo (0) && ! eng.getRowMute (2) && eng.rowAudible (5)
                             && proc.getDrawGridIndex() == src::getDefaultQuantizeIndex();
        proc.loadFile (f);
        check (cleared && eng.getRowSolo (0) && eng.getRowMute (2) && ! eng.getRowMute (0) && ! eng.rowAudible (5)
                   && proc.getDrawGridIndex() == src::findNoteLength ("1/8"),
               "mute, solo and the Grid are saved with the project (a new project clears them)");

        // The Grid is measured at Speed 1x (a column = 1/16) and the Speed never changes it.
        GridView gv (proc);
        juce::Random rnd (1);
        eng.setQuantizeIndex (src::findNoteLength ("1/4"));   // Speed 1/4x
        check (std::abs (proc.drawGridColumns() - 2.0) < 1.0e-9 && std::abs (gv.makeNewCell (rnd).length - 2.0f) < 1.0e-6f
                   && gv.snapColumn (5) == 4 && gv.snapColumn (6) == 6,
               "Grid 1/8: new steps fill 2 columns and start on every 2nd column, whatever the Speed");
        eng.setQuantizeIndex (src::findNoteLength ("1/32"));  // Speed 2x
        proc.setDrawGridIndex (src::findNoteLength ("1/32"));
        check (std::abs (gv.makeNewCell (rnd).length - 0.5f) < 1.0e-6f && gv.snapColumn (5) == 5 && gv.unit24() == 12,
               "Grid 1/32: new steps are half a column, whatever the Speed");
        eng.setQuantizeIndex (src::findNoteLength ("1/16"));
        src::CellGrid g {};
        g[(size_t) src::cellIndex (3, 2)] = { true, 0.8f };
        g[(size_t) src::cellIndex (3, 2)].length = 2.0f;
        check (GridView::coveredBy (g, 3, 3) && ! GridView::coveredBy (g, 3, 4) && ! GridView::coveredBy (g, 4, 3),
               "a 2-column step covers the next column only (no new step is drawn inside it)");

        // Drawing follows the Grid: every step is the Grid's size and they are placed one Grid unit apart
        // (clicks, drags and the Line tool), including halves, quarters, eighths and triplets.
        {
            proc.newProject();
            eng.setQuantizeIndex (src::findNoteLength ("1/16"));
            proc.setDrawGridIndex (src::findNoteLength ("1/32"));
            GridView sg (proc);
            sg.setSize (900, 600);
            auto& sp = eng.getPattern();
            auto ev = [&] (juce::Point<float> at, juce::Point<float> down, bool right, bool dragged)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at,
                                         juce::ModifierKeys (right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier),
                                         0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &sg, &sg, now, down, now, 1, dragged);
            };
            auto at = [&] (int row, int col, float frac)
            {
                const auto b = sg.getCellBounds (row, col).toFloat();
                return juce::Point<float> (b.getX() + sg.getCellWidth() * frac, b.getCentreY());
            };
            auto click = [&] (juce::Point<float> p, bool right = false)
            {
                sg.mouseDown (ev (p, p, right, false));
                sg.mouseUp (ev (p, p, right, false));
            };
            auto drag = [&] (juce::Point<float> from, juce::Point<float> to)
            {
                sg.mouseDown (ev (from, from, false, false));
                for (float k = 0.05f; k <= 1.0f; k += 0.05f)
                    sg.mouseDrag (ev (from + (to - from) * k, from, false, true));
                sg.mouseUp (ev (to, from, false, true));
            };
            constexpr int half = 1 << 12;
            click (at (5, 3, 0.75f));
            const auto second = sp.get (5, 3);
            click (at (5, 3, 0.2f));
            const auto both = sp.get (5, 3);
            check (second.active && src::hitMask (second) == half && std::abs (second.length - 0.5f) < 1.0e-6f
                       && src::hitMask (both) == (half | 1),
                   "Grid 1/32: a click on the second half of a cell draws a 1/32 hit there; the first half adds another ("
                       + juce::String (src::hitMask (second)) + " " + juce::String (second.length) + " " + juce::String (src::hitMask (both)) + ")");
            drag (at (6, 0, 0.1f), at (6, 3, 0.9f));
            bool filled = true;
            for (int c = 0; c < 4; ++c) filled = filled && src::hitMask (sp.get (6, c)) == (half | 1);
            check (filled && ! sp.get (6, 4).active, "Grid 1/32: dragging along a row fills every half step ("
                       + juce::String (src::hitMask (sp.get (6, 0))) + " " + juce::String (src::hitMask (sp.get (6, 1))) + " " + juce::String ((int) sp.get (6, 4).active) + ")");
            click (at (5, 3, 0.75f), true);
            check (src::hitMask (sp.get (5, 3)) == 1, "Grid 1/32: right-click erases just that half");
            proc.setDrawGridIndex (src::findNoteLength ("1/64"));
            click (at (7, 8, 0.6f));
            const auto q = sp.get (7, 8);
            check (src::hitMask (q) == half && std::abs (q.length - 0.25f) < 1.0e-6f, "Grid 1/64: a click draws a 1/64 hit on its quarter");
            proc.setDrawGridIndex (src::findNoteLength ("1/128"));
            click (at (9, 2, 0.4f));
            drag (at (10, 0, 0.02f), at (10, 0, 0.98f));
            const auto e1 = sp.get (9, 2);
            int eighths = 0;
            for (int k = 0; k < 8; ++k) eighths |= 1 << (3 * k);
            check (src::hitMask (e1) == (1 << 9) && std::abs (e1.length - 0.125f) < 1.0e-6f && src::hitMask (sp.get (10, 0)) == eighths,
                   "Grid 1/128: a click draws a hit on its eighth of the column; a drag fills all eight");
            // Triplets: 1/16T = 2/3 of a column, so the hits fall at 0 and 2/3, then 1/3, then 0 and 2/3...
            proc.setDrawGridIndex (src::findNoteLength ("1/16T"));
            drag (at (11, 0, 0.02f), at (11, 3, 0.98f));
            const auto t0 = sp.get (11, 0), t1 = sp.get (11, 1), t2 = sp.get (11, 2);
            check (src::hitMask (t0) == (1 | 1 << 16) && src::hitMask (t1) == (1 << 8) && src::hitMask (t2) == (1 | 1 << 16)
                       && std::abs (t0.length - 2.0f / 3.0f) < 1.0e-5f,
                   "Grid 1/16T: dragging draws triplets (2/3 of a column apart, each 2/3 long)");
            // The Line tool: one step per Grid unit along the line, each the Grid's size (it used to put one in every column).
            sg.setTool (GridView::Tool::line);
            proc.setDrawGridIndex (src::findNoteLength ("1/8"));
            drag (at (12, 0, 0.3f), at (12, 7, 0.5f));
            bool everyOther = true;
            for (int c = 0; c < 8; ++c)
                everyOther = everyOther && sp.get (12, c).active == (c % 2 == 0)
                                        && (c % 2 != 0 || (std::abs (sp.get (12, c).length - 2.0f) < 1.0e-6f && src::hitMask (sp.get (12, c)) == 0));
            proc.setDrawGridIndex (src::findNoteLength ("1/32"));
            drag (at (13, 0, 0.1f), at (13, 2, 0.9f));
            bool halves = true;
            for (int c = 0; c < 3; ++c) halves = halves && src::hitMask (sp.get (13, c)) == (half | 1);
            check (everyOther && halves, "Line tool: Grid 1/8 puts 2-column steps on every 2nd column; Grid 1/32 a half step on every half");
            sg.setTool (GridView::Tool::draw);
            const auto sf = out.getChildFile ("substeps.srcproj");
            proc.saveToFile (proc.projectToTree (sf), sf);
            proc.newProject();
            proc.loadFile (sf);
            check (src::hitMask (sp.get (5, 3)) == 1 && src::hitMask (sp.get (7, 8)) == half && src::hitMask (sp.get (6, 2)) == (half | 1)
                       && src::hitMask (sp.get (9, 2)) == (1 << 9) && std::abs (sp.get (9, 2).length - 0.125f) < 1.0e-6f
                       && src::hitMask (sp.get (11, 1)) == (1 << 8) && std::abs (sp.get (11, 1).length - 2.0f / 3.0f) < 1.0e-5f,
                   "sub-steps (halves, quarters, eighths, triplets) are saved with the project");
            proc.newProject();
        }        // A picture: Grid 1/8, long and short steps, a stretched step, a muted and a soloed row.
        proc.newProject();
        proc.loadIntoSlot (0, wavs[0]);
        proc.setDrawGridIndex (src::findNoteLength ("1/8"));
        auto& p2 = eng.getPattern();
        for (int c = 0; c < 32; c += 4) { src::CellValue v { true, 0.8f }; v.length = 2.0f; p2.set (0, c, v); }
        { src::CellValue v { true, 0.9f }; v.length = 3.5f; p2.set (2, 1, v); }
        { src::CellValue v { true, 0.6f }; v.length = 0.5f; p2.set (3, 0, v); p2.set (3, 1, v); }
        { src::CellValue v { true, 0.8f }; v.timing = src::findNoteLength ("1/4"); p2.set (5, 0, v); }
        { src::CellValue v { true, 0.8f }; v.timing = src::findNoteLength ("1/8"); p2.set (6, 2, v); }
        { src::CellValue v { true, 0.8f }; v.timing = src::findNoteLength ("1/32"); p2.set (7, 2, v); }
        for (int c = 0; c < 32; c += 2) p2.set (9, c, { true, 0.7f });
        eng.setRowMute (9, true);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1300, 800);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::PNGImageFormat png;
        auto pf = out.getChildFile ("window_grid.png");
        pf.deleteFile();
        juce::FileOutputStream os (pf);
        png.writeImageToStream (img, os);
        ed.reset();
        proc.newProject();
    }

    // MIDI in lights the rows (several at once), and the metronome clicks on the beat.
    {
        proc.newProject();
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1300, 800);
        auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
        auto& rl = se.getRowList();
        juce::AudioBuffer<float> io (2, 512);
        juce::MidiBuffer midi;
        int ra = -1, rb = -1, na = -1, nb = -1;
        for (int note = 0; note < 128 && rb < 0; ++note)
        {
            const int r = proc.midiRow (1, note);
            if (r < 0) continue;
            if (ra < 0) { ra = r; na = note; }
            else if (r != ra) { rb = r; nb = note; }
        }
        midi.addEvent (juce::MidiMessage::noteOn (1, na, (juce::uint8) 100), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, nb, (juce::uint8) 100), 10);
        io.clear();
        proc.processBlock (io, midi);
        rl.updateMidiIn();
        int lit = 0;
        for (int r = 0; r < 32; ++r) lit += rl.getMidiGlow (r) > 0.5f ? 1 : 0;
        check (ra >= 0 && rb >= 0 && rl.getMidiGlow (ra) > 0.99f && rl.getMidiGlow (rb) > 0.99f && lit == 2,
               "MIDI in: two notes played at once light their two rows (rows " + juce::String (ra + 1) + " and " + juce::String (rb + 1) + ")");
        {
            auto img = ed->createComponentSnapshot (rl.getBounds().withHeight (juce::jmin (rl.getHeight(), 260)));
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("rows_midi_in.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }
        for (int k = 0; k < 10; ++k) rl.updateMidiIn();
        check (rl.getMidiGlow (ra) > 0.99f, "MIDI in: a held note keeps its row lit");
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOff (1, na), 0);
        midi.addEvent (juce::MidiMessage::noteOff (1, nb), 0);
        io.clear();
        proc.processBlock (io, midi);
        midi.clear();
        for (int k = 0; k < 20; ++k) rl.updateMidiIn();
        check (rl.getMidiGlow (ra) == 0.0f && rl.getMidiGlow (rb) == 0.0f, "MIDI in: released notes fade out");

        // Metronome: off = silence on an empty project; on = a click right at the start, then every beat.
        auto& eng = proc.getEngine();
        eng.setTempo (120.0f);
        auto playPeak = [&] (bool on, int blocks)
        {
            proc.setClickOn (on);
            eng.setPlaying (true);
            float peak = 0.0f;
            for (int b = 0; b < blocks; ++b)
            {
                io.clear(); midi.clear();
                proc.processBlock (io, midi);
                peak = juce::jmax (peak, io.getMagnitude (0, 0, 512));
            }
            eng.setPlaying (false);
            for (int b = 0; b < 4; ++b) { io.clear(); midi.clear(); proc.processBlock (io, midi); }
            return peak;
        };
        const float offPeak = playPeak (false, 10), onPeak = playPeak (true, 10);
        check (offPeak < 1.0e-4f && onPeak > 0.05f, "metronome: the Click button adds a wooden tick on the beat (peak "
                                                         + juce::String (onPeak, 2) + ", off " + juce::String (offPeak, 4) + ")");
        se.resized();
        proc.setClickOn (false);
        ed.reset();
    }

    // Key commands, Settings -> My commands, and the loop bar.
    {
        proc.newProject();
        proc.prepareToPlay (48000.0, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1300, 800);
        auto& se = dynamic_cast<SourceweaverEditor&> (*ed);
        auto& cmds = se.getCommandsForTest();
        auto& eng = proc.getEngine();
        cmds.resetToDefaults();
        const auto space = juce::KeyPress (juce::KeyPress::spaceKey);
        const auto q = juce::KeyPress ('Q', juce::ModifierKeys(), 0);
        const auto b = juce::KeyPress ('B', juce::ModifierKeys(), 0);
        se.keyPressed (space);
        const bool spacePlays = eng.isPlaying();
        se.keyPressed (space);
        check (spacePlays && ! eng.isPlaying() && cmds.size() > 80, "key commands: Space plays and stops ("
                                                                       + juce::String (cmds.size()) + " commands)");
        se.keyPressed (juce::KeyPress ('L', juce::ModifierKeys(), 0));
        const bool lineTool = se.getGrid().getTool() == GridView::Tool::line;
        se.keyPressed (juce::KeyPress ('3', juce::ModifierKeys(), 0));
        const bool pattern3 = eng.getSelectedPattern() == 2;
        se.keyPressed (juce::KeyPress ('1', juce::ModifierKeys(), 0));
        check (lineTool && pattern3, "key commands: L picks the Line tool, 3 picks pattern 3");

        // Settings -> My commands: search, then give Play / Stop the Q key.
        se.openSettings();
        auto* st = se.getSettingsForTest();
        check (st != nullptr, "Settings opens (My commands page)");
        if (st != nullptr)
        {
            st->setSearchForTest ("loop");
            bool allLoop = st->getNumShown() >= 7;
            for (int r = 0; r < st->getNumShown(); ++r)
            {
                const auto& c = cmds[st->getShownCommand (r)];
                allLoop = allLoop && (c.category + c.name).containsIgnoreCase ("loop");
            }
            st->setSearchForTest ("ctrl s");
            bool hasSave = false;
            for (int r = 0; r < st->getNumShown(); ++r) hasSave = hasSave || cmds[st->getShownCommand (r)].id == "project.save";
            check (allLoop && hasSave, "My commands: search finds commands by name and by key (\"loop\", \"ctrl s\")");
            {
                auto img = ed->createComponentSnapshot (ed->getLocalBounds());
                juce::PNGImageFormat png;
                auto pf = out.getChildFile ("settings_commands.png");
                pf.deleteFile();
                juce::FileOutputStream os (pf);
                png.writeImageToStream (img, os);
            }
            const int play = cmds.indexOf ("transport.play"), draw = cmds.indexOf ("tool.draw");
            st->selectCommandForTest (play);
            st->startAssignForTest (false);
            const bool waiting = st->isWaitingForKey();
            st->keyPressed (q);
            check (waiting && cmds[play].keys.size() == 1 && cmds[play].keys[0] == q, "My commands: Assign key gives Play / Stop the Q key");
            // A key another command uses: moved over (the other command loses it).
            st->setConflictAnswerForTest (true);
            st->startAssignForTest (true);
            st->keyPressed (b);
            check (cmds[play].keys.size() == 2 && cmds[draw].keys.isEmpty(), "My commands: a key that Draw used moves to Play / Stop (Draw loses it)");
            st->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
        }
        juce::MessageManager::getInstance()->runDispatchLoopUntil (50);
        check (se.getSettingsForTest() == nullptr, "Settings: Esc closes it");
        se.keyPressed (space);
        const bool spaceStill = eng.isPlaying();
        se.keyPressed (q);
        const bool qPlays = eng.isPlaying();
        se.keyPressed (q);
        check (! spaceStill && qPlays && ! eng.isPlaying(), "key commands: after the change, Q plays and Space doesn't");
        check (proc.getKeyCommandsXml().contains ("transport.play"), "key commands: your changes are kept in the preferences");

        // Export, reset, import: the same keys come back (and a file from elsewhere is refused).
        const auto xml = cmds.toXml();
        const auto xf = out.getChildFile ("Sourceweaver key commands.xml");
        xml->writeTo (xf);
        cmds.resetToDefaults();
        const bool reset = cmds[cmds.indexOf ("transport.play")].keys[0] == space;
        const auto back = juce::parseXML (xf);
        const int read = back != nullptr ? cmds.fromXml (*back) : -1;
        juce::XmlElement wrong ("NotKeys");
        check (reset && read == cmds.size() && cmds[cmds.indexOf ("transport.play")].keys.contains (q)
                   && cmds[cmds.indexOf ("tool.draw")].keys.isEmpty() && cmds.fromXml (wrong) == -1,
               "key commands: export to .xml, reset, import gives the same keys back");
        cmds.resetToDefaults();   // leave the real preferences as they were
        check (proc.getKeyCommandsXml().contains ("transport.play") == false, "key commands: Reset all puts the defaults back");

        // The loop bar: drag its left edge to step 5, drag the bar right, Ctrl + click jumps it.
        auto& lb = se.getLoopBar();
        const float cw = (float) lb.getWidth() / 32.0f;
        auto ev = [&] (float x, float downX, bool ctrlDown, bool dragged)
        {
            const auto now = juce::Time::getCurrentTime();
            const float y = (float) lb.getHeight() * 0.5f;
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, y },
                                     juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (ctrlDown ? juce::ModifierKeys::ctrlModifier : 0)),
                                     0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &lb, &lb, now, { downX, y }, now, 1, dragged);
        };
        auto drag = [&] (float from, float to, bool ctrlDown)
        {
            lb.mouseDown (ev (from, from, ctrlDown, false));
            lb.mouseDrag (ev (to, from, ctrlDown, true));
            lb.mouseUp (ev (to, from, ctrlDown, true));
        };
        drag (1.0f, 4.0f * cw + 1.0f, false);
        const bool startMoved = eng.getLoopStart() == 4 && eng.getPatternLength() == 32;
        drag (32.0f * cw - 2.0f, 16.0f * cw, false);   // the end edge back to 16
        const bool endMoved = eng.getLoopStart() == 4 && eng.getPatternLength() == 16;
        drag (8.0f * cw, 12.0f * cw, false);    // the middle: the whole loop moves 4 steps, keeping 12 steps
        const bool moved = eng.getLoopStart() == 8 && eng.getPatternLength() == 20;
        drag (28.5f * cw, 28.5f * cw, true);   // Ctrl + click outside the loop: it jumps there (centred)
        const bool jumped = eng.getPatternLength() - eng.getLoopStart() == 12 && eng.getLoopStart() == 20 && eng.getPatternLength() == 32;
        check (startMoved && endMoved && moved && jumped,
               "loop bar: drag the start and end edges, drag the bar to move the loop, Ctrl + click jumps it (now "
                   + juce::String (eng.getLoopStart() + 1) + "-" + juce::String (eng.getPatternLength()) + ")");
        se.keyPressed (juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier | juce::ModifierKeys::ctrlModifier, 0));
        check (eng.getLoopStart() == 19 && eng.getPatternLength() == 31, "key commands: Alt + Ctrl + Left moves the loop one step left");
        {
            eng.setLoopStart (4);
            eng.setPatternLength (28);
            for (int c = 0; c < 32; c += 2) eng.getPattern().set (c % 8, c, { true, 0.8f });
            se.resized();
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            juce::PNGImageFormat png;
            auto pf = out.getChildFile ("window_loop.png");
            pf.deleteFile();
            juce::FileOutputStream os (pf);
            png.writeImageToStream (img, os);
        }
        const auto lf = out.getChildFile ("loopstart.srcproj");
        proc.saveToFile (proc.projectToTree (lf), lf);
        proc.newProject();
        const bool cleared = eng.getLoopStart() == 0;
        proc.loadFile (lf);
        check (cleared && eng.getLoopStart() == 4 && eng.getPatternLength() == 28, "loop start is saved with the project");
        proc.newProject();
        ed.reset();
    }

    // The app icon, drawn from the same mark (copied into plugin/resources by hand when the mark changes).
    for (int size : { 1024, 256 })
    {
        juce::Image icon (juce::Image::ARGB, size, size, true, juce::SoftwareImageType());
        {
            juce::Graphics g (icon);   // (finished before the file is written)
            const float s = (float) size;
            g.setColour (juce::Colour (0xffd6ac52));
            g.strokePath (logo::path ({ s * 0.5f, s * 0.5f }, s * 0.43f),
                          juce::PathStrokeType (s * 0.068f, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
        }
        juce::PNGImageFormat png;
        auto pf = out.getChildFile (size == 1024 ? "icon.png" : "icon_small.png");
        pf.deleteFile();
        juce::FileOutputStream os (pf);
        png.writeImageToStream (icon, os);
    }

    proc.getEngine().setPlaying (false);
    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
    std::printf (failures == 0 ? "ALL PLUGIN CHECKS PASSED\n" : "%d PLUGIN CHECK(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
