#include "SoundPanel.h"
#include "Look.h"

#include <algorithm>

//==============================================================================
WaveformView::WaveformView (SourceweaverProcessor& p) : proc (p)
{
    setTooltip ("Drag the two handles to trim where the sound starts and ends.\n"
                "Double-click to reset to the whole file.");
}

void WaveformView::setSlot (int s)
{
    slot = s;
    cachedSample = nullptr;
    repaint();
}

float WaveformView::xFor (float fraction) const
{
    return 2.0f + fraction * (float) (getWidth() - 4);
}

void WaveformView::rebuildPeaks()
{
    const auto* s = proc.getEngine().getSample (slot);
    cachedSample = s;
    cachedWidth = getWidth();
    peaks.clear();
    if (s == nullptr || s->numFrames < 2 || getWidth() < 8) return;

    const int w = getWidth() - 4;
    peaks.resize ((size_t) w);
    for (int x = 0; x < w; ++x)
    {
        const auto a = (long long) ((double) x / w * (double) s->numFrames);
        const auto b = std::max (a + 1, (long long) ((double) (x + 1) / w * (double) s->numFrames));
        float lo = 0.0f, hi = 0.0f;
        const long long stride = std::max<long long> (1, (b - a) / 256);   // keep it quick on long files
        for (long long i = a; i < b && i < s->numFrames; i += stride)
            for (int ch = 0; ch < s->numChannels; ++ch)
            {
                const float v = s->channel[ch][(size_t) i];
                lo = std::min (lo, v);
                hi = std::max (hi, v);
            }
        peaks[(size_t) x] = { lo, hi };
    }
}

void WaveformView::paint (juce::Graphics& g)
{
    // A small oscilloscope: dark glass, a faint graticule and scanlines, a phosphor trace.
    g.fillAll (juce::Colour (0xff131311));
    g.setColour (look::phosphor.withAlpha (0.07f));
    for (int i = 1; i < 8; ++i) g.fillRect (getWidth() * i / 8, 0, 1, getHeight());
    for (int i = 1; i < 4; ++i) g.fillRect (0, getHeight() * i / 4, getWidth(), 1);
    look::drawScanlines (g, getLocalBounds(), 0.18f, 2);
    g.setColour (look::lineBar);
    g.drawRect (getLocalBounds());

    const auto* s = proc.getEngine().getSample (slot);
    if (s != cachedSample || getWidth() != cachedWidth) rebuildPeaks();
    if (s == nullptr)
    {
        g.setColour (proc.rowSendsMidi (slot) ? look::phosphor : look::textDim);
        g.setFont (look::font (13.0f));
        g.drawText (proc.rowSendsMidi (slot) ? "No sample: this row sends MIDI " + proc.rowMidiText (slot)
                                             : juce::String ("No sound in this row"),
                    getLocalBounds(), juce::Justification::centred);
        return;
    }

    const auto set = proc.getEngine().getSlotSettings (slot);
    const float mid = (float) getHeight() * 0.5f, half = (float) getHeight() * 0.45f;
    const float x0 = xFor (set.start), x1 = xFor (set.end);

    for (size_t x = 0; x < peaks.size(); ++x)
    {
        const float px = 2.0f + (float) x;
        const bool inside = px >= x0 && px <= x1;
        g.setColour (inside ? look::phosphor.withAlpha (0.9f) : look::textDim.withAlpha (0.3f));
        g.drawVerticalLine ((int) px, mid - peaks[x].second * half, mid - peaks[x].first * half + 1.0f);
    }

    // Shade what is trimmed away, then draw the two handles.
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillRect (juce::Rectangle<float> (0.0f, 0.0f, x0, (float) getHeight()));
    g.fillRect (juce::Rectangle<float> (x1, 0.0f, (float) getWidth() - x1, (float) getHeight()));
    g.setColour (look::brass);
    for (float x : { x0, x1 })
    {
        g.fillRect (x - 1.0f, 0.0f, 2.0f, (float) getHeight());
        g.fillRect (x - 4.0f, 0.0f, 8.0f, 6.0f);
    }
    if (set.loop)
    {
        g.setColour (look::text.withAlpha (0.8f));
        g.setFont (juce::FontOptions (11.0f));
        g.drawText ("loop", juce::Rectangle<float> (x0 + 4.0f, (float) getHeight() - 15.0f, 40.0f, 13.0f),
                    juce::Justification::centredLeft);
    }
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    const auto set = proc.getEngine().getSlotSettings (slot);
    const bool near = std::abs (e.position.x - xFor (set.start)) < 6.0f || std::abs (e.position.x - xFor (set.end)) < 6.0f;
    setMouseCursor (near ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    const auto set = proc.getEngine().getSlotSettings (slot);
    const float ds = std::abs (e.position.x - xFor (set.start)), de = std::abs (e.position.x - xFor (set.end));
    dragging = ds <= de ? 1 : 2;
    mouseDrag (e);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == 0 || proc.isSlotEmpty (slot)) return;
    auto set = proc.getEngine().getSlotSettings (slot);
    const float f = juce::jlimit (0.0f, 1.0f, (e.position.x - 2.0f) / (float) juce::jmax (1, getWidth() - 4));
    if (dragging == 1) set.start = juce::jmin (f, set.end - 0.002f);
    else               set.end   = juce::jmax (f, set.start + 0.002f);
    proc.getEngine().setSlotSettings (slot, set);
    if (onTrimChanged) onTrimChanged();
    repaint();
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    auto set = proc.getEngine().getSlotSettings (slot);
    set.start = 0.0f;
    set.end = 1.0f;
    proc.getEngine().setSlotSettings (slot, set);
    if (onTrimChanged) onTrimChanged();
    repaint();
}

