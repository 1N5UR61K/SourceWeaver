#include "RowList.h"
#include "Look.h"

RowList::RowList (SourceweaverProcessor& p) : proc (p)
{
    for (int r = 0; r < src::kNumRows; ++r) midiSeen[(size_t) r] = proc.getMidiInHits (r);
    startTimerHz (30);
    generalTip = "The Source: one sample per row. A row without a sample sends a MIDI note instead (shown in green).\n"
                 "Click a name to hear it and show its settings on the right. Up / Down arrows change the row.\n"
                 "Ctrl-click adds or removes rows, Shift-click selects a range: the settings on the right\n"
                 "then change all the selected sounds at once.\n"
                 "Double-click or right-click to load or clear a sample. You can also drop audio files here.\n"
                 "Drag the right edge to make the names wider.\n"
                 "M mutes a row, S solos it (only soloed rows play). Right-click M or S to clear them all.\n"
                 "The small circle before each number arms the row to record your audio input into it.";
    setTooltip (generalTip);
}

juce::String RowList::getTooltip()
{
    if (overEdge) return "Drag to make the names wider or narrower.";
    if (msHover == 1) return "Mute: this row stops playing (its steps stay). Right-click: unmute every row.";
    if (msHover == 2) return "Solo: only soloed rows play. Click several to solo them together. Right-click: unsolo every row.";
    if (fxHoverRow >= 0)
        return "FX: where this row's sound goes. 1 = into Recursive, 2 = into Recursive 2, 1+2 = into both (half each),\n"
               "Dry = straight out, no effects. Click to step through them, right-click for the list.\n"
               "On a selected row it sets all the selected rows.";
    if (overArm)
        return "Record into this row: arm it, then press Play. It records your audio input for one pass of the pattern\n"
               "(from its first step to its last), then cuts the take into one slice per step and plays it back.\n"
               "Arm several rows to record the same take into each. Click again to disarm.\n"
               "Set the input in Options > Audio/MIDI Settings (standalone) or your DAW.";
    if (hoverRow >= 0 && ! proc.isSlotEmpty (hoverRow))
        return juce::String (hoverRow + 1) + ": " + proc.getSlotName (hoverRow) + "\n\n" + generalTip;
    return generalTip;
}

juce::Rectangle<float> RowList::fxTagBounds (int row) const
{
    if (! juce::isPositiveAndBelow (row, src::kNumRows) || ! proc.anyRecursiveOn() || proc.isSlotEmpty (row)) return {};
    const float y = top + (float) row * cell;
    const float bh = juce::jlimit (8.0f, 14.0f, cell - 3.0f);
    return juce::Rectangle<float> ((float) (getWidth() - kEdge - kFxWidth), y, (float) kFxWidth - 2.0f, bh)
        .withCentre ({ (float) (getWidth() - kEdge - kFxWidth) + (float) (kFxWidth - 2) * 0.5f, y + (cell - 1.0f) * 0.5f });
}

void RowList::setFxRoute (int row, int route)
{
    auto rows = getSelectedRows();
    if (std::find (rows.begin(), rows.end(), row) == rows.end()) rows = { row };
    auto& eng = proc.getEngine();
    for (int r : rows)
    {
        if (proc.isSlotEmpty (r)) continue;
        auto set = eng.getSlotSettings (r);
        set.fxRoute = juce::jlimit (0, 3, route);
        eng.setSlotSettings (r, set);
    }
    if (onFxChanged) onFxChanged();
    repaint();
}

void RowList::preListen (int row)
{
    if (! proc.getPreListen() || ! juce::isPositiveAndBelow (row, src::kNumRows)) return;
    if (! proc.isSlotEmpty (row) || proc.rowSendsMidi (row)) proc.auditionSlot (row);
}

void RowList::setLayout (float originY, float cellSize)
{
    top = originY;
    cell = cellSize;
    repaint();
}

void RowList::setSelectedRow (int row)
{
    selected.fill (false);
    selectedRow = juce::jlimit (0, src::kNumRows - 1, row);
    selected[(size_t) selectedRow] = true;
    repaint();
}

std::vector<int> RowList::getSelectedRows() const
{
    std::vector<int> rows;
    for (int r = 0; r < src::kNumRows; ++r)
        if (selected[(size_t) r] || r == selectedRow) rows.push_back (r);
    return rows;
}

