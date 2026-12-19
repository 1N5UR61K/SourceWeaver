// Recursive inside Sourceweaver: the five modules of the owner's Recursive plugin (Erosion, Magma, Morphic,
// Plangent, Sediment) run after the sequencer when they are switched on from the void next to the grid.
// The audio input is their sidechain; the sequencer's MIDI notes (and incoming notes) play them.
#include "PluginProcessor.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <thread>

using mmfx::Chain;

namespace
{
float getRawF (const SourceweaverProcessor::UnitRaw& u, const char* id) { auto* a = u (id); return a != nullptr ? a->load() : 0.0f; }
int   getI (const SourceweaverProcessor::UnitRaw& u, const char* id)    { return juce::roundToInt (getRawF (u, id)); }
bool  getB (const SourceweaverProcessor::UnitRaw& u, const char* id)    { return getRawF (u, id) > 0.5f; }
} // namespace

void SourceweaverProcessor::setRecursiveOn (bool on, int unit)
{
    if (! juce::isPositiveAndBelow (unit, kUnits)) return;
    auto& flag = recursiveOn[(size_t) unit];
    if (on && ! flag.load())
    {
        chains[(size_t) unit].reset();   // start clean (no old tails)
        if (! anyRecursiveOn()) modulation.reset();
    }
    flag.store (on);
    if (! anyRecursiveOn() && modOn.load()) modOn.store (false);   // Recursive Mod only moves Recursive's knobs
    updateLatency();
    sendChangeMessage();
}

void SourceweaverProcessor::setModOn (bool on)
{
    on = on && anyRecursiveOn();
    if (on && ! modOn.load()) modulation.reset();
    modOn.store (on);
    apvts.state.setProperty ("modOpen", on, nullptr);   // (the older name: projects from before Recursive Mod)
    sendChangeMessage();
}

void SourceweaverProcessor::updateLatency()
{
    // Every Recursive has the same, constant latency; the rows around them are delayed to match.
    setLatencySamples (anyRecursiveOn() ? chains[0].latency() : 0);
}

std::array<int, Chain::kSlots> SourceweaverProcessor::getRecursiveOrder (int unit) const
{
    std::array<int, Chain::kSlots> o {};
    const auto& ord = recursiveOrder[(size_t) juce::jlimit (0, kUnits - 1, unit)];
    for (int i = 0; i < Chain::kSlots; ++i) o[(size_t) i] = ord[(size_t) i].load();
    return o;
}

void SourceweaverProcessor::setRecursiveOrder (const std::array<int, Chain::kSlots>& order, int unit)
{
    if (! juce::isPositiveAndBelow (unit, kUnits)) return;
    bool seen[Chain::kSlots] = {};
    for (int v : order)
    {
        if (v < 0 || v >= Chain::kSlots || seen[v]) return;   // must hold every module once
        seen[v] = true;
    }
    for (int i = 0; i < Chain::kSlots; ++i) recursiveOrder[(size_t) unit][(size_t) i].store (order[(size_t) i]);
    sendChangeMessage();
}

std::array<int, Chain::kSlots> SourceweaverProcessor::getRecursiveTypes (int unit) const
{
    std::array<int, Chain::kSlots> t {};
    const auto& ty = recursiveTypes[(size_t) juce::jlimit (0, kUnits - 1, unit)];
    for (int i = 0; i < Chain::kSlots; ++i) t[(size_t) i] = ty[(size_t) i].load();
    return t;
}

int SourceweaverProcessor::getRecursiveType (int unit, int slot) const
{
    return recursiveTypes[(size_t) juce::jlimit (0, kUnits - 1, unit)][(size_t) juce::jlimit (0, Chain::kSlots - 1, slot)].load();
}

void SourceweaverProcessor::setRecursiveTypes (const std::array<int, Chain::kSlots>& types, int unit)
{
    if (! juce::isPositiveAndBelow (unit, kUnits)) return;
    bool changed = false;
    for (int i = 0; i < Chain::kSlots; ++i)
    {
        const int t = juce::jlimit (0, (int) mmfx::MODULE_COUNT - 1, types[(size_t) i]);
        changed = changed || recursiveTypes[(size_t) unit][(size_t) i].exchange (t) != t;
    }
    if (changed) { ++typesVersion; sendChangeMessage(); }
}