//==============================================================================
SoundPanel::SoundPanel (SourceweaverProcessor& p) : proc (p), wave (p)
{
    title.setColour (juce::Label::textColourId, look::text);
    title.setFont (look::font (15.0f, true));
    addAndMakeVisible (title);

    listen.setTooltip ("Hear this sound with its current settings.");
    listen.onClick = [this] { proc.auditionSlot (slot); };
    addAndMakeVisible (listen);

    wave.onTrimChanged = [this] { proc.auditionSlot (slot); };
    addAndMakeVisible (wave);

    for (auto [l, t] : { std::pair<juce::Label*, const char*> { &playbackLabel, "Playback" },
                         { &pitchLabel, "Pitch" }, { &voicesLabel, "Notes" }, { &subHitsLabel, "Sub-hits" } })
    {
        l->setText (t, juce::dontSendNotification);
        l->setColour (juce::Label::textColourId, look::textDim);
        addAndMakeVisible (*l);
    }

    setupChoice (oneShot, loop, 2001,
                 "One-shot: the sound plays once to its end.",
                 "Loop: the sound repeats between the trim handles for as long as the step lasts\n"
                 "(one grid step, or the step's own Timing).");
    setupChoice (tape, independent, 2002,
                 "Tape: pitch changes speed and length, like a sampler or turntable.",
                 "Independent: pitch and length are separate (time-stretcher).\n"
                 "Pitching up does not make the sound shorter, and stretched steps keep their pitch.");
    setupChoice (cut, overlap, 2003,
                 "Cut: a new note in this row stops the previous one.",
                 "Overlap: notes ring on top of each other (up to the number set below).");
    setupChoice (restartHits, continueHits, 2004,
                 "Sub-hits: steps smaller than a column or starting inside one (Grid 1/32, 1/64, 1/128, triplets...).\n"
                 "Restart: every sub-hit starts the sound again from its beginning (rolls, retriggers).\n"
                 "Switching a row to One-shot sets this too.",
                 "Sub-hits: steps smaller than a column or starting inside one (Grid 1/32, 1/64, 1/128, triplets...).\n"
                 "Continue: every sub-hit plays the sound from where it would be at that moment, so the hits\n"
                 "chop up one running sound (like a gate) instead of restarting it. Switching a row to Loop sets this too.");

    fxLabel.setText ("FX", juce::dontSendNotification);
    fxLabel.setColour (juce::Label::textColourId, look::textDim);
    addChildComponent (fxLabel);
    {
        static const char* tips[] = {
            "FX 1: this row plays into Recursive.",
            "FX 2: this row plays into Recursive 2 (add it with the plus beside Recursive). Without Recursive 2, the row plays dry.",
            "FX 1+2: this row plays into both Recursives, half into each.",
            "Dry: this row goes around the Recursives, untouched." };
        for (size_t k = 0; k < fxButtons.size(); ++k)
        {
            auto& b = fxButtons[k];
            b.setClickingTogglesState (true);
            b.setRadioGroupId (2005);
            b.setTooltip (tips[k]);
            b.setConnectedEdges ((k > 0 ? juce::Button::ConnectedOnLeft : 0) | (k < 3 ? juce::Button::ConnectedOnRight : 0));
            b.onClick = [this] { push (Field::fx); };
            addChildComponent (b);
        }
    }

    setupSlider (overlapCount, overlapLabel, "Max notes", 1, src::kMaxOverlapVoices, 1, 0, "",
                 "How many notes of this row can ring at once in Overlap mode (the oldest stops first).");
    setupSlider (gain, gainLabel, "Gain", src::kMinGainDb, src::kMaxGainDb, 0.1, 0, " dB",
                 "Level of this sound. Double-click for 0 dB.");
    setupSlider (fadeIn, fadeInLabel, "Fade in", 0, src::kMaxFadeMs, 1, 200, " ms",
                 "Fades the start of every note (0 = only a tiny anti-click fade).");
    setupSlider (fadeOut, fadeOutLabel, "Fade out", 0, src::kMaxFadeMs, 1, 200, " ms",
                 "Fades the end of every note: before the sound ends, or when a looped note stops.");
    gain.setDoubleClickReturnValue (true, 0.0);
    fadeIn.setDoubleClickReturnValue (true, 0.0);
    fadeOut.setDoubleClickReturnValue (true, 0.0);
    overlapCount.setDoubleClickReturnValue (true, 4.0);

    // MIDI section.
    midiHeader.setText ("MIDI NOTE OUT", juce::dontSendNotification);
    midiHeader.setColour (juce::Label::textColourId, look::text);
    midiHeader.setFont (look::captionFont (10.5f));
    addAndMakeVisible (midiHeader);
    for (auto [l, txt] : { std::pair<juce::Label*, const char*> { &outputLabel, "Output" } })
    {
        l->setText (txt, juce::dontSendNotification);
        l->setColour (juce::Label::textColourId, look::textDim);
        addAndMakeVisible (*l);
    }
    output.addItemList ({ "Auto (sample, or MIDI if empty)", "Sample only", "MIDI note only", "Sample + MIDI note" }, 1);
    output.setTooltip ("What this row plays.\nAuto: its sample, or a MIDI note when the row has no sample.\n"
                       "With no samples loaded at all, Sourceweaver is a MIDI sequencer.");
    output.onChange = [this] { push (Field::midiOutput); };
    addAndMakeVisible (output);

    setupSlider (note, noteLabel, "Note", 0, 127, 1, 0, "",
                 "The MIDI note this row sends. Each step's pitch is added in semitones.");
    note.textFromValueFunction = [] (double v) { return SourceweaverProcessor::noteName ((int) v) + "  (" + juce::String ((int) v) + ")"; };
    note.valueFromTextFunction = [] (const juce::String& s)
    {
        const auto t = s.trim();
        if (t.containsOnly ("0123456789")) return t.getDoubleValue();
        for (int n = 0; n < 128; ++n)
            if (SourceweaverProcessor::noteName (n).equalsIgnoreCase (t.upToFirstOccurrenceOf (" ", false, false))) return (double) n;
        return 60.0;
    };
    note.setTextBoxStyle (juce::Slider::TextBoxRight, false, 74, 20);
    setupSlider (channel, channelLabel, "Channel", 1, 16, 1, 0, "", "The MIDI channel this row sends on (1-16).");
    setupSlider (length, lengthLabel, "Length", 5, 100, 1, 0, " %",
                 "How long each note is held, as a part of its step (or of its repeat / stretch).");
    note.onValueChange    = [this] { push (Field::midiNote); };
    channel.onValueChange = [this] { push (Field::midiChannel); };
    length.onValueChange  = [this] { push (Field::midiLength); };
    length.setDoubleClickReturnValue (true, 75.0);

    layoutButton.setTooltip ("Set the notes of the selected rows in one go: a scale from this row's note, or a drum map.");
    layoutButton.onClick = [this] { showLayoutMenu(); };
    addAndMakeVisible (layoutButton);

    help.setText ("Click a row name on the left to choose which sound these settings are for.",
                  juce::dontSendNotification);
    help.setColour (juce::Label::textColourId, look::textDim);
    help.setFont (juce::FontOptions (12.0f));
    help.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (help);

    setSlot (0);
}

