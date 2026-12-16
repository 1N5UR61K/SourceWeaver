#include "ToolPanels.h"
#include "Look.h"
#include "source/Scales.h"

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
MutatePanel::MutatePanel (SourceweaverProcessor& p, const src::Selection& sel, State& s, std::function<void()> closed)
    : proc (p), selection (sel.orAll()), state (s), onClosed (std::move (closed))
{
    proc.getHistory().begin();
    base = src::readGrid (proc.getEngine().getPattern());
    // Every visit starts from zero: nothing changes until you move a slider (only the mode and
    // "Whole semitones" are remembered).
    zeroAmounts (state.random);
    zeroAmounts (state.offset);
    state.offset.offset = true;

    styleTitle (title, sel.any() ? "Mutate the selected steps" : "Mutate the whole grid");
    addAndMakeVisible (title);
    hint.setText ("Changes are live. Mutate applies them and sets the sliders back to zero.", juce::dontSendNotification);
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
    setupSlider (*this, timing, timingLabel, "Timing", "Random: how many steps get a random repeat or stretch.\n"
                                                      "Offset: moves every step's timing the same number of notches\n"
                                                      "(right = faster repeats, left = longer stretches).", changed);
    setupSlider (*this, length, lengthLabel, "Length", "Random: how many steps get a random length, from a quarter of a cell to 4 cells\n"
                                                      "(MIDI: longer or shorter notes; samples: stretched longer, or cut shorter).\n"
                                                      "25% = about a quarter of the steps, 100% = all of them.\n"
                                                      "Offset: makes every step the same amount longer or shorter (in cells).", changed);

    semitones.setTooltip ("Random pitch changes in whole semitones (in tune). Off = any amount (detuned).");
    semitones.setToggleState (state.random.wholeSemitones, juce::dontSendNotification);
    semitones.onClick = [this] { state.random.wholeSemitones = semitones.getToggleState(); apply(); };
    addAndMakeVisible (semitones);

    mutateButton.setTooltip ("Apply what you hear, and set the sliders back to zero for a new mutation\n"
                             "(of the same steps, or close the box and pick others). Closing the box also keeps the changes.");
    mutateButton.onClick = [this]
    {
        base = src::readGrid (proc.getEngine().getPattern());   // the mutated steps are now the starting point
        zeroAmounts (current());
        state.random.seed = (uint32_t) random.nextInt();
        loadSliders();
    };
    rerollButton.setTooltip ("Random mode: roll new random values with the same slider amounts.");
    rerollButton.onClick = [this] { state.random.seed = (uint32_t) random.nextInt(); apply(); };
    resetButton.setTooltip ("Set the sliders back to zero (no change).");
    resetButton.onClick = [this]
    {
        zeroAmounts (current());
        loadSliders();
        apply();
    };
    for (auto* b : { &mutateButton, &rerollButton, &resetButton }) addAndMakeVisible (*b);

    random.setSeedRandomly();
    if (state.random.seed == 1) state.random.seed = (uint32_t) random.nextInt();
    setMode (state.offsetMode);
    setSize (380, 362);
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
    for (auto* s : { &volume, &pan, &chance, &timing, &length })
    {
        s->setRange (lo, 100.0, 1.0);
        s->setTextValueSuffix (" %");
        s->setDoubleClickReturnValue (true, 0.0);
    }
    if (offset)
    {
        timing.setRange (-12.0, 12.0, 1.0);
        timing.setTextValueSuffix (" notches");
        length.setRange (-4.0, 4.0, 0.125);
        length.setTextValueSuffix (" cells");
    }
    for (auto* s : { &timing, &length })
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, offset ? 80 : 62, 20);
    pitch.setRange (offset ? -24.0 : 0.0, 24.0, offset ? 1.0 : 0.1);
    pitch.setTextValueSuffix (" st");
    pitch.setDoubleClickReturnValue (true, 0.0);
    semitones.setEnabled (! offset);
    rerollButton.setEnabled (! offset);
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
    timing.setValue (state.offsetMode ? m.timing : m.timing * 100.0, juce::dontSendNotification);
    length.setValue (state.offsetMode ? m.length : m.length * 100.0, juce::dontSendNotification);
}

