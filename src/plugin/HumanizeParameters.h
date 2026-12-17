#pragma once

#include "../core/Humanizer.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace di
{

/** DAW-automatable humanization controls. They act at playback, never on the stored notes. */
struct HumanizeParameters
{
    static void addParameters (juce::AudioProcessorValueTreeState::ParameterLayout&);
    static HumanizeSettings read (const juce::AudioProcessorValueTreeState&);

    /** Parameter id for group g ("kick", "snare", "toms", "cym") and what ("time", "vel", "feel"). */
    static juce::String id (int group, const char* what);
    static const char* groupName (int group);
};

} // namespace di