// Incoming MIDI: a row lights up while its note is held, and flashes (then fades) for a short tap.
void RowList::updateMidiIn()
{
    bool changed = false;
    for (int r = 0; r < src::kNumRows; ++r)
    {
        const auto hits = proc.getMidiInHits (r);
        float target = midiGlow[(size_t) r] * 0.72f;   // fades out over about a quarter of a second
        if (target < 0.03f) target = 0.0f;
        if (hits != midiSeen[(size_t) r] || proc.getMidiInHeld (r) > 0) target = 1.0f;
        midiSeen[(size_t) r] = hits;
        if (std::abs (target - midiGlow[(size_t) r]) > 0.001f)
        {
            midiGlow[(size_t) r] = target;
            changed = true;
        }
    }
    if (changed) repaint();
}

int RowList::rowAt (float y) const
{
    const int r = (int) std::floor ((y - top) / cell);
    return juce::isPositiveAndBelow (r, src::kNumRows) ? r : -1;
}

void RowList::paint (juce::Graphics& g)
{
    // No fill: the textured wall behind the window shows through the list.
    const float fontH = juce::jlimit (7.0f, 13.5f, cell - 1.0f);
    g.setFont (juce::FontOptions (fontH));
    if (top > 14.0f)
    {
        g.setFont (look::captionFont (9.5f));
        g.setColour (look::textDim);
        g.drawText (proc.isMidiOnly() ? "ROWS  -  MIDI NOTES" : "ROWS  -  SOURCE", juce::Rectangle<float> (2.0f, top - 14.0f, (float) getWidth() - 6.0f, 12.0f),
                    juce::Justification::centredLeft, false);
        g.setFont (juce::FontOptions (fontH));
    }

    for (int row = 0; row < src::kNumRows; ++row)
    {
        const float y = top + (float) row * cell;
        const auto area = juce::Rectangle<float> (0.0f, y, (float) getWidth() - 4.0f, cell - 1.0f);

        if (row == selectedRow || selected[(size_t) row])
        {
            const float a = row == selectedRow ? 0.26f : 0.13f;
            g.setColour (look::brass.withAlpha (row == hoverRow ? a + 0.1f : a));
            g.fillRect (area);
            if (row == selectedRow)
            {
                g.setColour (look::brass);
                g.fillRect (area.withWidth (2.0f));
            }
        }
        else if (row == hoverRow)
        {
            g.setColour (look::panel.brighter (0.15f));
            g.fillRect (area);
        }
        else if (row % 8 == 0 || row % 4 == 0)
        {
            g.setColour (look::panel.withAlpha (row % 8 == 0 ? 0.9f : 0.4f));
            g.fillRect (area);
        }

        // Incoming MIDI: the row glows green while its note is held (a quick tap flashes and fades).
        if (const float glow = midiGlow[(size_t) row]; glow > 0.0f)
        {
            g.setColour (look::midi.withAlpha (0.28f * glow));
            g.fillRect (area);
            g.setColour (look::midi.withAlpha (glow));
            g.fillRect (area.withX (area.getRight() - 4.0f).withWidth (4.0f));   // a bright light at the row's end
        }

        const bool empty = proc.isSlotEmpty (row);
        const bool missingFile = proc.isSlotMissing (row);
        // Mute and solo: two small lettered boxes, lit when on.
        {
            auto& eng = proc.getEngine();
            const float bh = juce::jlimit (8.0f, 13.0f, cell - 3.0f);
            for (int k = 0; k < 2; ++k)
            {
                const bool on = k == 0 ? eng.getRowMute (row) : eng.getRowSolo (row);
                const auto box = juce::Rectangle<float> ((float) (k * kMSWidth) + 1.5f, 0.0f, (float) kMSWidth - 3.0f, bh)
                                     .withCentre ({ (float) (k * kMSWidth) + (float) kMSWidth * 0.5f, area.getCentreY() });
                const auto onColour = k == 0 ? look::ink : look::brass;
                const bool hot = msHoverRow == row && msHover == k + 1;
                if (on) { g.setColour (onColour); g.fillRoundedRectangle (box, 2.0f); }
                else { g.setColour (hot ? look::textDim : look::lineBar.brighter (0.15f)); g.drawRoundedRectangle (box, 2.0f, 1.0f); }
                g.setColour (on ? look::background : (hot ? look::text : look::textDim));
                g.setFont (look::captionFont (juce::jlimit (7.0f, 9.5f, bh - 2.0f)));
                g.drawText (k == 0 ? "M" : "S", box, juce::Justification::centred, false);
            }
            g.setFont (juce::FontOptions (fontH));
        }
        // Record arm: a small grey circle; red when armed (blinking while it waits for the pattern to start),
        // filling up as the take records.
        {
            const float d = juce::jlimit (5.0f, 10.0f, cell * 0.42f);
            const auto dot = juce::Rectangle<float> (d, d).withCentre ({ (float) (2 * kMSWidth) + (float) kArmWidth * 0.5f + 1.0f, area.getCentreY() });
            const bool armed = proc.isRowArmed (row);
            const auto state = proc.getTakeState();
            if (! armed)
            {
                g.setColour ((row == armHover ? look::textDim : look::lineBar.brighter (0.15f)));
                g.drawEllipse (dot, 1.0f);
            }
            else if (state == SourceweaverProcessor::TakeState::recording)
            {
                g.setColour (look::ink.withAlpha (0.35f));
                g.fillEllipse (dot);
                juce::Path arc;
                arc.addPieSegment (dot, 0.0f, juce::MathConstants<float>::twoPi * proc.getTakeProgress(), 0.0f);
                g.setColour (look::ink);
                g.fillPath (arc);
            }
            else
            {
                const bool blink = (juce::Time::getMillisecondCounter() / 400) % 2 == 0;
                g.setColour (look::ink.withAlpha (blink ? 0.9f : 0.45f));
                g.fillEllipse (dot);
            }
        }
        const auto num = juce::String (row + 1).paddedLeft ('0', 2);
        g.setColour (look::textDim);
        g.drawText (num, area.withWidth (20.0f).translated ((float) kLead + 2.0f, 0.0f), juce::Justification::centredLeft, false);
        if (missingFile)
        {
            g.setColour (juce::Colour (0xffe0705a));
            g.drawText (proc.getSlotName (row) + " (missing)", area.withTrimmedLeft ((float) kLead + 22.0f), juce::Justification::centredLeft, true);
            continue;
        }
        auto nameArea = area.withTrimmedLeft ((float) kLead + 26.0f);
        if (const auto fx = fxTagBounds (row); ! fx.isEmpty())
        {
            // The FX tag: which Recursive this row plays into (Dry = no effects).
            static const char* names[] = { "1", "2", "1+2", "Dry" };
            const int route = juce::jlimit (0, 3, proc.getEngine().getSlotSettings (row).fxRoute);
            const bool hot = fxHoverRow == row;
            const auto colour = route == 3 ? look::textDim : look::brass;
            if (route == 3) { g.setColour (hot ? look::textDim : look::lineBar.brighter (0.15f)); g.drawRoundedRectangle (fx, 2.0f, 1.0f); }
            else { g.setColour (colour.withAlpha (hot ? 0.45f : 0.28f)); g.fillRoundedRectangle (fx, 2.0f); }
            g.setColour (route == 3 ? (hot ? look::text : look::textDim) : look::text);
            g.setFont (look::captionFont (juce::jlimit (7.0f, 9.5f, fx.getHeight() - 2.0f)));
            g.drawText (names[route], fx, juce::Justification::centred, false);
            g.setFont (juce::FontOptions (fontH));
            nameArea.setRight (fx.getX() - 3.0f);
        }
        const auto role = proc.getDrumRole (row);
        const bool midiRow = proc.rowSendsMidi (row);
        if (! empty && role != src::DrumRole::none)   // only on rows with a sample (empty MIDI rows stay clean)
        {
            // A small tag with the drum role the Drum generator will use (set by hand = brighter).
            static const char* tags[] = { "K", "S", "Cl", "CH", "OH", "Cy", "Rim", "Cb", "Sh", "LT", "MT", "HT", "Pc" };
            g.setColour (proc.isDrumRoleSetByHand (row) ? look::accent : look::textDim);
            g.drawText (tags[(int) role], nameArea.removeFromRight (24.0f), juce::Justification::centredRight, false);
            nameArea.removeFromRight (2.0f);
        }
        if (empty && midiRow)
        {
            // MIDI sequencer row: shows the note and channel it sends.
            g.setColour (look::midi.withAlpha (proc.getEngine().rowAudible (row) ? 1.0f : 0.4f));
            g.drawText (proc.rowMidiText (row), nameArea, juce::Justification::centredLeft, true);
            continue;
        }
        g.setColour (empty ? look::textDim.withAlpha (0.5f) : look::text.withAlpha (proc.getEngine().rowAudible (row) ? 1.0f : 0.4f));
        g.drawText (empty ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94")) : proc.getSlotName (row)
                              + (midiRow ? juce::String (juce::CharPointer_UTF8 (" + \xe2\x99\xaa")) : juce::String()),
                    nameArea, juce::Justification::centredLeft, true);
    }

    // The draggable right edge: a thin rule with a grip, brighter while the mouse is on it.
    const float ex = (float) getWidth() - 2.0f;
    g.setColour ((overEdge || draggingEdge) ? look::brass : look::lineBeat);
    g.fillRect (ex, top, 1.0f, cell * (float) src::kNumRows);
    if (overEdge || draggingEdge)
        for (int i = -2; i <= 2; ++i)
            g.fillRect (ex - 2.0f, top + cell * (float) src::kNumRows * 0.5f + (float) i * 4.0f, 5.0f, 1.0f);
}

