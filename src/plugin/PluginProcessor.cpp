#include "PluginProcessor.h"
#include "../core/KitLayouts.h"
#include <optional>
#include <algorithm>
#include "PluginEditor.h"
#include "../core/MidiFileImport.h"
#include "../ui/PluginWindowManager.h"

namespace di
{

namespace
{
    const juce::Identifier idRoot ("DRUMINSERT"), idVersion ("version");
    constexpr int stateVersion = 1;
    constexpr int midiBytesPerSlot = 16384;
}

DrumInsertProcessor::BusesProperties DrumInsertProcessor::makeBuses()
{
    auto buses = BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true);

    // Aux 1-8 double as each slot's "Own Out"; Aux 9-16 are free for per-output routing.
    for (int i = 0; i < numAuxOutputs; ++i)
        buses = buses.withOutput (i < numSlots ? "Slot " + juce::String (i + 1) : "Aux " + juce::String (i + 1),
                                  juce::AudioChannelSet::stereo(), false);

    return buses;
}

juce::AudioProcessorValueTreeState::ParameterLayout DrumInsertProcessor::makeParameters()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    InstrumentRack::addParameters (layout);
    GeneratorController::addParameters (layout);
    HumanizeParameters::addParameters (layout);
    return layout;
}

DrumInsertProcessor::DrumInsertProcessor()
    : AudioProcessor (makeBuses()),
      rack (*scanManager, retirement),
      parameters (*this, nullptr, "PARAMS", makeParameters())
{
    rack.bindParameters (parameters);
    windowManager = std::make_unique<PluginWindowManager> (rack);

    rack.onLatencyChanged = [this] (int samples) { setLatencySamples (samples); };
    rack.onInstanceAboutToBeRemoved = [this] (int slot, juce::AudioPluginInstance*)
    {
        windowManager->closeWindow (slot);
        slotMapInfo[(size_t) slot] = {};
        slotInstrumentMaps[(size_t) slot] = {};
        mapInfoBroadcaster.sendChangeMessage();
    };

    livePattern.publish (std::make_unique<Pattern> (patternCopy), retirement);
    editorModel = std::make_unique<EditorModel> ([this] (const Pattern& p) { setPattern (p); });
    editorModel->publish();
    generator = std::make_unique<GeneratorController> (parameters, *editorModel, [this] { return getTransportBpm(); });
    startTimer (40);

    for (auto& m : slotMidi)
        m.ensureSize (midiBytesPerSlot);
    midiOutBuffer.ensureSize (midiBytesPerSlot);
}

DrumInsertProcessor::~DrumInsertProcessor()
{
    *alive = false;
    stopTimer();
    generator.reset();
    windowManager->closeAll();
    rack.onLatencyChanged = nullptr;
    rack.onInstanceAboutToBeRemoved = nullptr; // windowManager is destroyed before the rack
    // The host has stopped calling processBlock: everything retired can go now.
    retirement.collectAllUnsafe();
}

