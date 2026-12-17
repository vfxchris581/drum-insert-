#include "MidiExport.h"

#include <map>

namespace di
{

juce::MidiFile exportMidi (const DrumDocument& doc, const DrumMap& map, const MidiExportOptions& o)
{
    const auto tpq = juce::jmax (24, o.ticksPerQuarter);
    const auto pattern = o.humanized ? compileHumanized (doc, map, o.humanize, o.bpm) : doc.compile (map);
    const auto loops = juce::jlimit (1, 256, o.loops);
    const auto len = doc.getLength();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (tpq);

    juce::MidiMessageSequence conductor;
    conductor.addEvent (juce::MidiMessage::textMetaEvent (3, "Drum Insert"), 0);
    conductor.addEvent (juce::MidiMessage::tempoMetaEvent ((int) std::lround (60000000.0 / juce::jmax (1.0, o.bpm))), 0);
    conductor.addEvent (juce::MidiMessage::timeSignatureMetaEvent (doc.getNumerator(), doc.getDenominator()), 0);
    conductor.addEvent (juce::MidiMessage::endOfTrack(), len * loops * tpq);
    file.addTrack (conductor);

    std::map<int, juce::MidiMessageSequence> tracks;   // slot (or 0) -> events

    for (int loop = 0; loop < loops; ++loop)
        for (const auto& n : pattern.getNotes())
        {
            const auto channel = juce::jlimit (1, 16, n.slot < (int) o.slotChannels.size() ? o.slotChannels[(size_t) n.slot] : 10);
            const auto on = (loop * len + n.startPpq) * tpq;
            const auto off = juce::jmax (on + 1.0, (loop * len + n.startPpq + n.lengthPpq) * tpq - 1.0);
            auto& seq = tracks[o.trackPerSlot ? n.slot : 0];
            seq.addEvent (juce::MidiMessage::noteOn (channel, n.note, (juce::uint8) n.velocity), std::round (on));
            seq.addEvent (juce::MidiMessage::noteOff (channel, n.note), std::round (off));
        }

    for (auto& [slot, seq] : tracks)
    {
        auto name = o.trackPerSlot ? (slot < o.slotNames.size() && o.slotNames[slot].isNotEmpty() ? o.slotNames[slot]
                                                                                                : "Slot " + juce::String (slot + 1))
                                   : juce::String ("Drums");
        seq.addEvent (juce::MidiMessage::textMetaEvent (3, name), 0);
        seq.sort();
        seq.updateMatchedPairs();
        seq.addEvent (juce::MidiMessage::endOfTrack(), juce::jmax (seq.getEndTime(), len * loops * tpq));
        file.addTrack (seq);
    }

    return file;
}

bool writeMidiFile (const juce::MidiFile& midi, const juce::File& target)
{
    juce::TemporaryFile temp (target);
    {
        juce::FileOutputStream out (temp.getFile());
        if (! out.openedOk() || ! midi.writeTo (out))
            return false;
    }
    return temp.overwriteTargetFileWithTemporary();
}

DrumDocument remapDocument (const DrumDocument& source, const DrumMap& sourceMap, DrumMap& target)
{
    std::map<int, int> laneFor;

    for (const auto& l : sourceMap.getLanes())
    {
        int match = 0;
        if (l.role != DrumRole::none)
            for (const auto& t : target.getLanes())
                if (t.role == l.role) { match = t.uid; break; }
        if (match == 0)
            for (const auto& t : target.getLanes())
                if (t.name.equalsIgnoreCase (l.name)) { match = t.uid; break; }
        if (match == 0)
            if (const auto* t = target.findLaneFor (l.slot, l.note))
                match = t->uid;
        if (match == 0)
            match = target.addLane (l);

        laneFor[l.uid] = match;
    }

    DrumDocument out = source;
    out.clear();
    std::vector<DrumNote> notes;
    for (auto n : source.getNotes())
        if (auto it = laneFor.find (n.lane); it != laneFor.end())
        {
            n.lane = it->second;
            notes.push_back (n);
        }
    out.addAll (std::move (notes));
    return out;
}

} // namespace di
