// Phase 6: MIDI input (notes, CCs, banks, MIDI Learn), export (WAV / MIDI / drag files) and
// recording the output (standalone). Part of SourceweaverProcessor.
#include "PluginProcessor.h"
#include "source/Timing.h"

namespace
{
juce::PropertiesFile::Options prefsOptions()
{
    juce::PropertiesFile::Options o;
    o.applicationName = "Sourceweaver";
    o.filenameSuffix = ".prefs";
    o.folderName = "Sourceweaver";
    o.osxLibrarySubFolder = "Application Support";
    return o;
}

constexpr double kMaxTailSeconds = 30.0;
} // namespace

//==============================================================================
// Preferences
//==============================================================================
void SourceweaverProcessor::loadPreferences()
{
    juce::PropertiesFile p (prefsOptions());
    midiRowMode.store (juce::jlimit (0, 1, p.getIntValue ("midiRowMode", 0)));
    midiLowestNote.store (juce::jlimit (0, 127 - 31, p.getIntValue ("midiLowestNote", 36)));
    midiVelocity.store (p.getBoolValue ("midiVelocity", true));
    midiCcVolume.store (juce::jlimit (0, 127, p.getIntValue ("midiCcVolume", 16)));
    midiCcPan.store (juce::jlimit (0, 127, p.getIntValue ("midiCcPan", 17)));
    midiCcPitch.store (juce::jlimit (0, 127, p.getIntValue ("midiCcPitch", 18)));
    preListen = p.getBoolValue ("preListen", false);
    showTooltips = p.getBoolValue ("showTooltips", true);
    engine.setClickOn (p.getBoolValue ("metronome", false));
    keyCommandsXml = p.getValue ("keyCommands", {});
    rowListWidth = p.getIntValue ("rowListWidth", 0);
    if (rowListWidth != 0) rowListWidth = juce::jlimit (160, 520, rowListWidth);
}

void SourceweaverProcessor::savePreferences()
{
    juce::PropertiesFile p (prefsOptions());
    p.setValue ("midiRowMode", midiRowMode.load());
    p.setValue ("midiLowestNote", midiLowestNote.load());
    p.setValue ("midiVelocity", midiVelocity.load());
    p.setValue ("midiCcVolume", midiCcVolume.load());
    p.setValue ("midiCcPan", midiCcPan.load());
    p.setValue ("midiCcPitch", midiCcPitch.load());
    p.setValue ("preListen", preListen);
    p.setValue ("showTooltips", showTooltips);
    p.setValue ("metronome", engine.isClickOn());
    p.setValue ("keyCommands", keyCommandsXml);
    p.setValue ("rowListWidth", rowListWidth);
    p.saveIfNeeded();
}

SourceweaverProcessor::MidiSettings SourceweaverProcessor::getMidiSettings() const
{
    MidiSettings s;
    s.rowMode = midiRowMode.load();
    s.lowestNote = midiLowestNote.load();
    s.velocityToVolume = midiVelocity.load();
    s.ccVolume = midiCcVolume.load();
    s.ccPan = midiCcPan.load();
    s.ccPitch = midiCcPitch.load();
    return s;
}

void SourceweaverProcessor::setMidiSettings (const MidiSettings& s)
{
    midiRowMode.store (juce::jlimit (0, 1, s.rowMode));
    midiLowestNote.store (juce::jlimit (0, 127 - 31, s.lowestNote));
    midiVelocity.store (s.velocityToVolume);
    midiCcVolume.store (juce::jlimit (0, 127, s.ccVolume));
    midiCcPan.store (juce::jlimit (0, 127, s.ccPan));
    midiCcPitch.store (juce::jlimit (0, 127, s.ccPitch));
    savePreferences();
}

//==============================================================================
// Notes
//==============================================================================
int SourceweaverProcessor::midiRow (int channel, int note) const
{
    if (midiRowMode.load() == 1)
    {
        if (channel < 1 || channel > 16) return -1;
        return (channel - 1) + 16 * midiBank.load();
    }
    const int row = note - midiLowestNote.load();
    return juce::isPositiveAndBelow (row, src::kNumRows) ? row : -1;
}

src::CellValue SourceweaverProcessor::midiCell (int note, int velocity) const
{
    src::CellValue c;
    c.active = true;
    c.volume = midiVelocity.load() ? juce::jlimit (0.05f, 1.0f, (float) velocity / 127.0f) : 0.8f;
    if (midiRowMode.load() == 1) c.pitch = (float) juce::jlimit (-24, 24, note - 60);   // channel mode: the note is the pitch
    return c;
}

