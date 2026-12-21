// Phase 8: the audio callback never allocates; long sessions with constant live edits stay
// stable and sample-accurate; tempo ramps are followed exactly.

#include "AllocationTracker.h"
#include "plugin/PluginProcessor.h"
#include "ui/DrumGridComponent.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <thread>

using namespace di;
using di::testing::AllocationTracker;

namespace
{
struct Transport final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

/** A processor driven like a DAW would: sample counter, tempo (may change each block), ppq. */
struct Rig
{
    DrumInsertProcessor proc;
    Transport transport;
    double sampleRate;
    int blockSize;
    juce::AudioBuffer<float> buffer;
    juce::MidiBuffer midi;
    juce::int64 samplePos = 0;
    double ppq = 0.0;
    double bpm = 120.0;
    bool playing = true;

    Rig (double sr, int block, bool auxOutputs = true) : sampleRate (sr), blockSize (block)
    {
        if (auxOutputs)
        {
            auto layout = proc.getBusesLayout();
            for (int i = 1; i < layout.outputBuses.size(); ++i)
                layout.outputBuses.getReference (i) = juce::AudioChannelSet::stereo();
            proc.setBusesLayout (layout);
        }
        proc.setPlayHead (&transport);
        proc.setRateAndBufferSizeDetails (sr, block);
        proc.prepareToPlay (sr, block);
        buffer.setSize (proc.getTotalNumOutputChannels(), block);
    }

    ~Rig() { proc.releaseResources(); }

    void block (bool countAllocations)
    {
        transport.info = {};
        transport.info.setIsPlaying (playing);
        transport.info.setBpm (bpm);
        transport.info.setPpqPosition (ppq);
        transport.info.setTimeInSamples (samplePos);
        transport.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });

        if (countAllocations)
        {
            AllocationTracker::ScopedAudioThread audio;
            proc.processBlock (buffer, midi);
        }
        else
        {
            proc.processBlock (buffer, midi);
        }

        if (playing)
            ppq += blockSize * bpm / (60.0 * sampleRate);
        samplePos += blockSize;
    }

    bool load (int slot, const juce::PluginDescription& d)
    {
        juce::String error = "pending";
        proc.loadInstrument (slot, d, [&error] (const juce::String& e) { error = e; });
        const auto end = juce::Time::getMillisecondCounter() + 15000;
        while (error == "pending" && juce::Time::getMillisecondCounter() < end)
            juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        return error.isEmpty();
    }

    float peak() const
    {
        float p = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            p = juce::jmax (p, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
        return p;
    }
};

juce::PluginDescription testInstrument()
{
    PluginScanManager scanner;
    scanner.setScannerExecutable ({});
    auto found = scanner.describeFile (juce::File (DI_TEST_INSTRUMENT_PATH).getFullPathName());
    return found.isEmpty() ? juce::PluginDescription() : *found[0];
}

void denseGroove (DrumInsertProcessor& proc)
{
    auto& p = proc.getParameters();
    auto set = [&] (const char* id, float v) { auto* x = p.getParameter (id); x->setValueNotifyingHost (x->convertTo0to1 (v)); };
    set ("gen_style", (float) MetalStyle::technicalDeath);
    set ("gen_intensity", 100.0f);
    set ("gen_blasts", 100.0f);
    set ("gen_doublebass", 100.0f);
    set ("gen_rolls", 100.0f);
    set ("gen_flams", 100.0f);
    proc.getGenerator().generate();
}
}

class RealtimeSafetyTests final : public juce::UnitTest
{
public:
    RealtimeSafetyTests() : juce::UnitTest ("Real-time safety: no allocation in the audio callback", "realtime") {}

