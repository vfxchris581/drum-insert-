#include "InstrumentRack.h"

namespace di
{

namespace
{
    const juce::Identifier idRack ("RACK"), idSlot ("SLOT"), idIndex ("index"), idChannel ("midiChannel"),
                           idInputMode ("inputMode"), idDawChannel ("dawInputChannel"), idRoute ("outputRoute"),
                           idDescription ("description"), idPluginState ("pluginState");

    juce::String describe (const juce::PluginDescription& d)
    {
        return d.manufacturerName.isNotEmpty() ? d.name + " (" + d.manufacturerName + ")" : d.name;
    }
}

InstrumentRack::InstrumentRack (PluginScanManager& scanner, RealtimeRetirement& r)
    : scanManager (scanner), retirement (r)
{
    startTimer (100);
}

InstrumentRack::~InstrumentRack()
{
    stopTimer();
    *alive = false;

    for (int i = 0; i < numSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        if (s.instance.get() != nullptr && onInstanceAboutToBeRemoved)
            onInstanceAboutToBeRemoved (i, s.instance.get()->plugin.get());

        s.instance.releaseUnsafe(); // the audio thread is stopped when the rack is destroyed
    }
}

juce::String InstrumentRack::paramId (int slot, const char* what)
{
    return "slot" + juce::String (slot + 1) + "_" + what;
}

void InstrumentRack::addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    for (int i = 0; i < numSlots; ++i)
    {
        const auto prefix = "Slot " + juce::String (i + 1) + " ";
        auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("slot" + juce::String (i + 1),
                                                                            "Slot " + juce::String (i + 1), "|");
        group->addChild (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { paramId (i, "enabled"), 1 },
                                                                      prefix + "Enabled", true));
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (i, "volume"), 1 }, prefix + "Volume",
            juce::NormalisableRange<float> (-60.0f, 12.0f, 0.1f, 2.5f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("dB")));
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { paramId (i, "pan"), 1 }, prefix + "Pan",
            juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f));
        layout.add (std::move (group));
    }
}

void InstrumentRack::bindParameters (juce::AudioProcessorValueTreeState& state)
{
    for (int i = 0; i < numSlots; ++i)
    {
        auto& s = slots[(size_t) i];
        s.enabledParam = state.getRawParameterValue (paramId (i, "enabled"));
        s.volumeDbParam = state.getRawParameterValue (paramId (i, "volume"));
        s.panParam = state.getRawParameterValue (paramId (i, "pan"));
    }
}

//==============================================================================
void InstrumentRack::prepare (double newSampleRate, int newMaxBlockSize, bool isNonRealtime)
{
    const juce::ScopedLock sl (structureLock);

    sampleRate = newSampleRate;
    maxBlockSize = juce::jmax (1, newMaxBlockSize);
    nonRealtime = isNonRealtime;

    for (auto& s : slots)
    {
        s.gainRampLeft.assign ((size_t) maxBlockSize, 1.0f);
        s.gainRampRight.assign ((size_t) maxBlockSize, 1.0f);
        s.gainLeft.reset (sampleRate, 0.02);
        s.gainRight.reset (sampleRate, 0.02);
        s.gainLeft.setCurrentAndTargetValue (1.0f);
        s.gainRight.setCurrentAndTargetValue (1.0f);

        if (auto* inst = s.instance.get())
            inst->prepare (sampleRate, maxBlockSize, nonRealtime);
    }

    prepared = true;
    updateLatency();
}

void InstrumentRack::release()
{
    const juce::ScopedLock sl (structureLock);

    for (auto& s : slots)
        if (auto* inst = s.instance.get())
            inst->plugin->releaseResources();

    prepared = false;
}

void InstrumentRack::setNonRealtime (bool isNonRealtime)
{
    const juce::ScopedLock sl (structureLock);
    nonRealtime = isNonRealtime;

    for (auto& s : slots)
        if (auto* inst = s.instance.get())
            inst->plugin->setNonRealtime (isNonRealtime);
}

bool InstrumentRack::isEnabledForAudio (int slot) const noexcept
{
    const auto* p = slots[(size_t) slot].enabledParam;
    return p == nullptr || p->load (std::memory_order_relaxed) > 0.5f;
}