//==============================================================================
bool DrumInsertProcessor::isBusesLayoutSupported (const BusesLayout& layout) const
{
    if (! layout.inputBuses.isEmpty())
        for (const auto& in : layout.inputBuses)
            if (! in.isDisabled())
                return false;

    if (layout.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

    for (int i = 1; i < layout.outputBuses.size(); ++i)
    {
        const auto& set = layout.outputBuses.getReference (i);
        if (! set.isDisabled() && set != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

void DrumInsertProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    maxChunk = juce::jmax (16, samplesPerBlock);
    cpuMeter.prepare (sampleRate);
    preparedSampleRate.store (sampleRate);
    preparedBlockSize.store (samplesPerBlock);

    rack.prepare (sampleRate, maxChunk, isNonRealtime());
    setLatencySamples (rack.getTotalLatencySamples());

    for (auto& m : slotMidi)
    {
        m.clear();
        m.ensureSize (midiBytesPerSlot);
    }
    midiOutBuffer.clear();
    midiOutBuffer.ensureSize (midiBytesPerSlot);

    scheduler.resetPosition();
    lastInstance.fill (nullptr);
    wasEnabled.fill (false);
}

void DrumInsertProcessor::releaseResources()
{
    rack.release();
}

void DrumInsertProcessor::setNonRealtime (bool isNonRealtime) noexcept
{
    AudioProcessor::setNonRealtime (isNonRealtime);
    rack.setNonRealtime (isNonRealtime);
}

//==============================================================================
void DrumInsertProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiIn)
{
    juce::ScopedNoDenormals noDenormals;
    const RealtimeRetirement::ScopedAudioBlock audioBlock (retirement);
    const auto cpuStart = cpuMeter.begin();

    const auto totalSamples = buffer.getNumSamples();
    buffer.clear();

    juce::AudioPlayHead::PositionInfo position;
    if (auto* ph = getPlayHead())
        if (auto p = ph->getPosition())
            position = *p;

    // Hosted VST3 instruments require a valid sample position; not every DAW supplies one.
    if (! position.getTimeInSamples().hasValue())
        position.setTimeInSamples (fallbackSamplePosition);
    fallbackSamplePosition += totalSamples;

    const auto bpm = position.getBpm().orFallback (120.0);
    const auto ppqOpt = position.getPpqPosition();
    const bool playing = position.getIsPlaying() && ppqOpt.hasValue() && bpm > 0.0;
    const auto ppqAtStart = ppqOpt.orFallback (0.0);
    const auto ppqPerSample = bpm / (60.0 * currentSampleRate);

    transportPlaying.store (playing, std::memory_order_relaxed);
    if (bpm > 0.0)
        transportBpm.store (bpm, std::memory_order_relaxed);
    transportPpq.store (ppqAtStart, std::memory_order_relaxed);

    const auto* pattern = livePattern.getForAudio();
    const auto mainBusIndex = 0;
    const auto mainChannels = getBus (false, mainBusIndex) != nullptr ? getBus (false, mainBusIndex)->getNumberOfChannels() : 0;

    std::array<MidiScheduler::SlotRouting, (size_t) numSlots + 1> routing {};
    routing[(size_t) midiOutSlot] = { midiOutChannelForAudio.load (std::memory_order_relaxed),
                                      midiOutEnabledForAudio.load (std::memory_order_relaxed) };
    midiOutBuffer.clear();
    std::array<InstrumentRack::SlotRender, (size_t) numSlots> modes {};

    for (int start = 0; start < totalSamples; start += maxChunk)
    {
        const auto n = juce::jmin (maxChunk, totalSamples - start);

        for (auto& m : slotMidi)
            m.clear();

        // 1. Per-slot state: instrument swaps, bypass transitions, routing.
        for (int i = 0; i < numSlots; ++i)
        {
            auto* inst = rack.getInstanceForAudio (i);
            const bool enabled = inst != nullptr && rack.isEnabledForAudio (i);
            const auto& slot = rack.getSlot (i);
            const auto channel = slot.midiChannel.load (std::memory_order_relaxed);

            if (inst != lastInstance[(size_t) i])
            {
                // Notes that were sounding on the previous instrument died with it: forget them.
                scheduler.flushSlot (i, slotMidi[(size_t) i], 0);
                slotMidi[(size_t) i].clear();
                lastInstance[(size_t) i] = inst;
            }

            auto mode = InstrumentRack::SlotRender::skip;

            if (enabled)
            {
                mode = InstrumentRack::SlotRender::render;
            }
            else if (wasEnabled[(size_t) i] && inst != nullptr)
            {
                // Just bypassed: deliver note-offs and All Notes Off, then go silent.
                scheduler.flushSlot (i, slotMidi[(size_t) i], 0);
                slotMidi[(size_t) i].addEvent (juce::MidiMessage::allNotesOff (channel), 0);
                mode = InstrumentRack::SlotRender::flushOnly;
            }

            wasEnabled[(size_t) i] = enabled;
            modes[(size_t) i] = mode;

            const auto inputMode = (MidiInputMode) slot.inputMode.load (std::memory_order_relaxed);
            routing[(size_t) i] = { channel, enabled && inputMode != MidiInputMode::dawOnly };
        }

        // 2. DAW MIDI input, re-channelled for each slot that listens to it.
        for (const auto meta : midiIn)
        {
            if (meta.samplePosition < start || meta.samplePosition >= start + n)
                continue;

            const auto* data = meta.data;
            const auto size = meta.numBytes;
            const bool isChannelMessage = size > 0 && size <= 3 && data[0] >= 0x80 && data[0] < 0xf0;
            const int inChannel = isChannelMessage ? (data[0] & 0x0f) + 1 : 0;

            for (int i = 0; i < numSlots; ++i)
            {
                if (modes[(size_t) i] != InstrumentRack::SlotRender::render)
                    continue;

                const auto& slot = rack.getSlot (i);
                if ((MidiInputMode) slot.inputMode.load (std::memory_order_relaxed) == MidiInputMode::generatorOnly)
                    continue;

                const auto filter = slot.dawInputChannel.load (std::memory_order_relaxed);
                if (filter != 0 && inChannel != 0 && inChannel != filter)
                    continue;

                if (isChannelMessage)
                {
                    juce::uint8 bytes[3] = { data[0], size > 1 ? data[1] : (juce::uint8) 0, size > 2 ? data[2] : (juce::uint8) 0 };
                    bytes[0] = (juce::uint8) ((bytes[0] & 0xf0) | ((routing[(size_t) i].channel - 1) & 0x0f));
                    slotMidi[(size_t) i].addEvent (bytes, size, meta.samplePosition - start);
                }
                else
                {
                    slotMidi[(size_t) i].addEvent (data, size, meta.samplePosition - start);
                }
            }
        }

        // 2b. Auditions (notes clicked in the editor), heard even with the transport stopped.
        for (auto& a : soundingAuditions)
        {
            if (a.slot < 0)
                continue;
            if (a.samplesLeft < n)
            {
                slotMidi[(size_t) a.slot].addEvent (juce::MidiMessage::noteOff (a.channel, a.note),
                                                    juce::jmax (0, a.samplesLeft));
                a.slot = -1;
            }
            else
            {
                a.samplesLeft -= n;
            }
        }

        if (start == 0)
        {
            const auto ready = auditionFifo.getNumReady();
            const auto scope = auditionFifo.read (ready);
            auto take = [&] (int index)
            {
                const auto& a = auditionQueue[(size_t) index];
                const bool toMidiOut = a.slot == midiOutSlot;
                if (! toMidiOut && modes[(size_t) a.slot] != InstrumentRack::SlotRender::render)
                    return;
                if (toMidiOut && ! routing[(size_t) midiOutSlot].acceptsGenerator)
                    return;

                const auto channel = routing[(size_t) a.slot].channel;
                auto& out = slotMidi[(size_t) a.slot];

                // Re-hit of a sounding audition: end it first so the instrument re-triggers.
                for (auto& s : soundingAuditions)
                    if (s.slot == a.slot && s.note == a.note)
                    {
                        out.addEvent (juce::MidiMessage::noteOff (s.channel, s.note), 0);
                        s.slot = -1;
                    }

                out.addEvent (juce::MidiMessage::noteOn (channel, a.note, (juce::uint8) a.velocity), 0);

                for (auto& s : soundingAuditions)
                    if (s.slot < 0)
                    {
                        s = { a.slot, a.note, channel, juce::roundToInt (auditionSeconds * currentSampleRate) };
                        return;
                    }

                // No room to remember it: end it right away rather than leave it hanging.
                out.addEvent (juce::MidiMessage::noteOff (channel, a.note), juce::jmin (n - 1, 64));
            };

            for (int i = 0; i < scope.blockSize1; ++i) take (scope.startIndex1 + i);
            for (int i = 0; i < scope.blockSize2; ++i) take (scope.startIndex2 + i);
        }

        // 3. Generated drum performance.
        MidiScheduler::BlockContext ctx;
        ctx.isPlaying = playing;
        ctx.ppqStart = ppqAtStart + start * ppqPerSample;
        ctx.bpm = bpm;
        ctx.sampleRate = currentSampleRate;
        ctx.numSamples = n;
        scheduler.process (ctx, pattern, routing.data(), slotMidi.data(), numSlots + 1);

        // 3b. The DAW MIDI output part (notes for an instrument elsewhere in the DAW).
        for (const auto meta : slotMidi[(size_t) midiOutSlot])
            midiOutBuffer.addEvent (meta.data, meta.numBytes, meta.samplePosition + start);

        // 4. Run the instruments and collect their audio.
        auto chunkPosition = position;
        if (ppqOpt.hasValue())
            chunkPosition.setPpqPosition (ctx.ppqStart);
        if (auto t = position.getTimeInSamples())
            chunkPosition.setTimeInSamples (*t + start);
        if (auto t = position.getTimeInSeconds())
            chunkPosition.setTimeInSeconds (*t + start / currentSampleRate);

        mainView.setDataToReferTo (buffer.getArrayOfWritePointers(), mainChannels, start, n);

        for (int i = 0; i < numAuxOutputs; ++i)
        {
            auxPointers[(size_t) i] = nullptr;
            const auto* bus = getBus (false, i + 1);

            if (bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0)
            {
                const auto offset = getChannelIndexInProcessBlockBuffer (false, i + 1, 0);
                auxViews[(size_t) i].setDataToReferTo (buffer.getArrayOfWritePointers() + offset,
                                                       bus->getNumberOfChannels(), start, n);
                auxPointers[(size_t) i] = &auxViews[(size_t) i];
            }
        }

        rack.process (modes.data(), slotMidi.data(), mainView, auxPointers.data(), chunkPosition, n);

        for (int i = 0; i < numSlots; ++i)
            if (! slotMidi[(size_t) i].isEmpty())
                midiActivity[(size_t) i].fetch_add (slotMidi[(size_t) i].getNumEvents(), std::memory_order_relaxed);
    }

    // What leaves Drum Insert as MIDI is only its own output part, never the DAW's input.
    midiIn.clear();
    if (! midiOutBuffer.isEmpty())
        midiIn.addEvents (midiOutBuffer, 0, -1, 0);   // hosts pre-size this buffer

    // A misbehaving instrument must never send NaN/Inf to the DAW (it can wreck a whole mix bus).
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const auto* d = buffer.getReadPointer (ch);
        float acc = 0.0f;
        for (int n = 0; n < totalSamples; ++n)
            acc += d[n] * 0.0f;          // stays 0 unless a sample is NaN or Inf
        if (acc != 0.0f || std::isnan (acc))
        {
            buffer.clear();
            nonFiniteBlocks.fetch_add (1, std::memory_order_relaxed);
            break;
        }
    }

    cpuMeter.end (cpuStart, totalSamples);
}

//==============================================================================
void DrumInsertProcessor::timerCallback()
{
    syncHumanize();

    // Session log, written from the message thread only.
    const auto sr = preparedSampleRate.load();
    const auto bs = preparedBlockSize.load();
    if (sr > 0.0 && (sr != loggedSampleRate || bs != loggedBlockSize))
    {
        loggedSampleRate = sr;
        loggedBlockSize = bs;
        DiagnosticsLog::write ("Audio prepared: " + juce::String (sr, 0) + " Hz, block " + juce::String (bs)
                               + ", latency " + juce::String (getLatencySamples()) + " samples");
    }

    const auto now = juce::Time::getMillisecondCounter();
    if (now - lastLoadLogMs > 10000)
    {
        const auto over = cpuMeter.getOverBudgetBlocks();
        const auto bad = nonFiniteBlocks.load();
        if (over != loggedOverBudget)
            DiagnosticsLog::write ("Audio overloads: " + juce::String (over - loggedOverBudget)
                                   + " blocks took longer than real time (peak load "
                                   + juce::String (juce::roundToInt (cpuMeter.getPeak() * 100.0)) + "%)");
        if (bad != loggedNonFinite)
            DiagnosticsLog::write ("Muted " + juce::String (bad - loggedNonFinite)
                                   + " blocks because an instrument produced invalid audio (NaN/Inf)");
        loggedOverBudget = over;
        loggedNonFinite = bad;
        lastLoadLogMs = now;
    }
}

juce::String DrumInsertProcessor::getDiagnosticReport() const
{
    juce::String r;
    const juce::PluginHostType host;

    r << "Drum Insert " << DRUM_INSERT_VERSION_STRING << " diagnostic report\n"
      << "Created: " << juce::Time::getCurrentTime().toString (true, true) << "\n"
      << "OS: " << juce::SystemStats::getOperatingSystemName()
      << (juce::SystemStats::isOperatingSystem64Bit() ? " (64-bit)" : "") << "\n"
      << "CPU: " << juce::SystemStats::getCpuModel() << ", " << juce::SystemStats::getNumCpus() << " cores\n"
      << "Host: " << host.getHostDescription() << " (" << juce::PluginHostType::getHostPath() << ")\n"
      << "Plugin format: " << juce::AudioProcessor::getWrapperTypeDescription (wrapperType) << "\n"
      << "Sample rate: " << juce::String (preparedSampleRate.load(), 0) << " Hz, block " << preparedBlockSize.load()
      << ", reported latency " << getLatencySamples() << " samples"
      << (isNonRealtime() ? ", OFFLINE RENDER" : "") << "\n"
      << "Transport: " << (isTransportPlaying() ? "playing" : "stopped") << " at "
      << juce::String (getTransportBpm(), 2) << " bpm\n"
      << "Audio load: average " << juce::String (cpuMeter.getAverage() * 100.0, 1) << "%, peak "
      << juce::String (cpuMeter.getPeak() * 100.0, 1) << "%, "
      << cpuMeter.getHeavyBlocks() << " blocks over 70%, " << cpuMeter.getOverBudgetBlocks()
      << " over 100% (of " << cpuMeter.getBlocks() << ")\n"
      << "Invalid-audio blocks muted: " << nonFiniteBlocks.load() << "\n\n";

    r << "Instruments:\n";
    for (int i = 0; i < numSlots; ++i)
    {
        const auto info = rack.getSlotInfo (i);
        r << "  Slot " << (i + 1) << ": ";
        if (info.hasInstance)
        {
            const auto& map = slotMapInfo[(size_t) i];
            r << info.name << " by " << info.manufacturer << " [" << info.formatName << "], latency "
              << info.latencySamples << ", map: " << map.source
              << (map.unmatchedLanes.isEmpty() ? juce::String() : ", unmatched: " + map.unmatchedLanes.joinIntoString (", "));
        }
        else if (info.isMissing)  r << "MISSING " << info.name << " (" << info.error << ")";
        else if (info.isLoading)  r << "loading " << info.name;
        else                      r << "empty";
        r << "\n";
    }

    r << "\nRecent log:\n";
    for (auto& line : DiagnosticsLog::tail (40))
        r << "  " << line << "\n";

    return r;
}

//==============================================================================
namespace
{
    juce::String grooveDetail (const DrumDocument& d, const juce::String& style)
    {
        return style + " - " + juce::String (d.getNumBars()) + " bar" + (d.getNumBars() == 1 ? "" : "s") + " of "
               + juce::String (d.getNumerator()) + "/" + juce::String (d.getDenominator()) + " - "
               + juce::String ((int) d.getNotes().size()) + " notes";
    }
}

juce::Result DrumInsertProcessor::saveGroove (const juce::String& name)
{
    const auto doc = editorModel->copyDocument();
    if (doc.getNotes().empty())
        return juce::Result::fail ("There are no notes to save.");

    const auto style = metalStyleNames()[(int) generator->currentSettings().style];
    return library->save (LibraryKind::groove, name, grooveDetail (doc, style), editorModel->toValueTree());
}

juce::Result DrumInsertProcessor::loadGroove (const juce::File& file, bool keepMyMap)
{
    const auto content = library->load (file);
    if (! content.has_value() || ! content->hasType ("DRUMEDITOR"))
        return juce::Result::fail ("Not a Drum Insert groove.");

    const auto srcMap = DrumMap::fromValueTree (content->getChildWithName ("DRUMMAP"));
    const auto srcDoc = DrumDocument::fromValueTree (content->getChildWithName ("DRUMDOC"));

    editorModel->perform ("Load groove " + file.getFileNameWithoutExtension(), [&] (DrumDocument& d, DrumMap& m)
    {
        if (keepMyMap)
        {
            d = remapDocument (srcDoc, srcMap, m);
        }
        else
        {
            d = srcDoc;
            m = srcMap;
        }
    });
    editorModel->clearSelection();
    return juce::Result::ok();
}

bool DrumInsertProcessor::isPresetParameter (const juce::String& id)
{
    return (id.startsWith ("gen_") || id.startsWith ("hum_")) && id != "gen_live";
}

juce::Result DrumInsertProcessor::savePreset (const juce::String& name)
{
    juce::ValueTree tree ("PRESET");
    for (auto* p : AudioProcessor::getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*> (p); ranged != nullptr && isPresetParameter (ranged->getParameterID()))
            tree.setProperty (ranged->getParameterID(), ranged->convertFrom0to1 (ranged->getValue()), nullptr);

    tree.setProperty ("barNotes", generator->getBarSubdivisionsText(), nullptr);

    const auto style = metalStyleNames()[(int) generator->currentSettings().style];
    return library->save (LibraryKind::preset, name, style + " generator + humanize settings", tree);
}

juce::Result DrumInsertProcessor::loadPreset (const juce::File& file)
{
    const auto content = library->load (file);
    if (! content.has_value() || ! content->hasType ("PRESET"))
        return juce::Result::fail ("Not a Drum Insert preset.");

    generator->setBarSubdivisionsText (content->getProperty ("barNotes").toString());

    for (int i = 0; i < content->getNumProperties(); ++i)
    {
        const auto id = content->getPropertyName (i).toString();
        if (! isPresetParameter (id))
            continue;
        if (auto* p = parameters.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 ((float) content->getProperty (id)));
    }

    syncHumanize();
    return juce::Result::ok();
}

juce::Result DrumInsertProcessor::saveDrumMap (const juce::String& name)
{
    const auto map = editorModel->copyMap();
    return library->save (LibraryKind::drumMap, name, juce::String (map.getNumLanes()) + " lanes", map.toValueTree());
}

juce::Result DrumInsertProcessor::loadDrumMap (const juce::File& file)
{
    const auto content = library->load (file);
    if (! content.has_value() || ! content->hasType ("DRUMMAP"))
        return juce::Result::fail ("Not a Drum Insert drum map.");

    auto imported = DrumMap::fromValueTree (*content);
    editorModel->perform ("Load drum map " + file.getFileNameWithoutExtension(), [&] (DrumDocument& d, DrumMap& m)
    {
        auto newMap = imported;
        d = remapDocument (d, m, newMap);
        m = newMap;
    });
    return juce::Result::ok();
}

MidiExportOptions DrumInsertProcessor::makeExportOptions (bool humanized, int loops) const
{
    MidiExportOptions o;
    o.humanized = humanized;
    o.loops = loops;
    o.bpm = getTransportBpm();
    o.humanize = HumanizeParameters::read (parameters);
    for (int i = 0; i < numSlots; ++i)
    {
        o.slotChannels[(size_t) i] = rack.getSlot (i).midiChannel.load();
        const auto info = rack.getSlotInfo (i);
        o.slotNames.add (info.hasInstance ? info.name : "Slot " + juce::String (i + 1));
    }
    return o;
}

juce::Result DrumInsertProcessor::exportMidi (const juce::File& file, bool humanized, int loops)
{
    const auto doc = editorModel->copyDocument();
    if (doc.getNotes().empty())
        return juce::Result::fail ("There are no notes to export.");

    const auto midi = di::exportMidi (doc, editorModel->copyMap(), makeExportOptions (humanized, loops));
    return writeMidiFile (midi, file) ? juce::Result::ok() : juce::Result::fail ("Could not write " + file.getFullPathName());
}

juce::File DrumInsertProcessor::writeDragMidiFile (bool humanized)
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("DrumInsert");
    folder.createDirectory();
    const auto file = folder.getChildFile ("Drum Insert Groove.mid");
    return exportMidi (file, humanized, 1).wasOk() ? file : juce::File();
}