int SourceweaverProcessor::midiNoteForRow (int row, float pitch, int& channel) const
{
    if (engine.rowSendsMidi (row))
    {
        // A MIDI row exports exactly what it plays.
        const auto m = engine.getRowMidi (row);
        channel = m.channel;
        return juce::jlimit (0, 127, m.note + (int) std::lround (pitch));
    }
    if (midiRowMode.load() == 1)
    {
        channel = row % 16 + 1;
        return juce::jlimit (0, 127, 60 + (int) std::lround (pitch));
    }
    channel = 1;
    return juce::jlimit (0, 127, midiLowestNote.load() + row);
}

//==============================================================================
// MIDI sequencer rows
//==============================================================================
bool SourceweaverProcessor::isMidiOnly() const
{
    for (int s = 0; s < src::kNumSlots; ++s)
        if (! isSlotEmpty (s)) return false;
    return true;
}

juce::String SourceweaverProcessor::rowMidiText (int row) const
{
    const auto m = engine.getRowMidi (row);
    return noteName (m.note) + juce::String::fromUTF8 (" \xc2\xb7 ch ") + juce::String (m.channel);
}

juce::StringArray SourceweaverProcessor::noteLayoutNames()
{
    return { "Chromatic", "Major scale", "Minor scale", "Minor pentatonic", "Major pentatonic", "Dorian",
             "Drum map (General MIDI)" };
}

void SourceweaverProcessor::applyNoteLayout (const std::vector<int>& rows, NoteLayout layout, int lowest, int channel,
                                             bool highOnTop)
{
    static const std::vector<int> scales[] = {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },
        { 0, 2, 4, 5, 7, 9, 11 },
        { 0, 2, 3, 5, 7, 8, 10 },
        { 0, 3, 5, 7, 10 },
        { 0, 2, 4, 7, 9 },
        { 0, 2, 3, 5, 7, 9, 10 },
    };
    // Kick, snare, closed hat, open hat, clap, rim, crash, ride, low/mid/high tom, cowbell, shaker, congas...
    static const int gmDrums[] = { 36, 38, 42, 46, 39, 37, 49, 51, 41, 45, 48, 56, 70, 63, 64, 62,
                                   35, 40, 44, 47, 50, 52, 53, 54, 55, 57, 58, 59, 60, 61, 65, 66 };
    const int n = (int) rows.size();
    for (int i = 0; i < n; ++i)
    {
        const int k = highOnTop ? n - 1 - i : i;   // rows go top to bottom
        int note;
        if (layout == NoteLayout::gmDrums)
            note = gmDrums[k % 32];
        else
        {
            const auto& sc = scales[(int) layout];
            const int sz = (int) sc.size();
            note = lowest + 12 * (k / sz) + sc[(size_t) (k % sz)];
        }
        auto m = engine.getRowMidi (rows[(size_t) i]);
        m.note = juce::jlimit (0, 127, note);
        m.channel = juce::jlimit (1, 16, channel);
        engine.setRowMidi (rows[(size_t) i], m);
    }
    sendChangeMessage();
}

void SourceweaverProcessor::handleNoteOn (const juce::MidiMessage& m) noexcept
{
    const int row = midiRow (m.getChannel(), m.getNoteNumber());
    if (row < 0) return;
    const auto cell = midiCell (m.getNoteNumber(), m.getVelocity());
    engine.playNote (row, cell);
    if (! recordNotes.load()) return;

    src::CellValue previous;
    const int col = engine.recordNote (row, cell, &previous);
    if (col < 0) return;
    int s1, n1, s2, n2;
    recFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 > 0) recQueue[(size_t) s1] = { engine.getPlayingPattern(), row, col, previous };
    recFifo.finishedWrite (n1);
}

//==============================================================================
// Controllers and MIDI Learn
//==============================================================================
juce::String SourceweaverProcessor::learnTargetName (LearnTarget t)
{
    switch (t)
    {
        case LearnTarget::play:    return "Play / Stop";
        case LearnTarget::tempo:   return "BPM";
        case LearnTarget::grid:    return "Speed";
        case LearnTarget::steps:   return "Steps";
        case LearnTarget::volume:  return "Volume";
        case LearnTarget::pattern: return "Pattern";
        case LearnTarget::bank:    return "MIDI bank";
        case LearnTarget::numTargets: break;
    }
    return {};
}

void SourceweaverProcessor::forgetMapping (LearnTarget t)
{
    mappings.erase (std::remove_if (mappings.begin(), mappings.end(), [t] (const MidiMapping& m) { return m.target == t; }),
                    mappings.end());
    sendChangeMessage();
}

juce::String SourceweaverProcessor::mappingText (LearnTarget t) const
{
    for (const auto& m : mappings)
        if (m.target == t) return "CC " + juce::String (m.cc) + " ch " + juce::String (m.channel);
    return {};
}

