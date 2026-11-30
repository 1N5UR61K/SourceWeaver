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

SourcererProcessor::SourcererProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();
    loadPreferences();
    startTimerHz (30);
}

SourcererProcessor::~SourcererProcessor()
{
    stopTimer();
    stopRecording();
    recThread.stopThread (2000);
}

void SourcererProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
    scratch.assign ((size_t) juce::jmax (1, samplesPerBlock), 0.0f);
}

bool SourcererProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void SourcererProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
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
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn())
        {
            const int at = juce::jlimit (done, n, meta.samplePosition);
            renderSegment (buffer, done, at - done, hp);
            done = at;
            handleNoteOn (m);
        }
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
    midi.clear();

    // Recording the output (standalone). No locks: the writer is only deleted once we're out of here.
    recBusy.store (1);
    if (auto* w = recWriter.load())
    {
        const float* chans[2] = { buffer.getReadPointer (0), buffer.getReadPointer (juce::jmin (1, buffer.getNumChannels() - 1)) };
        w->write (chans, n);
    }
    recBusy.store (0);
}

void SourcererProcessor::renderSegment (juce::AudioBuffer<float>& buffer, int start, int len, const src::HostPosition& hp) noexcept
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
        engine.process (buffer.getWritePointer (0) + start, buffer.getWritePointer (1) + start, len);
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
            for (int i = 0; i < l; ++i) out[pos + i] = 0.5f * (out[pos + i] + scratch[(size_t) i]);
        }
    }
}

juce::AudioProcessorEditor* SourcererProcessor::createEditor()
{
    return new SourcererEditor (*this);
}

//==============================================================================
juce::String SourcererProcessor::getSlotName (int slot) const
{
    return juce::isPositiveAndBelow (slot, src::kNumSlots) ? slotNames[(size_t) slot] : juce::String();
}

juce::File SourcererProcessor::getSlotFile (int slot) const
{
    return juce::isPositiveAndBelow (slot, src::kNumSlots) ? slotFiles[(size_t) slot] : juce::File();
}

bool SourcererProcessor::isAudioFile (const juce::File& f) const
{
    return f.existsAsFile() && f.hasFileExtension ("wav;aif;aiff;flac");
}

juce::Array<juce::File> SourcererProcessor::findAudioFiles (const juce::File& folder, bool includeSubfolders) const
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

juce::String SourcererProcessor::loadIntoSlot (int slot, const juce::File& file)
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

int SourcererProcessor::addFiles (const juce::Array<juce::File>& files, juce::StringArray& errors)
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

int SourcererProcessor::loadFilesAt (int firstSlot, const juce::Array<juce::File>& files, juce::StringArray& errors)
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

int SourcererProcessor::randomFromFolderTree (const juce::File& folder, juce::StringArray& errors)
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

juce::File SourcererProcessor::getSlicesFolder()
{
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
        .getChildFile ("Sourcerer").getChildFile ("Waves");
}

int SourcererProcessor::sliceFileIntoSource (const juce::File& file, juce::StringArray& errors, const juce::File& outputRoot)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr) { errors.add (file.getFileName() + ": not a readable audio file."); return 0; }

    const auto maxFrames = (juce::int64) (20.0 * 60.0 * reader->sampleRate);   // up to 20 minutes
    const auto total = juce::jmin (reader->lengthInSamples, maxFrames);
    const auto sliceLen = total / src::kNumSlots;
    if (sliceLen < 64) { errors.add (file.getFileName() + ": too short to cut into " + juce::String (src::kNumSlots) + " slices."); return 0; }

    const int channels = juce::jmin (2, (int) reader->numChannels);
    const auto outDir = outputRoot.getChildFile (file.getFileNameWithoutExtension() + " slices");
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
        const auto out = outDir.getChildFile (file.getFileNameWithoutExtension() + " "
                                              + juce::String (s + 1).paddedLeft ('0', 2) + ".wav");
        if (! writeWavSlice (*reader, (juce::int64) s * sliceLen, sliceLen, out, errors)) continue;
        const auto err = loadIntoSlot (s, out);
        if (err.isEmpty()) ++loaded; else errors.add (err);
    }
    return loaded;
}

bool SourcererProcessor::writeWavSlice (juce::AudioFormatReader& reader, juce::int64 start, juce::int64 length,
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

double SourcererProcessor::getSliceSeconds() const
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

juce::Array<juce::File> SourcererProcessor::filesForSlots (const juce::File& file, int maxCount, juce::StringArray& errors,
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

void SourcererProcessor::resetSlotInfo (int slot)
{
    engine.setSample (slot, nullptr);
    engine.setSlotSettings (slot, {});
    slotNames[(size_t) slot] = juce::String();
    slotFiles[(size_t) slot] = juce::File();
    roleOverride[(size_t) slot] = kAutoRole;
    missing.erase (std::remove_if (missing.begin(), missing.end(), [slot] (const Missing& m) { return m.slot == slot; }),
                   missing.end());
}

void SourcererProcessor::clearSlot (int slot)
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;
    resetSlotInfo (slot);
    sendChangeMessage();
}

void SourcererProcessor::clearSource()
{
    for (int s = 0; s < src::kNumSlots; ++s) resetSlotInfo (s);
    sendChangeMessage();
}

src::DrumRole SourcererProcessor::getDrumRole (int slot) const
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return src::DrumRole::none;
    const int o = roleOverride[(size_t) slot];
    if (o != kAutoRole) return (src::DrumRole) juce::jlimit (-1, src::kNumDrumRoles - 1, o);
    if (slotNames[(size_t) slot].isEmpty()) return src::DrumRole::none;
    return src::guessDrumRole (slotNames[(size_t) slot].toStdString());
}