bool DrumInsertProcessor::canImportFile (const juce::File& f)
{
    return f.hasFileExtension ("mid;midi;digroove;dipreset;drummap");
}

juce::String DrumInsertProcessor::importDroppedFile (const juce::File& f)
{
    if (f.hasFileExtension ("mid;midi"))
        return importMidiLoop (f, generator->getTargetSlot());

    const auto kind = library->kindOf (f);
    if (! kind.has_value())
        return "That file is not something Drum Insert can open.";

    juce::Result r = juce::Result::ok();
    switch (*kind)
    {
        case LibraryKind::groove:  r = loadGroove (f, true); break;
        case LibraryKind::preset:  r = loadPreset (f); break;
        case LibraryKind::drumMap: r = loadDrumMap (f); break;
    }
    return r.getErrorMessage();
}

//==============================================================================
void DrumInsertProcessor::syncHumanize()
{
    editorModel->setPlaybackHumanize (HumanizeParameters::read (parameters), getTransportBpm());
}

void DrumInsertProcessor::bakeHumanizeIntoNotes()
{
    const auto settings = HumanizeParameters::read (parameters);
    if (settings.amount <= 0.0)
        return;

    const auto bpm = getTransportBpm();
    editorModel->perform ("Bake humanize", [&] (DrumDocument& d, DrumMap& m) { bakeHumanize (d, m, settings, bpm); });

    if (auto* amount = parameters.getParameter ("hum_amount"))
        amount->setValueNotifyingHost (0.0f);
    syncHumanize();
}

