#pragma once

#include "Humanizer.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

namespace di
{

struct MidiExportOptions
{
    bool humanized = false;            // export what is heard (playback humanization) or the grid
    int loops = 1;                     // how many times the loop is written out
    bool trackPerSlot = true;          // one track per instrument slot (else a single track)
    double bpm = 120.0;                // tempo written to the file
    HumanizeSettings humanize;         // used when humanized
    std::array<int, 16> slotChannels;  // MIDI channel (1..16) per slot
    juce::StringArray slotNames;       // track names (optional)
    int ticksPerQuarter = 960;

    MidiExportOptions() { slotChannels.fill (10); }
};

/** A Standard MIDI File (type 1) of the drum loop: a tempo / time-signature track plus one
    track per slot that has notes, using each lane's slot, note and the slot's channel. */
juce::MidiFile exportMidi (const DrumDocument&, const DrumMap&, const MidiExportOptions&);

bool writeMidiFile (const juce::MidiFile&, const juce::File&);

/** Moves the notes of `source` (on lanes of `sourceMap`) onto matching lanes of `target`:
    same kit piece first, then same name, then same slot+note; lanes with no match are added
    to `target`. Used when loading grooves and drum maps without losing instrument mappings. */
DrumDocument remapDocument (const DrumDocument& source, const DrumMap& sourceMap, DrumMap& target);

} // namespace di
