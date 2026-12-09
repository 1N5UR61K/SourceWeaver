// Recursive inside Sourceweaver: the five modules of the owner's Recursive plugin (Erosion, Magma, Morphic,
// Plangent, Sediment) run after the sequencer when they are switched on from the void next to the grid.
// The audio input is their sidechain; the sequencer's MIDI notes (and incoming notes) play them.
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <thread>

using mmfx::Chain;

namespace
{
float getRawF (juce::AudioProcessorValueTreeState& s, const char* id) { return s.getRawParameterValue (id)->load(); }
int   getI (juce::AudioProcessorValueTreeState& s, const char* id) { return juce::roundToInt (s.getRawParameterValue (id)->load()); }
bool  getB (juce::AudioProcessorValueTreeState& s, const char* id) { return s.getRawParameterValue (id)->load() > 0.5f; }
} // namespace

void SourceweaverProcessor::setRecursiveOn (bool on)
{
    if (on && ! recursiveOn.load()) { chain.reset(); modulation.reset(); }   // start clean (no old tails)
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
    apvts.state.removeChild (apvts.state.getChildWithName ("MODDATA"), nullptr);
    apvts.state.removeProperty ("wavetablePath", nullptr);
    modStateLoaded();
    loadWavetableFromState();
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
    if (state.isValid())
    {
        const bool hasPolarity = state.getChildWithProperty ("id", "mod1_bip").isValid();
        apvts.replaceState (state);
        // Projects from before the Unipolar / Bipolar switch: LFO and Random were always bipolar, the rest unipolar.
        if (! hasPolarity)
            for (int m = 0; m < kMods; ++m)
            {
                const int type = juce::roundToInt (apvts.getRawParameterValue (params::modId (m, "type"))->load());
                if (auto* b = apvts.getParameter (params::modId (m, "bip"))) b->setValueNotifyingHost (mmfx::Modulator::bipolar (type) ? 1.0f : 0.0f);
            }
    }
    modStateLoaded();
    loadWavetableFromState();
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
                                                  const std::array<int, Chain::kSlots>& order,
                                                  const recursive::Modulation* mod) noexcept
{
    // Knob values with the mod matrix applied (only float knobs can be targets).
    const bool modded = mod != nullptr && mod->active();
    auto getF = [&s, mod, modded] (const char* id)
    {
        auto* raw = s.getRawParameterValue (id);
        return modded ? mod->value (raw) : raw->load();
    };
    chain.inputGainDb = getF ("in_gain");
    chain.outputGainDb = getF ("out_gain");
    for (int m = 0; m < Chain::kSlots; ++m)
    {
        static const char* on[] = { "drv_on", "flt_on", "wrp_on", "rng_on", "sed_on" };
        static const char* mix[] = { "drv_mix", "flt_mix", "wrp_mix", "rng_mix", "sed_mix" };
        chain.slot[m].enabled = getB (s, on[m]);
        chain.slot[m].mix = getF (mix[m]);
    }
    auto& d = chain.drive.params;
    d.algo = getI (s, "drv_algo");
    d.driveDb = getF ("drv_drive");
    d.character = getF ("drv_char");
    d.tone = getF ("drv_tone");
    d.outputDb = getF ("drv_out");
    d.envAmount = getF ("drv_env");
    d.envThresholdDb = getF ("drv_thresh");
    d.envReleaseMs = getF ("drv_release");

    auto& f = chain.filter.params;
    f.model = getI (s, "flt_model");
    f.mode = getI (s, "flt_mode");
    f.cutoffHz = getF ("flt_cutoff");
    f.resonance = getF ("flt_res");
    f.drive = getF ("flt_drive");
    f.envAmount = getF ("flt_env");
    f.envThresholdDb = getF ("flt_thresh");
    f.envReleaseMs = getF ("flt_release");

    auto& w = chain.warps.params;
    w.carrier = getI (s, "wrp_carrier");
    w.algorithm = getF ("wrp_algo");
    w.timbre = getF ("wrp_timbre");
    w.pitch = getF ("wrp_pitch");
    w.inputDrive = getF ("wrp_level");
    w.carrierDrive = getF ("wrp_sclevel");
    w.followMidi = getB (s, "wrp_midi");
    w.mode = getI (s, "wrp_mode");
    w.attackMs = getF ("wrp_atk");
    w.releaseMs = getF ("wrp_rel");
    w.noteMode = getI (s, "wrp_notes");
    w.scale = getI (s, "wrp_scale");
    w.octaves = getI (s, "wrp_range");
    w.variation = getF ("wrp_nvar");
    w.trigThresholdDb = getF ("wrp_tthr");
    w.trigSensitivity = getF ("wrp_tsens");
    w.trigHoldMs = getF ("wrp_thold");
    w.pulseWidth = getF ("wrp_pw");
    w.wtPos = getF ("wrp_wtpos");

    auto& r = chain.rings.params;
    r.model = getI (s, "rng_model");
    const int polys[] = { 1, 2, 4 };
    r.polyphony = polys[juce::jlimit (0, 2, getI (s, "rng_poly"))];
    r.exciter = getI (s, "rng_exciter");
    r.structure = getF ("rng_struct");
    r.brightness = getF ("rng_bright");
    r.damping = getF ("rng_damp");
    r.position = getF ("rng_pos");
    r.pitch = getF ("rng_pitch");
    r.inputGain = getF ("rng_in");
    r.followMidi = getB (s, "rng_midi");
    r.trigger = getI (s, "rng_trig");
    r.noteMode = getI (s, "rng_notes");
    r.scale = getI (s, "rng_scale");
    r.octaves = getI (s, "rng_range");
    r.variation = getF ("rng_nvar");
    r.trigThresholdDb = getF ("rng_tthr");
    r.trigSensitivity = getF ("rng_tsens");
    r.trigHoldMs = getF ("rng_thold");

    auto& g = chain.glitch.params;
    g.style = getI (s, "sed_style");
    const int subs[] = { 6, 8, 12, 16, 24, 32 };
    g.subdivision = subs[juce::jlimit (0, 5, getI (s, "sed_subdiv"))];
    g.maxPhraseBars = getI (s, "sed_phrase");
    g.maxRepeats = getI (s, "sed_repeats");
    g.stutterChance = getF ("sed_stutter");
    g.stutterArea = getF ("sed_area");
    g.straight = getF ("sed_straight");
    g.rollSpeed = getF ("sed_speed");
    g.activity = getF ("sed_activity");
    g.gate = std::max (0.05f, getF ("sed_gate"));
    g.fadeMs = getF ("sed_fade");
    g.ampVar = getF ("sed_ampvar");
    g.panSpread = getF ("sed_pan");
    g.pitch = getF ("sed_pitch");
    g.crush = getF ("sed_crush");
    g.comb = getF ("sed_comb");
    chain.setOrder (order);
}

