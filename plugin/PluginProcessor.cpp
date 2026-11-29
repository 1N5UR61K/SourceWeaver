#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
constexpr double kMaxSampleSeconds = 300.0;   // longer files are cut to 5 minutes for now
}

SourcererProcessor::SourcererProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    formats.registerBasicFormats();
    startTimerHz (10);
}

SourcererProcessor::~SourcererProcessor()
{
    stopTimer();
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
    midi.clear();   // MIDI input arrives in phase 6

    const int n = buffer.getNumSamples();
    const int channels = buffer.getNumChannels();
    if (channels >= 2)
    {
        engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), n);
        for (int ch = 2; ch < channels; ++ch) buffer.clear (ch, 0, n);
    }
    else if (channels == 1)
    {
        // Mono host: render in chunks that fit the scratch buffer, then fold to mono.
        float* out = buffer.getWritePointer (0);
        const int chunk = (int) scratch.size();
        for (int pos = 0; pos < n; pos += chunk)
        {
            const int len = juce::jmin (chunk, n - pos);
            engine.process (out + pos, scratch.data(), len);
            for (int i = 0; i < len; ++i) out[pos + i] = 0.5f * (out[pos + i] + scratch[(size_t) i]);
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
    sendChangeMessage();
    return {};
}

int SourcererProcessor::addFiles (const juce::Array<juce::File>& files, juce::StringArray& errors)
{
    int loaded = 0, slot = 0;
    for (const auto& f : files)
    {
        while (slot < src::kNumSlots && ! isSlotEmpty (slot)) ++slot;
        if (slot >= src::kNumSlots)
        {
            errors.add ("The Source is full (" + juce::String (src::kNumSlots) + " slots), so some files were skipped.");
            break;
        }
        const auto err = loadIntoSlot (slot, f);
        if (err.isEmpty()) { ++loaded; ++slot; }
        else errors.add (err);
    }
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
        const auto err = loadIntoSlot (slot, f);
        if (err.isEmpty()) { ++loaded; ++slot; }
        else errors.add (err);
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

    int slot = 0;
    for (const auto& f : candidates)
    {
        if (slot >= src::kNumSlots) break;
        if (loadIntoSlot (slot, f).isEmpty()) ++slot;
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

    juce::WavAudioFormat wav;
    juce::AudioBuffer<float> buf (channels, (int) sliceLen);
    int loaded = 0;
    for (int s = 0; s < src::kNumSlots; ++s)
    {
        buf.clear();
        reader->read (&buf, 0, (int) sliceLen, (juce::int64) s * sliceLen, true, channels > 1);

        const auto out = outDir.getChildFile (file.getFileNameWithoutExtension() + " "
                                              + juce::String (s + 1).paddedLeft ('0', 2) + ".wav");
        out.deleteFile();
        std::unique_ptr<juce::OutputStream> stream (new juce::FileOutputStream (out));
        if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
        {
            errors.add ("Could not write " + out.getFullPathName());
            continue;
        }
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions()
                                                       .withSampleRate (reader->sampleRate)
                                                       .withNumChannels (channels)
                                                       .withBitsPerSample (24));
        if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples()))
        {
            errors.add ("Could not write " + out.getFullPathName());
            continue;
        }
        writer.reset();   // closes the file

        const auto err = loadIntoSlot (s, out);
        if (err.isEmpty()) ++loaded; else errors.add (err);
    }
    return loaded;
}

void SourcererProcessor::clearSlot (int slot)
{
    if (! juce::isPositiveAndBelow (slot, src::kNumSlots)) return;
    engine.setSample (slot, nullptr);
    engine.setSlotSettings (slot, {});
    slotNames[(size_t) slot] = juce::String();
    slotFiles[(size_t) slot] = juce::File();
    sendChangeMessage();
}

void SourcererProcessor::clearSource()
{
    for (int s = 0; s < src::kNumSlots; ++s)
    {
        engine.setSample (s, nullptr);
        engine.setSlotSettings (s, {});
        slotNames[(size_t) s] = juce::String();
        slotFiles[(size_t) s] = juce::File();
    }
    sendChangeMessage();
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SourcererProcessor();
}
