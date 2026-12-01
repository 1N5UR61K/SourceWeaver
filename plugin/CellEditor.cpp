#include "CellEditor.h"
#include "Look.h"
#include "source/Timing.h"

juce::String CellEditor::describeTiming (int index, int quantizeIndex)
{
    if (index < 0) return "Grid (same as the steps)";
    const auto& n = src::getNoteLength (index);
    const double ratio = n.beats / src::getNoteLength (quantizeIndex).beats;
    juce::String s (n.name);
    if (ratio < 0.999)      s << "   repeat x" << (int) std::floor (1.0 / ratio + 1.0e-9);
    else if (ratio > 1.001) s << "   stretch x" << juce::String (ratio, ratio == std::floor (ratio) ? 0 : 2);
    else                    s << "   (= grid)";
    return s;
}

CellEditor::CellEditor (SourceweaverProcessor& p, int r, int c)
    : proc (p), row (r), col (c), original (p.getEngine().getPattern().get (r, c))
{
    proc.getHistory().begin();

    const auto name = ! proc.isSlotEmpty (row) ? proc.getSlotName (row)
                    : proc.rowSendsMidi (row) ? "MIDI " + proc.rowMidiText (row) : juce::String ("(empty slot)");
    title.setText ("Row " + juce::String (row + 1) + "  " + name + "   |   Step " + juce::String (col + 1),
                   juce::dontSendNotification);
    title.setColour (juce::Label::textColourId, look::text);
    addAndMakeVisible (title);

    auto setup = [this] (juce::Slider& s, juce::Label& l, const char* text, double lo, double hi,
                         double interval, double value, const char* tip)
    {
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        s.setRange (lo, hi, interval);
        s.setValue (value, juce::dontSendNotification);
        s.setTooltip (tip);
        s.onValueChange = [this] { push(); };
        s.onDragEnd = [this] { play (proc.getEngine().getPattern().get (row, col)); };
        addAndMakeVisible (s);
        l.setText (text, juce::dontSendNotification);
        l.setColour (juce::Label::textColourId, look::textDim);
        addAndMakeVisible (l);
    };
    setup (volume, volumeLabel, "Volume (y)", 0.0, 1.0, 0.001, original.volume, "How loud this step plays.");
    setup (pan, panLabel, "Pan (x)", -1.0, 1.0, 0.001, original.pan, "Left (-1) to right (+1).");
    setup (pitch, pitchLabel, "Pitch (z)", -24.0, 24.0, 0.01, original.pitch, "Semitones up or down (fine).");
    setup (chance, chanceLabel, "Chance", 0.0, 100.0, 1.0, original.probability * 100.0,
           "How likely this step is to play each time the playhead reaches it.");
    chance.setTextValueSuffix (" %");
    chance.onDragEnd = nullptr;
    volume.setDoubleClickReturnValue (true, 0.8);
    pan.setDoubleClickReturnValue (true, 0.0);
    pitch.setDoubleClickReturnValue (true, 0.0);
    chance.setDoubleClickReturnValue (true, 100.0);

    timingLabel.setText ("Timing", juce::dontSendNotification);
    timingLabel.setColour (juce::Label::textColourId, look::textDim);
    addAndMakeVisible (timingLabel);
    const int q = proc.getEngine().getQuantizeIndex();
    timing.addItem (describeTiming (-1, q), 1);
    for (int i = 0; i < src::getNumNoteLengths(); ++i)
        timing.addItem (describeTiming (i, q), i + 2);
    timing.setSelectedId (original.timing + 2, juce::dontSendNotification);
    timing.setTooltip ("Shorter than the grid = the step repeats inside its column (ratchet).\n"
                       "Longer than the grid = the sound is stretched to that length\n"
                       "(Tape slows it down, Independent keeps its pitch).");
    timing.onChange = [this] { push(); };
    addAndMakeVisible (timing);

    revert.setTooltip ("Go back to the values this cell had when you opened this box.");
    revert.onClick = [this]
    {
        volume.setValue (original.volume, juce::dontSendNotification);
        pan.setValue (original.pan, juce::dontSendNotification);
        pitch.setValue (original.pitch, juce::dontSendNotification);
        chance.setValue (original.probability * 100.0, juce::dontSendNotification);
        timing.setSelectedId (original.timing + 2, juce::dontSendNotification);
        push();
    };
    addAndMakeVisible (revert);

    setSize (420, 240);
}

CellEditor::~CellEditor()
{
    proc.getHistory().commit();
}

void CellEditor::push()
{
    src::CellValue v;
    v.active = true;
    v.volume = (float) volume.getValue();
    v.pan    = (float) pan.getValue();
    v.pitch  = (float) pitch.getValue();
    v.probability = (float) chance.getValue() / 100.0f;
    v.timing = timing.getSelectedId() - 2;
    proc.getEngine().getPattern().set (row, col, v);
    repaint();
}

void CellEditor::play (const src::CellValue& v)
{
    if (! proc.isSlotEmpty (row) || proc.rowSendsMidi (row))
        proc.getEngine().audition (row, v.volume, v.pan, v.pitch);
}

void CellEditor::resized()
{
    auto area = getLocalBounds().reduced (10);
    title.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);

    auto squares = area.removeFromRight (90);
    auto squareRow = squares.removeFromTop (66);
    originalSquare = { squareRow.getX() + 3, squareRow.getY() + 4, 40, 40 };
    newSquare = originalSquare.translated (46, 0);
    revert.setBounds (squares.removeFromTop (26).reduced (4, 0));

    using Pair = std::pair<juce::Label*, juce::Slider*>;
    for (auto pair : std::initializer_list<Pair> { { &volumeLabel, &volume }, { &panLabel, &pan },
                                                   { &pitchLabel, &pitch }, { &chanceLabel, &chance } })
    {
        auto line = area.removeFromTop (34);
        pair.first->setBounds (line.removeFromLeft (72));
        pair.second->setBounds (line.reduced (0, 5));
    }
    auto line = area.removeFromTop (34);
    timingLabel.setBounds (line.removeFromLeft (72));
    timing.setBounds (line.reduced (0, 5));
}

void CellEditor::paint (juce::Graphics& g)
{
    g.fillAll (look::panel);

    src::CellValue now = proc.getEngine().getPattern().get (row, col);
    now.active = true;
    for (auto [r, v, label] : { std::tuple { originalSquare, original, "before" },
                                std::tuple { newSquare, now, "now" } })
    {
        g.setColour (look::cellColour (v));
        g.fillRect (r);
        g.setColour (look::text.withAlpha (0.4f));
        g.drawRect (r);
        g.setColour (look::textDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (label, juce::Rectangle<int> (r.getX() - 4, r.getBottom() + 2, r.getWidth() + 8, 14),
                    juce::Justification::centred);
    }
}

void CellEditor::mouseDown (const juce::MouseEvent& e)
{
    if (originalSquare.contains (e.getPosition()))
        play (original);
    else if (newSquare.contains (e.getPosition()))
        play (proc.getEngine().getPattern().get (row, col));
}
