// Recursive's parameters inside Sourceweaver: the same IDs, ranges and defaults as the Recursive plugin
// (copied from its PluginProcessor.cpp, v1.0), without its sampler and resampler: the five modules,
// the 4 modulators and the 32-row mod matrix.
#include "RecursiveParams.h"
#include "chain.h"
#include "common/trigger.h"
#include "mod/modulators.h"
using APF = juce::AudioParameterFloat;
using APB = juce::AudioParameterBool;
using APC = juce::AudioParameterChoice;
using Range = juce::NormalisableRange<float>;
using mmfx::Chain;

namespace {
juce::String noteName(float v) {
  return juce::MidiMessage::getMidiNoteName(juce::roundToInt(v), true, true, 3);
}
juce::String percent(float v) { return juce::String(juce::roundToInt(v * 100.0f)) + "%"; }
juce::String db(float v) { return juce::String(v, 1) + " dB"; }
// From the core tables (append-only, so saved projects keep their choice).
juce::StringArray scaleNames() {
  juce::StringArray s;
  for (int i = 0; i < mmfx::Scales::count(); ++i) s.add(mmfx::Scales::name(i));
  return s;
}
juce::StringArray noteModeNames() {
  juce::StringArray s;
  for (int i = 0; i < mmfx::ScaleWalker::MODE_COUNT; ++i) s.add(mmfx::ScaleWalker::modeName(i));
  return s;
}
}  // namespace