//==============================================================================
void DrumInsertProcessor::loadInstrument (int slot, const juce::PluginDescription& description,
                                          std::function<void (const juce::String&)> onDone)
{
    std::weak_ptr<bool> weakAlive = alive;

    // A different instrument has different outputs: start from "follow the slot" routing.
    rack.resetBusRoutes (slot);

    rack.loadPlugin (slot, description, [this, weakAlive, slot, description, onDone] (const juce::String& error)
    {
        if (weakAlive.expired())
            return;

        if (error.isEmpty())
            if (auto* plugin = rack.getPluginInstance (slot))
                applyRecognition (slot, recognizer->recognise (*plugin, description));

        DiagnosticsLog::write ("Slot " + juce::String (slot + 1) + ": "
                               + (error.isEmpty() ? "loaded " : "FAILED to load ")
                               + description.name + " [" + description.pluginFormatName + "] "
                               + description.fileOrIdentifier
                               + (error.isEmpty() ? ", map: " + slotMapInfo[(size_t) slot].source : " - " + error));

        if (onDone)
            onDone (error);
    });
}

void DrumInsertProcessor::applyRecognition (int slot, const InstrumentRecognizer::Result& result)
{
    RemapReport report;
    editorModel->perform ("Map lanes to " + result.displayName, [&] (DrumDocument&, DrumMap& map)
    {
        report = applyInstrumentMap (map, slot, result.map);
    });

    auto& info = slotMapInfo[(size_t) slot];
    info.instrumentKey = result.instrumentKey;
    info.instrumentName = result.displayName;
    info.source = result.map.describeSource();
    info.verified = result.map.source != InstrumentMap::Source::generalMidi;
    info.lanesRemapped = report.lanesRemapped;
    info.unmatchedLanes = report.unmatchedLanes;
    slotInstrumentMaps[(size_t) slot] = result.map;
    mapInfoBroadcaster.sendChangeMessage();
}