void SoundPanel::setupChoice (juce::TextButton& a, juce::TextButton& b, int group, const char* tipA, const char* tipB)
{
    for (auto* btn : { &a, &b })
    {
        btn->setClickingTogglesState (true);
        btn->setRadioGroupId (group);
        btn->onClick = [this, group] { push (group == 2001 ? Field::playback : group == 2002 ? Field::pitch
                                           : group == 2003 ? Field::voices : Field::subHits); };
        addAndMakeVisible (*btn);
    }
    a.setConnectedEdges (juce::Button::ConnectedOnRight);
    b.setConnectedEdges (juce::Button::ConnectedOnLeft);
    a.setTooltip (tipA);
    b.setTooltip (tipB);
}

void SoundPanel::setupSlider (juce::Slider& s, juce::Label& l, const juce::String& name, double lo, double hi,
                              double step, double skewMid, const juce::String& suffix, const juce::String& tip)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 20);
    s.setRange (lo, hi, step);
    if (skewMid > 0) s.setSkewFactorFromMidPoint (skewMid);
    s.setTextValueSuffix (suffix);
    s.setTooltip (tip);
    s.onValueChange = [this, &s]
    {
        push (&s == &overlapCount ? Field::overlapCount : &s == &gain ? Field::gain
              : &s == &fadeIn ? Field::fadeIn : Field::fadeOut);
    };
    addAndMakeVisible (s);
    l.setText (name, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::textDim);
    addAndMakeVisible (l);
}

