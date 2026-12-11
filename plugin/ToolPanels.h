#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "source/PatternTools.h"

#include <functional>

/** Mutate pop-up: random (or fixed "offset") changes to the selected steps, heard live.
    Every slider move recomputes from the starting point, so the amounts never pile up. The box opens
    with every slider at zero; Mutate applies the changes and zeroes the sliders for a new mutation.
    The whole visit is one undo step. */
class MutatePanel : public juce::Component
{
public:
    struct State
    {
        src::MutateSettings random, offset;
        bool offsetMode = false;
    };

    MutatePanel (SourceweaverProcessor&, const src::Selection&, State&, std::function<void()> onClosed);
    ~MutatePanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    // For the headless test.
    void pressMutate() { if (mutateButton.onClick) mutateButton.onClick(); }
    void pressReroll() { if (rerollButton.onClick) rerollButton.onClick(); }
    juce::Slider& getVolumeSlider() { return volume; }
    juce::Slider& getLengthSlider() { return length; }

private:
    void apply();
    void setMode (bool offset);
    void loadSliders();
    src::MutateSettings& current() { return state.offsetMode ? state.offset : state.random; }
    static void zeroAmounts (src::MutateSettings& m) { m.volume = m.pan = m.pitch = m.chance = m.timing = m.length = 0.0f; }

    SourceweaverProcessor& proc;
    src::Selection selection;
    State& state;
    std::function<void()> onClosed;
    src::CellGrid base {};
    juce::Random random;

    juce::Label title, hint;
    juce::TextButton randomButton { "Random" }, offsetButton { "Offset" };
    juce::Slider volume, pan, pitch, chance, timing, length;
    juce::Label volumeLabel, panLabel, pitchLabel, chanceLabel, timingLabel, lengthLabel;
    juce::ToggleButton semitones { "Whole semitones" };
    juce::TextButton mutateButton { "Mutate" }, rerollButton { "Re-roll" }, resetButton { "Reset" };
};

//==============================================================================
/** Curve pop-up: draws one step per column following a wave shape (wave sequencing). */
class CurvePanel : public juce::Component
{
public:
    CurvePanel (SourceweaverProcessor&, const src::Area& area, src::CurveSettings&, const src::CellValue& cellTemplate,
                std::function<void()> onClosed);
    ~CurvePanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    void chooseShape (src::CurveShape);   // choosing S&H / Noise again re-rolls

private:
    void apply();

    SourceweaverProcessor& proc;
    src::Area area;
    src::CurveSettings& settings;
    src::CellValue cellTemplate;
    std::function<void()> onClosed;
    src::CellGrid base {};
    juce::Random random;

    juce::Label title;
    juce::OwnedArray<juce::TextButton> shapeButtons;
    juce::TextButton flipX { "Flip X" }, flipY { "Flip Y" };
    juce::Slider period, scale, xOffset, yOffset;
    juce::Label periodLabel, scaleLabel, xOffsetLabel, yOffsetLabel;
    juce::Rectangle<int> previewArea;
};

//==============================================================================
/** Generate pop-up: one generator (drum pattern, Euclidean, ...) with its controls, heard live.
    Every change recomputes from the grid as it was when the box opened; Roll picks a new seed.
    The whole visit is one undo step. */
class GeneratorPanel : public juce::Component
{
public:
    /** Where the generator can write. */
    struct Targets
    {
        bool hasSelection = false;
        src::Area selection;
        std::vector<int> selectedRows;   // rows picked in the row list
        std::vector<int> soundRows;      // rows that have a sound
        int length = src::kDefaultSteps; // pattern length (columns used for rows / all sounds)
    };

    GeneratorPanel (SourceweaverProcessor&, src::GenKind, src::GenSettings&, const Targets&, const src::CellValue& tmpl,
                    std::function<void()> onClosed);
    ~GeneratorPanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    static juce::String titleFor (src::GenKind);

    // For the headless test.
    void roll();
    juce::String getNote() const { return note.getText(); }
    int  getNumSliders() const   { return sliders.size(); }
    juce::Slider& getSlider (int i) { return *sliders[i]; }

private:
    struct SliderSpec
    {
        juce::String label, tip;
        double min, max, step;
        juce::String suffix;
        std::function<double()> get;
        std::function<void (double)> set;
        std::function<bool()> enabled;
    };
    struct ChoiceSpec
    {
        juce::String label, tip;
        juce::StringArray items;
        std::function<int()> get;
        std::function<void (int)> set;
    };

    void build();
    void apply();
    void updateEnabled();
    src::GenTarget currentTarget() const;

    SourceweaverProcessor& proc;
    src::GenKind kind;
    src::GenSettings& settings;
    Targets targets;
    src::CellValue cellTemplate;
    std::function<void()> onClosed;
    src::CellGrid base {};
    juce::Random random;

    juce::Label title, hint, note, whereLabel;
    juce::ComboBox whereBox;
    std::vector<SliderSpec> sliderSpecs;
    std::vector<ChoiceSpec> choiceSpecs;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<juce::Label> sliderLabels, choiceLabels;
    juce::OwnedArray<juce::ComboBox> choices;
    juce::ToggleButton fillToggle { "Fill at the end" };
    juce::TextButton rollButton { "Roll" };
};