void DrumInsertProcessor::reapplyInstrumentMap (int slot, bool ignoreSavedMap)
{
    auto* plugin = rack.getPluginInstance (slot);
    auto description = rack.getDescription (slot);

    if (plugin == nullptr || ! description.has_value())
        return;

    auto result = recognizer->recognise (*plugin, *description);

    if (ignoreSavedMap && result.map.source == InstrumentMap::Source::savedByUser)
    {
        auto reported = InstrumentRecognizer::readReportedNames (*plugin, result.displayName);
        const bool usable = std::any_of (reported.entries.begin(), reported.entries.end(),
                                         [] (const auto& e) { return e.role != DrumRole::none; });
        if (auto* layout = findKitLayoutForPlugin (description->name, description->manufacturerName))
            result.map = layout->toInstrumentMap (result.displayName);
        else
            result.map = usable ? reported : InstrumentMap::generalMidi (result.displayName);
    }

    applyRecognition (slot, result);
}

bool DrumInsertProcessor::applyKitLayout (int slot, const juce::String& layoutId)
{
    if (! juce::isPositiveAndBelow (slot, numSlots))
        return false;

    InstrumentRecognizer::Result result;
    if (auto description = rack.getDescription (slot))
    {
        result.instrumentKey = InstrumentRecognizer::keyFor (*description);
        result.displayName = InstrumentRecognizer::displayNameFor (*description);
    }
    else
    {
        result.displayName = "Slot " + juce::String (slot + 1);
    }

    if (layoutId.isEmpty())
    {
        result.map = InstrumentMap::generalMidi (result.displayName);
    }
    else if (auto* layout = findKitLayout (layoutId))
    {
        result.map = layout->toInstrumentMap (result.displayName);
    }
    else
    {
        return false;
    }

    applyRecognition (slot, result);
    return true;
}

