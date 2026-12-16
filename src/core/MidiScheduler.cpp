#include "MidiScheduler.h"

#include <cmath>

namespace di
{

namespace
{
    // Hosts round the play head; treat anything closer than this as contiguous.
    constexpr double contiguityTolerancePpq = 1.0e-4;
}

void MidiScheduler::resetPosition() noexcept
{
    wasPlaying = false;
    expectedNextPpq = 0.0;
}

int MidiScheduler::sampleOffsetFor (double ppq, const BlockContext& ctx) const noexcept
{
    const auto samplesPerPpq = ctx.sampleRate * 60.0 / ctx.bpm;
    const auto offset = (int) std::lround ((ppq - ctx.ppqStart) * samplesPerPpq);
    return juce::jlimit (0, juce::jmax (0, ctx.numSamples - 1), offset);
}

void MidiScheduler::removePendingAt (int index) noexcept
{
    pending[(size_t) index] = pending[(size_t) (numPending - 1)];
    --numPending;
}

void MidiScheduler::emitDueOffs (double limitPpq, bool inclusive, const BlockContext& ctx,
                                 juce::MidiBuffer* out, int numSlots) noexcept
{
    for (int i = 0; i < numPending;)
    {
        const auto& p = pending[(size_t) i];
        const bool due = inclusive ? (p.offPpq <= limitPpq) : (p.offPpq < limitPpq);

        if (due)
        {
            if (p.slot < numSlots)
                out[p.slot].addEvent (juce::MidiMessage::noteOff (p.channel, p.note),
                                      sampleOffsetFor (p.offPpq, ctx));
            removePendingAt (i);
        }
        else
        {
            ++i;
        }
    }
}

void MidiScheduler::flushSlot (int slot, juce::MidiBuffer& out, int sampleOffset) noexcept
{
    for (int i = 0; i < numPending;)
    {
        if (pending[(size_t) i].slot == slot)
        {
            out.addEvent (juce::MidiMessage::noteOff (pending[(size_t) i].channel, pending[(size_t) i].note), sampleOffset);
            removePendingAt (i);
        }
        else
        {
            ++i;
        }
    }
}

void MidiScheduler::flushAll (juce::MidiBuffer* out, int numSlots, int sampleOffset) noexcept
{
    for (int i = 0; i < numPending; ++i)
    {
        const auto& p = pending[(size_t) i];
        if (p.slot < numSlots)
            out[p.slot].addEvent (juce::MidiMessage::noteOff (p.channel, p.note), sampleOffset);
    }

    numPending = 0;
}

void MidiScheduler::process (const BlockContext& ctx, const Pattern* pattern,
                             const SlotRouting* routing, juce::MidiBuffer* out, int numSlots) noexcept
{
    numSlots = juce::jmin (numSlots, maxSlots);

    if (ctx.numSamples <= 0 || ctx.bpm <= 0.0 || ctx.sampleRate <= 0.0)
        return;

    if (! ctx.isPlaying)
    {
        if (wasPlaying)
            flushAll (out, numSlots, 0);

        wasPlaying = false;
        return;
    }

    // Loop wrap, locate, or playback just started: nothing that was sounding should continue.
    const bool contiguous = wasPlaying && std::abs (ctx.ppqStart - expectedNextPpq) <= contiguityTolerancePpq;

    if (wasPlaying && ! contiguous)
        flushAll (out, numSlots, 0);

    // Each event goes to the sample nearest to its exact time. A block therefore owns the
    // time window [start - half a sample, end - half a sample). Consecutive windows share
    // their boundary value exactly, so no event can be lost or doubled by rounding.
    const auto ppqPerSample = ctx.bpm / (60.0 * ctx.sampleRate);
    const auto halfSample = 0.5 * ppqPerSample;
    const auto p0 = contiguous ? lastWindowEnd : ctx.ppqStart - halfSample;
    const auto p1 = ctx.ppqStart + ctx.numSamples * ppqPerSample - halfSample;

    wasPlaying = true;
    expectedNextPpq = ctx.ppqStart + ctx.numSamples * ppqPerSample;
    lastWindowEnd = p1;

    // 1. Collect note-ons that start inside [p0, p1), in time order.
    int numOns = 0;

    if (pattern != nullptr && ! pattern->getNotes().empty() && p1 > 0.0)
    {
        const auto len = pattern->getLengthPpq();
        const auto& notes = pattern->getNotes();
        const auto firstLoop = (int64_t) std::floor (juce::jmax (0.0, p0) / len);
        const auto lastLoop = (int64_t) std::floor (p1 / len);

        for (auto loop = firstLoop; loop <= lastLoop; ++loop)
        {
            const auto loopStart = (double) loop * len;
            const auto from = juce::jmax (0.0, p0 - loopStart);
            const auto to = juce::jmin (len, p1 - loopStart);

            if (to <= from)
                continue;

            for (auto i = pattern->lowerBound (from); i < notes.size() && notes[i].startPpq < to; ++i)
            {
                if (numOns >= maxNoteOnsPerBlock)
                {
                    ++droppedNotes;
                    continue;
                }

                onsScratch[(size_t) numOns++] = { loopStart + notes[i].startPpq, &notes[i] };
            }
        }
    }

    // 2. Interleave due note-offs and new note-ons in time order.
    for (int i = 0; i < numOns; ++i)
    {
        const auto& on = onsScratch[(size_t) i];
        const auto& n = *on.note;

        emitDueOffs (on.ppq, true, ctx, out, numSlots);

        if (n.slot >= numSlots || ! routing[n.slot].acceptsGenerator)
            continue;

        const auto channel = juce::jlimit (1, 16, routing[n.slot].channel);
        const auto offset = sampleOffsetFor (on.ppq, ctx);

        // Re-trigger of a key that is still held: close it first, same sample.
        for (int k = 0; k < numPending; ++k)
        {
            const auto& p = pending[(size_t) k];
            if (p.slot == n.slot && p.channel == channel && p.note == n.note)
            {
                out[n.slot].addEvent (juce::MidiMessage::noteOff (channel, n.note), offset);
                removePendingAt (k);
                break;
            }
        }

        if (numPending >= maxPendingNoteOffs)
        {
            ++droppedNotes; // cannot guarantee a note-off, so never send the note-on
            continue;
        }

        out[n.slot].addEvent (juce::MidiMessage::noteOn (channel, n.note, (juce::uint8) n.velocity), offset);
        pending[(size_t) numPending++] = { on.ppq + n.lengthPpq, n.slot, channel, n.note };
    }

    // 3. Note-offs that fall later in this block.
    emitDueOffs (p1, false, ctx, out, numSlots);
}

} // namespace di
