#pragma once
// Sourceweaver look: occult minimalism. Matte charcoal surfaces, bone-white text,
// brass for what you touch, phosphor green for MIDI / what is sounding, thin monoline glyphs.
#include <juce_gui_basics/juce_gui_basics.h>
#include "source/Engine.h"
#include "source/Timing.h"

namespace look
{
// Surfaces (matte charcoal, slightly warm; never pure black).
const juce::Colour background   { 0xff1b1a18 };
const juce::Colour panel        { 0xff23221f };
const juce::Colour raised       { 0xff2d2b27 };
const juce::Colour cellOff      { 0xff2a2925 };
const juce::Colour cellOffAlt   { 0xff24231f };   // alternate 8x8 areas when the guide is on
const juce::Colour lineBeat     { 0xff3a3832 };
const juce::Colour lineBar      { 0xff57524a };
// Ink.
const juce::Colour text         { 0xffece5d3 };   // bone white
const juce::Colour textDim      { 0xffaaa290 };
const juce::Colour brass        { 0xffd6ab52 };
const juce::Colour phosphor     { 0xff7dffa0 };
const juce::Colour ink          { 0xffd9603f };   // stamp red (warnings, recording)
const juce::Colour accent       = brass;
const juce::Colour midi         = phosphor;
const juce::Colour playhead     { 0x267dffa0 };

inline juce::FontOptions font (float h, bool bold = false)
{
    return juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain);
}
/** Small spaced capitals for captions ("TRANSPORT", "MIDI NOTE OUT"). */
inline juce::FontOptions captionFont (float h = 10.0f)
{
    return juce::FontOptions (h, juce::Font::bold).withKerningFactor (0.14f);
}
inline juce::Font monoFont (float h)
{
    return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::plain));
}

/** Step colour. Brightness = volume. Sample rows: pitch runs teal (down) - bone (none) - copper (up).
    MIDI rows: phosphor green, shifting to cyan (down) or yellow (up). */
inline juce::Colour cellColour (const src::CellValue& c, bool midiRow = false)
{
    const float p = juce::jlimit (-1.0f, 1.0f, c.pitch / 24.0f);
    juce::Colour base;
    if (midiRow)
        base = p >= 0 ? phosphor.interpolatedWith (juce::Colour (0xffe8ff6a), p)
                      : phosphor.interpolatedWith (juce::Colour (0xff5ce8ff), -p);
    else
        base = p >= 0 ? juce::Colour (0xffe9dcbf).interpolatedWith (juce::Colour (0xffe8813f), p)
                      : juce::Colour (0xffe9dcbf).interpolatedWith (juce::Colour (0xff3fb8a6), -p);
    const float bright = 0.28f + 0.72f * juce::jlimit (0.0f, 1.0f, c.volume);
    return cellOff.interpolatedWith (base, bright);
}

inline juce::String describeCell (const src::CellValue& c)
{
    const juce::String pan = std::abs (c.pan) < 0.005f ? "C"
                           : (c.pan < 0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (c.pan) * 100.0f));
    juce::String s = "VOLUME " + juce::String (juce::roundToInt (c.volume * 100.0f)) + "%    PAN " + pan
                   + "    PITCH " + (c.pitch >= 0 ? "+" : "") + juce::String (c.pitch, 2) + " st";
    s << "    CHANCE " << juce::roundToInt (c.probability * 100.0f) << "%";
    s << "    TIMING " << (c.timing >= 0 ? juce::String (src::getNoteLength (c.timing).name) : juce::String ("grid"));
    return s;
}

/** A stroke with a soft glow around it (the phosphor look shared with Recursive). */
inline void glowStroke (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width)
{
    const auto curved = [] (float w) { return juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); };
    g.setColour (c.withAlpha (0.10f));
    g.strokePath (p, curved (width * 4.0f));
    g.setColour (c.withAlpha (0.25f));
    g.strokePath (p, curved (width * 2.2f));
    g.setColour (c);
    g.strokePath (p, curved (width));
}

