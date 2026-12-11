#include "KeyCommands.h"
#include "Look.h"

namespace
{
juce::KeyPress clean (const juce::KeyPress& k)
{
    // Only the key and Ctrl / Shift / Alt matter (not the typed character or mouse buttons).
    return juce::KeyPress (k.getKeyCode(), k.getModifiers().withoutMouseButtons(), 0);
}

juce::String keysToText (const juce::Array<juce::KeyPress>& keys)
{
    juce::StringArray s;
    for (const auto& k : keys) s.add (k.getTextDescription());
    return s.joinIntoString (";");
}

juce::Array<juce::KeyPress> keysFromText (const juce::String& text)
{
    juce::Array<juce::KeyPress> keys;
    for (const auto& part : juce::StringArray::fromTokens (text, ";", ""))
    {
        const auto k = juce::KeyPress::createFromDescription (part.trim());
        if (k.isValid()) keys.addIfNotAlreadyThere (clean (k));
    }
    return keys;
}

bool sameKeys (const juce::Array<juce::KeyPress>& a, const juce::Array<juce::KeyPress>& b)
{
    if (a.size() != b.size()) return false;
    for (const auto& k : a) if (! b.contains (k)) return false;
    return true;
}
} // namespace

//==============================================================================
void KeyCommandSet::add (const juce::String& id, const juce::String& category, const juce::String& name,
                         std::initializer_list<juce::KeyPress> defaultKeys, std::function<void()> action,
                         const juce::String& description)
{
    KeyCommand c;
    c.id = id;
    c.category = category;
    c.name = name;
    c.description = description;
    for (const auto& k : defaultKeys) c.defaults.add (clean (k));
    c.keys = c.defaults;
    c.action = std::move (action);
    commands.push_back (std::move (c));
}

bool KeyCommandSet::perform (const juce::KeyPress& key) const
{
    const int i = findByKey (key);
    if (i < 0 || commands[(size_t) i].action == nullptr) return false;
    commands[(size_t) i].action();
    return true;
}

int KeyCommandSet::indexOf (const juce::String& id) const
{
    for (size_t i = 0; i < commands.size(); ++i)
        if (commands[i].id == id) return (int) i;
    return -1;
}

int KeyCommandSet::findByKey (const juce::KeyPress& key, int except) const
{
    const auto k = clean (key);
    for (size_t i = 0; i < commands.size(); ++i)
        if ((int) i != except && commands[i].keys.contains (k)) return (int) i;
    return -1;
}

void KeyCommandSet::setKeys (int index, const juce::Array<juce::KeyPress>& keys)
{
    if (index < 0 || index >= size()) return;
    juce::Array<juce::KeyPress> k;
    for (const auto& key : keys) k.addIfNotAlreadyThere (clean (key));
    commands[(size_t) index].keys = k;
    changed();
}

void KeyCommandSet::resetToDefaults()
{
    for (auto& c : commands) c.keys = c.defaults;
    changed();
}

void KeyCommandSet::resetToDefault (int index)
{
    if (index < 0 || index >= size()) return;
    auto& c = commands[(size_t) index];
    // A default key now used by another command stays with that command.
    juce::Array<juce::KeyPress> keys;
    for (const auto& k : c.defaults)
        if (findByKey (k, index) < 0) keys.add (k);
    c.keys = keys;
    changed();
}

std::unique_ptr<juce::XmlElement> KeyCommandSet::toXml (bool onlyChanged) const
{
    auto xml = std::make_unique<juce::XmlElement> ("KeyCommands");
    xml->setAttribute ("app", app);
    xml->setAttribute ("version", 1);
    for (const auto& c : commands)
    {
        if (onlyChanged && sameKeys (c.keys, c.defaults)) continue;
        auto* e = xml->createNewChildElement ("Command");
        e->setAttribute ("id", c.id);
        e->setAttribute ("keys", keysToText (c.keys));
        if (! onlyChanged) e->setAttribute ("name", c.category + ": " + c.name);   // just for reading the file
    }
    return xml;
}

