#include "EditorModel.h"

namespace di
{

class EditorModel::SnapshotAction final : public juce::UndoableAction
{
public:
    SnapshotAction (EditorModel& m, DrumDocument beforeDoc, DrumMap beforeMap, DrumDocument afterDoc, DrumMap afterMap)
        : model (m), docBefore (std::move (beforeDoc)), mapBefore (std::move (beforeMap)),
          docAfter (std::move (afterDoc)), mapAfter (std::move (afterMap))
    {
    }

    bool perform() override { model.setState (docAfter, mapAfter); return true; }
    bool undo() override    { model.setState (docBefore, mapBefore); return true; }
    int getSizeInUnits() override { return 1; }

private:
    EditorModel& model;
    DrumDocument docBefore;
    DrumMap mapBefore;
    DrumDocument docAfter;
    DrumMap mapAfter;
};

EditorModel::EditorModel (Publisher p) : publisher (std::move (p))
{
    map = DrumMap::generalMidiKit();
}

DrumDocument EditorModel::copyDocument() const
{
    const juce::ScopedLock sl (lock);
    return document;
}

DrumMap EditorModel::copyMap() const
{
    const juce::ScopedLock sl (lock);
    return map;
}

void EditorModel::setState (const DrumDocument& d, const DrumMap& m)
{
    {
        const juce::ScopedLock sl (lock);
        document = d;
        map = m;
    }

    pruneSelection();
    publish();
    sendChangeMessage();
}

void EditorModel::publish()
{
    Pattern compiled;
    {
        const juce::ScopedLock sl (lock);
        compiled = compileHumanized (document, map, humanize, playbackBpm);
    }

    if (publisher)
        publisher (compiled);
}

void EditorModel::setPlaybackHumanize (const HumanizeSettings& h, double bpm)
{
    {
        const juce::ScopedLock sl (lock);
        const bool bpmMatters = h.amount > 0.0 && std::abs (bpm - playbackBpm) > playbackBpm * 0.005;
        if (h == humanize && ! bpmMatters)
            return;
        humanize = h;
        if (bpm > 0.0) playbackBpm = bpm;
    }
    publish();
}

HumanizeSettings EditorModel::getPlaybackHumanize() const
{
    const juce::ScopedLock sl (lock);
    return humanize;
}

double EditorModel::getPlaybackBpm() const
{
    const juce::ScopedLock sl (lock);
    return playbackBpm;
}

void EditorModel::perform (const juce::String& name, const std::function<void (DrumDocument&, DrumMap&)>& change)
{
    auto newDoc = copyDocument();
    auto newMap = copyMap();
    const auto oldDoc = newDoc;
    const auto oldMap = newMap;

    change (newDoc, newMap);

    if (newDoc == oldDoc && newMap == oldMap)
        return;

    undoManager.beginNewTransaction (name);
    undoManager.perform (new SnapshotAction (*this, oldDoc, oldMap, newDoc, newMap), name);
}

void EditorModel::preview (const DrumDocument& d)
{
    {
        const juce::ScopedLock sl (lock);
        document = d;
    }
    publish();
    sendChangeMessage();
}

void EditorModel::preview (const DrumDocument& d, const DrumMap& m)
{
    {
        const juce::ScopedLock sl (lock);
        document = d;
        map = m;
    }
    publish();
    sendChangeMessage();
}

void EditorModel::commitGesture (const juce::String& name, const DrumDocument& before)
{
    commitGesture (name, before, copyMap());
}

void EditorModel::commitGesture (const juce::String& name, const DrumDocument& before, const DrumMap& beforeMap)
{
    const auto after = copyDocument();
    const auto afterMap = copyMap();
    if (after == before && afterMap == beforeMap)
        return;

    undoManager.beginNewTransaction (name);
    // The current state already is `after`; perform() just re-applies it.
    undoManager.perform (new SnapshotAction (*this, before, beforeMap, after, afterMap), name);
}

bool EditorModel::undo()
{
    const auto ok = undoManager.undo();
    sendChangeMessage();
    return ok;
}

bool EditorModel::redo()
{
    const auto ok = undoManager.redo();
    sendChangeMessage();
    return ok;
}

void EditorModel::setSelection (NoteIds ids)
{
    selection = std::move (ids);
    pruneSelection();
    sendChangeMessage();
}

void EditorModel::pruneSelection()
{
    const juce::ScopedLock sl (lock);
    for (auto it = selection.begin(); it != selection.end();)
        it = document.find (*it) == nullptr ? selection.erase (it) : std::next (it);
}

void EditorModel::copySelection()
{
    const juce::ScopedLock sl (lock);
    clipboard = edit::copy (document, selection);
}

void EditorModel::cutSelection()
{
    copySelection();
    deleteSelection();
}

void EditorModel::pasteAt (double ppq)
{
    if (clipboard.isEmpty())
        return;

    NoteIds created;
    perform ("Paste", [&] (DrumDocument& d, DrumMap&) { created = edit::paste (d, clipboard, ppq); });
    setSelection (created);
}

void EditorModel::deleteSelection()
{
    if (selection.empty())
        return;

    const auto ids = selection;
    perform ("Delete notes", [&] (DrumDocument& d, DrumMap&) { d.remove (ids); });
    clearSelection();
}

void EditorModel::duplicateSelection()
{
    if (selection.empty())
        return;

    const auto clip = [&]
    {
        const juce::ScopedLock sl (lock);
        return edit::copy (document, selection);
    }();

    double first = std::numeric_limits<double>::max();
    {
        const juce::ScopedLock sl (lock);
        for (auto id : selection)
            if (const auto* n = document.find (id))
                first = juce::jmin (first, n->start);
    }

    // Place the copy right after the selection, rounded up to whole beats.
    const auto offset = juce::jmax (1.0, std::ceil (clip.span - 1.0e-9));
    NoteIds created;
    perform ("Duplicate", [&] (DrumDocument& d, DrumMap&) { created = edit::paste (d, clip, first + offset); });
    setSelection (created);
}

void EditorModel::selectAll()
{
    const juce::ScopedLock sl (lock);
    selection = edit::allNotes (document);
    sendChangeMessage();
}

juce::ValueTree EditorModel::toValueTree() const
{
    const juce::ScopedLock sl (lock);
    juce::ValueTree tree ("DRUMEDITOR");
    tree.appendChild (map.toValueTree(), nullptr);
    tree.appendChild (document.toValueTree(), nullptr);
    return tree;
}

void EditorModel::restore (const DrumDocument& d, const DrumMap& m)
{
    {
        const juce::ScopedLock sl (lock);
        document = d;
        map = m;
    }

    publish();

    // Undo history and selection belong to the message thread.
    auto clearUi = [this]
    {
        undoManager.clearUndoHistory();
        selection.clear();
        sendChangeMessage();
    };

    if (juce::MessageManager::existsAndIsCurrentThread())
    {
        clearUi();
    }
    else
    {
        std::weak_ptr<bool> weak = alive;
        juce::MessageManager::callAsync ([weak, clearUi] { if (! weak.expired()) clearUi(); });
    }
}

void EditorModel::restoreFromValueTree (const juce::ValueTree& tree)
{
    auto m = DrumMap::fromValueTree (tree.getChildWithName ("DRUMMAP"));
    auto d = DrumDocument::fromValueTree (tree.getChildWithName ("DRUMDOC"));
    restore (d, m);
}

void EditorModel::importPattern (const Pattern& pattern, const juce::String& name)
{
    perform (name, [&] (DrumDocument& d, DrumMap& m)
    {
        const auto num = d.getNumerator(), den = d.getDenominator();
        d = DrumDocument::fromPattern (pattern, m);
        d.setTimeSignature (num, den);
        d.setLength (pattern.getLengthPpq());
    });
    clearSelection();
}

} // namespace di
