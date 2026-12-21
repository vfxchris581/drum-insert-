#pragma once

#include "../plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace di
{

/*  The main editing surface. Two views of the same notes:

      Drum grid  - one row per editor lane (kick, snare, hats...), works as a step sequencer:
                   click an empty cell to add a hit, right/double-click a hit to remove it.
      Piano roll - one row per MIDI note (0..127) of one slot; notes on new keys get a lane
                   automatically.

    Mouse: click empty = add; drag empty = select box; drag note = move (Alt = copy);
           drag note's right edge = length; Ctrl/Cmd-click = add to selection.
    Velocity lane (bottom): click or drag across stems to set velocities.
    Keys: Delete, Ctrl/Cmd+A/C/X/V/D/Z/Y (Shift+Cmd+Z), Q quantize, arrows nudge/move,
          Alt+Up/Down velocity, +/- zoom. */
class DrumGridComponent final : public juce::Component,
                                private juce::ChangeListener,
                                private juce::Timer,
                                private juce::ScrollBar::Listener
{
public:
    explicit DrumGridComponent (DrumInsertProcessor&);
    ~DrumGridComponent() override;

    enum class ViewMode { drumGrid, pianoRoll };

    void setViewMode (ViewMode);
    ViewMode getViewMode() const noexcept { return mode; }
    void setPianoSlot (int slot);
    int getPianoSlot() const noexcept { return pianoSlot; }

    void setGrid (double ppq)              { grid = juce::jmax (1.0 / 64.0, ppq); repaint(); }
    double getGrid() const noexcept        { return grid; }
    void setSnap (bool shouldSnap)         { snap = shouldSnap; }
    bool getSnap() const noexcept          { return snap; }
    void setDefaultVelocity (int v)        { defaultVelocity = juce::jlimit (1, 127, v); }
    int getDefaultVelocity() const noexcept { return defaultVelocity; }
    void zoomBy (float factor);

    // --- commands (toolbar and keyboard) -------------------------------------------------
    void quantize (double strength, double swing);   // selection, or everything if none
    void copy();
    void cut();
    void paste();                                    // at the edit cursor
    void duplicate();
    void deleteSelected();
    void selectAll();
    void undo();
    void redo();
    void nudge (int gridSteps, int rows);

    // --- geometry (public for tests) -------------------------------------------------------
    struct Row
    {
        int laneUid = 0;            // 0: piano-roll key without a lane yet
        int slot = 0;
        int note = 0;
        juce::String name;
        DrumCategory category = DrumCategory::other;
        bool muted = false, solo = false;
    };

    const std::vector<Row>& getRows() const noexcept { return rows; }
    juce::Rectangle<int> getGridArea() const;
    juce::Rectangle<int> getVelocityArea() const;
    float ppqToX (double ppq) const;
    double xToPpq (float x) const;
    int yToRow (float y) const;
    float rowToY (int row) const;
    int rowOf (const DrumNote&, const DrumMap&) const;
    double snapDown (double ppq) const;
    double snapNearest (double ppq) const;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    static constexpr int headerWidth = 200, rulerHeight = 24, velocityHeight = 96, scrollBarSize = 12;

private:
    enum class Gesture { none, move, copyMove, resize, select, velocity, addPending };

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double) override;

    void rebuildRows();
    void updateScrollBars();
    int rowHeight() const noexcept { return mode == ViewMode::drumGrid ? 24 : 14; }
    int ensureLaneForRow (DrumMap&, int row) const;
    juce::String nameForSlotNote (int slot, int note) const;
    int noteAtPoint (juce::Point<float>, bool& onRightEdge) const;
    NoteIds notesInBox (juce::Rectangle<float>) const;
    NoteIds velocityTargets() const;

    void showLaneMenu (int row);
    void showGridMenu (juce::Point<float>);
    void paintRuler (juce::Graphics&);
    void paintHeaders (juce::Graphics&);
    void paintGrid (juce::Graphics&);
    void paintNotes (juce::Graphics&);
    void paintVelocity (juce::Graphics&);
    void paintPlayhead (juce::Graphics&);
    juce::Colour colourFor (DrumCategory) const;

    DrumInsertProcessor& processor;
    EditorModel& model;

    ViewMode mode = ViewMode::drumGrid;
    int pianoSlot = 0;
    std::vector<Row> rows;
    std::unordered_map<int, int> rowOfLane;     // drum mode: lane uid -> row

    double grid = 0.25;                          // 1/16
    bool snap = true;
    int defaultVelocity = 100;
    float pixelsPerBeat = 96.0f;
    double scrollPpq = 0.0;
    float scrollY = 0.0f;
    double cursorPpq = 0.0;                      // paste position

    juce::ScrollBar hScroll { false }, vScroll { true };

    // gesture state
    Gesture gesture = Gesture::none;
    DrumDocument gestureDoc;
    DrumMap gestureMap;
    NoteIds gestureIds;
    int anchorId = 0;
    double anchorStart = 0.0, anchorLength = 0.0;
    double downPpq = 0.0;
    int downRow = 0;
    int lastAuditionRow = -1;
    void auditionRow (int row, int velocity);
    juce::Point<float> downPos, lastVelocityPos;
    juce::Rectangle<float> selectBox;
    bool dragged = false;

    double lastPlayheadPpq = -1.0;
};

} // namespace di
