#pragma once

#include <juce_core/juce_core.h>

namespace di
{

/** Shared by the plugin (coordinator) and DrumInsertScanner (worker). */
inline constexpr const char* scannerProcessUID = "druminsertscanner";

inline juce::MemoryBlock encodeScanRequest (const juce::String& formatName, const juce::String& identifier)
{
    juce::MemoryBlock block;
    juce::MemoryOutputStream stream (block, false);
    stream.writeString (formatName);
    stream.writeString (identifier);
    stream.flush();
    return block;
}

inline void decodeScanRequest (const juce::MemoryBlock& block, juce::String& formatName, juce::String& identifier)
{
    juce::MemoryInputStream stream (block, false);
    formatName = stream.readString();
    identifier = stream.readString();
}

} // namespace di