void MutatePanel::apply()
{
    auto& m = current();
    m.offset = state.offsetMode;
    m.volume = (float) volume.getValue() / 100.0f;
    m.pan    = (float) pan.getValue() / 100.0f;
    m.pitch  = (float) pitch.getValue();
    m.chance = (float) chance.getValue() / 100.0f;
    m.timing = state.offsetMode ? (float) timing.getValue() : (float) timing.getValue() / 100.0f;
    m.length = state.offsetMode ? (float) length.getValue() : (float) length.getValue() / 100.0f;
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
                                                   { &chanceLabel, &chance }, { &timingLabel, &timing }, { &lengthLabel, &length } })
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
    rerollButton.setBounds (buttons.removeFromLeft (80));
    resetButton.setBounds (buttons.removeFromRight (80));
}

void MutatePanel::paint (juce::Graphics& g) { g.fillAll (look::panel); }

//==============================================================================
CurvePanel::CurvePanel (SourceweaverProcessor& p, const src::Area& a, src::CurveSettings& s, const src::CellValue& tmpl,
                        std::function<void()> closed)
    : proc (p), area (a), settings (s), cellTemplate (tmpl), onClosed (std::move (closed))
{
    proc.getHistory().begin();
    base = src::readGrid (proc.getEngine().getPattern());
    random.setSeedRandomly();

    const bool whole = area.rows == src::kNumRows && area.cols == src::gridColumns();
    styleTitle (title, juce::String (whole ? "Curve over the whole grid" : "Curve inside the selection") + (proc.isMonoTool() ? "  (Mono)" : ""));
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
    if (proc.isMonoTool()) src::keepOnePerColumn (g, base, area.col, area.cols);   // Mono: one step per column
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

//==============================================================================
juce::String GeneratorPanel::titleFor (src::GenKind k)
{
    switch (k)
    {
        case src::GenKind::drum:       return "Drum pattern";
        case src::GenKind::euclidean:  return "Euclidean rhythm";
        case src::GenKind::fibonacci:  return "Fibonacci / golden ratio";
        case src::GenKind::randomWalk: return "Random walk";
        case src::GenKind::density:    return "Density";
        case src::GenKind::automaton:  return "Cellular automaton";
        case src::GenKind::markov:     return "Learn from this (Markov)";
        case src::GenKind::polymeter:  return "Polymeter";
        case src::GenKind::scales:     return "Scales";
    }
    return {};
}

GeneratorPanel::GeneratorPanel (SourceweaverProcessor& p, src::GenKind k, src::GenSettings& s, const Targets& t,
                                const src::CellValue& tmpl, std::function<void()> closed)
    : proc (p), kind (k), settings (s), targets (t), cellTemplate (tmpl), onClosed (std::move (closed))
{
    proc.getHistory().begin();
    base = src::readGrid (proc.getEngine().getPattern());
    random.setSeedRandomly();
    if (settings.seed == 1) settings.seed = (uint32_t) random.nextInt();

    styleTitle (title, titleFor (kind) + (proc.isMonoTool() ? "  (Mono)" : ""));
    addAndMakeVisible (title);
    hint.setColour (juce::Label::textColourId, look::textDim);
    hint.setFont (juce::FontOptions (12.0f));
    hint.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (hint);
    note.setColour (juce::Label::textColourId, look::text);
    note.setFont (juce::FontOptions (12.0f));
    note.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (note);

    // Where to write. The drum generator only rewrites rows that have a drum role.
    whereLabel.setText ("Write to", juce::dontSendNotification);
    whereLabel.setColour (juce::Label::textColourId, look::textDim);
    addAndMakeVisible (whereLabel);
    if (targets.hasSelection) whereBox.addItem ("The selection", 1);
    whereBox.addItem ("Selected rows (" + juce::String ((int) targets.selectedRows.size()) + ")", 2);
    whereBox.addItem ("All rows with sounds", 3);
    whereBox.addItem ("Every row", 4);
    const bool twoD = kind == src::GenKind::drum || kind == src::GenKind::randomWalk || kind == src::GenKind::automaton || kind == src::GenKind::scales;
    whereBox.setSelectedId (targets.hasSelection ? 1 : twoD ? 3 : 2, juce::dontSendNotification);
    whereBox.setTooltip ("Where the steps go. Rows and 'all' use the whole pattern length.\n"
                         "Everything else in the grid stays as it is.");
    whereBox.onChange = [this] { apply(); };
    addAndMakeVisible (whereBox);

    rollButton.setTooltip ("Roll the dice again: a new variation with the same settings.");
    rollButton.onClick = [this] { roll(); };
    addAndMakeVisible (rollButton);

    build();

    int h = 10 + 22 + 52 + 30 + (int) choiceSpecs.size() * 30 + (int) sliderSpecs.size() * 30 + 40 + 34 + 10;
    if (kind == src::GenKind::drum) h += 26;
    setSize (460, h);
    apply();   // what you see is what you hear
}

GeneratorPanel::~GeneratorPanel()
{
    proc.getHistory().commit();
    if (onClosed) onClosed();
}

void GeneratorPanel::build()
{
    auto& s = settings;
    auto pct = [] (float& v) { return std::make_pair (std::function<double()> ([&v] { return v * 100.0; }),
                                                      std::function<void (double)> ([&v] (double x) { v = (float) (x / 100.0); })); };
    auto num = [] (int& v) { return std::make_pair (std::function<double()> ([&v] { return (double) v; }),
                                                    std::function<void (double)> ([&v] (double x) { v = (int) std::lround (x); })); };
    auto addPct = [&] (const juce::String& l, const juce::String& tip, float& v, std::function<bool()> en = {})
    {
        auto f = pct (v);
        sliderSpecs.push_back ({ l, tip, 0.0, 100.0, 1.0, " %", f.first, f.second, std::move (en) });
    };
    auto addNum = [&] (const juce::String& l, const juce::String& tip, int& v, double lo, double hi, const juce::String& suffix = {},
                       std::function<bool()> en = {})
    {
        auto f = num (v);
        sliderSpecs.push_back ({ l, tip, lo, hi, 1.0, suffix, f.first, f.second, std::move (en) });
    };
    auto addChoice = [&] (const juce::String& l, const juce::String& tip, const juce::StringArray& items, int& v, int offset = 0)
    {
        choiceSpecs.push_back ({ l, tip, items, [&v, offset] { return v + offset; }, [&v, offset] (int i) { v = i - offset; } });
    };

    switch (kind)
    {
        case src::GenKind::drum:
        {
            hint.setText ("Beats that behave like classic drum-machine patterns.\n"
                          "Play on: drum rows only, or any rows in order (1st row = kick part,\n"
                          "2nd = snare, 3rd = closed hat, 4th = open hat, 5th = clap...).",
                          juce::dontSendNotification);
            juce::StringArray styles { "Any style" };
            for (int i = 0; i < src::kNumDrumStyles; ++i) styles.add (src::drumStyleName (i));
            addChoice ("Style", "Which family of beats to learn from.", styles, s.drStyle, 1);
            {
                // With no drum sounds found, start in "any rows" mode so it always does something.
                bool anyDrums = false;
                for (int r : targets.soundRows) anyDrums = anyDrums || proc.getDrumRole (r) != src::DrumRole::none;
                if (! anyDrums) s.drAnyRows = true;
            }
            choiceSpecs.push_back ({ "Play on",
                                     "Drum rows: only rows whose sound is a drum (guessed from the name, or set by\n"
                                     "right-clicking a row name).\n"
                                     "Any rows, in order: whatever the sounds are, the rows you write to take the parts in order:\n"
                                     "1st = kick, 2nd = snare, 3rd = closed hat, 4th = open hat, 5th = clap, then rim, cymbal...",
                                     { "Drum rows (by role)", "Any rows, in order" },
                                     [this] { return settings.drAnyRows ? 1 : 0; },
                                     [this] (int i) { settings.drAnyRows = i == 1; } });
            addPct ("Density", "How busy the beat is. 50% = typical for the style.", s.drDensity);
            addPct ("Wildness", "How far the beat strays from what the style usually does.", s.drWild);
            addPct ("Variation", "How different the second bar (and later ones) is from the first.", s.drVariation);
            addPct ("Ghost notes", "Quiet extra snare notes in between.", s.drGhost);
            addPct ("Ratchets", "Quick repeats on hats (and in fills), using Repeat timing.", s.drRatchet);
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            fillToggle.setTooltip ("End the pattern with a drum fill (toms or snare), learned from drum rolls.");
            fillToggle.setToggleState (s.drFill, juce::dontSendNotification);
            fillToggle.onClick = [this] { settings.drFill = fillToggle.getToggleState(); apply(); };
            addAndMakeVisible (fillToggle);
            break;
        }
        case src::GenKind::euclidean:
            hint.setText ("Spreads the hits as evenly as possible over the steps (e.g. 5 in 16) on each row.\n"
                          "Hits per row adds hits on every next row: instant polyrhythms.", juce::dontSendNotification);
            addNum ("Steps", "Length of the rhythm. It keeps looping over the pattern.", s.eSteps, 1, src::gridColumns());
            addNum ("Hits", "How many hits in those steps.", s.eHits, 0, src::gridColumns());
            addNum ("Rotate", "Shift the rhythm to the right.", s.eRotate, 0, src::gridColumns() - 1);
            addNum ("Hits per row", "Hits added (or taken away) on each next row.", s.eSpread, -8, 8);
            addNum ("Accents", "That many of the hits (spread evenly) are louder, the others quieter. 0 = all the same.",
                    s.eAccents, 0, 16);
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            break;
        case src::GenKind::fibonacci:
            hint.setText ("Golden ratio: hits spread by the golden ratio, so the rhythm never quite repeats.\n"
                          "Fibonacci gaps: hits 1, 1, 2, 3, 5, 8... steps apart.", juce::dontSendNotification);
            addChoice ("Mode", "Golden ratio or Fibonacci gaps.", { "Golden ratio", "Fibonacci gaps" }, s.fMode);
            addPct ("Density", "Golden ratio: how many of the steps play.", s.fDensity, [this] { return settings.fMode == 0; });
            addNum ("Longest gap", "Fibonacci gaps: the biggest gap before it starts again from 1.", s.fMaxGap, 1, 21, " steps",
                    [this] { return settings.fMode == 1; });
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            break;
        case src::GenKind::randomWalk:
            hint.setText ("One step per column that wanders up and down the rows, like a melody finding its way.\n"
                          "Works best over several rows with pitched or related sounds.", juce::dontSendNotification);
            addNum ("Jump", "The largest move up or down from one step to the next, in rows.", s.wJump, 0, 8, " rows");
            addPct ("Rests", "Chance of a silent step.", s.wRests);
            addPct ("Start", "Where the walk starts: 0% = bottom row, 100% = top row.", s.wStart);
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            break;
        case src::GenKind::density:
            hint.setText ("Fills the steps at random with the density you choose, leaning toward the beats you pick.\n"
                          "Random chance makes the pattern change every time round.", juce::dontSendNotification);
            addChoice ("Lean", "Where the hits like to fall.", { "Evenly", "Downbeats", "Offbeats", "Syncopated" }, s.dWeight);
            addPct ("Density", "How many of the steps play.", s.dDensity);
            addPct ("Random chance", "Gives the new steps random Chance values (0% = they always play).", s.dChance);
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            break;
        case src::GenKind::automaton:
            hint.setText ("1-D rule: the top row is the start and each row below grows from the one above (try 30, 90, 110).\n"
                          "Game of Life: random cells live and die for a few generations.", juce::dontSendNotification);
            addChoice ("Mode", "A 1-D rule or the Game of Life.", { "1-D rule", "Game of Life" }, s.aMode);
            addChoice ("Start", "1-D rule: start from one cell in the middle or a random row.", { "One cell", "Random" }, s.aStart);
            addNum ("Rule", "The rule number (0 to 255). 30 = chaos, 90 = triangles, 110 = complex, 184 = traffic.", s.aRule, 0, 255, {},
                    [this] { return settings.aMode == 0; });
            addPct ("Start density", "How full the random start is.", s.aSeedDensity,
                    [this] { return settings.aMode == 1 || settings.aStart == 1; });
            addNum ("Generations", "Game of Life: how many generations to run.", s.aGenerations, 0, 32, {},
                    [this] { return settings.aMode == 1; });
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            break;
        case src::GenKind::markov:
            hint.setText ("Learns the habits of the steps that are there (what tends to follow what)\n"
                          "and plays a new variation of them. Put a groove in first.", juce::dontSendNotification);
            addPct ("Change", "0% = keep the pattern, 100% = every step rolled from what was learned.", s.mChange);
            break;
        case src::GenKind::polymeter:
            hint.setText ("Each row loops its first few steps at its own length (5, 6, 7...),\n"
                          "so the rows drift against each other and meet again later.", juce::dontSendNotification);
            addNum ("Length", "Loop length of the first row.", s.pLength, 1, src::gridColumns(), " steps");
            addNum ("Added per row", "Added to the length on each next row.", s.pSpread, -4, 8);
            break;
        case src::GenKind::scales:
        {
            hint.setText ("Pick a scale: only the rows whose note is in it get steps, the others are left empty.\n"
                          "Each row's note is its MIDI note (set on the right, or with Note layout...).",
                          juce::dontSendNotification);
            juce::StringArray scaleNames;
            for (int i = 0; i < src::Scales::count(); ++i) scaleNames.add (src::Scales::name (i));
            addChoice ("Scale", "The scale. Only rows playing one of its notes are filled.", scaleNames, s.scScale);
            addChoice ("Root", "The key the scale starts on.",
                       { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" }, s.scRoot);
            juce::StringArray patterns;
            for (int i = 0; i < src::kNumScalePatterns; ++i) patterns.add (src::scalePatternName (i));
            addChoice ("Pattern", "How the notes of the scale are played:\n"
                                  "a wandering melody, arpeggios, random notes, chords, or every scale row filled.",
                       patterns, s.scPattern);
            addPct ("Density", "How many of the steps play.", s.scDensity);
            addNum ("Jump", "Melody and chords: the largest move from one note to the next.\n"
                            "Arpeggios: how many scale notes each step climbs.", s.scJump, 1, 7, " notes",
                    [this] { return settings.scPattern != 4 && settings.scPattern != 6; });
            addPct ("Humanize", "Small random volume changes on every step.", s.humanize);
            break;
        }
    }

    for (auto& c : choiceSpecs)
    {
        auto* box = choices.add (new juce::ComboBox());
        box->addItemList (c.items, 1);
        box->setSelectedItemIndex (c.get(), juce::dontSendNotification);
        box->setTooltip (c.tip);
        box->onChange = [this, box, &c] { c.set (box->getSelectedItemIndex()); updateEnabled(); apply(); };
        addAndMakeVisible (box);
        auto* l = choiceLabels.add (new juce::Label());
        l->setText (c.label, juce::dontSendNotification);
        l->setColour (juce::Label::textColourId, look::textDim);
        l->setTooltip (c.tip);
        addAndMakeVisible (l);
    }
    for (auto& spec : sliderSpecs)
    {
        auto* sl = sliders.add (new juce::Slider());
        auto* l = sliderLabels.add (new juce::Label());
        setupSlider (*this, *sl, *l, spec.label, spec.tip, {});
        sl->setRange (spec.min, spec.max, spec.step);
        sl->setTextValueSuffix (spec.suffix);
        sl->setValue (spec.get(), juce::dontSendNotification);
        sl->onValueChange = [this, sl, &spec] { spec.set (sl->getValue()); apply(); };
    }
    updateEnabled();
}

void GeneratorPanel::updateEnabled()
{
    for (size_t i = 0; i < sliderSpecs.size(); ++i)
    {
        const bool en = ! sliderSpecs[i].enabled || sliderSpecs[i].enabled();
        sliders[(int) i]->setEnabled (en);
        sliderLabels[(int) i]->setEnabled (en);
    }
}

src::GenTarget GeneratorPanel::currentTarget() const
{
    src::GenTarget t;
    t.col = 0;
    t.cols = juce::jlimit (1, src::gridColumns(), targets.length);
    switch (whereBox.getSelectedId())
    {
        case 1:
            for (int r = targets.selection.row; r < targets.selection.row + targets.selection.rows; ++r) t.rows.push_back (r);
            t.col = targets.selection.col;
            t.cols = targets.selection.cols;
            break;
        case 2: t.rows = targets.selectedRows; break;
        case 3: t.rows = targets.soundRows; break;
        default: for (int r = 0; r < src::kNumRows; ++r) t.rows.push_back (r); break;
    }
    for (int r = 0; r < src::kNumRows; ++r) t.rowNotes.push_back (proc.getRowMidi (r).note);
    return t;
}

void GeneratorPanel::roll()
{
    settings.seed = (uint32_t) random.nextInt() | 2u;
    apply();
}

void GeneratorPanel::apply()
{
    std::array<src::DrumRole, src::kNumRows> roles;
    for (int r = 0; r < src::kNumRows; ++r) roles[(size_t) r] = proc.getDrumRole (r);

    src::CellGrid g;
    const auto target = currentTarget();
    const auto message = src::generate (kind, settings, g, base, target, cellTemplate,
                                        proc.getEngine().getQuantizeIndex(), roles.data());
    if (proc.isMonoTool()) src::keepOnePerColumn (g, base, target.col, target.cols);   // Mono: one step per column
    src::writeGrid (proc.getEngine().getPattern(), g);

    juce::String text (message);
    if (text.isEmpty() && kind == src::GenKind::drum)
    {
        juce::StringArray used;
        for (size_t k = 0; k < target.rows.size(); ++k)
        {
            const int r = target.rows[k];
            const auto role = settings.drAnyRows ? src::drumRoleForPosition ((int) k) : roles[(size_t) r];
            if (role != src::DrumRole::none && used.size() < 8)
                used.add (juce::String (src::drumRoleName (role)) + " " + juce::String (r + 1));
        }
        text = "Rows: " + used.joinIntoString (", ") + (used.size() >= 8 ? " ..." : "");
    }
    if (text.isEmpty() && kind == src::GenKind::scales)
    {
        const auto inScale = src::rowsInScale (settings, target);
        juce::StringArray notes;
        for (int r : inScale)
            if (notes.size() < 10) notes.add (SourceweaverProcessor::noteName (proc.getRowMidi (r).note));
        text = juce::String ((int) inScale.size()) + " of " + juce::String ((int) target.rows.size()) + " rows are in the scale: "
             + notes.joinIntoString (" ") + (inScale.size() > 10 ? " ..." : "");
    }
    note.setText (text, juce::dontSendNotification);
}

void GeneratorPanel::resized()
{
    auto r = getLocalBounds().reduced (10);
    title.setBounds (r.removeFromTop (22));
    hint.setBounds (r.removeFromTop (52));
    auto where = r.removeFromTop (30).reduced (0, 3);
    whereLabel.setBounds (where.removeFromLeft (96));
    whereBox.setBounds (where);
    for (int i = 0; i < choices.size(); ++i)
    {
        auto line = r.removeFromTop (30).reduced (0, 3);
        choiceLabels[i]->setBounds (line.removeFromLeft (96));
        choices[i]->setBounds (line);
    }
    for (int i = 0; i < sliders.size(); ++i)
    {
        auto line = r.removeFromTop (30);
        sliderLabels[i]->setBounds (line.removeFromLeft (96));
        sliders[i]->setBounds (line.reduced (0, 4));
    }
    if (kind == src::GenKind::drum) fillToggle.setBounds (r.removeFromTop (26).withTrimmedLeft (92));
    r.removeFromTop (6);
    auto buttons = r.removeFromTop (28);
    rollButton.setBounds (buttons.removeFromLeft (110));
    r.removeFromTop (6);
    note.setBounds (r);
}

void GeneratorPanel::paint (juce::Graphics& g) { g.fillAll (look::panel); }