//==============================================================================
void InstrumentRack::process (const SlotRender* modes, juce::MidiBuffer* slotMidi,
                              juce::AudioBuffer<float>& mainOut, juce::AudioBuffer<float>* const* aux,
                              const juce::AudioPlayHead::PositionInfo& position, int numSamples) noexcept
{
    playHead.info = position;
    const auto targetLatency = totalLatency.load (std::memory_order_relaxed);
    const auto mainChannels = mainOut.getNumChannels();

    for (int i = 0; i < numSlots; ++i)
    {
        if (modes[i] == SlotRender::skip)
            continue;

        auto& s = slots[(size_t) i];
        auto* inst = s.instance.getForAudio();

        if (inst == nullptr || numSamples > inst->buffer.getNumSamples())
            continue;

        juce::AudioBuffer<float> view (inst->buffer.getArrayOfWritePointers(), inst->buffer.getNumChannels(), numSamples);
        view.clear();
        inst->plugin->processBlock (view, slotMidi[i]);

        if (modes[i] == SlotRender::flushOnly || inst->numOutputChannels <= 0 || (int) s.gainRampLeft.size() < numSamples)
            continue;

        // Latency compensation: delay faster instruments to line up with the slowest one.
        const auto delay = juce::jlimit (0, maxLatencyCompensation - 1,
                                         targetLatency - inst->latencySamples.load (std::memory_order_relaxed));
        if (delay > 0)
        {
            constexpr int mask = maxLatencyCompensation - 1;
            const auto channels = juce::jmin (inst->numOutputChannels, view.getNumChannels(), inst->delayLine.getNumChannels());

            for (int ch = 0; ch < channels; ++ch)
            {
                auto* data = view.getWritePointer (ch);
                auto* line = inst->delayLine.getWritePointer (ch);
                auto w = inst->delayWritePos;

                for (int n = 0; n < numSamples; ++n)
                {
                    line[w] = data[n];
                    data[n] = line[(w - delay) & mask];
                    w = (w + 1) & mask;
                }
            }

            inst->delayWritePos = (inst->delayWritePos + numSamples) & mask;
        }

        // Gain and balance (unity at centre), one ramp shared by all of this slot's outputs.
        const auto volumeDb = s.volumeDbParam != nullptr ? s.volumeDbParam->load (std::memory_order_relaxed) : 0.0f;
        const auto pan = s.panParam != nullptr ? s.panParam->load (std::memory_order_relaxed) : 0.0f;
        const auto gain = volumeDb <= -59.9f ? 0.0f : juce::Decibels::decibelsToGain (volumeDb);
        s.gainLeft.setTargetValue (gain * juce::jmin (1.0f, 1.0f - pan));
        s.gainRight.setTargetValue (gain * juce::jmin (1.0f, 1.0f + pan));
        for (int n = 0; n < numSamples; ++n)
        {
            s.gainRampLeft[(size_t) n] = s.gainLeft.getNextValue();
            s.gainRampRight[(size_t) n] = s.gainRight.getNextValue();
        }

        const auto slotRoute = (OutputRoute) s.outputRoute.load (std::memory_order_relaxed);

        for (size_t b = 0; b < inst->outputBuses.size(); ++b)
        {
            const auto& bus = inst->outputBuses[b];
            if (bus.firstChannel + bus.numChannels > view.getNumChannels())
                continue;

            // Resolve destinations for this output.
            bool toMain = false;
            int auxIndex = -1;
            const auto route = s.busRoutes[b].load (std::memory_order_relaxed);

            if (route == busroute::followSlot)
            {
                toMain = slotRoute != OutputRoute::auxOnly;
                auxIndex = slotRoute != OutputRoute::mainOnly ? i : -1;
            }
            else if (route == busroute::main)
            {
                toMain = true;
            }
            else if (route >= 1 && route <= numAuxOutputs)
            {
                auxIndex = route - 1;
            }

            const auto* left = view.getReadPointer (bus.firstChannel);
            const auto* right = bus.numChannels >= 2 ? view.getReadPointer (bus.firstChannel + 1) : left;

            auto mixInto = [&] (juce::AudioBuffer<float>& dest)
            {
                if (dest.getNumChannels() <= 0)
                    return;
                auto* dl = dest.getWritePointer (0);
                auto* dr = dest.getNumChannels() > 1 ? dest.getWritePointer (1) : nullptr;
                for (int n = 0; n < numSamples; ++n)
                {
                    const auto l = left[n] * s.gainRampLeft[(size_t) n];
                    const auto r = right[n] * s.gainRampRight[(size_t) n];
                    if (dr != nullptr) { dl[n] += l; dr[n] += r; }
                    else               { dl[n] += 0.5f * (l + r); }
                }
            };

            if (toMain && mainChannels > 0)
                mixInto (mainOut);

            if (auxIndex >= 0 && auxIndex < numAuxOutputs && aux != nullptr && aux[auxIndex] != nullptr)
                mixInto (*aux[auxIndex]);
        }
    }
}