void SourceweaverProcessor::pullRecursiveParams() noexcept
{
    applyRecursiveParams (apvts, chain, getRecursiveOrder(), &modulation);
    fxFreeBpm = getRawF (apvts, "sed_bpm");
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
    const double fxPpqStart = fxPpq;   // our own beat count at the start of this block (for the modulators)
    if (running) fxPpq += (double) n * bpm / (60.0 * sr);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    const int inLen = (int) inputCopy[0].size();

    // Modulation runs in steps of 64 samples (about 1.4 ms) whenever a modulator is on.
    const bool anyMod = modulation.anyOn();
    if (! anyMod && modulation.active()) { modulation.clear(); pullRecursiveParams(); }
    const int step = anyMod ? juce::jmin (fxMaxBlock, 64) : fxMaxBlock;
    for (int off = 0, len = 0; off < n; off += len)
    {
        len = juce::jmin (step, n - off);
        float* l = L + off;
        float* r = R != nullptr ? R + off : fxScratch.data();
        if (R == nullptr) std::copy (l, l + len, fxScratch.begin());
        mmfx::ProcessContext c = ctx;
        if (off > 0) c.noteOn = false;
        c.ppq = ctx.ppq + (double) off / sr * ctx.bpm / 60.0;
        if (anyMod)
        {
            // Stopped: the modulators stand still, and start from their Phase again when it plays.
            mmfx::ModClock mc;
            mc.running = running;
            mc.bpm = bpm > 1.0 ? bpm : 120.0;
            mc.ppq = ((hp.valid && hp.playing) ? hp.ppq : fxPpqStart) + (double) off / sr * mc.bpm / 60.0;
            const bool paused = ! running;
            const bool restart = ! paused && modWasPaused;
            modWasPaused = paused;
            modulation.run (len, mc, (ctx.noteOn && off == 0) || restart, paused);
            pullRecursiveParams();
            modulation.listen (l, r, len);   // the envelope followers hear the chain's input
        }
        if (off + len <= inLen)
        {
            c.sideL = inputCopy[0].data() + off;   // the audio input: Morphic's Sidechain carrier
            c.sideR = inputCopy[1].data() + off;
        }
        chain.process (l, r, len, c);
        if (R == nullptr) for (int i = 0; i < len; ++i) l[i] = 0.5f * (l[i] + r[i]);
    }
}