    void runTest() override
    {
        const auto description = testInstrument();

        beginTest ("The allocation counter itself works (control)");
        {
            AllocationTracker::reset();
            {
                AllocationTracker::ScopedAudioThread audio;
                // Kept alive past the scope through a volatile sink, so the optimiser can't elide them.
                static std::vector<int>* volatile sink = nullptr;
                sink = new std::vector<int> (100);
                sink->push_back (1);
                delete sink;
            }
            expectGreaterOrEqual (AllocationTracker::count(), 2LL, "new vector + its storage");
            AllocationTracker::reset();
            { std::vector<int> outside (100); juce::ignoreUnused (outside); }
            expectEquals (AllocationTracker::count(), 0LL, "only the audio thread scope is counted");
        }

        beginTest ("Engine alone: zero allocations across playback, stop, locate, tempo changes, DAW MIDI, humanize");
        {
            expect (description.name.isNotEmpty());
            Rig rig (48000.0, 128);
            denseGroove (rig.proc);
            auto* hum = rig.proc.getParameters().getParameter ("hum_amount");
            hum->setValueNotifyingHost (1.0f);
            rig.proc.syncHumanize();

            AllocationTracker::reset();
            for (int i = 0; i < 4000; ++i)
            {
                if (i % 500 == 0)   rig.playing = ! rig.playing;
                if (i % 700 == 0)   rig.ppq = 3.0;                      // locate
                if (i % 50 == 0)    rig.bpm = 90.0 + (i % 170);
                rig.midi.clear();
                if (i % 3 == 0)
                {
                    rig.midi.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100), 5);
                    rig.midi.addEvent (juce::MidiMessage::noteOff (1, 40), 60);
                    rig.midi.addEvent (juce::MidiMessage::controllerEvent (1, 4, 90), 10);
                }
                rig.block (true);
            }
            expectEquals (AllocationTracker::count(), 0LL);
        }

        beginTest ("With 4 hosted VST3 instruments, multi-output routing and latency compensation: zero allocations");
        {
            Rig rig (96000.0, 64);
            for (int s = 0; s < 4; ++s)
                expect (rig.load (s, description));
            rig.proc.getRack().setBusRoute (0, 1, 9);
            rig.proc.getRack().setOutputRoute (1, OutputRoute::mainAndAux);
            denseGroove (rig.proc);

            // First blocks may let a plugin settle; then nothing may allocate.
            for (int i = 0; i < 16; ++i) rig.block (false);
            AllocationTracker::reset();
            float maxPeak = 0.0f;
            for (int i = 0; i < 6000; ++i)
            {
                rig.block (true);
                maxPeak = juce::jmax (maxPeak, rig.peak());
            }
            expectEquals (AllocationTracker::count(), 0LL);
            expectGreaterThan (maxPeak, 0.1f, "the instruments really played");
        }

        beginTest ("Live editing, generator, undo and instrument swaps on other threads never make the audio thread allocate");
        {
            Rig rig (48000.0, 128);
            expect (rig.load (0, description));
            denseGroove (rig.proc);
            std::atomic<bool> stop { false };
            std::atomic<long long> blocks { 0 };

            AllocationTracker::reset();
            std::thread audio ([&]
            {
                while (! stop)
                {
                    rig.block (true);
                    ++blocks;
                }
            });

            auto& model = rig.proc.getEditorModel();
            for (int i = 0; i < 60; ++i)
            {
                switch (i % 6)
                {
                    case 0: rig.proc.getGenerator().newVariation(); break;
                    case 1: model.undo(); break;
                    case 2: model.redo(); break;
                    case 3: rig.proc.getParameters().getParameter ("hum_amount")->setValueNotifyingHost ((i % 12) / 12.0f);
                            rig.proc.syncHumanize(); break;
                    case 4: rig.load (1 + (i % 3), description); break;
                    case 5: rig.proc.getRack().unloadPlugin (1 + (i % 3)); break;
                }
                rig.proc.getRack().collectGarbage();
                juce::MessageManager::getInstance()->runDispatchLoopUntil (3);
            }

            stop = true;
            audio.join();
            expectGreaterThan (blocks.load(), 100LL);
            expectEquals (AllocationTracker::count(), 0LL);
        }
    }
};

//==============================================================================
class LongSessionTests final : public juce::UnitTest
{
public:
    LongSessionTests() : juce::UnitTest ("Long sessions and tempo automation", "realtime") {}

