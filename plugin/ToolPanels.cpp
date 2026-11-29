#include "ToolPanels.h"
#include "Look.h"

namespace
{
void setupSlider (juce::Component& parent, juce::Slider& s, juce::Label& l, const juce::String& text,
                  const juce::String& tip, std::function<void()> onChange)
{
    s.setSliderStyle (juce::Slider::LinearHorizontal);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 20);
    s.setTooltip (tip);
    s.onValueChange = std::move (onChange);
    parent.addAndMakeVisible (s);
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::textDim);
    l.setTooltip (tip);
    parent.addAndMakeVisible (l);
}

void styleTitle (juce::Label& l, const juce::String& text)
{
    l.setText (text, juce::dontSendNotification);
    l.setColour (juce::Label::textColourId, look::text);
    l.setFont (juce::FontOptions (15.0f, juce::Font::bold));
}
} // namespace

//==============================================================================
MutatePanel::MutatePanel (SourcererProcessor& p, const src::Selection& sel, State& s, std::function<void()> closed)
    : proc (p), selection (sel.orAll()), state (s), onClosed (std::move (closed))
{
    proc.getHistory().begin();
    base = src::readGrid (proc.getEngine().getPattern());
    state.offset = {};
    state.offset.offset = true;

    styleTitle (title, sel.any() ? "Mutate the selected steps" : "Mutate the whole grid");
    addAndMakeVisible (title);
    hint.setText ("Changes are live. Close the box to keep them (Undo takes them back).", juce::dontSendNotification);
    hint.setColour (juce::Label::textColourId, look::textDim);
    hint.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (hint);

    randomButton.setTooltip ("Random: every step changes by a different random amount, up to the slider values.");
    offsetButton.setTooltip ("Offset: every step changes by exactly the same amount (e.g. all 3 semitones up).");
    for (auto* b : { &randomButton, &offsetButton })
    {
        b->setClickingTogglesState (true);
        b->setRadioGroupId (2001);
        addAndMakeVisible (*b);
    }
    randomButton.onClick = [this] { setMode (false); };
    offsetButton.onClick = [this] { setMode (true); };

    auto changed = [this] { apply(); };
    setupSlider (*this, volume, volumeLabel, "Volume (y)", "How much the volume of each step changes.", changed);
    setupSlider (*this, pan, panLabel, "Pan (x)", "How much each step moves left/right.", changed);
    setupSlider (*this, pitch, pitchLabel, "Pitch (z)", "How many semitones each step moves up/down.", changed);
    setupSlider (*this, chance, chanceLabel, "Chance", "Random: lowers the chance of some steps.\nOffset: raises or lowers every step's chance.", changed);
    setupSlider (*this, timing, timingLabel, "Timing", "How many steps get a random repeat or stretch.", changed);

    semitones.setTooltip ("Random pitch changes in whole semitones (in tune). Off = any amount (detuned).");
    semitones.setToggleState (state.random.wholeSemitones, juce::dontSendNotification);
    semitones.onClick = [this] { state.random.wholeSemitones = semitones.getToggleState(); apply(); };
    addAndMakeVisible (semitones);

    mutateButton.setTooltip ("Roll new random values (from the steps as they were when you opened this box).");
    mutateButton.onClick = [this] { state.random.seed = (uint32_t) random.nextInt(); apply(); };
    keepButton.setTooltip ("Keep what you hear and carry on mutating from there.");
    keepButton.onClick = [this]
    {
        base = src::readGrid (proc.getEngine().getPattern());
        if (state.offsetMode) { state.offset = {}; state.offset.offset = true; loadSliders(); }
        else state.random.seed = (uint32_t) random.nextInt();
    };
    resetButton.setTooltip ("Set the sliders back to zero (no change).");
    resetButton.onClick = [this]
    {
        auto& m = current();
        m.volume = m.pan = m.pitch = m.chance = m.timing = 0.0f;
        loadSliders();
        apply();
    };
    for (auto* b : { &mutateButton, &keepButton, &resetButton }) addAndMakeVisible (*b);

    random.setSeedRandomly();
    if (state.random.seed == 1) state.random.seed = (uint32_t) random.nextInt();
    setMode (state.offsetMode);
    setSize (380, 330);
}

MutatePanel::~MutatePanel()
{
    proc.getHistory().commit();
    if (onClosed) onClosed();
}

