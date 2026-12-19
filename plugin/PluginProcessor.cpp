#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "source/PatternTools.h"
#include "source/Timing.h"

#include <algorithm>
#include <map>

namespace
{
constexpr double kMaxSampleSeconds = 300.0;   // longer files are cut to 5 minutes for now
}

SourceweaverProcessor::SourceweaverProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "RECURSIVE", params::createLayout())
{
    const auto order = mmfx::Chain::defaultOrder();
    for (auto& o : recursiveOrder)
        for (int i = 0; i < mmfx::Chain::kSlots; ++i) o[(size_t) i].store (order[(size_t) i]);
    for (auto& t : recursiveTypes)
        for (int i = 0; i < mmfx::Chain::kSlots; ++i) t[(size_t) i].store (i);
    // Each Recursive's knobs by their plain IDs ("r2_drv_drive" is Recursive 2's "drv_drive"), and every
    // slot's knobs per module type ("s1_wrp_algo" = slot 1's Morphic "wrp_algo"; Morphic's own slot: "wrp_algo").
    for (auto* prm : getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (prm))
        {
            const auto id = r->getParameterID();
            const int unit = id.startsWith ("r2_") ? 1 : 0;
            const auto plain = unit == 1 ? id.substring (3) : id;
            auto* raw = apvts.getRawParameterValue (id);
            auto& u = unitRaw[(size_t) unit];
            u.raw[plain.toStdString()] = raw;
            if (id.startsWith ("usr"))   // the user scales are shared: both Recursives read them
                unitRaw[1].raw[id.toStdString()] = raw;
            const auto base = params::baseParamId (plain);
            const int t = params::typeOfParam (base);
            if (t < 0 || base.endsWith ("_on") || base.endsWith ("_mix")) continue;
            for (int sl = 0; sl < mmfx::Chain::kSlots; ++sl)
                if (params::slotParamId (sl, t, base) == plain) u.slot[(size_t) sl][(size_t) t][base.toStdString()] = raw;
        }
    formats.registerBasicFormats();
    loadPreferences();
    startTimerHz (30);
}

SourceweaverProcessor::~SourceweaverProcessor()
{
    stopTimer();
    stopRecording();
    recThread.stopThread (2000);
}

void SourceweaverProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    woodClick.prepare (sampleRate);
    for (auto& h : midiInHeld) h.store (0);   // no stuck MIDI lights after a restart
    scratch.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
    for (auto& ch : inputCopy) ch.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
    takeRate = sampleRate > 0 ? sampleRate : 48000.0;
    fxMaxBlock = juce::jlimit (64, 2048, samplesPerBlock);
    fxScratch.assign ((size_t) fxMaxBlock, 0.0f);
    pullRecursiveParams();
    for (auto& c : chains) c.prepare (takeRate, fxMaxBlock);
    // The sends: room for any block the host may send (bigger blocks just go through without them).
    const int sendSize = juce::jmax (8192, samplesPerBlock);
    for (auto& b : sendBuf) b.assign ((size_t) sendSize, 0.0f);
    fxLatency = chains[0].latency();
    for (auto& d : dryDelay) d.assign ((size_t) (fxLatency + sendSize + 1), 0.0f);
    dryDelayPos = 0;
    fxListen[0].assign ((size_t) fxMaxBlock, 0.0f);
    fxListen[1].assign ((size_t) fxMaxBlock, 0.0f);
    modulation.prepare (takeRate);
    fxNotesHeld = 0;
    fxHeld.fill (false);
    midiOutBuffer.ensureSize ((size_t) src::kMaxMidiOutEvents * 8);
}

void SourceweaverProcessor::collectMidiOut (int offset) noexcept
{
    const auto* ev = engine.getMidiOut();
    for (int k = 0; k < engine.getNumMidiOut(); ++k)
    {
        const juce::uint8 bytes[3] = { ev[k].status, ev[k].data1, ev[k].data2 };
        midiOutBuffer.addEvent (bytes, 3, offset + ev[k].offset);
    }
}

bool SourceweaverProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    const auto in = layouts.getMainInputChannelSet();   // the audio input (row recording); may be off
    return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono())
        && (in.isDisabled() || in == juce::AudioChannelSet::stereo() || in == juce::AudioChannelSet::mono());
}

void SourceweaverProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // Where the DAW is (the standalone app has no DAW to follow).
    src::HostPosition hp;
    if (wrapperType != wrapperType_Standalone)
        if (auto* ph = getPlayHead())
            if (const auto pos = ph->getPosition())
            {
                const auto bpm = pos->getBpm();
                const auto ppq = pos->getPpqPosition();
                if (bpm.hasValue() && *bpm > 0.0 && ppq.hasValue())
                {
                    hp.valid = true;
                    hp.playing = pos->getIsPlaying();
                    hp.bpm = *bpm;
                    hp.ppq = *ppq;
                }
            }
    // Render up to each incoming note, so notes are heard (and recorded) exactly where they were played.
    // Controllers go to a queue for the message thread.
    const int n = buffer.getNumSamples();
    int done = 0;
    fxSplit = anyRecursiveOn() && buffer.getNumChannels() >= 2 && n <= (int) sendBuf[0].size();
    midiOutBuffer.clear();

    // Keep the audio input before the sequencer writes its output over the same buffer.
    {
        const int inCh = getTotalNumInputChannels();
        const int len = juce::jmin (n, (int) inputCopy[0].size());
        float peak = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
        {
            auto& dst = inputCopy[(size_t) ch];
            if (inCh > 0 && len > 0)
            {
                const float* srcData = buffer.getReadPointer (juce::jmin (ch, inCh - 1));
                std::copy (srcData, srcData + len, dst.begin());
                for (int i = 0; i < len; ++i) peak = juce::jmax (peak, std::abs (dst[(size_t) i]));
            }
            else if (len > 0)
                std::fill (dst.begin(), dst.begin() + len, 0.0f);
        }
        const float lvl = inputLevel.load (std::memory_order_relaxed) * 0.9f;
        inputLevel.store (juce::jmax (lvl, peak), std::memory_order_relaxed);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    }
    blockPassStart = -1;
    blockBeatStart = -1;
    numPendingClicks = 0;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        noteMidiIn (m);
        if (m.isNoteOn())
        {
            const int at = juce::jlimit (done, n, meta.samplePosition);
            renderSegment (buffer, done, at - done, hp);
            done = at;
            handleNoteOn (m);
            fxMidi (m);
        }
        else if (m.isNoteOff() || m.isAllNotesOff() || m.isAllSoundOff())
            fxMidi (m);
        else if (m.isController())
        {
            int s1, n1, s2, n2;
            ccFifo.prepareToWrite (1, s1, n1, s2, n2);
            if (n1 > 0)
                ccQueue[(size_t) s1] = { (uint8_t) m.getChannel(), (uint8_t) m.getControllerNumber(), (uint8_t) m.getControllerValue() };
            ccFifo.finishedWrite (n1);
        }
    }
    renderSegment (buffer, done, n - done, hp);
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear (ch, 0, n);
    for (const auto meta : midiOutBuffer) fxMidi (meta.getMessage());   // the sequencer's own notes play Recursive too
    if (fxSplit || anyRecursiveOn()) processRecursive (buffer, n, hp);   // (fxSplit: the sends hold this block's rows)
    midi.clear();   // the input was used above; what goes out is the sequencer's notes
    midi.addEvents (midiOutBuffer, 0, n, 0);
    recordInput (buffer, n);

    // Recording the output (standalone). No locks: the writer is only deleted once we're out of here.
    recBusy.store (1);
    if (auto* w = recWriter.load())
    {
        const float* chans[2] = { buffer.getReadPointer (0), buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1)) };
        w->write (chans, n);
    }
    recBusy.store (0);
    renderClicks (buffer, n);   // the metronome: heard, but not in the effects or the recording
}