void SourcererProcessor::setDrumRoleOverride (int slot, int role)
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;
    roleOverride[(size_t) slot] = role == kAutoRole ? kAutoRole : juce::jlimit (-1, src::kNumDrumRoles - 1, role);
    sendChangeMessage();
}

//==============================================================================
// Patterns
//==============================================================================
void SourcererProcessor::selectPattern (int index)
{
    index = juce::jlimit (0, src::kNumPatterns - 1, index);
    if (index == engine.getSelectedPattern()) return;
    history.commit();
    engine.selectPattern (index);
    history.setPattern (engine.getPattern());
    sendChangeMessage();
}

bool SourcererProcessor::isPatternEmpty (int index)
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
juce::File SourcererProcessor::getUserFolder (const juce::String& sub)
{
    const auto root = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Sourcerer");
    for (auto name : { "Projects", "Patterns", "Sources", "MIDI", "Waves", "Output" })
        root.getChildFile (name).createDirectory();
    return sub.isEmpty() ? root : root.getChildFile (sub);
}

juce::ValueTree SourcererProcessor::slotToTree (int slot, const juce::File& savedAs) const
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
    t.setProperty ("fadeIn", s.fadeInMs, nullptr);
    t.setProperty ("fadeOut", s.fadeOutMs, nullptr);
    t.setProperty ("start", s.start, nullptr);
    t.setProperty ("end", s.end, nullptr);
    t.setProperty ("gain", s.gainDb, nullptr);
    if (roleOverride[(size_t) slot] != kAutoRole) t.setProperty ("drumRole", roleOverride[(size_t) slot], nullptr);
    return t;
}

void SourcererProcessor::loadSlotFromTree (const juce::ValueTree& t, const juce::File& loadedFrom)
{
    const int slot = t.getProperty ("index", -1);
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;

    src::SlotSettings s;
    s.loop = t.getProperty ("playback").toString() == "loop";
    s.pitchMode = t.getProperty ("pitchMode").toString() == "independent" ? src::PitchMode::independent : src::PitchMode::tape;
    s.voiceMode = t.getProperty ("voiceMode").toString() == "overlap" ? src::VoiceMode::overlap : src::VoiceMode::cut;
    s.overlapVoices = t.getProperty ("maxNotes", 4);
    s.fadeInMs = t.getProperty ("fadeIn", 0.0f);
    s.fadeOutMs = t.getProperty ("fadeOut", 0.0f);
    s.start = t.getProperty ("start", 0.0f);
    s.end = t.getProperty ("end", 1.0f);
    s.gainDb = t.getProperty ("gain", 0.0f);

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

bool SourcererProcessor::isSlotMissing (int slot) const
{
    for (const auto& m : missing)
        if (m.slot == slot) return true;
    return false;
}

void SourcererProcessor::forgetMissing()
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

int SourcererProcessor::relinkMissing (const juce::File& folder)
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

juce::ValueTree SourcererProcessor::sourceToTree (const juce::File& savedAs)
{
    juce::ValueTree t ("Source");
    for (int s = 0; s < src::kNumSlots; ++s)
        if (! isSlotEmpty (s) || isSlotMissing (s))
            t.appendChild (slotToTree (s, savedAs), nullptr);
    return t;
}

juce::ValueTree SourcererProcessor::patternToTree (int p, const juce::File&)
{
    juce::ValueTree t ("Pattern");
    t.setProperty ("index", p, nullptr);
    t.setProperty ("tempo", engine.getTempo (p), nullptr);
    t.setProperty ("grid", src::getNoteLength (engine.getQuantizeIndex (p)).name, nullptr);
    t.setProperty ("length", engine.getPatternLength (p), nullptr);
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
            t.appendChild (cell, nullptr);
        }
    return t;
}

juce::String SourcererProcessor::loadPatternTree (int p, const juce::ValueTree& tree)
{
    auto t = tree.hasType ("Pattern") ? tree : tree.getChildWithName ("Pattern");
    if (! t.isValid()) return "This is not a Sourcerer pattern.";

    engine.setTempo (p, (float) t.getProperty ("tempo", src::kDefaultTempo));
    const int q = src::findNoteLength (t.getProperty ("grid", "1/16").toString().toRawUTF8());
    engine.setQuantizeIndex (p, q >= 0 ? q : src::getDefaultQuantizeIndex());
    engine.setPatternLength (p, (int) t.getProperty ("length", src::kNumSteps));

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
        grid[(size_t) src::cellIndex (r, c)] = v;
    }
    src::writeGrid (engine.getPattern (p), grid);
    sendChangeMessage();
    return {};
}