void MutatePanel::setMode (bool offset)
{
    state.offsetMode = offset;
    randomButton.setToggleState (! offset, juce::dontSendNotification);
    offsetButton.setToggleState (offset, juce::dontSendNotification);

    const double lo = offset ? -100.0 : 0.0;
    for (auto* s : { &volume, &pan, &chance, &timing })
    {
        s->setRange (lo, 100.0, 1.0);
        s->setTextValueSuffix (" %");
        s->setDoubleClickReturnValue (true, 0.0);
    }
    pitch.setRange (offset ? -24.0 : 0.0, 24.0, offset ? 1.0 : 0.1);
    pitch.setTextValueSuffix (" st");
    pitch.setDoubleClickReturnValue (true, 0.0);
    timing.setEnabled (! offset);
    timingLabel.setEnabled (! offset);
    semitones.setEnabled (! offset);
    mutateButton.setEnabled (! offset);
    loadSliders();
    apply();
}

void MutatePanel::loadSliders()
{
    const auto& m = current();
    volume.setValue (m.volume * 100.0, juce::dontSendNotification);
    pan.setValue (m.pan * 100.0, juce::dontSendNotification);
    pitch.setValue (m.pitch, juce::dontSendNotification);
    chance.setValue (m.chance * 100.0, juce::dontSendNotification);
    timing.setValue (state.offsetMode ? 0.0 : m.timing * 100.0, juce::dontSendNotification);
}

void MutatePanel::apply()
{
    auto& m = current();
    m.offset = state.offsetMode;
    m.volume = (float) volume.getValue() / 100.0f;
    m.pan    = (float) pan.getValue() / 100.0f;
    m.pitch  = (float) pitch.getValue();
    m.chance = (float) chance.getValue() / 100.0f;
    m.timing = state.offsetMode ? 0.0f : (float) timing.getValue() / 100.0f;
    m.wholeSemitones = state.offsetMode || state.random.wholeSemitones;

    src::CellGrid g;
    src::mutateCells (g, base, selection, m, proc.getEngine().getQuantizeIndex());
    src::writeGrid (proc.getEngine().getPattern(), g);
}

void MutatePanel::resized()
{
    auto area = getLocalBounds().reduced (10);
    title.setBounds (area.removeFromTop (22));
    hint.setBounds (area.removeFromTop (18));
    area.removeFromTop (6);
    auto modes = area.removeFromTop (26);
    randomButton.setBounds (modes.removeFromLeft (90));
    modes.removeFromLeft (4);
    offsetButton.setBounds (modes.removeFromLeft (90));
    area.removeFromTop (6);

    using Pair = std::pair<juce::Label*, juce::Slider*>;
    for (auto pair : std::initializer_list<Pair> { { &volumeLabel, &volume }, { &panLabel, &pan }, { &pitchLabel, &pitch },
                                                   { &chanceLabel, &chance }, { &timingLabel, &timing } })
    {
        auto line = area.removeFromTop (32);
        pair.first->setBounds (line.removeFromLeft (80));
        pair.second->setBounds (line.reduced (0, 5));
    }
    semitones.setBounds (area.removeFromTop (26).withTrimmedLeft (76));
    area.removeFromTop (8);
    auto buttons = area.removeFromTop (28);
    mutateButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (6);
    keepButton.setBounds (buttons.removeFromLeft (80));
    resetButton.setBounds (buttons.removeFromRight (80));
}

void MutatePanel::paint (juce::Graphics& g) { g.fillAll (look::panel); }