/** The Sourceweaver glyph, the same mark Recursive uses (drawn from the Sourceweaver mood board):
    a stem falling into a downward triangle, with a hooked second stroke on the left, monoline with a glow. */
inline void drawSigil (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, float stroke = 1.2f)
{
    const float s = juce::jmin (r.getWidth(), r.getHeight()) - stroke * 4.0f;
    const auto ctr = r.getCentre();
    const float h = s * 0.5f;
    juce::Path p;
    // Triangle, apex down.
    p.startNewSubPath (ctr.x - h * 0.78f, ctr.y + h * 0.08f);
    p.lineTo (ctr.x + h * 0.78f, ctr.y + h * 0.08f);
    p.lineTo (ctr.x, ctr.y + h);
    p.closeSubPath();
    // Main stem, from the top into the apex.
    p.startNewSubPath (ctr.x, ctr.y - h);
    p.lineTo (ctr.x, ctr.y + h * 0.82f);
    // Hook: down on the left, then back up into the stem.
    p.startNewSubPath (ctr.x - h * 0.38f, ctr.y - h * 0.78f);
    p.lineTo (ctr.x - h * 0.38f, ctr.y - h * 0.12f);
    p.lineTo (ctr.x, ctr.y - h * 0.4f);
    glowStroke (g, p, c, stroke);
}

/** A caption in spaced capitals followed by a thin rule up to the right edge. */
inline void drawCaption (juce::Graphics& g, const juce::String& caption, juce::Rectangle<int> r,
                         juce::Colour c = textDim, juce::Colour rule = lineBar)
{
    g.setFont (captionFont());
    g.setColour (c);
    const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), caption) + 6;
    g.drawText (caption, r, juce::Justification::centredLeft, false);
    if (r.getWidth() > w + 4)
    {
        g.setColour (rule);
        g.fillRect (r.getX() + w, r.getCentreY(), r.getWidth() - w, 1);
        g.fillRect (r.getRight() - 1, r.getCentreY() - 2, 1, 5);   // a small terminal tick, like a stamp mark
    }
}

/** Faint CRT scanlines over an area. */
inline void drawScanlines (juce::Graphics& g, juce::Rectangle<int> r, float alpha = 0.035f, int every = 3)
{
    g.setColour (juce::Colours::black.withAlpha (alpha));
    for (int y = r.getY(); y < r.getBottom(); y += every)
        g.fillRect (r.getX(), y, r.getWidth(), 1);
}

