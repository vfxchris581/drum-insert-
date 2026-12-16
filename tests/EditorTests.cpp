// Phase 4: drum map, document edit operations, undo/redo, instrument recognition.

#include "core/DrumDocument.h"
#include "core/InstrumentMap.h"
#include "editor/EditorModel.h"
#include "host/InstrumentRecognizer.h"
#include <juce_events/juce_events.h>

using namespace di;

class DrumMapTests final : public juce::UnitTest
{
public:
    DrumMapTests() : juce::UnitTest ("Drum map and kit-piece recognition", "editor") {}

    void runTest() override
    {
        beginTest ("General MIDI kit uses the GM Level 1 notes");
        {
            const auto map = DrumMap::generalMidiKit();
            auto noteOf = [&] (DrumRole r) { for (auto& l : map.getLanes()) if (l.role == r) return l.note; return -1; };
            expectEquals (noteOf (DrumRole::kick), 36);
            expectEquals (noteOf (DrumRole::snare), 38);
            expectEquals (noteOf (DrumRole::snareSideStick), 37);
            expectEquals (noteOf (DrumRole::hihatClosed), 42);
            expectEquals (noteOf (DrumRole::hihatPedal), 44);
            expectEquals (noteOf (DrumRole::hihatOpen), 46);
            expectEquals (noteOf (DrumRole::tom1), 50);
            expectEquals (noteOf (DrumRole::floorTom2), 41);
            expectEquals (noteOf (DrumRole::crash1), 49);
            expectEquals (noteOf (DrumRole::crash2), 57);
            expectEquals (noteOf (DrumRole::china), 52);
            expectEquals (noteOf (DrumRole::splash), 55);
            expectEquals (noteOf (DrumRole::ride), 51);
            expectEquals (noteOf (DrumRole::rideBell), 53);
            expectEquals (generalMidiDrumName (35), juce::String ("Acoustic Bass Drum"));
            expectEquals (generalMidiDrumName (81), juce::String ("Open Triangle"));
            expect (generalMidiDrumName (82).isEmpty());
        }

        beginTest ("Round trip and lane editing");
        {
            auto map = DrumMap::generalMidiKit();
            const auto uid = map.addLane ({ 0, "Stack", DrumCategory::cymbal, DrumRole::none, 2, 90 }, 1);
            expectEquals (map.indexOf (uid), 1);
            map.moveLane (uid, 5);
            expectEquals (map.indexOf (uid), 5);
            expect (DrumMap::fromValueTree (map.toValueTree()) == map);
            const auto added = map.addLane ({ 0, "Another", DrumCategory::other, DrumRole::none, 0, 1 });
            expect (added > uid, "uids are never reused");
        }

        beginTest ("Kit pieces are recognised from instrument sound names");
        {
            struct Case { const char* name; DrumRole role; };
            const Case cases[] = {
                { "Kick Open", DrumRole::kick }, { "Acoustic Bass Drum", DrumRole::kick }, { "BD 1", DrumRole::kick },
                { "Snare Center", DrumRole::snare }, { "Acoustic Snare", DrumRole::snare },
                { "Snare Rimshot", DrumRole::snareRimshot }, { "Snare Rim Shot", DrumRole::snareRimshot },
                { "Side Stick", DrumRole::snareSideStick }, { "Snare Sidestick", DrumRole::snareSideStick },
                { "Snare Flam", DrumRole::none }, { "Snare Roll", DrumRole::none }, { "Snare Edge", DrumRole::none },
                { "Hi-Hat Closed Tip", DrumRole::hihatClosed }, { "Closed Hi-Hat", DrumRole::hihatClosed },
                { "HiHat Tight", DrumRole::hihatClosed }, { "Hi-Hat Closed Edge", DrumRole::hihatClosed },
                { "Hi-Hat Open 1", DrumRole::hihatOpen }, { "Open Hi-Hat", DrumRole::hihatOpen },
                { "Pedal Hi-Hat", DrumRole::hihatPedal }, { "Hi-Hat Foot Closed", DrumRole::hihatPedal },
                { "Rack Tom 1", DrumRole::tom1 }, { "Tom 2", DrumRole::tom2 }, { "High Tom", DrumRole::tom1 },
                { "Hi-Mid Tom", DrumRole::tom2 }, { "Low-Mid Tom", DrumRole::tom3 }, { "Low Tom", DrumRole::tom4 },
                { "Floor Tom 1", DrumRole::floorTom1 }, { "Floor Tom 2", DrumRole::floorTom2 },
                { "High Floor Tom", DrumRole::floorTom1 }, { "Low Floor Tom", DrumRole::floorTom2 },
                { "Tom 1 Rim", DrumRole::none },
                { "Crash Cymbal 1", DrumRole::crash1 }, { "Crash 2 Edge", DrumRole::crash2 }, { "Crash 1 Choke", DrumRole::none },
                { "China", DrumRole::china }, { "Chinese Cymbal", DrumRole::china }, { "Splash Cymbal", DrumRole::splash },
                { "Ride Cymbal 1", DrumRole::ride }, { "Ride Bow", DrumRole::ride }, { "Ride Bell", DrumRole::rideBell },
                { "Ride Edge", DrumRole::none }, { "Cowbell", DrumRole::cowbell }, { "Tambourine", DrumRole::tambourine },
                { "Vibraslap", DrumRole::none }, { "", DrumRole::none },
            };

            for (const auto& c : cases)
                expect (inferDrumRole (c.name) == c.role,
                        juce::String (c.name) + " -> " + toString (inferDrumRole (c.name)) + ", expected " + toString (c.role));
        }

        beginTest ("Every GM drum name used by the kit maps back to its own lane role");
        {
            const auto kit = DrumMap::generalMidiKit();
            for (const auto& l : kit.getLanes())
            {
                const auto gmName = generalMidiDrumName (l.note);
                if (l.role == DrumRole::snareRimshot) continue; // 40 is "Electric Snare" in GM
                expect (inferDrumRole (gmName) == l.role || inferDrumRole (l.name) == l.role, l.name);
            }
        }
    }
};

