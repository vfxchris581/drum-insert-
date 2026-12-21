// End-to-end tests of the defining feature: real VST3 instruments hosted in the rack,
// driven by the MIDI engine, with their audio returned through Drum Insert's outputs.
// The hosted plugin is the DI Test Instrument VST3 built alongside these tests and loaded
// through the same code path as any third-party instrument.

#include "core/KitLayouts.h"
#include <set>
#include <map>
#include "plugin/PluginProcessor.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <thread>

using namespace di;

namespace
{
bool waitUntil (const std::function<bool()>& condition, int timeoutMs = 15000)
{
    const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (! condition())
    {
        if (juce::Time::getMillisecondCounter() > end)
            return false;
        juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
    }
    return true;
}

struct TestPlayHead final : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

juce::AudioProcessorParameter* findParam (juce::AudioPluginInstance& plugin, const juce::String& name)
{
    for (auto* p : plugin.getParameters())
        if (p->getName (64) == name)
            return p;
    return nullptr;
}

/** Builds hosted-plugin state the way a user would: create the instrument through the host
    wrapper, turn its controls, then ask it for its state (real VST3 state format). */
juce::MemoryBlock testInstrumentState (const juce::PluginDescription& d, int latency, float tag, int program = 0)
{
    juce::AudioPluginFormatManager fm;
    juce::addDefaultFormatsToManager (fm);
    juce::String error;
    auto plugin = fm.createPluginInstance (d, 48000.0, 512, error);
    juce::MemoryBlock block;

    if (plugin == nullptr)
        return block;

    if (auto* p = findParam (*plugin, "Latency"))
        p->setValueNotifyingHost ((float) latency / 4096.0f);
    if (auto* p = findParam (*plugin, "Tag"))
        p->setValueNotifyingHost (tag);
    plugin->setCurrentProgram (program);
    plugin->getStateInformation (block);
    return block;
}

float readTag (juce::AudioPluginInstance& plugin)
{
    auto* p = findParam (plugin, "Tag");
    return p != nullptr ? p->getValue() : -1.0f;
}

/** A processor plus a fake DAW transport. */
struct Session
{
    std::unique_ptr<DrumInsertProcessor> proc = std::make_unique<DrumInsertProcessor>();
    TestPlayHead playHead;
    double sampleRate;
    int blockSize;
    double bpm = 120.0;
    double ppq = 0.0;
    juce::int64 samplePos = 0;
    bool playing = true;
    juce::AudioBuffer<float> buffer;
    std::vector<std::vector<float>> recorded; // per output channel

    Session (double sr, int block, bool enableAuxOutputs) : sampleRate (sr), blockSize (block)
    {
        if (enableAuxOutputs)
        {
            auto layout = proc->getBusesLayout();
            for (int i = 1; i < layout.outputBuses.size(); ++i)
                layout.outputBuses.getReference (i) = juce::AudioChannelSet::stereo();
            proc->setBusesLayout (layout);
        }

        proc->setPlayHead (&playHead);
        proc->setRateAndBufferSizeDetails (sr, block);
        proc->prepareToPlay (sr, block);
        buffer.setSize (proc->getTotalNumOutputChannels(), juce::jmax (block * 4, 8192));
        recorded.resize ((size_t) proc->getTotalNumOutputChannels());
    }

    ~Session()
    {
        proc->releaseResources();
    }

    bool load (int slot, const juce::PluginDescription& d, const juce::MemoryBlock& state = {})
    {
        juce::String error = "pending";
        proc->getRack().loadPlugin (slot, d, [&error] (const juce::String& e) { error = e; }, state);
        return waitUntil ([&] { return error != "pending"; }) && error.isEmpty();
    }

    void processBlockOf (int n, juce::MidiBuffer& midi)
    {
        playHead.info = {};
        playHead.info.setIsPlaying (playing);
        playHead.info.setBpm (bpm);
        playHead.info.setPpqPosition (ppq);
        playHead.info.setTimeInSamples (samplePos);
        playHead.info.setTimeSignature (juce::AudioPlayHead::TimeSignature { 4, 4 });

        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), n);
        proc->processBlock (view, midi);

        for (int ch = 0; ch < view.getNumChannels(); ++ch)
            recorded[(size_t) ch].insert (recorded[(size_t) ch].end(), view.getReadPointer (ch), view.getReadPointer (ch) + n);

        if (playing)
            ppq += n * bpm / (60.0 * sampleRate);
        samplePos += n;
    }

    void render (juce::int64 numSamples, int customBlock = 0)
    {
        const int b = customBlock > 0 ? customBlock : blockSize;
        juce::MidiBuffer midi;
        juce::int64 done = 0;
        while (done < numSamples)
        {
            const auto n = (int) juce::jmin ((juce::int64) b, numSamples - done);
            midi.clear();
            processBlockOf (n, midi);
            done += n;
        }
    }

    /** Channel index of output bus `bus`, left side. Bus 0 = main, 1.. = slot outputs. */
    int busChannel (int bus) const { return proc->getChannelIndexInProcessBlockBuffer (false, bus, 0); }

    juce::int64 firstNonZero (int channel, juce::int64 from = 0) const
    {
        const auto& d = recorded[(size_t) channel];
        for (auto i = (size_t) from; i < d.size(); ++i)
            if (std::abs (d[i]) > 1.0e-6f)
                return (juce::int64) i;
        return -1;
    }

    bool allZeroFrom (int channel, juce::int64 from) const
    {
        const auto& d = recorded[(size_t) channel];
        for (auto i = (size_t) from; i < d.size(); ++i)
            if (std::abs (d[i]) > 1.0e-6f)
                return false;
        return true;
    }

    float at (int channel, juce::int64 i) const { return recorded[(size_t) channel][(size_t) i]; }
};
}

class HostingTests final : public juce::UnitTest
{
public:
    HostingTests() : juce::UnitTest ("Hosting real VST3 instruments", "hosting") {}

    juce::PluginDescription description;

