// Recursive inside Sourceweaver: the five modules of the owner's Recursive plugin (Erosion, Magma, Morphic,
// Plangent, Sediment) run after the sequencer when they are switched on from the void next to the grid.
// The audio input is their sidechain; the sequencer's MIDI notes (and incoming notes) play them.
#include "PluginProcessor.h"

using mmfx::Chain;

namespace
{
float getF (juce::AudioProcessorValueTreeState& s, const char* id) { return s.getRawParameterValue (id)->load(); }
int   getI (juce::AudioProcessorValueTreeState& s, const char* id) { return juce::roundToInt (s.getRawParameterValue (id)->load()); }
bool  getB (juce::AudioProcessorValueTreeState& s, const char* id) { return s.getRawParameterValue (id)->load() > 0.5f; }
} // namespace

void SourceweaverProcessor::setRecursiveOn (bool on)
{
    if (on && ! recursiveOn.load()) chain.reset();   // start clean (no old tails)
    recursiveOn.store (on);
    setLatencySamples (on ? chain.latency() : 0);
    sendChangeMessage();
}

std::array<int, Chain::kSlots> SourceweaverProcessor::getRecursiveOrder() const
{
    std::array<int, Chain::kSlots> o {};
    for (int i = 0; i < Chain::kSlots; ++i) o[(size_t) i] = recursiveOrder[(size_t) i].load();
    return o;
}

void SourceweaverProcessor::setRecursiveOrder (const std::array<int, Chain::kSlots>& order)
{
    bool seen[Chain::kSlots] = {};
    for (int v : order)
    {
        if (v < 0 || v >= Chain::kSlots || seen[v]) return;   // must hold every module once
        seen[v] = true;
    }
    for (int i = 0; i < Chain::kSlots; ++i) recursiveOrder[(size_t) i].store (order[(size_t) i]);
    sendChangeMessage();
}

void SourceweaverProcessor::resetRecursive()
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            r->setValueNotifyingHost (r->getDefaultValue());
    setRecursiveOrder (Chain::defaultOrder());
}

juce::ValueTree SourceweaverProcessor::recursiveToTree() const
{
    juce::ValueTree t ("Recursive");
    t.setProperty ("on", recursiveOn.load(), nullptr);
    juce::StringArray o;
    for (int v : getRecursiveOrder()) o.add (juce::String (v));
    t.setProperty ("order", o.joinIntoString (","), nullptr);
    t.appendChild (const_cast<juce::AudioProcessorValueTreeState&> (apvts).copyState(), nullptr);
    return t;
}

void SourceweaverProcessor::loadRecursive (const juce::ValueTree& t)
{
    if (! t.isValid())
    {
        resetRecursive();
        setRecursiveOn (false);
        return;
    }
    const auto state = t.getChildWithName (apvts.state.getType());
    if (state.isValid()) apvts.replaceState (state);
    juce::StringArray o;
    o.addTokens (t.getProperty ("order", "0,1,2,3,4").toString(), ",", "");
    if (o.size() == Chain::kSlots)
    {
        std::array<int, Chain::kSlots> order {};
        for (int i = 0; i < Chain::kSlots; ++i) order[(size_t) i] = o[i].getIntValue();
        setRecursiveOrder (order);
    }
    setRecursiveOn ((bool) t.getProperty ("on", false));
}

