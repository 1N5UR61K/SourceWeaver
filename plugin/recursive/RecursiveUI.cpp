#include "RecursiveUI.h"
#include "../Look.h"

using mmfx::Chain;

namespace recursive
{
namespace
{
juce::Colour accent (int moduleId) { return theme::accent (moduleId); }

const char* blurb (int moduleId)
{
    switch (moduleId)
    {
        case 0: return "DRIVE  -  Saturation and destruction. Tube and Tape are smooth and warm, the digital types are not.";
        case 1: return "FILTER  -  MS-20, Polivoks, Ladder, Diode or Comb. The Envelope opens it on every note (or audio hit with no MIDI); the follower opens it as the sound gets louder.";
        case 2: return "CROSS-MOD / SYNTH  -  Combines the sequencer with an oscillator or your audio input (Carrier = Sidechain). Synth mode: a voice played by the beat's loudness.";
        case 3: return "RESONATOR  -  Everything rings like strings, bells or plates. Exciter = Internal makes it a synth played by the sequencer's MIDI notes.";
        case 4: return "GLITCH SLICER  -  Tempo-synced cuts: Stutter, Warp (rolls) or Pusher (fills). Follows Sourceweaver's tempo.";
        default: return "";
    }
}

// The notes of a user scale as a one-octave keyboard (C = the Pitch / Root note). Click a key to add or remove it.
// Shared by every Morphic and Plangent (usr1_notes / usr2_notes, saved with the project). As in Recursive v1.2.
class ScaleKeys : public juce::Component, private juce::Timer
{
public:
    ScaleKeys (SourceweaverProcessor& p, int user, juce::Colour acc) : which (user), accentCol (acc)
    {
        param = dynamic_cast<juce::RangedAudioParameter*> (p.apvts.getParameter (user == 1 ? "usr1_notes" : "usr2_notes"));
        from.setTextWhenNothingSelected ("Copy a scale...");
        for (int i = 0; i < mmfx::Scales::kTable; ++i) from.addItem (mmfx::Scales::name (i), i + 1);
        from.onChange = [this]
        {
            const int i = from.getSelectedId() - 1;
            if (i < 0) return;
            const auto d = mmfx::Scales::get (i);
            int m = 0;
            for (int k = 0; k < d.len; ++k) m |= 1 << d.deg[k];
            setMask (m);
            from.setSelectedId (0, juce::dontSendNotification);
        };
        from.setTooltip ("Start from one of the built-in scales, then change single notes.");
        addAndMakeVisible (from);
        clear.onClick = [this] { setMask (1); };
        clear.setTooltip ("Keep only the root note.");
        addAndMakeVisible (clear);
        setLookAndFeel (&look);
        setSize (372, 196);
        startTimerHz (15);   // follows the other pages and project loads
    }
    ~ScaleKeys() override { setLookAndFeel (nullptr); }
    int mask() const { return param != nullptr ? juce::roundToInt (param->convertFrom0to1 (param->getValue())) : 0; }
    void setMask (int m)
    {
        if (param == nullptr) return;
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) (m & 0xFFF)));
        param->endChangeGesture();
        repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto bottom = r.removeFromBottom (26);
        clear.setBounds (bottom.removeFromRight (80));
        bottom.removeFromRight (8);
        from.setBounds (bottom);
    }
    juce::Rectangle<float> keyArea() const { return getLocalBounds().reduced (12).withTrimmedTop (40).withTrimmedBottom (36).toFloat(); }
    juce::Rectangle<float> keyRect (int k) const
    {
        const auto area = keyArea();
        const float ww = area.getWidth() / 7.0f;
        static const int white[] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
        static const float black[] = { 0, 0.68f, 0, 1.72f, 0, 0, 3.66f, 0, 4.7f, 0, 5.74f, 0 };
        if (white[k] >= 0) return { area.getX() + ww * (float) white[k], area.getY(), ww, area.getHeight() };
        return { area.getX() + ww * black[k], area.getY(), ww * 0.6f, area.getHeight() * 0.6f };
    }
    int keyAt (juce::Point<float> pt) const
    {
        for (int k : { 1, 3, 6, 8, 10 }) if (keyRect (k).contains (pt)) return k;   // black keys sit on top
        for (int k : { 0, 2, 4, 5, 7, 9, 11 }) if (keyRect (k).contains (pt)) return k;
        return -1;
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        const int k = keyAt (e.position);
        if (k >= 0) setMask (mask() ^ (1 << k));
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::panel);
        g.setColour (theme::text);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        g.drawText ("USER " + juce::String (which) + "  NOTES", 12, 8, getWidth() - 24, 18, juce::Justification::left);
        g.setColour (theme::dim);
        g.setFont (juce::FontOptions (11.5f));
        g.drawText ("C = the Pitch / Root note. Lit keys are in the scale; click to change.", 12, 24, getWidth() - 24, 14,
                    juce::Justification::left);
        const int m = mask();
        static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        auto drawKey = [&] (int k, bool isBlack)
        {
            auto r = keyRect (k).reduced (1.0f);
            const bool on = (m >> k) & 1;
            g.setColour (on ? accentCol : (isBlack ? theme::bg : theme::panel2.brighter (0.25f)));
            g.fillRoundedRectangle (r, 3.0f);
            g.setColour (on ? accentCol.brighter (0.5f) : theme::line);
            g.drawRoundedRectangle (r, 3.0f, 1.0f);
            g.setColour (on ? theme::bg : theme::dim);
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (names[k], r.removeFromBottom (18.0f), juce::Justification::centred);
        };
        for (int k : { 0, 2, 4, 5, 7, 9, 11 }) drawKey (k, false);
        for (int k : { 1, 3, 6, 8, 10 }) drawKey (k, true);
    }

private:
    void timerCallback() override { if (mask() != shown) { shown = mask(); repaint(); } }
    int which;
    juce::Colour accentCol;
    juce::RangedAudioParameter* param = nullptr;
    Look look;
    juce::ComboBox from;
    juce::TextButton clear { "Root only" };
    int shown = -1;
};
} // namespace

//==============================================================================
Look::Look()
{
    setColour (juce::ResizableWindow::backgroundColourId, theme::bg);
    setColour (juce::Label::textColourId, theme::text);
    setColour (juce::Slider::textBoxTextColourId, theme::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::rotarySliderOutlineColourId, theme::line);
    setColour (juce::ComboBox::backgroundColourId, theme::panel2);
    setColour (juce::ComboBox::outlineColourId, theme::brassDark);
    setColour (juce::ComboBox::textColourId, theme::text);
    setColour (juce::ComboBox::arrowColourId, theme::brass);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff161a18));
    setColour (juce::PopupMenu::textColourId, theme::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::phosphorDim);
    setColour (juce::PopupMenu::highlightedTextColourId, theme::phosphor.brighter (0.4f));
    setColour (juce::TextButton::buttonColourId, theme::panel2);
    setColour (juce::TextButton::buttonOnColourId, theme::phosphorDim);
    setColour (juce::TextButton::textColourOffId, theme::text);
    setColour (juce::TextButton::textColourOnId, theme::phosphor);
    setColour (juce::ToggleButton::textColourId, theme::text);
    setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff1b1f1d));
    setColour (juce::TooltipWindow::textColourId, theme::text);
    setColour (juce::TooltipWindow::outlineColourId, theme::brassDark);
}

void Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end, juce::Slider& s)
{
    auto bounds = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (5.0f);
    const float radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const float lw = 2.4f;
    const auto col = s.findColour (juce::Slider::rotarySliderFillColourId);

    g.setColour (theme::line);
    for (int i = 0; i <= 10; ++i)
    {
        const float a = start + (end - start) * (float) i / 10.0f;
        g.drawLine (juce::Line<float> (centre.getPointOnCircumference (radius + 1.0f, a), centre.getPointOnCircumference (radius - 2.0f, a)), 1.0f);
    }
    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius - lw - 2.0f, radius - lw - 2.0f, 0.0f, start, end, true);
    g.setColour (theme::screen);
    g.strokePath (track, juce::PathStrokeType (lw + 1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const bool bipolar = s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float from = bipolar ? (start + end) * 0.5f : start;
    juce::Path fill;
    fill.addCentredArc (centre.x, centre.y, radius - lw - 2.0f, radius - lw - 2.0f, 0.0f, std::min (from, angle), std::max (from, angle), true);
    if (std::abs (angle - from) > 0.01f) theme::glowStroke (g, fill, col, lw);

    const auto body = juce::Rectangle<float> (radius * 1.22f, radius * 1.22f).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2e3431), body.getX(), body.getY(),
                                             juce::Colour (0xff121513), body.getRight(), body.getBottom(), false));
    g.fillEllipse (body);
    g.setGradientFill (juce::ColourGradient (theme::brass, body.getX(), body.getY(), theme::brassDark, body.getRight(), body.getBottom(), false));
    g.drawEllipse (body, 1.4f);
    g.setColour (theme::text);
    g.drawLine ({ centre.getPointOnCircumference (radius * 0.12f, angle), centre.getPointOnCircumference (radius * 0.52f, angle) }, 2.0f);

    // Modulation: a soft band outside the knob over the range the modulators can push it (brighter while you
    // right-click + drag the amount), and while it plays a bright arc from the knob's own setting to where
    // it is pushed right now, with a dot there.
    const auto& props = s.getProperties();
    if (! props["modLo"].isVoid() || ! props["modPos"].isVoid())
    {
        const auto mc = props["modCol"].isVoid() ? theme::phosphor : juce::Colour ((juce::uint32) (int) props["modCol"]);
        const bool dragging = props.contains ("modDragging");
        const float rr = radius + 3.5f;
        if (! props["modLo"].isVoid())
        {
            const float lo = start + juce::jlimit (0.0f, 1.0f, (float) (double) props["modLo"]) * (end - start);
            const float hi = start + juce::jlimit (0.0f, 1.0f, (float) (double) props["modHi"]) * (end - start);
            if (hi - lo > 0.005f)
            {
                juce::Path band;
                band.addCentredArc (centre.x, centre.y, rr, rr, 0.0f, lo, hi, true);
                g.setColour (mc.withAlpha (dragging ? 0.75f : 0.3f));
                g.strokePath (band, juce::PathStrokeType (dragging ? 4.0f : 3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
                for (float e : { lo, hi })   // small ticks at both ends of the range
                    g.drawLine (juce::Line<float> (centre.getPointOnCircumference (rr - 2.5f, e), centre.getPointOnCircumference (rr + 2.5f, e)),
                                dragging ? 1.6f : 1.0f);
            }
        }
        if (! props["modPos"].isVoid())
        {
            const float ma = start + juce::jlimit (0.0f, 1.0f, (float) (double) props["modPos"]) * (end - start);
            juce::Path ring;
            ring.addCentredArc (centre.x, centre.y, rr, rr, 0.0f, std::min (angle, ma), std::max (angle, ma), true);
            g.setColour (mc.withAlpha (0.9f));
            g.strokePath (ring, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setColour (mc.brighter (0.5f));
            g.fillEllipse (juce::Rectangle<float> (4.5f, 4.5f).withCentre (centre.getPointOnCircumference (rr, ma)));
        }
    }
}
void Look::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool hi, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    const auto col = b.findColour (juce::ToggleButton::tickColourId);
    if (b.getButtonText().isEmpty())   // power button: a glowing LED in a brass bezel
    {
        const auto d = std::min (r.getWidth(), r.getHeight()) - 2.0f;
        const auto led = juce::Rectangle<float> (d, d).withCentre (r.getCentre());
        if (on) { g.setColour (col.withAlpha (0.18f)); g.fillEllipse (led.expanded (4.0f)); }
        g.setColour (on ? col : juce::Colour (0xff1a1d1b));
        g.fillEllipse (led.reduced (2.0f));
        g.setColour (theme::brassDark.brighter (0.2f));
        g.drawEllipse (led, 1.2f);
        return;
    }
    g.setColour (on ? col.withAlpha (0.22f) : (hi ? theme::panel2.brighter (0.08f) : theme::panel2));
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (on ? col : theme::brassDark);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
    const auto lamp = r.withWidth (r.getHeight()).reduced (r.getHeight() * 0.33f);
    g.setColour (on ? col : theme::line);
    g.fillEllipse (lamp.translated (4.0f, 0.0f));
    g.setColour (on ? col.brighter (0.3f) : theme::text);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    g.drawText (b.getButtonText().toUpperCase(), r.withTrimmedLeft (r.getHeight() * 0.7f), juce::Justification::centred);
}

void Look::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool hi, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (down ? theme::phosphorDim.withAlpha (0.6f) : on ? theme::phosphorDim.withAlpha (0.45f) : hi ? theme::panel2.brighter (0.1f) : theme::panel2);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (hi || on ? theme::brass : theme::brassDark);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
}

juce::Font Look::getTextButtonFont (juce::TextButton&, int h) { return juce::Font (juce::FontOptions (std::min (13.0f, (float) h * 0.58f), juce::Font::bold)); }

void Look::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
    g.setColour (theme::panel2);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (box.isMouseOver (true) ? theme::brass : theme::brassDark);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    juce::Path arrow;
    const float ax = (float) w - 14.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (theme::brass);
    g.fillPath (arrow);
}

juce::Font Look::getComboBoxFont (juce::ComboBox& b) { return juce::Font (juce::FontOptions (std::min (14.0f, (float) b.getHeight() * 0.6f))); }
juce::Font Look::getPopupMenuFont() { return juce::Font (juce::FontOptions (14.5f)); }