void SourceweaverProcessor::setRecursiveType (int unit, int slot, int type)
{
    if (! juce::isPositiveAndBelow (slot, Chain::kSlots)) return;
    auto t = getRecursiveTypes (unit);
    t[(size_t) slot] = type;
    setRecursiveTypes (t, unit);
}

void SourceweaverProcessor::resetRecursiveUnit (int unit)
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (r->getParameterID().startsWith ("r2_") == (unit == 1)
                && ! r->getParameterID().startsWith ("mod") && ! r->getParameterID().startsWith ("mm"))
                r->setValueNotifyingHost (r->getDefaultValue());
    setRecursiveOrder (Chain::defaultOrder(), unit);
    setRecursiveTypes (Chain::defaultTypes(), unit);
}

void SourceweaverProcessor::resetRecursive()
{
    for (auto* p : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
            r->setValueNotifyingHost (r->getDefaultValue());
    for (int u = 0; u < kUnits; ++u)
    {
        setRecursiveOrder (Chain::defaultOrder(), u);
        setRecursiveTypes (Chain::defaultTypes(), u);
        for (int sl = 0; sl < Chain::kSlots; ++sl) apvts.state.removeProperty (wavetableKey (u, sl), nullptr);
    }
    apvts.state.removeChild (apvts.state.getChildWithName ("MODDATA"), nullptr);
    modStateLoaded();
    loadWavetableFromState();
}

juce::ValueTree SourceweaverProcessor::recursiveToTree() const
{
    juce::ValueTree t ("Recursive");
    t.setProperty ("on", recursiveOn[0].load(), nullptr);
    t.setProperty ("on2", recursiveOn[1].load(), nullptr);
    t.setProperty ("modOn", modOn.load(), nullptr);
    for (int u = 0; u < kUnits; ++u)
    {
        juce::StringArray o;
        for (int v : getRecursiveOrder (u)) o.add (juce::String (v));
        t.setProperty (u == 0 ? "order" : "order2", o.joinIntoString (","), nullptr);
        juce::StringArray ty;
        for (int v : getRecursiveTypes (u)) ty.add (juce::String (v));
        t.setProperty (u == 0 ? "types" : "types2", ty.joinIntoString (","), nullptr);
    }
    t.appendChild (const_cast<juce::AudioProcessorValueTreeState&> (apvts).copyState(), nullptr);
    return t;
}

void SourceweaverProcessor::loadRecursive (const juce::ValueTree& t)
{
    if (! t.isValid())
    {
        resetRecursive();
        setModOn (false);
        setRecursiveOn (false, 1);
        setRecursiveOn (false, 0);
        return;
    }
    const auto state = t.getChildWithName (apvts.state.getType());
    if (state.isValid())
    {
        const bool hasPolarity = state.getChildWithProperty ("id", "mod1_bip").isValid();
        const bool hasSecond = state.getChildWithProperty ("id", "r2_drv_on").isValid();
        apvts.replaceState (state);
        // Projects from before the Unipolar / Bipolar switch: LFO and Random were always bipolar, the rest unipolar.
        if (! hasPolarity)
            for (int m = 0; m < kMods; ++m)
            {
                const int type = juce::roundToInt (apvts.getRawParameterValue (params::modId (m, "type"))->load());
                if (auto* b = apvts.getParameter (params::modId (m, "bip"))) b->setValueNotifyingHost (mmfx::Modulator::bipolar (type) ? 1.0f : 0.0f);
            }
        if (! hasSecond) resetRecursiveUnit (1);   // projects from before Recursive 2: its knobs start fresh
    }
    modStateLoaded();
    loadWavetableFromState();
    for (int u = 0; u < kUnits; ++u)
    {
        juce::StringArray o;
        o.addTokens (t.getProperty (u == 0 ? "order" : "order2", "0,1,2,3,4").toString(), ",", "");
        if (o.size() == Chain::kSlots)
        {
            std::array<int, Chain::kSlots> order {};
            for (int i = 0; i < Chain::kSlots; ++i) order[(size_t) i] = o[i].getIntValue();
            setRecursiveOrder (order, u);
        }
        // Which module each slot holds (projects from before: every slot its own, 0 1 2 3 4).
        juce::StringArray ty;
        ty.addTokens (t.getProperty (u == 0 ? "types" : "types2", "0,1,2,3,4").toString(), ",", "");
        auto types = Chain::defaultTypes();
        if (ty.size() == Chain::kSlots)
            for (int i = 0; i < Chain::kSlots; ++i) types[(size_t) i] = juce::jlimit (0, (int) mmfx::MODULE_COUNT - 1, ty[i].getIntValue());
        setRecursiveTypes (types, u);
    }
    setRecursiveOn ((bool) t.getProperty ("on", false), 0);
    setRecursiveOn ((bool) t.getProperty ("on2", false), 1);
    // Recursive Mod: projects from before it had the modulators in Recursive (on when the panel was open
    // or any modulator was on, so they sound the same).
    bool mod = (bool) t.getProperty ("modOn", false);
    if (! t.hasProperty ("modOn"))
        mod = (bool) apvts.state.getProperty ("modOpen", false) || modulation.anyOn();
    setModOn (mod);
}

//==============================================================================
// Audio thread
//==============================================================================
void SourceweaverProcessor::applyRecursiveParams (const UnitRaw& s, mmfx::Chain& chain,
                                                  const std::array<int, Chain::kSlots>& order,
                                                  const std::array<int, Chain::kSlots>& types,
                                                  const recursive::Modulation* mod) noexcept
{
    // Knob values with the mod matrix applied (only float knobs can be targets).
    const bool modded = mod != nullptr && mod->active();
    auto value = [mod, modded] (std::atomic<float>* raw)
    {
        if (raw == nullptr) return 0.0f;
        return modded ? mod->value (raw) : raw->load();
    };
    auto getF = [&s, &value] (const char* id) { return value (s (id)); };
    // A Scale menu entry -> the scale the engines use (User 1 / User 2 become their note masks).
    auto scaleOf = [&s] (int listIndex)
    {
        using mmfx::Scales;
        if (listIndex != Scales::kUser1 && listIndex != Scales::kUser2) return listIndex;
        auto* raw = s (listIndex == Scales::kUser1 ? "usr1_notes" : "usr2_notes");
        return Scales::fromMask (raw != nullptr ? juce::roundToInt (raw->load())
                                                : (listIndex == Scales::kUser1 ? Scales::kUser1Default : Scales::kUser2Default));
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
    // Every slot's module (any type in any slot, Recursive v1.1), from that slot's own knobs. While a slot
    // swaps type, both the old and the new engine get their settings.
    auto fill = [&] (int sl, int type)
    {
        auto F = [&] (const char* id) { return value (s.at (sl, type, id)); };
        auto I = [&] (const char* id) { auto* raw = s.at (sl, type, id); return raw != nullptr ? juce::roundToInt (raw->load()) : 0; };
        auto B = [&] (const char* id) { auto* raw = s.at (sl, type, id); return raw != nullptr && raw->load() > 0.5f; };
        switch (type)
        {
            case mmfx::MODULE_DRIVE:
            {
                auto& d = chain.driveAt[sl].params;
                d.algo = I ("drv_algo");
                d.driveDb = F ("drv_drive");
                d.character = F ("drv_char");
                d.tone = F ("drv_tone");
                d.outputDb = F ("drv_out");
                d.envAmount = F ("drv_env");
                d.envThresholdDb = F ("drv_thresh");
                d.envReleaseMs = F ("drv_release");
                break;
            }
            case mmfx::MODULE_FILTER:
            {
                auto& f = chain.filterAt[sl].params;
                f.model = I ("flt_model");
                f.mode = I ("flt_mode");
                f.cutoffHz = F ("flt_cutoff");
                f.resonance = F ("flt_res");
                f.drive = F ("flt_drive");
                f.envAmount = F ("flt_env");
                f.envThresholdDb = F ("flt_thresh");
                f.envReleaseMs = F ("flt_release");
                f.adsrAttackMs = F ("flt_eatk");
                f.adsrDecayMs = F ("flt_edec");
                f.adsrSustain = F ("flt_esus");
                f.adsrReleaseMs = F ("flt_erel");
                f.adsrAmount = F ("flt_eamt");
                break;
            }
            case mmfx::MODULE_WARPS:
            {
                auto& w = chain.warpsAt[sl].params;
                w.carrier = I ("wrp_carrier");
                w.algorithm = F ("wrp_algo");
                w.timbre = F ("wrp_timbre");
                w.pitch = F ("wrp_pitch");
                w.inputDrive = F ("wrp_level");
                w.carrierDrive = F ("wrp_sclevel");
                w.followMidi = B ("wrp_midi");
                w.mode = I ("wrp_mode");
                w.attackMs = F ("wrp_atk");
                w.releaseMs = F ("wrp_rel");
                w.noteMode = I ("wrp_notes");
                w.scale = scaleOf (I ("wrp_scale"));
                w.octaves = I ("wrp_range");
                w.variation = F ("wrp_nvar");
                w.trigThresholdDb = F ("wrp_tthr");
                w.trigSensitivity = F ("wrp_tsens");
                w.trigHoldMs = F ("wrp_thold");
                w.pulseWidth = F ("wrp_pw");
                w.shape = F ("wrp_shape");
                w.wtPos = F ("wrp_wtpos");
                break;
            }
            case mmfx::MODULE_RINGS:
            {
                auto& r = chain.ringsAt[sl].params;
                r.model = I ("rng_model");
                const int polys[] = { 1, 2, 4 };
                r.polyphony = polys[juce::jlimit (0, 2, I ("rng_poly"))];
                r.exciter = I ("rng_exciter");
                r.structure = F ("rng_struct");
                r.brightness = F ("rng_bright");
                r.damping = F ("rng_damp");
                r.position = F ("rng_pos");
                r.pitch = F ("rng_pitch");
                r.inputGain = F ("rng_in");
                r.followMidi = B ("rng_midi");
                r.trigger = I ("rng_trig");
                r.noteMode = I ("rng_notes");
                r.scale = scaleOf (I ("rng_scale"));
                r.octaves = I ("rng_range");
                r.variation = F ("rng_nvar");
                r.trigThresholdDb = F ("rng_tthr");
                r.trigSensitivity = F ("rng_tsens");
                r.trigHoldMs = F ("rng_thold");
                break;
            }
            case mmfx::MODULE_GLITCH:
            {
                auto& g = chain.glitchAt[sl].params;
                g.style = I ("sed_style");
                const int subs[] = { 6, 8, 12, 16, 24, 32 };
                g.subdivision = subs[juce::jlimit (0, 5, I ("sed_subdiv"))];
                g.maxPhraseBars = I ("sed_phrase");
                g.maxRepeats = I ("sed_repeats");
                g.stutterChance = F ("sed_stutter");
                g.stutterArea = F ("sed_area");
                g.straight = F ("sed_straight");
                g.rollSpeed = F ("sed_speed");
                g.activity = F ("sed_activity");
                g.gate = std::max (0.05f, F ("sed_gate"));
                g.fadeMs = F ("sed_fade");
                g.ampVar = F ("sed_ampvar");
                g.panSpread = F ("sed_pan");
                g.pitch = F ("sed_pitch");
                g.crush = F ("sed_crush");
                g.comb = F ("sed_comb");
                break;
            }
            default: break;
        }
    };
    for (int sl = 0; sl < Chain::kSlots; ++sl)
    {
        const int want = types[(size_t) sl], playing = chain.type (sl);
        fill (sl, want);
        if (playing != want) fill (sl, playing);
        chain.setType (sl, want);
    }
    chain.setOrder (order);
}

void SourceweaverProcessor::pullRecursiveParams() noexcept
{
    const auto* mod = modOn.load (std::memory_order_relaxed) ? &modulation : nullptr;
    for (int u = 0; u < kUnits; ++u)
    {
        const auto& raw = unitRaw[(size_t) u];
        applyRecursiveParams (raw, chains[(size_t) u], getRecursiveOrder (u), getRecursiveTypes (u), mod);
        fxFreeBpm[(size_t) u] = getRawF (raw, "sed_bpm");
        fxForceFree[(size_t) u] = getI (raw, "sed_sync") == 1;
    }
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
    ctx.bpm = bpm;
    ctx.playing = running;
    ctx.ppq = (hp.valid && hp.playing) ? hp.ppq : fxPpq;
    activeBpm.store ((float) (fxForceFree[0] ? fxFreeBpm[0] : ctx.bpm));
    const double fxPpqStart = fxPpq;   // our own beat count at the start of this block (for the modulators)
    if (running) fxPpq += (double) n * bpm / (60.0 * sr);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    const int inLen = (int) inputCopy[0].size();
    const bool split = fxSplit && R != nullptr;
    const bool on[kUnits] = { recursiveOn[0].load (std::memory_order_relaxed), recursiveOn[1].load (std::memory_order_relaxed) };

    // Without the sends (a mono host, a huge block): everything goes through Recursive 1 (or 2), as before.
    float* bufL[kUnits] = { L, nullptr };
    float* bufR[kUnits] = { R, nullptr };
    if (split)
    {
        bufL[0] = sendBuf[0].data(); bufR[0] = sendBuf[1].data();
        bufL[1] = sendBuf[2].data(); bufR[1] = sendBuf[3].data();
    }
    else if (! on[0])
    {
        bufL[1] = L; bufR[1] = R; bufL[0] = nullptr; bufR[0] = nullptr;
    }

    // Modulation (Recursive Mod) runs in steps of 64 samples (about 1.4 ms) whenever a modulator is on.
    const bool anyMod = modOn.load (std::memory_order_relaxed) && modulation.anyOn();
    if (! anyMod && modulation.active()) { modulation.clear(); pullRecursiveParams(); }
    const int step = anyMod ? juce::jmin (fxMaxBlock, 64) : fxMaxBlock;
    for (int off = 0, len = 0; off < n; off += len)
    {
        len = juce::jmin (step, n - off);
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
            modulation.run (len, mc, ctx.noteOn && off == 0, restart, paused);
            pullRecursiveParams();
            // The envelope followers hear everything Sourceweaver plays (before the effects).
            auto* hl = fxListen[0].data();
            auto* hr = fxListen[1].data();
            for (int i = 0; i < len; ++i)
            {
                const float m = R == nullptr ? L[off + i] : 0.0f;
                hl[i] = R != nullptr ? L[off + i] : m;
                hr[i] = R != nullptr ? R[off + i] : m;
                if (split)
                {
                    hl[i] += sendBuf[0][(size_t) (off + i)] + sendBuf[2][(size_t) (off + i)];
                    hr[i] += sendBuf[1][(size_t) (off + i)] + sendBuf[3][(size_t) (off + i)];
                }
            }
            modulation.listen (hl, hr, len);
        }
        for (int u = 0; u < kUnits; ++u)
        {
            if (! on[u] || bufL[u] == nullptr) continue;
            float* l = bufL[u] + off;
            float* r = bufR[u] != nullptr ? bufR[u] + off : fxScratch.data();
            if (bufR[u] == nullptr) std::copy (l, l + len, fxScratch.begin());
            mmfx::ProcessContext c = ctx;
            if (off > 0) c.noteOn = false;
            if (fxForceFree[(size_t) u])
            {
                c.bpm = fxFreeBpm[(size_t) u];
                c.playing = false;
            }
            c.ppq = ctx.ppq + (double) off / sr * c.bpm / 60.0;
            if (off + len <= inLen)
            {
                c.sideL = inputCopy[0].data() + off;   // the audio input: Morphic's Sidechain carrier
                c.sideR = inputCopy[1].data() + off;
            }
            chains[(size_t) u].process (l, r, len, c);
            if (bufR[u] == nullptr) for (int i = 0; i < len; ++i) l[i] = 0.5f * (l[i] + r[i]);
        }
    }

    if (! split) return;
    // The mix: the dry rows (and the rows of a Recursive that isn't there) arrive late by the effects'
    // latency, so they stay in time with the processed ones. Then the safety limiter.
    const int dlen = (int) dryDelay[0].size();
    for (int i = 0; i < n; ++i)
    {
        float al = L[i], ar = R[i];
        for (int u = 0; u < kUnits; ++u)
            if (! on[u]) { al += bufL[u][i]; ar += bufR[u][i]; }
        float outL = al, outR = ar;
        if (fxLatency > 0 && dlen > fxLatency)
        {
            dryDelay[0][(size_t) dryDelayPos] = al;
            dryDelay[1][(size_t) dryDelayPos] = ar;
            const int rd = (dryDelayPos - fxLatency + dlen) % dlen;
            outL = dryDelay[0][(size_t) rd];
            outR = dryDelay[1][(size_t) rd];
            dryDelayPos = (dryDelayPos + 1) % dlen;
        }
        for (int u = 0; u < kUnits; ++u)
            if (on[u]) { outL += bufL[u][i]; outR += bufR[u][i]; }
        L[i] = outL;
        R[i] = outR;
    }
    engine.limit (L, R, n);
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
    if (src > 0 && ! modOn.load()) setModOn (true);   // modulating a knob brings Recursive Mod out of the void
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
void SourceweaverProcessor::installWavetable (std::unique_ptr<mmfx::Wavetable> w, const juce::String& path, const juce::String& name, int unit, int slot)
{
    // Every Morphic has its own wavetable: per Recursive and per slot ("wavetablePath" / "wavetablePath2"
    // for Morphic's own slot, "wavetablePath_s1" etc. for a Morphic in another slot).
    unit = juce::jlimit (0, kUnits - 1, unit);
    slot = juce::jlimit (0, Chain::kSlots - 1, slot);
    auto& wm = chains[(size_t) unit].warpsAt[slot];
    wm.wavetable.store (w.get());
    // Wait until the audio thread is not reading the old one, then free it.
    for (int i = 0; i < 20000 && wm.wavetableBusy.load(); ++i) std::this_thread::yield();
    const auto k = wtIndex (unit, slot);
    wtOwned[k] = std::move (w);
    wtPath[k] = path;
    wtName[k] = name;
    const juce::Identifier key (wavetableKey (unit, slot));
    if (path.isEmpty()) apvts.state.removeProperty (key, nullptr);
    else apvts.state.setProperty (key, path, nullptr);
}

bool SourceweaverProcessor::loadWavetable (const juce::File& f, juce::String& error, int unit, int slot)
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
    installWavetable (mmfx::Wavetable::fromFile (mono.data(), frames), f.getFullPathName(), f.getFileNameWithoutExtension(), unit, slot);
    return true;
}

bool SourceweaverProcessor::wavetableFromRow (int row, juce::String& error, int unit, int slot)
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
    installWavetable (std::move (wt), file.existsAsFile() ? file.getFullPathName() : juce::String(), name, unit, slot);
    return true;
}

void SourceweaverProcessor::loadWavetableFromState()
{
    for (int unit = 0; unit < kUnits; ++unit)
        for (int slot = 0; slot < Chain::kSlots; ++slot)
        {
            const auto k = wtIndex (unit, slot);
            const juce::String path = apvts.state.getProperty (wavetableKey (unit, slot)).toString();
            if (path == wtPath[k]) continue;
            if (path.isEmpty()) { installWavetable (nullptr, {}, {}, unit, slot); continue; }
            juce::String err;
            juce::File f (path);
            if (! f.existsAsFile() || ! loadWavetable (f, err, unit, slot))
            {
                wtPath[k] = path;
                wtName[k] = "missing: " + f.getFileName();
            }
        }
}
