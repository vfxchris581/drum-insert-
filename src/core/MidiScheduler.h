#pragma once

#include "Pattern.h"
#include <juce_audio_basics/juce_audio_basics.h>
#include <array>

namespace di
{

/*  Turns a Pattern into sample-accurate MIDI for each instrument slot, following the DAW
    play head. Real-time safe: no allocation, no locks. All storage is fixed-size.

    Guarantees:
      - every note-on that is sent gets exactly one matching note-off, even when the pattern
        is swapped, the transport stops, the play head jumps, or a slot is flushed;
      - a re-triggered note that is still sounding gets its note-off first, at the same
        sample, so instruments never see overlapping on/on for one key.
*/
class MidiScheduler
{
public:
    static constexpr int maxSlots = 16;
    static constexpr int maxPendingNoteOffs = 1024;
    static constexpr int maxNoteOnsPerBlock = 2048;

    struct BlockContext
    {
        bool isPlaying = false;
        double ppqStart = 0.0;     // play head at the first sample of the block
        double bpm = 120.0;
        double sampleRate = 44100.0;
        int numSamples = 0;
    };

    struct SlotRouting
    {
        int channel = 10;              // 1..16, MIDI channel the hosted instrument listens on
        bool acceptsGenerator = true;  // false: this slot ignores pattern notes
    };

    MidiScheduler() = default;

    /** Forget the play head position (pending note-offs are kept). */
    void resetPosition() noexcept;

    /** Writes this block's generated events into out[slot] (one buffer per slot).
        `pattern` may be null (nothing new starts, pending note-offs still go out). */
    void process (const BlockContext& ctx,
                  const Pattern* pattern,
                  const SlotRouting* routing,
                  juce::MidiBuffer* out,
                  int numSlots) noexcept;

    /** Sends every pending note-off for one slot at `sampleOffset` and forgets them. */
    void flushSlot (int slot, juce::MidiBuffer& out, int sampleOffset) noexcept;

    /** Sends every pending note-off for all slots at `sampleOffset`. */
    void flushAll (juce::MidiBuffer* out, int numSlots, int sampleOffset) noexcept;

    int getNumPendingNoteOffs() const noexcept { return numPending; }
    int getNumDroppedNotes() const noexcept { return droppedNotes; }

private:
    struct PendingOff
    {
        double offPpq;
        int slot;
        int channel;
        int note;
    };

    struct NoteOn
    {
        double ppq;
        const PatternNote* note;
    };

    void emitDueOffs (double limitPpq, bool inclusive, const BlockContext&, juce::MidiBuffer* out, int numSlots) noexcept;
    void removePendingAt (int index) noexcept;
    int sampleOffsetFor (double ppq, const BlockContext&) const noexcept;

    std::array<PendingOff, maxPendingNoteOffs> pending {};
    int numPending = 0;
    std::array<NoteOn, maxNoteOnsPerBlock> onsScratch {};
    int droppedNotes = 0;

    bool wasPlaying = false;
    double expectedNextPpq = 0.0;
    double lastWindowEnd = 0.0;
};

} // namespace di
