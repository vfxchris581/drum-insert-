#include "core/MidiScheduler.h"
#include <juce_core/juce_core.h>
#include <map>

using namespace di;

namespace
{
struct Event
{
    juce::int64 sample;
    int slot;
    bool on;
    int channel, note, velocity;
};

/** Drives a scheduler like a DAW would and records every event with its absolute sample. */
struct Harness
{
    MidiScheduler scheduler;
    std::array<juce::MidiBuffer, 4> out;
    std::array<MidiScheduler::SlotRouting, 4> routing { { { 1, true }, { 2, true }, { 3, true }, { 4, true } } };
    std::vector<Event> events;
    double sampleRate = 48000.0, bpm = 120.0;
    juce::int64 samplePos = 0;
    double ppq = 0.0;

    void run (const Pattern* p, int blockSize, juce::int64 totalSamples, bool playing = true)
    {
        juce::int64 done = 0;
        while (done < totalSamples)
        {
            const auto n = (int) juce::jmin ((juce::int64) blockSize, totalSamples - done);
            block (p, n, playing);
            done += n;
        }
    }

    void block (const Pattern* p, int n, bool playing)
    {
        for (auto& b : out) b.clear();

        MidiScheduler::BlockContext ctx { playing, ppq, bpm, sampleRate, n };
        scheduler.process (ctx, p, routing.data(), out.data(), 4);
        collect (n);

        if (playing)
            ppq += n * bpm / (60.0 * sampleRate);
        samplePos += n;
    }

    void collect (int n)
    {
        for (int s = 0; s < 4; ++s)
            for (const auto meta : out[(size_t) s])
            {
                const auto m = meta.getMessage();
                juce::ignoreUnused (n);
                if (m.isNoteOnOrOff())
                    events.push_back ({ samplePos + meta.samplePosition, s, m.isNoteOn(), m.getChannel(),
                                        m.getNoteNumber(), m.getVelocity() });
            }
    }

    std::vector<Event> ons() const
    {
        std::vector<Event> r;
        for (auto& e : events) if (e.on) r.push_back (e);
        return r;
    }

    /** Every key must be released: on/off counts balance per slot/channel/note. */
    bool allBalanced() const
    {
        std::map<std::tuple<int, int, int>, int> held;
        for (auto& e : events)
            held[{ e.slot, e.channel, e.note }] += e.on ? 1 : -1;
        for (auto& [k, v] : held)
            if (v != 0) return false;
        return true;
    }

    /** No key is ever turned on twice without a note-off in between. */
    bool noDoubleOns() const
    {
        std::map<std::tuple<int, int, int>, int> held;
        for (auto& e : events)
        {
            auto& h = held[{ e.slot, e.channel, e.note }];
            h += e.on ? 1 : -1;
            if (h > 1 || h < 0) return false;
        }
        return true;
    }
};

Pattern makePattern (std::initializer_list<PatternNote> notes, double length = 4.0)
{
    Pattern p (length);
    p.setNotes (notes);
    return p;
}
}

class SchedulerTests final : public juce::UnitTest
{
public:
    SchedulerTests() : juce::UnitTest ("MIDI scheduler", "engine") {}