void Look::drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                             juce::Slider::SliderStyle style, juce::Slider& s)
{
    if (style != juce::Slider::LinearBar)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
        return;
    }
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    g.setColour (theme::screen);
    g.fillRoundedRectangle (r, 3.0f);
    const auto col = s.findColour (juce::Slider::trackColourId);
    g.setColour (col.withAlpha (0.35f));
    g.fillRoundedRectangle (r.withWidth (std::max (2.0f, pos - (float) x)), 3.0f);
    g.setColour (col);
    g.fillRect (juce::Rectangle<float> (std::max (r.getX(), pos - 1.5f), r.getY() + 2.0f, 1.5f, r.getHeight() - 4.0f));
    g.setColour (theme::brassDark);
    g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
    const auto& props = s.getProperties();   // modulated: the range as a soft band, the live value as a tick
    if (! props["modLo"].isVoid() || ! props["modPos"].isVoid())
    {
        const auto mc = props["modCol"].isVoid() ? theme::phosphor : juce::Colour ((juce::uint32) (int) props["modCol"]);
        const bool dragging = props.contains ("modDragging");
        if (! props["modLo"].isVoid())
        {
            const float lo = r.getX() + juce::jlimit (0.0f, 1.0f, (float) (double) props["modLo"]) * r.getWidth();
            const float hi = r.getX() + juce::jlimit (0.0f, 1.0f, (float) (double) props["modHi"]) * r.getWidth();
            g.setColour (mc.withAlpha (dragging ? 0.6f : 0.25f));
            g.fillRect (juce::Rectangle<float> (lo, r.getBottom() - (dragging ? 5.0f : 3.5f), juce::jmax (1.0f, hi - lo), dragging ? 5.0f : 3.5f));
        }
        if (! props["modPos"].isVoid())
        {
            const float mx = r.getX() + juce::jlimit (0.0f, 1.0f, (float) (double) props["modPos"]) * r.getWidth();
            g.setColour (mc);
            g.fillRect (juce::Rectangle<float> (mx - 1.0f, r.getY(), 2.0f, r.getHeight()));
        }
    }
}

//==============================================================================
Card::Card (Rack& r, SourceweaverProcessor& p, int id) : moduleId (id), rack (r)
{
    const juce::String pre = params::unitPrefix (r.getUnit()) + params::slotPrefix (id);
    power.setTooltip ("On / off");
    addAndMakeVisible (power);
    aPower = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, pre + "_on", power);

    mix.setSliderStyle (juce::Slider::LinearBar);
    mix.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    mix.setColour (juce::Slider::textBoxTextColourId, theme::text);
    mix.setTooltip ("Dry / wet. Right-click to modulate it.");
    addAndMakeVisible (mix);
    aMix = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, pre + "_mix", mix);
    mix.setComponentID (pre + "_mix");   // right-click = modulate it
    mix.textFromValueFunction = [] (double v) { return "mix " + juce::String (juce::roundToInt (v * 100)) + "%"; };
    mix.updateText();

    up.setTooltip ("Earlier in the chain");
    down.setTooltip ("Later in the chain");
    up.onClick = [this] { rack.moveModule (moduleId, position - 1); };
    down.onClick = [this] { rack.moveModule (moduleId, position + 1); };
    for (auto* b : { &up, &down }) addAndMakeVisible (*b);
    for (juce::Component* c : { (juce::Component*) &power, (juce::Component*) &mix, (juce::Component*) &up, (juce::Component*) &down })
        c->setWantsKeyboardFocus (false), c->setMouseClickGrabsKeyboardFocus (false);
    typeChanged();
}

int Card::type() const { return rack.getProcessor().getRecursiveType (rack.getUnit(), moduleId); }

void Card::typeChanged()
{
    shownType = type();
    power.setColour (juce::ToggleButton::tickColourId, accent (shownType));
    mix.setColour (juce::Slider::trackColourId, accent (shownType).withAlpha (0.55f));
    repaint();
}

juce::Rectangle<int> Card::nameArea() const
{
    const bool compact = getHeight() < 80;
    const juce::String name = juce::String (Chain::moduleName (juce::jmax (0, shownType))).toUpperCase();
    const int w = juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (compact ? 14.0f : 16.0f, juce::Font::bold), name) + 18;
    return compact ? juce::Rectangle<int> (52, 4, w, 20) : juce::Rectangle<int> (12, 25, w, 20);
}

void Card::showTypeMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("Module in this slot");
    for (int t = 0; t < mmfx::MODULE_COUNT; ++t) m.addItem (t + 1, Chain::moduleName (t), true, t == type());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (nameArea())),
                     [safe = juce::Component::SafePointer<Card> (this)] (int r)
    {
        if (safe == nullptr || r <= 0) return;
        safe->rack.setSlotType (safe->moduleId, r - 1);
    });
}

void Card::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const int t = juce::jmax (0, shownType);
    const auto col = accent (t);
    g.setColour ((selected ? theme::panel2 : theme::panel).withAlpha (0.92f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (selected ? theme::brass : theme::brassDark.withAlpha (0.6f));
    g.drawRoundedRectangle (r, 6.0f, selected ? 1.6f : 1.0f);
    juce::Path left;   // the glowing accent line down the left side
    left.startNewSubPath (r.getX() + 3.0f, r.getY() + 8.0f);
    left.lineTo (r.getX() + 3.0f, r.getBottom() - 8.0f);
    if (selected) theme::glowStroke (g, left, col, 1.6f);
    else { g.setColour (col.withAlpha (0.6f)); g.strokePath (left, juce::PathStrokeType (1.4f)); }

    static const char* numerals[] = { "I", "II", "III", "IV", "V" };
    const bool compact = getHeight() < 80;   // Modulation on: number, glyph and name on one line
    g.setColour (theme::brass.withAlpha (0.8f));
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText (numerals[juce::jlimit (0, 4, position)], 12, compact ? 6 : 8, 26, 16, juce::Justification::left);
    theme::moduleGlyph (g, t, { compact ? 38.0f : 46.0f, compact ? 14.0f : 16.0f }, compact ? 6.5f : 7.5f,
                        selected ? col : col.withAlpha (0.75f), 1.0f);
    // The name: click it to pick another module for this slot (a small arrow says so).
    const auto na = nameArea();
    g.setColour (nameHover ? theme::brass.brighter (0.3f) : theme::text);
    g.setFont (juce::FontOptions (compact ? 14.0f : 16.0f, juce::Font::bold));
    g.drawText (juce::String (Chain::moduleName (t)).toUpperCase(), na.withTrimmedRight (14), juce::Justification::left);
    juce::Path arrow;
    const float ax = (float) na.getRight() - 7.0f, ay = (float) na.getCentreY();
    arrow.addTriangle (ax - 3.5f, ay - 1.5f, ax + 3.5f, ay - 1.5f, ax, ay + 2.5f);
    g.setColour (nameHover ? theme::brass.brighter (0.3f) : theme::brass.withAlpha (0.7f));
    g.fillPath (arrow);

    const auto meter = juce::Rectangle<float> (12.0f, compact ? 27.0f : 48.0f, (float) getWidth() - 24.0f, 3.0f);
    g.setColour (theme::screen);
    g.fillRoundedRectangle (meter, 1.5f);
    const float lv = juce::jlimit (0.0f, 1.0f, level);
    g.setColour (lv > 0.95f ? theme::warn : col);
    g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * lv), 1.5f);
}