void SourceweaverProcessor::handleControlChange (int channel, int cc, int value)
{
    if (learning != LearnTarget::numTargets)
    {
        const auto t = learning;
        mappings.erase (std::remove_if (mappings.begin(), mappings.end(), [&] (const MidiMapping& m)
                                        { return m.target == t || (m.channel == channel && m.cc == cc); }),
                        mappings.end());
        mappings.push_back ({ channel, cc, t });
        learning = LearnTarget::numTargets;
        sendChangeMessage();
        return;
    }

    bool used = false;
    for (const auto m : mappings)   // a copy: applying may change things
        if (m.channel == channel && m.cc == cc)
        {
            applyLearnTarget (m.target, (float) value / 127.0f);
            used = true;
        }
    if (used) return;

    const int which = cc == 0 ? -1 : cc == midiCcVolume.load() ? 0 : cc == midiCcPan.load() ? 1 : cc == midiCcPitch.load() ? 2 : -1;
    if (which < 0) return;
    const float v = (float) value / 127.0f;

    // Knob moves on steps: one undo step per burst of turning.
    if (! ccEditOpen && ! history.isEditing()) { history.begin(); ccEditOpen = true; }
    lastCcEditMs = juce::Time::getMillisecondCounter();

    if (onCellControl && onCellControl (which, v)) return;   // the editor changed the selected steps
    if (midiRowMode.load() != 1) return;
    const int row = (channel - 1) + 16 * midiBank.load();
    auto& pat = engine.getPattern();
    for (int c = 0; c < src::kNumSteps; ++c)
    {
        auto cell = pat.get (row, c);
        if (! cell.active) continue;
        if (which == 0) cell.volume = v;
        if (which == 1) cell.pan = v * 2.0f - 1.0f;
        if (which == 2) cell.pitch = (float) std::lround (v * 48.0f - 24.0f);
        pat.set (row, c, cell);
    }
}

void SourceweaverProcessor::applyLearnTarget (LearnTarget t, float v)
{
    switch (t)
    {
        case LearnTarget::play:
            if (v >= 0.5f && lastPlayValue < 0.5f) engine.setPlaying (! engine.isPlaying());   // press = toggle
            lastPlayValue = v;
            break;
        case LearnTarget::tempo:   engine.setTempo (std::round ((40.0f + v * 200.0f) * 2.0f) / 2.0f); break;   // 40-240
        case LearnTarget::grid:    engine.setQuantizeIndex (src::speedNoteIndexAt ((int) std::lround (v * (float) (src::getNumNoteLengths() - 1)))); break;
        case LearnTarget::steps:   engine.setPatternLength (1 + (int) std::lround (v * (float) (src::kNumSteps - 1))); break;
        case LearnTarget::volume:  engine.setMasterVolume (v); break;
        case LearnTarget::pattern: selectPattern (juce::jmin (src::kNumPatterns - 1, (int) (v * (float) src::kNumPatterns))); break;
        case LearnTarget::bank:    setMidiBank (v >= 0.5f ? 1 : 0); break;
        case LearnTarget::numTargets: break;
    }
    sendChangeMessage();
}

juce::ValueTree SourceweaverProcessor::mappingsToTree() const
{
    juce::ValueTree t ("MidiMap");
    for (const auto& m : mappings)
    {
        juce::ValueTree e ("Map");
        e.setProperty ("channel", m.channel, nullptr);
        e.setProperty ("cc", m.cc, nullptr);
        e.setProperty ("target", (int) m.target, nullptr);
        t.appendChild (e, nullptr);
    }
    return t;
}

void SourceweaverProcessor::loadMappings (const juce::ValueTree& t)
{
    if (! t.isValid()) return;
    mappings.clear();
    for (const auto& e : t)
    {
        const int target = e.getProperty ("target", -1);
        if (target < 0 || target >= (int) LearnTarget::numTargets) continue;
        mappings.push_back ({ (int) e.getProperty ("channel", 1), (int) e.getProperty ("cc", 0), (LearnTarget) target });
    }
}

