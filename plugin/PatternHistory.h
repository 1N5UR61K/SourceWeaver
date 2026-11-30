#pragma once
#include "source/Engine.h"

#include <deque>

/** Undo/redo for the pattern (message thread only). Each entry is a full snapshot taken
    before an edit, so undo works the same while playing. */
class PatternHistory
{
public:
    explicit PatternHistory (src::Pattern& p) : pattern (&p) {}

    /** Switch to another pattern: its history starts empty. */
    void setPattern (src::Pattern& p) { pattern = &p; clearHistory(); }

    static constexpr size_t kMaxSteps = 300;

    /** Call before an edit, then commit() after it. Unchanged edits leave no history. */
    void begin()  { pending = pattern->capture(); hasPending = true; }
    void commit()
    {
        if (! hasPending) return;
        hasPending = false;
        if (pattern->capture() == pending) return;
        undoStack.push_back (pending);
        if (undoStack.size() > kMaxSteps) undoStack.pop_front();
        redoStack.clear();
    }

    /** Adds a ready-made "before" snapshot (for changes made outside begin/commit, e.g. MIDI recording). */
    void pushUndo (const src::Pattern::State& before)
    {
        if (pattern->capture() == before) return;
        undoStack.push_back (before);
        if (undoStack.size() > kMaxSteps) undoStack.pop_front();
        redoStack.clear();
    }
    bool isEditing() const { return hasPending; }

    bool canUndo() const { return ! undoStack.empty(); }
    bool canRedo() const { return ! redoStack.empty(); }

    bool undo()
    {
        if (! canUndo()) return false;
        redoStack.push_back (pattern->capture());
        pattern->restore (undoStack.back());
        undoStack.pop_back();
        return true;
    }

    bool redo()
    {
        if (! canRedo()) return false;
        undoStack.push_back (pattern->capture());
        pattern->restore (redoStack.back());
        redoStack.pop_back();
        return true;
    }

    void clearHistory() { undoStack.clear(); redoStack.clear(); hasPending = false; }

private:
    src::Pattern* pattern;
    std::deque<src::Pattern::State> undoStack, redoStack;
    src::Pattern::State pending;
    bool hasPending = false;
};
