#pragma once

#include <juce_core/juce_core.h>
#include <atomic>

namespace di
{

/** Lock-free CPU meter for the audio callback. The audio thread calls begin()/end(); the UI
    reads the values. "Load" is the time spent divided by the time the block represents. */
class CpuMeter
{
public:
    void prepare (double sampleRate) noexcept { rate.store (sampleRate); }

    juce::int64 begin() const noexcept { return juce::Time::getHighResolutionTicks(); }

    void end (juce::int64 startTicks, int numSamples) noexcept
    {
        const auto r = rate.load (std::memory_order_relaxed);
        if (numSamples <= 0 || r <= 0.0)
            return;

        const auto seconds = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - startTicks);
        const auto load = seconds / (numSamples / r);

        auto smoothed = average.load (std::memory_order_relaxed);
        smoothed += (load - smoothed) * 0.05;
        average.store (smoothed, std::memory_order_relaxed);

        if (load > peak.load (std::memory_order_relaxed))
            peak.store (load, std::memory_order_relaxed);
        if (load > 0.7)
            heavyBlocks.fetch_add (1, std::memory_order_relaxed);
        if (load > 1.0)
            overBudgetBlocks.fetch_add (1, std::memory_order_relaxed);
        blocks.fetch_add (1, std::memory_order_relaxed);
    }

    double getAverage() const noexcept { return average.load(); }
    double getPeak() const noexcept { return peak.load(); }
    long long getHeavyBlocks() const noexcept { return heavyBlocks.load(); }
    long long getOverBudgetBlocks() const noexcept { return overBudgetBlocks.load(); }
    long long getBlocks() const noexcept { return blocks.load(); }

    void reset() noexcept
    {
        average = 0.0; peak = 0.0; heavyBlocks = 0; overBudgetBlocks = 0; blocks = 0;
    }

private:
    std::atomic<double> rate { 44100.0 }, average { 0.0 }, peak { 0.0 };
    std::atomic<long long> heavyBlocks { 0 }, overBudgetBlocks { 0 }, blocks { 0 };
};

/** Session log (<settings>/DrumInsert.log). Never call from the audio thread. */
struct DiagnosticsLog
{
    static void write (const juce::String& message);
    static juce::File getFile();
    static juce::StringArray tail (int lines);
};

} // namespace di