    void runTest() override
    {
        beginTest ("The test instrument VST3 is found and described as an instrument");
        {
            const juce::File path (DI_TEST_INSTRUMENT_PATH);
            expect (path.exists(), "missing test plugin: " + path.getFullPathName());

            PluginScanManager scanner;
            scanner.setScannerExecutable ({}); // in-process for this check
            auto found = scanner.describeFile (path.getFullPathName());
            expectEquals (found.size(), 1);

            if (found.isEmpty())
                return;

            description = *found[0];
            expect (description.isInstrument);
            expectEquals (description.name, juce::String ("DI Test Instrument"));
            expectEquals (description.pluginFormatName, juce::String ("VST3"));
        }

       #ifdef DI_SCANNER_PATH
        beginTest ("Out-of-process scanner helper describes the plugin");
        {
            PluginScanManager scanner;
            scanner.setScannerExecutable (juce::File (DI_SCANNER_PATH));
            expect (scanner.isUsingOutOfProcessScanner());
            auto found = scanner.describeFile (juce::File (DI_TEST_INSTRUMENT_PATH).getFullPathName());
            expectEquals (found.size(), 1);
            if (! found.isEmpty())
                expect (found[0]->isInstrument);
        }
       #endif

        for (double rate : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
            for (int block : { 32, 64, 128, 256, 512 })
                fourInstrumentRouting (rate, block);

        mixToMainWithVolumeAndPan();
        largerBlockThanPrepared();
        bypassReleasesNotes();
        liveEditsDuringPlayback();
        dawMidiPassThrough();
        latencyCompensation();
        stateRoundTrip();
        missingPluginIsPreserved();
        presetsAreExposed();
        loadUnloadWhileAudioRuns();
        instrumentIsRecognisedOnLoad();
        testBuiltInKitLayouts();
        editorNotesPlayThroughRecognisedMap();
        editsWhileAudioRuns();
        oldSessionsStillOpen();
        multiOutputRouting();
    }

    void multiOutputRouting()
    {
        beginTest ("Each output of a multi-output instrument can go to its own Drum Insert output");
        Session s (48000.0, 256, true);
        auto& rack = s.proc->getRack();
        expect (s.load (0, description));

        const auto names = rack.getOutputBusNames (0);
        expectEquals (names.size(), 2);
        expectEquals (names[1], juce::String ("Cymbals"));

        Pattern p (4.0);
        p.setNotes ({ { 0.0, 0.5, 0, 36, 100 }, { 1.0, 0.5, 0, 64, 90 } });
        s.proc->setPattern (p);

        // Default: everything the instrument outputs follows the slot (Main).
        s.render (48000);
        const auto mainL = s.busChannel (0);
        expectWithinAbsoluteError (s.at (mainL, 10), 36 / 128.0f, 1.0e-5f);
        expectWithinAbsoluteError (s.at (mainL, 24000 + 10), 64 / 128.0f, 1.0e-5f, "second output summed into main by default");

        // Instrument output 2 -> Drum Insert Aux 9, output 1 stays on Main.
        rack.setBusRoute (0, 1, 9);
        const auto from = s.samplePos;   // next loop starts at 4 beats = 96000
        s.render (96000 + 48000 - from);
        const auto aux9 = s.busChannel (9);
        expectWithinAbsoluteError (s.at (mainL, 96000 + 10), 36 / 128.0f, 1.0e-5f);
        expectWithinAbsoluteError (s.at (mainL, 96000 + 24000 + 10), 0.0f, 1.0e-6f, "cymbal output no longer on main");
        expectWithinAbsoluteError (s.at (aux9, 96000 + 24000 + 10), 64 / 128.0f, 1.0e-5f, "cymbal output on Aux 9");
        expectWithinAbsoluteError (s.at (aux9 + 1, 96000 + 24000 + 10), 90 / 127.0f, 1.0e-5f);
        expectWithinAbsoluteError (s.at (aux9, 96000 + 10), 0.0f, 1.0e-6f);

        // Off silences that output.
        rack.setBusRoute (0, 1, busroute::off);
        s.render (2 * 96000 + 48000 - s.samplePos);
        for (int ch = 0; ch < s.proc->getTotalNumOutputChannels(); ++ch)
            expectWithinAbsoluteError (s.at (ch, 2 * 96000 + 24000 + 10), 0.0f, 1.0e-6f);

        beginTest ("Output routing is saved with the project");
        rack.setBusRoute (0, 1, 12);
        juce::MemoryBlock state;
        s.proc->getStateInformation (state);
        Session r (48000.0, 256, true);
        r.proc->setStateInformation (state.getData(), (int) state.getSize());
        expect (waitUntil ([&] { return ! r.proc->getRack().isBusy(); }));
        expectEquals (r.proc->getRack().getBusRoute (0, 1), 12);
        expectEquals (r.proc->getRack().getBusRoute (0, 0), busroute::followSlot);
    }

    //==============================================================================
    static int laneNote (const DrumMap& map, DrumRole role)
    {
        for (const auto& l : map.getLanes())
            if (l.role == role)
                return l.note;
        return -1;
    }

    void testBuiltInKitLayouts()
    {
        beginTest ("SSD5 layout: copied from SSD5's \"SSD5 Original\" map page");
        {
            const auto* ssd5 = findKitLayout ("ssd5-original");
            expect (ssd5 != nullptr);
            if (ssd5 == nullptr)
                return;

            std::map<int, juce::String> byNote;
            std::set<DrumRole> roles;
            for (const auto& e : ssd5->entries)
            {
                expect (byNote.count (e.note) == 0, "note used twice: " + juce::String (e.note));
                byNote[e.note] = e.name;
                if (e.role != DrumRole::none)
                {
                    expect (roles.count (e.role) == 0, "role used twice: " + toString (e.role));
                    roles.insert (e.role);
                }
            }

            // Spot checks against the screenshots, across the whole range.
            expectEquals (byNote[36], juce::String ("Kick Center"));
            expectEquals (byNote[35], juce::String ("Kick Double"));
            expectEquals (byNote[38], juce::String ("Snare Center"));
            expectEquals (byNote[40], juce::String ("Snare Rimshot"));
            expectEquals (byNote[33], juce::String ("Snare Rimshot Edge"));
            expectEquals (byNote[67], juce::String ("Hi-Hat Tip Closed"));
            expectEquals (byNote[72], juce::String ("Hi-Hat Pedal"));
            expectEquals (byNote[73], juce::String ("Hi-Hat Footsplash"));
            expectEquals (byNote[60], juce::String ("Hi-Hat Shank Closed Tight"));
            expectEquals (byNote[48], juce::String ("Rack Tom 1 Center"));
            expectEquals (byNote[41], juce::String ("Floor Tom 2 Center"));
            expectEquals (byNote[12], juce::String ("Floor Tom 2 Rimclick"));
            expectEquals (byNote[55], juce::String ("Crash Left Edge"));
            expectEquals (byNote[57], juce::String ("Crash Right Edge"));
            expectEquals (byNote[31], juce::String ("China Edge"));
            expectEquals (byNote[49], juce::String ("Splash Choke"));
            expectEquals (byNote[53], juce::String ("Ride Bell"));
            expectEquals (byNote[95], juce::String ("XL Cymbal Tip"));
            expectEquals (byNote[84], juce::String ("Bell Right"));
            expectEquals ((int) byNote.size(), 72);

            for (auto r : { DrumRole::kick, DrumRole::snare, DrumRole::snareSideStick, DrumRole::snareRimshot,
                            DrumRole::hihatClosed, DrumRole::hihatPedal, DrumRole::hihatOpen,
                            DrumRole::tom1, DrumRole::tom2, DrumRole::tom3, DrumRole::floorTom1, DrumRole::floorTom2,
                            DrumRole::crash1, DrumRole::crash2, DrumRole::china, DrumRole::splash,
                            DrumRole::ride, DrumRole::rideBell })
                expect (roles.count (r) == 1, "SSD5 layout covers " + toString (r));

            expect (findKitLayoutForPlugin ("SSDSampler5", "Steven Slate") == ssd5);
            expect (findKitLayoutForPlugin ("SSD5", "Steven Slate Audio") == ssd5);
            expect (findKitLayoutForPlugin ("Steven Slate Drums 5", "Slate Digital") == ssd5);
            expect (findKitLayoutForPlugin ("Kontakt 8", "Native Instruments") == nullptr);
            expect (findKitLayoutForPlugin ("Superior Drummer 3", "Toontrack") == nullptr);
        }

        beginTest ("All built-in layouts: unique notes and roles, every kit has the core drums, grouped by maker");
        {
            const auto& all = builtInKitLayouts();
            expectGreaterOrEqual ((int) all.size(), 148, "SSD5 + 147 libraries from the remidi catalog");
            std::set<juce::String> ids;
            for (const auto& k : all)
            {
                expect (ids.insert (k.id).second, "id used twice: " + k.id);
                expect (k.name.isNotEmpty() && k.vendor.isNotEmpty(), k.id);
                std::set<int> notes;
                std::set<DrumRole> roles;
                std::set<juce::String> names;
                for (const auto& e : k.entries)
                {
                    expect (juce::isPositiveAndBelow (e.note, 128), k.id);
                    expect (notes.insert (e.note).second, k.id + " note twice: " + juce::String (e.note));
                    expect (names.insert (e.name).second, k.id + " name twice: " + e.name);
                    if (e.role != DrumRole::none)
                        expect (roles.insert (e.role).second, k.id + " role twice: " + toString (e.role));
                }
                for (auto r : { DrumRole::kick, DrumRole::snare, DrumRole::hihatClosed, DrumRole::crash1, DrumRole::tom1, DrumRole::ride })
                    expect (roles.count (r) == 1, k.id + " has no " + toString (r));
            }
            const auto vendors = kitLayoutVendors();
            for (auto v : { "Toontrack", "GetGood Drums", "MixWave", "RS Drums", "Native Instruments", "Steven Slate Drums", "Room Sound" })
                expect (vendors.contains (v), v);

            // Spot checks against Metalidim's factory maps.
            const auto sd3 = findKitLayout ("superior_drummer3")->toInstrumentMap ({});
            expectEquals (sd3.noteFor (DrumRole::kick), 36);
            expectEquals (sd3.noteFor (DrumRole::hihatClosed), 61);
            expectEquals (sd3.noteFor (DrumRole::hihatPedal), 21);
            expectEquals (sd3.noteFor (DrumRole::ride), 51);
            expectEquals (sd3.noteFor (DrumRole::tom1), 48);
            expect (findKitLayout ("ssd5") == nullptr, "SSD5 comes from its own verified table, not twice");
            expect (findKitLayout ("ssd5-original") != nullptr);
        }

        beginTest ("RS Drums layouts (Monarch, Monarch GM preset, Fairview, Sandnes): complete and consistent");
        {
            struct Expect { const char* id; int kick, snare, hatClosed, hatOpen, crash1, china, ride, tom1, floorTom1; };
            // Same notes as Metalidim's factory maps for these kits.
            const Expect expected[] = {
                { "rsdrums_monarch",    24, 26, 43, 46, 49, 56, 62, 38, 35 },
                { "rsdrums_monarch_gm", 36, 38, 54, 46, 49, 52, 59, 50, 43 },
                { "rsdrums_fairview",   24, 26, 43, 46, 49, 58, 63, 38, 35 },
                { "rsdrums_sandnes",    24, 26, 43, 46, 49, 56, 62, 38, 36 },
            };
            for (const auto& e : expected)
            {
                const auto* k = findKitLayout (e.id);
                expect (k != nullptr, e.id);
                if (k == nullptr)
                    continue;
                expect (k->name.startsWith ("RS Drums - "), k->name);
                expect (k->matchesPlugin == nullptr, "chosen by hand: these run inside Kontakt");
                const auto m = k->toInstrumentMap ("Kontakt");
                std::set<int> notes;
                std::set<DrumRole> roles;
                for (const auto& entry : k->entries)
                {
                    expect (notes.insert (entry.note).second, juce::String (e.id) + " note twice: " + juce::String (entry.note));
                    if (entry.role != DrumRole::none)
                        expect (roles.insert (entry.role).second, juce::String (e.id) + " role twice: " + toString (entry.role));
                }
                expectGreaterOrEqual ((int) k->entries.size(), 25, e.id);
                expectEquals (m.noteFor (DrumRole::kick), e.kick, e.id);
                expectEquals (m.noteFor (DrumRole::snare), e.snare, e.id);
                expectEquals (m.noteFor (DrumRole::hihatClosed), e.hatClosed, e.id);
                expectEquals (m.noteFor (DrumRole::hihatOpen), e.hatOpen, e.id);
                expectEquals (m.noteFor (DrumRole::crash1), e.crash1, e.id);
                expectEquals (m.noteFor (DrumRole::china), e.china, e.id);
                expectEquals (m.noteFor (DrumRole::ride), e.ride, e.id);
                expectEquals (m.noteFor (DrumRole::tom1), e.tom1, e.id);
                expectEquals (m.noteFor (DrumRole::floorTom1), e.floorTom1, e.id);
            }
        }

        beginTest ("SSD5 is recognised by name and gets its layout automatically");
        {
            juce::TemporaryFile tempDir;
            tempDir.getFile().createDirectory();
            Session s (48000.0, 256, false);
            s.proc->setRecognizer (std::make_unique<InstrumentRecognizer> (tempDir.getFile()));
            auto& model = s.proc->getEditorModel();

            juce::String error = "pending";
            s.proc->loadInstrument (1, description, [&error] (const juce::String& e) { error = e; });
            expect (waitUntil ([&] { return error != "pending"; }) && error.isEmpty(), error);
            auto* plugin = s.proc->getRack().getPluginInstance (1);
            expect (plugin != nullptr);
            if (plugin == nullptr)
                return;

            // The real SSD5 can't run in CI: ask the recogniser about the loaded instance as if
            // it were SSD5. (Recognition goes by the plugin's name and maker.)
            auto asSsd5 = description;
            asSsd5.name = "SSDSampler5";
            asSsd5.manufacturerName = "Steven Slate";
            auto& recognizer = s.proc->getRecognizer();
            auto result = recognizer.recognise (*plugin, asSsd5);
            expect (result.map.source == InstrumentMap::Source::builtInLayout);
            expect (result.map.describeSource().contains ("SSD5 Original"), result.map.describeSource());
            expectEquals (result.map.noteFor (DrumRole::hihatClosed), 67);

            beginTest ("Choosing the SSD5 layout moves every lane to SSD5's notes");
            model.perform ("All lanes to slot 2", [] (DrumDocument&, DrumMap& m) { m.setAllLanesSlot (1); });
            expect (s.proc->applyKitLayout (1, "ssd5-original"));
            const auto info = s.proc->getSlotMapInfo (1);
            expect (info.source.contains ("SSD5 Original"), info.source);
            expect (info.verified);
            expectEquals (laneNote (model.getMap(), DrumRole::kick), 36);
            expectEquals (laneNote (model.getMap(), DrumRole::snare), 38);
            expectEquals (laneNote (model.getMap(), DrumRole::hihatClosed), 67);
            expectEquals (laneNote (model.getMap(), DrumRole::hihatOpen), 70);
            expectEquals (laneNote (model.getMap(), DrumRole::hihatPedal), 72);
            expectEquals (laneNote (model.getMap(), DrumRole::crash1), 55);
            expectEquals (laneNote (model.getMap(), DrumRole::crash2), 57);
            expectEquals (laneNote (model.getMap(), DrumRole::china), 31);
            expectEquals (laneNote (model.getMap(), DrumRole::splash), 50);
            expectEquals (laneNote (model.getMap(), DrumRole::tom1), 48);
            expectEquals (laneNote (model.getMap(), DrumRole::floorTom2), 41);

            beginTest ("Choosing RS Drums - Monarch for a Kontakt slot moves the lanes to Monarch's notes");
            expect (s.proc->applyKitLayout (1, "rsdrums_monarch"));
            expect (s.proc->getSlotMapInfo (1).source.contains ("RS Drums - Monarch"));
            expectEquals (laneNote (model.getMap(), DrumRole::kick), 24);
            expectEquals (laneNote (model.getMap(), DrumRole::snare), 26);
            expectEquals (laneNote (model.getMap(), DrumRole::hihatClosed), 43);
            expectEquals (laneNote (model.getMap(), DrumRole::crash2), 54);
            expectEquals (laneNote (model.getMap(), DrumRole::floorTom2), 33);

            beginTest ("General MIDI can be chosen back, and unknown layouts are refused");
            expect (s.proc->applyKitLayout (1, {}));
            expect (s.proc->getSlotMapInfo (1).source.startsWith ("General MIDI"));
            expectEquals (laneNote (model.getMap(), DrumRole::hihatOpen), 46);
            expect (! s.proc->applyKitLayout (1, "no-such-layout"));

            beginTest ("A map saved by the user still wins over the built-in layout");
            auto mine = findKitLayout ("ssd5-original")->toInstrumentMap ("SSD5");
            for (auto& e : mine.entries) if (e.role == DrumRole::kick) e.note = 35;
            expect (recognizer.saveUserMap (InstrumentRecognizer::keyFor (asSsd5), mine));
            result = recognizer.recognise (*plugin, asSsd5);
            expect (result.map.source == InstrumentMap::Source::savedByUser);
            expectEquals (result.map.noteFor (DrumRole::kick), 35);
        }
    }

    void instrumentIsRecognisedOnLoad()
    {
        beginTest ("Loading an instrument re-maps the editor lanes to the notes it reports");

        juce::TemporaryFile tempDir;
        tempDir.getFile().createDirectory();
        Session s (48000.0, 256, false);
        s.proc->setRecognizer (std::make_unique<InstrumentRecognizer> (tempDir.getFile()));
        auto& model = s.proc->getEditorModel();

        juce::String error = "pending";
        s.proc->loadInstrument (0, description, [&error] (const juce::String& e) { error = e; });
        expect (waitUntil ([&] { return error != "pending"; }) && error.isEmpty());

        const auto info = s.proc->getSlotMapInfo (0);
        expect (info.verified);
        expect (info.source.contains ("reported by the instrument"), info.source);
        expectEquals (laneNote (model.getMap(), DrumRole::kick), 24);
        expectEquals (laneNote (model.getMap(), DrumRole::snare), 26);
        expectEquals (laneNote (model.getMap(), DrumRole::snareRimshot), 27);
        expectEquals (laneNote (model.getMap(), DrumRole::hihatClosed), 60);
        expectEquals (laneNote (model.getMap(), DrumRole::hihatOpen), 61);
        expectEquals (laneNote (model.getMap(), DrumRole::hihatPedal), 62);
        expectEquals (laneNote (model.getMap(), DrumRole::tom1), 70);
        expectEquals (laneNote (model.getMap(), DrumRole::floorTom1), 72);
        expectEquals (laneNote (model.getMap(), DrumRole::crash2), 81);
        expectEquals (laneNote (model.getMap(), DrumRole::ride), 84);
        expectEquals (laneNote (model.getMap(), DrumRole::rideBell), 85);
        expect (info.unmatchedLanes.contains ("Splash"), "kit pieces the instrument lacks are reported");
        expectEquals (laneNote (model.getMap(), DrumRole::splash), 55, "...and keep their note");
        expect (model.canUndo(), "the automatic re-map can be undone");

        beginTest ("A map the user saved for an instrument wins over its reported names");
        {
            model.perform ("Change kick", [] (DrumDocument&, DrumMap& m)
            {
                for (auto l : m.getLanes()) if (l.role == DrumRole::kick) { l.note = 25; m.updateLane (l); }
            });
            expect (s.proc->saveInstrumentMap (0).isEmpty());
            model.perform ("Reset kick", [] (DrumDocument&, DrumMap& m)
            {
                for (auto l : m.getLanes()) if (l.role == DrumRole::kick) { l.note = 36; m.updateLane (l); }
            });

            error = "pending";
            s.proc->loadInstrument (0, description, [&error] (const juce::String& e) { error = e; });
            expect (waitUntil ([&] { return error != "pending"; }) && error.isEmpty());
            expectEquals (laneNote (model.getMap(), DrumRole::kick), 25);
            expect (s.proc->getSlotMapInfo (0).source.contains ("saved"), s.proc->getSlotMapInfo (0).source);

            s.proc->reapplyInstrumentMap (0, true);   // "re-read from instrument"
            expectEquals (laneNote (model.getMap(), DrumRole::kick), 24);
        }

        beginTest ("Adding a lane for every sound the instrument lists");
        {
            const auto before = model.getMap().getNumLanes();
            const auto added = s.proc->addLanesForInstrument (0);
            expectEquals (added, 1, "only 'Snare Flam' (28) has no lane yet");
            expectEquals (model.getMap().getNumLanes(), before + 1);
            expect (model.getMap().findLaneFor (0, 28) != nullptr);
        }

        tempDir.getFile().deleteRecursively();
    }

    void editorNotesPlayThroughRecognisedMap()
    {
        beginTest ("Notes drawn in the editor play the right sound on the hosted instrument");

        juce::TemporaryFile tempDir;
        tempDir.getFile().createDirectory();
        Session s (48000.0, 128, false);
        s.proc->setRecognizer (std::make_unique<InstrumentRecognizer> (tempDir.getFile()));
        auto& model = s.proc->getEditorModel();

        juce::String error = "pending";
        s.proc->loadInstrument (0, description, [&error] (const juce::String& e) { error = e; });
        expect (waitUntil ([&] { return error != "pending"; }) && error.isEmpty());

        int kickLane = 0, snareLane = 0;
        for (const auto& l : model.getMap().getLanes())
        {
            if (l.role == DrumRole::kick) kickLane = l.uid;
            if (l.role == DrumRole::snare) snareLane = l.uid;
        }

        model.perform ("Draw", [&] (DrumDocument& d, DrumMap&)
        {
            d.add ({ 0, kickLane, 0.0, 0.5, 127 });
            d.add ({ 0, snareLane, 1.0, 0.5, 100 });
        });

        s.render (36000);
        expectWithinAbsoluteError (s.at (0, 10), 24 / 128.0f, 1.0e-5f, "kick -> instrument's note 24");
        expectWithinAbsoluteError (s.at (0, 24000 + 10), 26 / 128.0f, 1.0e-5f, "snare -> instrument's note 26");

        // Live edit during playback: change the snare's velocity, then hear it next loop.
        model.perform ("Velocity", [&] (DrumDocument& d, DrumMap&)
        {
            NoteIds ids;
            for (const auto& n : d.getNotes()) if (n.lane == snareLane) ids.insert (n.id);
            edit::setVelocity (d, ids, 50);
        });
        // The loop is 4 bars = 16 beats = 384000 samples at 120 bpm / 48 kHz.
        const auto loop2Snare = (juce::int64) (16 * 24000 + 24000 + 10);
        s.render (loop2Snare + 100 - s.samplePos);
        expectWithinAbsoluteError (s.at (1, loop2Snare), 50 / 127.0f, 1.0e-5f, "edited velocity heard on the next loop");
        tempDir.getFile().deleteRecursively();
    }

    void editsWhileAudioRuns()
    {
        beginTest ("Heavy editing, undo and redo while the audio thread runs");
        Session s (48000.0, 64, false);
        expect (s.load (0, description));
        auto& model = s.proc->getEditorModel();
        std::atomic<bool> stop { false };

        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (s.proc->getTotalNumOutputChannels(), 64);
            juce::MidiBuffer midi;
            juce::int64 pos = 0;
            while (! stop)
            {
                s.playHead.info.setIsPlaying (true);
                s.playHead.info.setBpm (240.0);
                s.playHead.info.setTimeInSamples (pos);
                s.playHead.info.setPpqPosition (pos * 240.0 / (60.0 * 48000.0));
                midi.clear();
                s.proc->processBlock (buffer, midi);
                pos += 64;
            }
        });