int KeyCommandSet::fromXml (const juce::XmlElement& xml)
{
    if (! xml.hasTagName ("KeyCommands")) return -1;
    for (auto& c : commands) c.keys = c.defaults;
    int read = 0;
    for (auto* e : xml.getChildWithTagNameIterator ("Command"))
    {
        const int i = indexOf (e->getStringAttribute ("id"));
        if (i < 0) continue;   // a command this version doesn't have
        commands[(size_t) i].keys = keysFromText (e->getStringAttribute ("keys"));
        ++read;
    }
    // A key given to a command by the file wins over the same key still on another command by default.
    for (size_t i = 0; i < commands.size(); ++i)
        for (const auto* e : xml.getChildWithTagNameIterator ("Command"))
            if (e->getStringAttribute ("id") == commands[i].id)
                for (const auto& k : commands[i].keys)
                    for (size_t j = 0; j < commands.size(); ++j)
                        if (j != i && sameKeys (commands[j].keys, commands[j].defaults) && commands[j].keys.contains (k))
                            commands[j].keys.removeFirstMatchingValue (k);
    changed();
    return read;
}

std::vector<int> KeyCommandSet::search (const juce::String& text) const
{
    const auto words = juce::StringArray::fromTokens (text.toLowerCase(), " ", "");
    std::vector<int> out;
    for (size_t i = 0; i < commands.size(); ++i)
    {
        const auto& c = commands[i];
        const auto hay = (c.category + " " + c.name + " " + c.id + " " + c.description + " " + describe (c.keys)
                          + " " + keysToText (c.keys)).toLowerCase();
        bool all = true;
        for (const auto& w : words)
            if (w.isNotEmpty() && ! hay.contains (w)) { all = false; break; }
        if (all) out.push_back ((int) i);
    }
    return out;
}

juce::String KeyCommandSet::describe (const juce::KeyPress& k)
{
    juce::StringArray parts;
    const auto m = k.getModifiers();
    if (m.isCtrlDown())  parts.add ("Ctrl");
    if (m.isAltDown())   parts.add ("Alt");
    if (m.isShiftDown()) parts.add ("Shift");
    const auto plain = juce::KeyPress (k.getKeyCode()).getTextDescription();
    juce::String key = plain;
    if (plain == "spacebar") key = "Space";
    else if (plain.startsWith ("cursor ")) key = plain.fromFirstOccurrenceOf ("cursor ", false, false);
    if (key.length() > 1) key = key.substring (0, 1).toUpperCase() + key.substring (1);
    parts.add (key.toUpperCase() == key || key.length() > 1 ? key : key.toUpperCase());
    return parts.joinIntoString (" + ");
}

juce::String KeyCommandSet::describe (const juce::Array<juce::KeyPress>& keys)
{
    juce::StringArray s;
    for (const auto& k : keys) s.add (describe (k));
    return s.joinIntoString ("   or   ");
}