void SourceweaverProcessor::noteMidiIn (const juce::MidiMessage& m) noexcept
{
    if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        for (auto& h : midiInHeld) h.store (0, std::memory_order_relaxed);
        return;
    }
    if (! m.isNoteOn() && ! m.isNoteOff()) return;
    const int row = midiRow (m.getChannel(), m.getNoteNumber());
    if (row < 0) return;
    auto& held = midiInHeld[(size_t) row];
    if (m.isNoteOn())
    {
        held.fetch_add (1, std::memory_order_relaxed);
        midiInHits[(size_t) row].fetch_add (1, std::memory_order_relaxed);
    }
    else if (held.load (std::memory_order_relaxed) > 0)
        held.fetch_sub (1, std::memory_order_relaxed);
}

void SourceweaverProcessor::renderClicks (juce::AudioBuffer<float>& buffer, int n) noexcept
{
    if (numPendingClicks == 0 && ! woodClick.isActive()) return;
    float* L = buffer.getWritePointer (0);
    float* R = L;
    if (buffer.getNumChannels() > 1) R = buffer.getWritePointer (1);
    else if ((int) scratch.size() >= n) { std::fill (scratch.begin(), scratch.begin() + n, 0.0f); R = scratch.data(); }   // mono: one channel
    int pos = 0;
    for (int k = 0; k < numPendingClicks; ++k)
    {
        const int at = juce::jlimit (pos, n, pendingClicks[(size_t) k].offset);
        woodClick.render (L, R, pos, at);
        woodClick.trigger (pendingClicks[(size_t) k].accent);
        pos = at;
    }
    woodClick.render (L, R, pos, n);
    numPendingClicks = 0;
}

void SourceweaverProcessor::renderSegment (juce::AudioBuffer<float>& buffer, int start, int len, const src::HostPosition& hp) noexcept
{
    if (len <= 0) return;
    // The DAW's position moves on with the audio inside the block.
    auto hostAt = [&] (int offset)
    {
        auto h = hp;
        if (h.valid && h.playing) h.ppq += (double) offset * h.bpm / (60.0 * engine.getSampleRate());
        return h;
    };

    const int channels = buffer.getNumChannels();
    if (channels >= 2)
    {
        engine.setHostPosition (hostAt (start));
        if (fxSplit)   // Recursive in the void: each row into its own Recursive (or around them)
            engine.setSends (sendBuf[0].data() + start, sendBuf[1].data() + start, sendBuf[2].data() + start, sendBuf[3].data() + start);
        engine.process (buffer.getWritePointer (0) + start, buffer.getWritePointer (1) + start, len);
        collectMidiOut (start);
        for (int k = 0; k < engine.getNumClicks() && numPendingClicks < (int) pendingClicks.size(); ++k)
            pendingClicks[(size_t) numPendingClicks++] = { start + engine.getClicks()[k].offset, engine.getClicks()[k].accent };
        if (blockPassStart < 0 && engine.getPassStartOffset() >= 0) blockPassStart = start + engine.getPassStartOffset();
        if (blockBeatStart < 0 && engine.getBeatStartOffset() >= 0)
        {
            blockBeatStart = start + engine.getBeatStartOffset();
            blockBeatColumn = engine.getBeatStartColumn();
        }
    }
    else if (channels == 1)
    {
        // Mono host: render in chunks that fit the scratch buffer, then fold to mono.
        float* out = buffer.getWritePointer (0) + start;
        const int chunk = (int) scratch.size();
        for (int pos = 0; pos < len; pos += chunk)
        {
            const int l = juce::jmin (chunk, len - pos);
            engine.setHostPosition (hostAt (start + pos));
            engine.process (out + pos, scratch.data(), l);
            collectMidiOut (start + pos);
            for (int k = 0; k < engine.getNumClicks() && numPendingClicks < (int) pendingClicks.size(); ++k)
                pendingClicks[(size_t) numPendingClicks++] = { start + pos + engine.getClicks()[k].offset, engine.getClicks()[k].accent };
            if (blockPassStart < 0 && engine.getPassStartOffset() >= 0) blockPassStart = start + pos + engine.getPassStartOffset();
            if (blockBeatStart < 0 && engine.getBeatStartOffset() >= 0)
            {
                blockBeatStart = start + pos + engine.getBeatStartOffset();
                blockBeatColumn = engine.getBeatStartColumn();
            }
            for (int i = 0; i < l; ++i) out[pos + i] = 0.5f * (out[pos + i] + scratch[(size_t) i]);
        }
    }
}

juce::AudioProcessorEditor* SourceweaverProcessor::createEditor()
{
    return new SourceweaverEditor (*this);
}

//==============================================================================
juce::String SourceweaverProcessor::getSlotName (int slot) const
{
    return juce::isPositiveAndBelow (slot, src::kNumSlots) ? slotNames[(size_t) slot] : juce::String();
}

juce::File SourceweaverProcessor::getSlotFile (int slot) const
{
    return juce::isPositiveAndBelow (slot, src::kNumSlots) ? slotFiles[(size_t) slot] : juce::File();
}

bool SourceweaverProcessor::isAudioFile (const juce::File& f) const
{
    return f.existsAsFile() && f.hasFileExtension ("wav;aif;aiff;flac");
}

juce::Array<juce::File> SourceweaverProcessor::findAudioFiles (const juce::File& folder, bool includeSubfolders) const
{
    juce::Array<juce::File> result;
    for (const auto& entry : juce::RangedDirectoryIterator (folder, includeSubfolders, "*", juce::File::findFiles))
        if (isAudioFile (entry.getFile()))
            result.add (entry.getFile());

    struct ByName
    {
        static int compareElements (const juce::File& a, const juce::File& b)
        {
            return a.getFileName().compareNatural (b.getFileName());
        }
    } sorter;
    result.sort (sorter);
    return result;
}