void Card::resized()
{
    power.setBounds (getWidth() - 32, getHeight() < 80 ? 4 : 10, 22, 22);
    auto b = getLocalBounds().reduced (10, 6);
    auto bottom = b.removeFromBottom (22);
    down.setBounds (bottom.removeFromRight (22));
    bottom.removeFromRight (2);
    up.setBounds (bottom.removeFromRight (22));
    mix.setBounds (bottom.withTrimmedRight (6));
}

void Card::mouseDown (const juce::MouseEvent& e)
{
    rack.select (moduleId);
    if (nameArea().contains (e.getPosition()) && e.mods.isLeftButtonDown()) showTypeMenu();
}

void Card::mouseMove (const juce::MouseEvent& e)
{
    const bool h = nameArea().contains (e.getPosition());
    if (h != nameHover) { nameHover = h; setMouseCursor (h ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor); repaint(); }
}

//==============================================================================
Rack::Rack (SourceweaverProcessor& p, int u) : proc (p), unit (u)
{
    setLookAndFeel (&look);
    for (int id = 0; id < Chain::kSlots; ++id)
    {
        cards.push_back (std::make_unique<Card> (*this, p, id));
        addAndMakeVisible (*cards.back());
    }
    auto setupGain = [this] (juce::Slider& s, juce::Label& l, const char* text, const juce::String& id)
    {
        s.setComponentID (id);
        s.setSliderStyle (juce::Slider::LinearBar);
        s.setColour (juce::Slider::trackColourId, theme::brass.withAlpha (0.5f));
        s.setColour (juce::Slider::textBoxTextColourId, theme::text);
        s.setTooltip (params::tooltip (id));
        s.setWantsKeyboardFocus (false);
        s.setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (s);
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        l.setColour (juce::Label::textColourId, theme::dim);
        addAndMakeVisible (l);
    };
    setupGain (inGain, inLabel, "IN", params::unitId (unit, "in_gain"));
    setupGain (outGain, outLabel, "OUT", params::unitId (unit, "out_gain"));
    aIn = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, params::unitId (unit, "in_gain"), inGain);
    aOut = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, params::unitId (unit, "out_gain"), outGain);
    closeButton.setTooltip (juce::String (unit == 1 ? "Send Recursive 2" : "Send Recursive")
                            + " back into the void (it stops processing; its settings are kept). Its rows then play dry.");
    closeButton.setWantsKeyboardFocus (false);
    closeButton.setMouseClickGrabsKeyboardFocus (false);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);
    startTimerHz (20);
}

Rack::~Rack()
{
    setLookAndFeel (nullptr);
}

void Rack::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (theme::bg.withAlpha (0.55f));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (theme::brass.withAlpha (0.25f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    theme::logoMark (g, { 26.0f, 26.0f }, 30.0f, theme::brass, 1.4f);
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold).withKerningFactor (0.18f));
    g.drawText (unit == 1 ? "RECURSIVE 2" : "RECURSIVE", 50, 10, getWidth() - 80, 20, juce::Justification::left);
    g.setColour (theme::dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText (unit == 1 ? "for the rows set to FX 2, top to bottom" : "after the sequencer, top to bottom",
                50, 28, getWidth() - 60, 14, juce::Justification::left);
    // The signal path: a thread running down through the modules.
    if (! cardsArea.isEmpty())
    {
        g.setColour (theme::brass.withAlpha (0.35f));
        g.fillRect ((float) cardsArea.getCentreX(), (float) cardsArea.getY() - 6.0f, 1.0f, (float) cardsArea.getHeight() + 12.0f);
    }
}

int Rack::preferredHeight() const
{
    // Title, the five cards, IN / OUT.
    return modOpen ? 20 + 44 + Chain::kSlots * 60 + (Chain::kSlots - 1) * 6 + 12 + 24
                   : 20 + 44 + Chain::kSlots * 96 + (Chain::kSlots - 1) * 8 + 20 + 24;
}

void Rack::resized()
{
    auto area = getLocalBounds().reduced (10);
    closeButton.setBounds (getWidth() - 30, 8, 22, 22);
    area.removeFromTop (44);
    auto gains = area.removeFromBottom (24);
    inLabel.setBounds (gains.removeFromLeft (28));
    inGain.setBounds (gains.removeFromLeft (gains.getWidth() / 2 - 20));
    gains.removeFromLeft (8);
    outLabel.setBounds (gains.removeFromLeft (32));
    outGain.setBounds (gains);
    area.removeFromBottom (modOpen ? 12 : 20);
    cardsArea = area;
    layoutCards();
}

void Rack::layoutCards()
{
    const auto order = proc.getRecursiveOrder (unit);
    shownOrder = order;
    const int gap = modOpen ? 6 : 8;
    const int h = juce::jmin (96, (cardsArea.getHeight() - gap * (Chain::kSlots - 1)) / Chain::kSlots);
    for (int pos = 0; pos < Chain::kSlots; ++pos)
    {
        auto& c = *cards[(size_t) order[(size_t) pos]];
        c.position = pos;
        c.setBounds (cardsArea.getX(), cardsArea.getY() + pos * (h + gap), cardsArea.getWidth(), h);
        c.repaint();
    }
}

void Rack::select (int moduleId)
{
    for (auto& c : cards) if (c->type() != c->shownType) c->typeChanged();
    selected = moduleId;
    for (auto& c : cards) { c->selected = c->moduleId == moduleId; c->repaint(); }
    if (onSelect) onSelect (moduleId);
}

void Rack::clearSelection()
{
    selected = -1;
    for (auto& c : cards) { c->selected = false; c->repaint(); }
}

void Rack::moveModule (int moduleId, int newPosition)
{
    newPosition = juce::jlimit (0, Chain::kSlots - 1, newPosition);
    auto order = proc.getRecursiveOrder (unit);
    std::vector<int> v (order.begin(), order.end());
    v.erase (std::find (v.begin(), v.end(), moduleId));
    v.insert (v.begin() + newPosition, moduleId);
    std::copy (v.begin(), v.end(), order.begin());
    proc.setRecursiveOrder (order, unit);
    layoutCards();
}

void Rack::setSlotType (int slot, int type)
{
    proc.setRecursiveType (unit, slot, type);
    timerCallback();   // the card's colours, and the page if it shows this slot
}

