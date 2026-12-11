#pragma once
// Key commands: every keyboard shortcut lives in one table (an id, a name, a category, default keys, an action).
// The owner can change any of them on the Settings -> My commands page; changes are kept in the app's
// preferences, and the whole set can be exported / imported as an .xml file (the same format Recursive uses):
//   <KeyCommands app="Sourceweaver" version="1">
//     <Command id="transport.play" keys="spacebar"/>   (keys: ';'-separated juce::KeyPress descriptions, "" = none)
//   </KeyCommands>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>

struct KeyCommand
{
    juce::String id, category, name, description;
    juce::Array<juce::KeyPress> defaults, keys;
    std::function<void()> action;
};

class KeyCommandSet
{
public:
    explicit KeyCommandSet (juce::String appName) : app (std::move (appName)) {}

    void add (const juce::String& id, const juce::String& category, const juce::String& name,
              std::initializer_list<juce::KeyPress> defaultKeys, std::function<void()> action,
              const juce::String& description = {});

    /** Runs the command that has this key. False if no command uses it. */
    bool perform (const juce::KeyPress&) const;

    int  size() const                          { return (int) commands.size(); }
    const KeyCommand& operator[] (int i) const { return commands[(size_t) i]; }
    int  indexOf (const juce::String& id) const;
    /** The command that uses this key (other than `except`), or -1. */
    int  findByKey (const juce::KeyPress&, int except = -1) const;
    void setKeys (int index, const juce::Array<juce::KeyPress>& keys);
    void resetToDefaults();
    void resetToDefault (int index);

    /** Every command (for an export), or only the ones changed from their defaults (for the preferences). */
    std::unique_ptr<juce::XmlElement> toXml (bool onlyChanged = false) const;
    /** Defaults first, then the file's keys on top (unknown ids are ignored). Returns how many were read, -1 = not a key-command file. */
    int  fromXml (const juce::XmlElement&);

    /** The commands whose name, category or keys contain every word of `text` (all of them for an empty text). */
    std::vector<int> search (const juce::String& text) const;

    static juce::String describe (const juce::KeyPress&);
    static juce::String describe (const juce::Array<juce::KeyPress>&);

    std::function<void()> onChanged;   // keys changed (the editor saves them)

private:
    juce::String app;
    std::vector<KeyCommand> commands;
    void changed() { if (onChanged) onChanged(); }
};

//==============================================================================
/** Settings, shown over the window: the "My commands" page (browse, search, assign, export / import). */
class SettingsOverlay : public juce::Component, private juce::ListBoxModel
{
public:
    SettingsOverlay (KeyCommandSet& commands, juce::File defaultFolder);
    ~SettingsOverlay() override;

    std::function<void()> onClose;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseDown (const juce::MouseEvent&) override;   // a click outside the panel closes it

    // For the headless test.
    juce::TextEditor& getSearchBox()                 { return search; }
    void setSearchForTest (const juce::String& t)    { search.setText (t, false); refilter(); }
    int  getNumShown() const                         { return (int) shown.size(); }
    int  getShownCommand (int row) const             { return shown[(size_t) row]; }
    void selectCommandForTest (int index);
    void startAssignForTest (bool adding)            { startAssign (adding); }
    bool isWaitingForKey() const                     { return capturing; }
    /** What happens with a key that another command uses: true = move it here, false = cancel. */
    void setConflictAnswerForTest (bool move)        { testAnswer = move ? 1 : 0; }

private:
    KeyCommandSet& set;
    juce::File folder;
    juce::Label title, pageLabel, hint, detail;
    juce::TextEditor search;
    juce::ListBox list { "Commands", this };
    juce::TextButton assignButton { "Assign key..." }, addButton { "Add key..." }, removeButton { "Remove keys" },
                     resetOneButton { "Default" }, resetAllButton { "Reset all" }, exportButton { "Export..." },
                     importButton { "Import..." }, closeButton { "Close" };
    std::vector<int> shown;
    bool capturing = false, captureAdds = false;
    int testAnswer = -1;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> panel;

    int  getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void selectedRowsChanged (int) override { updateDetail(); }

    int  selectedCommand() const;
    void refilter();
    void updateDetail();
    void startAssign (bool adding);
    void takeKey (const juce::KeyPress&);
    void applyKey (int command, const juce::KeyPress&, bool adding, int takeFrom);
    void exportFile();
    void importFile();
};