juce::String SourceweaverProcessor::loadIntoSlot (int slot, const juce::File& file)
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return "No such slot.";

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) return file.getFileName() + ": not a readable audio file.";
    if (reader->lengthInSamples < 2 || reader->numChannels < 1) return file.getFileName() + ": file is empty.";

    const auto maxFrames = (juce::int64) (kMaxSampleSeconds * reader->sampleRate);
    const auto frames = juce::jmin (reader->lengthInSamples, maxFrames);
    const int channels = juce::jmin (2, (int) reader->numChannels);

    juce::AudioBuffer<float> buf (channels, (int) frames);
    if (! reader->read (&buf, 0, (int) frames, 0, true, channels > 1))
        return file.getFileName() + ": could not be read.";

    auto data = std::make_unique<src::SampleData>();
    data->numChannels = channels;
    data->numFrames = frames;
    data->sampleRate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
    for (int ch = 0; ch < channels; ++ch)
        data->channel[ch].assign (buf.getReadPointer (ch), buf.getReadPointer (ch) + frames);

    engine.setSample (slot, std::move (data));

    // A new file keeps the row's playback settings, but the trim belonged to the old file.
    auto settings = engine.getSlotSettings (slot);
    settings.start = 0.0f;
    settings.end = 1.0f;
    engine.setSlotSettings (slot, settings);

    slotNames[(size_t) slot] = file.getFileNameWithoutExtension();
    slotFiles[(size_t) slot] = file;
    roleOverride[(size_t) slot] = kAutoRole;   // a new sound: guess its drum role from its name again
    missing.erase (std::remove_if (missing.begin(), missing.end(), [slot] (const Missing& m) { return m.slot == slot; }),
                   missing.end());
    sendChangeMessage();
    return {};
}

int SourceweaverProcessor::addFiles (const juce::Array<juce::File>& files, juce::StringArray& errors)
{
    const auto countFree = [this] (int from)
    {
        int n = 0;
        for (int s = from; s < src::kNumSlots; ++s) n += isSlotEmpty (s) && ! isSlotMissing (s) ? 1 : 0;
        return n;
    };

    int loaded = 0, slot = 0;
    bool full = false;
    for (const auto& f : files)
    {
        const int free = countFree (slot);
        if (free == 0) { full = true; break; }
        for (const auto& g : filesForSlots (f, free, errors))
        {
            while (slot < src::kNumSlots && ! (isSlotEmpty (slot) && ! isSlotMissing (slot))) ++slot;
            if (slot >= src::kNumSlots) { full = true; break; }
            const auto err = loadIntoSlot (slot, g);
            if (err.isEmpty()) { ++loaded; ++slot; }
            else errors.add (err);
        }
    }
    if (full)
        errors.add ("The Source is full (" + juce::String (src::kNumSlots) + " slots), so some files were skipped.");
    return loaded;
}

int SourceweaverProcessor::loadFilesAt (int firstSlot, const juce::Array<juce::File>& files, juce::StringArray& errors)
{
    int loaded = 0, slot = juce::jmax (0, firstSlot);
    for (const auto& f : files)
    {
        if (slot >= src::kNumSlots)
        {
            errors.add ("Reached the last row, so some files were skipped.");
            break;
        }
        for (const auto& g : filesForSlots (f, src::kNumSlots - slot, errors))
        {
            const auto err = loadIntoSlot (slot, g);
            if (err.isEmpty()) { ++loaded; ++slot; }
            else errors.add (err);
        }
    }
    return loaded;
}

int SourceweaverProcessor::randomFromFolderTree (const juce::File& folder, juce::StringArray& errors)
{
    auto candidates = findAudioFiles (folder, true);
    if (candidates.isEmpty())
    {
        errors.add ("No audio files (.wav, .aif, .flac) in that folder or its subfolders.");
        return 0;
    }

    // Shuffle, then take files until all slots are filled (skipping any that fail to load).
    for (int i = candidates.size() - 1; i > 0; --i)
        candidates.swap (i, random.nextInt (i + 1));

    forgetMissing();
    int slot = 0;
    for (const auto& f : candidates)
    {
        if (slot >= src::kNumSlots) break;
        juce::StringArray ignored;   // unreadable files are simply skipped here
        for (const auto& g : filesForSlots (f, src::kNumSlots - slot, ignored))
            if (slot < src::kNumSlots && loadIntoSlot (slot, g).isEmpty()) ++slot;
    }
    for (int s = slot; s < src::kNumSlots; ++s) clearSlot (s);

    if (slot < src::kNumSlots)
        errors.add ("Only found " + juce::String (slot) + " usable files, so some rows are empty.");
    return slot;
}

juce::File SourceweaverProcessor::getSlicesFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Sourceweaver").getChildFile ("Waves");
}

int SourceweaverProcessor::sliceFileIntoSource (const juce::File& file, juce::StringArray& errors, const juce::File& outputRoot,
                                                bool randomPlaces)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) { errors.add (file.getFileName() + ": not a readable audio file."); return 0; }

    const auto maxFrames = (juce::int64) (20.0 * 60.0 * reader->sampleRate);   // up to 20 minutes
    const auto total = juce::jmin (reader->lengthInSamples, maxFrames);
    const auto sliceLen = total / src::kNumSlots;
    if (sliceLen < 64) { errors.add (file.getFileName() + ": too short to cut into " + juce::String (src::kNumSlots) + " slices."); return 0; }

    const int channels = juce::jmin (2, (int) reader->numChannels);
    const auto outDir = outputRoot.getChildFile (file.getFileNameWithoutExtension() + (randomPlaces ? " random slices" : " slices"));
    if (! outDir.createDirectory())
    {
        errors.add ("Could not create the folder " + outDir.getFullPathName());
        return 0;
    }

    juce::ignoreUnused (channels);
    forgetMissing();
    int loaded = 0;
    for (int s = 0; s < src::kNumSlots; ++s)
    {
        // In order: slice s is the s-th piece. At random: a piece of the same length from anywhere in the file.
        const auto start = randomPlaces ? (juce::int64) (random.nextDouble() * (double) (total - sliceLen))
                                        : (juce::int64) s * sliceLen;
        const auto out = outDir.getChildFile (file.getFileNameWithoutExtension() + (randomPlaces ? " random " : " ")
                                              + juce::String (s + 1).paddedLeft ('0', 2) + ".wav");
        if (! writeWavSlice (*reader, start, sliceLen, out, errors)) { clearSlot (s); continue; }
        const auto err = loadIntoSlot (s, out);
        if (err.isEmpty())
        {
            engine.setSlotSettings (s, {});   // plain playback: no trim, gain, fades or slicing left from before
            ++loaded;
        }
        else errors.add (err);
    }

    // A descending ladder: row 1 on step 1, row 2 on step 2, ... so Play runs through the slices in order.
    // Each step is as long as its slice sounds; every step has the default volume, pan and pitch.
    const double sliceSeconds = (double) sliceLen / reader->sampleRate;
    const double stepSeconds = engine.getSamplesPerStep() / juce::jmax (1.0, engine.getSampleRate());
    const float stepLen = juce::jlimit (src::kMinCellLength, src::kMaxCellLength,
                                        (float) (std::round (sliceSeconds / juce::jmax (1.0e-6, stepSeconds) * 4.0) / 4.0));
    history.begin();
    auto& pat = engine.getPattern();
    pat.clear();
    for (int s = 0; s < src::kNumSlots && s < gridColumns; ++s)
    {
        if (isSlotEmpty (s)) continue;
        src::CellValue v;
        v.active = true;
        v.length = stepLen;
        pat.set (s, s, v);
    }
    if (engine.getPatternLength() < src::kNumSlots) engine.setPatternLength (juce::jmin (gridColumns, src::kNumSlots));
    history.commit();
    sendChangeMessage();
    return loaded;
}