void Rack::timerCallback()
{
    if (proc.getRecursiveOrder (unit) != shownOrder) layoutCards();
    for (auto& c : cards)   // a slot got another module (the menu, a project loaded): new colours, new page
        if (c->type() != c->shownType)
        {
            c->typeChanged();
            if (selected == c->moduleId) select (selected);
        }
    auto& chain = proc.getChain (unit);
    for (auto& c : cards)
    {
        const float lv = juce::jlimit (0.0f, 1.0f, std::sqrt (chain.tapOut[c->moduleId].takePeak()));
        c->level = lv > c->level ? lv : c->level * 0.85f;
        c->repaint();
    }
}

//==============================================================================
ModulePage::ModulePage (SourceweaverProcessor& p, int id, int u)
    : proc (p), moduleId (id), unit (u), type (p.getRecursiveType (u, id)), blurb (recursive::blurb (p.getRecursiveType (u, id)))
{
    // This slot's knobs for the module it holds ("s1_wrp_algo" = slot 1's Morphic; "r2_" for Recursive 2).
    const int ty = type;
    auto pid = [u, id, ty] (const char* plain) { return params::unitId (u, params::slotParamId (id, ty, plain)); };
    setLookAndFeel (&look);
    const auto col = accent (ty);
    for (const auto& item : params::pageItems (ty))
    {
        auto c = std::make_unique<Control>();
        c->kind = item.ctl;
        c->id = item.id;
        if (item.ctl == params::Ctl::Knob)
        {
            c->label = std::make_unique<juce::Label> ("", item.label);
            c->label->setJustificationType (juce::Justification::centred);
            c->label->setFont (juce::FontOptions (12.0f));
            addAndMakeVisible (*c->label);
            c->slider = std::make_unique<ModSlider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            c->slider->setComponentID (pid (item.id));   // right-click = modulate; the modulation ring finds it
            c->slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 76, 15);
            c->slider->setColour (juce::Slider::rotarySliderFillColourId, col);
            addAndMakeVisible (*c->slider);
            c->aS = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, pid (item.id), *c->slider);
            if (auto* prm = p.apvts.getParameter (pid (item.id)))
                c->slider->setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
        }
        else if (item.ctl == params::Ctl::Choice)
        {
            c->label = std::make_unique<juce::Label> ("", item.label);
            c->label->setFont (juce::FontOptions (11.5f));
            c->label->setColour (juce::Label::textColourId, theme::dim);
            addAndMakeVisible (*c->label);
            c->combo = std::make_unique<juce::ComboBox>();
            auto* prm = dynamic_cast<juce::AudioParameterChoice*> (p.apvts.getParameter (pid (item.id)));
            addAndMakeVisible (*c->combo);
            if (juce::String (item.id) == "wrp_carrier" && prm != nullptr)
            {
                // Recursive v1.4: the waves in a musical order (the FM family together) while the saved values keep
                // their append-only order: items are linked by id (= value + 1), never by position.
                for (int v : params::carrierMenuOrder())
                    if (v < prm->choices.size()) c->combo->addItem (prm->choices[v], v + 1);
                auto* box = c->combo.get();
                c->aP = std::make_unique<juce::ParameterAttachment> (*prm, [box] (float v)
                    { box->setSelectedId (juce::roundToInt (v) + 1, juce::dontSendNotification); }, nullptr);
                auto* att = c->aP.get();
                box->onChange = [box, att] { if (box->getSelectedId() > 0) att->setValueAsCompleteGesture ((float) (box->getSelectedId() - 1)); };
                att->sendInitialUpdate();
            }
            else
            {
                if (prm != nullptr) c->combo->addItemList (prm->choices, 1);
                c->aC = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, pid (item.id), *c->combo);
            }
        }
        else
        {
            c->toggle = std::make_unique<juce::ToggleButton> (item.label);
            c->toggle->setColour (juce::ToggleButton::tickColourId, col);
            addAndMakeVisible (*c->toggle);
            c->aB = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, pid (item.id), *c->toggle);
        }
        const juce::String tip = params::tooltip (item.id);   // (the same help for both Recursives)
        for (juce::Component* comp : { (juce::Component*) c->slider.get(), (juce::Component*) c->combo.get(),
                                       (juce::Component*) c->toggle.get(), (juce::Component*) c->label.get() })
            if (comp != nullptr)
            {
                if (auto* tc = dynamic_cast<juce::SettableTooltipClient*> (comp)) tc->setTooltip (tip);
                comp->setWantsKeyboardFocus (false);
                comp->setMouseClickGrabsKeyboardFocus (false);
            }
        controls.push_back (std::move (c));
    }

    // The screens (the Sound panel's waveform screen becomes the module's scope / spectrum).
    auto& chain = p.getChain (u);
    auto sr = [&p] { return p.getSampleRate() > 0 ? p.getSampleRate() : 48000.0; };
    // This unit's knobs by their plain IDs (raw values: they live as long as the processor).
    auto* rDrvAlgo = p.apvts.getRawParameterValue (pid ("drv_algo"));
    auto* rDrvChar = p.apvts.getRawParameterValue (pid ("drv_char"));
    auto* rDrvDrive = p.apvts.getRawParameterValue (pid ("drv_drive"));
    auto* rFltModel = p.apvts.getRawParameterValue (pid ("flt_model"));
    auto* rFltMode = p.apvts.getRawParameterValue (pid ("flt_mode"));
    auto* rFltRes = p.apvts.getRawParameterValue (pid ("flt_res"));
    auto add = [this] (vis::Visual* v) { visuals.emplace_back (v); addAndMakeVisible (*v); };
    switch (ty)
    {
        case mmfx::MODULE_DRIVE:
            add (new vis::TransferView (chain.tapIn[id], col, [rDrvAlgo, rDrvChar, rDrvDrive] (float x)
            {
                const int algo = juce::roundToInt (rDrvAlgo->load());
                const float k = rDrvChar->load();
                const float g = juce::Decibels::decibelsToGain (rDrvDrive->load());
                const float y = mmfx::DriveModule::transfer (algo, x * g, k);
                float ref = std::fabs (mmfx::DriveModule::transfer (algo, g, k));
                if (algo >= 2) ref = 1.0f;
                return y / std::max (ref, 0.2f);
            }));
            add (new vis::ScopeView (chain.tapIn[id], chain.tapOut[id], col));
            break;
        case mmfx::MODULE_FILTER:
        {
            auto* s = new vis::SpectrumView (chain.tapOut[id], sr, col, "spectrum + filter response");
            auto& flt = chain.filterAt[id];
            s->marker = [&flt] { return flt.displayCutoff.load(); };
            s->overlay = [rFltModel, rFltMode, rFltRes, &flt] (float hz)
            {
                return mmfx::FilterModule::responseDb (juce::roundToInt (rFltModel->load()), juce::roundToInt (rFltMode->load()),
                                                       flt.displayCutoff.load(), rFltRes->load(), hz);
            };
            add (s);
            break;
        }
        case mmfx::MODULE_WARPS:
        {
            // As in Recursive: the scope, then the oscillator's wave (the wavetable in depth); click it for the spectrum.
            add (new vis::ScopeView (chain.tapIn[id], chain.tapOut[id], col));
            auto* ov = new vis::OscView (chain.tapOut[id], sr, col);
            auto& wm = chain.warpsAt[id];
            auto* rOn = p.apvts.getRawParameterValue (params::unitId (u, juce::String (params::slotPrefix (id)) + "_on"));
            auto* rCarrier = p.apvts.getRawParameterValue (pid ("wrp_carrier"));
            // Live values (after modulation) while Morphic runs; the knobs while it is off.
            auto live = [rOn] (std::atomic<float>& v, std::atomic<float>* knob)
            { return [rOn, &v, knob] { return rOn->load() > 0.5f ? v.load() : knob->load(); }; };
            ov->carrier = [rCarrier] { return juce::roundToInt (rCarrier->load()); };
            // Recursive v1.3: in Synth mode the Algorithm knob picks the FM type of the FM waves.
            ov->alt = [rMode = p.apvts.getRawParameterValue (pid ("wrp_mode")), rAlgo = p.apvts.getRawParameterValue (pid ("wrp_algo"))]
            {
                if (juce::roundToInt (rMode->load()) != 1) return -1.0f;   // Recursive v1.4: the knob's job on this wave
                return rAlgo->load();
            };
            ov->fmLaw = [rMode = p.apvts.getRawParameterValue (pid ("wrp_mode")), rAlgo = p.apvts.getRawParameterValue (pid ("wrp_algo"))]
            {
                if (juce::roundToInt (rMode->load()) != 1) return (int) mmfx::FM_LEGACY;
                return (int) mmfx::fmLawFromKnob (rAlgo->load());
            };
            ov->pw = live (wm.livePw, p.apvts.getRawParameterValue (pid ("wrp_pw")));
            ov->wtPos = live (wm.liveWtPos, p.apvts.getRawParameterValue (pid ("wrp_wtpos")));
            ov->shape = live (wm.liveShape, p.apvts.getRawParameterValue (pid ("wrp_shape")));
            ov->table = [&p, u, id] { return p.getWavetable (u, id); };
            ov->tableName = [&p, u, id] { return p.wavetableName (u, id); };
            add (ov);
            break;
        }
        case mmfx::MODULE_RINGS:
            add (new vis::SpectrumView (chain.tapOut[id], sr, col, "spectrum  -  resonant partials"));
            add (new vis::ScopeView (chain.tapIn[id], chain.tapOut[id], col));
            break;
        case mmfx::MODULE_GLITCH:
            add (new vis::CutView (chain.glitchAt[id].display, col));
            add (new vis::HistoryView (chain.tapOut[id], sr, col, nullptr));
            break;
        default: break;
    }
    if (ty == mmfx::MODULE_GLITCH)
    {
        tempoInfo.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        tempoInfo.setColour (juce::Label::textColourId, col);
        addAndMakeVisible (tempoInfo);
    }
    if (ty == mmfx::MODULE_WARPS)
    {
        for (auto* b : { &wtLoad, &wtFromRow })
        {
            b->setWantsKeyboardFocus (false);
            b->setMouseClickGrabsKeyboardFocus (false);
            addChildComponent (*b);
        }
        wtName.setFont (juce::FontOptions (11.5f));
        wtName.setColour (juce::Label::textColourId, theme::dim);
        addChildComponent (wtName);
        wtLoad.setTooltip ("Load a wavetable (a WAV file of single-cycle waves, e.g. 2048 samples each; any other sound is cut into 64 waves).");
        wtFromRow.setTooltip ("Make a wavetable from one of your rows' sounds (cut into 64 waves). Also saved to Documents\\Sourceweaver\\Wavetables.");
        wtLoad.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Load a wavetable", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe = juce::Component::SafePointer<ModulePage> (this)] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (safe == nullptr || ! f.existsAsFile()) return;
                juce::String err;
                if (! safe->proc.loadWavetable (f, err, safe->unit, safe->moduleId)) safe->wtName.setText (err, juce::dontSendNotification);
            });
        };
        wtFromRow.onClick = [this]
        {
            juce::PopupMenu m;
            m.addSectionHeader ("Make a wavetable from");
            for (int r = 0; r < src::kNumSlots; ++r)
                if (! proc.isSlotEmpty (r)) m.addItem (r + 1, juce::String (r + 1).paddedLeft ('0', 2) + "  " + proc.getSlotName (r));
            if (m.getNumItems() <= 1) m.addItem (-1, "(no row has a sound yet)", false);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&wtFromRow),
                             [safe = juce::Component::SafePointer<ModulePage> (this)] (int r)
            {
                if (safe == nullptr || r <= 0) return;
                juce::String err;
                if (! safe->proc.wavetableFromRow (r - 1, err, safe->unit, safe->moduleId)) safe->wtName.setText (err, juce::dontSendNotification);
            });
        };
    }
    if (ty == mmfx::MODULE_WARPS || ty == mmfx::MODULE_RINGS)
    {
        scaleNotes.setTooltip ("Pick the notes of this user scale (shared by every Morphic and Plangent in both Recursives).");
        scaleNotes.setWantsKeyboardFocus (false);
        scaleNotes.setMouseClickGrabsKeyboardFocus (false);
        scaleNotes.onClick = [this]
        {
            const int sc = juce::roundToInt (proc.apvts.getRawParameterValue (params::unitId (unit,
                               params::slotParamId (moduleId, type, type == mmfx::MODULE_WARPS ? "wrp_scale" : "rng_scale")))->load());
            auto keys = std::make_unique<ScaleKeys> (proc, sc == mmfx::Scales::kUser2 ? 2 : 1, accent (type));
            auto* top = getTopLevelComponent();
            juce::CallOutBox::launchAsynchronously (std::move (keys), top->getLocalArea (this, scaleNotes.getBounds()), top);
        };
        addChildComponent (scaleNotes);
    }
    if (ty == mmfx::MODULE_RINGS) detector = &chain.ringsAt[id].detector;
    if (ty == mmfx::MODULE_WARPS) detector = &chain.warpsAt[id].detector;
    if (detector != nullptr) lastHits = detector->hits.load();
    startTimerHz (20);
    timerCallback();
}