        juce::Random rng (99);
        for (int i = 0; i < 400; ++i)
        {
            const auto lanes = model.getMap().getLanes();
            const auto lane = lanes[(size_t) rng.nextInt ((int) lanes.size())].uid;

            switch (rng.nextInt (6))
            {
                case 0: model.perform ("add", [&] (DrumDocument& d, DrumMap&) { d.add ({ 0, lane, rng.nextInt (64) * 0.25, 0.25, 1 + rng.nextInt (127) }); }); break;
                case 1: model.selectAll(); model.deleteSelection(); break;
                case 2: model.undo(); break;
                case 3: model.redo(); break;
                case 4: model.perform ("q", [&] (DrumDocument& d, DrumMap&) { edit::quantize (d, edit::allNotes (d), 0.5, 1.0, 0.3); }); break;
                case 5: model.perform ("len", [&] (DrumDocument& d, DrumMap&) { edit::setLoopLength (d, 4.0 * (1 + rng.nextInt (4)), true); }); break;
            }

            s.proc->getRack().collectGarbage();
        }

        stop = true;
        audio.join();
        expect (true);
    }

    void oldSessionsStillOpen()
    {
        beginTest ("Sessions saved before the editor existed open with their loop intact");
        Pattern p (4.0);
        p.setNotes ({ { 0.0, 0.25, 0, 36, 100 }, { 1.0, 0.25, 0, 38, 90 } });

        juce::ValueTree root ("DRUMINSERT");
        root.setProperty ("version", 1, nullptr);
        root.appendChild (p.toValueTree(), nullptr);
        juce::MemoryBlock block;
        juce::AudioProcessor::copyXmlToBinary (*root.createXml(), block);

        Session s (48000.0, 256, false);
        s.proc->setStateInformation (block.getData(), (int) block.getSize());
        expect (s.proc->getPattern().getNotes() == p.getNotes());
        expectEquals ((int) s.proc->getEditorModel().getDocument().getNotes().size(), 2);
    }

    //==============================================================================
    void fourInstrumentRouting (double rate, int block)
    {
        beginTest ("4 hosted instruments, own outputs, sample-accurate: " + juce::String (rate) + " Hz / "
                   + juce::String (block) + " samples");

        Session s (rate, block, true);
        auto& rack = s.proc->getRack();

        for (int i = 0; i < 4; ++i)
        {
            expect (s.load (i, description), "load failed in slot " + juce::String (i + 1));
            rack.setMidiChannel (i, i + 1);
            rack.setOutputRoute (i, OutputRoute::auxOnly);
        }

        Pattern p (4.0);
        std::vector<PatternNote> notes;
        for (int i = 0; i < 4; ++i)
            notes.push_back ({ 0.5 + i * 0.25, 0.25, i, 36 + i, 100 - i * 10 });
        p.setNotes (notes);
        s.proc->setPattern (p);

        s.render ((juce::int64) (rate * 1.5));

        for (int i = 0; i < 4; ++i)
        {
            const auto ch = s.busChannel (i + 1);
            // Events land on the sample nearest their exact time (an exact half-sample tie may go either way).
            const auto exactStart = (0.5 + i * 0.25) * rate * 0.5;
            const auto expectedEnd = (juce::int64) std::ceil (exactStart + 0.25 * rate * 0.5 + 0.5);
            const auto onset = s.firstNonZero (ch);

            expect (onset >= 0 && std::abs ((double) onset - exactStart) <= 0.5,
                    "slot " + juce::String (i + 1) + " onset " + juce::String (onset) + ", exact " + juce::String (exactStart));
            if (onset >= 0)
            {
                expectWithinAbsoluteError (s.at (ch, onset), (36 + i) / 128.0f, 1.0e-5f, "note number reached slot");
                expectWithinAbsoluteError (s.at (ch + 1, onset), (100 - i * 10) / 127.0f, 1.0e-5f, "velocity reached slot");
                expect (s.allZeroFrom (ch, expectedEnd), "note-off arrived");
                expectEquals (s.firstNonZero (ch, onset), onset);
            }
        }

        expectEquals (s.firstNonZero (0), (juce::int64) -1, "main output must be silent when all slots use own outputs");
        expectEquals (s.firstNonZero (1), (juce::int64) -1);
    }

    void mixToMainWithVolumeAndPan()
    {
        beginTest ("Slot volume and pan applied on the main output");
        Session s (48000.0, 256, false);
        expect (s.load (0, description));

        auto& params = s.proc->getParameters();
        auto* vol = params.getParameter (InstrumentRack::paramId (0, "volume"));
        auto* pan = params.getParameter (InstrumentRack::paramId (0, "pan"));
        vol->setValueNotifyingHost (vol->convertTo0to1 (-6.0f));
        pan->setValueNotifyingHost (pan->convertTo0to1 (1.0f)); // hard right

        Pattern p (4.0);
        p.setNotes ({ { 1.0, 1.0, 0, 64, 127 } });
        s.proc->setPattern (p);
        s.render (48000);

        const auto onset = s.firstNonZero (1);
        expectEquals (onset, (juce::int64) 24000);
        expectEquals (s.firstNonZero (0), (juce::int64) -1, "hard right: left is silent");
        if (onset > 0)
            expectWithinAbsoluteError (s.at (1, onset + 10), juce::Decibels::decibelsToGain (-6.0f), 1.0e-4f);
    }

    void largerBlockThanPrepared()
    {
        beginTest ("DAW block larger than prepared size is split without timing error");
        Session s (48000.0, 256, false);
        expect (s.load (0, description));
        Pattern p (4.0);
        p.setNotes ({ { 0.75, 0.5, 0, 40, 100 } });
        s.proc->setPattern (p);
        s.render (48000, 1500);
        expectEquals (s.firstNonZero (0), (juce::int64) 18000);
    }

    void bypassReleasesNotes()
    {
        beginTest ("Bypassing a slot mid-note silences it and leaves no stuck note");
        Session s (48000.0, 128, false);
        expect (s.load (0, description));
        Pattern p (8.0);
        p.setNotes ({ { 0.0, 6.0, 0, 50, 100 } });
        s.proc->setPattern (p);
        s.render (12000);
        expect (s.firstNonZero (0) == 0);

        auto* enabled = s.proc->getParameters().getParameter (InstrumentRack::paramId (0, "enabled"));
        enabled->setValueNotifyingHost (0.0f);
        const auto bypassAt = s.samplePos;
        s.render (12000);
        expect (s.allZeroFrom (0, bypassAt), "bypassed slot must be silent");

        enabled->setValueNotifyingHost (1.0f);
        const auto reenableAt = s.samplePos;
        s.render (24000);
        expect (s.allZeroFrom (0, reenableAt), "the old note must not come back after re-enabling");
    }

    void liveEditsDuringPlayback()
    {
        beginTest ("Pattern replaced during playback: new notes play, nothing sticks after stop");
        Session s (48000.0, 64, false);
        expect (s.load (0, description));

        Pattern a (4.0);
        a.setNotes ({ { 0.0, 3.5, 0, 36, 100 } });
        s.proc->setPattern (a);
        s.render (12000); // beat 0.5

        Pattern b (4.0);
        b.setNotes ({ { 2.0, 0.5, 0, 40, 80 }, { 3.0, 0.25, 0, 38, 120 } });
        s.proc->setPattern (b);
        s.render (62400); // to beat 3.1

        expectWithinAbsoluteError (s.at (0, 48000 + 10), 40 / 128.0f, 1.0e-5f, "new pattern's note plays on beat 2");
        expectWithinAbsoluteError (s.at (0, 72000 + 10), 38 / 128.0f, 1.0e-5f, "beat 3");

        s.playing = false;
        const auto stopAt = s.samplePos;
        s.render (4800);
        expect (s.allZeroFrom (0, stopAt), "transport stop must release every note");
    }

    void dawMidiPassThrough()
    {
        beginTest ("DAW MIDI is re-channelled and routed only to slots that listen to it");
        Session s (48000.0, 512, true);
        auto& rack = s.proc->getRack();
        expect (s.load (0, description));
        expect (s.load (1, description));
        expect (s.load (2, description));
        for (int i = 0; i < 3; ++i)
            rack.setOutputRoute (i, OutputRoute::auxOnly);

        rack.setInputMode (0, MidiInputMode::dawOnly);
        rack.setMidiChannel (0, 7);
        rack.setInputMode (1, MidiInputMode::generatorOnly);
        rack.setInputMode (2, MidiInputMode::dawOnly);
        rack.setDawInputChannel (2, 3); // only DAW channel 3

        s.playing = false;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 50, (juce::uint8) 64), 100);
        s.processBlockOf (512, midi);
        midi.clear();
        midi.addEvent (juce::MidiMessage::noteOff (1, 50), 10);
        s.processBlockOf (512, midi);

        const auto ch0 = s.busChannel (1);
        expectEquals (s.firstNonZero (ch0), (juce::int64) 100);
        expectWithinAbsoluteError (s.at (ch0, 100), 50 / 128.0f, 1.0e-5f);
        expect (s.allZeroFrom (ch0, 512 + 10), "note-off passed through");
        expectEquals (s.firstNonZero (s.busChannel (2)), (juce::int64) -1, "generator-only slot ignores DAW MIDI");
        expectEquals (s.firstNonZero (s.busChannel (3)), (juce::int64) -1, "channel filter blocks channel 1");
    }

    void latencyCompensation()
    {
        beginTest ("Instrument latency is reported to the DAW and slots stay aligned");
        Session s (48000.0, 256, true);
        auto& rack = s.proc->getRack();
        expect (s.load (0, description, testInstrumentState (description, 0, 0.1f)));
        expect (s.load (1, description, testInstrumentState (description, 300, 0.2f)));
        rack.setOutputRoute (0, OutputRoute::auxOnly);
        rack.setOutputRoute (1, OutputRoute::auxOnly);

        expectEquals (s.proc->getLatencySamples(), 300);
        expectEquals (rack.getSlotInfo (1).latencySamples, 300);

        Pattern p (4.0);
        p.setNotes ({ { 1.0, 0.5, 0, 36, 100 }, { 1.0, 0.5, 1, 38, 100 } });
        s.proc->setPattern (p);
        s.render (48000);

        // The slow instrument does not really delay its audio, so after compensation the fast
        // one must come out exactly 300 samples later than the slow one.
        expectEquals (s.firstNonZero (s.busChannel (2)), (juce::int64) 24000);
        expectEquals (s.firstNonZero (s.busChannel (1)), (juce::int64) 24300);

        rack.unloadPlugin (1);
        expectEquals (s.proc->getLatencySamples(), 0);
    }

    juce::MemoryBlock savedSession;

    void stateRoundTrip()
    {
        beginTest ("Project save and reopen restores instruments, their state, routing and pattern");

        Pattern p (8.0);
        p.setNotes ({ { 0.0, 0.25, 0, 36, 100 }, { 2.0, 0.25, 1, 38, 90 } });

        {
            Session s (48000.0, 256, false);
            auto& rack = s.proc->getRack();
            expect (s.load (0, description, testInstrumentState (description, 0, 0.25f, 2)));
            expect (s.load (3, description, testInstrumentState (description, 0, 0.75f)));
            rack.setMidiChannel (0, 5);
            rack.setInputMode (0, MidiInputMode::dawOnly);
            rack.setDawInputChannel (0, 9);
            rack.setOutputRoute (3, OutputRoute::mainAndAux);
            auto* vol = s.proc->getParameters().getParameter (InstrumentRack::paramId (3, "volume"));
            vol->setValueNotifyingHost (vol->convertTo0to1 (-12.0f));
            s.proc->getEditorModel().importPattern (p, "Pattern");
            s.render (4096);
            s.proc->getStateInformation (savedSession);
        }

        Session r (96000.0, 128, false); // reopened on a different audio setup
        r.proc->setStateInformation (savedSession.getData(), (int) savedSession.getSize());
        auto& rack = r.proc->getRack();
        expect (waitUntil ([&] { return ! rack.isBusy(); }));

        expect (rack.getSlotInfo (0).hasInstance);
        expect (rack.getSlotInfo (3).hasInstance);
        expect (! rack.getSlotInfo (1).hasInstance);
        expectEquals (rack.getSlot (0).midiChannel.load(), 5);
        expectEquals (rack.getSlot (0).inputMode.load(), (int) MidiInputMode::dawOnly);
        expectEquals (rack.getSlot (0).dawInputChannel.load(), 9);
        expectEquals (rack.getSlot (3).outputRoute.load(), (int) OutputRoute::mainAndAux);
        expectWithinAbsoluteError (r.proc->getParameters().getRawParameterValue (InstrumentRack::paramId (3, "volume"))->load(),
                                   -12.0f, 0.05f);
        expect (r.proc->getPattern() == p);

        if (auto* plugin = rack.getPluginInstance (0))
        {
            expectWithinAbsoluteError (readTag (*plugin), 0.25f, 1.0e-4f, "slot 1 instrument state restored");
            expectEquals (plugin->getCurrentProgram(), 2, "slot 1 instrument program restored");
        }
        if (auto* plugin = rack.getPluginInstance (3))
            expectWithinAbsoluteError (readTag (*plugin), 0.75f, 1.0e-4f, "slot 4 instrument state restored");

        // And it still plays at the new sample rate: slot 1 (index 0) note at beat 0.
        r.proc->getRack().setInputMode (0, MidiInputMode::generatorAndDaw);
        r.render (9600);
        expectEquals (r.firstNonZero (0), (juce::int64) 0);
    }

    void missingPluginIsPreserved()
    {
        beginTest ("A missing instrument keeps its saved settings and they are saved again unchanged");

        auto xml = juce::AudioProcessor::getXmlFromBinary (savedSession.getData(), (int) savedSession.getSize());
        expect (xml != nullptr);
        if (xml == nullptr)
            return;

        auto tree = juce::ValueTree::fromXml (*xml);
        auto slot0 = tree.getChildWithName ("RACK").getChildWithProperty ("index", 0);
        auto desc = slot0.getProperty ("description").toString()
                        .replace ("DI Test Instrument", "Not Installed Kit")
                        .replace (juce::File (DI_TEST_INSTRUMENT_PATH).getFullPathName(), "/nonexistent/NotInstalled.vst3");
        slot0.setProperty ("description", desc, nullptr);
        const auto originalPluginState = slot0.getProperty ("pluginState").toString();

        juce::MemoryBlock modified;
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), modified);

        Session s (48000.0, 256, false);
        s.proc->setStateInformation (modified.getData(), (int) modified.getSize());
        auto& rack = s.proc->getRack();
        expect (waitUntil ([&] { return ! rack.isBusy(); }));

        const auto info = rack.getSlotInfo (0);
        expect (info.isMissing);
        expect (! info.hasInstance);
        expectEquals (info.name, juce::String ("Not Installed Kit"));
        expect (rack.getSlotInfo (3).hasInstance, "other slots still load");

        juce::MemoryBlock resaved;
        s.proc->getStateInformation (resaved);
        auto again = juce::ValueTree::fromXml (*juce::AudioProcessor::getXmlFromBinary (resaved.getData(), (int) resaved.getSize()));
        auto againSlot0 = again.getChildWithName ("RACK").getChildWithProperty ("index", 0);
        expect (againSlot0.getProperty ("description").toString().contains ("Not Installed Kit"));
        expectEquals (againSlot0.getProperty ("pluginState").toString(), originalPluginState);
    }

    void presetsAreExposed()
    {
        beginTest ("Hosted instrument programs are accessible");
        Session s (48000.0, 256, false);
        expect (s.load (0, description));
        auto* plugin = s.proc->getRack().getPluginInstance (0);
        expect (plugin != nullptr);
        if (plugin == nullptr)
            return;
        expectEquals (plugin->getNumPrograms(), 3);
        plugin->setCurrentProgram (1);
        expectEquals (plugin->getCurrentProgram(), 1);
        expectEquals (plugin->getProgramName (1), juce::String ("Kit 2"));
    }

    void loadUnloadWhileAudioRuns()
    {
        beginTest ("Loading, unloading and editing while the audio thread runs");
        Session s (48000.0, 64, true);
        std::atomic<bool> stop { false };

        std::thread audio ([&]
        {
            juce::AudioBuffer<float> buffer (s.proc->getTotalNumOutputChannels(), 64);
            juce::MidiBuffer midi;
            juce::int64 pos = 0;
            while (! stop)
            {
                TestPlayHead& ph = s.playHead;
                ph.info.setIsPlaying (true);
                ph.info.setBpm (180.0);
                ph.info.setPpqPosition (pos * 180.0 / (60.0 * 48000.0));
                midi.clear();
                s.proc->processBlock (buffer, midi);
                pos += 64;
            }
        });

        juce::Random rng (7);
        int loads = 0;

        for (int i = 0; i < 40; ++i)
        {
            const auto slot = rng.nextInt (InstrumentRack::numSlots);

            if (rng.nextBool())
            {
                juce::String error = "pending";
                s.proc->getRack().loadPlugin (slot, description, [&error] (const juce::String& e) { error = e; });
                waitUntil ([&] { return error != "pending"; });
                loads += error.isEmpty() ? 1 : 0;
            }
            else
            {
                s.proc->getRack().unloadPlugin (slot);
            }

            Pattern p (4.0);
            std::vector<PatternNote> notes;
            for (int k = 0; k < 32; ++k)
                notes.push_back ({ rng.nextDouble() * 4.0, 0.1, rng.nextInt (InstrumentRack::numSlots), 36 + rng.nextInt (12), 100 });
            p.setNotes (notes);
            s.proc->setPattern (p);
            s.proc->getRack().setOutputRoute (slot, (OutputRoute) rng.nextInt (3));
            s.proc->getRack().collectGarbage();
            juce::Thread::sleep (2);
        }

        stop = true;
        audio.join();
        s.proc->getRack().collectGarbage();
        expect (loads > 0);
    }
};

static HostingTests hostingTests;