bool SourceweaverProcessor::writeWavSlice (juce::AudioFormatReader& reader, juce::int64 start, juce::int64 length,
                                        const juce::File& out, juce::StringArray& errors)
{
    const int channels = juce::jmin (2, (int) reader.numChannels);
    juce::AudioBuffer<float> buf (channels, (int) length);
    buf.clear();
    reader.read (&buf, 0, (int) length, start, true, channels > 1);

    out.deleteFile();
    std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (out));
    if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
    {
        errors.add ("Could not write " + out.getFullPathName());
        return false;
    }
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                   .withSampleRate (reader.sampleRate)
                                                   .withNumChannels (channels)
                                                   .withBitsPerSample (24));
    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()))
    {
        errors.add ("Could not write " + out.getFullPathName());
        return false;
    }
    return true;   // the writer closes the file when it goes away
}

double SourceweaverProcessor::getSliceSeconds() const
{
    const double tempo = engine.isFollowingHost() ? (double) engine.getEffectiveTempo() : (double) engine.getTempo();
    double beats = 1.0;
    switch (sliceToGrid)
    {
        case SliceToGrid::step: beats = src::getNoteLength (engine.getQuantizeIndex()).beats; break;
        case SliceToGrid::beat: beats = 1.0; break;
        case SliceToGrid::bar:  beats = 4.0; break;
        case SliceToGrid::off:  return 0.0;
    }
    return beats * 60.0 / juce::jmax (1.0, tempo);
}

juce::Array<juce::File> SourceweaverProcessor::filesForSlots (const juce::File& file, int maxCount, juce::StringArray& errors,
                                                           const juce::File& outputRoot)
{
    if (sliceToGrid == SliceToGrid::off || maxCount <= 0) return { file };

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->sampleRate <= 0) return { file };   // loading will report the problem

    const auto sliceFrames = (juce::int64) std::llround (getSliceSeconds() * reader->sampleRate);
    const auto total = juce::jmin (reader->lengthInSamples, (juce::int64) (20.0 * 60.0 * reader->sampleRate));
    if (sliceFrames < 64 || total <= sliceFrames + sliceFrames / 20) return { file };   // short sounds stay whole

    // Whole slices, plus the last piece if it's at least half a slice.
    auto count = total / sliceFrames + ((total % sliceFrames) >= sliceFrames / 2 ? 1 : 0);
    count = juce::jmin (count, (juce::int64) maxCount);

    const auto outDir = outputRoot.getChildFile (file.getFileNameWithoutExtension() + " grid slices");
    if (! outDir.createDirectory())
    {
        errors.add ("Could not create the folder " + outDir.getFullPathName());
        return { file };
    }
    juce::Array<juce::File> result;
    for (juce::int64 i = 0; i < count; ++i)
    {
        const auto start = i * sliceFrames;
        const auto out = outDir.getChildFile (file.getFileNameWithoutExtension() + " "
                                              + juce::String ((int) i + 1).paddedLeft ('0', 2) + ".wav");
        if (writeWavSlice (*reader, start, juce::jmin (sliceFrames, total - start), out, errors))
            result.add (out);
    }
    return result;
}

void SourceweaverProcessor::resetSlotInfo (int slot)
{
    engine.setSample (slot, nullptr);
    engine.setSlotSettings (slot, {});
    slotNames[(size_t) slot] = juce::String();
    slotFiles[(size_t) slot] = juce::File();
    roleOverride[(size_t) slot] = kAutoRole;
    missing.erase (std::remove_if (missing.begin(), missing.end(), [slot] (const Missing& m) { return m.slot == slot; }),
                   missing.end());
}

void SourceweaverProcessor::clearSlot (int slot)
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;
    resetSlotInfo (slot);
    sendChangeMessage();
}

void SourceweaverProcessor::clearSource()
{
    for (int s = 0; s < src::kNumSlots; ++s) resetSlotInfo (s);
    sendChangeMessage();
}

src::DrumRole SourceweaverProcessor::getDrumRole (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return src::DrumRole::none;
    const int o = roleOverride[(size_t) slot];
    if (o != kAutoRole) return (src::DrumRole) juce::jlimit (-1, src::kNumDrumRoles - 1, o);
    const auto out = engine.getRowMidi (slot).output;
    if (slotNames[(size_t) slot].isEmpty() && engine.rowSendsMidi (slot)
        && (isMidiOnly() || out == src::RowOutput::midi || out == src::RowOutput::both))
    {
        // A MIDI row: guess from the General MIDI drum map (what most drum machines use).
        using R = src::DrumRole;
        switch (engine.getRowMidi (slot).note)
        {
            case 35: case 36:          return R::kick;
            case 38: case 40:          return R::snare;
            case 39:                   return R::clap;
            case 37:                   return R::rim;
            case 42: case 44:          return R::closedHat;
            case 46:                   return R::openHat;
            case 49: case 51: case 52: case 55: case 57: case 59: return R::cymbal;
            case 41: case 43:          return R::lowTom;
            case 45: case 47:          return R::midTom;
            case 48: case 50:          return R::highTom;
            case 56:                   return R::cowbell;
            case 69: case 70: case 82: return R::shaker;
            case 60: case 61: case 62: case 63: case 64: return R::conga;
            default:                   return R::none;
        }
    }
    if (slotNames[(size_t) slot].isEmpty()) return src::DrumRole::none;
    return src::guessDrumRole (slotNames[(size_t) slot].toStdString());
}

void SourceweaverProcessor::setDrumRoleOverride (int slot, int role)
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;
    roleOverride[(size_t) slot] = role == kAutoRole ? kAutoRole : juce::jlimit (-1, src::kNumDrumRoles - 1, role);
    sendChangeMessage();
}

//==============================================================================
// Patterns
//==============================================================================
void SourceweaverProcessor::selectPattern (int index)
{
    index = juce::jlimit (0, src::kNumPatterns - 1, index);
    if (index == engine.getSelectedPattern()) return;
    history.commit();
    engine.selectPattern (index);
    history.setPattern (engine.getPattern());
    sendChangeMessage();
}

bool SourceweaverProcessor::isPatternEmpty (int index)
{
    const auto& p = engine.getPattern (index);
    for (int r = 0; r < src::kNumRows; ++r)
        for (int c = 0; c < src::kNumSteps; ++c)
            if (p.get (r, c).active) return false;
    return true;
}