//==============================================================================
// The message-thread side: CCs from the queue, recorded notes -> undo steps
//==============================================================================
void SourceweaverProcessor::timerCallback()
{
    engine.collectGarbage();
    collectTake();
    const auto now = juce::Time::getMillisecondCounter();

    {
        int s1, n1, s2, n2;
        ccFifo.prepareToRead (ccFifo.getNumReady(), s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) { const auto& e = ccQueue[(size_t) (s1 + i)]; handleControlChange (e.channel, e.cc, e.value); }
        for (int i = 0; i < n2; ++i) { const auto& e = ccQueue[(size_t) (s2 + i)]; handleControlChange (e.channel, e.cc, e.value); }
        ccFifo.finishedRead (n1 + n2);
    }
    if (ccEditOpen && now - lastCcEditMs > 800)
    {
        ccEditOpen = false;
        history.commit();
        sendChangeMessage();
    }

    {
        int s1, n1, s2, n2;
        recFifo.prepareToRead (recFifo.getNumReady(), s1, n1, s2, n2);
        std::vector<RecordedNote> notes;
        for (int i = 0; i < n1; ++i) notes.push_back (recQueue[(size_t) (s1 + i)]);
        for (int i = 0; i < n2; ++i) notes.push_back (recQueue[(size_t) (s2 + i)]);
        recFifo.finishedRead (n1 + n2);
        if (! notes.empty())
        {
            if (burstOpen && notes.front().pattern != burstPattern) burstOpen = false;   // switched pattern: start again
            if (! burstOpen)
            {
                // The pattern as it was before these notes: put back what they replaced (newest first).
                burstOpen = true;
                burstPattern = notes.front().pattern;
                burstBefore = engine.getPattern (burstPattern).capture();
                for (auto it = notes.rbegin(); it != notes.rend(); ++it)
                    if (it->pattern == burstPattern)
                    {
                        const auto i = (size_t) (it->row * src::kNumSteps + it->col);
                        burstBefore.cells[i] = src::Pattern::pack (it->previous);
                        burstBefore.extra[i] = src::Pattern::packExtra (it->previous);
                    }
            }
            lastRecordedMs = now;
        }
    }
    if (burstOpen && (now - lastRecordedMs > 1500 || ! recordNotes.load()))
    {
        burstOpen = false;
        if (burstPattern == engine.getSelectedPattern() && ! history.isEditing())
            history.pushUndo (burstBefore);
        sendChangeMessage();
    }
}

//==============================================================================
// Export
//==============================================================================
juce::String SourceweaverProcessor::suggestedExportName (int pattern) const
{
    const auto base = projectFile != juce::File() ? projectFile.getFileNameWithoutExtension() : juce::String ("Sourceweaver");
    return base + " pattern " + juce::String (pattern + 1);
}