void RowList::mouseDown (const juce::MouseEvent& e)
{
    if (overEdge && ! e.mods.isPopupMenu())
    {
        draggingEdge = true;
        dragStartWidth = getWidth();
        return;
    }
    const int row = rowAt (e.position.y);
    if (row < 0) return;

    if (fxTagBounds (row).expanded (1.0f, 2.0f).contains (e.position))
    {
        const int route = juce::jlimit (0, 3, proc.getEngine().getSlotSettings (row).fxRoute);
        if (! e.mods.isPopupMenu())
        {
            setFxRoute (row, (route + 1) % 4);
            return;
        }
        juce::PopupMenu m;
        m.addSectionHeader ("Row " + juce::String (row + 1) + ": FX");
        m.addItem (1, "1: into Recursive", true, route == 0);
        m.addItem (2, "2: into Recursive 2", true, route == 1);
        m.addItem (3, "1+2: into both (half each)", true, route == 2);
        m.addItem (4, "Dry: no effects", true, route == 3);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                         [safe = juce::Component::SafePointer<RowList> (this), row] (int r)
                         { if (safe != nullptr && r > 0) safe->setFxRoute (row, r - 1); });
        return;
    }
    if (e.position.x < (float) (2 * kMSWidth))
    {
        auto& eng = proc.getEngine();
        const bool mute = e.position.x < (float) kMSWidth;
        if (e.mods.isPopupMenu())
            for (int r = 0; r < src::kNumRows; ++r) { if (mute) eng.setRowMute (r, false); else eng.setRowSolo (r, false); }
        else if (mute) eng.setRowMute (row, ! eng.getRowMute (row));
        else           eng.setRowSolo (row, ! eng.getRowSolo (row));
        proc.rowStatesChanged();
        return;
    }
    if (e.position.x < (float) kLead && ! e.mods.isPopupMenu())
    {
        proc.setRowArmed (row, ! proc.isRowArmed (row));
        repaint();
        return;
    }

    if (e.mods.isPopupMenu())
    {
        juce::PopupMenu m;
        m.addSectionHeader ("Row " + juce::String (row + 1));
        m.addItem (1, "Load sample...");
        m.addItem (2, proc.isSlotEmpty (row) && proc.rowSendsMidi (row) ? "Play its MIDI note" : "Listen",
                   ! proc.isSlotEmpty (row) || proc.rowSendsMidi (row));
        m.addItem (3, "Clear this slot", ! proc.isSlotEmpty (row));

        // Drum role (for Generate > Drum pattern). Applies to all selected rows if this one is selected.
        auto rows = getSelectedRows();
        if (std::find (rows.begin(), rows.end(), row) == rows.end()) rows = { row };
        const auto guessed = src::guessDrumRole (proc.getSlotName (row).toStdString());
        const bool byHand = proc.isDrumRoleSetByHand (row);
        const auto current = proc.getDrumRole (row);
        juce::PopupMenu roles;
        roles.addItem (100, juce::String ("Automatic (from the name: ") + src::drumRoleName (guessed) + ")", true, ! byHand);
        roles.addItem (101, "Not a drum", true, byHand && current == src::DrumRole::none);
        roles.addSeparator();
        for (int r = 0; r < src::kNumDrumRoles; ++r)
            roles.addItem (102 + r, src::drumRoleName ((src::DrumRole) r), true, byHand && (int) current == r);
        m.addSeparator();
        m.addSubMenu (rows.size() > 1 ? "Drum role (" + juce::String ((int) rows.size()) + " rows)" : juce::String ("Drum role"), roles);

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                         [this, row, rows] (int result)
                         {
                             if (result == 1 && onLoadRequest) onLoadRequest (row);
                             if (result == 2) proc.auditionSlot (row);
                             if (result == 3) proc.clearSlot (row);
                             if (result >= 100 && result < 102 + src::kNumDrumRoles)
                             {
                                 const int role = result == 100 ? SourceweaverProcessor::kAutoRole : result == 101 ? -1 : result - 102;
                                 for (int r : rows) proc.setDrumRoleOverride (r, role);
                                 repaint();
                             }
                         });
        return;
    }

    const bool ctrl = e.mods.isCtrlDown() || e.mods.isCommandDown();
    if (ctrl)
    {
        // Ctrl-click: add or remove one row (the main row can't be removed while it's the only one).
        if (selected[(size_t) row] && row != selectedRow)
            selected[(size_t) row] = false;
        else if (! selected[(size_t) row])
        {
            selected[(size_t) row] = true;
            selectedRow = row;
        }
        else if (row == selectedRow)
        {
            // Removing the main row: hand "main" to another selected row, if any.
            for (int r = 0; r < src::kNumRows; ++r)
                if (r != row && selected[(size_t) r]) { selected[(size_t) row] = false; selectedRow = r; break; }
        }
        if (onSelect) onSelect (selectedRow);
        repaint();
        return;
    }
    if (e.mods.isShiftDown())
    {
        // Shift-click: everything between the main row and this one.
        const int lo = juce::jmin (row, selectedRow), hi = juce::jmax (row, selectedRow);
        for (int r = lo; r <= hi; ++r) selected[(size_t) r] = true;
        if (onSelect) onSelect (selectedRow);
        repaint();
        return;
    }

    setSelectedRow (row);
    if (onSelect) onSelect (row);

    if (proc.isSlotEmpty (row) && ! proc.rowSendsMidi (row))
    {
        if (onLoadRequest) onLoadRequest (row);
    }
    else
    {
        proc.auditionSlot (row);   // a sample, or a MIDI row's note
    }
}