ModulePage::~ModulePage()
{
    setLookAndFeel (nullptr);
}

void ModulePage::timerCallback()
{
    auto& apv = proc.apvts;
    auto val = [&apv, this] (const char* id)
    { return juce::roundToInt (apv.getRawParameterValue (params::unitId (unit, params::slotParamId (moduleId, type, id)))->load()); };
    if (scaleCombo != nullptr)
    {
        const int sc = val (type == mmfx::MODULE_WARPS ? "wrp_scale" : "rng_scale");
        if (sc != shownScale) { shownScale = sc; placeScaleNotes(); }
    }
    auto dim = [this] (std::function<bool (const juce::String&)> active)
    {
        for (auto& c : controls)
        {
            const float a = active (c->id) ? 1.0f : 0.3f;
            for (juce::Component* comp : { (juce::Component*) c->slider.get(), (juce::Component*) c->combo.get(), (juce::Component*) c->label.get() })
                if (comp != nullptr) comp->setAlpha (a);
        }
    };
    if (type == mmfx::MODULE_RINGS)
    {
        const int trig = val ("rng_trig"), notes = val ("rng_notes");
        hitActive = trig != 0 || notes != 0;
        dim ([&] (const juce::String& id)
        {
            if (id == "rng_notes") return true;
            if (id == "rng_scale") return notes != 0;
            return params::crystalKnobActive (id, trig, notes);
        });
    }
    if (type == mmfx::MODULE_WARPS)
    {
        const int mode = val ("wrp_mode"), notes = val ("wrp_notes"), carrier = val ("wrp_carrier");
        hitActive = mode != 0;
        dim ([&] (const juce::String& id) { return params::metamorphActive (id, mode, notes, carrier); });
        {   // Recursive v1.3: in Synth with an FM wave the Algorithm knob picks the FM type: its label says which.
            juce::String algoLabel = "Algorithm";
            const float a = apv.getRawParameterValue (params::unitId (unit, params::slotParamId (moduleId, type, "wrp_algo")))->load();
            if (mode == 1 && mmfx::oscIsFm (carrier))
            {
                static const char* laws[] = { "Expo FM", "Linear FM", "Thru-Zero FM" };
                algoLabel = laws[juce::jlimit (0, 2, (int) mmfx::fmLawFromKnob (a))];
            }
            else if (mode == 1 && mmfx::oscHasAltKnob (carrier))   // Recursive v1.4: the knob's job on this wave
            {
                static const char* pd[] = { "PD Saw", "PD Pulse", "PD Reso" };
                static const char* voicing[] = { "Close", "1st Inversion", "2nd Inversion", "Open" };
                switch (carrier)
                {
                    case mmfx::OSC_SQUARE:    algoLabel = "Sub"; break;
                    case mmfx::OSC_SUPERSAW:  algoLabel = "Mix"; break;
                    case mmfx::OSC_FOLD:      algoLabel = "Symmetry"; break;
                    case mmfx::OSC_FORMANT:   algoLabel = "Width"; break;
                    case mmfx::OSC_HARMONICS: algoLabel = "Odd / Even"; break;
                    case mmfx::OSC_CHORD:     algoLabel = voicing[juce::jlimit (0, 3, (int) (a * 4.0f))]; break;
                    case mmfx::OSC_PHASEDIST: algoLabel = pd[juce::jlimit (0, 2, (int) mmfx::pdTypeFromKnob (a))]; break;
                    default: break;
                }
            }
            for (auto& c : controls)
                if (c->id == "wrp_algo" && c->label != nullptr && c->label->getText() != algoLabel) c->label->setText (algoLabel, juce::dontSendNotification);
        }
        if (carrier * 10 + mode != shownCarrier)
        {
            shownCarrier = carrier * 10 + mode;
            for (auto& c : controls)   // Recursive v1.3: tips that follow the mode and the wave
            {
                juce::String tip = params::morphicTip (c->id, mode, carrier);
                if (tip.isEmpty() && (c->id == "wrp_shape" || c->id == "wrp_timbre" || c->id == "wrp_algo")) tip = params::tooltip (c->id);
                if (tip.isEmpty()) continue;
                if (c->slider != nullptr) c->slider->setTooltip (tip);
                if (c->label != nullptr) c->label->setTooltip (tip);
            }
            const bool wt = carrier == 5;
            // Wave Shape, Pulse Width and WT Position share one place (as in Recursive): the one this wave uses shows.
            const juce::String shown = carrier == 4 ? "wrp_pw" : wt ? "wrp_wtpos" : "wrp_shape";
            for (auto& c : controls)
                if (c->id == "wrp_shape" || c->id == "wrp_pw" || c->id == "wrp_wtpos")
                {
                    c->slider->setVisible (c->id == shown);
                    c->label->setVisible (c->id == shown);
                }
            wtLoad.setVisible (wt);
            wtFromRow.setVisible (wt);
            wtName.setVisible (wt);
            resized();
        }
        if (carrier == 5)
        {
            const auto n = proc.wavetableName (unit, moduleId);
            const auto t = n.isEmpty() ? juce::String ("no wavetable yet (plays a sine)") : "wavetable: " + n;
            const bool showingError = ! wtName.getText().startsWith ("wavetable") && ! wtName.getText().startsWith ("no wavetable")
                                      && wtName.getText().isNotEmpty() && n == lastWtName;
            if (! showingError && wtName.getText() != t) wtName.setText (t, juce::dontSendNotification);
            lastWtName = n;
        }
    }
    if (detector != nullptr)
    {
        const int h = detector->hits.load();
        if (h != lastHits) { lastHits = h; hitGlow = 1.0f; }
        else hitGlow *= 0.7f;
        repaint (0, 0, getWidth(), 30);
    }
    if (type == mmfx::MODULE_FILTER)
    {
        const int model = val ("flt_model");
        if (model != shownModel)
        {
            shownModel = model;
            for (auto& c : controls)
            {
                if (c->id == "flt_mode")
                    for (int m = 0; m < 4; ++m) c->combo->changeItemText (m + 1, mmfx::FilterModule::modeName (model, m));
                if (c->id == "flt_cutoff")
                    c->label->setText (model == mmfx::FilterModule::COMB ? "Pitch" : "Cutoff", juce::dontSendNotification);
            }
        }
    }
    if (type == mmfx::MODULE_GLITCH)
    {
        const int style = val ("sed_style");
        const bool free = val ("sed_sync") == 1;
        for (auto& c : controls)
            if (c->kind == params::Ctl::Knob)
            {
                const bool on = c->id == "sed_bpm" ? free : params::sedimentKnobActive (c->id, style);
                c->slider->setAlpha (on ? 1.0f : 0.3f);
                c->label->setAlpha (on ? 1.0f : 0.3f);
            }
        const float freeBpm = apv.getRawParameterValue (params::unitId (unit, "sed_bpm"))->load();
        tempoInfo.setText (free ? "Free tempo: " + juce::String (freeBpm, 1) + " BPM"
                                : "Following Sourceweaver: " + juce::String (proc.getEngine().getEffectiveTempo(), 1) + " BPM",
                           juce::dontSendNotification);
    }
}