juce::String SourceweaverProcessor::renderPattern (int pattern, const ExportOptions& opt, juce::AudioBuffer<float>& out)
{
    pattern = juce::jlimit (0, src::kNumPatterns - 1, pattern);
    if (opt.fx == ExportOptions::Fx::wetOnly && anyRecursiveOn())
    {
        // The wet stem: everything you hear (each module at its own dry/wet) minus the dry pattern.
        // Both renders use the same random seed and the effects' latency is removed, so they line up exactly.
        auto o = opt;
        o.fx = ExportOptions::Fx::wet;
        auto err = renderPattern (pattern, o, out);
        if (err.isNotEmpty()) return err;
        juce::AudioBuffer<float> dry;
        o.fx = ExportOptions::Fx::dry;
        err = renderPattern (pattern, o, dry);
        if (err.isNotEmpty()) return err;
        const int n = juce::jmin (out.getNumSamples(), dry.getNumSamples());
        for (int ch = 0; ch < 2; ++ch) out.addFrom (ch, 0, dry, ch, 0, n, -1.0f);
        return {};
    }
    auto off = std::make_unique<src::Engine>();
    constexpr int block = 512;
    off->prepare (opt.sampleRate, block);
    for (int s = 0; s < src::kNumSlots; ++s)
    {
        if (const auto* d = engine.getSample (s)) off->setSample (s, std::make_unique<src::SampleData> (*d));
        off->setSlotSettings (s, engine.getSlotSettings (s));
    }
    for (int r = 0; r < src::kNumRows; ++r)   // exports sound as you hear it: muted rows stay quiet
    {
        off->setRowMute (r, opt.onlyRow >= 0 ? r != opt.onlyRow : engine.getRowMute (r));
        off->setRowSolo (r, opt.onlyRow >= 0 ? false : engine.getRowSolo (r));
        off->setRowMidi (r, engine.getRowMidi (r));
    }
    off->getPattern (0).restore (engine.getPattern (pattern).capture());
    const float bpm = engine.isUsingHostTempo() ? engine.getEffectiveTempo() : engine.getTempo (pattern);
    off->setTempo (0, bpm);
    off->setQuantizeIndex (0, engine.getQuantizeIndex (pattern));
    off->setPatternQuarters (0, engine.getPatternQuarters (pattern));
    off->setLoopStart (0, engine.getLoopStart (pattern));
    off->setMasterVolume (engine.getMasterVolume());
    off->setSyncToHost (false);
    off->setRandomSeed (0x5eed);

    // Recursive's effects (wet / wet only): a copy of each Recursive with the same knobs, after the sequencer.
    // Each row plays into its own Recursive (its FX route); the rest goes around them, delayed by their latency.
    std::array<std::unique_ptr<mmfx::Chain>, kUnits> fx;
    std::unique_ptr<recursive::Modulation> fxMod;   // Recursive Mod's own copy, started from the top like the pattern
    int fxLatency = 0;
    const bool withFx = opt.fx != ExportOptions::Fx::dry && anyRecursiveOn();
    if (withFx)
    {
        if (modOn.load())
        {
            fxMod = std::make_unique<recursive::Modulation> (apvts);
            fxMod->prepare (opt.sampleRate);
            for (int i = 0; i < kMods; ++i) fxMod->setData (i, modData[(size_t) i]);
        }
        for (int u = 0; u < kUnits; ++u)
        {
            if (! recursiveOn[(size_t) u].load()) continue;
            auto& c = fx[(size_t) u];
            c = std::make_unique<mmfx::Chain>();
            applyRecursiveParams (unitRaw[(size_t) u], *c, getRecursiveOrder (u), getRecursiveTypes (u));
            c->prepare (opt.sampleRate, block);
            for (int sl = 0; sl < mmfx::Chain::kSlots; ++sl)   // each Morphic's wavetable (it stays put while we render)
                c->warpsAt[sl].wavetable.store (wtOwned[wtIndex (u, sl)].get());
            fxLatency = c->latency();
            std::vector<float> z ((size_t) block, 0.0f), z2 ((size_t) block, 0.0f);
            c->process (z.data(), z2.data(), block, {});   // settles the module order before the first note
            c->reset();
        }
    }
    std::array<bool, 128> held {};
    int heldCount = 0;
    float lastNote = 48.0f;
    bool midiSeen = false;
    double fxPos = 0.0;
    std::array<std::vector<float>, 4> sends;
    for (auto& v : sends) v.assign ((size_t) block, 0.0f);
    std::vector<float> aroundL, aroundR;   // the rows that go around the effects (not delayed yet)

    off->setPlaying (true);

    // One pass of the loop (from its start to the end).
    const auto frames = (long long) std::llround ((engine.getPatternSteps (pattern) - engine.getLoopStart (pattern)) * off->getSamplesPerStep());
    if (frames <= 0) return "The pattern has no length.";
    const auto maxTail = (long long) (kMaxTailSeconds * opt.sampleRate);

    std::vector<float> L, R;
    auto renderMore = [&] (long long count)
    {
        const auto from = (long long) L.size();
        L.resize ((size_t) (from + count));
        R.resize ((size_t) (from + count));
        if (withFx) { aroundL.resize ((size_t) (from + count)); aroundR.resize ((size_t) (from + count)); }
        for (long long p = from; p < from + count; p += block)
        {
            const int n = (int) std::min<long long> (block, from + count - p);
            if (! withFx)
            {
                off->process (L.data() + p, R.data() + p, n);
                continue;
            }
            off->setSends (sends[0].data(), sends[1].data(), sends[2].data(), sends[3].data());
            off->process (aroundL.data() + p, aroundR.data() + p, n);
            float* bl[kUnits] = { sends[0].data(), sends[2].data() };
            float* br[kUnits] = { sends[1].data(), sends[3].data() };
            mmfx::ProcessContext ctx;
            for (int k = 0; k < off->getNumMidiOut(); ++k)
            {
                const auto& e = off->getMidiOut()[k];
                const int note = e.data1 & 127;
                if ((e.status & 0xf0) == 0x90 && e.data2 > 0)
                {
                    if (! held[(size_t) note]) { held[(size_t) note] = true; ++heldCount; }
                    lastNote = (float) note;
                    midiSeen = true;
                    ctx.noteOn = true;
                }
                else if ((e.status & 0xf0) == 0x80 || (e.status & 0xf0) == 0x90)
                {
                    if (held[(size_t) note]) { held[(size_t) note] = false; --heldCount; }
                }
            }
            ctx.gate = heldCount > 0;
            ctx.note = lastNote;
            ctx.midiActive = midiSeen;
            ctx.bpm = bpm;
            ctx.playing = true;
            ctx.ppq = fxPos;
            const bool modding = fxMod != nullptr && fxMod->anyOn();
            const int step = modding ? 64 : n;   // the modulators move the knobs every 64 samples, as when it plays
            for (int o = 0, len = 0; o < n; o += len)
            {
                len = juce::jmin (step, n - o);
                mmfx::ProcessContext c = ctx;
                if (o > 0) c.noteOn = false;
                c.ppq = fxPos + (double) o * bpm / (60.0 * opt.sampleRate);
                if (modding)
                {
                    mmfx::ModClock mc;
                    mc.running = true;
                    mc.bpm = bpm;
                    mc.ppq = c.ppq;
                    fxMod->run (len, mc, (ctx.noteOn && o == 0) || (p == 0 && o == 0), false);
                    float lsum[64], rsum[64];   // the envelope followers hear everything, before the effects
                    for (int i = 0; i < len; ++i)
                    {
                        lsum[i] = aroundL[(size_t) (p + o + i)] + sends[0][(size_t) (o + i)] + sends[2][(size_t) (o + i)];
                        rsum[i] = aroundR[(size_t) (p + o + i)] + sends[1][(size_t) (o + i)] + sends[3][(size_t) (o + i)];
                    }
                    fxMod->listen (lsum, rsum, len);
                }
                for (int u = 0; u < kUnits; ++u)
                    if (fx[(size_t) u] != nullptr)
                    {
                        if (modding) applyRecursiveParams (unitRaw[(size_t) u], *fx[(size_t) u], getRecursiveOrder (u), getRecursiveTypes (u), fxMod.get());
                        fx[(size_t) u]->process (bl[u] + o, br[u] + o, len, c);
                    }
            }
            fxPos += (double) n * bpm / (60.0 * opt.sampleRate);
            // The effects' outputs; the rows of a Recursive that isn't there go around with the dry ones.
            for (int i = 0; i < n; ++i)
            {
                float wl = 0.0f, wr = 0.0f;
                for (int u = 0; u < kUnits; ++u)
                {
                    if (fx[(size_t) u] != nullptr) { wl += bl[u][i]; wr += br[u][i]; }
                    else { aroundL[(size_t) (p + i)] += bl[u][i]; aroundR[(size_t) (p + i)] += br[u][i]; }
                }
                L[(size_t) (p + i)] = wl;
                R[(size_t) (p + i)] = wr;
            }
        }
    };
    // With the effects: the rows around them arrive late by the latency (like the live sound), then the limiter.
    auto mixAround = [&]
    {
        if (! withFx) return;
        const auto total = (long long) L.size();
        for (long long i = total - 1; i >= 0; --i)
        {
            const long long src = i - fxLatency;
            if (src >= 0) { L[(size_t) i] += aroundL[(size_t) src]; R[(size_t) i] += aroundR[(size_t) src]; }
        }
        off->limit (L.data(), R.data(), (int) total);
    };

    long long start = fxLatency, length = frames;   // the effects arrive late by their latency: skip it
    if (opt.ringOut)
    {
        // One pass, then no new steps: let what's sounding ring out (until quiet, at most 30 s).
        renderMore (frames + fxLatency);
        off->getPattern (0).clear();
        long long quietFor = 0, tail = 0;
        const auto quietNeeded = (long long) (0.2 * opt.sampleRate);
        while (tail < maxTail && quietFor < quietNeeded)
        {
            const auto from = (long long) L.size();
            renderMore (block);
            tail += block;
            float peak = 0.0f;
            for (auto i = from; i < (long long) L.size(); ++i) peak = std::max ({ peak, std::abs (L[(size_t) i]), std::abs (R[(size_t) i]) });
            if (withFx)
                for (auto i = from; i < (long long) L.size(); ++i)
                    peak = std::max ({ peak, std::abs (aroundL[(size_t) i]), std::abs (aroundR[(size_t) i]) });
            quietFor = peak < 1.0e-4f ? quietFor + block : 0;
        }
        length = (long long) L.size() - fxLatency - std::max (0LL, quietFor - (long long) (0.05 * opt.sampleRate));
    }
    else
    {
        // Two passes, keep the second: sounds still ringing at the end are heard at the start,
        // so the file loops seamlessly.
        renderMore (frames * 2 + fxLatency);
        start = frames + fxLatency;
    }

    mixAround();
    out.setSize (2, (int) length);
    out.copyFrom (0, 0, L.data() + start, (int) length);
    out.copyFrom (1, 0, R.data() + start, (int) length);
    return {};
}