juce::String DrumInsertProcessor::saveInstrumentMap (int slot)
{
    auto description = rack.getDescription (slot);

    if (! description.has_value())
        return "Load an instrument into slot " + juce::String (slot + 1) + " first.";

    const auto key = InstrumentRecognizer::keyFor (*description);
    const auto name = InstrumentRecognizer::displayNameFor (*description);
    const auto map = InstrumentMap::fromLanes (editorModel->copyMap(), slot, name);

    if (map.isEmpty())
        return "No editor lanes are sent to slot " + juce::String (slot + 1) + ".";

    if (! recognizer->saveUserMap (key, map))
        return "Could not write the map file in " + recognizer->getFolder().getFullPathName();

    auto& info = slotMapInfo[(size_t) slot];
    info.instrumentKey = key;
    info.instrumentName = name;
    info.source = map.describeSource();
    info.verified = true;
    info.unmatchedLanes.clear();
    slotInstrumentMaps[(size_t) slot] = map;
    mapInfoBroadcaster.sendChangeMessage();
    return {};
}

int DrumInsertProcessor::addLanesForInstrument (int slot)
{
    const auto instrument = slotInstrumentMaps[(size_t) slot];
    int added = 0;

    editorModel->perform ("Add lanes for instrument", [&] (DrumDocument&, DrumMap& map)
    {
        for (const auto& e : instrument.entries)
            if (map.findLaneFor (slot, e.note) == nullptr)
            {
                map.addLane ({ 0, e.name, categoryOf (e.role), e.role, slot, e.note });
                ++added;
            }
    });

    return added;
}

