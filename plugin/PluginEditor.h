#pragma once
#include <juce_gui_extra/juce_gui_extra.h>
#include "PluginProcessor.h"
#include "GridView.h"
#include "RowList.h"
#include "Look.h"

/** Slider that moves in fine steps when you hold Ctrl as you start dragging. */
class FineSlider : public juce::Slider
{
public:
    double fineStepPerPixel = 0.05;

    void mouseDown (const juce::MouseEvent& e) override
    {
        fineDrag = e.mods.isCtrlDown() && isEnabled();
        if (! fineDrag) { juce::Slider::mouseDown (e); return; }
        fineStart = getValue();
        fineAnchorX = e.position.x;
        if (onDragStart) onDragStart();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! fineDrag) { juce::Slider::mouseDrag (e); return; }
        setValue (fineStart + (e.position.x - fineAnchorX) * fineStepPerPixel);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! fineDrag) { juce::Slider::mouseUp (e); return; }
        fineDrag = false;
        if (onDragEnd) onDragEnd();
    }

private:
    bool fineDrag = false;
    double fineStart = 0.0;
    float fineAnchorX = 0.0f;
};

//==============================================================================
class SourcererEditor : public juce::AudioProcessorEditor,
                        public juce::FileDragAndDropTarget,
                        private juce::ChangeListener,
                        private juce::Timer
{
public:
    explicit SourcererEditor (SourcererProcessor&);
    ~SourcererEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    void togglePlay();
    void updatePlayButton();
    void chooseFiles();
    void chooseFolder();
    void chooseFileForRow (int row);
    void reportErrors (const juce::StringArray& errors);
    void confirm (const juce::String& title, const juce::String& message, const juce::String& okText,
                  std::function<void()> action);
    void setHoverText (int row, int col);
    void selectTool (GridView::Tool);
    juce::Array<juce::File> expandDroppedFiles (const juce::StringArray& paths) const;

    SourcererProcessor& proc;
    look::LookAndFeel lnf;

    juce::TextButton playButton { "Play" };
    juce::TextButton guideButton { "Guide" };
    juce::Label quantizeLabel, tempoLabel, volumeLabel;
    juce::ComboBox quantize;
    FineSlider tempo;
    juce::Slider volume;

    juce::TextButton drawButton { "Draw" }, eraseButton { "Eraser" };
    juce::Label eraserLabel, variationLabel;
    juce::Slider eraserSize, variation;
    juce::TextButton addFilesButton { "Add Files" }, addFolderButton { "Add Folder" },
                     clearSourceButton { "Clear Source" }, clearGridButton { "Clear Grid" };

    RowList rowList;
    GridView grid;
    juce::String statusText;
    int lastVoiceCount = -1;

    juce::File lastFolder;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 600 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourcererEditor)
};