//==============================================================================
SettingsOverlay::SettingsOverlay (KeyCommandSet& commands, juce::File defaultFolder)
    : set (commands), folder (std::move (defaultFolder))
{
    setWantsKeyboardFocus (true);
    title.setText ("SETTINGS", juce::dontSendNotification);
    title.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    title.setColour (juce::Label::textColourId, look::brass);
    addAndMakeVisible (title);
    pageLabel.setText ("MY COMMANDS", juce::dontSendNotification);
    pageLabel.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    pageLabel.setColour (juce::Label::textColourId, look::background);
    pageLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (pageLabel);
    hint.setText ("Every key command. Pick one, then Assign key and press the keys you want (Esc cancels). "
                  "Export saves them as an .xml file, so they survive a new computer or a reinstall.",
                  juce::dontSendNotification);
    hint.setFont (juce::FontOptions (12.0f));
    hint.setColour (juce::Label::textColourId, look::textDim);
    hint.setMinimumHorizontalScale (1.0f);
    addAndMakeVisible (hint);

    search.setTextToShowWhenEmpty ("Search: a command, a category or a key (e.g. \"loop\", \"ctrl\", \"pattern 3\")", look::textDim);
    search.setFont (juce::FontOptions (14.0f));
    search.onTextChange = [this] { refilter(); };
    search.onEscapeKey = [this] { if (search.isEmpty()) { if (onClose) onClose(); } else search.clear(); refilter(); };
    addAndMakeVisible (search);

    list.setRowHeight (24);
    list.setColour (juce::ListBox::backgroundColourId, look::background.darker (0.2f));
    list.setColour (juce::ListBox::outlineColourId, look::brass.withAlpha (0.3f));
    list.setOutlineThickness (1);
    addAndMakeVisible (list);

    detail.setFont (juce::FontOptions (12.5f));
    detail.setColour (juce::Label::textColourId, look::text);
    detail.setJustificationType (juce::Justification::topLeft);
    addAndMakeVisible (detail);

    assignButton.setTooltip ("Replace this command's keys: click, then press the keys (Esc cancels).");
    addButton.setTooltip ("Give this command one more key, keeping the ones it has.");
    removeButton.setTooltip ("This command gets no key (it still works from its button).");
    resetOneButton.setTooltip ("Give this command its original keys back.");
    resetAllButton.setTooltip ("Every command back to its original keys.");
    exportButton.setTooltip ("Save all your key commands to an .xml file (a backup for a new computer, or to share).");
    importButton.setTooltip ("Load key commands from an .xml file exported before.");
    assignButton.onClick = [this] { startAssign (false); };
    addButton.onClick = [this] { startAssign (true); };
    removeButton.onClick = [this] { set.setKeys (selectedCommand(), {}); list.repaint(); updateDetail(); };
    resetOneButton.onClick = [this] { set.resetToDefault (selectedCommand()); list.repaint(); updateDetail(); };
    resetAllButton.onClick = [this]
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Reset all key commands",
                                            "Put every command back to its original keys?", "Reset all", "Cancel", this,
                                            juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<SettingsOverlay> (this)] (int r)
                                            {
                                                if (safe == nullptr || r == 0) return;
                                                safe->set.resetToDefaults();
                                                safe->refilter();
                                            }));
    };
    exportButton.onClick = [this] { exportFile(); };
    importButton.onClick = [this] { importFile(); };
    closeButton.onClick = [this] { if (onClose) onClose(); };
    for (auto* b : { &assignButton, &addButton, &removeButton, &resetOneButton, &resetAllButton, &exportButton, &importButton, &closeButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    refilter();
    if (! shown.empty()) list.selectRow (0);
}

SettingsOverlay::~SettingsOverlay() = default;

void SettingsOverlay::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colours::black.withAlpha (0.55f));
    g.setColour (look::background);
    g.fillRoundedRectangle (panel.toFloat(), 8.0f);
    g.setColour (look::brass.withAlpha (0.55f));
    g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 1.2f);
    // The page tab (more pages can sit next to it later).
    g.setColour (look::brass);
    g.fillRoundedRectangle (pageLabel.getBounds().toFloat(), 4.0f);
    g.setColour (look::brass.withAlpha (0.35f));
    g.fillRect ((float) panel.getX() + 16.0f, (float) pageLabel.getBottom(), (float) panel.getWidth() - 32.0f, 1.0f);
    if (capturing)
    {
        auto r = list.getBounds().toFloat().withSizeKeepingCentre (juce::jmin (420.0f, (float) list.getWidth() - 20.0f), 70.0f);
        g.setColour (look::background.withAlpha (0.95f));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (look::brass);
        g.drawRoundedRectangle (r, 6.0f, 1.5f);
        g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
        const int c = selectedCommand();
        g.drawText ("Press the keys for \"" + (c >= 0 ? set[c].name : juce::String()) + "\"", r.removeFromTop (42.0f),
                    juce::Justification::centredBottom);
        g.setColour (look::textDim);
        g.setFont (juce::FontOptions (12.0f));
        g.drawText ("Esc cancels", r, juce::Justification::centred);
    }
}