    void runTest() override
    {
        const auto description = testInstrument();

        beginTest ("30 minutes of playback with edits every few seconds: on time to the sample, nothing stuck, nothing piles up");
        {
            constexpr double sr = 48000.0;
            constexpr int block = 256;
            Rig rig (sr, block, false);
            expect (rig.load (0, description));
            auto& model = rig.proc.getEditorModel();
            auto& gen = rig.proc.getGenerator();
            auto& params = rig.proc.getParameters();

            const auto totalBlocks = (juce::int64) (30.0 * 60.0 * sr / block);
            const auto editEvery = (juce::int64) (4.0 * sr / block);
            int edits = 0;

            for (juce::int64 b = 0; b < totalBlocks; ++b)
            {
                if (b % editEvery == 0)
                {
                    switch (edits++ % 5)
                    {
                        case 0: gen.newVariation(); break;
                        case 1: params.getParameter ("gen_intensity")->setValueNotifyingHost ((edits % 10) / 10.0f); break;
                        case 2: model.undo(); break;
                        case 3: params.getParameter ("slot1_volume")->setValueNotifyingHost ((edits % 7) / 7.0f); break;
                        case 4: params.getParameter ("hum_amount")->setValueNotifyingHost ((edits % 4) / 4.0f); rig.proc.syncHumanize(); break;
                    }
                    rig.proc.getRack().collectGarbage();
                }
                rig.block (false);
            }

            expectGreaterThan (edits, 400);
            expectEquals ((int) rig.proc.getRack().getSlotInfo (0).hasInstance, 1);

            // After 30 minutes a hit on the downbeat must still land exactly on its sample.
            params.getParameter ("hum_amount")->setValueNotifyingHost (0.0f);
            rig.proc.syncHumanize();
            params.getParameter ("slot1_volume")->setValueNotifyingHost (params.getParameter ("slot1_volume")->convertTo0to1 (0.0f));
            const auto kick = [&] { for (auto& l : model.getMap().getLanes()) if (l.role == DrumRole::kick) return l.uid; return 0; }();
            model.perform ("probe", [&] (DrumDocument& d, DrumMap&) { d.clear(); d.add ({ 0, kick, 0.0, 0.5, 100 }); });

            // Let one whole loop of the probe play out first, so only the probe can sound,
            // then find the onset at the following loop start.
            const auto loopLen = model.getDocument().getLength();
            const auto settleUntil = (std::ceil (rig.ppq / loopLen + 1.0e-9) + 0.5) * loopLen;
            while (rig.ppq < settleUntil)
                rig.block (false);
            const auto nextLoopPpq = std::ceil (rig.ppq / loopLen + 1.0e-9) * loopLen;
            const auto expectedSample = (juce::int64) std::llround (nextLoopPpq * 60.0 / rig.bpm * sr);
            juce::int64 onset = -1;
            for (int guard = 0; guard < 20000 && onset < 0; ++guard)
            {
                const auto start = rig.samplePos;
                rig.block (false);
                for (int n = 0; n < block && onset < 0; ++n)
                    if (std::abs (rig.buffer.getSample (0, n)) > 1.0e-6f && start + n >= expectedSample - block)
                        onset = start + n;
            }
            expectEquals (onset, expectedSample, "sample-exact after 30 minutes");

            // Stop: everything goes quiet and no note-off is left pending.
            rig.playing = false;
            for (int i = 0; i < 8; ++i) rig.block (false);
            expectLessThan (rig.peak(), 1.0e-6f, "no stuck notes");
            rig.proc.getRack().collectGarbage();
        }

        beginTest ("Tempo ramp from 90 to 240 bpm: every hit lands on its beat");
        {
            constexpr double sr = 48000.0;
            constexpr int block = 64;
            Rig rig (sr, block, false);
            expect (rig.load (0, description));
            auto& model = rig.proc.getEditorModel();
            const auto kick = [&] { for (auto& l : model.getMap().getLanes()) if (l.role == DrumRole::kick) return l.uid; return 0; }();
            model.perform ("beats", [&] (DrumDocument& d, DrumMap&)
            {
                d.clear();
                for (int beat = 0; beat < 16; ++beat)
                    d.add ({ 0, kick, (double) beat, 0.1, 100 });
            });

            // Record when each beat is crossed (ppq is integrated per block like a DAW does).
            std::vector<juce::int64> expected, actual;
            bool wasOn = false;
            for (int b = 0; b < 4000 && expected.size() < 32; ++b)
            {
                rig.bpm = juce::jmin (240.0, 90.0 + b * 0.08);
                const auto p0 = rig.ppq;
                const auto ppqPerSample = rig.bpm / (60.0 * sr);
                const auto nextBeat = std::ceil (p0 - 0.5 * ppqPerSample);
                const auto p1 = p0 + block * ppqPerSample;
                if (nextBeat < p1 - 0.5 * ppqPerSample)
                    expected.push_back (rig.samplePos + (juce::int64) std::lround ((nextBeat - p0) / ppqPerSample));

                const auto start = rig.samplePos;
                rig.block (false);
                for (int n = 0; n < block; ++n)
                {
                    const bool on = std::abs (rig.buffer.getSample (0, n)) > 1.0e-6f;
                    if (on && ! wasOn) actual.push_back (start + n);
                    wasOn = on;
                }
            }

            expectEquals ((int) actual.size(), (int) expected.size());
            for (size_t i = 0; i < juce::jmin (actual.size(), expected.size()); ++i)
                expectLessOrEqual (std::abs (actual[i] - expected[i]), (juce::int64) 1, "beat " + juce::String ((int) i));
        }
    }
};

