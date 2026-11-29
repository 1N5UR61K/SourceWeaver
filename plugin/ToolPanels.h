#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"
#include "source/PatternTools.h"

#include <functional>

/** Mutate pop-up: random (or fixed "offset") changes to the selected steps, heard live.
    Every slider move recomputes from the steps as they were when the box opened, so the
    amounts never pile up. The whole visit is one undo step. */
class MutatePanel : public juce::Component
{
public:
    struct State
    {
        src::MutateSettings random, offset;
        bool offsetMode = false;
    };

    MutatePanel (SourcererProcessor&, const src::Selection&, State&, std::function<void()> onClosed);
    ~MutatePanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    // For the headless test.
    void pressMutate() { if (mutateButton.onClick) mutateButton.onClick(); }
    juce::Slider& getVolumeSlider() { return volume; }

private:
    void apply();
    void setMode (bool offset);
    void loadSliders();
    src::MutateSettings& current() { return state.offsetMode ? state.offset : state.random; }

    SourcererProcessor& proc;
    src::Selection selection;
    State& state;
    std::function<void()> onClosed;
    src::CellGrid base {};
    juce::Random random;

    juce::Label title, hint;
    juce::TextButton randomButton { "Random" }, offsetButton { "Offset" };
    juce::Slider volume, pan, pitch, chance, timing;
    juce::Label volumeLabel, panLabel, pitchLabel, chanceLabel, timingLabel;
    juce::ToggleButton semitones { "Whole semitones" };
    juce::TextButton mutateButton { "Mutate" }, keepButton { "Keep" }, resetButton { "Reset" };
};

//==============================================================================
/** Curve pop-up: draws one step per column following a wave shape (wave sequencing). */
class CurvePanel : public juce::Component
{
public:
    CurvePanel (SourcererProcessor&, const src::Area& area, src::CurveSettings&, const src::CellValue& cellTemplate,
                std::function<void()> onClosed);
    ~CurvePanel() override;

    void resized() override;
    void paint (juce::Graphics&) override;

    void chooseShape (src::CurveShape);   // choosing S&H / Noise again re-rolls

private:
    void apply();

    SourcererProcessor& proc;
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