void SoundPanel::setSlot (int s)
{
    setSlots (s, { s });
}

void SoundPanel::setSlots (int main, const std::vector<int>& all)
{
    slot = juce::jlimit (0, src::kNumSlots - 1, main);
    slots.clear();
    for (int s : all)
        if (juce::isPositiveAndBelow (s, src::kNumSlots)) slots.push_back (s);
    if (std::find (slots.begin(), slots.end(), slot) == slots.end()) slots.push_back (slot);
    wave.setSlot (slot);
    refresh();
}

void SoundPanel::refresh()
{
    updating = true;
    const auto set = proc.getEngine().getSlotSettings (slot);
    const auto name = proc.isSlotEmpty (slot) ? juce::String ("(empty)") : proc.getSlotName (slot);
    const int others = (int) slots.size() - 1;
    title.setText (others > 0 ? juce::String (others + 1) + " sounds:  " + juce::String (slot + 1).paddedLeft ('0', 2) + " " + name
                                    + " + " + juce::String (others)
                              : "Sound " + juce::String (slot + 1).paddedLeft ('0', 2) + "   " + name,
                   juce::dontSendNotification);
    title.setTooltip (proc.getSlotFile (slot).getFullPathName());
    help.setText (others > 0 ? "Showing the highlighted sound's settings. Any setting you change is set the same on all "
                                   + juce::String (others + 1) + " selected sounds (the trim handles change this sound only)."
                             : "Click a row name on the left to choose which sound these settings are for. "
                               "Ctrl-click or Shift-click more rows to change several at once.",
                  juce::dontSendNotification);

    (set.loop ? loop : oneShot).setToggleState (true, juce::dontSendNotification);
    (set.pitchMode == src::PitchMode::independent ? independent : tape).setToggleState (true, juce::dontSendNotification);
    (set.voiceMode == src::VoiceMode::overlap ? overlap : cut).setToggleState (true, juce::dontSendNotification);
    (set.subHitsContinue ? continueHits : restartHits).setToggleState (true, juce::dontSendNotification);
    fxButtons[(size_t) juce::jlimit (0, 3, set.fxRoute)].setToggleState (true, juce::dontSendNotification);
    if (proc.anyRecursiveOn() != fxRowShown) resized();
    overlapCount.setValue (set.overlapVoices, juce::dontSendNotification);
    overlapCount.setEnabled (set.voiceMode == src::VoiceMode::overlap);
    gain.setValue (set.gainDb, juce::dontSendNotification);
    fadeIn.setValue (set.fadeInMs, juce::dontSendNotification);
    fadeOut.setValue (set.fadeOutMs, juce::dontSendNotification);
    const auto m = proc.getRowMidi (slot);
    output.setSelectedItemIndex ((int) m.output, juce::dontSendNotification);
    note.setValue (m.note, juce::dontSendNotification);
    channel.setValue (m.channel, juce::dontSendNotification);
    length.setValue (juce::roundToInt (m.length * 100.0f), juce::dontSendNotification);
    updateEnabled();
    updating = false;
    wave.repaint();
    repaint();
}