void RowList::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int row = rowAt (e.position.y);
    if (row >= 0 && onLoadRequest)
        onLoadRequest (row);
}

void RowList::mouseMove (const juce::MouseEvent& e)
{
    const bool edge = e.position.x >= (float) (getWidth() - kEdge);
    if (edge != overEdge)
    {
        overEdge = edge;
        setMouseCursor (edge ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    const int row = edge ? -1 : rowAt (e.position.y);
    const int ms = (! edge && row >= 0 && e.position.x < (float) (2 * kMSWidth)) ? (e.position.x < (float) kMSWidth ? 1 : 2) : 0;
    if (ms != msHover || (ms != 0 && row != msHoverRow))
    {
        msHover = ms;
        msHoverRow = ms != 0 ? row : -1;
        repaint();
    }
    const int fxRow = (! edge && row >= 0 && fxTagBounds (row).expanded (1.0f, 2.0f).contains (e.position)) ? row : -1;
    if (fxRow != fxHoverRow)
    {
        fxHoverRow = fxRow;
        setMouseCursor (fxRow >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    const bool arm = ! edge && row >= 0 && e.position.x >= (float) (2 * kMSWidth) && e.position.x < (float) kLead;
    if (arm != overArm || (arm && row != armHover))
    {
        overArm = arm;
        armHover = arm ? row : -1;
        setMouseCursor ((arm || ms != 0 || fxRow >= 0) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
    if (row != hoverRow)
    {
        hoverRow = row;
        if (onHover) onHover (row);
        preListen (row);
        repaint();
    }
}

void RowList::mouseDrag (const juce::MouseEvent& e)
{
    if (draggingEdge && onWidthDrag) onWidthDrag (dragStartWidth + e.getDistanceFromDragStartX());
}

void RowList::mouseUp (const juce::MouseEvent&)
{
    if (draggingEdge)
    {
        draggingEdge = false;
        if (onWidthDragEnd) onWidthDragEnd();
        repaint();
    }
}

void RowList::mouseExit (const juce::MouseEvent&)
{
    if (draggingEdge) return;
    overEdge = false;
    overArm = false;
    armHover = -1;
    msHover = 0; msHoverRow = -1;
    fxHoverRow = -1;
    setMouseCursor (juce::MouseCursor::NormalCursor);
    hoverRow = -1;
    if (onHover) onHover (-1);
    repaint();
}