//==============================================================================
class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColourScheme ({ panel, background, raised, lineBar, text, brass,
                           background, brass, text });
        setColour (juce::ResizableWindow::backgroundColourId, background);
        setColour (juce::TextButton::buttonColourId, raised);
        setColour (juce::TextButton::buttonOnColourId, brass);
        setColour (juce::TextButton::textColourOffId, text);
        setColour (juce::TextButton::textColourOnId, background);
        setColour (juce::ComboBox::backgroundColourId, background);
        setColour (juce::ComboBox::outlineColourId, lineBar);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, brass);
        setColour (juce::Slider::thumbColourId, text);
        setColour (juce::Slider::trackColourId, brass);
        setColour (juce::Slider::backgroundColourId, lineBeat);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxBackgroundColourId, background);
        setColour (juce::Slider::textBoxOutlineColourId, lineBar);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextEditor::backgroundColourId, background);
        setColour (juce::TextEditor::outlineColourId, lineBar);
        setColour (juce::TextEditor::focusedOutlineColourId, brass);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::TextEditor::highlightColourId, brass.withAlpha (0.35f));
        setColour (juce::PopupMenu::backgroundColourId, panel);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, brass);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, brass.withAlpha (0.22f));
        setColour (juce::PopupMenu::highlightedTextColourId, text);
        setColour (juce::ToggleButton::textColourId, text);
        setColour (juce::ToggleButton::tickColourId, brass);
        setColour (juce::ToggleButton::tickDisabledColourId, lineBar);
        setColour (juce::TooltipWindow::backgroundColourId, raised);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, brass.withAlpha (0.6f));
        setColour (juce::AlertWindow::backgroundColourId, panel);
        setColour (juce::AlertWindow::textColourId, text);
        setColour (juce::AlertWindow::outlineColourId, brass);
        setColour (juce::ScrollBar::thumbColourId, lineBar);
        setColour (juce::ListBox::backgroundColourId, background);
        setColour (juce::CaretComponent::caretColourId, brass);
    }

    juce::Font getTextButtonFont (juce::TextButton&, int h) override { return juce::Font (font (juce::jmin (14.0f, h * 0.55f))); }
    juce::Font getComboBoxFont (juce::ComboBox&) override             { return juce::Font (font (14.0f)); }
    juce::Font getPopupMenuFont() override                            { return juce::Font (font (14.5f)); }
    juce::Font getLabelFont (juce::Label& l) override                 { return l.getFont(); }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const bool on = b.getToggleState();
        const bool enabled = b.isEnabled();
        g.setColour (on ? brass : (down ? raised.brighter (0.12f) : over ? raised.brighter (0.06f) : raised));
        g.fillRect (r);
        g.setColour (on ? brass.brighter (0.2f) : over && enabled ? brass.withAlpha (0.85f) : lineBar);
        g.drawRect (r, 1.0f);
        if (! on)
        {
            // Small corner ticks: a printed, technical feel.
            g.setColour (lineBar.brighter (0.3f));
            g.fillRect (r.getX(), r.getY(), 3.0f, 1.0f);
            g.fillRect (r.getRight() - 3.0f, r.getBottom() - 1.0f, 3.0f, 1.0f);
        }
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool) override
    {
        g.setFont (getTextButtonFont (b, b.getHeight()));
        const bool on = b.getToggleState();
        g.setColour ((on ? background : text).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
        g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 2), juce::Justification::centred, 1, 0.8f);
    }

    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool) override
    {
        const float s = 14.0f;
        auto box = juce::Rectangle<float> (2.0f, ((float) b.getHeight() - s) * 0.5f, s, s);
        g.setColour (background);
        g.fillRect (box);
        g.setColour (over ? brass : lineBar.brighter (0.2f));
        g.drawRect (box, 1.0f);
        if (b.getToggleState())
        {
            g.setColour (brass);
            g.fillRect (box.reduced (3.0f));
        }
        g.setColour (text.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.4f));
        g.setFont (font (14.0f));
        g.drawText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft ((int) s + 8), juce::Justification::centredLeft, true);
    }

    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style != juce::Slider::LinearHorizontal)
        {
            juce::LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s);
            return;
        }
        const float cy = (float) y + (float) h * 0.5f;
        const float x0 = (float) x + 4.0f, x1 = (float) (x + w) - 4.0f;
        const float alpha = s.isEnabled() ? 1.0f : 0.4f;
        // Track: a thin rule with tick marks, filled in brass up to the value.
        g.setColour (lineBeat.withMultipliedAlpha (alpha));
        g.fillRect (x0, cy - 1.0f, x1 - x0, 2.0f);
        g.setColour (lineBar.withMultipliedAlpha (alpha));
        for (int i = 0; i <= 8; ++i)
        {
            const float tx = x0 + (x1 - x0) * (float) i / 8.0f;
            g.fillRect (tx, cy + 4.0f, 1.0f, i % 4 == 0 ? 4.0f : 2.0f);
        }
        g.setColour (brass.withMultipliedAlpha (alpha));
        g.fillRect (x0, cy - 1.0f, juce::jmax (0.0f, pos - x0), 2.0f);
        // Thumb: a small diamond.
        juce::Path d;
        const float r = 6.0f;
        d.addQuadrilateral (pos, cy - r, pos + r, cy, pos, cy + r, pos - r, cy);
        g.setColour (text.withMultipliedAlpha (alpha));
        g.fillPath (d);
        g.setColour (background);
        g.fillEllipse (juce::Rectangle<float> (2.4f, 2.4f).withCentre ({ pos, cy }));
    }

    juce::Slider::SliderLayout getSliderLayout (juce::Slider& s) override
    {
        auto l = juce::LookAndFeel_V4::getSliderLayout (s);
        return l;
    }

    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
        g.setColour (background);
        g.fillRect (r);
        g.setColour (box.hasKeyboardFocus (true) || box.isMouseOver (true) ? brass.withAlpha (0.85f) : lineBar);
        g.drawRect (r, 1.0f);
        // Chevron as a thin monoline glyph.
        const float cx = (float) w - 12.0f, cy = (float) h * 0.5f;
        juce::Path p;
        p.startNewSubPath (cx - 4.0f, cy - 2.0f);
        p.lineTo (cx, cy + 2.0f);
        p.lineTo (cx + 4.0f, cy - 2.0f);
        g.setColour (brass.withMultipliedAlpha (box.isEnabled() ? 1.0f : 0.4f));
        g.strokePath (p, juce::PathStrokeType (1.3f));
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        label.setBounds (6, 1, box.getWidth() - 26, box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (panel);
        g.setColour (brass.withAlpha (0.7f));
        g.drawRect (0, 0, w, h, 1);
    }

    void drawLabel (juce::Graphics& g, juce::Label& l) override
    {
        g.fillAll (l.findColour (juce::Label::backgroundColourId));
        if (! l.isBeingEdited())
        {
            g.setColour (l.findColour (juce::Label::textColourId).withMultipliedAlpha (l.isEnabled() ? 1.0f : 0.5f));
            g.setFont (getLabelFont (l));
            g.drawFittedText (l.getText(), l.getBorderSize().subtractedFrom (l.getLocalBounds()), l.getJustificationType(),
                              juce::jmax (1, (int) ((float) l.getHeight() / l.getFont().getHeight())), l.getMinimumHorizontalScale());
        }
        g.setColour (l.findColour (juce::Label::outlineColourId));
        g.drawRect (l.getLocalBounds());
    }

    void drawCallOutBoxBackground (juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path, juce::Image&) override
    {
        juce::ignoreUnused (box);
        g.setColour (panel);
        g.fillPath (path);
        g.setColour (brass.withAlpha (0.8f));
        g.strokePath (path, juce::PathStrokeType (1.0f));
    }

    void drawTooltip (juce::Graphics& g, const juce::String& t, int w, int h) override
    {
        g.fillAll (raised);
        g.setColour (brass.withAlpha (0.6f));
        g.drawRect (0, 0, w, h, 1);
        juce::AttributedString s;
        s.setJustification (juce::Justification::centredLeft);
        s.append (t, juce::Font (font (13.5f)), text);
        juce::TextLayout tl;
        tl.createLayoutWithBalancedLineLengths (s, 520.0f);
        tl.draw (g, juce::Rectangle<float> ((float) w, (float) h).reduced (8.0f, 5.0f));
    }

    juce::Rectangle<int> getTooltipBounds (const juce::String& t, juce::Point<int> pos, juce::Rectangle<int> parent) override
    {
        juce::AttributedString s;
        s.append (t, juce::Font (font (13.5f)));
        juce::TextLayout tl;
        tl.createLayoutWithBalancedLineLengths (s, 520.0f);
        const int w = (int) (tl.getWidth() + 18.0f), h = (int) (tl.getHeight() + 12.0f);
        return juce::Rectangle<int> (pos.x > parent.getCentreX() ? pos.x - (w + 12) : pos.x + 24,
                                     pos.y > parent.getCentreY() ? pos.y - (h + 6) : pos.y + 6, w, h)
                   .constrainedWithin (parent);
    }
};
} // namespace look