//==============================================================================
// Saving and loading
//==============================================================================
juce::File SourceweaverProcessor::getUserFolder (const juce::String& sub)
{
    const auto root = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Sourceweaver");
    for (auto name : { "Projects", "Patterns", "Sources", "MIDI", "Waves", "Output" })
        root.getChildFile (name).createDirectory();
    return sub.isEmpty() ? root : root.getChildFile (sub);
}

juce::ValueTree SourceweaverProcessor::slotToTree (int slot, const juce::File& savedAs) const
{
    const auto s = engine.getSlotSettings (slot);
    const auto file = slotFiles[(size_t) slot];
    juce::ValueTree t ("Slot");
    t.setProperty ("index", slot, nullptr);
    t.setProperty ("name", slotNames[(size_t) slot], nullptr);
    t.setProperty ("file", file.getFullPathName(), nullptr);
    if (savedAs != juce::File())
        t.setProperty ("relative", file.getRelativePathFrom (savedAs.getParentDirectory()).replaceCharacter ('\\', '/'), nullptr);
    t.setProperty ("playback", s.loop ? "loop" : "oneshot", nullptr);
    t.setProperty ("pitchMode", s.pitchMode == src::PitchMode::independent ? "independent" : "tape", nullptr);
    t.setProperty ("voiceMode", s.voiceMode == src::VoiceMode::overlap ? "overlap" : "cut", nullptr);
    t.setProperty ("maxNotes", s.overlapVoices, nullptr);
    t.setProperty ("subHits", s.subHitsContinue ? "continue" : "restart", nullptr);
    t.setProperty ("fx", s.fxRoute, nullptr);   // which Recursive the row plays into (0 = 1, 1 = 2, 2 = both, 3 = dry)
    t.setProperty ("fadeIn", s.fadeInMs, nullptr);
    t.setProperty ("fadeOut", s.fadeOutMs, nullptr);
    t.setProperty ("start", s.start, nullptr);
    t.setProperty ("end", s.end, nullptr);
    t.setProperty ("gain", s.gainDb, nullptr);
    if (s.slices > 0) t.setProperty ("slices", s.slices, nullptr);
    if (roleOverride[(size_t) slot] != kAutoRole) t.setProperty ("drumRole", roleOverride[(size_t) slot], nullptr);
    return t;
}

void SourceweaverProcessor::loadSlotFromTree (const juce::ValueTree& t, const juce::File& loadedFrom)
{
    const int slot = t.getProperty ("index", -1);
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;

    src::SlotSettings s;
    s.loop = t.getProperty ("playback").toString() == "loop";
    s.pitchMode = t.getProperty ("pitchMode").toString() == "independent" ? src::PitchMode::independent : src::PitchMode::tape;
    s.voiceMode = t.getProperty ("voiceMode").toString() == "overlap" ? src::VoiceMode::overlap : src::VoiceMode::cut;
    s.overlapVoices = t.getProperty ("maxNotes", 4);
    s.subHitsContinue = t.getProperty ("subHits").toString() == "continue";   // older projects: restart, as they sounded
    s.fxRoute = juce::jlimit (0, (int) src::fxRouteCount - 1, (int) t.getProperty ("fx", 0));   // older projects: Recursive 1
    s.fadeInMs = t.getProperty ("fadeIn", 0.0f);
    s.fadeOutMs = t.getProperty ("fadeOut", 0.0f);
    s.start = t.getProperty ("start", 0.0f);
    s.end = t.getProperty ("end", 1.0f);
    s.gainDb = t.getProperty ("gain", 0.0f);
    s.slices = t.getProperty ("slices", 0);

    // Try the saved full path, then the path next to the loaded file (for projects moved with their sounds).
    juce::File file (t.getProperty ("file").toString());
    const auto rel = t.getProperty ("relative").toString();
    if (! file.existsAsFile() && rel.isNotEmpty() && loadedFrom != juce::File())
    {
        const auto beside = loadedFrom.getParentDirectory().getChildFile (rel);
        if (beside.existsAsFile()) file = beside;
    }

    resetSlotInfo (slot);
    const int role = t.getProperty ("drumRole", kAutoRole);
    if (file.existsAsFile() && loadIntoSlot (slot, file).isEmpty())
    {
        engine.setSlotSettings (slot, s);   // after loading (loading resets the trim)
        roleOverride[(size_t) slot] = role;
        return;
    }
    roleOverride[(size_t) slot] = role;
    // Missing: keep its name, file and settings so it can be found later (and saved again unchanged).
    engine.setSlotSettings (slot, s);
    slotFiles[(size_t) slot] = juce::File (t.getProperty ("file").toString());
    slotNames[(size_t) slot] = t.getProperty ("name").toString();
    if (slotNames[(size_t) slot].isEmpty()) slotNames[(size_t) slot] = slotFiles[(size_t) slot].getFileNameWithoutExtension();
    missing.push_back ({ slot, slotFiles[(size_t) slot] });
}

bool SourceweaverProcessor::isSlotMissing (int slot) const
{
    for (const auto& m : missing)
        if (m.slot == slot) return true;
    return false;
}

void SourceweaverProcessor::forgetMissing()
{
    for (const auto& m : std::vector<Missing> (missing))
    {
        slotNames[(size_t) m.slot] = juce::String();
        slotFiles[(size_t) m.slot] = juce::File();
        engine.setSlotSettings (m.slot, {});
    }
    missing.clear();
    sendChangeMessage();
}

int SourceweaverProcessor::relinkMissing (const juce::File& folder)
{
    if (missing.empty() || ! folder.isDirectory()) return 0;
    std::map<juce::String, juce::File> byName;
    for (const auto& f : findAudioFiles (folder, true))
        byName.emplace (f.getFileName().toLowerCase(), f);

    int found = 0;
    for (const auto& m : std::vector<Missing> (missing))
    {
        const auto it = byName.find (m.file.getFileName().toLowerCase());
        if (it == byName.end()) continue;
        const auto keep = engine.getSlotSettings (m.slot);
        const int keepRole = roleOverride[(size_t) m.slot];
        if (loadIntoSlot (m.slot, it->second).isEmpty())
        {
            engine.setSlotSettings (m.slot, keep);
            roleOverride[(size_t) m.slot] = keepRole;
            ++found;
        }
    }
    sendChangeMessage();
    return found;
}