//==============================================================================
void InstrumentRack::loadPlugin (int slot, const juce::PluginDescription& description, LoadCallback onDone,
                                 const juce::MemoryBlock& stateToRestore)
{
    JUCE_ASSERT_MESSAGE_THREAD
    jassert (juce::isPositiveAndBelow (slot, numSlots));

    auto& s = slots[(size_t) slot];
    const auto generation = ++s.loadGeneration;
    s.isLoading = true;
    s.lastError.clear();
    sendChangeMessage();

    std::weak_ptr<bool> weakAlive = alive;

    scanManager.getFormatManager().createPluginInstanceAsync (
        description, sampleRate, maxBlockSize,
        [this, weakAlive, slot, generation, description, onDone, stateToRestore]
        (std::unique_ptr<juce::AudioPluginInstance> instance, const juce::String& error)
        {
            if (weakAlive.expired())
                return;

            auto& slotRef = slots[(size_t) slot];

            if (generation != slotRef.loadGeneration)
                return; // a newer load or an unload superseded this one

            slotRef.isLoading = false;

            if (instance == nullptr)
            {
                slotRef.lastError = "Could not load " + describe (description)
                                    + (error.isNotEmpty() ? ": " + error : juce::String());
                sendChangeMessage();
                if (onDone) onDone (slotRef.lastError);
                return;
            }

            install (slot, std::move (instance), description, stateToRestore);
            sendChangeMessage();
            if (onDone) onDone ({});
        });
}

void InstrumentRack::install (int slot, std::unique_ptr<juce::AudioPluginInstance> plugin,
                              const juce::PluginDescription& description, const juce::MemoryBlock& state)
{
    const juce::ScopedLock sl (structureLock);
    auto& s = slots[(size_t) slot];

    configureHostedBuses (*plugin);

    if (! state.isEmpty())
        plugin->setStateInformation (state.getData(), (int) state.getSize());

    plugin->setPlayHead (&playHead);

    auto hosted = std::make_unique<HostedInstance>();
    hosted->plugin = std::move (plugin);
    hosted->description = description;
    hosted->prepare (sampleRate, maxBlockSize, nonRealtime);

    if (s.instance.get() != nullptr && onInstanceAboutToBeRemoved)
        onInstanceAboutToBeRemoved (slot, s.instance.get()->plugin.get());

    s.instance.publish (std::move (hosted), retirement);
    s.preservedState = {};
    updateLatency();
}

void InstrumentRack::unloadPlugin (int slot)
{
    JUCE_ASSERT_MESSAGE_THREAD
    {
        const juce::ScopedLock sl (structureLock);
        auto& s = slots[(size_t) slot];

        ++s.loadGeneration;
        s.isLoading = false;
        s.lastError.clear();
        s.preservedState = {};

        if (s.instance.get() != nullptr)
        {
            if (onInstanceAboutToBeRemoved)
                onInstanceAboutToBeRemoved (slot, s.instance.get()->plugin.get());

            s.instance.publish (nullptr, retirement);
        }

        updateLatency();
    }

    sendChangeMessage();
}