DrumInsertProcessor::SlotMapInfo DrumInsertProcessor::getSlotMapInfo (int slot) const
{
    return slotMapInfo[(size_t) slot];
}

//==============================================================================
void DrumInsertProcessor::setPattern (const Pattern& p)
{
    const juce::ScopedLock sl (patternLock);
    patternCopy = p;
    livePattern.publish (std::make_unique<Pattern> (withMidiOutNotes (p)), retirement);
}

Pattern DrumInsertProcessor::withMidiOutNotes (const Pattern& p)
{
    midiOutUnmatched.clear();

    if (! midiOut.enabled || editorModel == nullptr)
        return p;

    const auto& map = editorModel->getMap();

    auto outNoteFor = [this] (const DrumLane* lane, int sourceNote) { return midiOutNoteFor (lane, sourceNote); };

    auto result = p;
    std::vector<PatternNote> notes = p.getNotes();
    std::vector<PatternNote> extra;

    for (const auto& n : p.getNotes())
    {
        if (n.slot >= numSlots || (midiOut.sourceSlot >= 0 && n.slot != midiOut.sourceSlot))
            continue;

        const auto* lane = map.findLaneFor (n.slot, n.note);
        const auto outNote = outNoteFor (lane, n.note);

        if (outNote < 0)
        {
            midiOutUnmatched.addIfNotAlreadyThere (lane != nullptr ? lane->name : "Note " + juce::String (n.note));
            continue;
        }

        // Two source lanes landing on the same output note at the same time: keep the louder.
        auto same = std::find_if (extra.begin(), extra.end(), [&] (const PatternNote& x)
        {
            return x.note == outNote && std::abs (x.startPpq - n.startPpq) < 1.0e-9;
        });

        if (same != extra.end())
        {
            same->velocity = juce::jmax (same->velocity, n.velocity);
            same->lengthPpq = juce::jmax (same->lengthPpq, n.lengthPpq);
            continue;
        }

        extra.push_back ({ n.startPpq, n.lengthPpq, midiOutSlot, outNote, n.velocity });
    }

    notes.insert (notes.end(), extra.begin(), extra.end());
    result.setNotes (std::move (notes));
    return result;
}

std::vector<GeneratedFill> DrumInsertProcessor::generateFills()
{
    auto s = fillSettings;
    if (const auto bpm = getTransportBpm(); bpm > 0.0)
        s.bpm = bpm;

    std::vector<GeneratedFill> written;
    editorModel->perform ("Generate fills", [&] (DrumDocument& d, DrumMap& m) { written = FillGenerator::write (d, m, s); });
    return written;
}

int DrumInsertProcessor::midiOutNoteFor (const DrumLane* lane, int sourceNote) const
{
    // Where a source note goes: the layout's note for the lane's role, else the layout entry
    // with the lane's name; "same" keeps the note as it is.
    std::optional<InstrumentMap> target;
    if (midiOut.layoutId == "gm")
        target = InstrumentMap::generalMidi ({});
    else if (auto* layout = findKitLayout (midiOut.layoutId))
        target = layout->toInstrumentMap ({});

    if (! target.has_value())
        return sourceNote;
    if (lane == nullptr)
        return -1;
    if (const auto n = target->noteFor (lane->role); n >= 0)
        return n;
    for (const auto& e : target->entries)
        if (e.name.equalsIgnoreCase (lane->name))
            return e.note;
    return -1;
}

void DrumInsertProcessor::auditionLane (int laneUid, int velocity)
{
    if (editorModel == nullptr)
        return;
    if (const auto* lane = editorModel->getMap().findLane (laneUid))
        auditionSlotNote (lane->slot, lane->note, velocity, laneUid);
}