//==============================================================================
CurvePanel::CurvePanel (SourcererProcessor& p, const src::Area& a, src::CurveSettings& s, const src::CellValue& tmpl,
                        std::function<void()> closed)
    : proc (p), area (a), settings (s), cellTemplate (tmpl), onClosed (std::move (closed))
{
    proc.getHistory().begin();
    base = src::readGrid (proc.getEngine().getPattern());
    random.setSeedRandomly();

    const bool whole = area.rows == src::kNumRows && area.cols == src::kNumSteps;
    styleTitle (title, whole ? "Curve over the whole grid" : "Curve inside the selection");
    addAndMakeVisible (title);

    static const char* names[] = { "Sine", "Exp", "Ramp", "Triangle", "S&H", "Noise" };
    static const char* tips[] = { "A smooth wave.", "Starts slow and rises faster and faster.", "A straight rise, then it starts again.",
                                  "Up, then down.", "Sample & Hold: random heights that hold for a while (4 per cycle).\nClick again for new ones.",
                                  "A new random height on every step.\nClick again for new ones." };
    for (int i = 0; i < 6; ++i)
    {
        auto* b = shapeButtons.add (new juce::TextButton (names[i]));
        b->setClickingTogglesState (false);
        b->setTooltip (tips[i]);
        b->onClick = [this, i] { chooseShape ((src::CurveShape) i); };
        addAndMakeVisible (b);
    }

    flipX.setTooltip ("Play the curve backwards.");
    flipY.setTooltip ("Turn the curve upside down.");
    for (auto* b : { &flipX, &flipY })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (*b);
    }
    flipX.setToggleState (settings.flipX, juce::dontSendNotification);
    flipY.setToggleState (settings.flipY, juce::dontSendNotification);
    flipX.onClick = [this] { settings.flipX = flipX.getToggleState(); apply(); };
    flipY.onClick = [this] { settings.flipY = flipY.getToggleState(); apply(); };

    auto changed = [this]
    {
        settings.period  = (float) period.getValue();
        settings.scale   = (float) scale.getValue() / 100.0f;
        settings.xOffset = (float) xOffset.getValue() / 100.0f;
        settings.yOffset = (float) yOffset.getValue() / 100.0f;
        apply();
    };
    setupSlider (*this, period, periodLabel, "Period", "Steps per cycle. 16 = one cycle per bar at 1/16.", changed);
    setupSlider (*this, scale, scaleLabel, "Scale", "Height of the curve (how many rows it spans).", changed);
    setupSlider (*this, xOffset, xOffsetLabel, "X offset", "Slide the curve along time (a fraction of one cycle).", changed);
    setupSlider (*this, yOffset, yOffsetLabel, "Y offset", "Move the whole curve up or down.", changed);
    period.setRange (1.0, 64.0, 1.0);
    period.setTextValueSuffix (" steps");
    scale.setRange (0.0, 100.0, 1.0);
    xOffset.setRange (0.0, 100.0, 1.0);
    yOffset.setRange (-100.0, 100.0, 1.0);
    for (auto* sl : { &scale, &xOffset, &yOffset }) sl->setTextValueSuffix (" %");
    period.setDoubleClickReturnValue (true, 16.0);
    scale.setDoubleClickReturnValue (true, 100.0);
    xOffset.setDoubleClickReturnValue (true, 0.0);
    yOffset.setDoubleClickReturnValue (true, 0.0);
    period.setValue (settings.period, juce::dontSendNotification);
    scale.setValue (settings.scale * 100.0, juce::dontSendNotification);
    xOffset.setValue (settings.xOffset * 100.0, juce::dontSendNotification);
    yOffset.setValue (settings.yOffset * 100.0, juce::dontSendNotification);

    setSize (400, 300);
    apply();   // draw straight away: what you see is what you hear
}

CurvePanel::~CurvePanel()
{
    proc.getHistory().commit();
    if (onClosed) onClosed();
}

void CurvePanel::chooseShape (src::CurveShape shape)
{
    const bool randomShape = shape == src::CurveShape::sampleHold || shape == src::CurveShape::noise;
    if (shape == settings.shape && randomShape) settings.seed = (uint32_t) random.nextInt();   // re-roll
    settings.shape = shape;
    apply();
}

void CurvePanel::apply()
{
    for (int i = 0; i < shapeButtons.size(); ++i)
        shapeButtons[i]->setToggleState ((int) settings.shape == i, juce::dontSendNotification);
    src::CellGrid g;
    src::drawCurve (g, base, area, settings, cellTemplate);
    src::writeGrid (proc.getEngine().getPattern(), g);
    repaint();
}

void CurvePanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    title.setBounds (r.removeFromTop (22));
    r.removeFromTop (6);
    auto shapes = r.removeFromTop (26);
    const int w = shapes.getWidth() / 6;
    for (auto* b : shapeButtons) b->setBounds (shapes.removeFromLeft (w).reduced (1, 0));
    r.removeFromTop (6);
    auto flips = r.removeFromTop (26);
    flipX.setBounds (flips.removeFromLeft (80));
    flips.removeFromLeft (4);
    flipY.setBounds (flips.removeFromLeft (80));
    previewArea = flips.withTrimmedLeft (12);
    r.removeFromTop (6);

    using Pair = std::pair<juce::Label*, juce::Slider*>;
    for (auto pair : std::initializer_list<Pair> { { &periodLabel, &period }, { &scaleLabel, &scale },
                                                   { &xOffsetLabel, &xOffset }, { &yOffsetLabel, &yOffset } })
    {
        auto line = r.removeFromTop (32);
        pair.first->setBounds (line.removeFromLeft (70));
        pair.second->setBounds (line.reduced (0, 5));
    }
}

void CurvePanel::paint (juce::Graphics& g)
{
    g.fillAll (look::panel);
    if (previewArea.isEmpty()) return;

    // A small picture of the curve.
    g.setColour (look::background);
    g.fillRect (previewArea);
    juce::Path p;
    const int n = juce::jmax (2, area.cols);
    for (int k = 0; k < n; ++k)
    {
        const float x = (float) previewArea.getX() + (float) previewArea.getWidth() * ((float) k + 0.5f) / (float) n;
        const float y = (float) previewArea.getBottom() - 2.0f - ((float) previewArea.getHeight() - 4.0f) * src::curveValue (settings, k, area.cols);
        if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (look::accent);
    g.strokePath (p, juce::PathStrokeType (1.5f));
}
