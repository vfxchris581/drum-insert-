#include "InstrumentMap.h"

namespace di
{

int InstrumentMap::noteFor (DrumRole role) const noexcept
{
    if (role == DrumRole::none)
        return -1;

    for (const auto& e : entries)
        if (e.role == role)
            return e.note;

    return -1;
}

juce::String InstrumentMap::describeSource() const
{
    switch (source)
    {
        case Source::savedByUser:      return "your saved map";
        case Source::reportedByPlugin: return "note names reported by the instrument";
        case Source::generalMidi:      return "General MIDI (instrument reports no note names)";
        case Source::builtInLayout:    return "built-in layout: " + layoutName;
        case Source::none:             break;
    }
    return "none";
}

juce::ValueTree InstrumentMap::toValueTree() const
{
    juce::ValueTree tree ("INSTRUMENTMAP");
    tree.setProperty ("instrument", instrumentName, nullptr);

    for (const auto& e : entries)
    {
        juce::ValueTree et ("ENTRY");
        et.setProperty ("note", e.note, nullptr);
        et.setProperty ("name", e.name, nullptr);
        et.setProperty ("role", toString (e.role), nullptr);
        tree.appendChild (et, nullptr);
    }

    return tree;
}

InstrumentMap InstrumentMap::fromValueTree (const juce::ValueTree& tree)
{
    InstrumentMap m;

    if (! tree.hasType ("INSTRUMENTMAP"))
        return m;

    m.instrumentName = tree.getProperty ("instrument").toString();
    m.source = Source::savedByUser;

    for (const auto& et : tree)
        if (et.hasType ("ENTRY"))
            m.entries.push_back ({ juce::jlimit (0, 127, (int) et.getProperty ("note", 36)),
                                   et.getProperty ("name").toString(),
                                   drumRoleFromString (et.getProperty ("role").toString()) });

    return m;
}

InstrumentMap InstrumentMap::fromLanes (const DrumMap& map, int slot, const juce::String& instrumentName)
{
    InstrumentMap m;
    m.instrumentName = instrumentName;
    m.source = Source::savedByUser;

    for (const auto& l : map.getLanes())
        if (l.slot == slot)
            m.entries.push_back ({ l.note, l.name, l.role });

    return m;
}

InstrumentMap InstrumentMap::generalMidi (const juce::String& instrumentName)
{
    InstrumentMap m;
    m.instrumentName = instrumentName;
    m.source = Source::generalMidi;

    const auto kit = DrumMap::generalMidiKit();
    for (const auto& l : kit.getLanes())
        m.entries.push_back ({ l.note, l.name, l.role });

    return m;
}

RemapReport applyInstrumentMap (DrumMap& map, int slot, const InstrumentMap& instrument)
{
    RemapReport report;

    for (auto lane : map.getLanes())
    {
        if (lane.slot != slot)
            continue;

        const auto note = instrument.noteFor (lane.role);

        if (note < 0)
        {
            report.unmatchedLanes.add (lane.name);
            continue;
        }

        if (lane.note != note)
        {
            lane.note = note;
            map.updateLane (lane);
        }

        ++report.lanesRemapped;
    }

    return report;
}

} // namespace di
