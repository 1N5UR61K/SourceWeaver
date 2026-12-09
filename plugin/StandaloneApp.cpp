// Sourceweaver's own standalone app (JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP): the same window as
// JUCE's, plus maximise and full-screen buttons in the title bar, and the audio input always open
// (Sourceweaver never sends its input to the output, so there is no feedback loop to guard against).
#include <juce_core/system/juce_TargetPlatform.h>

#if JucePlugin_Build_Standalone

// The same headers, in the same order, as JUCE's own standalone client.
#include <juce_audio_plugin_client/detail/juce_CheckSettingMacros.h>
#include <juce_audio_plugin_client/detail/juce_IncludeSystemHeaders.h>
#include <juce_audio_plugin_client/detail/juce_IncludeModuleHeaders.h>
#include <juce_audio_plugin_client/detail/juce_PluginUtilities.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_extra/juce_gui_extra.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>

namespace
{
// Two of Sourceweaver's colours (Look.h is not included here: on macOS the system headers this file
// needs redefine Point / Rectangle, which Look.h uses).
const juce::Colour kBrass { 0xffd6ab52 }, kText { 0xffece5d3 };

/** The full-screen button: four corner brackets (they point inwards while full screen). */
class FullScreenButton : public juce::Button
{
public:
    FullScreenButton() : juce::Button ("Full screen")
    {
        setTooltip ("Full screen (click again to leave)");
        setWantsKeyboardFocus (false);
    }
    bool isFull = false;

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat();
        if (over || down)
        {
            g.setColour (kBrass.withAlpha (down ? 0.35f : 0.18f));
            g.fillRect (r);
        }
        const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.42f, k = s * 0.38f;
        const auto c = r.getCentre();
        juce::Path p;
        for (int qx = -1; qx <= 1; qx += 2)
            for (int qy = -1; qy <= 1; qy += 2)
            {
                const float cx = c.x + (float) qx * s * 0.5f, cy = c.y + (float) qy * s * 0.5f;
                const float dir = isFull ? -1.0f : 1.0f;   // full screen: the corners turn inwards
                const float ox = cx - (isFull ? (float) qx * k : 0.0f), oy = cy - (isFull ? (float) qy * k : 0.0f);
                p.startNewSubPath (ox, oy - (float) qy * k * dir);
                p.lineTo (ox, oy);
                p.lineTo (ox - (float) qx * k * dir, oy);
            }
        g.setColour (over ? kBrass : kText.withAlpha (0.85f));
        g.strokePath (p, juce::PathStrokeType (1.4f));
    }
};

/** JUCE's standalone window with minimise, maximise, full screen and close (in that order). */
class SourceweaverWindow : public juce::StandaloneFilterWindow
{
public:
    using StandaloneFilterWindow::StandaloneFilterWindow;

    void addExtraButtons()
    {
        setTitleBarButtonsRequired (juce::DocumentWindow::minimiseButton | juce::DocumentWindow::maximiseButton
                                        | juce::DocumentWindow::closeButton, false);
        fullScreen.onClick = [this] { toggleFullScreen(); };
        Component::addAndMakeVisible (fullScreen);
        resized();
    }

    /** Full screen: no title bar, the whole monitor (taskbar included). Esc or F11 leaves it.
        (Done by hand: JUCE's kiosk mode swaps in the system title bar on the way out.) */
    void toggleFullScreen()
    {
        if (! isFull)
        {
            normalBounds = getBounds();
            normalTitleBar = getTitleBarHeight();
            wasResizable = isResizable();
            const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds());
            if (display == nullptr) return;
            isFull = true;
            setTitleBarHeight (0);
            setResizable (false, false);
            setBounds (display->totalArea);
        }
        else
        {
            isFull = false;
            setTitleBarHeight (normalTitleBar);
            setResizable (wasResizable, wasResizable);
            setBounds (normalBounds);
        }
        // The editor asks this property whether Esc should leave full screen.
        getProperties().set ("sourceweaverFullScreen", isFull);
        fullScreen.isFull = isFull;
        fullScreen.repaint();
    }

    /** Messages from the editor: 1 = leave full screen (Esc), 2 = toggle (F11), 3 = close the app. */
    void handleCommandMessage (int id) override
    {
        if (id == 1 && isFull) toggleFullScreen();
        else if (id == 2) toggleFullScreen();
        else if (id == 3) closeButtonPressed();
        else juce::StandaloneFilterWindow::handleCommandMessage (id);
    }

    void resized() override
    {
        juce::StandaloneFilterWindow::resized();
        // Make room for the full-screen button between maximise and close.
        auto* close = getCloseButton();
        if (close == nullptr) return;
        const int w = close->getWidth(), gap = 2;
        for (auto* b : { getMinimiseButton(), getMaximiseButton() })
            if (b != nullptr) b->setTopLeftPosition (b->getX() - w - gap, b->getY());
        fullScreen.setBounds (close->getX() - w - gap, close->getY(), w, close->getHeight());
    }

    void maximiseButtonPressed() override
    {
        if (isFull) toggleFullScreen();
        juce::StandaloneFilterWindow::maximiseButtonPressed();
    }

private:
    FullScreenButton fullScreen;
    bool isFull = false, wasResizable = true;
    int normalTitleBar = 26;
    juce::Rectangle<int> normalBounds;
};

class SourceweaverApp : public juce::JUCEApplication
{
public:
    SourceweaverApp()
    {
        juce::PropertiesFile::Options options;
        options.applicationName     = juce::CharPointer_UTF8 (JucePlugin_Name);
        options.filenameSuffix      = ".settings";
        options.osxLibrarySubFolder = "Application Support";
       #if JUCE_LINUX || JUCE_BSD
        options.folderName          = "~/.config";
       #else
        options.folderName          = "";
       #endif
        appProperties.setStorageParameters (options);
    }

    const juce::String getApplicationName() override           { return juce::CharPointer_UTF8 (JucePlugin_Name); }
    const juce::String getApplicationVersion() override        { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override                 { return true; }
    void anotherInstanceStarted (const juce::String&) override {}

    void initialise (const juce::String&) override
    {
        if (juce::Desktop::getInstance().getDisplays().displays.isEmpty()) return;
        auto holder = std::make_unique<juce::StandalonePluginHolder> (appProperties.getUserSettings(), false);
        // Sourceweaver never plays its input through to the output: keep the input open for recording.
        holder->getMuteInputValue().setValue (false);
        mainWindow = std::make_unique<SourceweaverWindow> (getApplicationName(),
                                                           juce::LookAndFeel::getDefaultLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId),
                                                           std::move (holder));
        mainWindow->addExtraButtons();
        mainWindow->setVisible (true);
    }

    void shutdown() override
    {
        mainWindow = nullptr;
        appProperties.saveIfNeeded();
    }

    void systemRequestedQuit() override
    {
        if (mainWindow != nullptr) mainWindow->pluginHolder->savePluginState();
        if (juce::ModalComponentManager::getInstance()->cancelAllModalComponents())
            juce::Timer::callAfterDelay (100, [] { if (auto app = juce::JUCEApplicationBase::getInstance()) app->systemRequestedQuit(); });
        else
            quit();
    }

private:
    juce::ApplicationProperties appProperties;
    std::unique_ptr<SourceweaverWindow> mainWindow;
};
} // namespace

juce::JUCEApplicationBase* juce_CreateApplication();
juce::JUCEApplicationBase* juce_CreateApplication() { return new SourceweaverApp(); }

#endif