//==============================================================================
class DocumentTests final : public juce::UnitTest
{
public:
    DocumentTests() : juce::UnitTest ("Drum document edit operations", "editor") {}

    void runTest() override
    {
        const auto map = DrumMap::generalMidiKit();
        const auto kick = map.getLanes()[0].uid, snare = map.getLanes()[1].uid;

        beginTest ("Add, duplicates and bounds");
        {
            DrumDocument d;
            const auto a = d.add ({ 0, kick, 0.0, 0.25, 100 });
            const auto b = d.add ({ 0, kick, 0.0, 0.25, 64 });     // same lane, same time: replaces a
            expect (a != 0 && b != 0);
            expectEquals ((int) d.getNotes().size(), 1);
            expectEquals (d.getNotes()[0].velocity, 64);
            expectEquals (d.add ({ 0, kick, 16.0, 0.25, 100 }), 0, "outside the loop");
            expect (d.add ({ 0, snare, 2.0, 0.0, 300 }) != 0);
            expectEquals (d.find (d.getNotes()[1].id)->velocity, 127);
            expect (d.find (d.getNotes()[1].id)->length >= DrumDocument::minLength);
        }

        beginTest ("Move wraps around the loop and changes lanes");
        {
            DrumDocument d;
            const auto id = d.add ({ 0, kick, 15.5, 0.25, 100 });
            auto moved = edit::move (d, map, { id }, 1.0, 1);
            expectEquals ((int) moved.size(), 1);
            const auto* n = d.find (*moved.begin());
            expect (n != nullptr);
            if (n != nullptr)
            {
                expectWithinAbsoluteError (n->start, 0.5, 1.0e-9);
                expectEquals (n->lane, snare);
            }
            moved = edit::move (d, map, moved, 0.0, -10);   // clamped at the first lane
            expectEquals (d.find (*moved.begin())->lane, kick);
        }

        beginTest ("Quantize strength and swing");
        {
            DrumDocument d;
            const auto a = d.add ({ 0, kick, 0.30, 0.1, 100 });   // nearest 1/16 line: 0.25 (index 1, odd)
            const auto b = d.add ({ 0, snare, 0.52, 0.1, 100 });  // nearest: 0.5 (index 2, even)
            auto ids = edit::quantize (d, { a, b }, 0.25, 1.0, 0.0);
            expectEquals ((int) ids.size(), 2);
            std::vector<double> starts;
            for (auto& n : d.getNotes()) starts.push_back (n.start);
            expectWithinAbsoluteError (starts[0], 0.25, 1.0e-9);
            expectWithinAbsoluteError (starts[1], 0.5, 1.0e-9);

            DrumDocument s;
            const auto c = s.add ({ 0, kick, 0.25, 0.1, 100 });
            edit::quantize (s, { c }, 0.25, 1.0, 1.0);            // full swing: odd line +half step
            expectWithinAbsoluteError (s.getNotes()[0].start, 0.375, 1.0e-9);

            DrumDocument h;
            const auto e = h.add ({ 0, kick, 0.20, 0.1, 100 });
            edit::quantize (h, { e }, 0.25, 0.5, 0.0);             // halfway
            expectWithinAbsoluteError (h.getNotes()[0].start, 0.225, 1.0e-9);
        }

        beginTest ("Copy, paste, duplicate, velocity, length");
        {
            DrumDocument d;
            const auto a = d.add ({ 0, kick, 1.0, 0.25, 100 });
            const auto b = d.add ({ 0, snare, 2.0, 0.25, 90 });
            const auto clip = edit::copy (d, { a, b });
            expectEquals ((int) clip.notes.size(), 2);
            expectWithinAbsoluteError (clip.span, 1.25, 1.0e-9);
            const auto pasted = edit::paste (d, clip, 8.0);
            expectEquals ((int) pasted.size(), 2);
            expectEquals ((int) d.getNotes().size(), 4);
            const auto dup = edit::duplicate (d, { a }, 4.0);
            expectEquals ((int) dup.size(), 1);
            expectWithinAbsoluteError (d.find (*dup.begin())->start, 5.0, 1.0e-9);
            edit::changeVelocity (d, { a, b }, 50);
            expectEquals (d.find (a)->velocity, 127);
            expectEquals (d.find (b)->velocity, 127);
            edit::setLength (d, { a }, 0.5);
            expectWithinAbsoluteError (d.find (a)->length, 0.5, 1.0e-9);
        }

        beginTest ("Loop length, doubling and time signature");
        {
            DrumDocument d;
            d.add ({ 0, kick, 0.0, 0.25, 100 });
            d.add ({ 0, snare, 13.0, 0.25, 100 });
            edit::setLoopLength (d, 32.0, true);
            expectEquals ((int) d.getNotes().size(), 4);
            expectEquals (d.getNumBars(), 8);
            d.setTimeSignature (7, 8);
            expectEquals (d.getNumBars(), 8);
            expectWithinAbsoluteError (d.getLength(), 8 * 3.5, 1.0e-9);
            d.setLength (4.0);
            expectEquals ((int) d.getNotes().size(), 1, "notes beyond the new end are removed");
        }

        beginTest ("Compile sends each lane to its slot and note, respecting mute and solo");
        {
            auto m = map;
            DrumDocument d;
            d.add ({ 0, kick, 0.0, 0.25, 110 });
            d.add ({ 0, snare, 1.0, 0.25, 90 });
            auto kickLane = *m.findLane (kick);
            kickLane.slot = 3;
            kickLane.note = 24;
            m.updateLane (kickLane);

            auto p = d.compile (m);
            expectEquals ((int) p.getNotes().size(), 2);
            expectEquals (p.getNotes()[0].slot, 3);
            expectEquals (p.getNotes()[0].note, 24);
            expectEquals (p.getNotes()[0].velocity, 110);

            kickLane.muted = true;
            m.updateLane (kickLane);
            expectEquals ((int) d.compile (m).getNotes().size(), 1);

            auto snareLane = *m.findLane (snare);
            snareLane.solo = true;
            m.updateLane (snareLane);
            kickLane.muted = false;
            m.updateLane (kickLane);
            const auto solo = d.compile (m);
            expectEquals ((int) solo.getNotes().size(), 1);
            expectEquals (solo.getNotes()[0].note, 38);
        }

        beginTest ("Document round trip and conversion from an old pattern");
        {
            DrumDocument d;
            d.setTimeSignature (6, 8);
            d.add ({ 0, kick, 0.5, 0.25, 100 });
            expect (DrumDocument::fromValueTree (d.toValueTree()) == d);

            Pattern p (8.0);
            p.setNotes ({ { 0.0, 0.25, 0, 36, 100 }, { 1.0, 0.25, 0, 77, 80 } });
            auto m = DrumMap::generalMidiKit();
            const auto before = m.getNumLanes();
            const auto converted = DrumDocument::fromPattern (p, m);
            expectEquals ((int) converted.getNotes().size(), 2);
            expectEquals (m.getNumLanes(), before + 1, "a lane is created for the unknown note 77");
            expect (converted.compile (m).getNotes() == p.getNotes());
        }
    }
};