void DrumInsertProcessor::auditionSlotNote (int slot, int note, int velocity, int laneUid)
{
    if (! auditionEnabled || ! juce::isPositiveAndBelow (note, 128))
        return;

    velocity = juce::jlimit (1, 127, velocity);

    auto push = [this] (int s, int n, int v)
    {
        const auto scope = auditionFifo.write (1);
        if (scope.blockSize1 > 0)
            auditionQueue[(size_t) scope.startIndex1] = { s, n, v };
        else if (scope.blockSize2 > 0)
            auditionQueue[(size_t) scope.startIndex2] = { s, n, v };
    };

    if (juce::isPositiveAndBelow (slot, numSlots))
        push (slot, note, velocity);

    // The same hit on MIDI Out, re-mapped, when this slot's part is being sent there.
    if (midiOut.enabled && (midiOut.sourceSlot < 0 || midiOut.sourceSlot == slot))
    {
        const DrumLane* lane = nullptr;
        if (editorModel != nullptr)
            lane = laneUid != 0 ? editorModel->getMap().findLane (laneUid)
                                : editorModel->getMap().findLaneFor (slot, note);
        if (const auto outNote = midiOutNoteFor (lane, note); outNote >= 0)
            push (midiOutSlot, outNote, velocity);
    }
}

void DrumInsertProcessor::setMidiOutSettings (const MidiOutSettings& s)
{
    auto clean = s;
    clean.channel = juce::jlimit (1, 16, clean.channel);
    clean.sourceSlot = juce::jlimit (-1, numSlots - 1, clean.sourceSlot);
    if (clean.layoutId != "same" && clean.layoutId != "gm" && findKitLayout (clean.layoutId) == nullptr)
        clean.layoutId = "same";

    midiOut = clean;
    midiOutChannelForAudio.store (clean.channel);
    midiOutEnabledForAudio.store (clean.enabled);

    const juce::ScopedLock sl (patternLock);
    livePattern.publish (std::make_unique<Pattern> (withMidiOutNotes (patternCopy)), retirement);
    mapInfoBroadcaster.sendChangeMessage();
}

Pattern DrumInsertProcessor::getPattern() const
{
    const juce::ScopedLock sl (patternLock);
    return patternCopy;
}

juce::String DrumInsertProcessor::importMidiLoop (const juce::File& file, int targetSlot)
{
    juce::FileInputStream in (file);

    if (! in.openedOk())
        return "Could not open " + file.getFullPathName();

    auto result = importMidiFile (in, targetSlot);

    if (! result.pattern.has_value())
        return result.error;

    editorModel->importPattern (*result.pattern, "Import " + file.getFileName());
    return {};
}

//==============================================================================
void DrumInsertProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root (idRoot);
    root.setProperty (idVersion, stateVersion, nullptr);
    root.appendChild (parameters.copyState(), nullptr);
    root.appendChild (rack.saveState(), nullptr);
    root.appendChild (editorModel->toValueTree(), nullptr);
    root.appendChild (generator->toValueTree(), nullptr);

    root.appendChild (fillSettings.toValueTree(), nullptr);

    juce::ValueTree out ("MIDIOUT");
    out.setProperty ("enabled", midiOut.enabled, nullptr);
    out.setProperty ("source", midiOut.sourceSlot, nullptr);
    out.setProperty ("layout", midiOut.layoutId, nullptr);
    out.setProperty ("channel", midiOut.channel, nullptr);
    root.appendChild (out, nullptr);

    if (auto xml = root.createXml())
        copyXmlToBinary (*xml, dest);
}

void DrumInsertProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);

    if (xml == nullptr)
        return;

    auto root = juce::ValueTree::fromXml (*xml);

    if (! root.hasType (idRoot))
        return;

    if (auto params = root.getChildWithName (parameters.state.getType()); params.isValid())
        parameters.replaceState (params);

    fillSettings = FillSettings::fromValueTree (root.getChildWithName ("FILLS"));

    {
        const auto out = root.getChildWithName ("MIDIOUT");
        MidiOutSettings s;
        if (out.isValid())
        {
            s.enabled = (bool) out.getProperty ("enabled", false);
            s.sourceSlot = (int) out.getProperty ("source", -1);
            s.layoutId = out.getProperty ("layout", "same").toString();
            s.channel = (int) out.getProperty ("channel", 10);
        }
        setMidiOutSettings (s);
    }

    generator->restore (root.getChildWithName ("GENERATOR").isValid() ? root.getChildWithName ("GENERATOR")
                                                                      : juce::ValueTree ("GENERATOR"));

    if (auto editorState = root.getChildWithName ("DRUMEDITOR"); editorState.isValid())
    {
        editorModel->restoreFromValueTree (editorState);
    }
    else
    {
        // Sessions saved before the editor existed only stored the compiled pattern.
        auto map = DrumMap::generalMidiKit();
        auto doc = DrumDocument::fromPattern (Pattern::fromValueTree (root.getChildWithName ("PATTERN")), map);
        editorModel->restore (doc, map);
    }

    auto rackState = root.getChildWithName ("RACK").createCopy();

    if (juce::MessageManager::getInstance()->isThisTheMessageThread())
    {
        rack.restoreState (rackState);
    }
    else
    {
        std::weak_ptr<bool> weakAlive = alive;
        juce::MessageManager::callAsync ([this, weakAlive, rackState]
        {
            if (! weakAlive.expired())
                rack.restoreState (rackState);
        });
    }
}

juce::AudioProcessorEditor* DrumInsertProcessor::createEditor()
{
    return new DrumInsertEditor (*this);
}

} // namespace di

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new di::DrumInsertProcessor();
}