//==============================================================================
class DiagnosticsTests final : public juce::UnitTest
{
public:
    DiagnosticsTests() : juce::UnitTest ("Diagnostics: load meter, invalid audio guard, report", "realtime") {}

    void runTest() override
    {
        const auto description = testInstrument();

        beginTest ("An instrument producing NaN is muted, counted, and never reaches the DAW");
        {
            Rig rig (48000.0, 256, false);
            expect (rig.load (0, description));
            rig.playing = false;
            for (int i = 0; i < 4; ++i) rig.block (false);
            expectEquals (rig.proc.getNonFiniteBlocks(), 0LL);

            rig.midi.addEvent (juce::MidiMessage::noteOn (1, 127, (juce::uint8) 100), 10);
            rig.block (false);
            rig.midi.clear();

            bool allFinite = true;
            for (int ch = 0; ch < rig.buffer.getNumChannels(); ++ch)
                for (int n = 0; n < rig.buffer.getNumSamples(); ++n)
                    allFinite = allFinite && std::isfinite (rig.buffer.getSample (ch, n));
            expect (allFinite);
            expectEquals (rig.proc.getNonFiniteBlocks(), 1LL);

            rig.midi.addEvent (juce::MidiMessage::noteOff (1, 127), 0);
            rig.midi.addEvent (juce::MidiMessage::noteOn (1, 40, (juce::uint8) 100), 1);
            rig.block (false);
            rig.midi.clear();
            expectGreaterThan (rig.peak(), 0.1f, "normal audio resumes once the instrument recovers");
            expectEquals (rig.proc.getNonFiniteBlocks(), 1LL);
        }

        beginTest ("CPU meter measures each block against real time");
        {
            CpuMeter meter;
            meter.prepare (48000.0);
            const auto start = meter.begin();
            juce::Thread::sleep (12);
            meter.end (start, 480);                  // 10 ms of audio took >= 12 ms
            expectEquals (meter.getOverBudgetBlocks(), 1LL);
            expectGreaterThan (meter.getPeak(), 1.0);
            const auto quick = meter.begin();
            meter.end (quick, 48000);                // 1 s of audio, done at once
            expectEquals (meter.getOverBudgetBlocks(), 1LL);
            expectEquals (meter.getBlocks(), 2LL);
            meter.reset();
            expectEquals (meter.getBlocks(), 0LL);
        }

        beginTest ("Report names the host, audio setup, every slot and its note map; loads are logged");
        {
            Rig rig (44100.0, 512, false);
            expect (rig.load (2, description));
            for (int i = 0; i < 20; ++i) rig.block (false);

            const auto report = rig.proc.getDiagnosticReport();
            expect (report.contains ("Host: "));
            expect (report.contains ("44100 Hz, block 512"));
            expect (report.contains ("Slot 1: empty"));
            expect (report.contains ("Slot 3: " + description.name));
            expect (report.contains ("map: "));
            expect (report.contains ("Audio load: average"));
            expect (DiagnosticsLog::getFile().loadFileAsString().contains ("Slot 3: loaded " + description.name));
        }
    }
};