juce::String SourceweaverProcessor::exportWav (int pattern, const ExportOptions& opt, const juce::File& file)
{
    juce::AudioBuffer<float> buf;
    const auto err = renderPattern (pattern, opt, buf);
    if (err.isNotEmpty()) return err;

    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk()) return "Could not write " + file.getFullPathName();
    juce::WavAudioFormat wav;
    auto options = juce::AudioFormatWriterOptions().withSampleRate (opt.sampleRate).withNumChannels (2)
                                                   .withBitsPerSample (opt.bits == 16 ? 16 : opt.bits == 32 ? 32 : 24);
    if (opt.bits == 32) options = options.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
    auto writer = wav.createWriterFor (stream, options);
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()))
        return "Could not write " + file.getFullPathName();
    return {};
}

juce::String SourceweaverProcessor::exportMidi (int pattern, const juce::File& file)
{
    pattern = juce::jlimit (0, src::kNumPatterns - 1, pattern);
    constexpr int ppq = 960;
    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (ppq);

    const float bpm = engine.isUsingHostTempo() ? engine.getEffectiveTempo() : engine.getTempo (pattern);
    const double stepBeats = src::getNoteLength (engine.getQuantizeIndex (pattern)).beats;
    const int length = engine.getPatternLength (pattern);
    const int loopStart = engine.getLoopStart (pattern);   // the file starts at the loop start
    const double endTick = (engine.getPatternSteps (pattern) - loopStart) * stepBeats * ppq;   // (may end on a quarter step)

    juce::MidiMessageSequence conductor;
    auto name = juce::MidiMessage::textMetaEvent (3, suggestedExportName (pattern));
    conductor.addEvent (name, 0.0);
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / bpm)), 0.0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    conductor.addEvent (juce::MidiMessage::endOfTrack(), endTick);
    mf.addTrack (conductor);

    const auto& pat = engine.getPattern (pattern);
    for (int row = 0; row < src::kNumRows; ++row)
    {
        std::array<int, 16> lastMod;   // the mod wheel last sent on each channel (-1 = not yet)
        lastMod.fill (-1);
        juce::MidiMessageSequence track;
        const auto trackName = isSlotEmpty (row) && getSlotName (row).isEmpty() ? "Row " + juce::String (row + 1) : getSlotName (row);
        track.addEvent (juce::MidiMessage::textMetaEvent (3, trackName), 0.0);
        for (int col = loopStart; col < length; ++col)
        {
            const auto c = pat.get (row, col);
            if (! c.active) continue;
            int channel = 1;
            const int note = midiNoteForRow (row, c.pitch, channel);
            const auto vel = (juce::uint8) juce::jlimit (1, 127, (int) std::lround (c.volume * 127.0f));
            const double start = (col - loopStart) * stepBeats * ppq;
            // Repeat timing = several notes inside the step; stretch = one longer note.
            double len = stepBeats * ppq;
            int hits = 1;
            if (const int mask = src::hitMask (c); mask != 0)
            {
                // Sub-steps: a note at each chosen 24th of the step, each the step's own length.
                const double rowLen = (double) engine.getRowMidi (row).length;
                const double subLen = len * (double) c.length;
                const double subGate = engine.rowSendsMidi (row) ? subLen * rowLen : subLen - 1.0;
                const int subMod = juce::jlimit (0, 127, (int) std::lround ((c.pan + 1.0f) * 63.5f));
                for (int q = 0; q < src::kSubSteps; ++q)
                {
                    if (((mask >> q) & 1) == 0) continue;
                    const double on = start + q * len / src::kSubSteps;
                    if (engine.rowSendsMidi (row) && subMod != lastMod[(size_t) (channel - 1)])
                    {
                        track.addEvent (juce::MidiMessage::controllerEvent (channel, 1, subMod), on);
                        lastMod[(size_t) (channel - 1)] = subMod;
                    }
                    track.addEvent (juce::MidiMessage::noteOn (channel, note, vel), on);
                    track.addEvent (juce::MidiMessage::noteOff (channel, note), on + std::max (1.0, subGate));
                }
                continue;
            }
            if (c.timing >= 0)
            {
                const double t = src::getNoteLength (c.timing).beats * ppq;
                if (t < len - 1.0e-6) hits = std::max (1, (int) std::floor (len / t + 1.0e-9));
                len = t;
            }
            // The step's own length (dragged on the grid) makes the note longer or shorter.
            const double unit = len;
            const double cellLen = hits == 1 ? (double) c.length : 1.0;
            len *= cellLen;
            const double rowLen = (double) engine.getRowMidi (row).length;
            const double gate = engine.rowSendsMidi (row) ? (cellLen > 1.0 ? len - (1.0 - rowLen) * unit : len * rowLen) : len - 1.0;
            // MIDI rows: the step's pan is the mod wheel (sent just before the note).
            const int mod = juce::jlimit (0, 127, (int) std::lround ((c.pan + 1.0f) * 63.5f));
            for (int h = 0; h < hits; ++h)
            {
                const double on = start + h * unit;
                if (engine.rowSendsMidi (row) && mod != lastMod[(size_t) (channel - 1)])
                {
                    track.addEvent (juce::MidiMessage::controllerEvent (channel, 1, mod), on);
                    lastMod[(size_t) (channel - 1)] = mod;
                }
                track.addEvent (juce::MidiMessage::noteOn (channel, note, vel), on);
                track.addEvent (juce::MidiMessage::noteOff (channel, note), on + std::max (1.0, gate));
            }
        }
        track.updateMatchedPairs();
        track.addEvent (juce::MidiMessage::endOfTrack(), endTick);
        mf.addTrack (track);
    }

    file.deleteFile();
    juce::FileOutputStream os (file);
    if (! os.openedOk() || ! mf.writeTo (os, 1)) return "Could not write " + file.getFullPathName();
    return {};
}