juce::AudioProcessorValueTreeState::ParameterLayout params::createLayout() {
  std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;
  auto attr = [](std::function<juce::String(float)> f) {
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction(
        [f](float v, int) { return f(v); });
  };
  // Recursive 2 (Dec 2026): the same knobs again with "r2_" in front of every ID, "R2 " in front of every name.
  // Any module in any slot (Recursive v1.1): spfx / snpfx = "s2_" / "Slot 2 " for a slot's copy of another type.
  juce::String pfx, npfx, spfx, snpfx;
  auto pid = [&](const juce::String& id) { return juce::ParameterID { pfx + spfx + id, 1 }; };
  auto pnm = [&](const juce::String& name) { return npfx + snpfx + name; };
  auto pct = [&](const juce::String& id, const juce::String& name, float def, float lo = 0.0f, float hi = 1.0f) {
    p.push_back(std::make_unique<APF>(pid(id), pnm(name), Range(lo, hi, 0.0001f), def,
                                      attr([](float v) { return percent(v); })));
  };
  auto dbp = [&](const juce::String& id, const juce::String& name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(pid(id), pnm(name), Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return db(v); })));
  };
  auto note = [&](const juce::String& id, const juce::String& name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(pid(id), pnm(name), Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return noteName(v); })));
  };
  auto choice = [&](const juce::String& id, const juce::String& name, juce::StringArray items, int def) {
    p.push_back(std::make_unique<APC>(pid(id), pnm(name), items, def));
  };
  auto toggle = [&](const juce::String& id, const juce::String& name, bool def) {
    p.push_back(std::make_unique<APB>(pid(id), pnm(name), def));
  };
  auto msKnob = [&](const juce::String& id, const juce::String& name, float lo, float hi, float centre, float def) {
    Range r(lo, hi, 0.1f);
    r.setSkewForCentre(centre);
    p.push_back(std::make_unique<APF>(pid(id), pnm(name), r, def,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  };
  auto holdMs = [&](const juce::String& id, const juce::String& name) { msKnob(id, name, 10.0f, 1000.0f, 120.0f, 60.0f); };

  // onlyType < 0: the unit's own knobs (globals, slots, every type in its home slot);
  // else that type's knobs only (with spfx / snpfx set for the slot's copy).
  auto addModules = [&] (int onlyType) {
  auto want = [onlyType](int t) { return onlyType < 0 || onlyType == t; };
  if (onlyType < 0) {
  // Global
  dbp("in_gain", "Input Gain", -24.0f, 24.0f, 0.0f);
  dbp("out_gain", "Output Gain", -24.0f, 24.0f, 0.0f);

  // Slots: on/off + mix
  const bool defOn[] = { false, false, false, false, false };  // v1.0: everything starts off
  const float defMix[] = { 1.0f, 1.0f, 0.5f, 0.5f, 0.4f };
  for (int m = 0; m < Chain::kSlots; ++m) {
    juce::String pre = params::slotPrefix(m);
    juce::String nm = Chain::moduleName(m);
    p.push_back(std::make_unique<APB>(pid(pre + "_on"), pnm(nm + " On"), defOn[m]));
    p.push_back(std::make_unique<APF>(pid(pre + "_mix"), pnm(nm + " Mix"),
                                      Range(0.0f, 1.0f, 0.0001f), defMix[m],
                                      attr([](float v) { return percent(v); })));
  }
  }

  if (want(0)) {
  // Erosion (drive)
  choice("drv_algo", "Erosion Type", { "Tube", "Tape", "Hard Clip", "Wavefold", "Bitcrush", "Decimate" }, 0);
  dbp("drv_drive", "Erosion Drive", 0.0f, 36.0f, 9.0f);
  pct("drv_char", "Erosion Character", 0.3f);
  pct("drv_tone", "Erosion Tone", 1.0f);
  dbp("drv_out", "Erosion Output", -24.0f, 12.0f, 0.0f);
  pct("drv_env", "Erosion Env Amount", 0.0f, -1.0f, 1.0f);
  dbp("drv_thresh", "Erosion Env Threshold", -60.0f, 0.0f, -40.0f);
  msKnob("drv_release", "Erosion Env Release", 5.0f, 1000.0f, 120.0f, 120.0f);

  }
  if (want(1)) {
  // Magma (filter)
  choice("flt_model", "Magma Model", { "MS-20", "Polivoks", "Ladder", "Diode", "Comb" }, 0);
  choice("flt_mode", "Magma Mode", { "Low-pass", "Band-pass", "High-pass", "Notch" }, 0);
  {
    Range r(20.0f, 20000.0f, 0.01f);
    r.setSkewForCentre(632.0f);
    p.push_back(std::make_unique<APF>(pid("flt_cutoff"), pnm("Magma Cutoff"), r, 8000.0f,
        attr([](float v) { return v < 1000.0f ? juce::String(juce::roundToInt(v)) + " Hz"
                                              : juce::String(v / 1000.0f, 2) + " kHz"; })));
  }
  pct("flt_res", "Magma Resonance", 0.2f);
  pct("flt_drive", "Magma Drive", 0.2f);
  pct("flt_env", "Magma Follower Amount", 0.0f, -1.0f, 1.0f);
  dbp("flt_thresh", "Magma Follower Threshold", -60.0f, 0.0f, -40.0f);
  {
    Range r(5.0f, 1000.0f, 0.1f);
    r.setSkewForCentre(120.0f);
    p.push_back(std::make_unique<APF>(pid("flt_release"), pnm("Magma Follower Release"), r, 120.0f,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  }
  {  // Recursive v1.5: ADSR on the cutoff (MIDI notes, or audio hits when no MIDI has come in)
    auto ms = attr([](float v) { return v < 10.0f ? juce::String(v, 1) + " ms" : v < 1000.0f ? juce::String(juce::roundToInt(v)) + " ms"
                                                                                 : juce::String(v / 1000.0f, 2) + " s"; });
    Range a(0.5f, 5000.0f, 0.01f); a.setSkewForCentre(40.0f);
    p.push_back(std::make_unique<APF>(pid("flt_eatk"), pnm("Magma ADSR Attack"), a, 3.0f, ms));
    Range d(2.0f, 5000.0f, 0.1f); d.setSkewForCentre(300.0f);
    p.push_back(std::make_unique<APF>(pid("flt_edec"), pnm("Magma ADSR Decay"), d, 250.0f, ms));
    pct("flt_esus", "Magma ADSR Sustain", 0.0f);
    p.push_back(std::make_unique<APF>(pid("flt_erel"), pnm("Magma ADSR Release"), d, 150.0f, ms));
    pct("flt_eamt", "Magma ADSR Amount", 0.0f, -1.0f, 1.0f);
  }

  }
  if (want(2)) {
  // Morphic (cross-modulation, Warps DSP)
  choice("wrp_carrier", "Morphic Carrier", { "Sine", "Triangle", "Saw", "Sidechain", "Square", "Wavetable",
                                                   "Supersaw", "FM", "Sync", "Fold", "Formant", "Harmonics", "Chord", "Noise", "Phase Dist",
                                                   "FM Stack", "FM Bell", "FM Duo" }, 0);
  pct("wrp_shape", "Morphic Wave Shape", 0.5f);
  pct("wrp_pw", "Morphic Pulse Width", 0.5f, 0.05f, 0.95f);
  pct("wrp_wtpos", "Morphic Wavetable Position", 0.0f);
  pct("wrp_algo", "Morphic Algorithm", 0.3f);
  pct("wrp_timbre", "Morphic Timbre", 0.5f);
  note("wrp_pitch", "Morphic Pitch", 24.0f, 96.0f, 48.0f);
  pct("wrp_level", "Morphic Input Level", 0.6f);
  pct("wrp_sclevel", "Morphic Sidechain Level", 0.6f);
  toggle("wrp_midi", "Morphic MIDI Pitch", true);
  choice("wrp_mode", "Morphic Mode", { "Cross-mod", "Synth", "Cross-mod + Synth" }, 0);
  msKnob("wrp_atk", "Morphic Synth Attack", 0.5f, 500.0f, 20.0f, 5.0f);
  msKnob("wrp_rel", "Morphic Synth Release", 5.0f, 2000.0f, 200.0f, 150.0f);
  choice("wrp_notes", "Morphic Notes", noteModeNames(), 0);
  pct("wrp_nvar", "Morphic Pattern", 0.5f);
  choice("wrp_scale", "Morphic Scale", scaleNames(), 3);
  p.push_back(std::make_unique<APF>(pid("wrp_range"), pnm("Morphic Note Range"),
      Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
  dbp("wrp_tthr", "Morphic Threshold", -60.0f, 0.0f, -30.0f);
  pct("wrp_tsens", "Morphic Trigger Sensitivity", 0.5f);
  holdMs("wrp_thold", "Morphic Trigger Hold");

  }
  if (want(3)) {
  // Plangent (resonator, Rings DSP)
  choice("rng_model", "Plangent Model", { "Modal", "Sympathetic Strings", "String", "FM Voice",
                                       "Sympathetic Quantized", "String + Reverb" }, 0);
  choice("rng_poly", "Plangent Polyphony", { "1", "2", "4" }, 0);
  choice("rng_exciter", "Plangent Exciter", { "Audio Input", "Internal (MIDI)" }, 0);
  pct("rng_struct", "Plangent Structure", 0.4f);
  pct("rng_bright", "Plangent Brightness", 0.5f);
  pct("rng_damp", "Plangent Damping", 0.6f);
  pct("rng_pos", "Plangent Position", 0.3f);
  note("rng_pitch", "Plangent Pitch", 24.0f, 84.0f, 48.0f);
  pct("rng_in", "Plangent Input Gain", 0.5f);
  toggle("rng_midi", "Plangent MIDI Pitch", true);
  choice("rng_trig", "Plangent Played By", { "MIDI", "Audio", "MIDI + Audio" }, 0);
  choice("rng_notes", "Plangent Notes", noteModeNames(), 0);
  pct("rng_nvar", "Plangent Pattern", 0.5f);
  choice("rng_scale", "Plangent Scale", scaleNames(), 3);
  p.push_back(std::make_unique<APF>(pid("rng_range"), pnm("Plangent Note Range"),
      Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
  dbp("rng_tthr", "Plangent Trigger Threshold", -60.0f, 0.0f, -30.0f);
  pct("rng_tsens", "Plangent Trigger Sensitivity", 0.5f);
  holdMs("rng_thold", "Plangent Trigger Hold");

  }
  if (want(4)) {
  // Sediment (glitch slicer)
  auto num = [&](const juce::String& id, const juce::String& name, float lo, float hi, float def, float step, const char* suffix) {
    juce::String suf(suffix);
    p.push_back(std::make_unique<APF>(pid(id), pnm(name), Range(lo, hi, step), def,
        attr([suf, step](float v) { return (step >= 1.0f ? juce::String(juce::roundToInt(v)) : juce::String(v, 1)) + suf; })));
  };
  choice("sed_style", "Sediment Style", { "Stutter", "Warp", "Pusher" }, 0);
  choice("sed_subdiv", "Sediment Subdivision", { "6", "8", "12", "16", "24", "32" }, 3);
  num("sed_phrase", "Sediment Max Phrase", 1.0f, 8.0f, 4.0f, 1.0f, " bars");
  num("sed_repeats", "Sediment Repeats", 1.0f, 5.0f, 2.0f, 1.0f, "x");
  pct("sed_stutter", "Sediment Stutter", 0.8f);
  pct("sed_area", "Sediment Stutter Area", 0.5f);
  pct("sed_straight", "Sediment Straight", 0.3f);
  p.push_back(std::make_unique<APF>(pid("sed_speed"), pnm("Sediment Roll Speed"),
      Range(0.5f, 0.99f, 0.001f), 0.9f, attr([](float v) { return juce::String(juce::roundToInt((v - 0.5f) / 0.49f * 100.0f)) + "%"; })));
  pct("sed_activity", "Sediment Activity", 0.5f);
  pct("sed_gate", "Sediment Gate", 1.0f);
  num("sed_fade", "Sediment Fade", 0.0f, 20.0f, 2.0f, 0.1f, " ms");
  pct("sed_ampvar", "Sediment Volume Random", 0.0f);
  pct("sed_pan", "Sediment Pan Spread", 0.2f);
  p.push_back(std::make_unique<APF>(pid("sed_pitch"), pnm("Sediment Pitch"),
      Range(-24.0f, 24.0f, 0.01f), 0.0f,
      attr([](float v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " st"; })));
  pct("sed_crush", "Sediment Crush", 0.0f);
  pct("sed_comb", "Sediment Comb", 0.0f);
  if (onlyType < 0) {   // one Free BPM and Tempo mode per Recursive (shared by every Sediment in it)
    num("sed_bpm", "Sediment Free BPM", 40.0f, 240.0f, 120.0f, 0.1f, " bpm");
    choice("sed_sync", "Sediment Tempo", { "DAW", "Free" }, 0);
  }
  }
  };
  addModules(-1);
  pfx = "r2_"; npfx = "R2 ";
  addModules(-1);
  pfx = {}; npfx = {};

  // Modulators (4 slots).
  {
    juce::StringArray types, waves, models, notes;
    for (int i = 0; i < mmfx::Modulator::TYPE_COUNT; ++i) types.add(mmfx::Modulator::typeName(i));
    for (int i = 0; i < mmfx::Modulator::WAVE_COUNT; ++i) waves.add(mmfx::Modulator::waveName(i));
    for (int i = 0; i < mmfx::Modulator::kModels; ++i) models.add(mmfx::Modulator::modelName(i));
    for (int i = 0; i < mmfx::Modulator::kNotes; ++i) notes.add(mmfx::Modulator::noteName(i));
    for (int m = 0; m < params::kMods; ++m) {   // mod5..mod8 added Dec 2026 (older projects: Off)
      const juce::String pre = "mod" + juce::String(m + 1) + "_", nm = "Mod " + juce::String(m + 1) + " ";
      auto id = [&](const char* s) { return pre + s; };
      auto nmf = [&](const char* s) { return nm + s; };
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("type"), 1 }, nmf("Type"), types, 0));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("sync"), 1 }, nmf("Sync"), juce::StringArray { "Free", "Sync" }, 1));
      {
        Range r(0.01f, 40.0f, 0.001f);
        r.setSkewForCentre(1.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { id("rate"), 1 }, nmf("Rate"), r, 1.0f,
            attr([](float v) { return v < 1.0f ? juce::String(v, 2) + " Hz" : juce::String(v, 1) + " Hz"; })));
      }
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("note"), 1 }, nmf("Note"), notes, 6));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("wave"), 1 }, nmf("Waveform"), waves, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("shape"), 1 }, nmf("Shape"), Range(0.0f, 1.0f, 0.0001f), 0.5f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("phase"), 1 }, nmf("Phase"), Range(0.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return juce::String(juce::roundToInt(v * 360.0f)) + juce::String(juce::CharPointer_UTF8("\xc2\xb0")); })));
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("rndph"), 1 }, nmf("Random Phase"), false));
      // Recursive v1.5: MIDI notes restart the cycle only when this is on (off = runs on, free or in tempo).
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("retrig"), 1 }, nmf("Note Retrigger"), false));
      // Unipolar (off: pushes the knob one way) / Bipolar (on: swings both ways around it), as in Recursive v1.0.2.
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("bip"), 1 }, nmf("Bipolar"), false));
      {
        Range a(0.1f, 1000.0f, 0.01f); a.setSkewForCentre(30.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { id("atk"), 1 }, nmf("Attack"), a, 10.0f,
            attr([](float v) { return v < 10.0f ? juce::String(v, 1) + " ms" : juce::String(juce::roundToInt(v)) + " ms"; })));
        Range rl(1.0f, 5000.0f, 0.1f); rl.setSkewForCentre(300.0f);
        p.push_back(std::make_unique<APF>(juce::ParameterID { id("rel"), 1 }, nmf("Release"), rl, 200.0f,
            attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
      }
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("thresh"), 1 }, nmf("Threshold"), Range(-60.0f, 0.0f, 0.01f), -50.0f,
                                        attr([](float v) { return db(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("gain"), 1 }, nmf("Gain"), Range(-24.0f, 24.0f, 0.01f), 0.0f,
                                        attr([](float v) { return db(v); })));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("model"), 1 }, nmf("Model"), models, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("speed"), 1 }, nmf("Speed"), Range(0.0f, 1.0f, 0.0001f), 0.5f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("curve"), 1 }, nmf("Curve"), Range(-1.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("skew"), 1 }, nmf("Skew"), Range(-1.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("oneshot"), 1 }, nmf("Mode"), juce::StringArray { "Loop", "One-Shot" }, 0));
      p.push_back(std::make_unique<APB>(juce::ParameterID { id("snap"), 1 }, nmf("Snap to Grid"), true));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("grid"), 1 }, nmf("Grid"), juce::StringArray { "2", "4", "8", "16", "32" }, 2));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("steps"), 1 }, nmf("Steps"), Range(1.0f, 32.0f, 1.0f), 16.0f,
                                        attr([](float v) { return juce::String(juce::roundToInt(v)); })));
      p.push_back(std::make_unique<APC>(juce::ParameterID { id("slope"), 1 }, nmf("Slope"),
                                        juce::StringArray { "No Slope", "Rising Edges", "Falling Edges", "All Edges" }, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("slamt"), 1 }, nmf("Slope Amount"), Range(0.0f, 1.0f, 0.0001f), 0.3f,
                                        attr([](float v) { return percent(v); })));
      p.push_back(std::make_unique<APF>(juce::ParameterID { id("macro"), 1 }, nmf("Macro"), Range(0.0f, 1.0f, 0.0001f), 0.0f,
                                        attr([](float v) { return percent(v); })));
    }
  }
  // Dec 2026 (Recursive v1.1): every slot can hold any module type: a full copy of each other type's
  // knobs per slot ("s2_wrp_algo" = slot 2's Morphic), for both Recursives.
  for (int unit = 0; unit < 2; ++unit) {
    pfx = unit == 1 ? "r2_" : ""; npfx = unit == 1 ? "R2 " : "";
    for (int sl = 0; sl < Chain::kSlots; ++sl)
      for (int t = 0; t < Chain::kSlots; ++t)
        if (t != sl) {
          spfx = "s" + juce::String(sl + 1) + "_";
          snpfx = "Slot " + juce::String(sl + 1) + " ";
          addModules(t);
        }
  }
  pfx = {}; npfx = {}; spfx = {}; snpfx = {};
  // Dec 2026 (Recursive v1.2): the notes of the two user scales (bit k = k semitones above the root),
  // shared by every Morphic and Plangent in both Recursives. Edited with the keyboard next to the Scale menu.
  p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "usr1_notes", 1 }, "User Scale 1 Notes", 0, 4095,
                                                        mmfx::Scales::kUser1Default));
  p.push_back(std::make_unique<juce::AudioParameterInt>(juce::ParameterID { "usr2_notes", 1 }, "User Scale 2 Notes", 0, 4095,
                                                        mmfx::Scales::kUser2Default));
  // Mod matrix (32 rows; v0.9 had 8). The target list is params::modDestinations() (append-only).
  {
    juce::StringArray dests { "None" };
    for (const auto& d : params::modDestinations()) {
      juce::String name = d;
      for (auto& prm : p)
        if (prm->getParameterID() == d) { name = prm->getName(64); break; }
      dests.add(name);
    }
    juce::StringArray sources { "None" };  // append-only: a row stores the slot number
    for (int m = 0; m < params::kMods; ++m) sources.add("Mod " + juce::String(m + 1));
    for (int r = 0; r < params::kModRows; ++r) {
      const juce::String pre = "mm" + juce::String(r + 1) + "_", nm = "Matrix " + juce::String(r + 1) + " ";
      p.push_back(std::make_unique<APC>(juce::ParameterID { pre + "src", 1 }, nm + "Source", sources, 0));
      p.push_back(std::make_unique<APC>(juce::ParameterID { pre + "dst", 1 }, nm + "Target", dests, 0));
      p.push_back(std::make_unique<APF>(juce::ParameterID { pre + "amt", 1 }, nm + "Amount", Range(-1.0f, 1.0f, 0.0001f), 0.5f,
                                        attr([](float v) { return percent(v); })));
    }
  }

  return { p.begin(), p.end() };
}
