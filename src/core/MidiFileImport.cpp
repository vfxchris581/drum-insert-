#include "MidiFileImport.h"

#include <cmath>

namespace di
{

MidiImportResult importMidiFile (juce::InputStream& stream, int targetSlot)
{
    juce::MidiFile file;

    if (! file.readFrom (stream))
        return { std::nullopt, "Not a valid MIDI file." };

    const auto timeFormat = file.getTimeFormat();

    if (timeFormat <= 0)
        return { std::nullopt, "SMPTE-timed MIDI files are not supported (no beat grid)." };

    const auto ticksPerQuarter = (double) timeFormat;

    double beatsPerBar = 4.0;
    {
        juce::MidiMessageSequence sigs;
        file.findAllTimeSigEvents (sigs);

        for (const auto* e : sigs)
        {
            int num = 4, den = 4;
            e->message.getTimeSignatureInfo (num, den);
            if (num > 0 && den > 0)
            {
                beatsPerBar = num * 4.0 / den;
                break;
            }
        }
    }

    Pattern pattern;
    std::vector<PatternNote> notes;
    double lastEnd = 0.0;

    for (int t = 0; t < file.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*file.getTrack (t));
        seq.updateMatchedPairs();

        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto* e = seq.getEventPointer (i);

            if (! e->message.isNoteOn())
                continue;

            PatternNote n;
            n.startPpq = e->message.getTimeStamp() / ticksPerQuarter;
            const auto offTicks = e->noteOffObject != nullptr ? e->noteOffObject->message.getTimeStamp()
                                                              : e->message.getTimeStamp() + ticksPerQuarter / 4.0;
            n.lengthPpq = juce::jmax (Pattern::minNoteLengthPpq, (offTicks - e->message.getTimeStamp()) / ticksPerQuarter);
            n.note = e->message.getNoteNumber();
            n.velocity = juce::jlimit (1, 127, (int) e->message.getVelocity());
            n.slot = targetSlot;
            notes.push_back (n);
            lastEnd = juce::jmax (lastEnd, n.startPpq + Pattern::minNoteLengthPpq);
        }
    }

    if (notes.empty())
        return { std::nullopt, "The MIDI file contains no notes." };

    const auto bars = juce::jmax (1.0, std::ceil (lastEnd / beatsPerBar - 1.0e-9));
    pattern.setLengthPpq (bars * beatsPerBar);

    pattern.setNotes (std::move (notes));

    return { pattern, {} };
}

} // namespace di