void ModulePage::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    const auto col = accent (type);
    g.setColour (theme::panel.withAlpha (0.92f));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (theme::brass.withAlpha (0.25f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (col);
    g.fillRoundedRectangle (r.withWidth (3.0f).reduced (0.0f, 12.0f), 1.5f);
    theme::moduleGlyph (g, type, { 24.0f, 22.0f }, 10.0f, col, 1.1f);
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (19.0f, juce::Font::bold));
    // "MORPHIC  (SLOT 2)" when the module sits in another module's slot.
    g.drawText (juce::String (Chain::moduleName (type)).toUpperCase() + (type != moduleId ? "  SLOT " + juce::String (moduleId + 1) : juce::String())
                    + (unit == 1 ? (type != moduleId ? "  R2" : "   (RECURSIVE 2)") : ""),
                42, 10, getWidth() - 50, 24, juce::Justification::left);
    if (detector != nullptr)
    {
        // The HIT light: flashes on every hit detected in the audio.
        const auto dot = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ (float) getWidth() - 18.0f, 22.0f });
        g.setColour (theme::panel2.interpolatedWith (col.interpolatedWith (juce::Colours::white, 0.25f), hitGlow));
        g.fillEllipse (dot);
        g.setColour (col.withAlpha (hitActive ? 0.8f : 0.3f));
        g.drawEllipse (dot, 1.0f);
    }
    g.setColour (theme::dim);
    g.setFont (juce::FontOptions (11.5f));
    g.drawFittedText (blurb, 12, 38, getWidth() - 24, 44, juce::Justification::topLeft, 3);
    for (const auto& gb : groupBoxes)   // knob group headings (Magma): small caps with a hairline either side
    {
        const auto b = gb.first.toFloat();
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        const float tw = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), gb.second) + 16.0f;
        const float yy = b.getCentreY();
        g.setColour (col.withAlpha (0.45f));
        g.drawHorizontalLine ((int) yy, b.getX(), b.getCentreX() - tw * 0.5f);
        g.drawHorizontalLine ((int) yy, b.getCentreX() + tw * 0.5f, b.getRight());
        g.setColour (col.interpolatedWith (theme::text, 0.35f));
        g.drawText (gb.second, b, juce::Justification::centred);
    }
}