void SoundPanel::updateEnabled()
{
    // Grey out what this row doesn't use right now.
    const bool midi = proc.rowSendsMidi (slot);
    const bool sample = proc.getEngine().rowPlaysSample (slot) && ! proc.isSlotEmpty (slot);
    for (juce::Component* c : { (juce::Component*) &oneShot, (juce::Component*) &loop, (juce::Component*) &tape,
                                (juce::Component*) &restartHits, (juce::Component*) &continueHits, (juce::Component*) &subHitsLabel,
                                (juce::Component*) &fxLabel, (juce::Component*) &fxButtons[0], (juce::Component*) &fxButtons[1],
                                (juce::Component*) &fxButtons[2], (juce::Component*) &fxButtons[3],
                                (juce::Component*) &independent, (juce::Component*) &gain, (juce::Component*) &fadeIn,
                                (juce::Component*) &fadeOut, (juce::Component*) &playbackLabel, (juce::Component*) &pitchLabel,
                                (juce::Component*) &gainLabel, (juce::Component*) &fadeInLabel, (juce::Component*) &fadeOutLabel })
        c->setAlpha (sample ? 1.0f : 0.4f);
    for (juce::Component* c : { (juce::Component*) &note, (juce::Component*) &channel, (juce::Component*) &length,
                                (juce::Component*) &noteLabel, (juce::Component*) &channelLabel, (juce::Component*) &lengthLabel })
        c->setAlpha (midi ? 1.0f : 0.4f);
    midiHeader.setText (midi ? "MIDI NOTE OUT  -  sending " + proc.rowMidiText (slot) : juce::String ("MIDI NOTE OUT  -  off for this row"),
                        juce::dontSendNotification);
    midiHeader.setColour (juce::Label::textColourId, midi ? look::phosphor : look::textDim);
}

void SoundPanel::showLayoutMenu()
{
    static bool highOnTop = false;
    std::vector<int> rows = slots;
    if (rows.size() <= 1) { rows.clear(); for (int r = slot; r < src::kNumRows; ++r) rows.push_back (r); }
    std::sort (rows.begin(), rows.end());

    const auto m = proc.getRowMidi (slot);
    juce::PopupMenu menu;
    menu.addSectionHeader ("Rows " + juce::String (rows.front() + 1) + "-" + juce::String (rows.back() + 1)
                           + (slots.size() > 1 ? " (selected)" : " (this row down)") + ", from " + SourceweaverProcessor::noteName (m.note)
                           + ", channel " + juce::String (m.channel));
    const auto names = SourceweaverProcessor::noteLayoutNames();
    for (int i = 0; i < names.size(); ++i) menu.addItem (i + 1, names[i]);
    menu.addSeparator();
    menu.addItem (100, "High notes at the top", true, highOnTop);
    menu.addItem (101, "Send All Notes Off (stuck notes)");
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&layoutButton),
                        [this, rows, m] (int r)
                        {
                            if (r == 100) { highOnTop = ! highOnTop; showLayoutMenu(); return; }
                            if (r == 101) { proc.sendAllNotesOff(); return; }
                            if (r <= 0) return;
                            proc.applyNoteLayout (rows, (SourceweaverProcessor::NoteLayout) (r - 1), m.note, m.channel, highOnTop);
                            refresh();
                        });
}