juce::ValueTree SourceweaverProcessor::sourceToTree (const juce::File& savedAs)
{
    juce::ValueTree t ("Source");
    for (int s = 0; s < src::kNumSlots; ++s)
        if (! isSlotEmpty (s) || isSlotMissing (s))
            t.appendChild (slotToTree (s, savedAs), nullptr);

    // Each row's MIDI note settings (only the ones changed from the default).
    juce::ValueTree rows ("MidiRows");
    for (int r = 0; r < src::kNumRows; ++r)
    {
        const auto m = engine.getRowMidi (r);
        const src::RowMidi d = defaultRowMidi (r);
        if (m.output == d.output && m.channel == d.channel && m.note == d.note && std::abs (m.length - d.length) < 1.0e-4f)
            continue;
        juce::ValueTree row ("Row");
        row.setProperty ("index", r, nullptr);
        row.setProperty ("output", (int) m.output, nullptr);
        row.setProperty ("channel", m.channel, nullptr);
        row.setProperty ("note", m.note, nullptr);
        row.setProperty ("length", m.length, nullptr);
        rows.appendChild (row, nullptr);
    }
    if (rows.getNumChildren() > 0) t.appendChild (rows, nullptr);
    return t;
}

juce::ValueTree SourceweaverProcessor::patternToTree (int p, const juce::File&)
{
    juce::ValueTree t ("Pattern");
    t.setProperty ("index", p, nullptr);
    t.setProperty ("tempo", engine.getTempo (p), nullptr);
    t.setProperty ("grid", src::getNoteLength (engine.getQuantizeIndex (p)).name, nullptr);
    t.setProperty ("length", engine.getPatternLength (p), nullptr);
    if (engine.getLoopStart (p) > 0) t.setProperty ("loopStart", engine.getLoopStart (p), nullptr);
    const auto& pat = engine.getPattern (p);
    for (int r = 0; r < src::kNumRows; ++r)
        for (int c = 0; c < src::kNumSteps; ++c)
        {
            const auto v = pat.get (r, c);
            if (! v.active) continue;
            juce::ValueTree cell ("Cell");
            cell.setProperty ("row", r, nullptr);
            cell.setProperty ("step", c, nullptr);
            cell.setProperty ("volume", v.volume, nullptr);
            cell.setProperty ("pan", v.pan, nullptr);
            cell.setProperty ("pitch", v.pitch, nullptr);
            if (v.probability < 1.0f) cell.setProperty ("chance", v.probability, nullptr);
            if (v.timing >= 0) cell.setProperty ("timing", src::getNoteLength (v.timing).name, nullptr);
            if (std::abs (v.length - 1.0f) > 1.0e-4f) cell.setProperty ("length", v.length, nullptr);
            if (v.slice >= 0) cell.setProperty ("slice", v.slice, nullptr);
        if (v.hits != 0) cell.setProperty ("hits24", v.hits, nullptr);   // 24ths of the step
            t.appendChild (cell, nullptr);
        }
    return t;
}

juce::String SourceweaverProcessor::loadPatternTree (int p, const juce::ValueTree& tree)
{
    auto t = tree.hasType ("Pattern") ? tree : tree.getChildWithName ("Pattern");
    if (! t.isValid()) return "This is not a Sourceweaver pattern.";

    engine.setTempo (p, (float) t.getProperty ("tempo", src::kDefaultTempo));
    const int q = src::findNoteLength (t.getProperty ("grid", "1/16").toString().toRawUTF8());
    engine.setQuantizeIndex (p, q >= 0 ? q : src::getDefaultQuantizeIndex());
    engine.setPatternLength (p, (int) t.getProperty ("length", src::kDefaultSteps));   // (whole steps: a "quarters" length from 16 Dec rounds up)
    engine.setLoopStart (p, (int) t.getProperty ("loopStart", 0));

    src::CellGrid grid {};
    for (const auto& cell : t)
    {
        if (! cell.hasType ("Cell")) continue;
        const int r = cell.getProperty ("row", -1), c = cell.getProperty ("step", -1);
        if (! juce::isPositiveAndBelow (r, src::kNumRows) || ! juce::isPositiveAndBelow (c, src::kNumSteps)) continue;
        src::CellValue v;
        v.active = true;
        v.volume = cell.getProperty ("volume", 0.8f);
        v.pan = cell.getProperty ("pan", 0.0f);
        v.pitch = cell.getProperty ("pitch", 0.0f);
        v.probability = cell.getProperty ("chance", 1.0f);
        v.timing = cell.hasProperty ("timing") ? src::findNoteLength (cell.getProperty ("timing").toString().toRawUTF8()) : -1;
        v.length = cell.getProperty ("length", 1.0f);
        v.slice = cell.getProperty ("slice", -1);
        if (cell.hasProperty ("hits24")) v.hits = juce::jlimit (0, src::kAllHits, (int) cell.getProperty ("hits24"));
        else if (cell.hasProperty ("hits8")) v.hits = src::hitsFromEighths (juce::jlimit (0, 255, (int) cell.getProperty ("hits8")));
        else
        {
            // Saved by the first sub-step version: quarters of the step (quarter q = 24th 6q).
            const int quarters = juce::jlimit (0, 15, (int) cell.getProperty ("hits", 0));
            v.hits = 0;
            for (int q = 0; q < 4; ++q) if ((quarters >> q) & 1) v.hits |= 1 << (6 * q);
        }
        grid[(size_t) src::cellIndex (r, c)] = v;
    }
    src::writeGrid (engine.getPattern (p), grid);
    sendChangeMessage();
    return {};
}

juce::String SourceweaverProcessor::loadSourceTree (const juce::ValueTree& tree, const juce::File& loadedFrom)
{
    auto t = tree.hasType ("Source") ? tree : tree.getChildWithName ("Source");
    if (! t.isValid()) return "This is not a Sourceweaver Source.";
    missing.clear();
    for (int s = 0; s < src::kNumSlots; ++s) resetSlotInfo (s);
    for (const auto& slot : t)
        if (slot.hasType ("Slot")) loadSlotFromTree (slot, loadedFrom);

    for (int r = 0; r < src::kNumRows; ++r) engine.setRowMidi (r, defaultRowMidi (r));
    for (const auto& row : t.getChildWithName ("MidiRows"))
    {
        const int r = row.getProperty ("index", -1);
        if (! juce::isPositiveAndBelow (r, src::kNumRows)) continue;
        src::RowMidi m = defaultRowMidi (r);
        m.output = (src::RowOutput) juce::jlimit (0, 3, (int) row.getProperty ("output", 0));
        m.channel = row.getProperty ("channel", m.channel);
        m.note = row.getProperty ("note", m.note);
        m.length = row.getProperty ("length", m.length);
        engine.setRowMidi (r, m);
    }
    sendChangeMessage();
    return {};
}

