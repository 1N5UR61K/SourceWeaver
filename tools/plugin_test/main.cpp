// Headless test of the Sourcerer plugin classes.
// Usage: SourcererPluginTest <folder with long.wav and tree/> <output folder>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
int failures = 0;
void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? " ok " : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}
int countLoaded (SourcererProcessor& p)
{
    int n = 0;
    for (int s = 0; s < src::kNumSlots; ++s) n += p.isSlotEmpty (s) ? 0 : 1;
    return n;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc < 3) { std::printf ("usage: SourcererPluginTest <input folder> <output folder>\n"); return 2; }
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File in { juce::String (argv[1]) }, out { juce::String (argv[2]) };
    out.createDirectory();

    SourcererProcessor proc;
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
    for (int c = 0; c < src::kNumSteps; c += 2) pat.set (c % 3, c, { true, 0.8f, 0.0f, 0.0f });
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

    // 7. Draw the window into a picture (with chance / timing marks and the Sound panel).
    {
        pat.clear();
        for (int c = 0; c < src::kNumSteps; ++c)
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
        ed->setSize (1140, 780);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds());
        juce::PNGImageFormat png;
        auto pngFile = out.getChildFile ("window.png");
        pngFile.deleteFile();
        juce::FileOutputStream os (pngFile);
        check (os.openedOk() && png.writeImageToStream (img, os), "window: drawn to " + pngFile.getFullPathName());
    }

    proc.getEngine().setPlaying (false);
    std::printf (failures == 0 ? "ALL PLUGIN CHECKS PASSED\n" : "%d PLUGIN CHECK(S) FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