void SettingsOverlay::resized()
{
    panel = getLocalBounds().withSizeKeepingCentre (juce::jmin (getWidth() - 40, 720), juce::jmin (getHeight() - 40, 600));
    auto r = panel.reduced (16, 12);
    auto top = r.removeFromTop (24);
    closeButton.setBounds (top.removeFromRight (70));
    title.setBounds (top);
    r.removeFromTop (6);
    pageLabel.setBounds (r.removeFromTop (22).withWidth (120));
    r.removeFromTop (8);
    hint.setBounds (r.removeFromTop (32));
    r.removeFromTop (4);
    search.setBounds (r.removeFromTop (28));
    r.removeFromTop (8);
    auto buttons = r.removeFromBottom (28);
    r.removeFromBottom (8);
    detail.setBounds (r.removeFromBottom (36));
    r.removeFromBottom (4);
    list.setBounds (r);
    for (auto* b : { &assignButton, &addButton, &removeButton, &resetOneButton })
    {
        b->setBounds (buttons.removeFromLeft (b == &removeButton ? 100 : 90));
        buttons.removeFromLeft (6);
    }
    for (auto* b : { &importButton, &exportButton, &resetAllButton })
    {
        b->setBounds (buttons.removeFromRight (84));
        buttons.removeFromRight (6);
    }
}

void SettingsOverlay::mouseDown (const juce::MouseEvent& e)
{
    if (! panel.contains (e.getPosition()) && ! capturing && onClose) onClose();
}

bool SettingsOverlay::keyPressed (const juce::KeyPress& k)
{
    if (capturing)
    {
        if (k == juce::KeyPress::escapeKey) { capturing = false; repaint(); return true; }
        takeKey (k);
        return true;
    }
    if (k == juce::KeyPress::escapeKey) { if (onClose) onClose(); return true; }
    return true;   // while Settings is open, keys don't reach the sequencer
}

void SettingsOverlay::paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected)
{
    if (row < 0 || row >= (int) shown.size()) return;
    const auto& c = set[shown[(size_t) row]];
    if (selected)
    {
        g.setColour (look::brass.withAlpha (0.25f));
        g.fillRect (0, 0, w, h);
    }
    else if (row % 2 == 1)
    {
        g.setColour (juce::Colours::white.withAlpha (0.025f));
        g.fillRect (0, 0, w, h);
    }
    g.setFont (juce::FontOptions (12.0f));
    g.setColour (look::textDim);
    g.drawText (c.category, 8, 0, 110, h, juce::Justification::centredLeft, true);
    g.setFont (juce::FontOptions (13.5f));
    g.setColour (look::text);
    g.drawText (c.name, 124, 0, w - 124 - 230, h, juce::Justification::centredLeft, true);
    const bool custom = [&c] { for (const auto& k : c.keys) if (! c.defaults.contains (k)) return true; return c.keys.size() != c.defaults.size(); }();
    g.setColour (c.keys.isEmpty() ? look::textDim : (custom ? look::brass.brighter (0.3f) : look::brass));
    g.setFont (juce::FontOptions (13.0f, custom ? juce::Font::bold : juce::Font::plain));
    g.drawText (c.keys.isEmpty() ? juce::String ("-") : KeyCommandSet::describe (c.keys), w - 230, 0, 222, h,
                juce::Justification::centredRight, true);
}

void SettingsOverlay::listBoxItemDoubleClicked (int, const juce::MouseEvent&) { startAssign (false); }

int SettingsOverlay::selectedCommand() const
{
    const int row = list.getSelectedRow();
    return row >= 0 && row < (int) shown.size() ? shown[(size_t) row] : -1;
}