juce::ValueTree SourceweaverProcessor::projectToTree (const juce::File& savedAs)
{
    juce::ValueTree t ("SourceweaverProject");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("selectedPattern", engine.getSelectedPattern(), nullptr);
    t.setProperty ("masterVolume", engine.getMasterVolume(), nullptr);
    t.setProperty ("syncToHost", engine.getSyncToHost(), nullptr);
    t.setProperty ("sliceToGrid", (int) sliceToGrid, nullptr);
    if (gridColumns != src::kDefaultSteps) t.setProperty ("gridColumns", gridColumns, nullptr);
    t.setProperty ("gridSize", src::getNoteLength (drawGridIndex).name, nullptr);   // at Speed 1x (1/16 = one column)
    {
        juce::StringArray mutes, solos;
        for (int r = 0; r < src::kNumRows; ++r)
        {
            if (engine.getRowMute (r)) mutes.add (juce::String (r));
            if (engine.getRowSolo (r)) solos.add (juce::String (r));
        }
        if (! mutes.isEmpty()) t.setProperty ("mutedRows", mutes.joinIntoString (","), nullptr);
        if (! solos.isEmpty()) t.setProperty ("soloedRows", solos.joinIntoString (","), nullptr);
    }
    t.appendChild (sourceToTree (savedAs), nullptr);
    juce::ValueTree patterns ("Patterns");
    for (int p = 0; p < src::kNumPatterns; ++p)
        patterns.appendChild (patternToTree (p, savedAs), nullptr);
    t.appendChild (patterns, nullptr);
    t.appendChild (mappingsToTree(), nullptr);
    t.appendChild (recursiveToTree(), nullptr);
    return t;
}

juce::String SourceweaverProcessor::loadProjectTree (const juce::ValueTree& t, const juce::File& loadedFrom)
{
    if (! t.hasType ("SourceweaverProject") && ! t.hasType ("SourcererProject")) return "This is not a Sourceweaver project.";
    engine.setPlaying (false);
    engine.setMasterVolume ((float) t.getProperty ("masterVolume", 0.8f));
    engine.setSyncToHost ((bool) t.getProperty ("syncToHost", true));
    sliceToGrid = (SliceToGrid) juce::jlimit (0, 3, (int) t.getProperty ("sliceToGrid", 0));
    loadMappings (t.getChildWithName ("MidiMap"));   // a project without mappings keeps the current ones
    gridColumns = juce::jlimit (src::kDefaultSteps, src::kNumSteps, (int) t.getProperty ("gridColumns", src::kDefaultSteps));
    src::setGridColumns (gridColumns);
    const int oldDrawGrid = src::findNoteLength (t.getProperty ("drawGrid", "").toString().toRawUTF8());
    {
        const int dg = src::findNoteLength (t.getProperty ("gridSize", "").toString().toRawUTF8());
        drawGridIndex = dg >= 0 ? dg : -1;   // -1: older projects, converted below
        juce::StringArray mutes, solos;
        mutes.addTokens (t.getProperty ("mutedRows", "").toString(), ",", "");
        solos.addTokens (t.getProperty ("soloedRows", "").toString(), ",", "");
        for (int r = 0; r < src::kNumRows; ++r)
        {
            engine.setRowMute (r, mutes.contains (juce::String (r)));
            engine.setRowSolo (r, solos.contains (juce::String (r)));
        }
    }

    for (int p = 0; p < src::kNumPatterns; ++p)
    {
        engine.getPattern (p).clear();
        engine.setTempo (p, src::kDefaultTempo);
        engine.setQuantizeIndex (p, src::getDefaultQuantizeIndex());
        engine.setPatternLength (p, src::kDefaultSteps);
        engine.setLoopStart (p, 0);
    }
    for (const auto& pt : t.getChildWithName ("Patterns"))
    {
        const int p = pt.getProperty ("index", -1);
        if (juce::isPositiveAndBelow (p, src::kNumPatterns)) loadPatternTree (p, pt);
    }
    loadSourceTree (t.getChildWithName ("Source").isValid() ? t.getChildWithName ("Source") : juce::ValueTree ("Source"),
                    loadedFrom);

    loadRecursive (t.getChildWithName ("Recursive"));
    engine.selectPattern ((int) t.getProperty ("selectedPattern", 0));
    if (drawGridIndex < 0)
    {
        // Older projects measured the Grid against the Speed; now it is measured at Speed 1x (1/16 = one column).
        // Keep the same number of columns per drawn step.
        drawGridIndex = src::getDefaultQuantizeIndex();
        if (oldDrawGrid >= 0)
        {
            const double cols = src::getNoteLength (oldDrawGrid).beats / src::getNoteLength (engine.getQuantizeIndex()).beats;
            for (int i = 0; i < src::getNumNoteLengths(); ++i)
                if (std::abs (src::getNoteLength (i).beats - cols * 0.25) < 1.0e-6) drawGridIndex = i;
        }
    }
    history.setPattern (engine.getPattern());
    sendChangeMessage();
    return {};
}

juce::String SourceweaverProcessor::saveToFile (const juce::ValueTree& t, const juce::File& file)
{
    const auto xml = t.createXml();
    if (xml == nullptr || ! xml->writeTo (file)) return "Could not save " + file.getFullPathName();
    return {};
}

juce::String SourceweaverProcessor::loadFile (const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr) return file.getFileName() + ": could not be read.";
    const auto t = juce::ValueTree::fromXml (*xml);

    if (t.hasType ("SourceweaverProject") || t.hasType ("SourcererProject"))   // older files used the old name
    {
        const auto err = loadProjectTree (t, file);
        if (err.isEmpty()) projectFile = file;
        return err;
    }
    if (t.hasType ("SourceweaverPattern") || t.hasType ("SourcererPattern") || t.hasType ("Pattern"))
    {
        history.begin();   // loading a pattern can be undone
        const auto err = loadPatternTree (engine.getSelectedPattern(), t);
        history.commit();
        return err;
    }
    if (t.hasType ("SourceweaverSource") || t.hasType ("SourcererSource") || t.hasType ("Source"))
        return loadSourceTree (t, file);
    return file.getFileName() + ": not a Sourceweaver file.";
}

void SourceweaverProcessor::newProject()
{
    loadProjectTree (juce::ValueTree ("SourceweaverProject"));
    projectFile = juce::File();
}

void SourceweaverProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto t = projectToTree();
    if (projectFile != juce::File()) t.setProperty ("openProject", projectFile.getFullPathName(), nullptr);
    if (const auto xml = t.createXml())
        copyXmlToBinary (*xml, dest);
}

void SourceweaverProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    const auto t = juce::ValueTree::fromXml (*xml);
    if (wrapperType == wrapperType_Standalone && ! applyingLastState)
    {
        // The app starts fresh; what was open last time waits for File > Load last state.
        lastState = t;
        return;
    }
    // Loading reads sample files, so do it on the message thread.
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        applyState (t);
    else
        juce::MessageManager::callAsync ([this, t] { applyState (t); });
}

void SourceweaverProcessor::applyState (const juce::ValueTree& state)
{
    loadProjectTree (state);
    const juce::File open (state.getProperty ("openProject").toString());
    projectFile = open.existsAsFile() ? open : juce::File();
}

juce::String SourceweaverProcessor::loadLastState()
{
    if (! lastState.isValid()) return "There is no earlier session to load.";
    const auto err = loadProjectTree (lastState);
    if (err.isEmpty())
    {
        const juce::File open (lastState.getProperty ("openProject").toString());
        projectFile = open.existsAsFile() ? open : juce::File();
    }
    return err;
}

