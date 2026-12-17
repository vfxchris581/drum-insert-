#pragma once

#include "../core/DrumDocument.h"
#include "../core/Humanizer.h"
#include <juce_data_structures/juce_data_structures.h>
#include <juce_events/juce_events.h>

namespace di
{

/*  The drum editor's state: document (notes), drum map (lanes -> slot/note), selection,
    clipboard and undo history. Every change is compiled to a Pattern and published to the
    audio engine at once, so edits are heard while the DAW keeps playing.

    Edits come from the message thread. getState()/restore may come from the DAW's thread,
    so the document and map are guarded by a lock (never touched by the audio thread). */
class EditorModel : public juce::ChangeBroadcaster
{
public:
    using Publisher = std::function<void (const Pattern&)>;

    explicit EditorModel (Publisher);

    // --- read (message thread; copies are safe from any thread) --------------------------
    const DrumDocument& getDocument() const noexcept { return document; }
    const DrumMap& getMap() const noexcept { return map; }
    DrumDocument copyDocument() const;
    DrumMap copyMap() const;

    // --- undoable edits (message thread) -----------------------------------------------
    /** Applies `change` as one undo step named `name`. */
    void perform (const juce::String& name, const std::function<void (DrumDocument&, DrumMap&)>& change);

    /** For mouse drags: show/hear intermediate states without creating undo steps... */
    void preview (const DrumDocument&);
    void preview (const DrumDocument&, const DrumMap&);
    /** ...then record the whole gesture as one undo step from `before` to the current state. */
    void commitGesture (const juce::String& name, const DrumDocument& before);
    void commitGesture (const juce::String& name, const DrumDocument& before, const DrumMap& beforeMap);

    bool undo();
    bool redo();
    bool canUndo() const { return undoManager.canUndo(); }
    bool canRedo() const { return undoManager.canRedo(); }
    juce::String getUndoDescription() const { return undoManager.getUndoDescription(); }
    juce::String getRedoDescription() const { return undoManager.getRedoDescription(); }

    // --- selection & clipboard (not undoable) -----------------------------------------
    const NoteIds& getSelection() const noexcept { return selection; }
    void setSelection (NoteIds);
    void clearSelection() { setSelection ({}); }
    const edit::Clipboard& getClipboard() const noexcept { return clipboard; }
    void copySelection();
    void cutSelection();
    void pasteAt (double ppq);
    void deleteSelection();
    void duplicateSelection();          // right after the selection
    void selectAll();

    // --- persistence --------------------------------------------------------------------
    juce::ValueTree toValueTree() const;
    /** Replaces everything (not undoable; clears history). Safe from any thread. */
    void restore (const DrumDocument&, const DrumMap&);
    void restoreFromValueTree (const juce::ValueTree&);

    /** Imports a MIDI-derived pattern as an undoable step. */
    void importPattern (const Pattern&, const juce::String& name);

    /** Recompiles and republishes (e.g. after the engine was re-created). */
    void publish();

    /** Humanization applied at playback (the stored notes stay as edited). Republishes
        only when something changed. Any thread except the audio thread. */
    void setPlaybackHumanize (const HumanizeSettings&, double bpm);
    HumanizeSettings getPlaybackHumanize() const;
    double getPlaybackBpm() const;

    static constexpr int maxUndoSteps = 300;

private:
    class SnapshotAction;
    void setState (const DrumDocument&, const DrumMap&);
    void pruneSelection();

    Publisher publisher;
    mutable juce::CriticalSection lock;
    DrumDocument document;
    DrumMap map;
    HumanizeSettings humanize;          // amount 0 by default: exact grid playback
    double playbackBpm = 120.0;
    juce::UndoManager undoManager { 0, maxUndoSteps };
    NoteIds selection;
    edit::Clipboard clipboard;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

public:
    ~EditorModel() override { *alive = false; }
};

} // namespace di