//==============================================================================
class EditorModelTests final : public juce::UnitTest
{
public:
    EditorModelTests() : juce::UnitTest ("Editor model: undo, gestures, publishing", "editor") {}

    void runTest() override
    {
        Pattern published;
        int publishCount = 0;
        EditorModel model ([&] (const Pattern& p) { published = p; ++publishCount; });
        const auto kick = model.getMap().getLanes()[0].uid;

        beginTest ("Every edit is published to the engine at once");
        {
            int id = 0;
            model.perform ("Add", [&] (DrumDocument& d, DrumMap&) { id = d.add ({ 0, kick, 1.0, 0.25, 100 }); });
            expectEquals ((int) published.getNotes().size(), 1);
            expectEquals (published.getNotes()[0].note, 36);
            expect (model.canUndo());
            expectEquals (model.getUndoDescription(), juce::String ("Add"));
        }

        beginTest ("Undo and redo");
        {
            model.undo();
            expectEquals ((int) published.getNotes().size(), 0);
            model.redo();
            expectEquals ((int) published.getNotes().size(), 1);
        }

        beginTest ("A mouse gesture with many previews is one undo step");
        {
            const auto before = model.copyDocument();
            for (int i = 1; i <= 10; ++i)
            {
                auto d = before;
                edit::setVelocity (d, edit::allNotes (d), 100 - i);
                model.preview (d);
            }
            expectEquals (published.getNotes()[0].velocity, 90, "previews are heard immediately");
            model.commitGesture ("Velocity", before);
            model.undo();
            expectEquals (published.getNotes()[0].velocity, 100);
            model.redo();
            expectEquals (published.getNotes()[0].velocity, 90);
        }

        beginTest ("Selection, copy/paste, duplicate, delete");
        {
            model.selectAll();
            expectEquals ((int) model.getSelection().size(), 1);
            model.copySelection();
            model.pasteAt (4.0);
            expectEquals ((int) model.getDocument().getNotes().size(), 2);
            expectEquals ((int) model.getSelection().size(), 1, "pasted notes become the selection");
            model.duplicateSelection();
            expectEquals ((int) model.getDocument().getNotes().size(), 3);
            model.deleteSelection();
            expectEquals ((int) model.getDocument().getNotes().size(), 2);
            expect (model.getSelection().empty());
        }

        beginTest ("No-op edits do not create undo steps");
        {
            const auto desc = model.getUndoDescription();
            model.perform ("Nothing", [] (DrumDocument&, DrumMap&) {});
            expectEquals (model.getUndoDescription(), desc);
        }

        beginTest ("Saving and restoring the editor");
        {
            const auto tree = model.toValueTree();
            EditorModel other ([] (const Pattern&) {});
            other.restoreFromValueTree (tree);
            expect (other.getDocument() == model.getDocument());
            expect (other.getMap() == model.getMap());
        }

        beginTest ("Importing a pattern creates lanes and is undoable");
        {
            Pattern p (4.0);
            p.setNotes ({ { 0.0, 0.25, 1, 36, 100 }, { 0.5, 0.25, 1, 38, 100 } });
            const auto lanesBefore = model.getMap().getNumLanes();
            model.importPattern (p, "Import");
            expectEquals ((int) model.getDocument().getNotes().size(), 2);
            expectEquals (model.getMap().getNumLanes(), lanesBefore + 2, "slot 2 notes need their own lanes");
            model.undo();
            expectEquals (model.getMap().getNumLanes(), lanesBefore);
        }
    }
};

