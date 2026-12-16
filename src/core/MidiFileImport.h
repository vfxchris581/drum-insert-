#pragma once

#include "Pattern.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

namespace di
{

struct MidiImportResult
{
    std::optional<Pattern> pattern;
    juce::String error;
};

/** Reads a Standard MIDI File into a looping Pattern. Every note goes to `targetSlot`.
    The loop length is rounded up to whole bars using the file's first time signature
    (4/4 if it has none). SMPTE-timed files are rejected because they carry no tempo grid. */
MidiImportResult importMidiFile (juce::InputStream& stream, int targetSlot);

} // namespace di
