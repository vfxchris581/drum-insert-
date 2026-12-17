#pragma once

#include "../core/InstrumentMap.h"
#include <juce_audio_processors/juce_audio_processors.h>

namespace di
{

/*  Works out which note map a freshly loaded instrument expects, in this order:

      1. a map the user saved for this instrument earlier (always wins: it reflects their kit);
      1b. a layout built into Drum Insert for this instrument (KitLayouts.h), e.g. SSD5;
      2. the per-note names the instrument itself reports to hosts (VST3 IUnitInfo pitch
         names, the mechanism Cubase uses for "Create Drum Map from Instrument");
      3. General MIDI, flagged as unverified so the UI can ask the user to check it.

    Message thread only (instrument queries must run there). */
class InstrumentRecognizer
{
public:
    struct Result
    {
        juce::String instrumentKey;     // stable id used for saved maps
        juce::String displayName;       // e.g. "Superior Drummer 3 (Toontrack)"
        InstrumentMap map;
    };

    /** Folder for saved maps; defaults to <settings>/InstrumentMaps. Tests may override. */
    explicit InstrumentRecognizer (juce::File mapsFolder = {});

    Result recognise (juce::AudioPluginInstance&, const juce::PluginDescription&) const;

    /** Reads the note names the instrument reports (empty if it reports none). */
    static InstrumentMap readReportedNames (juce::AudioPluginInstance&, const juce::String& displayName);

    static juce::String keyFor (const juce::PluginDescription&);
    static juce::String displayNameFor (const juce::PluginDescription&);

    bool saveUserMap (const juce::String& instrumentKey, const InstrumentMap&) const;
    bool deleteUserMap (const juce::String& instrumentKey) const;
    std::optional<InstrumentMap> loadUserMap (const juce::String& instrumentKey) const;

    const juce::File& getFolder() const noexcept { return folder; }

private:
    juce::File fileFor (const juce::String& instrumentKey) const;
    juce::File folder;
};

} // namespace di