SlotInfo InstrumentRack::getSlotInfo (int slot) const
{
    const juce::ScopedLock sl (structureLock);
    const auto& s = slots[(size_t) slot];
    SlotInfo info;

    info.isLoading = s.isLoading;
    info.error = s.lastError;

    if (auto* inst = s.instance.get())
    {
        info.hasInstance = true;
        info.name = inst->plugin->getName();
        info.manufacturer = inst->description.manufacturerName;
        info.formatName = inst->description.pluginFormatName;
        info.latencySamples = inst->latencySamples.load();
        info.hasEditor = inst->plugin->hasEditor();
    }
    else if (s.preservedState.isValid())
    {
        juce::PluginDescription d;
        if (auto xml = juce::parseXML (s.preservedState.getProperty (idDescription).toString()))
            d.loadFromXml (*xml);

        info.isMissing = ! s.isLoading;
        info.name = d.name;
        info.manufacturer = d.manufacturerName;
        info.formatName = d.pluginFormatName;
    }

    return info;
}

juce::AudioPluginInstance* InstrumentRack::getPluginInstance (int slot) const
{
    const auto* inst = slots[(size_t) slot].instance.get();
    return inst != nullptr ? inst->plugin.get() : nullptr;
}

std::optional<juce::PluginDescription> InstrumentRack::getDescription (int slot) const
{
    const juce::ScopedLock sl (structureLock);
    if (const auto* inst = slots[(size_t) slot].instance.get())
        return inst->description;
    return std::nullopt;
}

void InstrumentRack::setMidiChannel (int slot, int channel)      { slots[(size_t) slot].midiChannel = juce::jlimit (1, 16, channel); sendChangeMessage(); }
void InstrumentRack::setInputMode (int slot, MidiInputMode m)    { slots[(size_t) slot].inputMode = (int) m; sendChangeMessage(); }
void InstrumentRack::setDawInputChannel (int slot, int channel)  { slots[(size_t) slot].dawInputChannel = juce::jlimit (0, 16, channel); sendChangeMessage(); }
void InstrumentRack::setOutputRoute (int slot, OutputRoute r)    { slots[(size_t) slot].outputRoute = (int) r; sendChangeMessage(); }

void InstrumentRack::setBusRoute (int slot, int bus, int route)
{
    if (juce::isPositiveAndBelow (bus, maxHostedOutputBuses))
        slots[(size_t) slot].busRoutes[(size_t) bus] = juce::jlimit (busroute::followSlot, numAuxOutputs, route);
    sendChangeMessage();
}

int InstrumentRack::getBusRoute (int slot, int bus) const
{
    return juce::isPositiveAndBelow (bus, maxHostedOutputBuses) ? slots[(size_t) slot].busRoutes[(size_t) bus].load() : busroute::off;
}

void InstrumentRack::resetBusRoutes (int slot)
{
    for (auto& r : slots[(size_t) slot].busRoutes)
        r = busroute::followSlot;
    sendChangeMessage();
}

juce::StringArray InstrumentRack::getOutputBusNames (int slot) const
{
    const juce::ScopedLock sl (structureLock);
    juce::StringArray names;
    if (const auto* inst = slots[(size_t) slot].instance.get())
        for (const auto& b : inst->outputBuses)
            names.add (b.name + (b.numChannels == 1 ? " (mono)" : ""));
    return names;
}

bool InstrumentRack::isBusy() const
{
    for (const auto& s : slots)
        if (s.isLoading)
            return true;
    return false;
}

void InstrumentRack::collectGarbage()
{
    retirement.collect();
}

void InstrumentRack::timerCallback()
{
    collectGarbage();

    const juce::ScopedLock sl (structureLock);
    updateLatency();
}

void InstrumentRack::updateLatency()
{
    int maxLatency = 0;

    for (auto& s : slots)
        if (auto* inst = s.instance.get())
        {
            const auto l = juce::jlimit (0, maxLatencyCompensation - 1, inst->plugin->getLatencySamples());
            inst->latencySamples = l;
            maxLatency = juce::jmax (maxLatency, l);
        }

    if (totalLatency.exchange (maxLatency) != maxLatency && onLatencyChanged)
        onLatencyChanged (maxLatency);
}