void SettingsOverlay::selectCommandForTest (int index)
{
    search.clear();
    refilter();
    for (size_t r = 0; r < shown.size(); ++r)
        if (shown[r] == index) list.selectRow ((int) r);
}

void SettingsOverlay::refilter()
{
    const int keep = selectedCommand();
    shown = set.search (search.getText());
    list.updateContent();
    int row = 0;
    for (size_t r = 0; r < shown.size(); ++r)
        if (shown[r] == keep) row = (int) r;
    if (! shown.empty()) list.selectRow (row);
    list.repaint();
    updateDetail();
}

void SettingsOverlay::updateDetail()
{
    const int c = selectedCommand();
    const bool any = c >= 0;
    for (auto* b : { &assignButton, &addButton, &removeButton, &resetOneButton }) b->setEnabled (any);
    if (! any) { detail.setText (shown.empty() ? "Nothing matches the search." : juce::String(), juce::dontSendNotification); return; }
    const auto& cmd = set[c];
    juce::String s = cmd.category + "  >  " + cmd.name + ":  "
                     + (cmd.keys.isEmpty() ? juce::String ("no key") : KeyCommandSet::describe (cmd.keys));
    if (! cmd.defaults.isEmpty()) s << "   (original: " << KeyCommandSet::describe (cmd.defaults) << ")";
    if (cmd.description.isNotEmpty()) s << "\n" << cmd.description;
    detail.setText (s, juce::dontSendNotification);
}

void SettingsOverlay::startAssign (bool adding)
{
    if (selectedCommand() < 0) return;
    capturing = true;
    captureAdds = adding;
    grabKeyboardFocus();
    repaint();
}

void SettingsOverlay::takeKey (const juce::KeyPress& k)
{
    const int c = selectedCommand();
    capturing = false;
    repaint();
    if (c < 0) return;
    const int other = set.findByKey (k, c);
    if (other < 0) { applyKey (c, k, captureAdds, -1); return; }
    // The key already runs another command: move it here, or keep it there.
    const bool adds = captureAdds;
    if (testAnswer >= 0) { if (testAnswer == 1) applyKey (c, k, adds, other); return; }
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, "Key already used",
        KeyCommandSet::describe (k) + " already runs \"" + set[other].category + " > " + set[other].name + "\".\n\n"
            "Move it to \"" + set[c].name + "\"? (\"" + set[other].name + "\" loses that key.)",
        "Move it", "Cancel", this,
        juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<SettingsOverlay> (this), c, k, adds, other] (int r)
        {
            if (safe != nullptr && r != 0) safe->applyKey (c, k, adds, other);
        }));
}

void SettingsOverlay::applyKey (int command, const juce::KeyPress& k, bool adding, int takeFrom)
{
    if (takeFrom >= 0)
    {
        auto keys = set[takeFrom].keys;
        keys.removeFirstMatchingValue (juce::KeyPress (k.getKeyCode(), k.getModifiers().withoutMouseButtons(), 0));
        set.setKeys (takeFrom, keys);
    }
    juce::Array<juce::KeyPress> keys;
    if (adding) keys = set[command].keys;
    keys.add (k);
    set.setKeys (command, keys);
    list.repaint();
    updateDetail();
}

void SettingsOverlay::exportFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Export key commands", folder.getChildFile ("Sourceweaver key commands.xml"), "*.xml");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto f = fc.getResult();
                              if (f == juce::File()) return;
                              if (! f.hasFileExtension ("xml")) f = f.withFileExtension ("xml");
                              if (! set.toXml()->writeTo (f))
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export",
                                                                          "Couldn't write " + f.getFullPathName());
                          });
}

void SettingsOverlay::importFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Import key commands", folder, "*.xml");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              const auto f = fc.getResult();
                              if (f == juce::File()) return;
                              const auto xml = juce::parseXML (f);
                              const int n = xml != nullptr ? set.fromXml (*xml) : -1;
                              if (n < 0)
                                  juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import",
                                                                          f.getFileName() + " is not a key-command file.");
                              refilter();
                          });
}
