# Sourceweaver
(formerly "Sourcerer")


A 32 × 32 grid sample sequencer. Columns = time (32 steps = 2 bars at 1/16), rows = sounds
(32 sample slots, "the Source"). Full plan: `PLAN.md`.

## Phase 1: what you can do
- **Fill the Source** with the **Source** button:
  - *Add files* / *Add folder*: fill the empty rows.
  - *Random from folder tree*: picks 32 sounds at random from a folder and all its subfolders.
    *Re-roll* picks again from the same folder.
  - *Slice one long file*: cuts it into 32 equal pieces, saved as .wav files in
    `Documents\Sourceweaver\Waves\<name> slices\`.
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

- **Mono** (next to the tools): only one step per column. Drawing a step removes the others in that column.

## Phase 2: shaping sounds and timing
- **Sound panel** (right side): click a row name to pick which sound it shows.
  - Waveform with **trim handles** (drag them; double-click to reset).
  - **One-shot / Loop**: a looped sound repeats between the handles for as long as the step lasts.
  - **Tape / Independent**: Tape = pitch changes speed (like a sampler). Independent = pitch and length are
    separate (time-stretcher).
  - **Cut / Overlap** (+ max notes): whether a new note stops the previous one in that row.
  - **Gain**, **Fade in**, **Fade out**.
- **Chance** per step: how likely it is to play each time round. A dot in the step's corner shows it.
- **Timing** per step: shorter than the grid = the step **repeats** inside its column (dashes along the
  bottom). Longer than the grid = the sound is **stretched** (a bar along the bottom).
- Set them with the **Timing** and **Chance** tools (click or drag over steps, right-click to reset),
  or Ctrl-click a step for its pop-up. The Timing tool also has *Random repeat / stretch* choices.

## Phase 3: editing fast and performing live
- **Line**: drag a straight line of steps (Shift = perfectly straight or 45°). Uses the Variation.
- **Select**: drag a rectangle (Shift adds). The options bar has **Copy, Cut, Paste, Dup** (duplicate to the
  right) and **Repeat × N**. Drag a selected step to change volume/pan of all selected steps (Alt = pitch).
  Shortcuts: Ctrl+C / X / V / D / A, Delete, Esc. Right-click for a menu.
- **Move**: drag to slide the selection, or the whole grid when nothing is selected. Ctrl = one row,
  Ctrl+Shift = one column. Everything wraps around. Ctrl + arrow keys move by one step.
- **Function**: Mirror, Flip, Rotate 90°, Shuffle rows/columns, Random switch (steps trade places with each other:
  the rhythm stays, which sound plays when gets shuffled).
- **Several sounds at once**: Ctrl-click or Shift-click row names, then any setting you change in the Sound panel
  is set on all the selected sounds (the trim handles still change only the highlighted one).
- **Mutate**: random (or fixed "Offset") changes to volume, pan, pitch, chance and timing, heard live.
  *Mutate* rolls again, *Keep* carries on from what you hear, *Reset* = no change.
- **Curve**: Sine, Exp, Ramp, Triangle, S&H, Noise drawn as one step per column. Flip X/Y, Period, Scale,
  X/Y offset. Clicking S&H or Noise again re-rolls.
- Function, Mutate and Curve work on the selection, or on the whole grid when nothing is selected.
  Every action is one Undo step.

## Phase 4: patterns, saving, DAW sync
- **16 patterns**: the buttons above the grid. Click one to show and edit it. While playing, it starts
  when the current pattern reaches its end (the button blinks until then). A dot = it has steps.
  Right-click: Copy, Paste, Clear, Save to a file, Load a file. Each pattern has its own BPM, Grid and
  **Steps** (length 1–32, e.g. 12 or 24 for 3/4; steps after the end are shaded and kept).
  Undo history is per pattern and starts fresh when you switch.
- **File** button: New / Open / Save / Save as project (`.srcproj`, everything), save/load a pattern (`.srcpat`)
  and a Source (`.src`). Ctrl+S saves, Ctrl+O opens. Default folders: `Documents\Sourceweaver\Projects`, `Patterns`,
  `Sources`. You can also drop these files onto the window.
- Files only point to your sound files (no audio inside). If you move a project folder together with its sounds,
  they're still found. Sounds that can't be found show in **red**, and Sourceweaver offers to search a folder for them.
- **In a DAW**: everything is saved inside the DAW project. **Sync** (on by default) follows the DAW's tempo,
  play/stop and song position (loops too). Turn it off to use each pattern's own tempo and the Play button.
- **The standalone app** reopens exactly where you left it.
- **Source → Slice longer samples to grid**: files longer than 1 step / 1 beat / 1 bar are cut into pieces of
  that length that fill the next empty rows (saved in `Documents\Sourceweaver\Waves`). Short sounds stay whole.

## Phase 5: generators
- **Generate** (next to Source) opens a small live box for each generator. You hear the result while you move its
  controls, **Roll** gives a new variation with the same settings, and the whole visit is one Undo step.
  **Write to**: the selection, the rows picked in the row list, all rows with sounds, or every row.
  - **Drum pattern**: beats that behave like classic drum-machine patterns. It learned the habits of the
    Pocket Operations beats (only statistics are stored, not the beats). Style, Density, Wildness, Variation
    (how different bar 2 is), Ghost notes, Ratchets, Humanize, and a Fill at the end.
    **Play on**: *Drum rows* (only rows whose sound is a drum) or *Any rows, in order* (any sounds: the 1st row you
    write to plays the kick part, the 2nd the snare part, then closed hat, open hat, clap, rim, cymbal...).
    Drum rows mode uses the rows with drum sounds. Their roles are guessed from the file names (kick, snare, hat, clap, ride,
    tom...) and shown as a small tag next to the name. Right-click a row name → **Drum role** to change it
    (works on several selected rows at once). Other rows are left alone.
  - **Euclidean rhythm**: hits spread as evenly as possible (Steps, Hits, Rotate). *Hits per row* adds hits on every
    next row for polyrhythms. *Accents* makes some hits louder.
  - **Fibonacci / golden ratio**: golden-ratio rhythms that never quite repeat, or hits 1, 1, 2, 3, 5, 8... steps apart.
  - **Random walk**: one step per column wandering up and down the rows (Jump, Rests, Start).
  - **Density**: random steps at a chosen density, leaning to downbeats, offbeats or syncopation, with optional
    random Chance values.
  - **Cellular automaton**: a 1-D rule (each row grows from the one above: try 30, 90, 110) or the Game of Life.
  - **Learn from this (Markov)**: learns what tends to follow what in the steps that are there and rolls a new
    variation of them (Change = how much).
  - **Polymeter**: each row loops its first few steps at its own length (5, 6, 7...).
- The **File** button is now the first button, top left.

## Phase 6: MIDI, export, recording
- **Playing from MIDI**: incoming notes play the rows like drum pads, exactly in time. Velocity sets the volume.
  - *By note* (default): C1 (note 36) plays row 1, C#1 row 2 ... G3 row 32.
  - *By channel*: MIDI channels 1-16 play rows 1-16, and the note sets the pitch (C3 = no change).
    **Bank 2** moves the channels to rows 17-32.
- **MIDI button**:
  - **Record notes into the pattern**: while it plays, what you play is written onto the nearest step
    (one Undo takes back a whole take).
  - **Bank 1 / 2** (channel mode).
  - **MIDI Learn**: the controls a knob can move light up. Click one, then move a knob, fader or button:
    Play/Stop, BPM, Grid, Steps, Volume, Pattern, MIDI bank. Right-click a control to unlink it; Done or Esc
    to finish. The links are saved with the project.
  - **MIDI settings**: by note or by channel, the note for row 1, whether velocity sets volume, and three
    "step knobs" (CC 16/17/18 by default). These change volume, pan and pitch of the selected steps, or in
    channel mode the steps of the channel's row. They're kept for every project.
- **Export .wav / .mid** (top bar): click to save the shown pattern, or **drag the button** straight into a DAW
  track or a folder.
  - WAV: 44.1 or 48 kHz, 16 / 24 / 32-bit float, rendered faster than real time. *Ends cleanly* makes a perfect
    loop (sounds still ringing at the end are heard at the start); *Let sounds ring out* adds the tail.
  - MIDI: one track per row, named after its sound.
- **Rec** (standalone app): records what you hear to `Documents\Sourceweaver\Output`. Click again to stop.
- **Guide** moved to the tool bar to make room.

## MIDI sequencer (sequence external instruments)
- **A row without a sample sends a MIDI note** instead. With no samples loaded at all, Sourceweaver is a MIDI
  sequencer with every tool and generator. MIDI rows show their note in green (e.g. `C1 · ch 1`).
- Row 1 = C1, row 2 = C#1 ... on channel 1 (matches General MIDI drums: row 1 kick, row 3 snare, row 7 closed hat).
- Step volume = velocity. Step pitch = semitones added to the row's note. Repeats play several notes, stretch holds
  the note longer.
- **Sound panel → MIDI NOTE OUT**: Output (Auto / Sample only / MIDI note only / Sample + MIDI note), Note,
  Channel, Length (how long notes are held, as % of the step). Several rows selected = all change at once.
  **Note layout...** sets many rows in one go: chromatic, major, minor, pentatonic, dorian, or a GM drum map
  (and *Send All Notes Off* for stuck notes).
- **In a DAW**: route Sourceweaver's MIDI output to another instrument track (how depends on the DAW).
- **Standalone**: choose the MIDI output (your synth / interface) under **Options → Audio/MIDI Settings**.
- Clicking a MIDI row's name plays its note. Double-click (or right-click → Load sample) to put a sample there.

## Keyboard, pre-listen, scales, ASIO (after testing, 2026-12-02)
- **Arrow keys**: Up / Down choose the row (the row list and Sound panel follow), Left / Right the step. A brass
  frame shows where you are. **Enter** adds a step there or removes it, **Delete** removes it.
  **Shift + arrows** select cells, **Ctrl + arrows** move the selected steps (with the Move tool and nothing
  selected, the whole grid).
- **Pre-listen** (button above the row names): when it's on, moving the mouse over a name, or going through the
  rows with Up / Down, plays that sample (or the MIDI row's note).
- **Row names**: wider by default, and you can **drag the right edge** of the list to make it wider or narrower
  (remembered). Hovering a name shows it in full.
- **Generate → Scales**: pick a scale (the same 38 as Recursive) and a root. Only rows whose note is in the scale
  get steps. Patterns: wandering melody, arpeggio up / down / up-and-down, random notes, chords (1-3-5), or fill
  every scale row. Each row's note is its MIDI note (Sound panel, or **Note layout...**).
- **ASIO** (Windows standalone app): **Options → Audio/MIDI Settings → Audio device type → ASIO**, then pick your
  interface. The VST3 uses whatever driver your DAW uses.
- The logo is now the glyph shared with Recursive.

Not in yet: Strata FX (Phase 8). See `PLAN.md`, section 13.

## v0.0 "the Trickster" (2026-12-02)
- **Audio input.** Sourceweaver now has an audio input. In the standalone app: Options > Audio/MIDI Settings,
  pick the input channels (ASIO works). In a DAW, route audio into the plugin's input.
- **Record into a row.** The small grey circle before each row number arms that row. Press Play: from the
  pattern's first step it records one pass of your input, then cuts the take into one slice per step and lays
  the slices on the row (step 5 plays slice 5...). Move, copy or mirror those steps to remix the take.
  Takes are saved as .wav files in Documents\Sourceweaver\Recordings.
- **Step lengths.** Drag the right end of a step (Draw or Select tool) to make it longer or shorter, in quarter
  steps. MIDI rows: longer or shorter notes. Sample rows: longer = the sound is stretched, shorter = it is cut.
  Drag a selected step and all selected steps change together. Mutate > Length gives random lengths
  (25% = about a quarter of the steps; selection, or everything when nothing is selected).
- **Keys.** Delete removes the step under the keyboard cursor. Backspace removes the selection, or with nothing
  selected the whole grid (Undo brings it back). Space starts / stops from anywhere.
- **Window.** The standalone app has minimise, maximise, full screen and close.
- **Look.** Bigger logo, a textured wall with faint ink drips, spray and glyphs.
- **Exports with Recursive** (only while it is on): the .wav export asks Dry / Wet / Stem, and the small button next to .mid sets it for dragging out: DRY = without the effects, WET = as you hear it, STEM = two files, the dry pattern and the wet stem: what you hear minus the dry (each module stays at its own dry/wet, so the two files together sound exactly like what you hear). Your live audio input is not in exports.
- **Speed and Grid (2026-12-04).** In TIME, *Speed* is what "Grid" used to be: how long one column lasts
  (playback and stretch sound exactly as before). The new *Grid* is the drawing size: new steps are one Grid long
  (1/8 at Speed 1/16 = two columns, 1/32 = half a column), start on its lines, and the guide lines follow it.
  Dragging a step's right edge snaps to the Grid (hold Shift for quarter columns). While Grid and Speed match,
  changing Speed moves the Grid with it.
- **Steps are drawn their real size**: a long step fills the cells it covers; a short one only part of its cell.
- **Timing tool, stretch:** the cells the sound is stretched over are shaded, with a bar along the bottom to where it ends.
- **Mute (M) and Solo (S)** at the far left of each row. Right-click M or S clears them on every row.
  Saved with the project, and .wav exports follow them (what you hear is what you export).
- The **GRID** group (was VIEW) holds Guide and Clear Grid.
- Some things are not written here. Widen the window. The weave goes deeper.

## Update (2026-12-09)
- **File menu:** *Load last state* (the standalone now opens empty) and *Close*. Full screen works properly
  (F11 or the maximise button); **Esc** leaves it.
- **Mouse:** Ctrl+drag a step = pitch. Alt+click a step = its settings. With Select, Ctrl or Shift + click/drag
  adds to the selection.
- **Create source > Slice a long sound** puts slice 1 on row 1 / step 1, slice 2 on row 2 / step 2... (a ladder:
  press Play to hear them in order), each step as long as its slice, all at default volume / pan / pitch.
  *...at random places* takes the 32 slices from random places in the file. No import adds random variation now.
- **Renames:** Create source (before TOOLS), GENERATE = Pattern + Curve, WEAVE (was Transform).
- **Bottom bar:** Tooltips on/off and Mono. Pre-listen is under row 32.
- **Speed** is a slider; changing it while playing stays on the beat. **Tap** next to BPM taps the tempo.
- **Steps line** (the end of the pattern) is always shown: drag it, or type in Steps.
- **MIDI rows:** volume = velocity, pan = mod wheel (CC 1), pitch = pitch.
- **Row record** waits for Play (stopped) or the next beat (playing), then cuts the take across the row from there.
- **Export:** ALL = every row in one file, STEMS = one file per row that plays (in a "... stems" folder);
  DRY / WET = with or without Recursive. Both work for .wav export and for dragging out.
- The small **+** at the end of the pattern bar keeps the secret menu reachable (64 steps and Recursive together).
- **Recursive v1.0** (the new one, effect edition): Erosion has an envelope follower; Morphic has Square (Pulse
  Width) and Wavetable waves (Load wavetable..., or *From a row...* makes one from a row's sound, saved in
  Documents\Sourceweaver\Wavetables); **MODULATION** under the rack: 4 modulators (LFO, envelope follower,
  random, AD, drawn shape, step sequencer, macro) and a 32-row mod matrix. **Right-click any Recursive knob**
  (or a module's mix, IN, OUT) to modulate it; right-click + drag sets how much. Modulated knobs show a ring.
  .wav exports are modulated too. All of it is saved with the project.

## Update 2 (2026-12-09)
- **WEAVE** now holds Pattern, Curve, Function and Mutate (GENERATE is gone).
- **SOURCE:** Create source, plus **Clear**, **Save** and **Load** buttons (no longer inside the Create source menu).
- The **64-step grid is gone**: the grid is always 32. Older 64-step projects open at 32.
- **Mono** is a tool option of Draw and Line.
- The Recursive star is replaced by the new mark (also Sourceweaver's mark and the app icon).
- **Small windows:** the grid keeps its size; Recursive steps aside (still playing) and comes back when the window
  grows. The **+** only appears in the void, on a big window.
- **MODULATION:** the mod matrix opens inside the Recursive column, under the button. The modulators get their own
  column on a big window; otherwise **MOD PAGE** shows them in place of the module page (click a module to go back).
  Each modulator has a **Unipolar / Bipolar** switch; modulated knobs show the range as a green band.

## Update 5 (2026-12-11)
- **Loop start:** a loop bar above the grid (like Recursive's sampler). Drag its left edge = where the pattern starts
  looping, its right edge = where it ends (the Steps), the middle = move the whole loop (keeps its length, keeps
  playing, like a grain position). Ctrl + drag anywhere on the bar moves it; Ctrl + click outside the loop jumps it
  there. The start line on the grid drags too. Exports, recorded takes and DAW sync follow the loop.
- **Key commands:** every shortcut is now a command you can change in **File > Settings: My commands** (Ctrl+K):
  search, Assign key / Add key / Remove keys / Default, Reset all, and **Export / Import** as an .xml file (keep a
  copy for a new computer). Many new shortcuts: tools (B L E S M T C, O = Mono), Weave (Shift+P/C/F/M), Guide (G),
  patterns (1-9, 0, Shift+1-6, Page Up/Down), loop (Alt+arrows), Click (K), Tap (Shift+T), export (Ctrl+E),
  new project (Ctrl+N), MIDI Learn (Ctrl+L), tooltips (F1) and more.
- **Eighths:** sub-steps now go down to an eighth of a step, so Grid 1/32 works at Speed 1/4 (and 1/64 at 1/8);
  steps can be as short as 1/8 of a cell. Projects saved with the earlier quarter sub-steps open as before.
- **Sub-hits: Restart / Continue** (Sound panel, per row; for every step smaller than a column or starting inside
  one: 1/32, 1/64, 1/128, triplets): Restart plays the sound again from its start on every sub-hit; Continue plays it from where it would be at that moment, chopping one running sound like a gate.
  Switching a row to Loop sets Continue, One-shot sets Restart. Older projects load as Restart (as they sounded).

## Update 4 (2026-12-11)
- **Mutate** starts fresh every time: the box opens with all sliders at zero, and pressing **Mutate** keeps the
  result and sets the sliders back to zero for a new, different mutation. **Re-roll** = new random values, same sliders.
- **Finer drawing:** with Grid finer than Speed (e.g. Grid 1/32 or 1/64 at Speed 1/16) you now draw real 1/32 or 1/64
  hits: click either half (or quarter) of a cell, drag to fill every half, right-click erases just that part. They play,
  export to MIDI and save with the project.

## Update 3 (2026-12-11)
- **MIDI in:** notes from a controller (or any MIDI source) light their rows green while held; quick taps flash
  and fade. Several notes at once light several rows.
- **Click** (end of TIME): a warm woodblock metronome on every beat while playing, beat 1 of each bar a little
  higher. Only for listening: not recorded, not exported, not through Recursive. Remembered between sessions.

## Mac and Linux (Phase 7)
The Mac and Linux versions are built on GitHub's computers each time the project is pushed (see
`.github/workflows/build.yml`). On the GitHub page of the project: **Actions** → the latest run → **Artifacts** at
the bottom → download *Sourceweaver-macOS* or *Sourceweaver-Linux*.
- **Mac** (Apple Silicon and Intel, macOS 11+): unzip. Copy `Sourceweaver.vst3` to `~/Library/Audio/Plug-Ins/VST3`
  and `Sourceweaver.component` (Audio Unit, for Logic / GarageBand) to `~/Library/Audio/Plug-Ins/Components`.
  These builds aren't signed by Apple yet, so the first time: right-click the app → **Open**, or in Terminal run
  `xattr -cr ~/Library/Audio/Plug-Ins/VST3/Sourceweaver.vst3` (same for the .component and the app).
- **Linux**: unzip, copy `Sourceweaver.vst3` to `~/.vst3`, or run the `Sourceweaver` app.

## For developers
```
cmake -B build/clang -A x64 -T ClangCL
cmake --build build/clang --config Release
ctest --test-dir build/clang -C Release --output-on-failure
```
`core/` is the JUCE-free engine, and `tools/` holds the offline render test (`source_render`) plus a headless
plugin test (`SourceweaverPluginTest <input folder> <output folder>`). `plugin/` is the JUCE VST3 + Standalone.

## Update 6 (2026-12-11): Speed is just speed, the Grid draws

- **Speed** is now a multiplier: 1/16x ... 1x ... 8x (the same 19 speeds as before). It only changes how fast the
  pattern plays; it no longer changes what you draw.
- **Grid** is the one quantize: it sets the size of every new step *and* where it goes, and the guide lines.
  A column is a 1/16: Grid 1/8 draws 2-column steps on every 2nd column, 1/32 half steps on every half,
  1/128 eighths, 1/16T triplets. Clicks, drags and the Line tool all follow it (the Line tool used to put a
  step in every column: that was the "it always draws at the Speed" bug).
- Sub-steps are now 24 per column (halves, quarters, eighths and triplets), and a step's hits can be longer than
  a column. Older projects open as they were.
- **64 steps** are back: Grid 32 / 64 (Ctrl+Shift+G), or by setting Steps past 32. The grid opens at 32.
- The grid fills its room and **scrolls sideways** when the columns don't fit (64 steps, Recursive and Modulation open).
  **Ctrl + mouse wheel** zooms (Ctrl+0 = square cells); the plain wheel scrolls.
- Mutate in Offset mode now also moves Timing (notches) and Length (cells).
- Weave buttons: Mutate, Pattern, Curve, Function. Longer output slider. No drum-role letters on empty rows.

## Update 7 (2026-12-15): two Recursives and Recursive Mod

- The **plus** beside the grid stays, whatever the number of steps (with 64 steps it used to vanish, so Recursive
  couldn't be added again). 64 steps are no longer in its menu: set Steps past 32, or Ctrl+Shift+G.
- Sourceweaver **opens bigger** (1590 x 1250, or as big as the screen allows): full-size grid, and no plus until
  you widen the window.
- **Recursive 2:** with Recursive out of the void, a plus appears beside it. It adds a second Recursive with its own
  five modules and its own knobs.
- **FX per row** (Sound panel, while a Recursive is out): **1**, **2**, **1+2** (half into each) or **Dry** (around
  both). Every row starts on 1, so older projects sound the same. A row set to a Recursive that isn't out plays dry.
  The dry rows are delayed to stay in time with the effects.
- **Recursive Mod** replaces the MODULATION button: a plus under the racks adds it. Its 8 modulators and its matrix
  move the knobs of both Recursives (Recursive 2's targets are under "Recursive 2: ..." in the target menu).
  Right-clicking a knob to modulate it brings Recursive Mod out by itself. It leaves with the last Recursive.
- Exports (WET, stems, drag-out) use the same routing. Each Recursive's Morphic has its own wavetable.

## Update 8 (2026-12-16): interface tuning

- **The grid follows Steps one column at a time:** past 32 steps it grows by one column per step (33 steps = 33
  columns, up to 64) and shrinks back the same way, giving its room back to the plus and the Recursives. Steps past
  the end are kept, just hidden. Below 32 steps the grid stays 32 wide (the rest is shaded).
- **FX tag on every row** with a sample (while a Recursive is out): a small 1 / 2 / 1+2 / Dry box at the end of
  the row name. Click to step through, right-click for the list; on a selected row it sets all selected rows.
- **Mono** (Tools) now also applies to **Pattern** and **Curve**: one step per column (the loudest new one wins).
  Their window title says "(Mono)" while it is on.
- **Morphic** looks and plays like Recursive's: all 15 waves (Supersaw, FM, Sync, Fold, Formant, Harmonics, Chord,
  Noise, Phase Dist added) with the **Wave Shape** knob; the scope stays, and the second screen draws the wave (or
  the wavetable in depth, with the playing wave lit). Click it for the spectrum.
- **Recursive Mod layout:** the modulators sit in its card under the racks, the mod matrix gets its own column at
  the far right. On a smaller window the matrix column goes first; the MATRIX button then shows it in the module
  page's place.
- **Recursive's latest fixes:** the modulators' synced Rate is the same knob as in Free, stepping through the note
  values; with MIDI Pitch on, MIDI notes play Morphic's synth and strike Plangent even with no audio coming in.

## Update 9 (2026-12-19): any module in any slot, user scales (from Recursive v1.1 / v1.2)
- **Any module in any slot:** click a module's name on a Recursive card (the small arrow) and pick another module
  for that slot. You can have, say, two Morphics and no Erosion, or five Sediments in a row. Each copy has its own
  knobs, its own wavetable (Morphic) and its own targets in the mod matrix (listed by chain position, e.g.
  "1  Morphic"). Works in both Recursives; saved with the project. Old projects open unchanged.
- **User scales:** every Scale menu (Morphic, Plangent) now ends with **User 1** and **User 2**. Pick one and a
  **Notes** button appears beside the menu: click it for a one-octave keyboard, light the notes you want (C = the
  Pitch / Root note), or start from "Copy a scale...". The two user scales are shared by every Morphic and Plangent
  in both Recursives and are saved with the project. User 1 starts as Major, User 2 as Minor.
- **(Recursive v1.3) Morphic FM waves:** the wave list adds **FM Stack**, **FM Bell** and **FM Duo** (Wave Shape =
  how deep the FM goes). In Synth mode the **Algorithm** knob picks the FM type for every FM wave: left third Expo,
  middle Linear, right third Thru-Zero (the knob's name says which). Tips under the mouse now explain each wave.
- **(Recursive v1.3) Step Mod Random:** a **Random** button with a menu (Free / Walk / Gates / Melodic) next to the
  Step Mod knobs fills the steps for you. Snap rounds them to 12 levels.
- **(Recursive v1.4) Morphic's Algorithm knob in Synth mode** now has a job on more waves; its name shows which:
  Square **Sub** (an octave-down square), Supersaw **Mix**, Fold **Symmetry**, Formant **Width**, Harmonics
  **Odd / Even**, Chord **voicing** (Close, 1st / 2nd Inversion, Open), Phase Dist **PD Saw / Pulse / Reso**.
  Timbre at 0% is now the pure wave (the fold fades in). The wave menu lists FM Stack, FM Bell and FM Duo right
  under FM (old projects keep their wave).
- **(Recursive v1.5) Magma:** the resonance only self-oscillates at the very top (100%); below that it rings and dies
  away. New **ENVELOPE** (Attack, Decay, Sustain, Release, Env Amount up to 5 octaves) opens the cutoff on every
  note the sequencer plays (or on audio hits when no MIDI comes in). The follower's knobs sit under **ENVELOPE
  FOLLOWER**. Magma's colour is now orange-red.
- **(Recursive v1.5) Modulators: "Note retrig"** switch beside Timing (LFO, AD, Shape, Step Mod). Off (default) = the
  modulator keeps running, free or in tempo, whatever notes play; on = every note restarts it (still in tempo when
  synced). Before, every sequencer note restarted them; now they only do with this switch on.