void SoundPanel::push (Field field)
{
    if (updating) return;
    if (field == Field::midiOutput || field == Field::midiNote || field == Field::midiChannel || field == Field::midiLength)
    {
        for (int s : slots)
        {
            auto m = proc.getRowMidi (s);
            switch (field)
            {
                case Field::midiOutput:  m.output = (src::RowOutput) juce::jmax (0, output.getSelectedItemIndex()); break;
                case Field::midiNote:    m.note = (int) note.getValue(); break;
                case Field::midiChannel: m.channel = (int) channel.getValue(); break;
                case Field::midiLength:  m.length = (float) length.getValue() / 100.0f; break;
                default: break;
            }
            proc.setRowMidi (s, m);
        }
        if (field == Field::midiNote) proc.auditionSlot (slot);
        updateEnabled();
        wave.repaint();
        return;
    }
    // Only the setting that changed is copied to every selected sound; their other settings stay their own.
    for (int s : slots)
    {
        auto set = proc.getEngine().getSlotSettings (s);
        switch (field)
        {
            case Field::playback:
                // A loop usually wants its sub-steps to keep running through it; a one-shot to retrigger.
                set.loop = loop.getToggleState();
                set.subHitsContinue = set.loop;
                break;
            case Field::subHits:      set.subHitsContinue = continueHits.getToggleState(); break;
            case Field::fx:
                for (int k = 0; k < 4; ++k)
                    if (fxButtons[(size_t) k].getToggleState()) set.fxRoute = k;
                break;
            case Field::pitch:        set.pitchMode = independent.getToggleState() ? src::PitchMode::independent : src::PitchMode::tape; break;
            case Field::voices:       set.voiceMode = overlap.getToggleState() ? src::VoiceMode::overlap : src::VoiceMode::cut; break;
            case Field::overlapCount: set.overlapVoices = (int) overlapCount.getValue(); break;
            case Field::gain:         set.gainDb = (float) gain.getValue(); break;
            case Field::fadeIn:       set.fadeInMs = (float) fadeIn.getValue(); break;
            case Field::fadeOut:      set.fadeOutMs = (float) fadeOut.getValue(); break;
        }
        proc.getEngine().setSlotSettings (s, set);
    }
    overlapCount.setEnabled (overlap.getToggleState());
    if (field == Field::playback)
        (loop.getToggleState() ? continueHits : restartHits).setToggleState (true, juce::dontSendNotification);
    wave.repaint();
}

void SoundPanel::paint (juce::Graphics& g)
{
    g.fillAll (look::panel.withAlpha (0.86f));   // the wall shows faintly through
    g.setColour (look::lineBar);
    g.fillRect (0, 0, 1, getHeight());
    look::drawCaption (g, proc.isSlotEmpty (slot) ? "SAMPLE  -  NONE IN THIS ROW" : "SAMPLE PLAYBACK", sampleCaption);
}

void SoundPanel::resized()
{
    auto area = getLocalBounds().reduced (10, 8).withTrimmedLeft (2);
    auto top = area.removeFromTop (26);
    listen.setBounds (top.removeFromRight (58));
    title.setBounds (top);
    area.removeFromTop (6);
    wave.setBounds (area.removeFromTop (96));
    area.removeFromTop (8);
    sampleCaption = area.removeFromTop (14);
    area.removeFromTop (6);

    auto choiceRow = [&area] (juce::Label& l, juce::TextButton& a, juce::TextButton& b)
    {
        auto row = area.removeFromTop (26);
        l.setBounds (row.removeFromLeft (64));
        const int w = row.getWidth() / 2;
        a.setBounds (row.removeFromLeft (w));
        b.setBounds (row);
        area.removeFromTop (6);
    };
    choiceRow (playbackLabel, oneShot, loop);
    choiceRow (pitchLabel, tape, independent);
    choiceRow (voicesLabel, cut, overlap);
    choiceRow (subHitsLabel, restartHits, continueHits);
    fxRowShown = proc.anyRecursiveOn();
    fxLabel.setVisible (fxRowShown);
    for (auto& b : fxButtons) b.setVisible (fxRowShown);
    if (fxRowShown)
    {
        auto row = area.removeFromTop (26);
        fxLabel.setBounds (row.removeFromLeft (64));
        const int w = row.getWidth() / 4;
        for (size_t k = 0; k < fxButtons.size(); ++k)
            fxButtons[k].setBounds (k < 3 ? row.removeFromLeft (w) : row);
        area.removeFromTop (6);
    }

    auto sliderRow = [&area] (juce::Label& l, juce::Slider& s)
    {
        auto row = area.removeFromTop (26);
        l.setBounds (row.removeFromLeft (64));
        s.setBounds (row);
        area.removeFromTop (4);
    };
    sliderRow (overlapLabel, overlapCount);
    area.removeFromTop (6);
    sliderRow (gainLabel, gain);
    sliderRow (fadeInLabel, fadeIn);
    sliderRow (fadeOutLabel, fadeOut);
    area.removeFromTop (10);
    {
        auto row = area.removeFromTop (20);
        midiHeader.setBounds (row);
    }
    area.removeFromTop (4);
    {
        auto row = area.removeFromTop (26);
        outputLabel.setBounds (row.removeFromLeft (64));
        output.setBounds (row);
        area.removeFromTop (6);
    }
    sliderRow (noteLabel, note);
    sliderRow (channelLabel, channel);
    sliderRow (lengthLabel, length);
    layoutButton.setBounds (area.removeFromTop (26).withTrimmedLeft (64));
    area.removeFromTop (8);
    help.setBounds (area.removeFromTop (48));
}
