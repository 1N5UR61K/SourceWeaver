# Sourceweaver — Build Plan v1.1

Written 2026-11-29 from the user's briefing (`2.txt`) and the follow-up answers.
This is the master plan to hand to Claude Code. Later we'll bring in Strata FX, and the instrument and FX
versions will live side by side.

---

## 0. How we work (read this first, Claude Code)
- The owner has **no programming background**. Make all technical decisions yourself. Explain results in plain
  language with no jargon, and give click-by-click instructions when the owner has to do something.
- Build **Windows first** (VST3 + Standalone) for fast testing. Add Mac (VST3 + AU) and Linux (VST3 + Standalone)
  once a phase is stable. No AAX.
- Use JUCE 8 + CMake, C++17/20. Windows compiler: **ClangCL** (needed if Strata FX's DSP is reused later).
  In GitHub Actions, never pin a Visual Studio version in the generator. Let CMake choose.
- Keep the sound engine in a JUCE-free `core/` library (same approach as Strata FX), so it can be tested offline
  and reused.
- Every phase ends with something the owner can **play with**, plus an offline test that renders WAV files and
  checks for silence, NaNs and timing errors.

---

## 1. Concept
A sample sequencer built on a **32 × 32 grid** (changed from 64 × 64 on 2026-11-29: bigger, easier cells). The grid is scanned continuously from left to right.
- **Column** = when a step plays (32 columns = 2 bars at the default 1/16 grid).
- **Row** = which sound plays (row *n* plays slot *n* of the **Source**, a kit of 32 samples).
- Each active cell has **Volume (y), Pan (x), Pitch (z), Probability** and its own **Timing** (repeat / stretch).
- Uses: glitchy percussion, slow ambient textures, wave sequences, additive/granular-style tone clouds.

### Name
**Sourceweaver** (weaving sounds from a source). First called "Sourcerer" (2026-11-29); renamed on 2026-12-01
because a big audio brand already has a plugin with a similar name. Do a quick check before any public release.

---

## 2. Formats & platforms
| | Windows | macOS | Linux |
|---|---|---|---|
| VST3 | ✅ phase 1 | ✅ later | ✅ later |
| AU | — | ✅ later | — |
| Standalone | ✅ phase 1 | ✅ later | ✅ later |

Instrument plugin: stereo out (optionally 16 stereo outs later for per-row routing), MIDI in, **MIDI out** (the MIDI sequencer).

---

## 3. Data model
```
Project
 ├─ Source (shared by all 16 patterns)
 │    └─ 32 Slots
 ├─ 16 Patterns
 │    ├─ tempo (1–360 BPM) or "sync to host"
 │    ├─ main quantize (grid step length)
 │    ├─ length: 1–32 columns (default 32), so patterns can be shortened, e.g. 24 steps for 3/4
 │    └─ 32 × 32 Cells
 └─ global: master volume, MIDI mappings, current pattern
```

**Cell**
| Field | Range | Notes |
|---|---|---|
| active | on/off | |
| volume (y) | 0–1 | displayed as brightness |
| pan (x) | −1…+1 | |
| pitch (z) | −24…+24 semitones (fine) | |
| probability | 0–100 % | chance the cell fires each pass |
| timing | "same as grid" or 1/128 … 1/1 (incl. triplets, dotted) | shorter = retrigger, longer = stretch |

**Slot** (one per row)
| Setting | Options / default |
|---|---|
| file | path to a .wav (8/16/24/32-bit, mono/stereo, any sample rate) |
| playback | One-shot (default) / Loop |
| pitch mode | **Tape** (pitch changes speed and length, like a sampler) / **Independent** (pitch and length are separate, via a time-stretcher) |
| voice mode | **Cut** (default: a new note stops the previous one in that row) / **Overlap** (notes ring on top of each other) |
| fade in / fade out | ms (with automatic anti-click fades) |
| start / end | trim points |
| gain, name | |

---

## 4. Sound engine
**Timing**
- Column length = main quantize (1/16 by default). Doubling the quantize doubles the speed, as in the briefing.
- **Pattern length** is adjustable per pattern (1–32 columns). The playhead wraps at the end, and the columns
  after the end are greyed out (kept, not deleted). Export WAV/MIDI uses the pattern length.
- Sample-accurate scheduling. In a DAW, follow the host transport (position, tempo, play/stop) when the pattern is
  set to sync. Otherwise use the pattern tempo.
- **Probability** is rolled each time the playhead reaches the cell.

**Per-cell timing (the "Repeat / Stretch" behaviour)**
- **Shorter than the grid** → the cell **retriggers** inside its column at its own rate. For example, a 1/64 cell
  on a 1/16 grid plays 4 times. This is beat repeat / ratchet.
- **Longer than the grid** → the sample is **stretched** to fill that length:
  - Tape mode: the sample slows down, so it gets longer and lower in pitch (like a turntable).
  - Independent mode: the time-stretcher keeps the pitch and only the length changes.
- Can be randomised (via the Mutate tool and the Draw/Line tools' variation).

**Voices**
- A pool of about 128 voices, with short anti-click fades on every start and stop.
- Cut mode per row = choke group. Overlap mode = up to N voices per row (default 4, oldest stolen).
- Pitch in Tape mode = high-quality interpolation (cubic / windowed sinc).
- Independent pitch and stretch use **Signalsmith Stretch** (MIT licence, high quality, header-only).

**Mixing**
- Equal-power pan per voice → master volume → (later) Strata FX insert → soft safety limiter.

---

## 5. The Source
Create a Source in 4 ways (with sample audition while browsing):
1. **Add files** → fill the first free slots.
2. **Add folder** → every .wav in the folder fills the free slots.
3. **Random from folder tree** → scan the folder and its subfolders, then pick 32 at random (replaces the whole Source; a "Re-roll" menu item picks again from the same folder).
4. **Slice one long file** → cut it into 32 equal slices, saved as .wav files (in `Documents/Sourceweaver/Waves/<name> slices/`) and assigned to the 32 slots.

**"Slice longer samples to grid"** is a checkbox for options 1–3. Any sample longer than a chosen length (1 step /
1 beat / 1 bar of the current grid) is cut into slices of that length, and the slices fill the following free slots
in order. Short samples are left untouched. This makes mixed folders of long and short sounds usable straight
away. (Confirmed by the owner.)

Other functions: select / audition / clear / replace each slot, **Clear Source**, **Save Source** (`.src`, XML,
references the wave files only), **Load Source** (also by dropping a `.src` file on the window; stops playback).

---

## 6. Main window
- **Top bar:** Play, Record (standalone), Undo/Redo, Grid guide on/off (4×4 areas of 8×8), Quantize (scrollable), Pattern length,
  Source, Patterns, New/Save/Load Pattern, Export WAV, Export MIDI, Tempo **number box** (1–360: drag up/down or scroll, double-click to type, Ctrl for fine; no slider), Volume.
- **Tool bar:** Draw, Line, Eraser (size 1–16), Select, Move, Function, Mutate, Drum Pattern, Curve,
  Repeat/Stretch, plus the shared **Variation %** control.
- **The grid:** a fast custom-drawn 32×32 view. Brightness shows volume, a small tick shows pan, colour tint shows
  pitch, a corner dot shows probability < 100 %, and a pattern mark shows a custom timing. There's a playhead
  column, and cells flash when they fire.
- **Editing a cell's axes:** drag on an active cell. Up/down = volume, left/right = pan, Alt + drag = pitch.
  **Ctrl-click** opens the 3-slider dialog with the original/new preview squares that you click to hear.
- **Tooltips** on everything, after a short hover.
- Every edit works **while playing**.

---

## 7. Tools (full behaviour)
| Tool | Behaviour |
|---|---|
| **Draw** | Click/drag to place cells. Variation % randomises volume, pan and pitch on each new cell. Right-click erases. Ctrl-click = axis dialog. |
| **Line** | Drag to draw a horizontal, vertical or diagonal line of cells, with the same variation. |
| **Eraser** | Size 1–16 cells. |
| **Select** | Rectangle select (Shift adds). Copy / Cut / Paste / Duplicate / **Repeat × N**. Edit y/x/z of all selected cells at once. |
| **Move** | Move the selection in any direction. Ctrl = move a single row, Ctrl+Shift = move a single column. |
| **Function** | On the selection: Mirror (horizontal), Flip (vertical), Rotate 90°, Shuffle rows, Shuffle columns, Random switch (amount = variation). |
| **Mutate** | Dialog with separate amounts for y / x / z (and probability), a **Mutate** button to roll again, and an **Offset** mode that adds a fixed amount to every cell. Live, while playing. |
| **Drum Pattern** | Generates a new drum pattern (replaces the current one, after a confirmation). See §8. |
| **Curve** | Sine, Exponential, Ramp, Triangle, Sample & Hold, Noise. Flip X/Y buttons, plus Period, Scale, X offset and Y offset. Only one cell per column ever plays (wave sequencing). Clicking S&H or Noise again re-rolls. |
| **Repeat / Stretch** | Sets the selected cells' timing (1/128 … 1/1, triplets, dotted), or a random timing within a range. |

**Undo / Redo:** a deep history per pattern that works during playback. It resets when you switch pattern, as in
the briefing.

---

## 8. Drum Pattern generator (taught by the Pocket Operations book, not copied from it)
Goal: endless new patterns that *behave* like real drum-machine patterns.

**Learning step (done once, offline, by a small script):**
- Parse the book's patterns (16-step grids with roles BD, SN, CL, CH, OH, CY, RS, CB, SH, LT/MT/HT, plus accents)
  and group them by style family: Basic/Breaks, House/Techno, Hip-Hop/Trap, Funk/Soul, Electro/Miami,
  Afro-Cuban, DnB/Jungle, Dub/Reggaeton, Rolls/Fills.
- Keep only **statistics**: for each style, each role and each of the 16 positions, the probability of a hit, plus
  how often roles hit together, typical density per role, where accents fall, and how A/B variations differ.
- Ship only these statistics tables, never the book's patterns themselves.

**Generating:**
1. Choose a style (or "Any"), Density, and Wildness (how far to depart from the typical).
2. Roll each role's 16 steps from the probability tables, then apply musical rules (anchor the backbeat in most
   styles, avoid kick+snare clashes unless the style does it, keep hats regular).
3. Build 2 bars (32 columns): bar 1 = A, bar 2 = A, A′, B, or a variation ending in a **fill** from the
   Rolls family. Add occasional ratchets (Repeat timing) and ghost notes (low volume).
4. **Role → row mapping:** slots are auto-tagged by file name (kick/bd, snare/sd, clap, hat, ride, crash, tom,
   rim, cowbell, shaker…) and the owner can override a tag in the Source window. Untagged rows are left alone.
5. Each role gets a fixed volume and pan and a central pitch, with variation % on top, as in the briefing.

### 8b. More generators (requested by the owner 2026-11-29, built in Phase 5 with the drum generator)
A **Generate** button next to **Source** opens a menu of generators. Each opens a small live box (like Mutate/Curve):
you hear the result while you move its controls, it writes into the selection (or chosen rows / the whole grid),
and the whole visit is one Undo step.
- **Drum Pattern** (§8).
- **Euclidean**: hits spread as evenly as possible (e.g. 5 in 16), per row: Steps, Hits, Rotate. Can fill several
  rows at once with different hit counts (polyrhythms) and an Accent layer.
- **Fibonacci / golden ratio**: hits at Fibonacci gaps (1, 1, 2, 3, 5, 8…) or along the golden-ratio sequence,
  which gives patterns that never quite repeat.
- **Random walk**: a step moves up/down a few rows each column (melodic wandering), with a range and step size.
- **Probability / density**: fill with a chosen density, weighted toward downbeats or offbeats, with random Chance
  values for evolving patterns.
- **Cellular automaton** (e.g. Rule 30 / Rule 90 / Game of Life): each row grows from the one above.
- **Markov / "learn from this"**: learns step-to-step habits from the current pattern and rolls new variations of it.
- **Polymeter**: each row loops at its own length (e.g. 5, 7, 12 steps) inside the 32 steps.
All generators are deterministic per seed, with a "Roll" button for a new one (same idea as Mutate).

---

## 9. MIDI
- **Note input** (optional): incoming notes switch cells on at the current playhead column, with velocity → volume.
  Row selection works by note number, or by MIDI channel as in the briefing: channels 1–16 address 16 rows, and a
  **Bank** switch (1–2) moves to the next set of 16, so all 32 rows can be reached.
- **CC → y / x / z** of the selected cells (or of the row addressed by the channel).
- **MIDI Learn everywhere:** right-click any control → Learn → move a knob or fader. Mappings are saved with the
  project and the plugin state.

---

## 10. Files, folders, saving
- On the standalone's first start, create `Documents/<Name>/` with **Projects, Patterns, Sources, MIDI, Waves,
  Output**. These are defaults only, and the owner can save anywhere.
- File types: Project (`.srcproj`), Pattern (`.srcpat`), Source (`.src`). All XML, readable and hand-editable.
  They reference the wave files and never contain audio.
- If a referenced file is missing, show a **relink** dialog (search in a folder).
- **As a plugin:** everything (Source, 16 patterns, mappings) is saved inside the DAW project. There's no Save
  Project and no Record button. Patterns and Sources can still be saved to files.

---

## 11. Export & recording
- **Export WAV:** renders exactly one pattern offline (faster than real time) at 44.1/48 kHz and 16/24/32-bit
  stereo. Tails can optionally be included.
- **Export MIDI:** format 1, with 32 tracks (one per row) named after the slots, one pattern long.
- **Drag & drop:** drag the WAV or MIDI export straight from the plugin into a DAW track.
- **Record (standalone):** records the live output to `Output/`.

---

## 12. Later: Strata FX inside
- Phase A: Strata FX as a **master insert** (same core library, reorderable chain).
- Phase B: **4 FX sends** with a per-row send amount, so different rows can feed different chains.
- Phase C: per-cell FX "locks" (e.g. a filter cutoff per step). That's optional, for later discussion.

---

## 13. Build phases (each ends with a test version for the owner)
| # | Phase | The owner can… |
|---|---|---|
| 1 ✅ | Engine + 32×32 grid + all 4 Source creation modes, Draw/Erase, per-cell volume/pan/pitch, tempo, quantize, play, **Undo/Redo**, tooltips | draw patterns and hear them |
| 2 ✅ | Slot settings (one-shot/loop, Tape/Independent pitch, Cut/Overlap, fades, trim, gain), probability, Repeat/Stretch timing (+ Timing and Chance tools), Mono draw switch | shape sounds and timing |
| 3 ✅ | Select / Move / Line / Function / Mutate / Curve tools | edit fast, perform live |
| 4 ✅ | 16 patterns + pattern window, pattern length, host sync, save/load (pattern, source, project), plugin state, slice-to-grid | build full projects |
| 5 ✅ | Generate menu: Drum generator (statistics learned from the book) + Euclidean, Fibonacci, random walk, density, automata, Markov, polymeter (§8b) | generate endless beats |
| 6 ✅ | MIDI note/CC input, banks, MIDI Learn, Export WAV/MIDI, drag & drop, standalone recording, preferences | integrate with DAW and controllers |
| 6b ✅ | Rename to Sourceweaver, **MIDI sequencer** (rows without samples send MIDI notes), new look | sequence external instruments |
| 7 ✅ | Mac + Linux builds (on GitHub), polish, performance pass | use it everywhere |
| 8 | Strata FX integration | full instrument + FX |

---

## 14. Decisions confirmed by the owner (2026-11-29)
1. Slice to grid: long samples are cut into pieces that fill the next free slots (§5).
2. MIDI channels 1–16 address **rows**, with 2 banks reaching all 32.
3. Pitch range ±24 semitones.
4. Patterns are **shortenable** (1–32 columns per pattern).
5. Name: **Sourceweaver**.
6. Formats: VST3, AU, Standalone; Windows first, then Mac and Linux. No AAX.
7. Grid is **32 × 32** (32 sounds × 32 steps), not 64 × 64.
8. Tempo is a number box (drag / scroll / type), not a slider.
9. Undo/Redo and all 4 Source creation modes were moved into Phase 1.
10. Mono draw switch: drawing allows only one step per column (added 2026-11-29).
11. Stretch = the step's timing length ÷ the grid step (e.g. 1/4 on a 1/16 grid = 4× longer). A looped sound plays for the step's length (grid step or its own timing).
12. Phase 3 details (Claude's choices, open to change): Function / Mutate / Curve are buttons acting on the
    selection (or the whole grid with nothing selected) rather than separate tools. Move wraps around the grid edges.
    Mutate always works from the steps as they were when its box opened (with a Keep button to continue from the
    current result). Random switch offers the Variation amount plus 10 / 25 / 50 %. Sample & Hold changes 4 times
    per Period. The Repeat/Stretch tool is the Timing tool from Phase 2.
13. Random switch: chosen steps are paired at random and each pair trades columns (each keeps its row and
    values), so the rhythm stays and only which sound plays when changes (owner, 2026-11-30).
14. Phase 4 details (Claude's choices, open to change): choosing a pattern while playing switches at the end of
    the current pattern (immediately when stopped). "Sync to host" is one switch for the whole project (on by
    default) rather than per pattern. Pattern settings (tempo, grid, length) are not part of Undo; the steps are.
    Files store full paths plus paths relative to the saved file, so a project folder can be moved with its
    sounds. Slice-to-grid also applies to dropped files.
15. Phase 5 details (Claude's choices, open to change): the File button moved to the top-left (owner's request).
    The drum statistics were learned once from 270 grids read out of the book's PDF by a throw-away script.
    Only the numbers (`core/src/DrumStats.inc`) ship. Per style and role they hold hits per bar, the chance of a hit
    on each step, how often hats play a plain grid, kick/snare clash rate, and accents; fills come from the
    book's Drum Rolls statistics. Style families: Basic/Breaks, House/Techno, Hip-Hop, Funk/Soul/Pop,
    Electro/Miami, Afro-Cuban, DnB, Dub/Reggaeton (or Any). Drum roles are guessed from file names and can be set
    per row (right-click a row name); they're saved with the Source/project. All generators work through one
    "Generate" box per generator with a **Write to** choice (selection / selected rows / all rows with sounds /
    every row); 2-D generators (drums, random walk, automaton) default to all rows with sounds, the others to the
    selected rows. The drum generator can also play on any rows in order (owner's request: 1st row = kick part,
    2nd = snare, 3rd = closed hat...).
16. Phase 6 details (Claude's choices, open to change):
    - MIDI Learn is a mode (MIDI → MIDI Learn) that outlines the learnable controls, rather than a right-click
      on each control, because right-click already does other things.
    - Learnable controls: Play/Stop, BPM (40–240), Grid, Steps, Volume, Pattern, MIDI bank.
    - Notes are heard live and, with "Record notes" on, land on the nearest step. A note played just before a step
      isn't heard twice.
    - Step knobs (default CC 16/17/18) edit the selected steps, or the channel's row in channel mode.
    - MIDI settings are preferences kept for all projects; MIDI Learn links are saved with the project/DAW state.
    - Export WAV "ends cleanly" renders the pattern twice and keeps the second pass, so it loops seamlessly.
    - Export MIDI: note mode uses the row's note; channel mode uses the row's channel and the step's pitch.
    - Drag & drop files are made in Documents/Sourceweaver/Output.
    - The Rec button exists in the standalone app only.
    - Default window: 1220×800.
17. MIDI sequencer (owner's request, 2026-12-01; details are Claude's choices, open to change):
    - Every row has an **Output**: Auto (its sample, or a MIDI note when it has no sample), Sample only, MIDI note
      only, or Sample + MIDI note. So a project with no samples is a pure MIDI sequencer with every tool and generator.
    - Each row has a MIDI note, channel and length (% of the step). Default: row 1 = C1 (36), row 2 = C#1 ... on
      channel 1, the same as MIDI in "by note", which also lines up with the General MIDI drum map.
    - A step's volume = velocity, pitch = semitones added to the row's note. Repeats send several notes, stretch
      holds the note longer. Cut (in the row's settings) ends the row's last note when a new one starts.
    - Notes are sample-accurate and come out of the plugin (VST3 MIDI out) and, in the standalone app, out of the
      MIDI output chosen under Options → Audio/MIDI settings. Stop always ends every note.
    - Note layout (Sound panel): chromatic, major, minor, pentatonics, dorian, or the GM drum map, applied to the
      selected rows (or from this row down), optionally with high notes at the top.
    - In a MIDI-only project, drum roles for the Drum generator come from the GM drum note (36 kick, 38 snare...).
    - Export .mid uses each MIDI row's note, channel and length.
18. Look (owner's brief, 2026-12-01): "occult minimalism & sacred geometry". Matte charcoal surfaces (not black),
    bone-white text, brass for controls you touch, phosphor green for MIDI and what is sounding, thin monoline
    glyphs (a sigil, diamond slider thumbs), oscilloscope-style waveform with scanlines, and a spaced-capitals
    caption over every group of controls. The status bar spells out the step under the mouse and what the colours
    mean. Distressed ink-stamp textures are left out for now (they cost clarity at small sizes).
19. Phase 7 details (Claude's choices, open to change):
    - Mac and Linux are built by GitHub Actions (no Mac or Linux here). Mac: one universal file (Apple Silicon +
      Intel), macOS 11+, VST3 + AU + app; not code-signed yet (needs a paid Apple developer account, later, before
      any release). Linux: VST3 + app, built on Ubuntu 24.04.
    - Performance: the engine runs ~20x faster than real time on a busy 32-row beat and ~45x with MIDI rows. The
      time-stretcher (Independent mode) uses Signalsmith's "cheaper" setting, and at 88.2/96 kHz at most 12
      notes use it at once (24 at 44.1/48 kHz); extra notes fall back to Tape. Drawing the whole window takes
      ~19 ms in plain software (faster on screen, where JUCE 8 uses the graphics card), and only changed parts redraw.
20. After the owner's first tests (2026-12-02): logo = the glyph shared with Recursive (stem into a downward
    triangle with a hook). Arrow keys move a cursor (rows / steps), Enter toggles a step, Shift + arrows select,
    Ctrl + arrows move steps. Pre-listen toggle on the row names. Row-name list is wider and can be dragged wider.
    New generator **Scales** (Recursive's 38 scales, `core/include/source/Scales.h`, append-only) fills only rows
    whose MIDI note is in the scale. ASIO is on in the Windows standalone (`JUCE_ASIO=1`, using the ASIO SDK
    files bundled with JUCE 8, GPLv3, compatible with JUCE's AGPLv3 open-source licence).
21. v0.0 "the Trickster" (2026-12-02): patterns store 64 steps (the grid shows 32; the void next to a wide grid,
    or a click on the logo, offers "Make grid 64 x 32"). Steps have a length (quarter cells, 1/4 to 15 3/4) and a
    slice index; rows can record the audio input for one pattern pass and become sliced rows. Recursive's five
    modules (copied from Strata FX core/, with the Mutable Instruments DSP) can be called into the void: they run
    after the sequencer, take the audio input as sidechain and are played by the sequencer's MIDI notes; their
    pages replace the Sound panel. Secret on purpose: nothing in the main menus points at them.
    Exports (.wav) do not include Recursive yet.
