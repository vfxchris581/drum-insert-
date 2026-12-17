#pragma once

#include "InstrumentSlot.h"
#include "PluginScanManager.h"

#include <array>

namespace di
{

/** Gives hosted instruments the DAW's transport (tempo, position, play state). */
class ForwardingPlayHead final : public juce::AudioPlayHead
{
public:
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

/*  Hosts N third-party instruments, runs them on the audio thread and returns their audio.

    Message thread:  load / unload / state / editors / latency bookkeeping.
    Audio thread:    process() only. Never allocates, locks, or deletes.
*/
class InstrumentRack : private juce::Timer,
                       public juce::ChangeBroadcaster
{
public:
    InstrumentRack (PluginScanManager& scanner, RealtimeRetirement& retirement);
    ~InstrumentRack() override;

    static constexpr int numSlots = numInstrumentSlots;

    // --- setup ------------------------------------------------------------------------
    void bindParameters (juce::AudioProcessorValueTreeState&);
    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout&);
    static juce::String paramId (int slot, const char* what);

    /** Host thread, audio stopped. Allocates everything the audio thread will need. */
    void prepare (double sampleRate, int maxBlockSize, bool nonRealtime);
    void release();
    void setNonRealtime (bool isNonRealtime);

    // --- audio thread -------------------------------------------------------------------
    enum class SlotRender : juce::uint8 { skip, render, flushOnly };

    HostedInstance* getInstanceForAudio (int slot) const noexcept { return slots[(size_t) slot].instance.getForAudio(); }
    bool isEnabledForAudio (int slot) const noexcept;
    const InstrumentSlot& getSlot (int slot) const noexcept { return slots[(size_t) slot]; }

    /** Renders every slot. `aux` has numAuxOutputs entries (nullptr = that output is disabled);
        aux[i] for i < numSlots is slot i's "Own Out". */
    void process (const SlotRender* modes, juce::MidiBuffer* slotMidi,
                  juce::AudioBuffer<float>& mainOut, juce::AudioBuffer<float>* const* aux,
                  const juce::AudioPlayHead::PositionInfo& position, int numSamples) noexcept;

    // --- message thread -----------------------------------------------------------------
    using LoadCallback = std::function<void (const juce::String& errorOrEmpty)>;

    void loadPlugin (int slot, const juce::PluginDescription&, LoadCallback onDone = {},
                     const juce::MemoryBlock& stateToRestore = {});
    void unloadPlugin (int slot);
    SlotInfo getSlotInfo (int slot) const;
    juce::AudioPluginInstance* getPluginInstance (int slot) const;
    std::optional<juce::PluginDescription> getDescription (int slot) const;

    void setMidiChannel (int slot, int channel);
    void setInputMode (int slot, MidiInputMode);
    void setDawInputChannel (int slot, int channel);
    void setOutputRoute (int slot, OutputRoute);

    /** Routing of the hosted instrument's individual outputs (e.g. SD3 kick/snare/overheads). */
    void setBusRoute (int slot, int bus, int route);         // busroute::followSlot / off / main / 1..16
    int getBusRoute (int slot, int bus) const;
    void resetBusRoutes (int slot);
    juce::StringArray getOutputBusNames (int slot) const;    // message thread

    int getTotalLatencySamples() const noexcept { return totalLatency.load(); }
    bool isBusy() const;           // any slot still loading
    void collectGarbage();         // also runs on a timer

    juce::ValueTree saveState() const;
    void restoreState (const juce::ValueTree&);

    std::function<void (int latency)> onLatencyChanged;
    std::function<void (int slot, juce::AudioPluginInstance*)> onInstanceAboutToBeRemoved;

private:
    void timerCallback() override;
    void install (int slot, std::unique_ptr<juce::AudioPluginInstance>, const juce::PluginDescription&,
                  const juce::MemoryBlock& state);
    void retireCurrent (int slot);
    void updateLatency();
    juce::ValueTree saveSlot (int slot) const;

    PluginScanManager& scanManager;
    RealtimeRetirement& retirement;
    std::array<InstrumentSlot, (size_t) numSlots> slots;
    ForwardingPlayHead playHead;

    juce::CriticalSection structureLock;   // never taken on the audio thread
    double sampleRate = 44100.0;
    int maxBlockSize = 512;
    bool nonRealtime = false;
    bool prepared = false;
    std::atomic<int> totalLatency { 0 };

    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
};

} // namespace di