static DiagnosticsTests diagnosticsTests;
static RealtimeSafetyTests realtimeSafetyTests;
static LongSessionTests longSessionTests;

//==============================================================================
// `DrumInsertTests --benchmark` : time spent inside processBlock with 8 hosted VST3 instruments
// playing a dense groove, for every common sample rate and buffer size. The test instrument does
// almost no DSP, so this measures Drum Insert's own cost (scheduling, routing, mixing, hosting).
int runBenchmark()
{
    const auto description = testInstrument();
    if (description.name.isEmpty())
        return 1;

    std::printf ("| Sample rate | Buffer | Average load | 99.9th percentile block | Worst block | Allocations |\n");
    std::printf ("|---|---|---|---|---|---|\n");

    for (auto sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        for (auto block : { 32, 64, 128, 256, 512 })
        {
            Rig rig (sr, block);
            for (int s = 0; s < 8; ++s)
                rig.load (s, description);
            denseGroove (rig.proc);
            for (int i = 0; i < 64; ++i) rig.block (false);

            const auto blocks = (int) (20.0 * sr / block);   // 20 s of audio
            double total = 0.0, worst = 0.0;
            std::vector<double> times;
            times.reserve ((size_t) blocks);
            AllocationTracker::reset();
            for (int i = 0; i < blocks; ++i)
            {
                const auto t0 = juce::Time::getHighResolutionTicks();
                rig.block (true);
                const auto secs = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
                total += secs;
                times.push_back (secs);
                worst = juce::jmax (worst, secs);
            }

            const auto blockSeconds = block / sr;
            const auto allocations = AllocationTracker::count();   // read before sorting below
            std::sort (times.begin(), times.end());
            const auto p999 = times[(size_t) ((times.size() - 1) * 0.999)];
            std::printf ("| %.1f kHz | %d | %.2f%% | %.1f%% | %.1f%% | %lld |\n", sr / 1000.0, block,
                         100.0 * total / (blocks * blockSeconds), 100.0 * p999 / blockSeconds,
                         100.0 * worst / blockSeconds,
                         allocations);
            std::fflush (stdout);
        }
    }
    return 0;
}

//==============================================================================
class MidiOutTests final : public juce::UnitTest
{
public:
    MidiOutTests() : juce::UnitTest ("MIDI output for instruments elsewhere in the DAW", "midiout") {}

    static int laneUid (DrumInsertProcessor& p, DrumRole role)
    {
        for (auto& l : p.getEditorModel().getMap().getLanes())
            if (l.role == role)
                return l.uid;
        return 0;
    }

    /** Plays `blocks` blocks and returns every MIDI event the plugin sent out, with absolute sample times. */
    static std::vector<std::pair<juce::int64, juce::MidiMessage>> play (Rig& rig, int blocks)
    {
        std::vector<std::pair<juce::int64, juce::MidiMessage>> out;
        for (int b = 0; b < blocks; ++b)
        {
            const auto start = rig.samplePos;
            rig.midi.clear();
            rig.block (false);
            for (const auto meta : rig.midi)
                out.emplace_back (start + meta.samplePosition, meta.getMessage());
        }
        rig.midi.clear();
        return out;
    }

