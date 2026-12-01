#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "source/Engine.h"
#include "source/Timing.h"

namespace look
{
const juce::Colour background   { 0xff121419 };
const juce::Colour panel        { 0xff1b1e25 };
const juce::Colour cellOff      { 0xff22262e };
const juce::Colour cellOffAlt   { 0xff1d2027 };   // alternate 16x16 areas when the guide is on
const juce::Colour lineBeat     { 0xff2c313b };
const juce::Colour lineBar      { 0xff434a57 };
const juce::Colour text         { 0xffd6dae2 };
const juce::Colour textDim      { 0xff7d8594 };
const juce::Colour accent       { 0xff3fd0c9 };
const juce::Colour playhead     { 0x30ffffff };
const juce::Colour midi         { 0xff5dff8a };

/** Brightness = volume, colour tint = pitch (blue/purple below, teal at 0, orange above). */
inline juce::Colour cellColour (const src::CellValue& c)
{
    const float p = juce::jlimit (-1.0f, 1.0f, c.pitch / 24.0f);
    float hue = 0.49f - p * 0.36f;
    if (hue < 0.0f) hue += 1.0f;
    const float bright = 0.22f + 0.78f * juce::jlimit (0.0f, 1.0f, c.volume);
    return juce::Colour::fromHSV (hue, 0.72f, bright, 1.0f);
}

inline juce::String describeCell (const src::CellValue& c)
{
    const juce::String pan = std::abs (c.pan) < 0.005f ? "C"
                           : (c.pan < 0 ? "L" : "R") + juce::String (juce::roundToInt (std::abs (c.pan) * 100.0f));
    juce::String s = "vol " + juce::String (juce::roundToInt (c.volume * 100.0f)) + "%   pan " + pan
                   + "   pitch " + (c.pitch >= 0 ? "+" : "") + juce::String (c.pitch, 2) + " st";
    if (c.probability < 0.995f) s << "   chance " << juce::roundToInt (c.probability * 100.0f) << "%";
    if (c.timing >= 0)          s << "   timing " << src::getNoteLength (c.timing).name;
    return s;
}

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel()
    {
        setColourScheme ({ panel, background, panel, textDim, text, accent.darker (0.4f),
                           juce::Colours::white, accent, text });
        setColour (juce::TextButton::buttonOnColourId, accent.darker (0.3f));
        setColour (juce::Slider::thumbColourId, accent);
        setColour (juce::Slider::trackColourId, accent.darker (0.6f));
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff2a2f39));
        setColour (juce::TooltipWindow::textColourId, text);
    }
};
} // namespace look
