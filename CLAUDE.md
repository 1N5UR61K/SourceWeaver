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