juce::String SourcererProcessor::loadSourceTree (const juce::ValueTree& tree, const juce::File& loadedFrom)
{
    auto t = tree.hasType ("Source") ? tree : tree.getChildWithName ("Source");
    if (! t.isValid()) return "This is not a Sourcerer Source.";
    missing.clear();
    for (int s = 0; s < src::kNumSlots; ++s) resetSlotInfo (s);
    for (const auto& slot : t)
        if (slot.hasType ("Slot")) loadSlotFromTree (slot, loadedFrom);
    sendChangeMessage();
    return {};
}

juce::ValueTree SourcererProcessor::projectToTree (const juce::File& savedAs)
{
    juce::ValueTree t ("SourcererProject");
    t.setProperty ("version", 1, nullptr);
    t.setProperty ("selectedPattern", engine.getSelectedPattern(), nullptr);
    t.setProperty ("masterVolume", engine.getMasterVolume(), nullptr);
    t.setProperty ("syncToHost", engine.getSyncToHost(), nullptr);
    t.setProperty ("sliceToGrid", (int) sliceToGrid, nullptr);
    t.appendChild (sourceToTree (savedAs), nullptr);
    juce::ValueTree patterns ("Patterns");
    for (int p = 0; p < src::kNumPatterns; ++p)
        patterns.appendChild (patternToTree (p, savedAs), nullptr);
    t.appendChild (patterns, nullptr);
    t.appendChild (mappingsToTree(), nullptr);
    return t;
}

juce::String SourcererProcessor::loadProjectTree (const juce::ValueTree& t, const juce::File& loadedFrom)
{
    if (! t.hasType ("SourcererProject")) return "This is not a Sourcerer project.";
    engine.setPlaying (false);
    engine.setMasterVolume ((float) t.getProperty ("masterVolume", 0.8f));
    engine.setSyncToHost ((bool) t.getProperty ("syncToHost", true));
    sliceToGrid = (SliceToGrid) juce::jlimit (0, 3, (int) t.getProperty ("sliceToGrid", 0));
    loadMappings (t.getChildWithName ("MidiMap"));   // a project without mappings keeps the current ones

    for (int p = 0; p < src::kNumPatterns; ++p)
    {
        engine.getPattern (p).clear();
        engine.setTempo (p, src::kDefaultTempo);
        engine.setQuantizeIndex (p, src::getDefaultQuantizeIndex());
        engine.setPatternLength (p, src::kNumSteps);
    }
    for (const auto& pt : t.getChildWithName ("Patterns"))
    {
        const int p = pt.getProperty ("index", -1);
        if (juce::isPositiveAndBelow (p, src::kNumPatterns)) loadPatternTree (p, pt);
    }
    loadSourceTree (t.getChildWithName ("Source").isValid() ? t.getChildWithName ("Source") : juce::ValueTree ("Source"),
                    loadedFrom);

    engine.selectPattern ((int) t.getProperty ("selectedPattern", 0));
    history.setPattern (engine.getPattern());
    sendChangeMessage();
    return {};
}

juce::String SourcererProcessor::saveToFile (const juce::ValueTree& t, const juce::File& file)
{
    const auto xml = t.createXml();
    if (xml == nullptr || ! xml->writeTo (file)) return "Could not save " + file.getFullPathName();
    return {};
}

juce::String SourcererProcessor::loadFile (const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr) return file.getFileName() + ": could not be read.";
    const auto t = juce::ValueTree::fromXml (*xml);

    if (t.hasType ("SourcererProject"))
    {
        const auto err = loadProjectTree (t, file);
        if (err.isEmpty()) projectFile = file;
        return err;
    }
    if (t.hasType ("SourcererPattern") || t.hasType ("Pattern"))
    {
        history.begin();   // loading a pattern can be undone
        const auto err = loadPatternTree (engine.getSelectedPattern(), t);
        history.commit();
        return err;
    }
    if (t.hasType ("SourcererSource") || t.hasType ("Source"))
        return loadSourceTree (t, file);
    return file.getFileName() + ": not a Sourcerer file.";
}

void SourcererProcessor::newProject()
{
    loadProjectTree (juce::ValueTree ("SourcererProject"));
    projectFile = juce::File();
}

void SourcererProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    if (const auto xml = projectToTree().createXml())
        copyXmlToBinary (*xml, dest);
}

void SourcererProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    const auto t = juce::ValueTree::fromXml (*xml);
    // Loading reads sample files, so do it on the message thread.
    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
        applyState (t);
    else
        juce::MessageManager::callAsync ([this, t] { applyState (t); });
}

void SourcererProcessor::applyState (const juce::ValueTree& state)
{
    loadProjectTree (state);
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SourcererProcessor();
}
