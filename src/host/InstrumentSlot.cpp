#include "InstrumentSlot.h"

namespace di
{

void configureHostedBuses (juce::AudioPluginInstance& plugin)
{
    plugin.enableAllBuses();

    if (plugin.getBusCount (false) == 0)
        return;

    auto layout = plugin.getBusesLayout();
    const auto current = layout.getMainOutputChannelSet();

    if (current == juce::AudioChannelSet::stereo())
        return;

    auto stereo = layout;
    stereo.getChannelSet (false, 0) = juce::AudioChannelSet::stereo();

    if (plugin.checkBusesLayoutSupported (stereo) && plugin.setBusesLayout (stereo))
        return;

    auto mono = layout;
    mono.getChannelSet (false, 0) = juce::AudioChannelSet::mono();

    if (current.size() == 0 && plugin.checkBusesLayoutSupported (mono))
        plugin.setBusesLayout (mono);
}

void HostedInstance::prepare (double sampleRate, int blockSize, bool nonRealtime)
{
    jassert (plugin != nullptr);

    plugin->releaseResources();
    plugin->setNonRealtime (nonRealtime);
    plugin->setRateAndBufferSizeDetails (sampleRate, blockSize);
    plugin->prepareToPlay (sampleRate, blockSize);

    const auto channels = juce::jmax (1, plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels());
    buffer.setSize (channels, blockSize, false, true, false);
    buffer.clear();

    outputBuses.clear();
    numOutputChannels = plugin->getTotalNumOutputChannels();
    for (int b = 0; b < juce::jmin (plugin->getBusCount (false), maxHostedOutputBuses); ++b)
    {
        const auto channels = plugin->getChannelCountOfBus (false, b);
        if (channels <= 0)
            continue;
        auto* bus = plugin->getBus (false, b);
        outputBuses.push_back ({ plugin->getChannelIndexInProcessBlockBuffer (false, b, 0), channels,
                                 bus != nullptr ? bus->getName() : "Output " + juce::String (b + 1) });
    }

    delayLine.setSize (juce::jmax (1, numOutputChannels), maxLatencyCompensation, false, true, false);
    delayLine.clear();
    delayWritePos = 0;
    latencySamples = plugin->getLatencySamples();
    preparedSampleRate = sampleRate;
    preparedBlockSize = blockSize;
}

} // namespace di
