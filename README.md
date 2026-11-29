# Sourcerer (working title)

A 64 × 64 grid sample sequencer. Columns = time, rows = sounds (64 sample slots, "the Source").
Full plan: `PLAN.md`.

## Phase 1: what you can do
- **Load sounds:** *Add Files* / *Add Folder*, or drop files or folders onto the window.
  Dropping onto a row loads from that row downwards. Click a row name to hear it;
  right-click or double-click it to load another sample or clear it.
- **Draw:** click or drag on the grid to place steps, and right-click to erase.
- **Shape a step:** drag an existing step up/down (volume) or left/right (pan), Alt + drag for
  pitch, and hold Shift for fine moves. Ctrl-click opens its settings, with "before" and "now"
  squares you can click to hear.
- **Eraser** tool with sizes 1–16. **Variation %** randomises each new step.
- **Play / Stop** (or the Space bar), **Grid** step length (1/1 … 1/128, triplets, dotted),
  **BPM** 1–360 (hold Ctrl while dragging for fine steps), **Volume**.
- Brightness = volume, colour = pitch (blue/purple lower, teal normal, orange higher), the dark tick = pan.

Not in Phase 1 yet: saving, undo, probability, per-step timing, slot settings and MIDI.
See `PLAN.md`, section 13.

## For developers
```
cmake -B build/clang -A x64 -T ClangCL
cmake --build build/clang --config Release
ctest --test-dir build/clang -C Release --output-on-failure
```
`core/` is the JUCE-free engine, `tools/` holds the offline render test, and `plugin/` holds the JUCE VST3 + Standalone.
