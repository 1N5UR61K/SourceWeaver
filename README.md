# Sourcerer

A 32 × 32 grid sample sequencer. Columns = time (32 steps = 2 bars at 1/16), rows = sounds
(32 sample slots, "the Source"). Full plan: `PLAN.md`.

## Phase 1: what you can do
- **Fill the Source** with the **Source** button:
  - *Add files* / *Add folder*: fill the empty rows.
  - *Random from folder tree*: picks 32 sounds at random from a folder and all its subfolders.
    *Re-roll* picks again from the same folder.
  - *Slice one long file*: cuts it into 32 equal pieces, saved as .wav files in
    `Documents\Sourcerer\Waves\<name> slices\`.
  - You can also drop files or folders onto the window. Dropping onto a row loads from that row downwards.
  - Click a row name to hear it. Right-click or double-click it to load another sample or clear it.
- **Draw:** click or drag on the grid to place steps, and right-click to erase.
- **Shape a step:** drag an existing step up/down (volume) or left/right (pan), Alt + drag for
  pitch, and hold Shift for fine moves. Ctrl-click opens its settings, with "before" and "now"
  squares you can click to hear.
- **Eraser** tool with sizes 1–16. **Variation %** randomises each new step.
- **Undo / Redo** (Ctrl+Z, Ctrl+Y or Ctrl+Shift+Z) for every change to the grid, even while playing.
- **Play / Stop** (or the Space bar), **Grid** step length (1/1 … 1/128, triplets, dotted), **Volume**.
- **BPM box:** drag up/down or scroll the mouse wheel. Hold Ctrl for fine steps, double-click to type,
  and Alt-click to go back to 120.
- Brightness = volume, colour = pitch (blue/purple lower, teal normal, orange higher), the dark tick = pan.

Not in Phase 1 yet: saving, probability, per-step timing, slot settings and MIDI. See `PLAN.md`, section 13.

## For developers
```
cmake -B build/clang -A x64 -T ClangCL
cmake --build build/clang --config Release
ctest --test-dir build/clang -C Release --output-on-failure
```
`core/` is the JUCE-free engine, and `tools/` holds the offline render test (`source_render`) plus a headless
plugin test (`SourcererPluginTest <input folder> <output folder>`). `plugin/` is the JUCE VST3 + Standalone.
