#include "CellEditor.h"
#include "Look.h"

CellEditor::CellEditor (SourcererProcessor& p, int r, int c)
    : proc (p), row (r), col (c), original (p.getEngine().getPattern().get (r, c))
{
    proc.getHistory().begin();

    const auto name = proc.isSlotEmpty (row) ? juce::String ("(empty slot)") : proc.getSlotName (row);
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
    volume.setDoubleClickReturnValue (true, 0.8);
    pan.setDoubleClickReturnValue (true, 0.0);
    pitch.setDoubleClickReturnValue (true, 0.0);

    revert.setTooltip ("Go back to the values this cell had when you opened this box.");
    revert.onClick = [this]
    {
        volume.setValue (original.volume, juce::dontSendNotification);
        pan.setValue (original.pan, juce::dontSendNotification);
        pitch.setValue (original.pitch, juce::dontSendNotification);
        push();
    };
    addAndMakeVisible (revert);

    setSize (380, 170);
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
    proc.getEngine().getPattern().set (row, col, v);
    repaint();
}

void CellEditor::play (const src::CellValue& v)
{
    if (! proc.isSlotEmpty (row))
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
    for (auto pair : std::initializer_list<Pair> { { &volumeLabel, &volume }, { &panLabel, &pan }, { &pitchLabel, &pitch } })
    {
        auto line = area.removeFromTop (34);
        pair.first->setBounds (line.removeFromLeft (72));
        pair.second->setBounds (line.reduced (0, 5));
    }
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
