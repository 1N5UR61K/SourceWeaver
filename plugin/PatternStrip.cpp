#include "PatternStrip.h"
#include "Look.h"

namespace
{
constexpr float kLabelWidth = 76.0f;
}

PatternStrip::PatternStrip (SourceweaverProcessor& p) : proc (p)
{
    setTooltip ("The 16 patterns. Click one to show and edit it. While playing, it starts when the current\n"
                "pattern reaches its end (the button blinks until then).\n"
                "A dot = the pattern has steps. Right-click for copy, paste, clear, save and load.");
    startTimerHz (8);
}

juce::Rectangle<float> PatternStrip::boxFor (int i) const
{
    const float w = ((float) getWidth() - kLabelWidth) / (float) src::kNumPatterns;
    return { kLabelWidth + (float) i * w + 1.0f, 2.0f, w - 2.0f, (float) getHeight() - 4.0f };
}

int PatternStrip::indexAt (juce::Point<float> p) const
{
    for (int i = 0; i < src::kNumPatterns; ++i)
        if (boxFor (i).contains (p)) return i;
    return -1;
}

void PatternStrip::paint (juce::Graphics& g)
{
    auto& e = proc.getEngine();
    const int selected = e.getSelectedPattern();
    const int playing = e.getPlayingPattern();
    const bool running = e.isRunning();
    const bool blinkOn = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;

    g.setColour (look::textDim);
    g.setFont (look::captionFont (10.0f));
    g.drawText ("PATTERNS", juce::Rectangle<float> (0.0f, 0.0f, kLabelWidth - 6.0f, (float) getHeight()),
                juce::Justification::centredLeft);

    for (int i = 0; i < src::kNumPatterns; ++i)
    {
        const auto r = boxFor (i);
        const bool isSel = i == selected;
        const bool isPlaying = running && i == playing;
        const bool waiting = running && isSel && i != playing;   // chosen, starts at the end of the current one

        const bool lit = isSel && (! waiting || blinkOn);
        g.setColour (lit ? look::brass : look::raised);
        g.fillRect (r);
        g.setColour (lit ? look::brass.brighter (0.2f) : look::lineBar);
        g.drawRect (r, 1.0f);

        if (isPlaying)
        {
            // The one sounding now: a phosphor underline.
            g.setColour (look::phosphor);
            g.fillRect (r.getX() + 2.0f, r.getBottom() - 3.0f, r.getWidth() - 4.0f, 2.0f);
        }

        g.setColour (lit ? look::background : look::text);
        g.setFont (look::font (13.0f, isSel));
        g.drawText (juce::String (i + 1).paddedLeft ('0', 2), r, juce::Justification::centred);

        if (! proc.isPatternEmpty (i))
        {
            // Has steps: a small diamond in the corner.
            juce::Path d;
            const float cx = r.getRight() - 5.0f, cy = r.getY() + 5.0f;
            d.addQuadrilateral (cx, cy - 2.5f, cx + 2.5f, cy, cx, cy + 2.5f, cx - 2.5f, cy);
            g.setColour (lit ? look::background : look::brass);
            g.fillPath (d);
        }
    }
}

void PatternStrip::mouseDown (const juce::MouseEvent& e)
{
    const int i = indexAt (e.position);
    if (i < 0) return;

    if (! e.mods.isPopupMenu())
    {
        proc.selectPattern (i);
        if (onChanged) onChanged();
        repaint();
        return;
    }

    juce::PopupMenu m;
    m.addSectionHeader ("Pattern " + juce::String (i + 1));
    m.addItem (1, "Copy");
    m.addItem (2, "Paste here", hasClip);
    m.addItem (3, "Clear", ! proc.isPatternEmpty (i));
    m.addSeparator();
    m.addItem (4, "Save pattern to a file...");
    m.addItem (5, "Load a pattern file here...");
    juce::Component::SafePointer<PatternStrip> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe, i] (int r)
    {
        if (safe == nullptr) return;
        switch (r)
        {
            case 1: safe->copyPattern (i); break;
            case 2: safe->pastePattern (i); break;
            case 3: safe->clearPattern (i); break;
            case 4: if (safe->onSaveRequest) safe->onSaveRequest (i); break;
            case 5: if (safe->onLoadRequest) safe->onLoadRequest (i); break;
            default: break;
        }
    });
}

void PatternStrip::copyPattern (int i)
{
    clip = proc.patternToTree (i);
    hasClip = true;
}

void PatternStrip::pastePattern (int i)
{
    if (! hasClip) return;
    proc.selectPattern (i);
    auto& h = proc.getHistory();
    h.begin();
    proc.loadPatternTree (i, clip);
    h.commit();
    if (onChanged) onChanged();
}

void PatternStrip::clearPattern (int i)
{
    proc.selectPattern (i);
    auto& h = proc.getHistory();
    h.begin();
    proc.getEngine().getPattern (i).clear();
    h.commit();
    if (onChanged) onChanged();
}