//==============================================================================
// Modulation (message thread)
//==============================================================================
int SourceweaverProcessor::freeModRow() const
{
    for (int r = 0; r < kRows; ++r)
    {
        auto* const s = const_cast<juce::AudioProcessorValueTreeState&> (apvts).getRawParameterValue (params::rowId (r, "src"));
        auto* const d = const_cast<juce::AudioProcessorValueTreeState&> (apvts).getRawParameterValue (params::rowId (r, "dst"));
        if (juce::roundToInt (s->load()) == 0 && juce::roundToInt (d->load()) == 0) return r;
    }
    return -1;
}

void SourceweaverProcessor::setModRow (int r, int src, int dst, float amount, const juce::String&)
{
    if (r < 0 || r >= kRows) return;
    auto set = [this] (const juce::String& id, float plain)
    {
        if (auto* p = apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
            p->endChangeGesture();
        }
    };
    set (params::rowId (r, "src"), (float) src);
    set (params::rowId (r, "dst"), (float) dst);
    set (params::rowId (r, "amt"), amount);
}

void SourceweaverProcessor::setModData (int i, const mmfx::ModData& d)
{
    if (i < 0 || i >= kMods) return;
    modData[(size_t) i] = d;
    modulation.setData (i, d);
    writeModDataToState (i);
}

void SourceweaverProcessor::writeModDataToState (int i)
{
    auto tree = apvts.state.getOrCreateChildWithName ("MODDATA", nullptr);
    const auto& d = modData[(size_t) i];
    juce::StringArray nodes, steps;
    for (int k = 0; k < d.nodeCount; ++k)
        nodes.add (juce::String (d.nodes[k].x, 4) + " " + juce::String (d.nodes[k].y, 4) + " " + juce::String (d.nodes[k].curve, 3));
    for (int k = 0; k < mmfx::ModData::kMaxSteps; ++k) steps.add (juce::String (d.steps[k], 4));
    tree.setProperty ("shape" + juce::String (i + 1), nodes.joinIntoString (";"), nullptr);
    tree.setProperty ("steps" + juce::String (i + 1), steps.joinIntoString (","), nullptr);
}

void SourceweaverProcessor::modStateLoaded()
{
    const auto tree = apvts.state.getChildWithName ("MODDATA");
    for (int i = 0; i < kMods; ++i)
    {
        mmfx::ModData d;
        if (tree.isValid())
        {
            const auto nodes = juce::StringArray::fromTokens (tree.getProperty ("shape" + juce::String (i + 1)).toString(), ";", "");
            if (nodes.size() >= 2)
            {
                d.nodeCount = 0;
                for (const auto& nd : nodes)
                {
                    const auto v = juce::StringArray::fromTokens (nd, " ", "");
                    if (v.size() < 3 || d.nodeCount >= mmfx::ModData::kMaxNodes) continue;
                    d.nodes[d.nodeCount++] = { v[0].getFloatValue(), v[1].getFloatValue(), v[2].getFloatValue() };
                }
                d.sortNodes();
            }
            const auto steps = juce::StringArray::fromTokens (tree.getProperty ("steps" + juce::String (i + 1)).toString(), ",", "");
            for (int k = 0; k < juce::jmin (steps.size(), mmfx::ModData::kMaxSteps); ++k)
                d.steps[k] = juce::jlimit (0.0f, 1.0f, steps[k].getFloatValue());
        }
        modData[(size_t) i] = d;
        modulation.setData (i, d);
    }
}

