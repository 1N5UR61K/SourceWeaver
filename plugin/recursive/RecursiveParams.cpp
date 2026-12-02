// Recursive's parameters inside Sourceweaver: the same IDs, ranges and defaults as the Recursive plugin
// (copied from its PluginProcessor.cpp), without its sampler and resampler.
#include "RecursiveParams.h"
#include "chain.h"
#include "common/trigger.h"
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
  auto pct = [&](const char* id, const char* name, float def, float lo = 0.0f, float hi = 1.0f) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.0001f), def,
                                      attr([](float v) { return percent(v); })));
  };
  auto dbp = [&](const char* id, const char* name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return db(v); })));
  };
  auto note = [&](const char* id, const char* name, float lo, float hi, float def) {
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, 0.01f), def,
                                      attr([](float v) { return noteName(v); })));
  };
  auto choice = [&](const char* id, const char* name, juce::StringArray items, int def) {
    p.push_back(std::make_unique<APC>(juce::ParameterID { id, 1 }, name, items, def));
  };
  auto toggle = [&](const char* id, const char* name, bool def) {
    p.push_back(std::make_unique<APB>(juce::ParameterID { id, 1 }, name, def));
  };
  auto msKnob = [&](const char* id, const char* name, float lo, float hi, float centre, float def) {
    Range r(lo, hi, 0.1f);
    r.setSkewForCentre(centre);
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, r, def,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  };
  auto holdMs = [&](const char* id, const char* name) { msKnob(id, name, 10.0f, 1000.0f, 120.0f, 60.0f); };

  // Global
  dbp("in_gain", "Input Gain", -24.0f, 24.0f, 0.0f);
  dbp("out_gain", "Output Gain", -24.0f, 24.0f, 0.0f);

  // Slots: on/off + mix
  const bool defOn[] = { true, true, false, false, true };
  const float defMix[] = { 1.0f, 1.0f, 0.5f, 0.5f, 0.4f };
  for (int m = 0; m < Chain::kSlots; ++m) {
    juce::String pre = params::slotPrefix(m);
    juce::String nm = Chain::moduleName(m);
    p.push_back(std::make_unique<APB>(juce::ParameterID { pre + "_on", 1 }, nm + " On", defOn[m]));
    p.push_back(std::make_unique<APF>(juce::ParameterID { pre + "_mix", 1 }, nm + " Mix",
                                      Range(0.0f, 1.0f, 0.0001f), defMix[m],
                                      attr([](float v) { return percent(v); })));
  }

  // Erosion (drive)
  choice("drv_algo", "Erosion Type", { "Tube", "Tape", "Hard Clip", "Wavefold", "Bitcrush", "Decimate" }, 0);
  dbp("drv_drive", "Erosion Drive", 0.0f, 36.0f, 9.0f);
  pct("drv_char", "Erosion Character", 0.3f);
  pct("drv_tone", "Erosion Tone", 1.0f);
  dbp("drv_out", "Erosion Output", -24.0f, 12.0f, 0.0f);

  // Magma (filter)
  choice("flt_model", "Magma Model", { "MS-20", "Polivoks", "Ladder", "Diode", "Comb" }, 0);
  choice("flt_mode", "Magma Mode", { "Low-pass", "Band-pass", "High-pass", "Notch" }, 0);
  {
    Range r(20.0f, 20000.0f, 0.01f);
    r.setSkewForCentre(632.0f);
    p.push_back(std::make_unique<APF>(juce::ParameterID { "flt_cutoff", 1 }, "Magma Cutoff", r, 8000.0f,
        attr([](float v) { return v < 1000.0f ? juce::String(juce::roundToInt(v)) + " Hz"
                                              : juce::String(v / 1000.0f, 2) + " kHz"; })));
  }
  pct("flt_res", "Magma Resonance", 0.2f);
  pct("flt_drive", "Magma Drive", 0.2f);
  pct("flt_env", "Magma Env Amount", 0.0f, -1.0f, 1.0f);
  dbp("flt_thresh", "Magma Env Threshold", -60.0f, 0.0f, -40.0f);
  {
    Range r(5.0f, 1000.0f, 0.1f);
    r.setSkewForCentre(120.0f);
    p.push_back(std::make_unique<APF>(juce::ParameterID { "flt_release", 1 }, "Magma Env Release", r, 120.0f,
        attr([](float v) { return juce::String(juce::roundToInt(v)) + " ms"; })));
  }

  // Morphic (cross-modulation, Warps DSP)
  choice("wrp_carrier", "Morphic Carrier", { "Sine", "Triangle", "Saw", "Sidechain" }, 0);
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
  p.push_back(std::make_unique<APF>(juce::ParameterID { "wrp_range", 1 }, "Morphic Note Range",
      Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
  dbp("wrp_tthr", "Morphic Threshold", -60.0f, 0.0f, -30.0f);
  pct("wrp_tsens", "Morphic Trigger Sensitivity", 0.5f);
  holdMs("wrp_thold", "Morphic Trigger Hold");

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
  p.push_back(std::make_unique<APF>(juce::ParameterID { "rng_range", 1 }, "Plangent Note Range",
      Range(1.0f, 3.0f, 1.0f), 1.0f, attr([](float v) { return juce::String(juce::roundToInt(v)) + " oct"; })));
  dbp("rng_tthr", "Plangent Trigger Threshold", -60.0f, 0.0f, -30.0f);
  pct("rng_tsens", "Plangent Trigger Sensitivity", 0.5f);
  holdMs("rng_thold", "Plangent Trigger Hold");

  // Sediment (glitch slicer)
  auto num = [&](const char* id, const char* name, float lo, float hi, float def, float step, const char* suffix) {
    juce::String suf(suffix);
    p.push_back(std::make_unique<APF>(juce::ParameterID { id, 1 }, name, Range(lo, hi, step), def,
        attr([suf, step](float v) { return (step >= 1.0f ? juce::String(juce::roundToInt(v)) : juce::String(v, 1)) + suf; })));
  };
  choice("sed_style", "Sediment Style", { "Stutter", "Warp", "Pusher" }, 0);
  choice("sed_subdiv", "Sediment Subdivision", { "6", "8", "12", "16", "24", "32" }, 3);
  num("sed_phrase", "Sediment Max Phrase", 1.0f, 8.0f, 4.0f, 1.0f, " bars");
  num("sed_repeats", "Sediment Repeats", 1.0f, 5.0f, 2.0f, 1.0f, "x");
  pct("sed_stutter", "Sediment Stutter", 0.8f);
  pct("sed_area", "Sediment Stutter Area", 0.5f);
  pct("sed_straight", "Sediment Straight", 0.3f);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "sed_speed", 1 }, "Sediment Roll Speed",
      Range(0.5f, 0.99f, 0.001f), 0.9f, attr([](float v) { return juce::String(juce::roundToInt((v - 0.5f) / 0.49f * 100.0f)) + "%"; })));
  pct("sed_activity", "Sediment Activity", 0.5f);
  pct("sed_gate", "Sediment Gate", 1.0f);
  num("sed_fade", "Sediment Fade", 0.0f, 20.0f, 2.0f, 0.1f, " ms");
  pct("sed_ampvar", "Sediment Volume Random", 0.0f);
  pct("sed_pan", "Sediment Pan Spread", 0.2f);
  p.push_back(std::make_unique<APF>(juce::ParameterID { "sed_pitch", 1 }, "Sediment Pitch",
      Range(-24.0f, 24.0f, 0.01f), 0.0f,
      attr([](float v) { return (v > 0 ? "+" : "") + juce::String(v, 1) + " st"; })));
  pct("sed_crush", "Sediment Crush", 0.0f);
  pct("sed_comb", "Sediment Comb", 0.0f);
  num("sed_bpm", "Sediment Free BPM", 40.0f, 240.0f, 120.0f, 0.1f, " bpm");
  choice("sed_sync", "Sediment Tempo", { "DAW", "Free" }, 0);


  return { p.begin(), p.end() };
}