//==============================================================================
// Grid width
//==============================================================================
double SourceweaverProcessor::drawGridColumns() const
{
    // The Grid is measured at Speed 1x, where a column is a 1/16: the Speed never changes what is drawn.
    return src::getNoteLength (drawGridIndex).beats / 0.25;
}

void SourceweaverProcessor::setGridColumns (int columns, bool trim)
{
    gridColumns = juce::jlimit (src::kDefaultSteps, src::kNumSteps, columns);   // 32 to 64 columns (one per step past 32)
    src::setGridColumns (gridColumns);
    // Back to 32: patterns that were longer end at the edge again (their steps are kept).
    for (int p = 0; p < src::kNumPatterns && trim; ++p)
    {
        if (engine.getPatternLength (p) > gridColumns) engine.setPatternLength (p, gridColumns);
        engine.setLoopStart (p, engine.getLoopStart (p));
    }
    sendChangeMessage();
}

//==============================================================================
// Recording into rows (takes)
//==============================================================================
juce::File SourceweaverProcessor::getTakesFolder()
{
    auto f = getUserFolder ({}).getChildFile ("Recordings");
    f.createDirectory();
    return f;
}

void SourceweaverProcessor::prepareTakeBuffers()
{
    // Room for the longest pattern (64 steps) at the current tempo, with some spare for tempo changes.
    const double rate = takeRate > 0 ? takeRate : 48000.0;
    const double want = engine.getSamplesPerStep() * (double) src::kNumSteps * 1.25;
    const auto frames = (size_t) juce::jlimit (rate, rate * 180.0, want);
    for (auto& ch : takeBuf)
        if (ch.size() < frames) ch.assign (frames, 0.0f);
}

void SourceweaverProcessor::setRowArmed (int row, bool armed)
{
    if (! juce::isPositiveAndBelow (row, src::kNumRows)) return;
    const auto bit = (juce::uint32) 1u << row;
    if (armed)
    {
        if (getTakeState() == TakeState::idle)
        {
            prepareTakeBuffers();
            takeFrames.store (0);
            takeState.store ((int) TakeState::waiting);
        }
        armedRows.fetch_or (bit);
    }
    else
    {
        const auto left = armedRows.fetch_and (~bit) & ~bit;
        if (left == 0 && getTakeState() != TakeState::done) takeState.store ((int) TakeState::idle);
    }
    sendChangeMessage();
}

float SourceweaverProcessor::getTakeProgress() const
{
    const auto target = takeTarget.load();
    return getTakeState() == TakeState::recording && target > 0 ? (float) takeFrames.load() / (float) target : 0.0f;
}

void SourceweaverProcessor::recordInput (const juce::AudioBuffer<float>&, int n) noexcept
{
    auto state = (TakeState) takeState.load (std::memory_order_acquire);
    if (state == TakeState::idle || state == TakeState::done) return;
    if (! engine.isRunning())
    {
        // Stopped before the take was complete: wait for the next start.
        if (state == TakeState::recording) { takeFrames.store (0); takeState.store ((int) TakeState::waiting); }
        return;
    }
    int from = 0;
    if (state == TakeState::waiting)
    {
        // Armed while stopped: starts with the transport. Armed while playing: starts on the next beat.
        // Either way it records exactly one pass of the pattern from there.
        if (blockBeatStart < 0 || armedRows.load() == 0) return;
        const int loopStart = engine.getPlayingLoopStart();
        const int steps = juce::jlimit (1, src::kNumSteps, engine.getPlayingLength() - loopStart);   // one pass of the loop
        takeLoopStart.store (loopStart);
        const auto cap = (long long) takeBuf[0].size();
        takeRows.store (armedRows.load());
        takePattern.store (engine.getPlayingIndex());
        takeSteps.store (steps);
        takeStartColumn.store (juce::jlimit (0, steps - 1, blockBeatColumn - loopStart));   // counted from the loop start
        takeTarget.store (juce::jmin (cap, (long long) std::llround ((double) steps * engine.getPlayingSamplesPerStep())));
        takeFrames.store (0);
        takeState.store ((int) TakeState::recording);
        state = TakeState::recording;
        from = blockBeatStart;
    }
    const auto target = takeTarget.load();
    auto pos = takeFrames.load();
    const int avail = juce::jmin (n, (int) inputCopy[0].size());
    const int count = (int) juce::jmin ((long long) juce::jmax (0, avail - from), target - pos);
    if (count > 0)
    {
        for (int ch = 0; ch < 2; ++ch)
            std::copy (inputCopy[ch].begin() + from, inputCopy[ch].begin() + from + count, takeBuf[ch].begin() + pos);
        pos += count;
        takeFrames.store (pos);
    }
    if (pos >= target) takeState.store ((int) TakeState::done, std::memory_order_release);
}

void SourceweaverProcessor::collectTake()
{
    if (getTakeState() != TakeState::done) return;
    const auto frames = (int) takeFrames.load();
    const auto rows = takeRows.load();
    const int steps = takeSteps.load(), pattern = takePattern.load(), firstColumn = takeStartColumn.load();
    armedRows.fetch_and (~rows);
    takeState.store ((int) (armedRows.load() != 0 ? TakeState::waiting : TakeState::idle));
    if (frames < 64 || rows == 0) { sendChangeMessage(); return; }

    // Save the take as a .wav, so the project can find it again.
    const auto file = getTakesFolder().getChildFile ("Take " + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".wav")
                          .getNonexistentSibling();
    {
        juce::AudioBuffer<float> buf (2, frames);
        for (int ch = 0; ch < 2; ++ch) buf.copyFrom (ch, 0, takeBuf[ch].data(), frames);
        std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (file));
        if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk()) { sendChangeMessage(); return; }
        juce::WavAudioFormat wav;
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (takeRate)
                                                       .withNumChannels (2).withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buf, 0, frames)) { sendChangeMessage(); return; }
    }

    // Each recorded row plays the take back, one slice per step.
    const bool shown = pattern == engine.getSelectedPattern();
    if (shown) history.begin();
    auto& pat = engine.getPattern (pattern);
    for (int r = 0; r < src::kNumRows; ++r)
    {
        if (((rows >> r) & 1u) == 0) continue;
        if (loadIntoSlot (r, file).isNotEmpty()) continue;
        auto s = engine.getSlotSettings (r);
        s.loop = false;
        s.slices = steps;
        engine.setSlotSettings (r, s);
        auto m = engine.getRowMidi (r);
        if (m.output == src::RowOutput::midi) { m.output = src::RowOutput::automatic; engine.setRowMidi (r, m); }
        // The take starts at the column it began on (a beat), so slice k belongs to the k-th step from there.
        for (int k = 0; k < steps; ++k)
        {
            src::CellValue v;
            v.active = true;
            v.slice = k;
            pat.set (r, takeLoopStart.load() + (firstColumn + k) % steps, v);
        }
    }
    if (shown) history.commit();
    sendChangeMessage();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SourceweaverProcessor();
}