    void runTest() override
    {
        beginTest ("Off by default: nothing is sent, and DAW input is never echoed");
        {
            Rig rig (48000.0, 256, false);
            expect (rig.proc.producesMidi());
            rig.midi.addEvent (juce::MidiMessage::noteOn (1, 36, (juce::uint8) 100), 0);
            rig.block (false);
            expect (rig.midi.isEmpty());
            expect (play (rig, 200).empty());
        }

        beginTest ("The drum part goes out re-mapped to SSD5's notes, sample-accurate, with note-offs");
        {
            Rig rig (48000.0, 256, false);
            auto& p = rig.proc;
            const auto kick = laneUid (p, DrumRole::kick), openHat = laneUid (p, DrumRole::hihatOpen),
                       crash = laneUid (p, DrumRole::crash1), snare = laneUid (p, DrumRole::snare);
            p.getEditorModel().perform ("part", [&] (DrumDocument& d, DrumMap&)
            {
                d.clear();
                d.add ({ 0, kick, 0.0, 0.25, 110 });
                d.add ({ 0, crash, 0.0, 0.25, 120 });
                d.add ({ 0, openHat, 1.0, 0.25, 90 });
                d.add ({ 0, snare, 2.0, 0.25, 100 });
            });

            p.setMidiOutSettings ({ true, -1, "ssd5-original", 10 });
            const auto events = play (rig, 220);   // 56,320 samples: beats 1-3 at 120 bpm

            auto onAt = [&] (int note) -> juce::int64
            {
                for (auto& [t, m] : events)
                    if (m.isNoteOn() && m.getNoteNumber() == note)
                        return t;
                return -1;
            };
            auto offCount = [&] (int note)
            {
                int c = 0;
                for (auto& [t, m] : events)
                    if (m.isNoteOff() && m.getNoteNumber() == note)
                        ++c;
                return c;
            };

            expectEquals (onAt (36), (juce::int64) 0, "kick on SSD5 Kick Center (36)");
            expectEquals (onAt (55), (juce::int64) 0, "crash on SSD5 Crash Left Edge (55), not GM 49");
            expectEquals (onAt (70), (juce::int64) 24000, "open hat on SSD5 Tip Open 2 (70) at beat 2");
            expectEquals (onAt (38), (juce::int64) 48000, "snare on 38 at beat 3");
            expectEquals (onAt (49), (juce::int64) -1, "nothing on the GM crash note");
            expectEquals (onAt (46), (juce::int64) -1, "nothing on the GM open-hat note");
            expectEquals (offCount (36), 1);
            expectEquals (offCount (70), 1);

            bool allOnChannel10 = true;
            for (auto& [t, m] : events)
                allOnChannel10 = allOnChannel10 && m.getChannel() == 10;
            expect (allOnChannel10);

            beginTest ("\"Same part as slot N\": only that slot's lanes are sent");
            p.getEditorModel().perform ("crash to slot 2", [&] (DrumDocument&, DrumMap& m)
            {
                for (auto l : m.getLanes()) if (l.role == DrumRole::crash1) { l.slot = 1; m.updateLane (l); }
            });
            p.setMidiOutSettings ({ true, 0, "ssd5-original", 1 });
            rig.ppq = 0.0;
            const auto slot1 = play (rig, 20);
            bool sawKick = false, sawCrash = false;
            for (auto& [t, m] : slot1)
            {
                sawKick = sawKick || (m.isNoteOn() && m.getNoteNumber() == 36 && m.getChannel() == 1);
                sawCrash = sawCrash || (m.isNoteOn() && m.getNoteNumber() == 55);
            }
            expect (sawKick);
            expect (! sawCrash);

            beginTest ("Stopping the transport ends every note that went out");
            rig.ppq = 0.0;
            rig.midi.clear();
            rig.block (false);                 // kick note-on at 0 (lasts 1/4 beat)
            rig.midi.clear();
            rig.playing = false;
            const auto stopEvents = play (rig, 2);
            bool kickOff = false;
            for (auto& [t, m] : stopEvents)
                kickOff = kickOff || (m.isNoteOff() && m.getNoteNumber() == 36);
            expect (kickOff);

            beginTest ("Settings are saved with the project");
            juce::MemoryBlock state;
            p.getStateInformation (state);
            Rig other (48000.0, 256, false);
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            const auto restored = other.proc.getMidiOutSettings();
            expect (restored.enabled);
            expectEquals (restored.sourceSlot, 0);
            expectEquals (restored.layoutId, juce::String ("ssd5-original"));
            expectEquals (restored.channel, 1);

            beginTest ("No allocation in the audio thread while sending MIDI out");
            rig.playing = true;
            rig.midi.ensureSize (4096);
            denseGroove (p);
            p.setMidiOutSettings ({ true, -1, "ssd5-original", 10 });
            for (int i = 0; i < 8; ++i) { rig.midi.clear(); rig.block (false); }
            AllocationTracker::reset();
            for (int i = 0; i < 3000; ++i)
            {
                rig.midi.clear();
                rig.block (true);
            }
            expectEquals (AllocationTracker::count(), 0LL);
        }
    }
};