//==============================================================================
class InstrumentMapTests final : public juce::UnitTest
{
public:
    InstrumentMapTests() : juce::UnitTest ("Instrument maps", "editor") {}

    void runTest() override
    {
        beginTest ("Lanes on a slot follow the instrument's notes for their kit piece");
        {
            auto map = DrumMap::generalMidiKit();
            auto lane = map.getLanes()[1];   // snare
            lane.slot = 1;
            map.updateLane (lane);

            InstrumentMap inst;
            inst.entries = { { 24, "Kick Open", DrumRole::kick }, { 26, "Snare Center", DrumRole::snare } };
            const auto report = applyInstrumentMap (map, 0, inst);

            expectEquals (map.getLanes()[0].note, 24);
            expectEquals (map.getLanes()[1].note, 38, "the snare lane is on slot 2 and is left alone");
            expectEquals (report.lanesRemapped, 1);
            expect (report.unmatchedLanes.contains ("Hi-Hat Closed"));
        }

        beginTest ("User maps are saved per instrument and loaded back");
        {
            juce::TemporaryFile tempDir;
            const auto folder = tempDir.getFile();
            folder.createDirectory();
            InstrumentRecognizer recognizer (folder);

            juce::PluginDescription d;
            d.name = "Superior Drummer 3";
            d.manufacturerName = "Toontrack";
            d.pluginFormatName = "VST3";
            const auto key = InstrumentRecognizer::keyFor (d);
            expectEquals (key, juce::String ("toontrack-superior-drummer-3"));
            d.pluginFormatName = "AudioUnit";
            expectEquals (InstrumentRecognizer::keyFor (d), key, "VST3 and AU versions share one map");

            auto map = DrumMap::generalMidiKit();
            auto kick = map.getLanes()[0];
            kick.note = 35;
            map.updateLane (kick);
            expect (recognizer.saveUserMap (key, InstrumentMap::fromLanes (map, 0, "SD3")));
            const auto loaded = recognizer.loadUserMap (key);
            expect (loaded.has_value());
            if (loaded)
                expectEquals (loaded->noteFor (DrumRole::kick), 35);
            expect (recognizer.deleteUserMap (key));
            expect (! recognizer.loadUserMap (key).has_value());
            folder.deleteRecursively();
        }
    }
};

static DrumMapTests drumMapTests;
static DocumentTests documentTests;
static EditorModelTests editorModelTests;
static InstrumentMapTests instrumentMapTests;
