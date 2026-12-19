#pragma once
// Recursive inside Sourceweaver: the module rack that lives in the void next to the grid, and the page
// with the selected module's controls (shown where the Sound panel normally is). Ported from the
// Recursive plugin's editor (SlotCard / ModulePage), laid out vertically.
#include <juce_gui_basics/juce_gui_basics.h>
#include "../PluginProcessor.h"
#include "Visualizers.h"
#include "Theme.h"
#include "ModSlider.h"

namespace recursive
{

/** Recursive's look: brass-rimmed knobs with glowing value arcs, LED power buttons. */
class Look : public juce::LookAndFeel_V4
{
public:
    Look();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool hi, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int, int, int, int, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
};

class Rack;

/** One slot in the rack: power, name, glyph, output meter, dry/wet, move up / down. Click = show its page;
    click the name = pick the module this slot holds (any module in any slot, as in Recursive v1.1). */
class Card : public juce::Component
{
public:
    Card (Rack&, SourceweaverProcessor&, int slot);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    int  type() const;                 // the module this slot holds now
    void typeChanged();                // colours follow the module
    juce::Rectangle<int> nameArea() const;
    void showTypeMenu();

    int moduleId;                      // the slot (0..4)
    int shownType = -1;
    bool nameHover = false;
    void mouseExit (const juce::MouseEvent&) override { if (nameHover) { nameHover = false; setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); } }
    int position = 0;
    bool selected = false;
    float level = 0.0f;

private:
    Rack& rack;
    juce::ToggleButton power;
    ModSlider mix;   // right-click = modulate
    juce::TextButton up { juce::String::fromUTF8 ("\xe2\x96\xb2") }, down { juce::String::fromUTF8 ("\xe2\x96\xbc") };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aPower;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aMix;
};

/** The rack in the void: the five modules top to bottom in processing order, with input / output gain. */
class Rack : public juce::Component, private juce::Timer
{
public:
    /** unit 0 = Recursive, 1 = Recursive 2 (its knobs are the "r2_*" ones). */
    explicit Rack (SourceweaverProcessor&, int unit = 0);
    ~Rack() override;
    int getUnit() const { return unit; }
    SourceweaverProcessor& getProcessor() const { return proc; }
    /** Puts another module type in a slot (its page is rebuilt if it is showing). */
    void setSlotType (int slot, int type);
    /** The height it wants (compact: with Recursive Mod under it). */
    int preferredHeight() const;
    void paint (juce::Graphics&) override;
    void resized() override;

    void select (int moduleId);            // -1 = none
    void clearSelection();                 // (no onSelect: the other Recursive's module was picked)
    int  getSelected() const { return selected; }
    void moveModule (int moduleId, int newPosition);

    std::function<void (int)> onSelect;    // a module was clicked
    /** Recursive Mod in the void: the cards get compact, to leave room for it under the rack. */
    void setModulationShown (bool on)      { modOpen = on; resized(); }
    std::function<void()> onClose;         // the small x: Recursive leaves the void

private:
    void timerCallback() override;
    void layoutCards();

    SourceweaverProcessor& proc;
    const int unit;
    Look look;
    std::vector<std::unique_ptr<Card>> cards;   // by module id
    int selected = -1;
    ModSlider inGain, outGain;
    juce::Label inLabel, outLabel;
    juce::TextButton closeButton { "x" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aIn, aOut;
    std::array<int, mmfx::Chain::kSlots> shownOrder {};
    juce::Rectangle<int> cardsArea;
    bool modOpen = false;
};

/** The selected module's controls: its screens on top, then choices, then knobs (three per row). */
class ModulePage : public juce::Component, private juce::Timer
{
public:
    /** slot = the rack slot (its knobs are those of the module type it holds). */
    ModulePage (SourceweaverProcessor&, int slot, int unit = 0);
    int getUnit() const { return unit; }
    ~ModulePage() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    /** The height it needs at a given width (it sits in a scrolling view). */
    int heightFor (int width) const;
    int getModuleId() const { return moduleId; }   // the slot
    int getType() const { return type; }

private:
    void timerCallback() override;
    struct Control
    {
        params::Ctl kind;
        juce::String id;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::ToggleButton> toggle;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> aS;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> aC;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> aB;
        std::unique_ptr<juce::ParameterAttachment> aP;   // a menu linked by item id (Morphic's wave list)
    };
    int layout (int width, bool apply);

    SourceweaverProcessor& proc;
    int moduleId;
    int unit;
    Look look;
    std::vector<std::unique_ptr<Control>> controls;   // (Control::id = the plain ID, without "r2_" or "s<k>_")
    std::vector<std::unique_ptr<vis::Visual>> visuals;
    int type = 0;                      // the module the slot holds (moduleId = the slot)
    juce::String blurb;
    juce::Label tempoInfo;
    mmfx::OnsetTrigger* detector = nullptr;
    int lastHits = 0, shownModel = -1, shownCarrier = -1;
    // Morphic: the wavetable (shown when the wave is Wavetable).
    juce::TextButton wtLoad { "Load wavetable..." }, wtFromRow { "From a row..." };
    juce::Label wtName;
    juce::String lastWtName;
    std::unique_ptr<juce::FileChooser> chooser;
    float hitGlow = 0.0f;
    bool hitActive = false;
    // User 1 / User 2 picked in the Scale menu: a "Notes" button beside it opens a keyboard of the scale's notes.
    juce::TextButton scaleNotes { "Notes" };
    juce::ComboBox* scaleCombo = nullptr;
    juce::Rectangle<int> scaleCell;
    int shownScale = -1;
    void placeScaleNotes();
    std::vector<std::pair<juce::Rectangle<int>, juce::String>> groupBoxes;   // knob group headings (Magma)
};
/** Recursive Mod in the void (under the rack): its 8 modulators move the knobs of both Recursives. It holds
    MOD PAGE and the mod matrix (handed to onExtraArea); the modulators show beside the module page. */
class ModCard : public juce::Component
{
public:
    ModCard();
    void paint (juce::Graphics&) override;
    void resized() override;
    std::function<void (juce::Rectangle<int>)> onExtraArea;
    std::function<void()> onClose;   // the small x: Recursive Mod leaves the void
private:
    juce::TextButton closeButton { "x" };
};
} // namespace recursive
