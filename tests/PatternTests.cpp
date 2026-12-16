#include "core/MidiFileImport.h"
#include "core/Pattern.h"

using namespace di;

class PatternTests final : public juce::UnitTest
{
public:
    PatternTests() : juce::UnitTest ("Pattern and MIDI import", "engine") {}

    void runTest() override
    {
        beginTest ("Normalise sorts, clamps and drops out-of-loop notes");
        {
            Pattern p (4.0);
            p.setNotes ({ { 3.0, 0.5, 0, 200, 300 }, { 1.0, 0.0, 1, 36, 0 }, { 5.0, 0.5, 0, 36, 100 }, { -1.0, 1.0, 0, 36, 100 } });
            expectEquals ((int) p.getNotes().size(), 2);
            expectEquals (p.getNotes()[0].startPpq, 1.0);
            expectEquals (p.getNotes()[0].velocity, 1);
            expect (p.getNotes()[0].lengthPpq >= Pattern::minNoteLengthPpq);
            expectEquals (p.getNotes()[1].note, 127);
            expectEquals (p.getNotes()[1].velocity, 127);
        }

        beginTest ("ValueTree round trip");
        {
            Pattern p (8.0);
            p.setNotes ({ { 0.0, 0.25, 0, 36, 100 }, { 1.5, 0.25, 2, 38, 64 } });
            const auto restored = Pattern::fromValueTree (p.toValueTree());
            expect (restored == p);
        }

        beginTest ("Standard MIDI file import");
        {
            juce::MidiMessageSequence track;
            track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0);
            track.addEvent (juce::MidiMessage::noteOn (10, 36, (juce::uint8) 110), 0);
            track.addEvent (juce::MidiMessage::noteOff (10, 36), 240);
            track.addEvent (juce::MidiMessage::noteOn (10, 38, (juce::uint8) 90), 960);
            track.addEvent (juce::MidiMessage::noteOff (10, 38), 1200);
            track.addEvent (juce::MidiMessage::noteOn (10, 42, (juce::uint8) 70), 960 * 5); // bar 2
            track.addEvent (juce::MidiMessage::noteOff (10, 42), 960 * 5 + 120);
            track.updateMatchedPairs();

            juce::MidiFile file;
            file.setTicksPerQuarterNote (960);
            file.addTrack (track);

            juce::MemoryOutputStream out;
            expect (file.writeTo (out));
            juce::MemoryInputStream in (out.getData(), out.getDataSize(), false);

            const auto result = importMidiFile (in, 2);
            expect (result.pattern.has_value(), result.error);

            if (result.pattern.has_value())
            {
                const auto& p = *result.pattern;
                expectEquals (p.getLengthPpq(), 8.0); // rounded up to two bars of 4/4
                expectEquals ((int) p.getNotes().size(), 3);
                expectEquals (p.getNotes()[1].startPpq, 1.0);
                expectEquals (p.getNotes()[1].lengthPpq, 0.25);
                expectEquals (p.getNotes()[1].velocity, 90);
                expectEquals (p.getNotes()[2].slot, 2);
            }
        }

        beginTest ("Garbage is rejected");
        {
            juce::MemoryInputStream in ("not midi", 8, false);
            expect (! importMidiFile (in, 0).pattern.has_value());
        }
    }
};

static PatternTests patternTests;