//==============================================================================
// Audio thread
//==============================================================================
void SourceweaverProcessor::applyRecursiveParams (juce::AudioProcessorValueTreeState& s, mmfx::Chain& chain,
                                                  const std::array<int, Chain::kSlots>& order) noexcept
{
    chain.inputGainDb = getF (s, "in_gain");
    chain.outputGainDb = getF (s, "out_gain");
    for (int m = 0; m < Chain::kSlots; ++m)
    {
        static const char* on[] = { "drv_on", "flt_on", "wrp_on", "rng_on", "sed_on" };
        static const char* mix[] = { "drv_mix", "flt_mix", "wrp_mix", "rng_mix", "sed_mix" };
        chain.slot[m].enabled = getB (s, on[m]);
        chain.slot[m].mix = getF (s, mix[m]);
    }
    auto& d = chain.drive.params;
    d.algo = getI (s, "drv_algo");
    d.driveDb = getF (s, "drv_drive");
    d.character = getF (s, "drv_char");
    d.tone = getF (s, "drv_tone");
    d.outputDb = getF (s, "drv_out");

    auto& f = chain.filter.params;
    f.model = getI (s, "flt_model");
    f.mode = getI (s, "flt_mode");
    f.cutoffHz = getF (s, "flt_cutoff");
    f.resonance = getF (s, "flt_res");
    f.drive = getF (s, "flt_drive");
    f.envAmount = getF (s, "flt_env");
    f.envThresholdDb = getF (s, "flt_thresh");
    f.envReleaseMs = getF (s, "flt_release");

    auto& w = chain.warps.params;
    w.carrier = getI (s, "wrp_carrier");
    w.algorithm = getF (s, "wrp_algo");
    w.timbre = getF (s, "wrp_timbre");
    w.pitch = getF (s, "wrp_pitch");
    w.inputDrive = getF (s, "wrp_level");
    w.carrierDrive = getF (s, "wrp_sclevel");
    w.followMidi = getB (s, "wrp_midi");
    w.mode = getI (s, "wrp_mode");
    w.attackMs = getF (s, "wrp_atk");
    w.releaseMs = getF (s, "wrp_rel");
    w.noteMode = getI (s, "wrp_notes");
    w.scale = getI (s, "wrp_scale");
    w.octaves = getI (s, "wrp_range");
    w.variation = getF (s, "wrp_nvar");
    w.trigThresholdDb = getF (s, "wrp_tthr");
    w.trigSensitivity = getF (s, "wrp_tsens");
    w.trigHoldMs = getF (s, "wrp_thold");

    auto& r = chain.rings.params;
    r.model = getI (s, "rng_model");
    const int polys[] = { 1, 2, 4 };
    r.polyphony = polys[juce::jlimit (0, 2, getI (s, "rng_poly"))];
    r.exciter = getI (s, "rng_exciter");
    r.structure = getF (s, "rng_struct");
    r.brightness = getF (s, "rng_bright");
    r.damping = getF (s, "rng_damp");
    r.position = getF (s, "rng_pos");
    r.pitch = getF (s, "rng_pitch");
    r.inputGain = getF (s, "rng_in");
    r.followMidi = getB (s, "rng_midi");
    r.trigger = getI (s, "rng_trig");
    r.noteMode = getI (s, "rng_notes");
    r.scale = getI (s, "rng_scale");
    r.octaves = getI (s, "rng_range");
    r.variation = getF (s, "rng_nvar");
    r.trigThresholdDb = getF (s, "rng_tthr");
    r.trigSensitivity = getF (s, "rng_tsens");
    r.trigHoldMs = getF (s, "rng_thold");

    auto& g = chain.glitch.params;
    g.style = getI (s, "sed_style");
    const int subs[] = { 6, 8, 12, 16, 24, 32 };
    g.subdivision = subs[juce::jlimit (0, 5, getI (s, "sed_subdiv"))];
    g.maxPhraseBars = getI (s, "sed_phrase");
    g.maxRepeats = getI (s, "sed_repeats");
    g.stutterChance = getF (s, "sed_stutter");
    g.stutterArea = getF (s, "sed_area");
    g.straight = getF (s, "sed_straight");
    g.rollSpeed = getF (s, "sed_speed");
    g.activity = getF (s, "sed_activity");
    g.gate = std::max (0.05f, getF (s, "sed_gate"));
    g.fadeMs = getF (s, "sed_fade");
    g.ampVar = getF (s, "sed_ampvar");
    g.panSpread = getF (s, "sed_pan");
    g.pitch = getF (s, "sed_pitch");
    g.crush = getF (s, "sed_crush");
    g.comb = getF (s, "sed_comb");
    chain.setOrder (order);
}

void SourceweaverProcessor::pullRecursiveParams() noexcept
{
    applyRecursiveParams (apvts, chain, getRecursiveOrder());
    fxFreeBpm = getF (apvts, "sed_bpm");
    fxForceFree = getI (apvts, "sed_sync") == 1;
}

void SourceweaverProcessor::fxMidi (const juce::MidiMessage& m) noexcept
{
    if (m.isNoteOn())
    {
        const int n = m.getNoteNumber();
        if (! fxHeld[(size_t) n]) { fxHeld[(size_t) n] = true; ++fxNotesHeld; }
        fxLastNote = (float) n;
        fxMidiSeen = true;
        fxNoteOn = true;
    }
    else if (m.isNoteOff())
    {
        const int n = m.getNoteNumber();
        if (fxHeld[(size_t) n]) { fxHeld[(size_t) n] = false; --fxNotesHeld; }
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        fxHeld.fill (false);
        fxNotesHeld = 0;
    }
}

void SourceweaverProcessor::processRecursive (juce::AudioBuffer<float>& buffer, int n, const src::HostPosition& hp) noexcept
{
    pullRecursiveParams();

    // Musical context: the tempo Sourceweaver is playing at, and where it is (the DAW's position, or our own count).
    const double sr = takeRate > 0 ? takeRate : 48000.0;
    const bool running = engine.isRunning();
    const double bpm = (double) engine.getEffectiveTempo();
    if (running && ! fxWasRunning) fxPpq = 0.0;
    fxWasRunning = running;

    mmfx::ProcessContext ctx;
    ctx.noteOn = fxNoteOn;
    ctx.gate = fxNotesHeld > 0;
    ctx.note = fxLastNote;
    ctx.midiActive = fxMidiSeen;
    fxNoteOn = false;
    hostHasTempo.store (hp.valid);
    if (hp.valid) hostBpm.store ((float) hp.bpm);
    if (fxForceFree)
    {
        ctx.bpm = fxFreeBpm;
        ctx.playing = false;
    }
    else
    {
        ctx.bpm = bpm;
        ctx.playing = running;
        ctx.ppq = (hp.valid && hp.playing) ? hp.ppq : fxPpq;
    }
    activeBpm.store ((float) ctx.bpm);
    if (running) fxPpq += (double) n * bpm / (60.0 * sr);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    const int inLen = (int) inputCopy[0].size();
    for (int off = 0; off < n; off += fxMaxBlock)
    {
        const int len = juce::jmin (fxMaxBlock, n - off);
        float* l = L + off;
        float* r = R != nullptr ? R + off : fxScratch.data();
        if (R == nullptr) std::copy (l, l + len, fxScratch.begin());
        mmfx::ProcessContext c = ctx;
        if (off > 0) c.noteOn = false;
        c.ppq = ctx.ppq + (double) off / sr * ctx.bpm / 60.0;
        if (off + len <= inLen)
        {
            c.sideL = inputCopy[0].data() + off;   // the audio input: Morphic's Sidechain carrier
            c.sideR = inputCopy[1].data() + off;
        }
        chain.process (l, r, len, c);
        if (R == nullptr) for (int i = 0; i < len; ++i) l[i] = 0.5f * (l[i] + r[i]);
    }
}