static MidiOutTests midiOutTests;

//==============================================================================
namespace
{
juce::MouseEvent auditionEvent (juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (source, pos, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                             juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                             juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                             juce::MouseInputSource::defaultTiltY, &c, &c, now, downPos, now, 1,
                             pos.getDistanceFrom (downPos) > 3.0f);
}
}

class AuditionTests final : public juce::UnitTest
{
public:
    AuditionTests() : juce::UnitTest ("Hearing notes as they are clicked in the editor", "audition") {}

    static std::vector<juce::MidiMessage> sent (Rig& rig, int blocks)
    {
        std::vector<juce::MidiMessage> out;
        for (int b = 0; b < blocks; ++b)
        {
            rig.midi.clear();
            rig.block (false);
            for (const auto meta : rig.midi)
                out.push_back (meta.getMessage());
        }
        rig.midi.clear();
        return out;
    }

    void runTest() override
    {
        const auto description = testInstrument();

        beginTest ("Clicking a drum plays it through the slot's instrument at once, with the transport stopped");
        {
            Rig rig (48000.0, 256, false);
            expect (rig.load (0, description));
            rig.playing = false;
            for (int i = 0; i < 4; ++i) rig.block (false);
            expectLessThan (rig.peak(), 1.0e-6f);

            const auto kick = MidiOutTests::laneUid (rig.proc, DrumRole::kick);
            rig.proc.auditionLane (kick, 100);
            rig.block (false);
            expectGreaterThan (rig.peak(), 0.1f, "heard in the very next audio block");

            // It ends by itself after the audition length (0.25 s = 12,000 samples).
            for (int i = 0; i < 47; ++i) rig.block (false);       // 48 blocks = 12,288 samples
            rig.block (false);
            expectLessThan (rig.peak(), 1.0e-6f, "note-off sent, nothing left ringing");

            beginTest ("\"Hear\" off: clicks are silent");
            rig.proc.setAuditionEnabled (false);
            rig.proc.auditionLane (kick, 100);
            rig.block (false);
            expectLessThan (rig.peak(), 1.0e-6f);
            rig.proc.setAuditionEnabled (true);
        }

        beginTest ("Real mouse clicks in the drum grid: new hits and existing notes are heard; dragging to another drum plays that drum");
        {
            Rig rig (48000.0, 256, false);
            rig.playing = false;
            auto& p = rig.proc;
            p.setMidiOutSettings ({ true, -1, "same", 10 });      // makes every audition visible as MIDI
            DrumGridComponent grid (p);
            grid.setSize (1200, 640);

            const auto& map = p.getEditorModel().getMap();
            const auto snareUid = MidiOutTests::laneUid (p, DrumRole::snare);
            const auto snareRow = map.indexOf (snareUid);
            const auto snareNote = map.findLane (snareUid)->note;
            const auto pos = juce::Point<float> (grid.ppqToX (1.1) + 3.0f, grid.rowToY (snareRow) + 12.0f);

            grid.mouseDown (auditionEvent (grid, pos, pos));
            auto events = sent (rig, 1);
            grid.mouseUp (auditionEvent (grid, pos, pos));
            expect (! events.empty() && events[0].isNoteOn() && events[0].getNoteNumber() == snareNote,
                    "snare heard on mouse-down, before the button is released");
            expectEquals ((int) p.getEditorModel().getDocument().getNotes().size(), 1, "and the hit was added");
            sent (rig, 60);   // let it end

            // Click the existing note: heard with its own velocity.
            p.getEditorModel().perform ("vel", [] (DrumDocument& d, DrumMap&)
            {
                auto n = d.getNotes()[0]; d.remove ({ n.id }); n.velocity = 77; d.add (n);
            });
            const auto onNote = juce::Point<float> (grid.ppqToX (p.getEditorModel().getDocument().getNotes()[0].start) + 3.0f,
                                                    grid.rowToY (snareRow) + 12.0f);
            grid.mouseDown (auditionEvent (grid, onNote, onNote));
            events = sent (rig, 1);
            expect (! events.empty() && events[0].getNoteNumber() == snareNote && events[0].getVelocity() == 77);

            // Drag it down one row: the drum on that row is heard.
            const auto nextLane = map.getLanes()[(size_t) snareRow + 1];
            const auto below = onNote.translated (0.0f, grid.rowToY (snareRow + 1) - grid.rowToY (snareRow));
            for (int i = 1; i <= 8; ++i)
                grid.mouseDrag (auditionEvent (grid, onNote + (below - onNote) * ((float) i / 8.0f), onNote));
            grid.mouseUp (auditionEvent (grid, below, onNote));
            events = sent (rig, 2);
            bool heardNext = false;
            for (auto& m : events)
                heardNext = heardNext || (m.isNoteOn() && m.getNoteNumber() == nextLane.note);
            expect (heardNext, "heard " + nextLane.name + " while dragging onto it");
        }

        beginTest ("Auditions reach MIDI Out re-mapped (SSD5 on another track hears the click too)");
        {
            Rig rig (48000.0, 256, false);
            rig.playing = false;
            rig.proc.setMidiOutSettings ({ true, -1, "ssd5-original", 10 });
            rig.proc.auditionLane (MidiOutTests::laneUid (rig.proc, DrumRole::crash1), 110);
            const auto events = sent (rig, 60);
            expect (events.size() == 2 && events[0].isNoteOn() && events[0].getNoteNumber() == 55
                    && events[0].getChannel() == 10 && events[1].isNoteOff() && events[1].getNoteNumber() == 55,
                    "crash goes out as SSD5's Crash Left Edge (55), then its note-off");
        }

        beginTest ("Rapid clicking while playing: no allocation, no hanging notes");
        {
            Rig rig (48000.0, 128, false);
            expect (rig.load (0, description));
            rig.midi.ensureSize (4096);
            rig.proc.setMidiOutSettings ({ true, -1, "ssd5-original", 10 });
            denseGroove (rig.proc);
            for (int i = 0; i < 8; ++i) rig.block (false);

            const auto lanes = rig.proc.getEditorModel().getMap().getLanes();
            AllocationTracker::reset();
            for (int i = 0; i < 2000; ++i)
            {
                if (i % 3 == 0)
                    rig.proc.auditionLane (lanes[(size_t) i % lanes.size()].uid, 100);   // message thread side
                rig.midi.clear();
                rig.block (true);
            }
            expectEquals (AllocationTracker::count(), 0LL);

            rig.playing = false;
            for (int i = 0; i < 200; ++i) { rig.midi.clear(); rig.block (false); }   // > audition length
            for (int i = 0; i < 8; ++i) rig.block (false);
            expectLessThan (rig.peak(), 1.0e-6f, "instrument silent after stop + audition time");
        }
    }
};

static AuditionTests auditionTests;
