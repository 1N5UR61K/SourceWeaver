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
- Grid columns = the pattern length clamped to 32..64 (any number, one per step; `SourceweaverEditor::fitGridToLength`,
  `setGridColumns (n, trim=false)`; saved "gridColumns" can be 33..64). Owner (17 Dec): whole steps only, no quarter steps.
- Row FX tag: `RowList::fxTagBounds/setFxRoute`. Mono for Pattern/Curve: `proc.isMonoTool()` + `src::keepOnePerColumn`.
- `third_party/recursive/core` modules synced from Recursive v1.0.7 (osc_shapes, modal_bank; Modal Bank not exposed yet).
  `wrp_shape` added (+ `r2_wrp_shape`, both appended at the end of `modDestinations()`); `vis::OscView` for Morphic.
- Recursive Mod: modulators in `modCardView` (in the card), matrix in `modView` (far-right column) or `pageView` (MATRIX button).
- Ported Recursive f36bb73 (synced Rate knob `note` in ModPanel; MIDI notes play Morphic synth / strike Plangent without input).
- The engine still supports quarter-step lengths (`setPatternQuarters`, `stepFraction`), but the UI only sets whole steps
  (owner dropped quarter steps, 17 Dec); not saved.

## Any module in any slot + user scales (19 Dec 2026, from Recursive v1.1 d13b511 / v1.2 0f8b158)
- `third_party/recursive/core/chain.*` = Recursive v1.1 (every slot owns one engine of each type; `driveAt[]`..`glitchAt[]`,
  `setType`, latency = slowest type x 5 = 560 @ 48k). `common/trigger.h` = v1.2 (Scales 40 entries, User 1/2 = 38/39,
  `fromMask`, `get` returns by value).
- Param ids: slot k holding another type = `s<k+1>_<id>` (`params::slotParamId/baseParamId/typeOfParam`), Recursive 2 puts
  `r2_` in front (`r2_s1_wrp_algo`). Added after the modulators; their mod targets appended at the END of `modDestinations()`
  (unit 1 slots, then r2_). `sed_bpm/sed_sync`, `_on/_mix` are per unit/slot, never copied.
- Processor: `recursiveTypes[unit][slot]`, `get/setRecursiveTypes`, `setRecursiveType`, `typesVersion`; state "types"/"types2"
  (missing = 0..4). `UnitRaw::slot[sl][type]` maps plain id -> raw (built in the constructor), `applyRecursiveParams(..., types, mod)`
  fills each slot's engine (old and new while swapping). Wavetables per unit and slot (`wtIndex`, `wavetableKey(unit, slot)`:
  Morphic's own slot keeps "wavetablePath"/"wavetablePath2", others "_s<N>").
- UI: `Card::showTypeMenu` (click the name), `Rack::setSlotType`; the Rack timer re-selects the slot when its type changes so
  the page is rebuilt. `ModulePage(proc, slot, unit)` has `type`; controls keep plain ids in `Control::id`. ModPanel
  `buildTargetMenu` groups by unit, Main / Module mix / slot by position, rebuilt on `typesVersion` or order changes.
- User scales: global `usr1_notes` / `usr2_notes` (AudioParameterInt 0..4095, shared by both units: also put in unit 1's
  `UnitRaw::raw`), resolved in `applyRecursiveParams` (`scaleOf`). `ScaleKeys` (RecursiveUI.cpp) in a CallOutBox from the
  page's "Notes" button (`placeScaleNotes`). No undo (Sourceweaver has no undo for Recursive knobs).
- Recursive v1.3 (106c610) ported: `osc_shapes.h` (FM Stack/Bell/Duo = 15..17, `oscIsFm`, `fmLawFromKnob`), `warps_module.cpp`,
  `wrp_carrier` appended, `params::morphicTip`, metamorphActive keeps Algorithm for FM waves, OscView `fmLaw`, Algorithm
  relabel in ModulePage timer, Step Mod Random (`rndBtn`/`rndAlgo`). Skipped: sampler clock / TempoBox / Play button.
- Recursive v1.4 (df278f6) ported: `osc_shapes.h` alt knob (`OscVoice::alt`, `oscHasAltKnob`, `pdTypeFromKnob`), warps `alt_`
  smoother + Timbre fold crossfade, `params::carrierMenuOrder()` (wave combo linked by item id via `Control::aP`), per-wave
  Algorithm labels/tips, OscView `alt`. Skipped: Play button colours, TempoBox steps (Recursive-only).
- Recursive v1.5 (30de4fd) ported: filter.* (resonanceCurve, ADSR + OnsetTrigger), modulators.* (`tick(..., fromNote)`),
  params `flt_eatk/edec/esus/erel/eamt` (+ targets appended at the END of modDestinations: unit 1 home+clones, then r2_),
  follower names "Magma Follower ..." (ids unchanged), `mod<i>_retrig` (default off) + `Modulation::run(len, clock, noteOn,
  restart, paused)`, ModPanel "Note retrig" toggle, Magma accent 0xffff7326, ModulePage `groupBoxes` headings for Magma.
