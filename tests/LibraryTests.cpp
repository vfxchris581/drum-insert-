// Phase 7: library (grooves, presets, drum maps), MIDI export, drag/drop handling.

#include "core/MidiExport.h"
#include "core/MidiFileImport.h"
#include "library/Library.h"
#include "plugin/PluginProcessor.h"

using namespace di;

namespace
{
struct TempFolder
{
    juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("DrumInsertTests-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    TempFolder() { dir.createDirectory(); }
    ~TempFolder() { dir.deleteRecursively(); }
};

int laneFor (const DrumMap& m, DrumRole r)
{
    for (const auto& l : m.getLanes()) if (l.role == r) return l.uid;
    return 0;
}

void setLaneNote (DrumMap& m, DrumRole r, int note, int slot = 0)
{
    for (auto l : m.getLanes())
        if (l.role == r) { l.note = note; l.slot = slot; m.updateLane (l); }
}
}

class LibraryTests final : public juce::UnitTest
{
public:
    LibraryTests() : juce::UnitTest ("Library, presets and MIDI export", "library") {}

    void runTest() override
    {
        beginTest ("Library items: save, list, load, rename, delete");
        {
            TempFolder tmp;
            Library lib (tmp.dir);
            juce::ValueTree content ("THING");
            content.setProperty ("x", 42, nullptr);

            expect (lib.save (LibraryKind::groove, "Blast A", "detail", content).wasOk());
            expect (lib.save (LibraryKind::groove, "blast b/../evil", "detail", content).wasOk(), "names are made file-safe");
            expect (lib.save (LibraryKind::preset, "P", "", content).wasOk());
            expect (lib.save (LibraryKind::groove, "  ", "", content).failed(), "empty names refused");

            auto grooves = lib.list (LibraryKind::groove);
            expectEquals (grooves.size(), 2);
            expectEquals (grooves[0].name, juce::String ("Blast A"));
            expect (grooves[1].file.getParentDirectory() == lib.getFolder (LibraryKind::groove), "stays inside the library folder");
            expectEquals (lib.list (LibraryKind::preset).size(), 1);
            expectEquals (lib.list (LibraryKind::drumMap).size(), 0);

            auto loaded = lib.load (grooves[0].file);
            expect (loaded.has_value() && (int) loaded->getProperty ("x") == 42);
            expect (lib.kindOf (grooves[0].file) == LibraryKind::groove);

            expect (lib.rename (grooves[0].file, "Blast Renamed").wasOk());
            expect (lib.exists (LibraryKind::groove, "Blast Renamed"));
            expect (! lib.exists (LibraryKind::groove, "Blast A"));
            expect (lib.rename (lib.list (LibraryKind::groove)[0].file, lib.list (LibraryKind::groove)[1].name).failed(),
                    "renaming onto an existing item is refused");

            expect (lib.remove (lib.list (LibraryKind::groove)[0].file));
            expectEquals (lib.list (LibraryKind::groove).size(), 1);

            const auto junk = tmp.dir.getChildFile ("junk.digroove");
            junk.replaceWithText ("not xml");
            expect (! lib.load (junk).has_value());
            expect (! lib.kindOf (junk).has_value());
        }

        beginTest ("Grooves: keep my drum map (instrument mappings) or take the groove's map");
        {
            TempFolder tmp;
            DrumInsertProcessor a, b;
            a.setLibrary (std::make_unique<Library> (tmp.dir));
            b.setLibrary (std::make_unique<Library> (tmp.dir));

            a.getEditorModel().perform ("setup", [] (DrumDocument& d, DrumMap& m)
            {
                setLaneNote (m, DrumRole::kick, 24);
                d.setTimeSignature (7, 8);
                d.add ({ 0, laneFor (m, DrumRole::kick), 0.0, 0.25, 110 });
                d.add ({ 0, laneFor (m, DrumRole::snare), 1.5, 0.25, 120 });
            });
            expect (a.saveGroove ("Odd one").wasOk());
            expect (a.saveGroove ("").failed());

            // B has its own instrument mapping (e.g. SD3 kick on 99, slot 2).
            b.getEditorModel().perform ("mine", [] (DrumDocument&, DrumMap& m) { setLaneNote (m, DrumRole::kick, 99, 1); });
            const auto file = b.getLibrary().list (LibraryKind::groove)[0].file;

            expect (b.loadGroove (file, true).wasOk());
            auto p = b.getPattern();
            expectEquals ((int) p.getNotes().size(), 2);
            expectEquals (p.getNotes()[0].note, 99, "notes went onto my kick lane");
            expectEquals (p.getNotes()[0].slot, 1);
            expectEquals (b.getEditorModel().getDocument().getNumerator(), 7, "time signature comes with the groove");

            expect (b.loadGroove (file, false).wasOk());
            expectEquals (b.getPattern().getNotes()[0].note, 24, "the groove's own map");
            b.getEditorModel().undo();
            expectEquals (b.getPattern().getNotes()[0].note, 99, "undoable");
        }

        beginTest ("Presets restore every generator, section and humanize control (not Live)");
        {
            TempFolder tmp;
            DrumInsertProcessor proc;
            proc.setLibrary (std::make_unique<Library> (tmp.dir));
            auto& params = proc.getParameters();
            auto set = [&] (const char* id, float v) { auto* p = params.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            auto get = [&] (const char* id) { return params.getRawParameterValue (id)->load(); };

            set ("gen_style", 10.0f); set ("gen_intensity", 87.0f); set ("gen_burst_len", 7.0f);
            set ("gen_crash", 3.0f); set ("hum_amount", 33.0f); set ("hum_snare_feel", -4.5f); set ("gen_live", 1.0f);
            proc.getGenerator().setBarSubdivision (2, BarSubdivision::quintuplet);
            expect (proc.savePreset ("Djent wall").wasOk());
            proc.getGenerator().setAllBarSubdivisions (BarSubdivision::half);

            set ("gen_style", 0.0f); set ("gen_intensity", 10.0f); set ("gen_burst_len", 2.0f);
            set ("gen_crash", 0.0f); set ("hum_amount", 0.0f); set ("hum_snare_feel", 0.0f); set ("gen_live", 0.0f);
            expect (proc.loadPreset (proc.getLibrary().list (LibraryKind::preset)[0].file).wasOk());
            expect (proc.getGenerator().getBarSubdivision (2) == BarSubdivision::quintuplet
                    && proc.getGenerator().getBarSubdivision (0) == BarSubdivision::automatic, "note value per bar is part of the preset");

            expectWithinAbsoluteError (get ("gen_style"), 10.0f, 0.01f);
            expectWithinAbsoluteError (get ("gen_intensity"), 87.0f, 0.01f);
            expectWithinAbsoluteError (get ("gen_burst_len"), 7.0f, 0.01f);
            expectWithinAbsoluteError (get ("gen_crash"), 3.0f, 0.01f);
            expectWithinAbsoluteError (get ("hum_amount"), 33.0f, 0.01f);
            expectWithinAbsoluteError (get ("hum_snare_feel"), -4.5f, 0.05f);
            expectWithinAbsoluteError (get ("gen_live"), 0.0f, 0.01f, "Live is not part of a preset");
            expect (! DrumInsertProcessor::isPresetParameter ("slot1_volume"));
        }

        beginTest ("Drum maps from the library: notes follow their kit piece");
        {
            TempFolder tmp;
            DrumInsertProcessor proc;
            proc.setLibrary (std::make_unique<Library> (tmp.dir));
            auto& model = proc.getEditorModel();

            model.perform ("ssd map", [] (DrumDocument&, DrumMap& m) { setLaneNote (m, DrumRole::snare, 33); m.setName ("SSD"); });
            expect (proc.saveDrumMap ("My SSD").wasOk());
            model.perform ("reset", [] (DrumDocument& d, DrumMap& m)
            {
                m = DrumMap::generalMidiKit();
                d.add ({ 0, laneFor (m, DrumRole::snare), 1.0, 0.25, 100 });
            });

            expect (proc.loadDrumMap (proc.getLibrary().list (LibraryKind::drumMap)[0].file).wasOk());
            expectEquals (model.getMap().getName(), juce::String ("SSD"));
            expectEquals ((int) proc.getPattern().getNotes().size(), 1);
            expectEquals (proc.getPattern().getNotes()[0].note, 33);
        }

        beginTest ("MIDI export: tracks per slot, channels, timing, tempo, time signature, loops");
        {
            auto map = DrumMap::generalMidiKit();
            setLaneNote (map, DrumRole::snare, 38, 1);
            DrumDocument doc;
            doc.setTimeSignature (7, 8);
            doc.add ({ 0, laneFor (map, DrumRole::kick), 0.0, 0.25, 110 });
            doc.add ({ 0, laneFor (map, DrumRole::snare), 1.5, 0.25, 120 });

            MidiExportOptions o;
            o.loops = 2;
            o.bpm = 150.0;
            o.slotChannels[0] = 10;
            o.slotChannels[1] = 2;
            const auto midi = exportMidi (doc, map, o);

            expectEquals (midi.getNumTracks(), 3, "conductor + slot 1 + slot 2");
            expectEquals ((int) midi.getTimeFormat(), 960);

            juce::MidiMessageSequence tempos, sigs;
            midi.findAllTempoEvents (tempos);
            midi.findAllTimeSigEvents (sigs);
            expectEquals (tempos.getNumEvents(), 1);
            expectWithinAbsoluteError (60.0 / tempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote(), 150.0, 0.01);
            int num = 0, den = 0;
            sigs.getEventPointer (0)->message.getTimeSignatureInfo (num, den);
            expectEquals (num, 7);
            expectEquals (den, 8);

            auto noteOns = [] (const juce::MidiMessageSequence& seq)
            {
                std::vector<std::pair<double, int>> v;
                for (auto* e : seq) if (e->message.isNoteOn()) v.push_back ({ e->message.getTimeStamp(), e->message.getChannel() });
                return v;
            };
            const auto kicks = noteOns (*midi.getTrack (1));
            const auto snares = noteOns (*midi.getTrack (2));
            expectEquals ((int) kicks.size(), 2, "two loops");
            expectEquals (kicks[1].first, 4 * 3.5 * 960.0, "second loop starts after the 4 bars of 7/8");
            expectEquals (kicks[0].second, 10);
            expectEquals (snares[0].first, 1.5 * 960.0);
            expectEquals (snares[0].second, 2);
        }

        beginTest ("Export and re-import give back the same loop");
        {
            const auto map = DrumMap::generalMidiKit();
            GeneratorSettings s;
            s.style = MetalStyle::technicalDeath;
            DrumDocument doc;
            auto m2 = map;
            writeGroove (doc, m2, GrooveGenerator::generate (s, 4, 4, 0, 4), 0, 4, parts::all, 0);

            MidiExportOptions o;
            const auto midi = exportMidi (doc, m2, o);
            juce::MemoryOutputStream out;
            expect (midi.writeTo (out));
            juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);
            const auto imported = importMidiFile (in, 0);
            expect (imported.pattern.has_value());

            if (imported.pattern.has_value())
            {
                const auto original = doc.compile (m2);
                auto a = original.getNotes();
                auto b = imported.pattern->getNotes();
                expectEquals ((int) b.size(), (int) a.size());
                bool same = a.size() == b.size();
                for (size_t i = 0; same && i < a.size(); ++i)
                    same = std::abs (a[i].startPpq - b[i].startPpq) < 1.0e-6 && a[i].note == b[i].note && a[i].velocity == b[i].velocity;
                expect (same, "positions (1/960 grid), notes and velocities identical");
                expectEquals (imported.pattern->getLengthPpq(), original.getLengthPpq());
            }
        }

        beginTest ("Humanized export writes what is heard");
        {
            const auto map = DrumMap::generalMidiKit();
            DrumDocument doc;
            for (int i = 0; i < 16; ++i)
                doc.add ({ 0, laneFor (map, DrumRole::hihatClosed), i * 0.25, 0.25, 90 });
            MidiExportOptions grid, heard;
            heard.humanized = true;
            heard.humanize = HumanizeSettings::defaults();
            heard.humanize.amount = 1.0;
            auto starts = [&] (const MidiExportOptions& o)
            {
                std::vector<double> v;
                const auto file = exportMidi (doc, map, o);   // keep the file alive while iterating its track
                for (auto* e : *file.getTrack (1)) if (e->message.isNoteOn()) v.push_back (e->message.getTimeStamp());
                return v;
            };
            expect (starts (grid) != starts (heard));
        }

        beginTest ("Drag-out file and dropped files");
        {
            TempFolder tmp;
            DrumInsertProcessor proc;
            proc.setLibrary (std::make_unique<Library> (tmp.dir));
            proc.getGenerator().generate();

            const auto dragFile = proc.writeDragMidiFile (false);
            expect (dragFile.existsAsFile());
            juce::FileInputStream in (dragFile);
            juce::MidiFile check;
            expect (check.readFrom (in));
            expectGreaterThan (check.getNumTracks(), 1);

            const auto notesBefore = (int) proc.getEditorModel().getDocument().getNotes().size();
            proc.getEditorModel().perform ("clear", [] (DrumDocument& d, DrumMap&) { d.clear(); });
            expect (proc.importDroppedFile (dragFile).isEmpty());
            expectEquals ((int) proc.getEditorModel().getDocument().getNotes().size(), notesBefore, "dropped MIDI comes back complete");

            expect (proc.saveGroove ("dropme").wasOk());
            proc.getEditorModel().perform ("clear", [] (DrumDocument& d, DrumMap&) { d.clear(); });
            expect (proc.importDroppedFile (proc.getLibrary().list (LibraryKind::groove)[0].file).isEmpty());
            expectEquals ((int) proc.getEditorModel().getDocument().getNotes().size(), notesBefore);

            const auto junk = tmp.dir.getChildFile ("x.drummap");
            junk.replaceWithText ("<nope/>");
            expect (proc.importDroppedFile (junk).isNotEmpty());
            expect (DrumInsertProcessor::canImportFile (juce::File ("/a/b.MID")));
            expect (! DrumInsertProcessor::canImportFile (juce::File ("/a/b.wav")));
        }
    }
};

static LibraryTests libraryTests;