juce::File SourceweaverProcessor::makeDragFile (int pattern, bool midi, juce::String& error)
{
    const auto dir = getUserFolder ("Output");
    auto file = dir.getChildFile (suggestedExportName (pattern) + (midi ? ".mid" : ".wav"));
    if (file.exists() && ! file.deleteFile()) file = dir.getNonexistentChildFile (suggestedExportName (pattern), midi ? ".mid" : ".wav");
    ExportOptions opt;
    opt.sampleRate = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
    error = midi ? exportMidi (pattern, file) : exportWav (pattern, opt, file);
    return error.isEmpty() ? file : juce::File();
}

std::vector<int> SourceweaverProcessor::stemRows (int pattern)
{
    std::vector<int> rows;
    const auto& pat = engine.getPattern (pattern);
    const int length = engine.getPatternLength (pattern);
    for (int r = 0; r < src::kNumRows; ++r)
    {
        if (! engine.rowAudible (r) || (isSlotEmpty (r) && ! engine.rowSendsMidi (r))) continue;
        for (int c = engine.getLoopStart (pattern); c < length; ++c)
            if (pat.get (r, c).active) { rows.push_back (r); break; }
    }
    return rows;
}

juce::String SourceweaverProcessor::exportWavWithFx (int pattern, ExportOptions opt, int fxMode, bool stems,
                                                     const juce::File& file, juce::StringArray& written)
{
    using Fx = ExportOptions::Fx;
    opt.fx = anyRecursiveOn() && fxMode == 1 ? Fx::wet : Fx::dry;
    if (! stems)
    {
        opt.onlyRow = -1;
        const auto err = exportWav (pattern, opt, file);
        if (err.isEmpty()) written.add (file.getFullPathName());
        return err;
    }
    // Stems: one file per row, all the same length, in a folder named after the file.
    const auto rows = stemRows (pattern);
    if (rows.empty()) return "No row plays in this pattern, so there are no stems to export.";
    const auto base = file.getFileNameWithoutExtension();
    const auto dir = file.getSiblingFile (base + " stems");
    if (! dir.createDirectory()) return "Could not create the folder " + dir.getFullPathName();
    for (int r : rows)
    {
        auto name = getSlotName (r);
        if (name.isEmpty()) name = "MIDI " + rowMidiText (r);
        name = juce::File::createLegalFileName (base + " row " + juce::String (r + 1).paddedLeft ('0', 2) + " " + name);
        const auto f = dir.getChildFile (name + ".wav");
        opt.onlyRow = r;
        const auto err = exportWav (pattern, opt, f);
        if (err.isNotEmpty()) return err;
        written.add (f.getFullPathName());
    }
    return {};
}