    void runTest() override
    {
        beginTest ("Note-on lands on the exact sample at every rate and block size");
        {
            for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
                for (int block : { 32, 64, 128, 256, 512, 1000 })
                {
                    Harness h;
                    h.sampleRate = rate;
                    auto p = makePattern ({ { 1.0, 0.5, 0, 38, 99 } });
                    h.run (&p, block, (juce::int64) (rate * 1.0));
                    const auto ons = h.ons();
                    expectEquals ((int) ons.size(), 1);
                    if (! ons.empty())
                    {
                        // 1 beat at 120 bpm = 0.5 s
                        expectEquals (ons[0].sample, (juce::int64) (rate * 0.5));
                        expectEquals (ons[0].velocity, 99);
                        expectEquals (ons[0].channel, 1);
                    }
                }
        }

        beginTest ("Note-off follows note length");
        {
            Harness h;
            auto p = makePattern ({ { 0.0, 0.25, 0, 36, 100 } });
            h.run (&p, 256, 48000);
            expectEquals ((int) h.events.size(), 2);
            if (h.events.size() == 2)
            {
                expect (! h.events[1].on);
                expectEquals (h.events[1].sample, (juce::int64) 6000); // 0.25 beat = 0.125 s
            }
        }

        beginTest ("Pattern loops in time with the DAW");
        {
            Harness h;
            auto p = makePattern ({ { 0.0, 0.1, 0, 36, 100 } }, 4.0);
            h.run (&p, 512, 48000 * 5); // 10 beats
            const auto ons = h.ons();
            expectEquals ((int) ons.size(), 3);
            if (ons.size() == 3)
            {
                expectEquals (ons[1].sample, (juce::int64) 96000);
                expectEquals (ons[2].sample, (juce::int64) 192000);
            }
        }

        beginTest ("Stopping the DAW releases every held note");
        {
            Harness h;
            auto p = makePattern ({ { 0.0, 3.0, 0, 36, 100 }, { 0.0, 3.0, 1, 42, 100 } });
            h.run (&p, 512, 4800);
            expectEquals (h.scheduler.getNumPendingNoteOffs(), 2);
            h.run (&p, 512, 512, false);
            expectEquals (h.scheduler.getNumPendingNoteOffs(), 0);
            expect (h.allBalanced());
        }

        beginTest ("A play-head jump (loop/locate) releases held notes first");
        {
            Harness h;
            auto p = makePattern ({ { 0.0, 3.0, 0, 36, 100 } });
            h.run (&p, 512, 4800);
            h.ppq = 0.0; // jump back
            h.block (&p, 512, true);
            expect (h.noDoubleOns());
            expectEquals ((int) h.ons().size(), 2);
        }

        beginTest ("Swapping the pattern mid-note still sends the note-off");
        {
            Harness h;
            auto a = makePattern ({ { 0.0, 1.0, 0, 36, 100 } });
            auto b = makePattern ({ { 2.0, 0.5, 0, 40, 100 } });
            h.run (&a, 256, 4800);         // note 36 is held
            h.run (&b, 256, 48000);        // replaced before its off
            h.run (&b, 256, 512, false);
            expect (h.allBalanced());
            bool sawOff36 = false;
            for (auto& e : h.events) if (! e.on && e.note == 36) sawOff36 = true;
            expect (sawOff36);
        }

        beginTest ("Re-triggered key gets note-off then note-on on the same sample");
        {
            Harness h;
            auto p = makePattern ({ { 0.0, 2.0, 0, 38, 100 }, { 1.0, 2.0, 0, 38, 90 } });
            h.run (&p, 128, 48000);
            expect (h.noDoubleOns());
            bool found = false;
            for (size_t i = 1; i < h.events.size(); ++i)
                if (h.events[i].on && h.events[i].velocity == 90)
                    found = ! h.events[i - 1].on && h.events[i - 1].sample == h.events[i].sample;
            expect (found);
        }

        beginTest ("Slot routing: channel and generator on/off");
        {
            Harness h;
            h.routing[1] = { 10, true };
            h.routing[2] = { 5, false };
            auto p = makePattern ({ { 0.0, 0.2, 1, 36, 100 }, { 0.0, 0.2, 2, 36, 100 } });
            h.run (&p, 512, 24000);
            const auto ons = h.ons();
            expectEquals ((int) ons.size(), 1);
            if (! ons.empty())
            {
                expectEquals (ons[0].slot, 1);
                expectEquals (ons[0].channel, 10);
            }
        }

        beginTest ("Tempo changes keep notes on the beat grid");
        {
            Harness h;
            auto p = makePattern ({ { 0.0, 0.1, 0, 36, 100 }, { 1.0, 0.1, 0, 36, 100 }, { 2.0, 0.1, 0, 36, 100 } });
            h.bpm = 120.0;
            h.run (&p, 64, 24000);   // beat 0..1
            h.bpm = 240.0;           // now a beat is 12000 samples
            h.run (&p, 64, 24000);   // beat 1..3
            const auto ons = h.ons();
            expectEquals ((int) ons.size(), 3);
            if (ons.size() == 3)
            {
                expectEquals (ons[1].sample, (juce::int64) 24000);
                expectEquals (ons[2].sample, (juce::int64) 36000);
            }
        }

        beginTest ("Randomised stress: no stuck or doubled notes under live edits");
        {
            juce::Random rng (1234);
            Harness h;
            std::vector<Pattern> patterns;

            for (int k = 0; k < 6; ++k)
            {
                Pattern p (rng.nextBool() ? 4.0 : 3.0);
                std::vector<PatternNote> notes;
                for (int i = 0; i < 64; ++i)
                    notes.push_back ({ rng.nextDouble() * 3.0, 0.01 + rng.nextDouble() * 2.0, rng.nextInt (4),
                                       35 + rng.nextInt (16), 1 + rng.nextInt (127) });
                p.setNotes (notes);
                patterns.push_back (p);
            }

            for (int b = 0; b < 4000; ++b)
            {
                const auto& p = patterns[(size_t) rng.nextInt ((int) patterns.size())];
                if (rng.nextInt (50) == 0) h.bpm = 60.0 + rng.nextInt (200);
                if (rng.nextInt (200) == 0) h.ppq = rng.nextDouble() * 32.0; // locate
                const bool playing = rng.nextInt (100) != 0;
                h.block (&p, 16 + rng.nextInt (1024), playing);
            }

            h.block (nullptr, 256, false);
            expect (h.noDoubleOns(), "a key was turned on twice without a note-off");
            expect (h.allBalanced(), "a note was left hanging");
            expectEquals (h.scheduler.getNumPendingNoteOffs(), 0);
            expectEquals (h.scheduler.getNumDroppedNotes(), 0);
        }
    }
};

static SchedulerTests schedulerTests;