//==============================================================================
// Morphic's wavetable (message thread)
//==============================================================================
void SourceweaverProcessor::installWavetable (std::unique_ptr<mmfx::Wavetable> w, const juce::String& path, const juce::String& name)
{
    chain.warps.wavetable.store (w.get());
    // Wait until the audio thread is not reading the old one, then free it.
    for (int i = 0; i < 20000 && chain.warps.wavetableBusy.load(); ++i) std::this_thread::yield();
    wtOwned = std::move (w);
    wtPath = path;
    wtName = name;
    if (path.isEmpty()) apvts.state.removeProperty ("wavetablePath", nullptr);
    else apvts.state.setProperty ("wavetablePath", path, nullptr);
}

bool SourceweaverProcessor::loadWavetable (const juce::File& f, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr) { error = "Can't read " + f.getFileName(); return false; }
    const auto frames = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
    if (frames < 16) { error = f.getFileName() + " is too short."; return false; }
    juce::AudioBuffer<float> buf ((int) reader->numChannels, frames);
    reader->read (&buf, 0, frames, 0, true, true);
    std::vector<float> mono ((size_t) frames, 0.0f);
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < frames; ++i) mono[(size_t) i] += buf.getSample (c, i) / (float) buf.getNumChannels();
    installWavetable (mmfx::Wavetable::fromFile (mono.data(), frames), f.getFullPathName(), f.getFileNameWithoutExtension());
    return true;
}

bool SourceweaverProcessor::wavetableFromRow (int row, juce::String& error)
{
    const auto* s = engine.getSample (row);
    if (s == nullptr || s->numFrames < 64) { error = "That row has no sound to make a wavetable from."; return false; }
    const int len = (int) juce::jmin<long long> (s->numFrames, (long long) (s->sampleRate * 60.0));
    std::vector<float> mono ((size_t) len, 0.0f);
    const int chans = juce::jmax (1, s->numChannels);
    for (int c = 0; c < chans; ++c)
        for (int i = 0; i < len; ++i) mono[(size_t) i] += s->channel[(size_t) c][(size_t) i] / (float) chans;
    auto wt = mmfx::Wavetable::fromSound (mono.data(), len, 64);
    // Saved as a normal wavetable file (64 cycles of 2048), so the project can find it again.
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Sourceweaver").getChildFile ("Wavetables");
    dir.createDirectory();
    const juce::String name = getSlotName (row) + " WT";
    auto file = dir.getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav", false);
    juce::AudioBuffer<float> out (1, wt->frames() * mmfx::Wavetable::kSize);
    for (int f = 0; f < wt->frames(); ++f)
        out.copyFrom (0, f * mmfx::Wavetable::kSize, wt->table (f, 0), mmfx::Wavetable::kSize);
    juce::WavAudioFormat wav;
    if (auto stream = std::make_unique<juce::FileOutputStream> (file); stream->openedOk())
    {
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (stream.get(), 44100.0, 1, 24, {}, 0));
        if (w != nullptr) { stream.release(); w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples()); }
    }
    installWavetable (std::move (wt), file.existsAsFile() ? file.getFullPathName() : juce::String(), name);
    return true;
}

void SourceweaverProcessor::loadWavetableFromState()
{
    const juce::String path = apvts.state.getProperty ("wavetablePath").toString();
    if (path == wtPath) return;
    if (path.isEmpty()) { installWavetable (nullptr, {}, {}); return; }
    juce::String err;
    juce::File f (path);
    if (! f.existsAsFile() || ! loadWavetable (f, err)) { wtPath = path; wtName = "missing: " + f.getFileName(); }
}
