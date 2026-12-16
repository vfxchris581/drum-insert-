#pragma once

#include "../core/MidiScheduler.h"
#include "../core/Pattern.h"
#include "../core/Retirement.h"
#include "../host/InstrumentRack.h"
#include "../host/PluginScanManager.h"

namespace di
{

class PluginWindowManager;

class DrumInsertProcessor final : public juce::AudioProcessor
{
public:
    DrumInsertProcessor();
    ~DrumInsertProcessor() override;

    // --- juce::AudioProcessor -------------------------------------------------------------
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;
    void setNonRealtime (bool isNonRealtime) noexcept override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Drum Insert"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; } // cymbal decays of hosted kits

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- application API (message thread unless noted) ------------------------------------
    InstrumentRack& getRack() noexcept { return rack; }
    PluginScanManager& getScanManager() noexcept { return *scanManager; }
    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }
    PluginWindowManager& getWindowManager() noexcept { return *windowManager; }

    void setPattern (const Pattern&);
    Pattern getPattern() const;
    juce::String importMidiLoop (const juce::File&, int targetSlot); // returns error or empty

    /** For the UI: counts MIDI events delivered to each slot (wraps). Any thread. */
    int getMidiActivity (int slot) const noexcept { return midiActivity[(size_t) slot].load (std::memory_order_relaxed); }
    bool isTransportPlaying() const noexcept { return transportPlaying.load (std::memory_order_relaxed); }
    double getTransportPpq() const noexcept { return transportPpq.load (std::memory_order_relaxed); }

    static constexpr int numSlots = InstrumentRack::numSlots;

private:
    static BusesProperties makeBuses();
    static juce::AudioProcessorValueTreeState::ParameterLayout makeParameters();

    juce::SharedResourcePointer<PluginScanManager> scanManager;
    RealtimeRetirement retirement;
    InstrumentRack rack;
    juce::AudioProcessorValueTreeState parameters;
    std::unique_ptr<PluginWindowManager> windowManager;

    RtPtr<Pattern> livePattern;
    mutable juce::CriticalSection patternLock;   // guards patternCopy (never the audio thread)
    Pattern patternCopy;

    // audio thread state
    MidiScheduler scheduler;
    std::array<juce::MidiBuffer, (size_t) numSlots> slotMidi;
    std::array<juce::AudioBuffer<float>, (size_t) numSlots> auxViews;
    std::array<juce::AudioBuffer<float>*, (size_t) numSlots> auxPointers {};
    std::array<HostedInstance*, (size_t) numSlots> lastInstance {};
    std::array<bool, (size_t) numSlots> wasEnabled {};
    juce::AudioBuffer<float> mainView;
    double currentSampleRate = 44100.0;
    juce::int64 fallbackSamplePosition = 0;
    int maxChunk = 512;

    std::array<std::atomic<int>, (size_t) numSlots> midiActivity {};
    std::atomic<bool> transportPlaying { false };
    std::atomic<double> transportPpq { 0.0 };

    std::shared_ptr<bool> alive = std::make_shared<bool> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumInsertProcessor)
};

} // namespace di