int ModulePage::layout (int width, bool apply)
{
    const int pad = 10;
    int y = 88;
    const int w = width - 2 * pad;
    for (auto& v : visuals)   // the screens, one above the other
    {
        if (apply) v->setBounds (pad, y, w, 112);
        y += 120;
    }
    {   // choices: two per row when there is room
        int col = 0;
        const int perRow = width >= 330 ? 2 : 1;
        const int cw = (w - (perRow - 1) * 8) / perRow;
        for (auto& c : controls)
        {
            if (c->kind != params::Ctl::Choice) continue;
            const int x = pad + col * (cw + 8);
            if (apply)
            {
                c->label->setBounds (x, y, cw, 16);
                c->combo->setBounds (x, y + 16, cw, 24);
                if (c->id == "wrp_scale" || c->id == "rng_scale") {
                    scaleCombo = c->combo.get();
                    scaleCell = c->combo->getBounds();
                    shownScale = juce::roundToInt (proc.apvts.getRawParameterValue (params::unitId (unit, params::slotParamId (moduleId, type, c->id)))->load());
                    placeScaleNotes();
                }
            }
            if (++col == perRow) { col = 0; y += 46; }
        }
        if (col != 0) y += 46;
    }
    if (type == mmfx::MODULE_GLITCH)
    {
        if (apply) tempoInfo.setBounds (pad, y, w, 20);
        y += 24;
    }
    if (type == mmfx::MODULE_WARPS && wtLoad.isVisible())
    {
        if (apply)
        {
            auto row = juce::Rectangle<int> (pad, y, w, 24);
            wtLoad.setBounds (row.removeFromLeft (w / 2 - 3));
            row.removeFromLeft (6);
            wtFromRow.setBounds (row);
            wtName.setBounds (pad, y + 26, w, 18);
        }
        y += 50;
    }
    {
        int x = pad;
        bool any = false;
        for (auto& c : controls)
        {
            if (c->kind != params::Ctl::Toggle) continue;
            if (apply) c->toggle->setBounds (x, y, 130, 26);
            x += 136;
            any = true;
        }
        if (any) y += 34;
    }
    const int perRow = juce::jmax (2, w / 92);
    const int cw = w / perRow, ch = 96;
    int i = 0;
    if (apply) groupBoxes.clear();
    for (auto& c : controls)
    {
        if (c->kind != params::Ctl::Knob) continue;
        // Recursive v1.5 Magma: the follower and the ADSR each start a new row under a small heading.
        if (type == mmfx::MODULE_FILTER && (c->id == "flt_env" || c->id == "flt_eatk"))
        {
            y += ((i + perRow - 1) / perRow) * ch;
            i = 0;
            if (apply) groupBoxes.push_back ({ juce::Rectangle<int> (pad, y, w, 18), c->id == "flt_env" ? "ENVELOPE FOLLOWER" : "ENVELOPE" });
            y += 20;
        }
        if (c->id == "wrp_pw" || c->id == "wrp_wtpos" || c->id == "wrp_shape")
            if (! c->slider->isVisible()) continue;   // these three share one place
        auto cell = juce::Rectangle<int> (pad + (i % perRow) * cw, y + (i / perRow) * ch, cw, ch).reduced (3, 2);
        if (apply) { c->label->setBounds (cell.removeFromTop (16)); c->slider->setBounds (cell); }
        ++i;
    }
    y += ((i + perRow - 1) / perRow) * ch;
    return y + pad;
}

void ModulePage::placeScaleNotes()
{
    if (scaleCombo == nullptr) return;
    const bool user = shownScale == mmfx::Scales::kUser1 || shownScale == mmfx::Scales::kUser2;
    auto cell = scaleCell;
    scaleNotes.setVisible (user);
    if (user) scaleNotes.setBounds (cell.removeFromRight (62));
    scaleCombo->setBounds (user ? cell.withTrimmedRight (6) : scaleCell);
}

int ModulePage::heightFor (int width) const { return const_cast<ModulePage*> (this)->layout (width, false); }

void ModulePage::resized() { layout (getWidth(), true); }
//==============================================================================
ModCard::ModCard()
{
    closeButton.setTooltip ("Send Recursive Mod back into the void (the modulators stop; their settings are kept).");
    closeButton.setWantsKeyboardFocus (false);
    closeButton.setMouseClickGrabsKeyboardFocus (false);
    closeButton.onClick = [this] { if (onClose) onClose(); };
    addAndMakeVisible (closeButton);
}

void ModCard::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (theme::bg.withAlpha (0.55f));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (theme::brass.withAlpha (0.25f));
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    theme::logoMark (g, { 26.0f, 24.0f }, 26.0f, theme::phosphor, 1.3f);
    g.setColour (theme::text);
    g.setFont (juce::FontOptions (17.0f, juce::Font::bold).withKerningFactor (0.18f));
    g.drawText ("RECURSIVE MOD", 50, 8, getWidth() - 80, 20, juce::Justification::left);
    g.setColour (theme::dim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("8 modulators for every Recursive knob", 50, 26, getWidth() - 60, 14, juce::Justification::left);
}

void ModCard::resized()
{
    closeButton.setBounds (getWidth() - 30, 8, 22, 22);
    auto area = getLocalBounds().reduced (10);
    area.removeFromTop (38);
    if (onExtraArea) onExtraArea (area);
}

} // namespace recursive
