#pragma once

#include "DrumMap.h"

namespace di
{

/** The notes a particular instrument (with its current kit) expects. */
struct InstrumentMap
{
    enum class Source { none, savedByUser, reportedByPlugin, generalMidi, builtInLayout };

    struct Entry
    {
        int note = 36;
        juce::String name;
        DrumRole role = DrumRole::none;
    };

    juce::String instrumentName;
    Source source = Source::none;
    juce::String layoutName;            // for builtInLayout, e.g. "Steven Slate Drums 5 (SSD5 Original)"
    std::vector<Entry> entries;

    bool isEmpty() const noexcept { return entries.empty(); }
    /** Preferred note for a role, or -1. For several entries with one role the first wins. */
    int noteFor (DrumRole) const noexcept;
    juce::String describeSource() const;

    juce::ValueTree toValueTree() const;
    static InstrumentMap fromValueTree (const juce::ValueTree&);

    /** Built from the lanes of `map` that send to `slot` (for saving the user's layout). */
    static InstrumentMap fromLanes (const DrumMap& map, int slot, const juce::String& instrumentName);
    static InstrumentMap generalMidi (const juce::String& instrumentName);
};

struct RemapReport
{
    int lanesRemapped = 0;
    juce::StringArray unmatchedLanes;   // lanes on the slot whose role the instrument lacks
};

/** Points every lane on `slot` at the note `instrument` uses for that lane's role.
    Lanes with no role, or a role the instrument lacks, keep their note and are reported. */
RemapReport applyInstrumentMap (DrumMap& map, int slot, const InstrumentMap& instrument);

} // namespace di
