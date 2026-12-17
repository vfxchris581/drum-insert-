#include "HumanizeParameters.h"

namespace di
{

namespace
{
    const char* groupIds[] = { "kick", "snare", "toms", "cym" };
    const char* groupNames[] = { "Kick", "Snare", "Toms", "Cymbals" };
}

juce::String HumanizeParameters::id (int group, const char* what)
{
    return "hum_" + juce::String (groupIds[group]) + "_" + what;
}

const char* HumanizeParameters::groupName (int group)
{
    return groupNames[group];
}

void HumanizeParameters::addParameters (juce::AudioProcessorValueTreeState::ParameterLayout& layout)
{
    auto group = std::make_unique<juce::AudioProcessorParameterGroup> ("humanize", "Humanize", "|");
    const auto defaults = HumanizeSettings::defaults();

    auto percent = [&group] (const juce::String& pid, const juce::String& name, float def)
    {
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { pid, 1 }, name, juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), def,
            juce::AudioParameterFloatAttributes().withLabel ("%")));
    };

    percent ("hum_amount", "Humanize", 0.0f);

    for (int g = 0; g < HumanizeSettings::numGroups; ++g)
    {
        const juce::String n = groupNames[g];
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id (g, "time"), 1 }, n + " Timing", juce::NormalisableRange<float> (0.0f, 20.0f, 0.1f),
            (float) defaults.groups[g].timingMs, juce::AudioParameterFloatAttributes().withLabel ("ms")));
        percent (id (g, "vel"), n + " Velocity Variation", (float) defaults.groups[g].velocity * 100.0f);
        group->addChild (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { id (g, "feel"), 1 }, n + " Push/Lay Back", juce::NormalisableRange<float> (-15.0f, 15.0f, 0.1f),
            (float) defaults.groups[g].feelMs, juce::AudioParameterFloatAttributes().withLabel ("ms")));
    }

    percent ("hum_foot", "Foot Balance", (float) defaults.footBalance * 100.0f);
    percent ("hum_hand", "Hand Balance", (float) defaults.handBalance * 100.0f);
    percent ("hum_drift", "Timing Drift", (float) defaults.drift * 100.0f);
    percent ("hum_phrase", "Phrase Dynamics", (float) defaults.phraseDynamics * 100.0f);
    percent ("hum_cym_accents", "Cymbal Accents", (float) defaults.cymbalAccents * 100.0f);

    layout.add (std::move (group));
}

HumanizeSettings HumanizeParameters::read (const juce::AudioProcessorValueTreeState& state)
{
    auto v = [&state] (const juce::String& pid) { return (double) state.getRawParameterValue (pid)->load(); };

    HumanizeSettings h;
    h.amount = v ("hum_amount") / 100.0;
    for (int g = 0; g < HumanizeSettings::numGroups; ++g)
    {
        h.groups[g].timingMs = v (id (g, "time"));
        h.groups[g].velocity = v (id (g, "vel")) / 100.0;
        h.groups[g].feelMs = v (id (g, "feel"));
    }
    h.footBalance = v ("hum_foot") / 100.0;
    h.handBalance = v ("hum_hand") / 100.0;
    h.drift = v ("hum_drift") / 100.0;
    h.phraseDynamics = v ("hum_phrase") / 100.0;
    h.cymbalAccents = v ("hum_cym_accents") / 100.0;
    return h;
}

} // namespace di