//==============================================================================
juce::ValueTree InstrumentRack::saveSlot (int slot) const
{
    const auto& s = slots[(size_t) slot];
    juce::ValueTree tree = s.preservedState.isValid() && s.instance.get() == nullptr
                               ? s.preservedState.createCopy()
                               : juce::ValueTree (idSlot);

    tree.setProperty (idIndex, slot, nullptr);
    tree.setProperty (idChannel, s.midiChannel.load(), nullptr);
    tree.setProperty (idInputMode, s.inputMode.load(), nullptr);
    tree.setProperty (idDawChannel, s.dawInputChannel.load(), nullptr);
    tree.setProperty (idRoute, s.outputRoute.load(), nullptr);

    juce::StringArray routes;
    bool anyCustom = false;
    for (const auto& r : s.busRoutes)
    {
        routes.add (juce::String (r.load()));
        anyCustom = anyCustom || r.load() != busroute::followSlot;
    }
    if (anyCustom)
        tree.setProperty ("busRoutes", routes.joinIntoString (","), nullptr);
    else
        tree.removeProperty ("busRoutes", nullptr);

    if (auto* inst = s.instance.get())
    {
        if (auto xml = inst->description.createXml())
            tree.setProperty (idDescription, xml->toString (juce::XmlElement::TextFormat().singleLine()), nullptr);

        juce::MemoryBlock block;
        inst->plugin->getStateInformation (block);
        tree.setProperty (idPluginState, block.toBase64Encoding(), nullptr);
    }

    return tree;
}

juce::ValueTree InstrumentRack::saveState() const
{
    const juce::ScopedLock sl (structureLock);
    juce::ValueTree tree (idRack);

    for (int i = 0; i < numSlots; ++i)
        tree.appendChild (saveSlot (i), nullptr);

    return tree;
}

void InstrumentRack::restoreState (const juce::ValueTree& tree)
{
    JUCE_ASSERT_MESSAGE_THREAD

    if (! tree.hasType (idRack))
        return;

    for (int i = 0; i < numSlots; ++i)
        unloadPlugin (i);

    for (const auto& child : tree)
    {
        const int slot = child.getProperty (idIndex, -1);

        if (! child.hasType (idSlot) || ! juce::isPositiveAndBelow (slot, numSlots))
            continue;

        auto& s = slots[(size_t) slot];
        s.midiChannel = juce::jlimit (1, 16, (int) child.getProperty (idChannel, 10));
        s.inputMode = juce::jlimit (0, 2, (int) child.getProperty (idInputMode, 2));
        s.dawInputChannel = juce::jlimit (0, 16, (int) child.getProperty (idDawChannel, 0));
        s.outputRoute = juce::jlimit (0, 2, (int) child.getProperty (idRoute, 0));

        const auto routes = juce::StringArray::fromTokens (child.getProperty ("busRoutes").toString(), ",", "");
        for (int b = 0; b < maxHostedOutputBuses; ++b)
            s.busRoutes[(size_t) b] = b < routes.size() ? juce::jlimit (busroute::followSlot, numAuxOutputs, routes[b].getIntValue())
                                                        : busroute::followSlot;

        const auto descText = child.getProperty (idDescription).toString();
        if (descText.isEmpty())
            continue;

        juce::PluginDescription saved;
        if (auto xml = juce::parseXML (descText); xml == nullptr || ! saved.loadFromXml (*xml))
            continue;

        // Prefer the installed copy if the plugin moved since the project was saved.
        auto toLoad = saved;
        if (auto known = scanManager.getKnownPlugins().getTypeForIdentifierString (saved.createIdentifierString()))
            toLoad = *known;
        else
            for (const auto& t : scanManager.getKnownPlugins().getTypes())
                if (t.pluginFormatName == saved.pluginFormatName && t.name == saved.name
                    && t.manufacturerName == saved.manufacturerName && t.uniqueId == saved.uniqueId)
                {
                    toLoad = t;
                    break;
                }

        juce::MemoryBlock pluginState;
        pluginState.fromBase64Encoding (child.getProperty (idPluginState).toString());

        s.preservedState = child.createCopy();
        loadPlugin (slot, toLoad, {}, pluginState);
    }

    sendChangeMessage();
}

} // namespace di
