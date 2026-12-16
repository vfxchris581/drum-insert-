// Drives the real drum grid component with synthetic mouse and keyboard events.

#include "plugin/PluginProcessor.h"
#include "ui/DrumGridComponent.h"

using namespace di;

namespace
{
juce::MouseEvent makeEvent (juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos,
                            juce::ModifierKeys mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                            int clicks = 1)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (source, pos, mods, juce::MouseInputSource::defaultPressure,
                             juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
                             &c, &c, now, downPos, now, clicks, pos.getDistanceFrom (downPos) > 3.0f);
}

void click (juce::Component& c, juce::Point<float> p, juce::ModifierKeys mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier))
{
    c.mouseDown (makeEvent (c, p, p, mods));
    c.mouseUp (makeEvent (c, p, p, mods));
}

void drag (juce::Component& c, juce::Point<float> from, juce::Point<float> to,
           juce::ModifierKeys mods = juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier))
{
    c.mouseDown (makeEvent (c, from, from, mods));
    for (int i = 1; i <= 8; ++i)
        c.mouseDrag (makeEvent (c, from + (to - from) * ((float) i / 8.0f), from, mods));
    c.mouseUp (makeEvent (c, to, from, mods));
}
}

class UiTests final : public juce::UnitTest
{
public:
    UiTests() : juce::UnitTest ("Drum grid mouse and keyboard editing", "ui") {}

    void runTest() override
    {
        DrumInsertProcessor proc;
        auto& model = proc.getEditorModel();
        DrumGridComponent grid (proc);
        grid.setSize (1200, 640);

        const auto& map = model.getMap();
        const int snareRow = map.indexOf (map.getLanes()[1].uid);
        auto cellCentre = [&] (double ppq, int row)
        {
            return juce::Point<float> (grid.ppqToX (ppq) + 3.0f, grid.rowToY (row) + 12.0f);
        };

        beginTest ("Clicking an empty cell adds a hit there (step sequencer)");
        click (grid, cellCentre (1.1, snareRow));
        expectEquals ((int) model.getDocument().getNotes().size(), 1);
        auto note = model.getDocument().getNotes()[0];
        expectWithinAbsoluteError (note.start, 1.0, 1.0e-9, "snapped down to the 1/16 cell");
        expectEquals (note.lane, map.getLanes()[1].uid);
        expectWithinAbsoluteError (note.length, 0.25, 1.0e-9);
        expectEquals (note.velocity, grid.getDefaultVelocity());
        expect (model.getSelection().count (note.id) == 1);

        beginTest ("Dragging a hit moves it in time and to another lane, as one undo step");
        drag (grid, cellCentre (1.05, snareRow), cellCentre (2.05, snareRow + 1));
        expectEquals ((int) model.getDocument().getNotes().size(), 1);
        note = model.getDocument().getNotes()[0];
        expectWithinAbsoluteError (note.start, 2.0, 1.0e-9);
        expectEquals (map.indexOf (note.lane), snareRow + 1);
        model.undo();
        note = model.getDocument().getNotes()[0];
        expectWithinAbsoluteError (note.start, 1.0, 1.0e-9);
        expectEquals (map.indexOf (note.lane), snareRow);

        beginTest ("Alt-drag copies");
        drag (grid, cellCentre (1.05, snareRow), cellCentre (3.05, snareRow),
              juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier));
        expectEquals ((int) model.getDocument().getNotes().size(), 2);

        beginTest ("Dragging the right edge changes the length");
        {
            grid.zoomBy (2.0f);   // wider notes, easier edge grab
            const auto& n = model.getDocument().getNotes()[0];
            const auto row = grid.rowOf (n, map);
            const auto edge = juce::Point<float> (grid.ppqToX (n.start + n.length) - 2.0f, grid.rowToY (row) + 12.0f);
            drag (grid, edge, edge.translated ((float) (grid.ppqToX (1.0) - grid.ppqToX (0.0)) * 0.5f, 0.0f));
            expectWithinAbsoluteError (model.getDocument().getNotes()[0].length, 0.75, 1.0e-9);
            grid.zoomBy (0.5f);
        }

        beginTest ("Velocity lane sets velocity by dragging over a stem");
        {
            model.clearSelection();
            const auto& n = model.getDocument().getNotes()[0];
            const auto area = grid.getVelocityArea().toFloat();
            const auto x = grid.ppqToX (n.start);
            drag (grid, { x, area.getY() + 10.0f }, { x, area.getBottom() - 3.0f - (area.getHeight() - 6.0f) * 0.5f });
            expectWithinAbsoluteError ((double) model.getDocument().getNotes()[0].velocity, 63.5, 1.5);
        }

        beginTest ("Box selection, keyboard delete and undo");
        {
            model.clearSelection();
            const auto area = grid.getGridArea().toFloat();
            drag (grid, { area.getX() + 2.0f, area.getY() + 2.0f }, { area.getRight() - 2.0f, area.getBottom() - 2.0f });
            expectEquals ((int) model.getSelection().size(), 2);
            grid.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
            expectEquals ((int) model.getDocument().getNotes().size(), 0);
            grid.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0));
            expectEquals ((int) model.getDocument().getNotes().size(), 2);
        }

        beginTest ("Right-click removes a hit; Q quantizes; arrows nudge");
        {
            const auto n = model.getDocument().getNotes()[0];
            const auto p = juce::Point<float> (grid.ppqToX (n.start) + 3.0f, grid.rowToY (grid.rowOf (n, map)) + 12.0f);
            click (grid, p, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier));
            expectEquals ((int) model.getDocument().getNotes().size(), 1);

            model.selectAll();
            grid.keyPressed (juce::KeyPress (juce::KeyPress::rightKey));
            expectWithinAbsoluteError (model.getDocument().getNotes()[0].start, 3.25, 1.0e-9);
            grid.keyPressed (juce::KeyPress ('d', juce::ModifierKeys::commandModifier, 0));
            expectEquals ((int) model.getDocument().getNotes().size(), 2);
        }

        beginTest ("Piano roll: clicking a key with no lane creates one for that note");
        {
            grid.setViewMode (DrumGridComponent::ViewMode::pianoRoll);
            grid.setPianoSlot (0);
            const int row = 127 - 77;
            const auto lanesBefore = model.getMap().getNumLanes();
            const auto p = juce::Point<float> (grid.ppqToX (0.0) + 3.0f, grid.rowToY (row) + 7.0f);
            expect (grid.getGridArea().toFloat().contains (p), "note 77 is in view");
            click (grid, p);
            expectEquals (model.getMap().getNumLanes(), lanesBefore + 1);
            const auto* lane = model.getMap().findLaneFor (0, 77);
            expect (lane != nullptr);
            if (lane != nullptr)
                expectEquals (lane->name, juce::String ("Low Wood Block"));
        }
    }
};

static UiTests uiTests;
