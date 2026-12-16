# Notes for Claude Code (read at the start of every session)

## About the owner
- Music producer and sound designer with **no programming background**.
- Wants Claude to make all technical decisions and just get on with it.
- Explain things in plain language without jargon. When the owner must do something, give numbered
  click-by-click steps.
- Uses Windows, GitHub Desktop, and a DAW for testing plugins.

## The project
- **Sourceweaver**: a 32×32 grid sample sequencer. The full spec is in `PLAN.md`.
  Follow its phases in order, and finish each phase with a build the owner can test.
- Later we'll integrate **Strata FX** (the owner's multi-module effects plugin, JUCE + a portable `core/` DSP library).

## Technical rules
- JUCE 8 + CMake. Sound engine in a JUCE-free `core/` library with an offline WAV render test.
- Windows: build with **ClangCL**. Never pin a Visual Studio version in CMake generators or CI.
- Formats: VST3 + Standalone on Windows first; later AU (Mac) and Linux. No AAX.
- Build and test locally before saying something works. Run the offline render test after DSP changes.
- No audio-thread allocations or locks. Anti-click fades on every voice start/stop.
- Drum generator: ship statistics learned from the Pocket Operations book, never the book's patterns themselves.
- Commit working states often with clear messages, so the owner can roll back in GitHub Desktop.

## Two Recursives + Recursive Mod (15 Dec 2026)
- Recursive 2's knobs = every Recursive module knob with `r2_` in front (`params::unitId`), appended to
  `modDestinations()`. Processor: `chains[2]`, `recursiveOn[2]`, `recursiveOrder[2]`, `unitRaw[2]` (raw pointers by plain
  ID, no string building on the audio thread), `modOn` (Recursive Mod device; state "modOn", "on2", "order2").
- Engine sends: `SlotSettings::fxRoute` (0 = 1, 1 = 2, 2 = both at half, 3 = dry; saved as row property "fx").
  `Engine::setSends()` before `process()` splits rows into send buses (no limiter then); the processor runs each
  Recursive on its bus, delays the dry rows (and rows of an absent Recursive) by the chain latency, sums, `Engine::limit()`.
- UI: `Rack(proc, unit)`, `ModulePage(proc, id, unit)`, `recursive::ModCard` (Recursive Mod: MOD PAGE + matrix);
  pluses `plus2Pad` (beside the rack) and `modPad` (under it). Secret menu choices: 2/3 toggle Recursive 1/2, 4 = Mod.


## Interface tuning (16 Dec 2026)
- Grid columns follow the pattern length (`SourceweaverEditor::fitGridToLength`, `setGridColumns (n, trim=false)`).
- Row FX tag: `RowList::fxTagBounds/setFxRoute`. Mono for Pattern/Curve: `proc.isMonoTool()` + `src::keepOnePerColumn`.
- `third_party/recursive/core` modules synced from Recursive v1.0.7 (osc_shapes, modal_bank; Modal Bank not exposed yet).
  `wrp_shape` added (+ `r2_wrp_shape`, both appended at the end of `modDestinations()`); `vis::OscView` for Morphic.
- Recursive Mod: modulators in `modCardView` (in the card), matrix in `modView` (far-right column) or `pageView` (MATRIX button).
- Ported Recursive f36bb73 (synced Rate knob `note` in ModPanel; MIDI notes play Morphic synth / strike Plangent without input).
- Pattern length in quarter steps: `Engine::setPatternQuarters/getPatternQuarters/getPatternSteps` (`patQuarters`;
  `patLength` = columns = ceil). `stepFraction(col)` shortens the cut last step; `resyncToBeat` wraps on the fractional
  loop. Saved as "quarters" (only when not whole). Steps box: `NumberBox::setSnap (1, 0.25)` (Shift = quarters).