juce::StringArray SourceweaverProcessor::makeDragWavFiles (int pattern, juce::String& error)
{
    const auto dir = getUserFolder ("Output");
    const auto name = suggestedExportName (pattern);
    const int mode = anyRecursiveOn() ? exportFxMode : 0;
    const auto tag = mode == 1 ? juce::String (" wet") : juce::String();
    auto file = dir.getChildFile (name + tag + ".wav");
    if (exportStems)
        dir.getChildFile (name + tag + " stems").deleteRecursively();   // fresh stems each time
    else if (file.exists() && ! file.deleteFile())
        file = dir.getNonexistentChildFile (name + tag, ".wav");
    ExportOptions opt;
    opt.sampleRate = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
    juce::StringArray written;
    error = exportWavWithFx (pattern, opt, mode, exportStems, file, written);
    return written;
}

//==============================================================================
// Recording the output (standalone)
//==============================================================================
juce::String SourceweaverProcessor::startRecording (const juce::File& file)
{
    stopRecording();
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk()) return "Could not write " + file.getFullPathName();
    juce::WavAudioFormat wav;
    const double sr = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sr).withNumChannels (2)
                                                                               .withBitsPerSample (24));
    if (writer == nullptr) return "Could not write " + file.getFullPathName();
    if (! recThread.isThreadRunning()) recThread.startThread();
    recWriterOwner = std::make_unique<juce::AudioFormatWriter::ThreadedWriter> (writer.release(), recThread, 32768);
    recFile = file;
    recStart = juce::Time::getCurrentTime();
    recWriter.store (recWriterOwner.get());
    sendChangeMessage();
    return {};
}

void SourceweaverProcessor::stopRecording()
{
    if (recWriterOwner == nullptr) return;
    recWriter.store (nullptr);
    while (recBusy.load() != 0) juce::Thread::yield();   // the audio thread finishes its current write
    recWriterOwner.reset();                              // flushes and closes the file
    sendChangeMessage();
}
