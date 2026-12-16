#pragma once

#include "../core/Retirement.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace di
{

inline constexpr int numInstrumentSlots = 8;            // UI and parameters; engine is size-agnostic
inline constexpr int maxLatencyCompensation = 1 << 15;  // samples, per slot

enum class MidiInputMode { generatorOnly = 0, dawOnly = 1, generatorAndDaw = 2 };
enum class OutputRoute { mainOnly = 0, auxOnly = 1, mainAndAux = 2 };

/** A loaded third-party instrument plus everything the audio thread needs to run it,
    allocated up front on the message thread. */
struct HostedInstance
{
    std::unique_ptr<juce::AudioPluginInstance> plugin;
    juce::PluginDescription description;
    juce::AudioBuffer<float> buffer;      // max(in, out) channels x max block size
    double preparedSampleRate = 0.0;
    int preparedBlockSize = 0;
    std::atomic<int> latencySamples { 0 };
    int mainOutputChannels = 2;

    HostedInstance() = default;
    ~HostedInstance()
    {
        if (plugin != nullptr)
            plugin->releaseResources();
    }

    /** Message thread (or host thread while audio is stopped). */
    void prepare (double sampleRate, int blockSize, bool nonRealtime);
};

/** Picks a stereo main output (mono if that is all it has) and enables buses. */
void configureHostedBuses (juce::AudioPluginInstance&);

/** Message-thread view of one rack slot. */
struct SlotInfo
{
    bool hasInstance = false;
    bool isLoading = false;
    bool isMissing = false;        // saved plugin could not be loaded; its data is preserved
    juce::String name;
    juce::String manufacturer;
    juce::String formatName;
    juce::String error;
    int latencySamples = 0;
    bool hasEditor = false;
};

/** One slot of the rack. Fields marked [audio] are only touched by the audio thread,
    [atomic] fields are written on the message thread and read on the audio thread. */
struct InstrumentSlot
{
    RtPtr<HostedInstance> instance;

    // [atomic] routing
    std::atomic<int> midiChannel { 10 };     // 1..16 the instrument listens on
    std::atomic<int> inputMode { (int) MidiInputMode::generatorAndDaw };
    std::atomic<int> dawInputChannel { 0 };  // 0 = omni, else 1..16
    std::atomic<int> outputRoute { (int) OutputRoute::mainOnly };

    // [atomic] automatable parameters (owned by the APVTS)
    std::atomic<float>* enabledParam = nullptr;
    std::atomic<float>* volumeDbParam = nullptr;
    std::atomic<float>* panParam = nullptr;

    // [audio]
    juce::SmoothedValue<float> gainLeft, gainRight;
    juce::AudioBuffer<float> delayLine;  // latency compensation (2 x maxLatencyCompensation)
    int delayWritePos = 0;

    // message thread
    int loadGeneration = 0;
    bool isLoading = false;
    juce::String lastError;
    juce::ValueTree preservedState;      // saved slot data we could not (yet) load
};

} // namespace di
